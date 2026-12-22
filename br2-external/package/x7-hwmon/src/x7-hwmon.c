// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-hwmon - the X7 Game console's hardware monitor.
 *
 * Runs in the background (started by init, which discards its output). It
 * logs the state of the hardware once, then "Welcome to X7 Game!", then one
 * line for every hardware event to /run/x7-events.log (watch it over the USB
 * shell with "tail -f /run/x7-events.log"; /run is in RAM, so the log is cut
 * to its newest 64 KiB whenever it passes 256 KiB):
 *   - FN, VOL+, VOL- and POWER presses. The D-pad, A, B, X, Y, L1, L2, R1,
 *     R2, SELECT, START and unknown keys are never logged: the PIN wheel
 *     moves one digit per press, so a bug report would give the PIN away;
 *   - headphone jack plugged / unplugged (the kernel switches the audio
 *     between speaker and headphones; we report it);
 *   - the DC port (charger) plugged / unplugged, and the battery percentage
 *     whenever it goes up or down;
 *   - the OTG port connected to / disconnected from a computer;
 *   - USB storage inserted / removed, with its size.
 * POWER pressed turns the console off, and so does a battery that stays at
 * or below battery_off_level (x7game.cfg) or an idle time set in the Display
 * settings (after a dim). With "Use standby" on (Settings > Battery) a short
 * press of POWER and that idle time go to standby instead (screen off, game
 * paused, any button wakes it), holding POWER 1.5 s turns the console off,
 * and a long standby ends in a clean power-off. VOL+/VOL- change the volume,
 * FN + VOL+/VOL- the screen brightness.
 * Started by hand from a terminal, it prints the lines there too.
 *
 *   x7-hwmon               monitor (what init runs)
 *   x7-hwmon --status      print the state to stdout once and exit (used by
 *                          x7-status, x7-console and the game list)
 *   x7-hwmon --battery-percent LEVEL
 *                          the percentage the monitor shows for an averaged
 *                          battery level (the boot page's battery line)
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <sound/asound.h>

#define MAX_INPUTS	16
#define EVENT_LOG	"/run/x7-events.log"
#define EVENT_LOG_MAX	(256 * 1024)	/* cut the log when it passes this... */
#define EVENT_LOG_KEEP	(64 * 1024)	/* ...to its newest 64 KiB */
#define CONF		"/run/x7game.conf"

/* battery: stock-scale ADC level (241 * raw / reference), measured by NZEUS
 * Deck: about 128 = empty (the console died at 128-129), 175 = full */
#define LEVEL_EMPTY	128
#define LEVEL_FULL	175
#define BAT_SAMPLES	16
#define BATTERY_OFF_DEFAULT	130	/* battery_off_level without a valid setting */
#define BATTERY_OFF_MAX		(LEVEL_EMPTY + 15)	/* higher is taken as this */

/* the kernel battery and charger, and the files this program keeps for the
 * frontend and across a restart */
#define BATTERY_CAPACITY	"/sys/class/power_supply/battery/capacity"
#define BATTERY_STATUS		"/sys/class/power_supply/battery/status"
#define BATTERY_STATE		"/run/x7-battery.state"
#define BATTERY_STATE_TMP	"/run/x7-battery.state.tmp"
#define BATTERY_SAVED		"/boot/x7game/battery"
#define BATTERY_SAVED_TMP	"/boot/x7game/battery.tmp"

#define BAT_RATE_SAMPLE		10	/* one reading kept every 10 s */
#define BAT_RATE_WINDOW		1800	/* estimate over the last 30 min... */
#define BAT_RATE_MIN_SPAN	600	/* ...but only once there are 10 min */
#define BAT_RATE_MAX		192	/* 32 min of samples at 10 s */
#define BAT_RATE_EPS		1.0	/* pct10 per minute: a flat pack's noise stays -1 */
#define BAT_EST_MAX		1440	/* never show an estimate beyond a day */
#define BAT_STATE_MIN		10	/* shortest gap between two state writes */
#define BAT_SAVE_DELAY		3	/* wait this long before writing the SD card */
#define BAT_SAVE_MIN		600	/* at most one scheduled SD write per 10 min */
#define BAT_FULL_DROP		950	/* below 95 % a new full charge may be counted */
#define BAT_FULL_OFF_MIN	600	/* ...or after this long off the charger */
#define BAT_CYCLE_FULL		1000	/* pct10 of charge in one full discharge */
#define BAT_CYCLES_MAX		100000000L
#define BAT_HYST_STEP		20	/* s between two 1 % steps of the published charge */
#define WALL_MIN		1735689600LL	/* 2025-01-01 UTC: a clock that was set */

/* the volume/brightness overlay the frontend and the emulators show */
#define OVERLAY_STATE		"/run/x7-overlay.state"
#define OVERLAY_STATE_TMP	"/run/x7-overlay.state.tmp"
#define EMU_INFO		"/run/x7-emu.info"	/* exists while a game runs */
#define EMU_CMD			"/run/x7-emu.cmd"	/* FIFO x7-launch made */
#define OVERLAY_LINE_MAX	32	/* one X7_OSD line, well under PIPE_BUF */

/* POWER with "power_resume" on: the frontend left the game's folder and
 * entry here while the game runs, so it can be saved and come back */
#define POWER_RESUME		"/run/x7-power-resume"
#define POSITION_BIN		"/usr/libexec/x7-position"
/* the console is switching off. The games end before the frontend's own
 * SIGTERM, so this is how it tells that from a game that just ended, and
 * that a load sent now would be lost */
#define POWER_OFF_MARK		"/run/x7-power-off"
/* The whole position step is bounded well under the 7 s after which the
 * hardware cuts the power by itself: x7-position is told to give up after
 * POSITION_WAIT_MS, and is killed at POSITION_WAIT s whatever it does. The
 * game's own save (its SIGTERM flush, after this) must still fit in what is
 * left, so a slow or stuck position costs the player the position and
 * nothing else. */
#define POSITION_WAIT		4	/* s: the kill */
#define POSITION_WAIT_MS	"3000"	/* x7-position's own wait for the state */
/* A power-off that is still "under way" this long after it was started was
 * ignored (init did not stop the system): the screen comes back and the
 * next try may start, so the console never stays on and dark */
#define POWER_OFF_WATCH		30	/* s */
/* ... which does not run while the card is being written (rcK waits for a
 * repair): but not for longer than this, a hung check would take POWER and
 * the low-battery cutoff with it */
#define POWER_OFF_BUSY_MAX	240	/* s */

/* standby: what it pauses and how it puts things back */
#define PROC_DIR		"/proc"
#define APP_PID			"/run/x7-app.pid"	/* x7-launch: a user app runs */
#define STANDBY_SAVED		"/run/x7-standby.paused"
#define STANDBY_SAVED_TMP	"/run/x7-standby.paused.tmp"
/* x7-usb-transfer's guard: X7DATA is on the computer as a USB drive
 * ("Transfer files"). A copy gives no input for as long as it takes:
 * Auto-sleep must not end it, as on the charger */
#define USB_TRANSFER		"/run/x7-usb-transfer"

/* the sound card's volume (kernel patch 0008): 0..255, and at 0 the driver
 * switches the speaker amp off (patch 0014) */
#define MIXER_DEV		"/dev/snd/controlC0"
#define MIXER_CTL		"Master Playback Volume"

enum cat { C_SYS, C_BTN, C_AUDIO, C_POWER, C_USB, C_CARDS };
static const char *const cat_name[] = { "SYSTEM", "BUTTON", "AUDIO", "POWER", "USB", "CARDS" };
static const char *const cat_color[] = { "1;37", "1;36", "1;35", "1;33", "1;34", "1;32" };

static FILE *event_log;
static int use_color = 1;
/* print the lines on stdout too: always for --status (x7-browser reads it
 * through a pipe); in monitor mode only on a terminal, or when the event log
 * could not be opened (init sends the monitor's stdout to /dev/null) */
static int to_stdout = 1;

struct input {
	int fd;
	char node[32];
	char name[96];
	/* the last value of the sticks and hats, the axis range and its rest
	 * value read once from the device, so a resting stick or trigger does
	 * not reset idle */
	int abs_seen[8];
	int abs_last[8];
	int abs_rest[8];
	int abs_min[8];
	int abs_max[8];
	int grabbed;		/* we hold it (standby) */
	int grab_wait;		/* standby wants it, a key on it is still down */
	int vol_keys;		/* it has VOL+/VOL-: the console's own key device */
};
static struct input inputs[MAX_INPUTS];
static int ninputs;

/* the axes that mean "the user moved something", in abs_*[] order: the
 * sticks and triggers of a pad, then its hat. A pad has six of the former
 * (two sticks and two triggers); a hat's two follow and are not read the
 * same way (its range is -1..1, a stick's is its own). */
#define STICK_AXES	6
static const unsigned int abs_axes[STICK_AXES + 2] = {
	ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ, ABS_HAT0X, ABS_HAT0Y
};

/* keep what the device says about one axis. Reading it when the device is
 * opened catches the stick or trigger at rest; the first event may already
 * be a move, and that would make the moved value look like the rest. */
static void abs_set_info(struct input *in, int i, const struct input_absinfo *info)
{
	in->abs_seen[i] = 1;
	in->abs_min[i] = info->minimum;
	in->abs_max[i] = info->maximum;
	in->abs_rest[i] = info->value;
}

/* ------------------------------------------------------------------ util */

static double uptime(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_BOOTTIME, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* /run is a small tmpfs in RAM and every button press is logged: once the
 * event log passes EVENT_LOG_MAX, cut it in place to its newest
 * EVENT_LOG_KEEP bytes (from the start of a line). The file is not renamed
 * and stays open in append mode, so "tail -f" (x7-console) keeps following
 * it. On any error the log simply carries on as it is. */
static void cap_event_log(void)
{
	long size = ftell(event_log);
	int fd = fileno(event_log);
	char *keep, *start;
	ssize_t n;

	if (size <= EVENT_LOG_MAX || fd < 0)
		return;
	keep = malloc(EVENT_LOG_KEEP);
	if (!keep)
		return;
	n = pread(fd, keep, EVENT_LOG_KEEP, (off_t)size - EVENT_LOG_KEEP);
	start = n > 0 ? memchr(keep, '\n', n) : NULL;
	if (start && ftruncate(fd, 0) == 0) {
		start++;
		/* O_APPEND: this lands at the start of the now empty file */
		if (write(fd, start, keep + n - start) < 0) {
			/* nothing to do: the log starts again from empty */
		}
		fseek(event_log, 0, SEEK_END);	/* stdio: the file changed under it */
	}
	free(keep);
}

static void say(enum cat c, const char *fmt, ...)
{
	char msg[512];
	double t = uptime();
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	if (to_stdout) {
		if (use_color)
			printf("[%7.2f] \033[%sm%-6s\033[0m %s\n", t, cat_color[c], cat_name[c], msg);
		else
			printf("[%7.2f] %-6s %s\n", t, cat_name[c], msg);
		fflush(stdout);
	}
	if (event_log) {
		fprintf(event_log, "[%7.2f] %-6s %s\n", t, cat_name[c], msg);
		fflush(event_log);
		cap_event_log();
	}
}

/* read a small sysfs file into buf (trailing newline removed); 0 = ok */
static int read_file(const char *path, char *buf, size_t len)
{
	ssize_t n;
	int fd = open(path, O_RDONLY | O_CLOEXEC);

	if (fd < 0)
		return -1;
	n = read(fd, buf, len - 1);
	close(fd);
	if (n < 0)
		return -1;
	buf[n] = 0;
	while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == ' '))
		buf[--n] = 0;
	return 0;
}

static long read_long(const char *path, long fallback)
{
	char buf[64];

	if (read_file(path, buf, sizeof(buf)))
		return fallback;
	return strtol(buf, NULL, 10);
}

/* first path matching a glob pattern, or "" */
static void find_path(const char *pattern, char *out, size_t len)
{
	glob_t g;

	out[0] = 0;
	if (glob(pattern, 0, NULL, &g) == 0) {
		if (g.gl_pathc > 0)
			snprintf(out, len, "%s", g.gl_pathv[0]);
		globfree(&g);
	}
}

/* One key=value line of a config file, for for_each_key(): key without its
 * '=', value after it, both NUL-terminated in place. */
typedef void (*key_line_fn)(const char *key, char *value, void *arg);

/* Call cb for every "key=value" line of path. A line that is not one, or
 * one too long to hold, is skipped on its own: one damaged line costs only
 * itself, not the file. The last line of a key wins (cb applies each as it
 * comes). 0 = the file was read, -1 = not there. */
static int for_each_key(const char *path, key_line_fn cb, void *arg)
{
	char line[256];
	FILE *f = fopen(path, "re");

	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		size_t len = strlen(line);
		char *eq;

		if (len == sizeof(line) - 1 && line[len - 1] != '\n') {
			int c;		/* over-long line: drop the rest of it */

			while ((c = fgetc(f)) != EOF && c != '\n')
				;
			continue;
		}
		line[strcspn(line, "\r\n")] = 0;
		eq = strchr(line, '=');
		if (!eq || eq == line)
			continue;	/* not key=value */
		*eq = 0;
		cb(line, eq + 1, arg);
	}
	fclose(f);
	return 0;
}

struct conf_want {
	const char *key;
	char *out;
	size_t len;
	int found;
};

static void conf_take(const char *key, char *value, void *arg)
{
	struct conf_want *w = arg;

	if (strcmp(key, w->key))
		return;
	snprintf(w->out, w->len, "%s", value);
	w->found = 0;
}

/* value of KEY=... in /run/x7game.conf (the defaults, then x7game.cfg from
 * the SD card, copied at boot: the last line wins); 0 = found */
static int conf_get(const char *key, char *out, size_t len)
{
	struct conf_want w = { key, out, len, -1 };

	for_each_key(CONF, conf_take, &w);
	return w.found;
}

/* Write a state file through a temporary one and a rename, so a reader
 * never sees half of it and a power cut leaves the old file. 0 = written. */
static int write_atomic(const char *path, const char *tmp,
			void (*text)(FILE *f, const void *arg), const void *arg)
{
	FILE *f = fopen(tmp, "we");

	if (!f)
		return -1;
	text(f, arg);
	if (fclose(f) || rename(tmp, path)) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

/* Start a program detached from us. A failed execv must be seen by the
 * caller: this is the power-off, so with the failure hidden the console
 * would stay on and power_off() would never try again. The pipe is closed
 * by a successful exec (O_CLOEXEC), so a byte in it is the errno of a
 * failure. The child's pid, or -1. */
static pid_t run_detached(char *const argv[])
{
	int pfd[2], err;
	pid_t pid;
	ssize_t n;

	if (pipe2(pfd, O_CLOEXEC))
		return -1;
	pid = fork();
	if (pid < 0) {
		err = errno;
		close(pfd[0]);
		close(pfd[1]);
		errno = err;
		return -1;
	}
	if (pid == 0) {
		close(pfd[0]);
		execv(argv[0], argv);
		err = errno;
		if (write(pfd[1], &err, sizeof(err)) < 0) {
			/* the parent reads a closed pipe: still a failed exec */
		}
		_exit(127);
	}
	close(pfd[1]);
	do
		n = read(pfd[0], &err, sizeof(err));
	while (n < 0 && errno == EINTR);
	close(pfd[0]);
	if (n == (ssize_t)sizeof(err)) {
		errno = err;
		return -1;
	}
	return pid;
}

static void format_size(unsigned long long bytes, char *out, size_t len)
{
	if (bytes >= 1000000000ULL)
		snprintf(out, len, "%llu.%llu GB", bytes / 1000000000ULL,
			 (bytes % 1000000000ULL) / 100000000ULL);
	else
		snprintf(out, len, "%llu MB", bytes / 1000000ULL);
}

/* --------------------------------------------------------------- buttons */

static const char *key_name(unsigned int code)
{
	switch (code) {
	case BTN_EAST:		return "A";
	case BTN_SOUTH:		return "B";
	case BTN_NORTH:		return "X";
	case BTN_WEST:		return "Y";
	case BTN_TL:		return "L1";
	case BTN_TR:		return "R1";
	case BTN_TL2:		return "L2";
	case BTN_TR2:		return "R2";
	case BTN_SELECT:	return "SELECT";
	case BTN_START:		return "START";
	case BTN_MODE:		return "FN";
	case BTN_DPAD_UP:	return "D-PAD UP";
	case BTN_DPAD_DOWN:	return "D-PAD DOWN";
	case BTN_DPAD_LEFT:	return "D-PAD LEFT";
	case BTN_DPAD_RIGHT:	return "D-PAD RIGHT";
	case KEY_VOLUMEUP:	return "VOL+";
	case KEY_VOLUMEDOWN:	return "VOL-";
	case KEY_POWER:		return "POWER";
	}
	return NULL;
}

/* the key bitmap of EVIOCGKEY()/EVIOCGBIT(EV_KEY) */
#define KEY_LONGS ((KEY_MAX + 1 + 8 * sizeof(long) - 1) / (8 * sizeof(long)))

static void input_grab_new(struct input *in);

static void add_input(const char *node)
{
	struct input *in;
	int i, fd;

	for (i = 0; i < ninputs; i++)
		if (!strcmp(inputs[i].node, node))
			return;
	if (ninputs >= MAX_INPUTS)
		return;
	fd = open(node, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return;
	in = &inputs[ninputs];
	memset(in->abs_seen, 0, sizeof(in->abs_seen));
	memset(in->abs_last, 0, sizeof(in->abs_last));
	memset(in->abs_rest, 0, sizeof(in->abs_rest));
	memset(in->abs_min, 0, sizeof(in->abs_min));
	memset(in->abs_max, 0, sizeof(in->abs_max));
	if (ioctl(fd, EVIOCGNAME(sizeof(in->name)), in->name) < 0)
		snprintf(in->name, sizeof(in->name), "?");
	/* x7-padd's virtual pad repeats the real buttons: don't count them twice */
	if (!strcmp(in->name, "X7 Game Gamepad")) {
		close(fd);
		return;
	}
	in->fd = fd;
	snprintf(in->node, sizeof(in->node), "%s", node);
	/* read once, at open: is this the console's own key device (FN is
	 * BTN_MODE there, see console_keys())? */
	{
		unsigned long keys[KEY_LONGS];

		memset(keys, 0, sizeof(keys));
		in->vol_keys = ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) == 0 &&
			       ((keys[KEY_VOLUMEUP / (8 * sizeof(long))] >>
				 (KEY_VOLUMEUP % (8 * sizeof(long)))) & 1);
	}
	/* at rest, before any event can have moved them */
	for (i = 0; i < STICK_AXES; i++) {
		struct input_absinfo info;

		if (ioctl(fd, EVIOCGABS(abs_axes[i]), &info) == 0)
			abs_set_info(in, i, &info);
	}
	ninputs++;
	input_grab_new(in);
}

static void scan_inputs(void)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;
	char node[32];

	if (!d)
		return;
	while ((e = readdir(d)))
		if (!strncmp(e->d_name, "event", 5)) {
			snprintf(node, sizeof(node), "/dev/input/%.20s", e->d_name);	/* eventN */
			add_input(node);
		}
	closedir(d);
}

static void drop_input(int i)
{
	close(inputs[i].fd);
	inputs[i] = inputs[--ninputs];
}

static void display_state_write(void);

/* what the overlay is showing; the kind is only used for the state file and
 * the emulator line, the level is already a percent */
enum overlay_kind { OV_VOLUME, OV_BRIGHTNESS };
static void overlay_publish(enum overlay_kind kind, int percent);

/* ---------------------------------------------------------------- volume */

static int volume = -1;		/* 0..255, the last MIXER_CTL read or set */

/* Read (set = 0) or set MIXER_CTL through the ALSA control device, by its
 * name. No amixer process: nothing can hang the monitor or finish late,
 * after a newer level or standby's mute, and a failure is seen. 0 = done. */
static int mixer_io(int set, int *v)
{
	struct snd_ctl_elem_value ev;
	int fd, r, err;

	fd = open(MIXER_DEV, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return -1;
	memset(&ev, 0, sizeof(ev));
	ev.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
	snprintf((char *)ev.id.name, sizeof(ev.id.name), "%s", MIXER_CTL);
	if (set)
		ev.value.integer.value[0] = *v;
	r = ioctl(fd, set ? SNDRV_CTL_IOCTL_ELEM_WRITE : SNDRV_CTL_IOCTL_ELEM_READ, &ev);
	err = errno;
	close(fd);
	if (r < 0) {
		errno = err;
		return -1;
	}
	if (!set) {
		long x = ev.value.integer.value[0];

		if (x < 0 || x > 255)
			return -1;
		*v = (int)x;
	}
	return 0;
}

/* the card's level now, -1 = no card */
static int volume_read(void)
{
	int v;

	return mixer_io(0, &v) ? -1 : v;
}

/* 0 = the card took it */
static int mixer_set(int v)
{
	return mixer_io(1, &v);
}

/* the mixer level as the percent the user hears, mapped the same way the
 * step itself and the event log use; -1 until the mixer was read */
static int volume_percent(void)
{
	return volume < 0 ? -1 : (volume * 100 + 127) / 255;
}

static void volume_step(int up)
{
	/* from the card's level, not ours: a boxed app with "settings"
	 * opens the same control */
	int v = volume_read();

	if (v >= 0)
		volume = v;
	if (volume < 0)
		return;
	volume += up ? 16 : -16;
	if (volume > 255)
		volume = 255;
	if (volume < 0)
		volume = 0;
	if (mixer_set(volume)) {
		say(C_AUDIO, "Volume: the sound card did not take %d (%s)", volume,
		    strerror(errno));
		volume = volume_read();
		if (volume < 0)
			return;
	}
	display_state_write();
	overlay_publish(OV_VOLUME, volume_percent());
}

/* ------------------------------------------------------------- headphones */

static char audio_sysfs[256];	/* .../1880a000.audio/headphones */

static int headphone_pin(void)
{
	char buf[128];
	char *s;

	if (!audio_sysfs[0] || read_file(audio_sysfs, buf, sizeof(buf)))
		return -1;
	s = strstr(buf, "level=");
	return s ? atoi(s + 6) : -1;
}

static void report_headphones(int in, int initial)
{
	int pin = headphone_pin();

	if (in)
		say(C_AUDIO, "Headphone jack: %s -> sound on the HEADPHONES (speaker off)",
		    initial ? "headphones in" : "PLUGGED IN");
	else
		say(C_AUDIO, "Headphone jack: %s -> sound on the SPEAKER", initial ? "empty" : "UNPLUGGED");
	if (pin >= 0 && !initial)
		say(C_AUDIO, "  (detect pin L15 reads %d; if this is reversed, set headphone_plugged_level=%d in x7game/x7game.cfg)",
		    pin, in ? !pin : pin);
}

static int headphones_now(void)
{
	unsigned long sw[(SW_MAX + 8 * sizeof(long)) / (8 * sizeof(long))];
	int i;

	for (i = 0; i < ninputs; i++) {
		if (strcmp(inputs[i].name, "R36S headphone jack"))
			continue;
		memset(sw, 0, sizeof(sw));
		if (ioctl(inputs[i].fd, EVIOCGSW(sizeof(sw)), sw) < 0)
			return -1;
		return !!(sw[SW_HEADPHONE_INSERT / (8 * sizeof(long))] &
			  (1UL << (SW_HEADPHONE_INSERT % (8 * sizeof(long)))));
	}
	return -1;
}

/* ------------------------------------------------------------- backlight */

/* the charger: -1 = not read yet, 0 = on battery, 1 = plugged in */
static int dc_online = -1, dc_candidate = -1;

/*
 * FN + VOL+ / VOL- change the screen brightness; the level is saved on the
 * SD card and set again at the next start. After an idle time the screen dims,
 * and after a longer one (off_after_s, "Auto-sleep") the console switches off
 * cleanly (the same shutdown as the POWER button, so a running game can still
 * save); with "Use standby" on it goes to standby instead, and switches off
 * after off_after_standby_s in standby. Any button brings the level back.
 * Neither the dim nor Auto-sleep happens while the charger is plugged in.
 *
 * The frontend's settings pages only ask: they write /run/x7-display.req and
 * read /run/x7-display.state. The request holds any of the lines
 *   brightness=<10..255>
 *   dim_after_s=<0 = never, 10..86400 seconds>
 *   off_after_s=<0 = never, 60..86400 seconds>
 *   off_after_standby_s=<0 = never, 60..86400 seconds>
 *   use_standby=0|1      what POWER and Auto-sleep do (0: switch off)
 *   low_warn_pct=0|10|15|20  the low-battery warning (0 = off)
 *   active=1
 *   standby=1|0          go to standby now / wake up
 * and is deleted after it has been applied (the frontend writes it with a
 * temporary file and rename, so we never read half a request). "active=1"
 * changes nothing but resets the idle timers (and wakes a standby), for a
 * program that has taken the raw pad over so that we no longer see its
 * button presses. A boxed app's brightness= and active=1 come in
 * /run/x7-display.req.app (x7-sandbox relays them there, so they never
 * replace a request of the frontend's); nothing else counts in that file.
 * The state holds brightness, dim_after_s, off_after_s,
 * dimmed=0|1, standby=0|1, off_after_standby_s, use_standby and
 * low_warn_pct, volume, and while dimmed dim_visible=0|1 (0: the level was
 * at dim_floor already, the dim could not be seen), and is written the same
 * way. The settings are kept in /boot/x7game/brightness and
 * /boot/x7game/display.
 *
 * Waking a dimmed screen is visible to the game too: we never grab the input
 * devices, so the press that brings the light back reaches the emulator as
 * well.
 *
 * The backlight device (nzeus-ram's PWM) is registered early in boot, after
 * the driver has seen the AVP's memory stay quiet for one second; the
 * bootloader's level shows only until then. The memory itself is still
 * released later, after the full 10 s check.
 */
#define BACKLIGHT	"/sys/class/backlight/r36s-pwm/brightness"
#define BL_SAVED	"/boot/x7game/brightness"
#define BL_SAVED_TMP	"/boot/x7game/brightness.tmp"
#define DISPLAY_SAVED	"/boot/x7game/display"
#define DISPLAY_SAVED_TMP "/boot/x7game/display.tmp"
#define DISPLAY_REQ	"/run/x7-display.req"
#define DISPLAY_TAKEN	(DISPLAY_REQ ".taken")
/* a boxed app's requests, relayed by x7-sandbox into a file of their own:
 * only brightness= and active=1 are taken from it */
#define DISPLAY_REQ_APP	(DISPLAY_REQ ".app")
#define DISPLAY_TAKEN_APP (DISPLAY_REQ ".app.taken")
#define DISPLAY_STATE	"/run/x7-display.state"
#define DISPLAY_STATE_TMP "/run/x7-display.state.tmp"
#define BL_MIN		10	/* FN+VOL never goes darker than this (0 = dark) */
#define BL_MAX		255
#define BL_STEP		25	/* about 10 % */
#define DIM_DEFAULT	60	/* auto-dim after a minute of no button press */
#define TIMER_MIN	10	/* auto-dim is never shorter than this */
#define SLEEP_MIN	60	/* auto-sleep is never shorter than a minute */
#define TIMER_MAX	86400
#define REQUEST_MAX	4096	/* more than any request needs */
#define STANDBY_OFF_DEFAULT 7200	/* power off after 2 h in standby */
#define STANDBY_RETRY	10	/* automatic standby refused: look again after this */
#define POWER_HOLD	1.5	/* POWER held this long turns the console off */
#define PAUSED_MAX	8

static int bl_level = -1;	/* the user's level; -1 = not known yet */
static int bl_now = -1;		/* what it is set to now (level or dimmed) */
static int bl_ready;		/* the backlight device accepted our first write */
static int dimmed;		/* showing dim_level because of the idle timer */
static double dimmed_at;	/* when the current dim started */
static double bl_save_at;	/* save the level at this uptime; 0 = saved */
static double disp_save_at;	/* save the timers at this uptime; 0 = saved */
static double idle_since;	/* uptime of the last button press */
static int dim_after, off_after, dim_level;	/* seconds, seconds, 0..255 */
static int dim_floor = BL_MIN;	/* the dim never goes darker (x7game.cfg dim_floor=) */
static int dim_visible = 1;	/* the last dim was at least DIM_SEEN darker */
#define DIM_SEEN	4	/* a smaller step is not seen */
static int fn_held;
static volatile sig_atomic_t stopping;	/* SIGTERM from init: save and exit */
static int powering_off;	/* power_off() has run: no light back, no second try */
static double power_off_at;	/* when its /sbin/poweroff was started */
static double power_off_first;	/* ... as power_off_at, but never moved on */

static int standby;		/* screen off, game paused, waiting for a button */
static double standby_since;	/* when it began (or the charger was pulled) */
static double standby_retry_at;	/* an automatic standby was refused: not before */
static int auto_off_waiting;	/* an automatic power-off waits for a card job */
static int off_after_standby;	/* seconds in standby before power-off; 0 = never */
static int use_standby;		/* "Use standby": POWER and Auto-sleep go to standby */
#define LOW_WARN_DEFAULT 15
static int low_warn_pct = LOW_WARN_DEFAULT;	/* 0 = off, 10, 15 or 20 */
static double power_down_at;	/* uptime POWER went down; 0 = not held */
static int power_woke;		/* that press woke the console: its release is spent */
static int power_let_go;	/* power_tick found it up before its release was read */

static void power_off(const char *why);
static void activity_at(double now);
static void battery_save(double now, int force);
static int standby_enter(double now, const char *why);
static void standby_wake(double now, const char *why);
static int standby_tick(double now);
static int auto_off_held(double now);

/* KEY in x7game.cfg as a number in [lo, hi], else def */
static int conf_num(const char *key, int def, int lo, int hi)
{
	char value[32], *end;
	long v;

	if (conf_get(key, value, sizeof(value)) || !value[0])
		return def;
	v = strtol(value, &end, 10);
	return *end || v < lo || v > hi ? def : (int)v;
}

static void bl_write(int v)
{
	FILE *f;

	if (v == bl_now)
		return;
	f = fopen(BACKLIGHT, "we");
	if (!f)
		return;
	fprintf(f, "%d\n", v);
	if (fclose(f) == 0)
		bl_now = v;
}

static void bl_saved_text(FILE *f, const void *arg)
{
	(void)arg;
	fprintf(f, "%d\n", bl_level);
}

/* A rewrite in place would leave the file empty or half written after a
 * power cut at that moment, and the next start would use the bootloader's
 * level instead of the user's. */
static void bl_save(void)
{
	bl_save_at = 0;
	write_atomic(BL_SAVED, BL_SAVED_TMP, bl_saved_text, NULL);
}

static int bl_percent(int v)
{
	return (v * 100 + BL_MAX / 2) / BL_MAX;
}

static void display_saved_text(FILE *f, const void *arg)
{
	(void)arg;
	fprintf(f, "dim_after_s=%d\noff_after_s=%d\noff_after_standby_s=%d\n"
		"use_standby=%d\nlow_warn_pct=%d\n",
		dim_after, off_after, off_after_standby, use_standby,
		low_warn_pct);
}

/* the timers are tiny and change rarely, but a slider run should not cause
 * one FAT write per step either: same short delay as the brightness */
static void display_save(void)
{
	disp_save_at = 0;
	write_atomic(DISPLAY_SAVED, DISPLAY_SAVED_TMP, display_saved_text, NULL);
}

/* 0 = never, else 10..TIMER_MAX seconds */
static int timer_clamp(long v)
{
	if (v <= 0)
		return 0;
	if (v < TIMER_MIN)
		return TIMER_MIN;
	if (v > TIMER_MAX)
		return TIMER_MAX;
	return (int)v;
}

/* 0 = never, else 60..TIMER_MAX seconds; -1 = not usable, callers keep the
 * value they had (a sleep of a few seconds is almost always a typo, and
 * raising it would hide that) */
static int sleep_clamp(long v)
{
	if (v < 0)
		return -1;
	if (v == 0)
		return 0;
	if (v < SLEEP_MIN)
		return -1;
	if (v > TIMER_MAX)
		return TIMER_MAX;
	return (int)v;
}

/* when to dim: the user's auto-dim time, but never so late that the screen
 * switches off without a warning first. A 30 s warning (or half of a shorter
 * sleep) is enough to see the dim and press a button. */
static int dim_threshold(void)
{
	int warn;

	if (!off_after)
		return dim_after;
	warn = off_after - (off_after / 2 < 30 ? off_after / 2 : 30);
	if (!dim_after || dim_after > warn)
		return warn;
	return dim_after;
}

/* the Battery page's choices: Off, 10, 15, 20 % */
static int low_warn_ok(long v)
{
	return v == 0 || v == 10 || v == 15 || v == 20;
}

/* a whole number, nothing but blanks around it; 0 = ok */
static int parse_num(const char *s, long *out)
{
	char *end;
	long v;

	errno = 0;
	v = strtol(s, &end, 10);
	if (end == s || errno)
		return -1;
	while (*end == ' ' || *end == '\t')
		end++;
	if (*end)
		return -1;
	*out = v;
	return 0;
}

/* the same, but wide enough for a wall-clock time after 2038 */
static int parse_ll(const char *s, long long *out)
{
	char *end;
	long long v;

	errno = 0;
	v = strtoll(s, &end, 10);
	if (end == s || errno)
		return -1;
	while (*end == ' ' || *end == '\t')
		end++;
	if (*end)
		return -1;
	*out = v;
	return 0;
}

static char *value_of(char *line, const char *key)
{
	size_t n = strlen(key);

	if (strncmp(line, key, n) || line[n] != '=')
		return NULL;
	return line + n + 1;
}

static void display_state_text(FILE *f, const void *arg)
{
	int level = bl_level >= 0 ? bl_level : 153;	/* the bootloader's level */

	(void)arg;
	/* the newer keys last: an older reader that stops early still works */
	fprintf(f, "brightness=%d\ndim_after_s=%d\noff_after_s=%d\ndimmed=%d\n"
		"standby=%d\noff_after_standby_s=%d\nuse_standby=%d\nlow_warn_pct=%d\n",
		level, dim_after, off_after, dimmed, standby, off_after_standby,
		use_standby, low_warn_pct);
	if (volume >= 0)
		fprintf(f, "volume=%d\n", volume_percent());
	/* only while dimmed: 0 = the dim could not be seen (the level is at
	 * the floor already), so Auto-sleep gives no visible warning */
	if (dimmed)
		fprintf(f, "dim_visible=%d\n", dim_visible);
}

/* the current settings, for the frontend's Display page */
static void display_state_write(void)
{
	write_atomic(DISPLAY_STATE, DISPLAY_STATE_TMP, display_state_text, NULL);
}

struct state_level {
	int *out;
	int found;
};

static void state_level_take(const char *key, char *value, void *arg)
{
	struct state_level *s = arg;
	long v;

	if (strcmp(key, "brightness") || parse_num(value, &v))
		return;
	if (v < BL_MIN || v > BL_MAX)
		return;		/* not a level we wrote: ignore it */
	*s->out = (int)v;
	s->found = 1;
}

/* the user's brightness from the last state file (it survives a restart of
 * this program that leaves /run alone); 0 = ok */
static int state_brightness(int *out)
{
	struct state_level s = { out, 0 };

	for_each_key(DISPLAY_STATE, state_level_take, &s);
	return s.found ? 0 : -1;
}

/* Read and apply /run/x7-display.req. The frontend renames a complete file
 * into place. We claim it the same way (rename to .taken) before reading, so
 * a request that arrives while we read is a new file and stays for the next
 * tick. Reading stops at REQUEST_MAX bytes; unknown keys and lines are
 * ignored, and every value is clamped. app: x7-sandbox's file for a boxed
 * app, from which only brightness and active count. */
static void display_request_file(double now, const char *req, const char *taken,
				 int app)
{
	char line[128];
	struct stat st;
	long v;
	int fd, changed = 0, total = 0;
	FILE *f;

	/* one stat per 0.5 s tick: the file is almost always absent */
	if (stat(req, &st) || !S_ISREG(st.st_mode))
		return;
	if (rename(req, taken))
		return;
	/* read what we claimed */
	fd = open(taken, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0) {
		unlink(taken);
		return;
	}
	if (fstat(fd, &st) || !S_ISREG(st.st_mode)) {
		close(fd);
		unlink(taken);
		return;
	}
	f = fdopen(fd, "r");
	if (!f) {
		close(fd);
		unlink(taken);
		return;
	}
	while (total < REQUEST_MAX && fgets(line, sizeof(line), f)) {
		size_t len = strlen(line);
		char *value;

		total += (int)len;
		if (len == sizeof(line) - 1 && line[len - 1] != '\n') {
			int c;		/* over-long line: drop the rest of it */

			while (total < REQUEST_MAX && (c = fgetc(f)) != EOF && c != '\n')
				total++;
			continue;
		}
		line[strcspn(line, "\r\n")] = 0;
		if ((value = value_of(line, "active"))) {
			/* not in standby: a program that reads the pad
			 * sends it on a timer too, and only a real key or
			 * standby=0 may wake the console */
			if (!parse_num(value, &v) && v == 1 && !standby)
				activity_at(now);
			continue;
		}
		if (app && !value_of(line, "brightness"))
			continue;	/* the only other thing an app may ask */
		if ((value = value_of(line, "brightness"))) {
			if (parse_num(value, &v))
				continue;
			if (v < BL_MIN)
				v = BL_MIN;
			if (v > BL_MAX)
				v = BL_MAX;
			/* in standby the level is kept for the wake-up;
			 * the screen stays dark */
			if (bl_level != (int)v) {
				bl_level = (int)v;
				if (bl_ready && !standby)
					bl_write(bl_level);
				dimmed = 0;
				dimmed_at = 0;
				bl_save_at = now + 3;
				changed = 1;
				say(C_SYS, "Brightness set to %d%% (%s)", bl_percent(bl_level),
				    app ? "app" : "Settings");
			} else if (dimmed) {	/* same level, but bring it back */
				dimmed = 0;
				dimmed_at = 0;
				if (bl_ready && !standby)
					bl_write(bl_level);
				changed = 1;
			}
			idle_since = now;	/* the user is here */
		} else if ((value = value_of(line, "dim_after_s"))) {
			if (parse_num(value, &v))
				continue;
			v = timer_clamp(v);
			if (dim_after != (int)v) {
				dim_after = (int)v;
				disp_save_at = now + 3;
				changed = 1;
			}
			idle_since = now;
		} else if ((value = value_of(line, "off_after_s"))) {
			if (parse_num(value, &v))
				continue;
			v = sleep_clamp(v);
			if (v < 0)	/* below the one minute minimum: ignored */
				continue;
			if (off_after != (int)v) {
				off_after = (int)v;
				disp_save_at = now + 3;
				changed = 1;
			}
			idle_since = now;
		} else if ((value = value_of(line, "off_after_standby_s"))) {
			if (parse_num(value, &v))
				continue;
			v = sleep_clamp(v);
			if (v < 0)
				continue;
			if (off_after_standby != (int)v) {
				off_after_standby = (int)v;
				disp_save_at = now + 3;
				changed = 1;
			}
		} else if ((value = value_of(line, "low_warn_pct"))) {
			if (parse_num(value, &v) || !low_warn_ok(v))
				continue;
			if (low_warn_pct != (int)v) {
				low_warn_pct = (int)v;
				disp_save_at = now + 3;
				changed = 1;
			}
		} else if ((value = value_of(line, "use_standby"))) {
			if (parse_num(value, &v) || (v != 0 && v != 1))
				continue;
			if (use_standby != (int)v) {
				use_standby = (int)v;
				disp_save_at = now + 3;
				changed = 1;
			}
		} else if ((value = value_of(line, "standby"))) {
			/* an explicit request works with "Use standby" off
			 * too: it only decides what POWER and Auto-sleep do */
			if (parse_num(value, &v))
				continue;
			if (v == 1)
				standby_enter(now, "asked by the menu");
			else if (v == 0)
				standby_wake(now, "asked by the menu");
		}
	}
	fclose(f);
	unlink(taken);
	if (changed)
		display_state_write();
}

static void display_request(double now)
{
	display_request_file(now, DISPLAY_REQ, DISPLAY_TAKEN, 0);
	display_request_file(now, DISPLAY_REQ_APP, DISPLAY_TAKEN_APP, 1);
}

/* once the device is there: the saved level, else the bootloader's */
static void backlight_init(void)
{
	char buf[32];
	int v = bl_level;

	if (bl_ready || access(BACKLIGHT, W_OK))
		return;
	if (v < BL_MIN || v > BL_MAX) {
		v = -1;
		if (!read_file(BL_SAVED, buf, sizeof(buf)))
			v = atoi(buf);
		if (v < BL_MIN || v > BL_MAX) {
			v = read_file(BACKLIGHT, buf, sizeof(buf)) ? -1 : atoi(buf);
			if (v < BL_MIN || v > BL_MAX)
				v = 153;	/* the bootloader's level */
		}
	}
	bl_level = v;
	bl_now = -1;
	bl_write(bl_level);
	bl_ready = 1;
	say(C_SYS, "Backlight: %d%% (FN + VOL+/VOL- to change)", bl_percent(bl_level));
	display_state_write();
}

/* one line of /boot/x7game/display: what it holds wins, -1 stays when a
 * key is absent or its value is not usable */
static void display_saved_take(const char *key, char *value, void *arg)
{
	long n;
	int v;

	(void)arg;
	if (!strcmp(key, "dim_after_s")) {
		if (!parse_num(value, &n))
			dim_after = timer_clamp(n);
	} else if (!strcmp(key, "off_after_s")) {
		if (!parse_num(value, &n)) {
			v = sleep_clamp(n);
			if (v >= 0)
				off_after = v;
		}
	} else if (!strcmp(key, "off_after_standby_s")) {
		if (!parse_num(value, &n)) {
			v = sleep_clamp(n);
			if (v >= 0)
				off_after_standby = v;
		}
	} else if (!strcmp(key, "use_standby")) {
		if (!parse_num(value, &n) && (n == 0 || n == 1))
			use_standby = (int)n;
	} else if (!strcmp(key, "low_warn_pct")) {
		if (!parse_num(value, &n) && low_warn_ok(n))
			low_warn_pct = (int)n;
	}
}

/* the saved brightness and timers, before the backlight device exists. The
 * timers in /boot/x7game/display win; then the values in x7game.cfg; then
 * the built-in defaults. */
static void display_load(void)
{
	char line[128], old[32];
	int v;

	/* a leftover from before auto-sleep: it meant "make the screen dark",
	 * not "switch the console off", so it is only reported, never used */
	if (!conf_get("screen_off_after_s", old, sizeof(old)))
		say(C_SYS, "screen_off_after_s is no longer used; see dim_after_s and off_after_s");
	/* from a test image: POWER is now decided by use_standby */
	if (!conf_get("power_button", old, sizeof(old)))
		say(C_SYS, "power_button is no longer used; see use_standby");

	dim_after = -1;
	off_after = -1;
	off_after_standby = -1;
	use_standby = -1;
	low_warn_pct = -1;
	for_each_key(DISPLAY_SAVED, display_saved_take, NULL);
	if (off_after_standby < 0) {
		v = sleep_clamp(conf_num("off_after_standby_s", STANDBY_OFF_DEFAULT, 0, TIMER_MAX));
		off_after_standby = v < 0 ? STANDBY_OFF_DEFAULT : v;
	}
	/* off unless asked for: switching off saves more battery than standby,
	 * and the console starts quickly */
	if (use_standby < 0)
		use_standby = conf_num("use_standby", 0, 0, 1);
	if (low_warn_pct < 0) {
		low_warn_pct = conf_num("low_warn_pct", LOW_WARN_DEFAULT, 0, 20);
		if (!low_warn_ok(low_warn_pct))
			low_warn_pct = LOW_WARN_DEFAULT;
	}
	if (dim_after < 0)
		dim_after = timer_clamp(conf_num("dim_after_s", DIM_DEFAULT, 0, TIMER_MAX));
	if (off_after < 0) {
		char value[32], *end;
		long n = 0;

		off_after = 0;
		if (!conf_get("off_after_s", value, sizeof(value)) && value[0]) {
			n = strtol(value, &end, 10);
			if (!*end) {
				if (n > 0 && n < SLEEP_MIN) {
					say(C_SYS, "off_after_s=%ld is below 60 s: ignored (0 = never)", n);
					n = 0;
				} else {
					n = sleep_clamp(n);
					if (n < 0)
						n = 0;
				}
				off_after = (int)n;
			}
		}
	}
	dim_level = conf_num("dim_level", 20, 0, BL_MAX);
	if (dim_level < BL_MIN)
		dim_level = BL_MIN;
	/* lower only once the panel was seen to show it (0 would be dark) */
	dim_floor = conf_num("dim_floor", BL_MIN, 1, BL_MAX);

	/* a restarted monitor must not take the dimmed level for the user's
	 * one: the state file holds the user's level, then the saved file */
	if (bl_level < 0 && !state_brightness(&v))
		bl_level = v;
	if (bl_level < 0 && !read_file(BL_SAVED, line, sizeof(line))) {
		v = atoi(line);
		if (v >= BL_MIN && v <= BL_MAX)
			bl_level = v;
	}
	if (bl_level < 0 && !read_file(BACKLIGHT, line, sizeof(line))) {
		v = atoi(line);
		if (v >= BL_MIN && v <= BL_MAX)
			bl_level = v;
	}
	/* only with a real level: a guessed one would win over the saved
	 * brightness if this program restarts before the panel appears */
	if (bl_level >= 0)
		display_state_write();
}

/* --------------------------------------- volume/brightness overlay */

/*
 * On every VOL+/- and FN+VOL+/- step we publish what changed for the pill
 * the frontend and the emulators draw. /run/x7-overlay.state (temporary file
 * and rename) holds
 *   seq=<n>              counts up with every step
 *   kind=volume|brightness
 *   percent=<0..100>
 * Rolling the volume also updates volume= in /run/x7-display.state; the
 * Display page shows its own slider, so a brightness request does not make
 * an overlay event.
 *
 * While a game runs (/run/x7-emu.info exists) one line goes to the emulator's
 * stdin FIFO /run/x7-emu.cmd, which x7-launch made and the emulator opened:
 *   X7_OSD <volume|brightness> <percent>
 * The FIFO is opened O_NONBLOCK and never created here: a missing FIFO or a
 * stopped emulator must never hold up a key, POWER included. If the pipe is
 * full the line stays pending, coalesced with newer steps, and is retried on
 * the next 0.5 s tick, so the last value arrives without blocking.
 */
static const char *const overlay_name[] = { "volume", "brightness" };
static unsigned long overlay_seq;
static int overlay_pending;
static enum overlay_kind overlay_kind;
static int overlay_percent;

/* the same mapping as the frontend's Display page: 0..100 over 10..255 */
static int brightness_percent(int level)
{
	int p = ((level - BL_MIN) * 100 + (BL_MAX - BL_MIN) / 2) /
		(BL_MAX - BL_MIN);

	return p < 0 ? 0 : p > 100 ? 100 : p;
}

static void overlay_state_text(FILE *f, const void *arg)
{
	(void)arg;
	fprintf(f, "seq=%lu\nkind=%s\npercent=%d\n",
		overlay_seq, overlay_name[overlay_kind], overlay_percent);
}

static void overlay_state_write(void)
{
	write_atomic(OVERLAY_STATE, OVERLAY_STATE_TMP, overlay_state_text, NULL);
}

static int emu_running(void)
{
	return access(EMU_INFO, F_OK) == 0;
}

/* One line to the running emulator: 0 = sent or nobody to send it to (no
 * game, no FIFO, a broken pipe: it is dropped), 1 = the pipe is full, try
 * again on the next tick. Never blocks. */
static int emu_cmd_send(const char *line)
{
	struct stat st;
	int fd, n, len = (int)strlen(line);

	if (!emu_running())
		return 0;	/* nothing to show it */
	/* no O_CREAT: without a FIFO there is no emulator to talk to;
	 * O_NOFOLLOW + the S_ISFIFO check keep a planted file or link from
	 * being written */
	fd = open(EMU_CMD, O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return 0;
	if (fstat(fd, &st) || !S_ISFIFO(st.st_mode)) {
		close(fd);
		return 0;
	}
	n = write(fd, line, len);
	close(fd);
	return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
}

static void overlay_flush(void)
{
	char line[OVERLAY_LINE_MAX];

	if (!overlay_pending)
		return;
	snprintf(line, sizeof(line), "X7_OSD %s %d\n",
		 overlay_name[overlay_kind], overlay_percent);
	/* full pipe: kept (a newer step replaces it) and retried next tick */
	overlay_pending = emu_cmd_send(line);
}

static void overlay_publish(enum overlay_kind kind, int percent)
{
	overlay_kind = kind;
	overlay_percent = percent;
	overlay_seq++;
	overlay_state_write();
	overlay_pending = 1;
	overlay_flush();
}

/* the last sequence number survives a restart of this program that leaves
 * /run alone, so the frontend never sees the count go backwards */
static void overlay_state_take(const char *key, char *value, void *arg)
{
	long n;

	(void)arg;
	if (!strcmp(key, "seq") && !parse_num(value, &n) && n >= 0)
		overlay_seq = (unsigned long)n;
}

static void overlay_load(void)
{
	for_each_key(OVERLAY_STATE, overlay_state_take, NULL);
}

static void brightness_step(int up)
{
	if (!bl_ready) {
		say(C_BTN, "FN+VOL%c: brightness not ready yet, a second or two after power-on (the press is ignored)",
		    up ? '+' : '-');
		return;
	}
	bl_level += up ? BL_STEP : -BL_STEP;
	if (bl_level > BL_MAX)
		bl_level = BL_MAX;
	if (bl_level < BL_MIN)
		bl_level = BL_MIN;
	bl_write(bl_level);
	dimmed = 0;
	bl_save_at = uptime() + 3;	/* one SD card write per adjustment */
	display_state_write();
	overlay_publish(OV_BRIGHTNESS, brightness_percent(bl_level));
	say(C_BTN, "FN+VOL%c  (brightness %d%%)", up ? '+' : '-', bl_percent(bl_level));
}

/* a button or stick moved: the idle timers start again, a dimmed screen comes
 * back. The press itself still reaches the game: the devices are not grabbed. */
static void activity_at(double now)
{
	/* the power-off is under way: a button then must not light the screen
	 * the POWER press has made dark */
	if (powering_off)
		return;
	if (standby) {
		standby_wake(now, "input");
		return;
	}
	idle_since = now;
	if (bl_ready && (dimmed || bl_now != bl_level)) {
		bl_write(bl_level);
		if (dimmed) {
			dimmed = 0;
			dimmed_at = 0;
			display_state_write();
		}
	}
}

static void activity(void)
{
	activity_at(uptime());
}

/* put the screen at the dim level and remember when, so a sleep that is due
 * at the same time still leaves a visible warning first */
static void dim_now(double now)
{
	/* A level at or below the dim level still dims, to half, or the
	 * warning before Auto-sleep would not show; never below dim_floor
	 * (BL_MIN unless x7game.cfg says less: the PWM rounds a low level
	 * to a few ticks, or none, and a black screen would make the POWER
	 * press meant to wake it a switch-off). A dim too small to see is
	 * still a dim: dim_visible=0 tells the frontend to say so. */
	int level = dim_level < bl_level ? dim_level : bl_level / 2;

	if (level < dim_floor)
		level = dim_floor;
	if (level > bl_level)
		level = bl_level;
	dim_visible = bl_level - level >= DIM_SEEN;
	dimmed = 1;
	dimmed_at = now;
	bl_write(level);
	display_state_write();
	if (dim_visible)
		say(C_SYS, "Screen dimmed (idle); any button brings it back");
	else
		say(C_SYS, "Idle: the screen is too dark to dim visibly (level %d, floor %d)",
		    bl_level, dim_floor);
}

static void backlight_tick(double now)
{
	double idle;
	int dim_in;

	display_request(now);
	/* save even before the backlight device is there: a timer change must
	 * not be lost just because the panel is late */
	if (bl_save_at && now >= bl_save_at)
		bl_save();
	if (disp_save_at && now >= disp_save_at)
		display_save();
	if (!bl_ready) {
		backlight_init();
		if (!bl_ready)
			return;
	}
	if (standby_tick(now))
		return;		/* dark and waiting: no dim, no idle timers */
	idle = now - idle_since;
	/* on the charger, or the computer has X7DATA (Transfer files): no
	 * dimming, no sleep */
	if (dc_online == 1 || access(USB_TRANSFER, F_OK) == 0) {
		/* the idle clock stops here; otherwise a long charge would
		 * count as idle and switch the console off the moment the
		 * cable is pulled */
		idle_since = now;
		if (dimmed) {
			dimmed = 0;
			dimmed_at = 0;
			bl_write(bl_level);
			display_state_write();
		}
		return;
	}
	dim_in = dim_threshold();
	if (off_after && idle >= off_after) {
		/* never go dark straight from full brightness: if the sleep
		 * time was reached without a dim (a long stall, or no auto-dim),
		 * dim now and come back 10 s later */
		if (!dimmed) {
			dim_now(now);
			return;
		}
		if (now - dimmed_at < 10)
			return;
		if (!use_standby) {
			if (!auto_off_held(now))
				power_off("Auto-sleep");
			return;
		}
		/* refused (an update is being written...): stay dimmed and
		 * look again a little later, not every tick */
		if (now >= standby_retry_at && standby_enter(now, "Auto-sleep"))
			standby_retry_at = now + STANDBY_RETRY;
		return;
	}
	if (dim_in && idle >= dim_in && !dimmed)
		dim_now(now);
}

/* ---------------------------------------------------------- power off */

static void standby_resume(void);
static int proc_comm(pid_t pid, char *out, size_t len);
static char proc_state(pid_t pid);

/* One line of /run/x7-power-resume as a folder or entry: not empty, no
 * control character (it goes into a record and a command line), short
 * enough for the frontend's buffers. */
static int resume_line_ok(const char *s)
{
	size_t n = strlen(s);

	if (!n || n > 255)
		return 0;
	for (; *s; s++)
		if ((unsigned char)*s < 0x20 || *s == 0x7f)
			return 0;
	return 1;
}

/* The frontend's file while a game runs: the folder on line 1, the entry on
 * line 2 and the profile (main or child) on line 3 (docs/GAME-SWITCHER.md).
 * A damaged one - a missing or unknown profile too - is no reason to do
 * anything: 0 = all read and usable. */
static int power_resume_read(char *folder, size_t flen, char *entry, size_t elen,
			     char *profile, size_t plen)
{
	char buf[1024], *line[3], *p, *end;
	ssize_t n;
	size_t len;
	int fd, i;

	fd = open(POWER_RESUME, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0)
		return -1;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return -1;
	buf[n] = 0;
	for (i = 0, p = buf; i < 3; i++) {
		if (!p || !*p)
			return -1;
		end = strchr(p, '\n');
		if (end)
			*end = 0;
		line[i] = p;
		p = end ? end + 1 : NULL;
	}
	for (i = 0; i < 3; i++) {
		char *out = i == 2 ? profile : i ? entry : folder;
		size_t olen = i == 2 ? plen : i ? elen : flen;

		len = strlen(line[i]);
		while (len && line[i][len - 1] == '\r')	/* a file from a PC */
			line[i][--len] = 0;
		if (!resume_line_ok(line[i]) || len >= olen)
			return -1;
		memcpy(out, line[i], len + 1);
	}
	/* a profile this does not know is never guessed: the key would name a
	 * state of the wrong profile's saves */
	return strcmp(profile, "main") && strcmp(profile, "child") ? -1 : 0;
}

/* Is an emulator stopped by someone else? Standby's own stops were
 * continued by now (standby_resume()), so a stopped one is the FN menu's:
 * the frontend holds the game there, and it cannot answer a command - a
 * wait for it would only burn the seconds the game's own save needs. */
static int emu_stopped_elsewhere(void)
{
	char comm[16];
	DIR *d = opendir(PROC_DIR);
	struct dirent *e;
	int stopped = 0;

	if (!d)
		return 0;
	while (!stopped && (e = readdir(d))) {
		pid_t pid;

		if (e->d_name[0] < '0' || e->d_name[0] > '9')
			continue;
		pid = (pid_t)atoi(e->d_name);
		if (proc_comm(pid, comm, sizeof(comm)) ||
		    (strcmp(comm, "retroarch") && strcmp(comm, "pcsx4all") &&
		     strcmp(comm, "x7-files")))
			continue;
		stopped = proc_state(pid) == 'T';
	}
	closedir(d);
	return stopped;
}

/* Continue the emulators that are stopped. Only for the one case that is
 * ours: x7-position stopped them (--banner) and the power-off then did not
 * happen, so the game must run again. The caller knows nobody else stopped
 * them (emu_stopped_elsewhere() said no before x7-position ran). */
static void emu_continue_stopped(void)
{
	char comm[16];
	DIR *d = opendir(PROC_DIR);
	struct dirent *e;

	if (!d)
		return;
	while ((e = readdir(d))) {
		pid_t pid;

		if (e->d_name[0] < '0' || e->d_name[0] > '9')
			continue;
		pid = (pid_t)atoi(e->d_name);
		if (proc_comm(pid, comm, sizeof(comm)) ||
		    (strcmp(comm, "retroarch") && strcmp(comm, "pcsx4all") &&
		     strcmp(comm, "x7-files")))
			continue;
		if (proc_state(pid) == 'T')
			kill(pid, SIGCONT);
	}
	closedir(d);
}

static int position_ran;	/* x7-position was started for this power-off */

/* Wait for a child we started, at most s seconds. 1 = it finished, 0 = it
 * was killed (or a stop signal came). SIGCHLD is ignored, so the kernel
 * reaps the child itself and ECHILD is how waitpid says it is gone. */
static int wait_child(pid_t pid, double s)
{
	double until = uptime() + s;
	int i, r, status;

	for (;;) {
		r = waitpid(pid, &status, WNOHANG);
		if (r == pid || (r < 0 && errno == ECHILD))
			return 1;
		if (stopping || uptime() >= until)
			break;
		usleep(20000);
	}
	kill(pid, SIGKILL);
	for (i = 0; i < 40; i++) {	/* let it die: never a process left */
		r = waitpid(pid, &status, WNOHANG);
		if (r == pid || (r < 0 && errno == ECHILD))
			break;
		usleep(50000);
	}
	return 0;
}

/* POWER while a game runs: save its position and mark it for the next
 * start, before the power-off ends the game. It must never cost the game's
 * own save, which the power-off asks for next (SIGTERM) and which has to be
 * done before the hardware cuts the power, 7 s into the hold:
 *   - the screen is NOT darkened (a black screen reads as standby): the
 *     game goes on showing until x7-position has its picture and the state,
 *     then stops the emulator and draws "SAVING YOUR PLACE..." and
 *     "TURNING OFF..." over the last frame (--banner);
 *   - a game another program stopped (the FN menu) cannot answer, and a
 *     state of it would be the menu's frame anyway: nothing is saved;
 *   - the whole step is bounded by POSITION_WAIT s; a save that hangs is
 *     killed and the console switches off anyway.
 * Without the frontend's file (power_resume off, or no game) nothing
 * happens at all. */
static void position_save_for_power(void)
{
	char folder[256], entry[256], profile[16];
	char *argv[] = { POSITION_BIN, "save", "--profile", profile,
			 "--wait-ms", POSITION_WAIT_MS, "--banner", folder, entry, "--boot",
			 NULL };
	pid_t pid;
	double t0;

	if (access(POWER_RESUME, F_OK))
		return;		/* power_resume off, or no game: as before */
	/* the file is there, so a position was meant: say why there is none
	 * (the events log goes into the bug report) */
	if (!emu_running()) {
		say(C_POWER, "POWER: no position saved: no game is running");
		return;
	}
	if (power_resume_read(folder, sizeof(folder), entry, sizeof(entry),
			      profile, sizeof(profile))) {
		say(C_POWER, "POWER: no position saved: " POWER_RESUME
		    " is damaged or names no known profile");
		return;
	}
	if (emu_stopped_elsewhere()) {
		say(C_POWER, "The game is held by the menu: no position saved");
		return;
	}
	say(C_POWER, "Saving the game's position (%s / %s, profile %s)",
	    folder, entry, profile);
	t0 = uptime();
	/* The first sign the press was taken, at once - a save that hangs
	 * would otherwise show nothing until the 4 s are over, and POWER is
	 * held on towards the hardware cut-off at 7 s. Dimmed, not black (black
	 * reads as standby; the game and then the bar stay readable): the
	 * picture is read from the frame buffer's memory, which the backlight
	 * does not touch. power_off_undo() lights it again. */
	if (bl_ready) {
		int dim = bl_level * 3 / 10;

		bl_write(dim < BL_MIN ? BL_MIN : dim < bl_level ? dim : bl_level);
	}
	position_ran = 1;
	pid = run_detached(argv);
	if (pid < 0) {
		say(C_POWER, "Could not start %s: %s", POSITION_BIN, strerror(errno));
		return;
	}
	/* (the child's exit status is not ours to read - SIGCHLD is ignored;
	 * x7-position says in X7DATA's system/logs/switcher.log whether it
	 * saved, and why not) */
	if (wait_child(pid, POSITION_WAIT))
		say(C_POWER, "x7-position finished after %.1f s (its own line in "
		    "the switcher log says whether it saved)", uptime() - t0);
	else
		say(C_POWER, "Saving the position took too long: stopped it");
}

static void power_off_undo(void);
static const char *standby_busy(void);

/* save: the game's position first (position_save_for_power); not on the
 * critical-battery power-off, which must not spend a second */
static void power_off_with(const char *why, int save)
{
	char *argv[] = { "/sbin/poweroff", NULL };
	int fd;

	if (powering_off)
		return;
	powering_off = 1;
	/* A game paused in standby must run again to save: the power-off
	 * script sends it SIGTERM, which a stopped process only keeps
	 * pending. The screen stays dark and the sound off. */
	if (standby)
		standby_resume();
	/* POWER with "power_resume": the frontend left the game to come back
	 * to, so it is saved now, while it still runs - the power-off ends it
	 * below. This is the only card write of the power-off: its own bound
	 * keeps a stuck save from holding the console on. */
	fd = open(POWER_OFF_MARK, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	if (fd >= 0)
		close(fd);
	if (save)
		position_save_for_power();
	/* Nothing else to the card here, not even a level or timer changed just
	 * before: init stops us after starting the power-off, and the
	 * SIGTERM exit (monitor_stop) writes them then. A slow card must not
	 * delay the POWER key or the low-battery cutoff. */
	say(C_POWER, "%s: turning off. Goodbye!", why);
	if (run_detached(argv) < 0) {
		int err = errno;

		power_off_undo();
		say(C_POWER, "Could not start %s: %s", argv[0], strerror(err));
		return;
	}
	power_off_at = power_off_first = uptime();
}

/* The power-off was not carried out (it could not start, or init ignored
 * it): the console stays on, so it must not stay dark, and the next try
 * may go ahead. */
static void power_off_undo(void)
{
	powering_off = 0;
	power_off_at = 0;
	unlink(POWER_OFF_MARK);
	idle_since = uptime();
	/* x7-position stopped the game to draw its bar: it runs again (the
	 * power-off that would have ended it did not happen) */
	if (position_ran)
		emu_continue_stopped();
	position_ran = 0;
	if (bl_ready && !standby) {
		dimmed = 0;
		dimmed_at = 0;
		bl_write(bl_level);
	}
}

/* every 0.5 s: a power-off that init never acted on. While the card is being
 * written (rcK waits for a repair, S90x7games) it is not late: the time
 * counts from when that was last seen, and the mark stays - up to
 * POWER_OFF_BUSY_MAX, then it is late like any other. */
static void power_off_watch(double now)
{
	static double looked;

	if (!powering_off || power_off_at <= 0)
		return;
	if (now - looked >= 1 || now < looked) {
		looked = now;
		if (now - power_off_first < POWER_OFF_BUSY_MAX &&
		    standby_busy())
			power_off_at = now;
	}
	if (now - power_off_at < POWER_OFF_WATCH)
		return;
	say(C_POWER, "The power-off did not happen within %d s: the screen is back", POWER_OFF_WATCH);
	power_off_undo();
}

static void power_off(const char *why)
{
	power_off_with(why, 1);
}

/* ------------------------------------------------------------ standby */

/*
 * Standby is not a kernel suspend (this SoC has none that comes back, and
 * the clock would stop): the system stays up, so the clock and the play-time
 * counters keep running. Going in, in this order:
 *   1. the backlight goes to 0 (at once, so the press feels answered);
 *   2. the input devices are grabbed, so the button that wakes the console
 *      reaches neither the game nor the frontend;
 *   3. the mixer goes to 0, which also switches the speaker amp off, before
 *      the game stops, so the speaker does not pop on a half-played buffer;
 *   4. RetroArch / PCSX4All get SIGSTOP, a user app's whole process group
 *      too. A game that is already stopped (the in-game menu holds it) is
 *      left alone and stays the menu's.
 * Any button, a stick, POWER, active=1 or standby=0 wakes it in the reverse
 * order: SIGCONT, the mixer back, the backlight back. The grab is let go
 * when the waking key is released.
 *
 * What was paused and the mixer level are also kept in /run, so a monitor
 * that died in standby and is started again by init lets the game go on.
 * Standby is refused while an update is being installed or X7DATA is being
 * checked: both write the card for minutes, and a dark screen invites a
 * power cut. Holding POWER for 7 s still cuts the power in hardware.
 */
struct paused {
	pid_t pid;
	int group;		/* the signal went to the process group */
	char comm[16];
};
static struct paused paused[PAUSED_MAX];
static int npaused;
static int standby_volume = -1;	/* the mixer level to put back; -1 = not muted */
static int grabbed;		/* we hold the input devices */
static double ungrab_at;	/* let them go at the latest then; 0 = no limit */
#define GRAB_WAIT_MAX	3	/* a key held at standby: grabbed anyway after this */
static double grab_force_at;	/* then; 0 = nothing waits */

/* PROC_DIR/<pid>/<name> into buf; the byte count, -1 = not there */
static ssize_t proc_read(pid_t pid, const char *name, char *buf, size_t len)
{
	char path[128];
	ssize_t n;
	int fd;

	snprintf(path, sizeof(path), PROC_DIR "/%d/%s", (int)pid, name);
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	n = read(fd, buf, len - 1);
	close(fd);
	if (n < 0)
		return -1;
	buf[n] = 0;
	return n;
}

static int proc_comm(pid_t pid, char *out, size_t len)
{
	if (proc_read(pid, "comm", out, len) <= 0)
		return -1;
	out[strcspn(out, "\n")] = 0;
	return 0;
}

/* 'T' = stopped, 'Z' = dead...; 0 = gone */
static char proc_state(pid_t pid)
{
	char buf[512], *s;

	if (proc_read(pid, "status", buf, sizeof(buf)) <= 0)
		return 0;
	s = strstr(buf, "State:");
	if (!s)
		return 0;
	s += 6;
	return s[strspn(s, " \t")];
}

static const char *base_name(const char *path)
{
	const char *s = strrchr(path, '/');

	return s ? s + 1 : path;
}

/* Is something running that must not be left with a dark screen? A script
 * shows as "/bin/sh /usr/sbin/x7-update ...", so the first two words are
 * looked at. Only run when standby is asked for, never on a tick. */
static const char *standby_busy(void)
{
	static const char *const repair[] = {
		"x7-datarepair", "fsck.fat", "fsck.vfat", "fsck.exfat",
		"mkfs.fat", "mkfs.vfat", "mkfs.exfat", NULL
	};
	const char *why = NULL;
	DIR *d = opendir(PROC_DIR);
	struct dirent *e;

	if (!d)
		return NULL;
	while (!why && (e = readdir(d))) {
		char cmd[512], *arg[3] = { NULL, NULL, NULL };
		ssize_t n, i;
		int k = 0, j;

		if (e->d_name[0] < '0' || e->d_name[0] > '9')
			continue;
		n = proc_read((pid_t)atoi(e->d_name), "cmdline", cmd, sizeof(cmd));
		if (n <= 0)
			continue;
		for (i = 0; i < n && k < 3; i += strlen(cmd + i) + 1)
			arg[k++] = cmd + i;
		for (j = 0; j < 2 && arg[j]; j++) {
			const char *b = base_name(arg[j]);
			int r;

			/* --status only prints */
			if (!strcmp(b, "x7-update") &&
			    !(arg[j + 1] && !strcmp(arg[j + 1], "--status"))) {
				why = "an update is being installed";
				break;
			}
			/* x7-bench (docs/PERF-HARNESS.md): a timed run or a
			 * transfer; --info, --list and --rm only print */
			if (!strcmp(b, "x7-bench") &&
			    !(arg[j + 1] && (!strcmp(arg[j + 1], "--info") ||
					     !strcmp(arg[j + 1], "--list") ||
					     !strcmp(arg[j + 1], "--rm")))) {
				why = "a benchmark is running";
				break;
			}
			for (r = 0; repair[r]; r++)
				if (!strcmp(b, repair[r]))
					break;
			if (repair[r]) {
				why = "X7DATA is being checked or repaired";
				break;
			}
		}
	}
	closedir(d);
	return why;
}

/* An automatic power-off (Auto-sleep, a long standby) waits while the card
 * is written for minutes: an update, or X7DATA's check run by the repair
 * screen or over the USB shell, gives no input, and the power-off would
 * kill it half-way. The screen stays as it is and it looks again every
 * STANDBY_RETRY s. POWER and the low-battery cutoff do not wait.
 * 1 = not now. */
static int auto_off_held(double now)
{
	const char *busy;

	if (now < standby_retry_at)
		return 1;
	busy = standby_busy();
	if (!busy) {
		auto_off_waiting = 0;
		return 0;
	}
	standby_retry_at = now + STANDBY_RETRY;
	if (!auto_off_waiting)
		say(C_POWER, "Auto-sleep: not turning off while %s", busy);
	auto_off_waiting = 1;
	return 1;
}

/* Is a key of the device down right now (the kernel's own key state, not
 * the events we have read)? code: that key, -1: any. 1 = down, 0 = up,
 * -1 = the device can't say. */
static int input_key_down(struct input *in, int code)
{
	unsigned long bits[KEY_LONGS];
	size_t i, b = 8 * sizeof(long);

	memset(bits, 0, sizeof(bits));
	if (ioctl(in->fd, EVIOCGKEY(sizeof(bits)), bits) < 0)
		return -1;
	if (code >= 0)
		return code <= KEY_MAX && (bits[code / b] >> (code % b)) & 1;
	for (i = 0; i < KEY_LONGS; i++)
		if (bits[i])
			return 1;
	return 0;
}

/* Take one device or give it back. Only what we took is given back. A
 * device another program holds (the frontend's in-game menu) says EBUSY:
 * its keys go to that program, which must ask for standby=0 itself. */
static void input_grab_one(struct input *in, int on)
{
	/* the jack only reports; the frontend may want to know */
	if (!strcmp(in->name, "R36S headphone jack"))
		return;
	if (on > 0 && !in->grabbed) {
		/* A key still down (the menu's A that chose Standby): taken
		 * now, its release would reach neither the frontend nor
		 * x7-padd, which would keep it held. Taken at that release
		 * (handle_event), still in standby, or after GRAB_WAIT_MAX s
		 * (on = 2: a key bit that stays down, a stuck key) */
		if (on == 1 && input_key_down(in, -1) == 1) {
			in->grab_wait = 1;
			return;
		}
		in->grab_wait = 0;
		if (ioctl(in->fd, EVIOCGRAB, 1) == 0)
			in->grabbed = 1;
		else
			say(C_SYS, "Standby: %s is not ours (%s): its keys do not wake the console here",
			    in->name, strerror(errno));
	} else if (!on) {
		in->grab_wait = 0;
		if (in->grabbed) {
			ioctl(in->fd, EVIOCGRAB, 0);
			in->grabbed = 0;
		}
	}
}

static void inputs_grab(int on)
{
	int i;

	for (i = 0; i < ninputs; i++)
		input_grab_one(&inputs[i], on);
	grabbed = on;
	ungrab_at = 0;
}

/* standby: the devices still waiting for a key's release are taken anyway
 * once GRAB_WAIT_MAX s have passed (a key bit that never goes up) */
static void inputs_grab_late(double now)
{
	int i;

	if (!grab_force_at || now < grab_force_at)
		return;
	grab_force_at = 0;
	for (i = 0; i < ninputs; i++)
		if (inputs[i].grab_wait) {
			say(C_SYS, "Standby: a key on %s is still down: taken anyway",
			    inputs[i].name);
			input_grab_one(&inputs[i], 2);
		}
}

/* a device that appears in standby is ours too (the slot may be an old
 * device's: nothing of its grab state stays) */
static void input_grab_new(struct input *in)
{
	in->grabbed = 0;
	in->grab_wait = 0;
	/* after the GRAB_WAIT_MAX s of standby nothing waits any more: a key
	 * down on a device that comes then is not waited for either */
	if (grabbed)
		input_grab_one(in, standby && !grab_force_at ? 2 : 1);
}

/* noted, not stopped yet: the recovery file is written first */
static void pause_note(pid_t pid, const char *comm, int group)
{
	struct paused *p;

	if (npaused >= PAUSED_MAX)
		return;
	if (proc_state(pid) == 'T') {
		say(C_SYS, "Standby: %s (%d) is already paused (the in-game menu?): left as it is",
		    comm, (int)pid);
		return;
	}
	p = &paused[npaused++];
	p->pid = pid;
	p->group = group;
	snprintf(p->comm, sizeof(p->comm), "%s", comm);
}

/* the emulators, whoever started them (x7-launch execs them, so they carry
 * their own names), and a user app, whose x7-sandbox leads its own process
 * group. The emulators share the frontend's group: only they are stopped. */
/* The user app x7-launch recorded, 0 = none. The file can outlive a crash
 * and the number be reused: only a live x7-sandbox counts, which is x7-launch
 * itself after its exec and stays the app's parent until it exits (also for
 * a root app). Its cmdline is one of two this accepts (a pid file beyond
 * them says nothing about what the number runs now): "x7-sandbox" itself,
 * or - when x7-launch was a process group leader and its child had to
 * start the session - the app's own entry under /share/apps (x7-sandbox
 * wrote the child's pid there). This is x7-launch's app_running and
 * S90x7games' copy (x7-launch: "THE rule for reading the file"). */
static pid_t app_pid_live(char *comm, size_t len)
{
	char buf[32], cmd[256];
	long v;

	if (read_file(APP_PID, buf, sizeof(buf)) || parse_num(buf, &v) || v <= 1)
		return 0;
	if (proc_read((pid_t)v, "cmdline", cmd, sizeof(cmd)) <= 0)
		return 0;
	if (strcmp(base_name(cmd), "x7-sandbox") &&
	    strncmp(cmd, "/share/apps/", sizeof("/share/apps/") - 1))
		return 0;
	if (proc_comm((pid_t)v, comm, len))
		return 0;
	return (pid_t)v;
}

static void standby_find(void)
{
	char comm[16];
	DIR *d = opendir(PROC_DIR);
	struct dirent *e;
	long v;

	npaused = 0;
	if (d) {
		while ((e = readdir(d))) {
			pid_t pid;

			if (e->d_name[0] < '0' || e->d_name[0] > '9')
				continue;
			pid = (pid_t)atoi(e->d_name);
			if (proc_comm(pid, comm, sizeof(comm)) ||
			    (strcmp(comm, "retroarch") && strcmp(comm, "pcsx4all") &&
			     strcmp(comm, "x7-files")))
				continue;
			pause_note(pid, comm, 0);
		}
		closedir(d);
	}
	v = app_pid_live(comm, sizeof(comm));
	if (v > 0)
		pause_note((pid_t)v, comm, getpgid((pid_t)v) == (pid_t)v);
}

/* SIGSTOP what standby_find() noted; 1 = one could not be stopped (it
 * left the list, so the recovery file must be written again) */
static int standby_stop(void)
{
	int i, n = 0, changed = 0;

	for (i = 0; i < npaused; i++) {
		if (kill(paused[i].group ? -paused[i].pid : paused[i].pid, SIGSTOP)) {
			changed = 1;
			continue;
		}
		paused[n++] = paused[i];
	}
	npaused = n;
	return changed;
}

/* only what we paused, and only if it is still the same program */
static void standby_resume(void)
{
	char comm[16];
	int i;

	for (i = 0; i < npaused; i++) {
		if (proc_comm(paused[i].pid, comm, sizeof(comm)) ||
		    strcmp(comm, paused[i].comm))
			continue;
		kill(paused[i].group ? -paused[i].pid : paused[i].pid, SIGCONT);
	}
	npaused = 0;
}

/* the level to put back after standby; -1 = leave the mixer alone (not
 * known, so it could not be put back: the paused game's stream runs dry
 * and the driver switches the amp off by itself) */
static int standby_mute_level(void)
{
	/* the card's own level (an app may have changed it), else ours */
	int v = volume_read();

	if (v >= 0)
		volume = v;
	else
		v = volume;
	return v > 0 ? v : -1;
}

/* 1 = it failed: nothing to put back, the recovery file must say so */
static int standby_mute(void)
{
	if (standby_volume < 0 || mixer_set(0) == 0)
		return 0;
	standby_volume = -1;
	return 1;
}

static void standby_unmute(void)
{
	if (standby_volume >= 0)
		mixer_set(standby_volume);
	standby_volume = -1;
}

static void standby_saved_text(FILE *f, const void *arg)
{
	int i;

	(void)arg;
	fprintf(f, "volume=%d\n", standby_volume);
	for (i = 0; i < npaused; i++)
		fprintf(f, "pid=%d %d %s\n", (int)paused[i].pid, paused[i].group,
			paused[i].comm);
}

/* for a monitor started again while the console is in standby */
static void standby_save(void)
{
	write_atomic(STANDBY_SAVED, STANDBY_SAVED_TMP, standby_saved_text, NULL);
}

/* one line: the mixer level to put back, or a paused process (its pid, 1
 * when the signal went to its group, its name). Each one is checked on its
 * own: a damaged line costs only itself, so a bad pid line can not take
 * the volume back with it. */
static void standby_saved_take(const char *key, char *value, void *arg)
{
	long v;
	int pid, group;
	char comm[16];

	(void)arg;
	if (!strcmp(key, "volume")) {
		if (!parse_num(value, &v) && v >= 0 && v <= 255)
			standby_volume = (int)v;
	} else if (!strcmp(key, "pid") &&
		   sscanf(value, "%d %d %15s", &pid, &group, comm) == 3 &&
		   pid > 1 && npaused < PAUSED_MAX) {
		paused[npaused].pid = pid;
		paused[npaused].group = !!group;
		snprintf(paused[npaused].comm, sizeof(paused[0].comm), "%s", comm);
		npaused++;
	}
}

/* At start: a file left by a monitor that died in standby. Whatever it
 * paused goes on and the mixer comes back; the backlight is set by
 * backlight_init() as at every start. */
static void standby_recover(void)
{
	npaused = 0;
	standby_volume = -1;
	if (for_each_key(STANDBY_SAVED, standby_saved_take, NULL))
		return;
	say(C_SYS, "Standby was left on by the monitor before it stopped: the game goes on");
	standby_resume();
	standby_unmute();
	unlink(STANDBY_SAVED);
}

/* 0 = in standby now (or already was) */
static int standby_enter(double now, const char *why)
{
	const char *busy;
	int changed;

	if (standby)
		return 0;
	if (powering_off || !bl_ready)
		return -1;
	busy = standby_busy();
	if (busy) {
		say(C_SYS, "Standby not now: %s", busy);
		return -1;
	}
	standby = 1;
	standby_since = now;
	power_down_at = 0;
	dimmed = 0;
	dimmed_at = 0;
	bl_write(0);
	inputs_grab(1);
	grab_force_at = now + GRAB_WAIT_MAX;
	/* what is about to change goes to /run first: a monitor that dies
	 * half-way is started again and puts it back */
	standby_volume = standby_mute_level();
	standby_find();
	standby_save();
	changed = standby_mute();	/* before the stop: no pop */
	changed |= standby_stop();
	if (changed)
		standby_save();
	display_state_write();
	say(C_SYS, "Standby (%s): screen off, %d program(s) paused; any button wakes",
	    why, npaused);
	return 0;
}

static void standby_wake(double now, const char *why)
{
	if (!standby)
		return;
	standby_resume();
	standby_unmute();
	standby = 0;
	unlink(STANDBY_SAVED);
	idle_since = now;
	if (bl_ready)
		bl_write(bl_level);
	/* the grab goes with the waking key's release; a wake without a key
	 * (a request, a stick) has none, so a time limit lets it go too */
	if (grabbed)
		ungrab_at = now + 2;
	display_state_write();
	say(C_SYS, "Awake (%s)", why);
}

/* The monitor is stopping. Never leave a game stopped behind us. During
 * our own power-off that is all: lighting the screen and running the mixer
 * would only spend the short wait S00x7boot gives us. Otherwise init may be
 * starting us again, so the console wakes fully. */
static void standby_exit(void)
{
	if (!standby)
		return;
	if (powering_off) {
		standby_resume();
		return;
	}
	standby_wake(uptime(), "the monitor is stopping");
}

/* every 0.5 s; 1 = in standby (the caller does nothing else) */
static int standby_tick(double now)
{
	if (grabbed && !standby && ungrab_at && now >= ungrab_at)
		inputs_grab(0);
	if (!standby)
		return 0;
	inputs_grab_late(now);
	/* on the charger it may stay in standby: the count to the power-off
	 * starts when the cable is pulled. So while the computer has X7DATA
	 * (a POWER press darkens the screen; the copy goes on) */
	if (dc_online == 1 || access(USB_TRANSFER, F_OK) == 0)
		standby_since = now;
	else if (off_after_standby && now - standby_since >= off_after_standby &&
		 !auto_off_held(now))
		power_off("Auto-sleep: a long standby");
	return 1;
}

/* POWER as the devices have it now: 1 down, 0 up, -1 not every device
 * can say (then the timer alone decides, as before) */
static int power_key_state(void)
{
	int i, r, all = 1;

	for (i = 0; i < ninputs; i++) {
		r = input_key_down(&inputs[i], KEY_POWER);
		if (r == 1)
			return 1;
		if (r < 0)
			all = 0;
	}
	return ninputs && all ? 0 : -1;
}

/* POWER held down long enough: turn off, released or not */
static void power_tick(double now)
{
	/* "now >= power_down_at + POWER_HOLD", the very sum the main loop
	 * sleeps until: "now - power_down_at >= POWER_HOLD" can round to just
	 * under POWER_HOLD for some uptimes (about 1 in 30,000) and miss the
	 * deadline it was woken for */
	if (power_down_at > 0 && now >= power_down_at + POWER_HOLD) {
		/* The time may include a stall of ours (the mixer when a
		 * press woke the console) with the release still unread: if
		 * the key is up, it was a press, not a hold. Its release (if
		 * it comes) decides as for a short press. */
		if (power_key_state() == 0) {
			power_down_at = 0;
			power_let_go = 1;
			return;
		}
		power_down_at = 0;
		power_woke = 0;
		say(C_BTN, "POWER held %.1f s", POWER_HOLD);
		power_off("Power button");
	}
}

/* the axes that mean "the user moved something": the sticks and the hat of
 * a USB pad or another raw device */
static int axis_index(unsigned int code)
{
	int i;

	for (i = 0; i < 8; i++)
		if (code == abs_axes[i])
			return i;
	return -1;
}

/* A stick further than about a quarter of its range from where it rests, or
 * any hat change, counts as input. The rest value and range come from
 * add_input(), which reads them when the device is opened, so the value can
 * not have moved yet; the first event reads them only if that failed. A
 * trigger rests at its minimum and a stick in the middle, so measuring from
 * the device's own rest value keeps a noisy trigger from counting. A value
 * that repeats is ignored, so a resting axis cannot keep the screen awake by
 * itself. */
static void abs_activity(struct input *in, unsigned int code, int value)
{
	struct input_absinfo info;
	int i = axis_index(code);
	long long range, dead;

	if (i < 0)
		return;
	if (!in->abs_seen[i]) {
		/* fallback only: add_input() normally read this at rest */
		if (i < STICK_AXES && ioctl(in->fd, EVIOCGABS(code), &info) == 0) {
			abs_set_info(in, i, &info);
		} else {
			struct input_absinfo fallback = {
				.minimum = i < STICK_AXES ? -32768 : -1,
				.maximum = i < STICK_AXES ? 32767 : 1,
				.value = 0,
			};

			abs_set_info(in, i, &fallback);
		}
	}
	if (value == in->abs_last[i])
		return;
	in->abs_last[i] = value;
	/* full 32-bit ranges do not fit in an int */
	range = (long long)in->abs_max[i] - in->abs_min[i];
	dead = range / 4;
	if (llabs((long long)value - in->abs_rest[i]) > dead)
		activity();
}

/* The console's own key devices: the one whose key bitmap has VOL+/- (the
 * DT's r36s-keys, which has FN and POWER too), or the DT's console key
 * devices by name. Only their BTN_MODE is FN: a USB pad's guide button is
 * the same code, and held down it must not turn VOL+/- into the screen
 * brightness. x7-sandbox tells a pad from these devices by the same keys. */
static int console_keys(const struct input *in)
{
	return in->vol_keys || !strcmp(in->name, "r36s-keys") ||
	       !strcmp(in->name, "serializer-keys");
}

static void handle_event(struct input *in, const struct input_event *ev)
{
	const char *name;

	if (ev->type == EV_SW && ev->code == SW_HEADPHONE_INSERT) {
		report_headphones(ev->value, 0);
		return;
	}
	if (ev->type == EV_ABS) {
		abs_activity(in, ev->code, ev->value);
		return;
	}
	if (ev->type != EV_KEY)
		return;
	name = key_name(ev->code);
	if (ev->code == BTN_MODE && console_keys(in))
		fn_held = ev->value != 0;
	/* the waking key is let go: the game and the frontend may have the
	 * buttons again (they never saw its press) */
	if (grabbed && !standby && ev->value == 0)
		inputs_grab(0);
	if (standby) {
		/* a key let go is not a wake-up: it was held from before.
		 * A device left free for it is taken once its last key is up */
		if (ev->value == 0) {
			if (in->grab_wait)
				input_grab_one(in, 1);
			return;
		}
		/* The button that asked for standby (or was down when it began)
		 * is still held: its auto-repeat must not wake it, or every
		 * menu-entered standby would come straight back. Below this
		 * point the value is 1. */
		if (ev->value == 2)
			return;
		/* the press only wakes; holding POWER on still switches off */
		if (ev->code == KEY_POWER && ev->value == 1) {
			power_down_at = uptime();
			power_woke = 1;
			power_let_go = 0;
		}
		/* only the keys below the PIN wheel does not use are named */
		say(C_BTN, "%s pressed: waking up",
		    ev->code == KEY_POWER || ev->code == KEY_VOLUMEUP ||
		    ev->code == KEY_VOLUMEDOWN || ev->code == BTN_MODE ?
		    name : "a button");
		standby_wake(uptime(), "button");
		return;
	}
	if (ev->value == 2) {		/* auto-repeat: the button is still held */
		activity();
		return;
	}
	activity();		/* presses and releases both count */
	if (ev->code == KEY_POWER) {
		/* Only a press seen while running counts: if the button is still
		 * held from switching on, the first event is its release. */
		if (ev->value == 1) {
			say(C_BTN, "POWER pressed");
			if (!use_standby) {	/* off on the press, no wait */
				power_off("Power button");
				return;
			}
			power_down_at = uptime();
			power_woke = 0;
			power_let_go = 0;
		} else if (ev->value == 0 && (power_down_at > 0 || power_let_go)) {
			/* found up before this was read: a short press */
			double held = power_let_go ? 0 : uptime() - power_down_at;

			power_down_at = 0;
			power_let_go = 0;
			if (power_woke) {	/* it woke the console: done */
				power_woke = 0;
				return;
			}
			/* decided on the release: until then it may still
			 * become a hold, which switches off */
			if (held < POWER_HOLD) {
				say(C_BTN, "POWER released after %.1f s: standby", held);
				standby_enter(uptime(), "Power button");
			}
		}
		return;
	}
	if (ev->code == KEY_VOLUMEUP || ev->code == KEY_VOLUMEDOWN) {
		if (ev->value == 1 && fn_held) {
			brightness_step(ev->code == KEY_VOLUMEUP);
		} else if (ev->value == 1) {
			volume_step(ev->code == KEY_VOLUMEUP);
			if (volume >= 0)
				say(C_BTN, "%s pressed  (volume %d%%)", name, (volume * 100 + 127) / 255);
			else
				say(C_BTN, "%s pressed", name);
		} else {
			say(C_BTN, "%s released", name);
		}
		return;
	}
	/* FN only: which game or navigation button was pressed is never
	 * logged, nor that one was (the presses between two moves of the PIN
	 * wheel would still count out the digit) */
	if (ev->code == BTN_MODE)
		say(C_BTN, "%s %s", name, ev->value ? "pressed" : "released");
}

/* --------------------------------------------------- battery and DC port */

static char stock_levels[256];	/* .../188184d0.power/stock_levels */
static int bat_samples[BAT_SAMPLES], bat_n, bat_i;
static int bat_shown = -1;	/* last percentage printed */
static int battery_off_level = BATTERY_OFF_DEFAULT;	/* read once at start; 0 = off */
static double critical_seconds = -1;	/* time spent at or below it; -1 = not low */
static double critical_last;		/* uptime of the last critical_tick() */

static int battery_level(void)
{
	char buf[128];
	char *s;

	if (!stock_levels[0] || read_file(stock_levels, buf, sizeof(buf)))
		return -1;
	s = strstr(buf, "battery=");
	return s ? atoi(s + 8) : -1;
}

/* percentage x10 from an averaged ADC level in tenths (straight line, like
 * the kernel). The boot page's battery line uses this very code, through
 * "x7-hwmon --battery-percent LEVEL", so the two can't differ. */
static int level_pct10(long avg10)
{
	long pct10 = (avg10 - LEVEL_EMPTY * 10) * 100 / (LEVEL_FULL - LEVEL_EMPTY);

	if (pct10 < 0)
		pct10 = 0;
	if (pct10 > 1000)
		pct10 = 1000;
	return (int)pct10;
}

/* the percentage shown for a percentage x10 (battery_tick's rounding) */
static int pct_shown(int pct10)
{
	return (pct10 + 5) / 10;
}

/* percentage x10 from the averaged ADC level */
static int battery_pct10(void)
{
	long sum = 0;
	int i;

	if (!bat_n)
		return (int)read_long(BATTERY_CAPACITY, -1) * 10;
	for (i = 0; i < bat_n; i++)
		sum += bat_samples[i];
	return level_pct10(sum * 10 / bat_n);
}

/* x7-hwmon --battery-percent LEVEL: the percentage the monitor would show
 * for that averaged level (x7-battery's, at power-on), for the boot page;
 * nothing and exit 2 for anything but a level 0..1000 */
static int battery_percent_cli(const char *arg)
{
	char *end;
	long v;

	errno = 0;
	v = strtol(arg, &end, 10);
	if (end == arg || *end || errno || v < 0 || v > 1000 || *arg < '0' || *arg > '9')
		return 2;
	printf("%d\n", pct_shown(level_pct10(v * 10)));
	return 0;
}

static const char *battery_status(void)
{
	static char status[32];

	if (read_file(BATTERY_STATUS, status, sizeof(status)))
		return "unknown";
	for (char *p = status; *p; p++)
		*p = tolower((unsigned char)*p);
	return status;
}

static void battery_tick(int initial)
{
	int level = battery_level(), pct10, shown;

	if (level > 0) {
		bat_samples[bat_i] = level;
		bat_i = (bat_i + 1) % BAT_SAMPLES;
		if (bat_n < BAT_SAMPLES)
			bat_n++;
	}
	pct10 = battery_pct10();
	if (pct10 < 0)
		return;
	shown = pct_shown(pct10);
	if (bat_shown < 0 || initial) {
		bat_shown = shown;
		if (initial)
			say(C_POWER, "Battery: %d%% (%s)", shown, battery_status());
		return;
	}
	/* print only real changes: at least 0.8 % away from what was shown */
	if (shown != bat_shown && abs(pct10 - bat_shown * 10) >= 8) {
		say(C_POWER, "Battery: %d%% (%s %d%%)", shown, shown > bat_shown ? "up from" : "down from",
		    bat_shown);
		bat_shown = shown;
	}
}

static void dc_report(int online, int initial)
{
	if (online)
		say(C_POWER, "DC port: %s -> charging", initial ? "charger connected" : "charger PLUGGED IN");
	else
		say(C_POWER, "DC port: %s -> running on battery", initial ? "empty" : "charger UNPLUGGED");
}

static void dc_tick(int initial)
{
	int online = (int)read_long("/sys/class/power_supply/charger/online", -1);

	if (online < 0)
		return;
	if (initial) {
		dc_online = dc_candidate = online;
		dc_report(online, 1);
		return;
	}
	/* two equal readings in a row (0.5 s apart) before reporting */
	if (online != dc_online) {
		if (online == dc_candidate) {
			dc_online = online;
			dc_report(online, 0);
			/* the charger shifts the level: start averaging again */
			bat_n = 0;
			bat_i = 0;
		}
		dc_candidate = online;
	} else {
		dc_candidate = online;
	}
}

/* battery_off_level from x7game.cfg, read once at start: empty, not a whole
 * number or outside 0..LEVEL_FULL means the default; 0 switches the
 * low-battery power-off off; 1..LEVEL_EMPTY would only switch it off too
 * (the battery never reads below LEVEL_EMPTY while the console runs), so it
 * means the default as well */
static void read_battery_off_level(void)
{
	char value[256], *end;
	long v;

	if (conf_get("battery_off_level", value, sizeof(value)))
		return;
	errno = 0;
	v = strtol(value, &end, 10);
	if (end == value || *end || errno || v < 0 || v > LEVEL_FULL) {
		say(C_POWER, "battery_off_level=%s is not a level from 0 to %d: using %d",
		    value, LEVEL_FULL, BATTERY_OFF_DEFAULT);
		return;
	}
	/* higher would switch off with a third of the charge left, or at
	 * once on a full battery (a typo like 170 for 130) */
	if (v > BATTERY_OFF_MAX) {
		say(C_POWER, "battery_off_level=%ld is above %d (about a third of the charge): using %d",
		    v, BATTERY_OFF_MAX, BATTERY_OFF_MAX);
		v = BATTERY_OFF_MAX;
	}
	/* a smaller number (a percentage, or a value copied from an older
	 * config) would silently leave only the boot check: once a game
	 * runs, the console would die with X7DATA dirty and no save */
	if (v > 0 && v <= LEVEL_EMPTY) {
		say(C_POWER, "battery_off_level=%ld is below %d (the console dies at about %d): using %d",
		    v, LEVEL_EMPTY + 1, LEVEL_EMPTY, BATTERY_OFF_DEFAULT);
		v = BATTERY_OFF_DEFAULT;
	}
	battery_off_level = (int)v;
}

/* power off cleanly before the battery runs out (not while charging); the
 * hardware itself dies at about level 128. One reading jumps by about
 * +-2 levels, so this uses the average of the stored samples (in tenths of a
 * level, both sides): it counts the time while the average is at or below
 * battery_off_level, and starts again only once the average is more than one
 * level above it.
 *
 * On the charger the driver says "Charging" whatever the battery does (it
 * knows only the cable and the level: patch 0005), but a weak supply under
 * a game's drain still lets it run down to the hardware limit with X7DATA
 * dirty. So there the count runs only while the average has kept falling
 * (see window_falling()): over the long window (TREND_N averages,
 * TREND_EVERY s apart) normally, and near the cutoff over the short one.
 * "Full" or a status that can't be read holds it back.
 *
 * Near the cutoff the long window is too slow: the reading runs a level or
 * so above the true charge there (the cable's voltage step), so the
 * hardware can die while the 5-min window is still filling. Once the
 * average is within a level of battery_off_level a shorter window (FAST_N
 * averages, FAST_EVERY s apart, a half-level fall) decides instead. A
 * supply that keeps the charge up lifts the average out of that zone
 * within the minute, which empties the short window: no cutoff while a
 * working charger tops the battery up. */
#define TREND_EVERY	30
#define TREND_N		11	/* 5 min */
#define TREND_DROP	10	/* one level */
#define TREND_NOISE	5	/* half a level: the 16-reading average's jitter */
#define TREND_SETTLE	60	/* s after the charger appears: its jump relaxes */
#define FAST_EVERY	15
#define FAST_N		7	/* 90 s */
#define FAST_DROP	5	/* half a level: at the cutoff that is already
				 * more than the 16-reading average's jitter */
static long trend[TREND_N];
static int trend_n;
static double trend_at;
static int trend_dc = -1;	/* dc_online at the last tick */
static double trend_from;	/* no trend samples before (the charger's jump) */
static long fast_trend[FAST_N];
static int fast_n;
static double fast_at;

/* one sample per window at most, and a stall (the monitor was held up)
 * starts the window again */
static void window_add(double now, long avg10, int every, int size, long *win,
    int *n, double *at)
{
	if (*n && now - *at < every)
		return;
	if (*n && now - *at > 3 * every)
		*n = 0;			/* a stall: the window starts again */
	if (*n == size) {
		memmove(win, win + 1, (size - 1) * sizeof(win[0]));
		(*n)--;
	}
	win[(*n)++] = avg10;
	*at = now;
}

/* the last three averages of the window at least drop below the first
 * three (a single reading on either side would be the noise), and none
 * above the start by more than TREND_NOISE */
static int window_falling(const long *win, int n, int size, int drop)
{
	long head, tail, top;
	int i;

	if (n < size)
		return 0;
	head = (win[0] + win[1] + win[2]) / 3;
	tail = (win[size - 3] + win[size - 2] + win[size - 1]) / 3;
	if (tail > head - drop)
		return 0;
	top = win[0] > win[1] ? win[0] : win[1];
	if (win[2] > top)
		top = win[2];
	for (i = 3; i < size; i++)
		if (win[i] > top + TREND_NOISE)
			return 0;
	return 1;
}

static void critical_tick_at(double now)
{
	long sum = 0, avg10;
	int i, n = 0;
	double elapsed = now - critical_last;

	critical_last = now;
	if (battery_off_level <= 0) {
		critical_seconds = -1;
		return;
	}
	for (i = 0; i < bat_n; i++)
		if (bat_samples[i] > 0) {
			sum += bat_samples[i];
			n++;
		}
	if (!n)
		return;
	avg10 = sum * 10 / n;
	/* the charger just came (or was there at start): its jump in the
	 * reading relaxes over the first minute, which is no fall */
	if (dc_online == 1 && trend_dc != 1) {
		trend_n = 0;
		fast_n = 0;
		trend_from = now + TREND_SETTLE;
	}
	trend_dc = dc_online;
	if (dc_online == 1) {
		const char *st = battery_status();

		if (strcmp(st, "charging") && strcmp(st, "discharging")) {
			critical_seconds = -1;	/* full, or not known */
			trend_n = 0;
			fast_n = 0;
			return;
		}
		/* no samples until the ring (restarted by dc_tick) is full
		 * again and the jump has settled */
		if (bat_n < BAT_SAMPLES || now < trend_from) {
			critical_seconds = -1;
			return;
		}
		window_add(now, avg10, TREND_EVERY, TREND_N, trend, &trend_n,
		    &trend_at);
		/* the short window only fills within a level of the cutoff;
		 * higher up a charger is clearly keeping up */
		if (avg10 <= (battery_off_level + 1) * 10L)
			window_add(now, avg10, FAST_EVERY, FAST_N, fast_trend,
			    &fast_n, &fast_at);
		else
			fast_n = 0;
		if (!window_falling(trend, trend_n, TREND_N, TREND_DROP) &&
		    !(avg10 <= battery_off_level * 10L &&
		    window_falling(fast_trend, fast_n, FAST_N, FAST_DROP))) {
			critical_seconds = -1;
			return;
		}
	} else {
		trend_n = 0;
		fast_n = 0;
	}
	if (avg10 <= battery_off_level * 10L) {
		if (critical_seconds < 0) {
			critical_seconds = 0;
			if (dc_online == 1)
				say(C_POWER, "Battery critically low (level %ld.%ld) and still falling on the charger: turning off in 30 s",
				    avg10 / 10, avg10 % 10);
			else
				say(C_POWER, "Battery critically low (level %ld.%ld): turning off in 30 s unless a charger is plugged in",
				    avg10 / 10, avg10 % 10);
		} else {
			critical_seconds += elapsed;
		}
		if (critical_seconds >= 30)
			/* no position: the game's own save is all it can
			 * afford, with the cells nearly empty */
			power_off_with("Battery critically low", 0);
	} else if (avg10 > (battery_off_level + 1) * 10L) {
		critical_seconds = -1;		/* clearly above it again */
	}
}

static void critical_tick(void)
{
	critical_tick_at(uptime());
}

/* ------------------------------------------------------- battery state */

/*
 * The Battery settings page reads /run/x7-battery.state. It holds one
 * key=value per line and is written through a temporary file and rename, so
 * a reader never sees half of it:
 *
 *   percent=87           the charge to show: the 16-sample average with a
 *                        phone-like 1 % hysteresis (down on battery, up on
 *                        the charger), -1 = not known
 *   percent_raw=86       the kernel's own single-sample capacity, for
 *                        diagnostics only, -1 = not readable
 *   charging=0|1         the battery is being charged right now
 *   charger=0|1          the DC port is powered
 *   minutes_left=214     running on battery: minutes to empty from the
 *                        drain of the last 10-30 min, -1 = not known yet
 *                        or more than a day away
 *   minutes_to_full=-1   while charging: minutes to full the same way
 *   cycles=12.3          full-equivalent discharges since the card was
 *                        made, one decimal of a cycle
 *   full_at=1765900000   when the battery last reached full (wall clock,
 *                        only if the clock was set), 0 = not known
 *   on_since_full_s=...  seconds with the screen lit since that full
 *                        charge, -1 = no full charge seen yet
 *   health=unknown       there is no capacity or health reading in this
 *                        hardware; the field says so instead of a guess
 *   warn_seq=3           counts the low-battery warnings (see warn_check())
 *   warn_armed=1         0 once this discharge has been warned about
 *
 * The state file is only rewritten when a value changes; percent_raw, the
 * estimates and the seconds count are written at most every 10 s. There are
 * no extra wakeups: everything runs on the existing once-a-second battery
 * tick.
 *
 * The running cycle count, the last full time and the screen-lit time are
 * kept in /boot/x7game/battery, written through a temporary file and
 * rename. That FAT write is delayed a few seconds, limited to one scheduled
 * write per 10 min, and done when a whole cycle is completed, when the
 * battery reaches full (after it went below 95 % or was off the charger for
 * 10 min), and at a clean SIGTERM - not every tick. POWER and the
 * low-battery cutoff start the power-off first and save on the SIGTERM
 * that follows, so a slow card cannot delay them.
 *
 * Rates use CLOCK_BOOTTIME (uptime), so setting the wall clock does not
 * disturb them. The wall clock is only read for "when was it full".
 */

struct bat_values {
	int percent, percent_raw, charging, charger;
	int minutes_left, minutes_to_full;
	long cycles10;		/* tenths of a full-equivalent discharge */
	long long full_at;
	long on_since_full_s;
	unsigned long warn_seq;
	int warn_armed;
};

/* The low-battery warning: once per discharge, when the published charge
 * reaches low_warn_pct on battery. warn_seq in the state file counts up
 * (the frontend turns a new value into a toast) and a running game gets
 *   X7_OSD battery <percent>
 * on its command FIFO, like the volume pill. It is armed again when the
 * charger is plugged in or the charge is back above the level + 5 %.
 * warn_armed sits in the state file too, so a monitor started again in
 * the same discharge does not warn a second time. */
static unsigned long warn_seq;
static int warn_armed = 1;
static int warn_pending;	/* the FIFO was full: send on the next tick */
static int warn_percent;

static void warn_flush(void)
{
	char line[OVERLAY_LINE_MAX];

	if (!warn_pending)
		return;
	snprintf(line, sizeof(line), "X7_OSD battery %d\n", warn_percent);
	warn_pending = emu_cmd_send(line);
}

static void warn_check(int pct, int seeded, int charger)
{
	if (charger || (pct >= 0 && pct > low_warn_pct + 5)) {
		warn_armed = 1;
		/* a pill the FIFO refused is old news now: it must not
		 * reach a game after the charger came */
		warn_pending = 0;
		return;
	}
	/* before the 16-sample average is in, the shown value is one raw
	 * reading: too noisy to warn on */
	if (!warn_armed || !low_warn_pct || !seeded || pct < 0 || pct > low_warn_pct)
		return;
	warn_armed = 0;
	warn_seq++;
	warn_percent = pct;
	warn_pending = 1;
	warn_flush();
	say(C_POWER, "Battery low: %d%% (the warning is set at %d%%)", pct, low_warn_pct);
}

/* the count and the arming go on after a restart that leaves /run alone,
 * so the frontend never sees the count go back (and toast again), and a
 * warning already given in this discharge is not given twice */
static void warn_state_take(const char *key, char *value, void *arg)
{
	long n;

	(void)arg;
	if (!strcmp(key, "warn_seq")) {
		if (!parse_num(value, &n) && n >= 0)
			warn_seq = (unsigned long)n;
	} else if (!strcmp(key, "warn_armed")) {
		if (!parse_num(value, &n) && (n == 0 || n == 1))
			warn_armed = (int)n;
	}
}

static void warn_load(void)
{
	for_each_key(BATTERY_STATE, warn_state_take, NULL);
}

static long cycle_pct10;	/* charge that went out, in tenths of a percent */
static long bat_whole_seen;	/* cycle_pct10 / BAT_CYCLE_FULL already saved */
static long long full_at;	/* wall-clock time of the last full charge; 0 = none */
static double on_since_full_s = -1;	/* seconds with the screen lit since then; -1 = none */
static double bat_save_at;	/* write the saved file at this uptime; 0 = saved */
static double bat_last_save_at = -1;	/* uptime of the last actual SD write */
static double bat_last_update = -1;	/* uptime of the previous tick; -1 = not yet */
static int bat_low_pct10 = -1;	/* lowest average since the charger was last changed */
static int bat_rate_charger = -1;	/* charger state the samples belong to */
static int bat_at_full;		/* already reached full on this charge */
static double bat_charger_off_at = -1;	/* uptime the charger was unplugged; -1 = plugged */
static double bat_high_since = -1;	/* average has been >3 % above the shown value since */
static double bat_last_sample;	/* uptime of the last rate sample; 0 = none */
static double rate_t[BAT_RATE_MAX];
static int rate_p[BAT_RATE_MAX];
static int rate_head, rate_count;
static double bat_state_at;	/* uptime of the last state file write */
static struct bat_values bat_written;
static int bat_written_valid;

/* the published charge: the averaged reading, but one step at a time and
 * only in the direction the battery is going (down on battery, up while
 * charging; on battery a value more than 3 % above the shown one may climb
 * slowly after a minute, so a low start-up seed can correct itself). Seeded
 * at start once the 16-sample ring is full; before that the raw kernel value
 * is shown. A charger change keeps the shown value and only switches the
 * allowed direction, so the charger's voltage step cannot move it. */
static int bat_hyst_pct = -1;
static int bat_hyst_seeded;
static int bat_hyst_charger = -1;
static double bat_hyst_at;

static long long wall_now(void)
{
	time_t t = time(NULL);

	/* before 2025 the clock was never set on this console */
	return (long long)t >= WALL_MIN ? (long long)t : 0;
}

/* the charge as the frontend's battery icon shows it: the kernel reads the
 * ADC once and turns it into a whole percent. Our own averaged value is only
 * a fallback while that file cannot be read. */
static int battery_percent(void)
{
	long v = read_long(BATTERY_CAPACITY, -1);

	if (v < 0 || v > 100)
		return -1;
	return (int)v;
}

static void rate_clear(void)
{
	rate_head = rate_count = 0;
	bat_last_sample = 0;
}

static void rate_push(double t, int p)
{
	if (rate_count == BAT_RATE_MAX) {
		rate_head = (rate_head + 1) % BAT_RATE_MAX;
		rate_count--;
	}
	rate_t[(rate_head + rate_count) % BAT_RATE_MAX] = t;
	rate_p[(rate_head + rate_count) % BAT_RATE_MAX] = p;
	rate_count++;
}

/* Linear fit over the samples of the last 30 min, in pct10 per minute.
 * 0 = not enough samples yet (or the console was asleep so long that the
 * newest sample is stale and says nothing about now). */
static double battery_rate(double now)
{
	double t0, tl, su = 0, sp = 0, suu = 0, sup = 0, den;
	int first = 0, n, i;

	if (rate_count < 2)
		return 0;
	while (first < rate_count) {
		t0 = rate_t[(rate_head + first) % BAT_RATE_MAX];
		if (t0 >= now - BAT_RATE_WINDOW)
			break;
		first++;
	}
	n = rate_count - first;
	if (n < 2)
		return 0;
	t0 = rate_t[(rate_head + first) % BAT_RATE_MAX];
	tl = rate_t[(rate_head + rate_count - 1) % BAT_RATE_MAX];
	if (tl - t0 < BAT_RATE_MIN_SPAN || now - tl > 120)
		return 0;
	for (i = first; i < rate_count; i++) {
		double u = rate_t[(rate_head + i) % BAT_RATE_MAX] - t0;
		double p = rate_p[(rate_head + i) % BAT_RATE_MAX];

		su += u;
		sp += p;
		suu += u * u;
		sup += u * p;
	}
	den = n * suu - su * su;
	if (den <= 0)
		return 0;
	return (n * sup - su * sp) / den * 60.0;
}

static void battery_state_text(FILE *f, const void *arg)
{
	const struct bat_values *v = arg;
	char cycles[24];

	snprintf(cycles, sizeof(cycles), "%ld.%ld", v->cycles10 / 10, v->cycles10 % 10);
	fprintf(f,
		"percent=%d\npercent_raw=%d\ncharging=%d\ncharger=%d\n"
		"minutes_left=%d\nminutes_to_full=%d\ncycles=%s\n"
		"full_at=%lld\non_since_full_s=%ld\nhealth=unknown\nwarn_seq=%lu\n"
		"warn_armed=%d\n",
		v->percent, v->percent_raw, v->charging, v->charger,
		v->minutes_left, v->minutes_to_full, cycles, v->full_at,
		v->on_since_full_s, v->warn_seq, v->warn_armed);
}

/* build the state text and write it if something changed. Changes to the
 * charge or the charger go out at once; the estimates and the seconds count
 * at most every BAT_STATE_MIN seconds. */
static void battery_state_write(double now, const struct bat_values *v)
{
	int hard, soft;

	hard = !bat_written_valid ||
	       v->percent != bat_written.percent ||
	       v->charging != bat_written.charging ||
	       v->charger != bat_written.charger ||
	       v->cycles10 != bat_written.cycles10 ||
	       v->full_at != bat_written.full_at ||
	       v->warn_seq != bat_written.warn_seq ||
	       v->warn_armed != bat_written.warn_armed;
	soft = !bat_written_valid ||
	       v->percent_raw != bat_written.percent_raw ||
	       v->minutes_left != bat_written.minutes_left ||
	       v->minutes_to_full != bat_written.minutes_to_full ||
	       v->on_since_full_s != bat_written.on_since_full_s;
	if (!hard && !soft)
		return;
	if (!hard && now - bat_state_at < BAT_STATE_MIN)
		return;
	if (write_atomic(BATTERY_STATE, BATTERY_STATE_TMP, battery_state_text, v))
		return;
	bat_written = *v;
	bat_written_valid = 1;
	bat_state_at = now;
}

/* Each key is applied on its own: a damaged line or file leaves the value
 * already in memory alone rather than dropping the cycle count to zero. */
static void battery_saved_take(const char *key, char *value, void *arg)
{
	long n;
	long long ll;

	(void)arg;
	if (!strcmp(key, "cycles_pct10")) {
		if (!parse_num(value, &n) && n >= 0)
			cycle_pct10 = n > BAT_CYCLES_MAX ? BAT_CYCLES_MAX : n;
	} else if (!strcmp(key, "full_at")) {
		if (!parse_ll(value, &ll))
			full_at = ll >= WALL_MIN ? ll : 0;
	} else if (!strcmp(key, "on_since_full_s")) {
		if (!parse_ll(value, &ll))
			on_since_full_s = ll >= 0 ? (double)ll : -1;
	}
}

static void battery_load(void)
{
	for_each_key(BATTERY_SAVED, battery_saved_take, NULL);
	bat_whole_seen = cycle_pct10 / BAT_CYCLE_FULL;
}

static void battery_saved_text(FILE *f, const void *arg)
{
	(void)arg;
	fprintf(f, "cycles_pct10=%ld\nfull_at=%lld\non_since_full_s=%ld\n",
		cycle_pct10, full_at,
		on_since_full_s < 0 ? -1L : (long)(on_since_full_s + 0.5));
}

/* Written through a temporary file and rename, like the other saved files.
 * Scheduled writes are limited to one per BAT_SAVE_MIN; shutdown (force)
 * always writes. If the card is not there the next attempt is a minute
 * later instead of every tick. */
static void battery_save(double now, int force)
{
	if (!force && bat_last_save_at >= 0 && now - bat_last_save_at < BAT_SAVE_MIN) {
		bat_save_at = bat_last_save_at + BAT_SAVE_MIN;
		return;
	}
	if (write_atomic(BATTERY_SAVED, BATTERY_SAVED_TMP, battery_saved_text, NULL)) {
		bat_save_at = now + 60;
		return;
	}
	bat_save_at = 0;
	bat_last_save_at = now;
}

/* One battery tick. pct10 is the averaged charge in tenths of a percent,
 * percent the kernel's own value (or -1), charging whether the battery is
 * taking charge now and charger whether the DC port is powered. */
static void battery_state_update(double now, int pct10, int percent,
				 int charging, int charger)
{
	struct bat_values v;
	double slope, dt;
	long whole;
	int m, avg, up_ok;

	if (bat_save_at && now >= bat_save_at)
		battery_save(now, 0);

	/* the current has turned around: the old slope says nothing about
	 * the new direction, so start collecting again. The lowest average
	 * starts over too, so the first reading on the new side is not
	 * counted as a drop. */
	if (bat_rate_charger != charger) {
		rate_clear();
		bat_low_pct10 = -1;
		bat_high_since = -1;
		if (charger == 0) {
			bat_charger_off_at = now;
		} else if (bat_charger_off_at >= 0) {
			/* a new full charge only counts after a real drop */
			if (now - bat_charger_off_at >= BAT_FULL_OFF_MIN)
				bat_at_full = 0;
			bat_charger_off_at = -1;
		}
		bat_rate_charger = charger;
	}

	avg = pct10 >= 0 ? (pct10 + 5) / 10 : -1;

	/* A phone-like charge for the header: the 16-sample average, not the
	 * kernel's single noisy sample, and only one 1 % step every
	 * BAT_HYST_STEP seconds, down while on battery and up on the charger.
	 * A charger change keeps the shown value (the cable makes the ADC
	 * step) and only switches the allowed direction. At start the raw
	 * value is shown until the ring has enough samples to average. */
	if (bat_hyst_charger != charger) {
		if (bat_hyst_charger < 0) {
			bat_hyst_seeded = 0;
			bat_hyst_pct = percent >= 0 ? percent : avg;
		} else {
			bat_high_since = -1;
			bat_hyst_at = now;	/* the usual one-step delay */
		}
		bat_hyst_charger = charger;
	}
	if (!bat_hyst_seeded) {
		if (bat_n >= BAT_SAMPLES && avg >= 0) {
			bat_hyst_pct = avg;
			bat_hyst_seeded = 1;
			bat_hyst_at = now;
		} else if (percent >= 0) {
			bat_hyst_pct = percent;
		}
	}
	if (bat_hyst_pct < 0 && avg >= 0)
		bat_hyst_pct = avg;
	/* a low start-up seed may correct itself slowly: on battery, an
	 * average more than 3 % above the shown value for a full minute
	 * allows the usual 1 % step up */
	up_ok = charger;
	if (!up_ok && bat_hyst_seeded && avg >= 0 && bat_hyst_pct >= 0 &&
	    avg > bat_hyst_pct + 3) {
		if (bat_high_since < 0)
			bat_high_since = now;
		if (now - bat_high_since >= 60)
			up_ok = 1;
	} else {
		bat_high_since = -1;
	}
	if (bat_hyst_seeded && avg >= 0 && bat_hyst_pct >= 0 &&
	    now - bat_hyst_at >= BAT_HYST_STEP) {
		int next = bat_hyst_pct;

		if (avg > bat_hyst_pct && up_ok)
			next++;
		else if (avg < bat_hyst_pct && !charger)
			next--;
		if (next != bat_hyst_pct) {
			bat_hyst_pct = next < 0 ? 0 : next > 100 ? 100 : next;
			bat_hyst_at = now;
		}
	}

	warn_check(bat_hyst_pct, bat_hyst_seeded, charger);

	/* Only a new low since the charger was last changed is charge that
	 * went out. The 16-sample average wanders by a fraction of a level
	 * from ADC noise; summing every downward flicker added several fake
	 * cycles an hour, while the running low only follows a real drain. */
	if (pct10 >= 0 && charger == 0) {
		if (bat_low_pct10 < 0) {
			bat_low_pct10 = pct10;
		} else if (pct10 < bat_low_pct10) {
			cycle_pct10 += bat_low_pct10 - pct10;
			bat_low_pct10 = pct10;
			if (cycle_pct10 > BAT_CYCLES_MAX)
				cycle_pct10 = BAT_CYCLES_MAX;
			whole = cycle_pct10 / BAT_CYCLE_FULL;
			if (whole > bat_whole_seen) {
				bat_whole_seen = whole;
				bat_save_at = now + BAT_SAVE_DELAY;
			}
		}
	}

	if (pct10 >= 0 &&
	    (bat_last_sample == 0 || now - bat_last_sample >= BAT_RATE_SAMPLE)) {
		rate_push(now, pct10);
		bat_last_sample = now;
	}

	/* below 95 % a new full charge may be counted (a charger that flaps
	 * at the top must not rewrite the card every few seconds) */
	if (pct10 >= 0 && pct10 < BAT_FULL_DROP)
		bat_at_full = 0;

	/* on the charger at the top of the scale; the kernel's status already
	 * says "Full" by then, so this does not look at "charging" */
	if (charger == 1 && pct10 >= 995 && !bat_at_full) {
		bat_at_full = 1;
		on_since_full_s = 0;
		full_at = wall_now();
		bat_save_at = now + BAT_SAVE_DELAY;
		say(C_POWER, "Battery: fully charged");
	}

	/* time with the backlight on since that charge; ignore a long stall
	 * so a resume can not add minutes that never happened */
	if (bat_last_update >= 0 && on_since_full_s >= 0 && bl_now > 0) {
		dt = now - bat_last_update;
		if (dt > 0 && dt < 60)
			on_since_full_s += dt;
	}

	memset(&v, 0, sizeof(v));
	v.percent = bat_hyst_pct;
	v.percent_raw = percent;
	v.charging = !!charging;
	v.charger = !!charger;
	v.minutes_left = -1;
	v.minutes_to_full = -1;
	slope = battery_rate(now);
	if (charger == 0 && pct10 >= 0 && slope < -BAT_RATE_EPS) {
		m = (int)(pct10 / -slope + 0.5);
		if (m < 0)
			m = 0;
		if (m > BAT_EST_MAX)
			m = -1;	/* defence in depth; cannot fire at this epsilon */
		v.minutes_left = m;
	}
	if (charging && pct10 >= 0 && slope > BAT_RATE_EPS) {
		m = (int)((1000 - pct10) / slope + 0.5);
		if (m < 0)
			m = 0;
		if (m > BAT_EST_MAX)
			m = -1;
		v.minutes_to_full = m;
	}
	v.cycles10 = cycle_pct10 / 100;
	v.full_at = full_at;
	v.on_since_full_s = on_since_full_s < 0 ? -1 : (long)(on_since_full_s + 0.5);
	v.warn_seq = warn_seq;
	v.warn_armed = warn_armed;

	battery_state_write(now, &v);

	bat_last_update = now;
}

static void battlog_tick(double now, int pct, int seeded, int charging, int charger);

static void battery_state_tick(double now)
{
	int charging = dc_online == 1 && !strcmp(battery_status(), "charging");
	int charger = dc_online < 0 ? 0 : dc_online;

	battery_state_update(now, battery_pct10(), battery_percent(), charging,
			     charger);
	/* the graph and the estimate follow the charge the header shows */
	battlog_tick(now, bat_hyst_pct, bat_hyst_seeded, charging, charger);
}

/* ------------------------------------------------ charge log and app use */

/*
 * The Battery page's graph and its "Estimated battery use".
 *
 * Time: there is no RTC. After a power-off the clock goes on from the time
 * S00x7boot saved, so how long the console was off is never known, and a
 * clock the user sets jumps. So both are kept in ON time: the seconds the
 * console has been on (standby included), carried across power-offs in the
 * saved file and advanced with CLOCK_BOOTTIME. "The last 24 h" is the last
 * 24 h of ON time. Every start is a new segment, so the graph shows a
 * power-off as a gap of unknown length. The wall clock is only noted at a
 * segment's start, for a label, when it was ever set.
 *
 * /run/x7-battery.log, rewritten (temporary file and rename) with every
 * sample, every 5 min of ON time:
 *   v=1
 *   interval=300            ON seconds between two samples
 *   span=86400              the window, ON seconds
 *   end=<on>                the ON time of the newest sample
 *   seg=<on> <wall> <sample> <sample> ...
 * One seg line per start, oldest first. <on> is the ON time of its first
 * sample, sample i is at <on> + i * interval. <wall> is the wall clock at
 * that first sample, 0 when the clock was never set. A sample is the
 * published charge (0..100) and two letters: b on battery, c charging,
 * f charger in but not charging (full); then o screen on, d dimmed,
 * s standby. Example: "87bo".
 *
 * /run/x7-battery.apps, written at the same times:
 *   v=1
 *   span=86400
 *   total_m=<the drop of all rows, in thousandths of a percent>
 *   <kind> <name> <active_s> <drop_m> <share_pct10> <ago_s>
 * One line per foreground, the biggest drop first. kind: menu (the X7 Game
 * menus, name "menu"), emu (name retroarch or pcsx4all), app (a user app,
 * name = its id) or standby (name "standby"). active_s: seconds in front on
 * battery; drop_m: the charge given to it; share_pct10: its part of
 * total_m in tenths of a percent; ago_s: ON seconds since it was last in
 * front, 0 = in front now.
 *
 * The estimate: on battery every second goes to what is in front. When the
 * published charge steps down, the step is shared out between everything
 * that was in front since the step before, by its seconds, so a short
 * session between two 1 % steps gets its part instead of all or nothing.
 * Time on the charger counts for nothing. Totals are kept per hour of ON
 * time, so the last 24 of them can be summed.
 *
 * All of it lives in RAM. /run/x7-battlog keeps it for a monitor started
 * again in the same boot; /boot/x7game/battlog (about 2 KB) is written only
 * at the clean shutdown, next to the battery file, and read at start.
 */
#define BATTLOG_PUB		"/run/x7-battery.log"
#define BATTLOG_PUB_TMP		"/run/x7-battery.log.tmp"
#define BATTAPPS_PUB		"/run/x7-battery.apps"
#define BATTAPPS_PUB_TMP	"/run/x7-battery.apps.tmp"
#define BATTLOG_RUN		"/run/x7-battlog"
#define BATTLOG_RUN_TMP		"/run/x7-battlog.tmp"
#define BATTLOG_SAVED		"/boot/x7game/battlog"
#define BATTLOG_SAVED_TMP	"/boot/x7game/battlog.tmp"
#define EMU_APP			"/run/x7-emu.app"	/* x7-launch: the app's id */
#define LOG_INTERVAL	300
#define LOG_SPAN	86400
#define LOG_MAX		320	/* 288 in the window, room for short starts */
#define HOUR_S		3600
#define HOURS		24
#define FG_MAX		16
#define FG_PER_HOUR	6
#define FG_NAME		32
/* no ON time or clock beyond this (some 34,000 years) is believed: a
 * damaged file must not make the sums overflow */
#define ON_MAX		(1LL << 40)
#define BATTLOG_READ_MAX (64 * 1024)	/* a saved file is about 2 KB */
#define FG_SCAN_S	90	/* the memory wait (30 s) and a slow start */

struct sample {
	long long on;		/* ON seconds */
	long long wall;		/* at a segment's first sample: the clock, 0 = not set */
	signed char pct;
	char chg, scr;
	char seg;		/* the first sample of a start */
};
static struct sample samples[LOG_MAX];
static int log_first, log_count;
static double log_next;		/* uptime of the next sample; 0 = now, a new segment */

static long long on_base;	/* ON seconds at on_ref */
static double on_ref;		/* the uptime on_base belongs to */

struct fg {
	char kind;		/* m menu, e emulator, a user app, s standby; 0 = free */
	char name[FG_NAME];
	long long last_on;	/* ON time it was last in front */
};
static struct fg fgs[FG_MAX];

struct hour_use {
	int fg;
	double secs;
	long drop_m;		/* thousandths of a percent */
};
struct hour {
	long long hour;		/* ON time / HOUR_S */
	int n;			/* 0 = empty */
	struct hour_use u[FG_PER_HOUR];
};
static struct hour hours[HOURS];

static double pend[FG_MAX], pend_total;	/* seconds since the last step */
static int acct_pct = -1;	/* the charge at the last step; -1 = not yet */
static double acct_t = -1;	/* uptime of the last accounting tick */

/* what is in front, as fg_tick() last found it */
static char fg_kind_now = 'm';
static char fg_name_now[FG_NAME] = "menu";
static pid_t fg_pid;
static char fg_comm[16];	/* its name when found; it must stay the same */
static double fg_scan_until, fg_scan_next;

/* the files x7-launch makes for each launch */
struct fg_watch {
	const char *path;
	ino_t ino;
	struct timespec mtime;
	int there;
};
static struct fg_watch fg_watches[] = { { EMU_CMD, 0, { 0, 0 }, 0 },
					 { EMU_APP, 0, { 0, 0 }, 0 },
					 { APP_PID, 0, { 0, 0 }, 0 } };

static long long on_now(double now)
{
	return on_base + (long long)(now - on_ref);
}

/* an app id or emulator name: [a-z0-9._-], 1..31 */
static int fg_name_ok(const char *s)
{
	size_t n = strlen(s);

	if (!n || n >= FG_NAME)
		return 0;
	return strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789._-") == n;
}

static const char *fg_kind_word(char kind)
{
	switch (kind) {
	case 'e':	return "emu";
	case 'a':	return "app";
	case 's':	return "standby";
	}
	return "menu";
}

static void fg_forget(int i)
{
	int h, k, n;

	for (h = 0; h < HOURS; h++) {
		for (k = n = 0; k < hours[h].n; k++)
			if (hours[h].u[k].fg != i)
				hours[h].u[n++] = hours[h].u[k];
		hours[h].n = n;
	}
	pend_total -= pend[i];
	pend[i] = 0;
	fgs[i].kind = 0;
}

/* its slot, made if new; when all are taken the one longest out of front
 * makes room */
static int fg_slot(char kind, const char *name, long long on)
{
	int i, free_i = -1, old = -1;

	for (i = 0; i < FG_MAX; i++) {
		if (!fgs[i].kind) {
			if (free_i < 0)
				free_i = i;
			continue;
		}
		if (fgs[i].kind == kind && !strcmp(fgs[i].name, name))
			return i;
		if (old < 0 || fgs[i].last_on < fgs[old].last_on)
			old = i;
	}
	if (free_i < 0) {
		fg_forget(old);
		free_i = old;
	}
	fgs[free_i].kind = kind;
	snprintf(fgs[free_i].name, sizeof(fgs[0].name), "%s", name);
	fgs[free_i].last_on = on;
	return free_i;
}

/* the slot of an hour; never outside the table, whatever the number */
static int hour_slot(long long hour)
{
	return (int)(((hour % HOURS) + HOURS) % HOURS);
}

static void hour_add(long long on, int fg, double secs, long drop_m)
{
	long long hour = on / HOUR_S;
	struct hour *h = &hours[hour_slot(hour)];
	int k;

	if (h->n == 0 || h->hour != hour) {
		h->hour = hour;
		h->n = 0;
	}
	for (k = 0; k < h->n; k++)
		if (h->u[k].fg == fg)
			break;
	if (k == h->n) {
		if (h->n == FG_PER_HOUR)
			return;	/* six things in one hour: the rest is lost */
		h->u[k].fg = fg;
		h->u[k].secs = 0;
		h->u[k].drop_m = 0;
		h->n++;
	}
	h->u[k].secs += secs;
	h->u[k].drop_m += drop_m;
}

/* share a step out by the seconds each one had since the step before;
 * what rounding leaves goes to the one with the most */
static void acct_share(long long on, long drop_m)
{
	long given = 0, part;
	int i, most = -1;

	for (i = 0; i < FG_MAX; i++) {
		if (pend[i] <= 0)
			continue;
		if (most < 0 || pend[i] > pend[most])
			most = i;
		part = (long)(drop_m * (pend[i] / pend_total));
		hour_add(on, i, 0, part);
		given += part;
	}
	if (most >= 0 && given < drop_m)
		hour_add(on, most, 0, drop_m - given);
	memset(pend, 0, sizeof(pend));
	pend_total = 0;
}

/* one battery tick: who is in front gets the time, a step down is shared */
static void acct_tick(double now, int pct, int seeded, int charger)
{
	long long on = on_now(now);
	double dt = acct_t < 0 ? 0 : now - acct_t;
	int i;

	acct_t = now;
	if (dt < 0 || dt > 60)
		dt = 0;		/* a stall: never seconds that did not happen */
	if (charger) {
		memset(pend, 0, sizeof(pend));
		pend_total = 0;
		acct_pct = seeded ? pct : -1;
		return;
	}
	i = standby ? fg_slot('s', "standby", on) : fg_slot(fg_kind_now, fg_name_now, on);
	fgs[i].last_on = on;
	if (dt > 0) {
		hour_add(on, i, dt, 0);
		pend[i] += dt;
		pend_total += dt;
	}
	/* before the average is in, the shown value is one raw reading */
	if (!seeded || pct < 0) {
		acct_pct = -1;
		return;
	}
	if (acct_pct >= 0 && pct < acct_pct && pend_total > 0)
		acct_share(on, (acct_pct - pct) * 1000L);
	acct_pct = pct;
}

static struct sample *log_at(int k)
{
	return &samples[(log_first + k) % LOG_MAX];
}

/* the oldest goes; if it started a segment, the next one starts it now */
static void log_drop_oldest(void)
{
	struct sample *old = log_at(0), *next;

	if (log_count > 1) {
		next = log_at(1);
		if (old->seg && !next->seg) {
			next->seg = 1;
			next->wall = old->wall ? old->wall + (next->on - old->on) : 0;
		}
	}
	log_first = (log_first + 1) % LOG_MAX;
	log_count--;
}

static void log_push(const struct sample *s)
{
	if (log_count == LOG_MAX)
		log_drop_oldest();
	*log_at(log_count) = *s;
	log_count++;
	/* the window: the last 24 h of ON time */
	while (log_count && log_at(0)->on <= s->on - LOG_SPAN)
		log_drop_oldest();
}

/* 1 = a sample was taken */
static int log_tick(double now, int pct, int charging, int charger)
{
	struct sample s;

	if (pct < 0)
		return 0;
	if (log_next > 0 && now < log_next)
		return 0;
	/* a whole interval missed (a stall): the ON times would no longer
	 * follow from the start, so this is a new segment */
	if (log_next > 0 && now - log_next >= LOG_INTERVAL)
		log_next = 0;
	memset(&s, 0, sizeof(s));
	if (log_next == 0 || !log_count) {
		s.seg = 1;
		s.on = on_now(now);
		/* always after the sample before it: a segment that does not
		 * move on in time would be dropped at the next load */
		if (log_count && s.on <= log_at(log_count - 1)->on)
			s.on = log_at(log_count - 1)->on + 1;
		s.wall = wall_now();
		log_next = now;
	} else {
		s.on = log_at(log_count - 1)->on + LOG_INTERVAL;
	}
	if (s.on < 0 || s.on > ON_MAX)
		return 0;	/* only after a damaged clock: nothing kept */
	log_next += LOG_INTERVAL;
	s.pct = (signed char)(pct > 100 ? 100 : pct);
	s.chg = !charger ? 'b' : charging ? 'c' : 'f';
	s.scr = standby ? 's' : dimmed ? 'd' : 'o';
	log_push(&s);
	return 1;
}

static void log_text(FILE *f)
{
	int k;

	fprintf(f, "v=1\ninterval=%d\nspan=%d\nend=%lld\n", LOG_INTERVAL, LOG_SPAN,
		log_count ? log_at(log_count - 1)->on : 0LL);
	for (k = 0; k < log_count; k++) {
		const struct sample *s = log_at(k);

		if (s->seg || !k)
			fprintf(f, "%sseg=%lld %lld", k ? "\n" : "", s->on, s->wall);
		fprintf(f, " %d%c%c", s->pct, s->chg, s->scr);
	}
	if (log_count)
		fputc('\n', f);
}

/* the totals of the last 24 hours of ON time */
static void apps_totals(long long on, double *secs, long *drop)
{
	long long cur = on / HOUR_S;
	int h, k;

	memset(secs, 0, FG_MAX * sizeof(*secs));
	memset(drop, 0, FG_MAX * sizeof(*drop));
	for (h = 0; h < HOURS; h++) {
		if (!hours[h].n || hours[h].hour <= cur - HOURS || hours[h].hour > cur)
			continue;
		for (k = 0; k < hours[h].n; k++) {
			secs[hours[h].u[k].fg] += hours[h].u[k].secs;
			drop[hours[h].u[k].fg] += hours[h].u[k].drop_m;
		}
	}
}

static void apps_text(FILE *f, long long on)
{
	double secs[FG_MAX];
	long drop[FG_MAX], total = 0;
	int order[FG_MAX], n = 0, i, j;

	apps_totals(on, secs, drop);
	for (i = 0; i < FG_MAX; i++) {
		if (!fgs[i].kind || (secs[i] < 0.5 && !drop[i]))
			continue;
		total += drop[i];
		/* the biggest drop first, then the longest in front */
		for (j = n++; j > 0; j--) {
			int o = order[j - 1];

			if (drop[o] > drop[i] || (drop[o] == drop[i] && secs[o] >= secs[i]))
				break;
			order[j] = o;
		}
		order[j] = i;
	}
	fprintf(f, "v=1\nspan=%d\ntotal_m=%ld\n", LOG_SPAN, total);
	for (j = 0; j < n; j++) {
		i = order[j];
		fprintf(f, "%s %s %ld %ld %ld %lld\n", fg_kind_word(fgs[i].kind),
			fgs[i].name, (long)(secs[i] + 0.5), drop[i],
			total ? (long)((drop[i] * 1000LL + total / 2) / total) : 0L,
			on - fgs[i].last_on < 0 ? 0LL : on - fgs[i].last_on);
	}
}

/* the log, then what the estimate needs to go on: the saved form */
static void battlog_text(FILE *f, long long on)
{
	int i, h, k;

	log_text(f);
	fprintf(f, "on=%lld\n", on);
	for (i = 0; i < FG_MAX; i++)
		if (fgs[i].kind)
			fprintf(f, "fg=%d %c %s %lld\n", i, fgs[i].kind, fgs[i].name,
				fgs[i].last_on);
	for (h = 0; h < HOURS; h++) {
		if (!hours[h].n)
			continue;
		fprintf(f, "h=%lld", hours[h].hour);
		for (k = 0; k < hours[h].n; k++)
			fprintf(f, " %d:%ld:%ld", hours[h].u[k].fg,
				(long)(hours[h].u[k].secs + 0.5), hours[h].u[k].drop_m);
		fputc('\n', f);
	}
}

enum { OUT_LOG, OUT_APPS, OUT_SAVE };

struct battlog_out {
	int what;
	long long on;
};

static void battlog_text_for(FILE *f, const void *arg)
{
	const struct battlog_out *o = arg;

	if (o->what == OUT_LOG)
		log_text(f);
	else if (o->what == OUT_APPS)
		apps_text(f, o->on);
	else
		battlog_text(f, o->on);
}

static int battlog_write(const char *path, const char *tmp, int what, long long on)
{
	struct battlog_out o = { what, on };

	return write_atomic(path, tmp, battlog_text_for, &o);
}

static void battlog_publish(double now)
{
	long long on = on_now(now);

	battlog_write(BATTLOG_PUB, BATTLOG_PUB_TMP, OUT_LOG, on);
	battlog_write(BATTAPPS_PUB, BATTAPPS_PUB_TMP, OUT_APPS, on);
	battlog_write(BATTLOG_RUN, BATTLOG_RUN_TMP, OUT_SAVE, on);
}

/* "87bo": the charge and the two letters */
static int sample_parse(const char *t, struct sample *s)
{
	int pct = 0, digits = 0;

	while (*t >= '0' && *t <= '9') {
		if (++digits > 3)
			return -1;
		pct = pct * 10 + (*t++ - '0');
	}
	if (!digits || pct > 100 || !t[0] || !strchr("bcf", t[0]) ||
	    !t[1] || !strchr("ods", t[1]) || t[2])
		return -1;
	s->pct = (signed char)pct;
	s->chg = t[0];
	s->scr = t[1];
	return 0;
}

static void battlog_clear(void)
{
	log_first = log_count = 0;
	memset(fgs, 0, sizeof(fgs));
	memset(hours, 0, sizeof(hours));
	memset(pend, 0, sizeof(pend));
	pend_total = 0;
	on_base = 0;
}

/* a whole number from 0 to hi and nothing else; 0 = ok. Out of range,
 * including what does not fit in a long long, is refused, never cut. */
static int num_in(const char *s, long long hi, long long *out)
{
	long long v;

	if (!s || parse_ll(s, &v) || v < 0 || v > hi)
		return -1;
	*out = v;
	return 0;
}

/* "fg:secs:drop" of an h= line; 0 = ok */
static int use_parse(char *t, struct hour_use *u)
{
	char *secs = strchr(t, ':'), *drop;
	long long v;

	if (!secs)
		return -1;
	*secs++ = 0;
	drop = strchr(secs, ':');
	if (!drop)
		return -1;
	*drop++ = 0;
	if (num_in(t, FG_MAX - 1, &v))
		return -1;
	u->fg = (int)v;
	if (num_in(secs, HOUR_S * 2, &v))
		return -1;
	u->secs = (double)v;
	if (num_in(drop, 100000, &v))	/* more than 100 % in an hour: no */
		return -1;
	u->drop_m = (long)v;
	return 0;
}

/* Read the saved form. Every line is checked on its own and a bad one is
 * skipped: a damaged file costs what is damaged, not the whole day. A
 * segment must not go back in time, nothing may lie after the saved ON
 * time, no number may pass ON_MAX, and reading stops after 64 KiB (the
 * file is about 2 KB). 0 = a log was there. */
static int battlog_load_file(const char *path)
{
	char line[4096];
	long long saved_on = -1, last_on = -1;
	FILE *f = fopen(path, "re");
	size_t total = 0;
	int first = 1, h, k, n;

	if (!f)
		return -1;
	battlog_clear();
	while (fgets(line, sizeof(line), f)) {
		char *value, *tok, *save;
		long long a, b;

		total += strlen(line);
		if (total > BATTLOG_READ_MAX)
			break;
		line[strcspn(line, "\r\n")] = 0;
		if (first) {
			first = 0;
			if (strcmp(line, "v=1"))
				break;	/* not ours, or another version */
			saved_on = 0;
			continue;
		}
		if ((value = value_of(line, "on"))) {
			if (!num_in(value, ON_MAX, &a))
				saved_on = a;
		} else if ((value = value_of(line, "seg"))) {
			struct sample s;
			char *ton = strtok_r(value, " ", &save);
			char *twall = strtok_r(NULL, " ", &save);
			int i = 0;

			if (num_in(ton, ON_MAX, &a) || num_in(twall, ON_MAX, &b) ||
			    a <= last_on)
				continue;
			memset(&s, 0, sizeof(s));
			while (i < LOG_MAX && (tok = strtok_r(NULL, " ", &save))) {
				if (sample_parse(tok, &s))
					break;	/* the rest of a damaged line goes */
				/* a <= ON_MAX and i < LOG_MAX: no overflow */
				s.on = a + (long long)i * LOG_INTERVAL;
				if (s.on > ON_MAX)
					break;
				s.seg = !i;
				s.wall = !i && b >= WALL_MIN ? b : 0;
				if (log_count == LOG_MAX)
					log_drop_oldest();
				*log_at(log_count) = s;
				log_count++;
				last_on = s.on;
				i++;
			}
		} else if ((value = value_of(line, "fg"))) {
			char *ti = strtok_r(value, " ", &save);
			char *tk = strtok_r(NULL, " ", &save);
			char *tn = strtok_r(NULL, " ", &save);
			char *tl = strtok_r(NULL, " ", &save);

			if (num_in(ti, FG_MAX - 1, &a) || !tk || strlen(tk) != 1 ||
			    !strchr("meas", tk[0]) || !tn || !fg_name_ok(tn) ||
			    num_in(tl, ON_MAX, &b) || strtok_r(NULL, " ", &save))
				continue;
			fgs[a].kind = tk[0];
			snprintf(fgs[a].name, sizeof(fgs[0].name), "%s", tn);
			fgs[a].last_on = b;
		} else if ((value = value_of(line, "h"))) {
			struct hour hr;

			memset(&hr, 0, sizeof(hr));
			tok = strtok_r(value, " ", &save);
			if (num_in(tok, ON_MAX / HOUR_S, &a))
				continue;
			hr.hour = a;
			while ((tok = strtok_r(NULL, " ", &save)) && hr.n < FG_PER_HOUR)
				if (!use_parse(tok, &hr.u[hr.n]))
					hr.n++;
			if (hr.n)
				hours[hour_slot(a)] = hr;
		}
	}
	fclose(f);
	if (saved_on < 0) {
		battlog_clear();
		return -1;
	}
	if (last_on > saved_on)
		saved_on = last_on;	/* never before its own samples */
	/* what refers to nothing, or lies ahead of the saved time, goes */
	for (h = 0; h < HOURS; h++) {
		if (hours[h].hour > saved_on / HOUR_S) {
			hours[h].n = 0;
			continue;
		}
		for (k = n = 0; k < hours[h].n; k++)
			if (fgs[hours[h].u[k].fg].kind)
				hours[h].u[n++] = hours[h].u[k];
		hours[h].n = n;
	}
	for (k = 0; k < FG_MAX; k++)
		if (fgs[k].kind && fgs[k].last_on > saved_on)
			fgs[k].last_on = saved_on;
	while (log_count && log_at(0)->on <= saved_on - LOG_SPAN)
		log_drop_oldest();
	/* one second on: the start that follows is a segment of its own,
	 * strictly after everything saved, so the next load keeps it */
	on_base = saved_on + 1;
	return 0;
}

static void fg_watch_reset(void);

/* at start: this boot's copy if the monitor was started again, else the
 * one saved at the last shutdown */
static void battlog_start(double now)
{
	if (battlog_load_file(BATTLOG_RUN) && battlog_load_file(BATTLOG_SAVED))
		battlog_clear();
	on_ref = now;
	log_next = 0;		/* the first sample starts a new segment */
	acct_t = -1;
	acct_pct = -1;
	fg_watch_reset();		/* the launch files that are there count */
	fg_scan_until = now + 1;	/* look once for a game already running */
}

/* at the clean shutdown, with the battery file */
static void battlog_save(double now)
{
	battlog_write(BATTLOG_SAVED, BATTLOG_SAVED_TMP, OUT_SAVE, on_now(now));
}

/* every battery tick */
static void battlog_tick(double now, int pct, int seeded, int charging, int charger)
{
	acct_tick(now, pct, seeded, charger);
	if (log_tick(now, pct, charging, charger))
		battlog_publish(now);
}

/* ---- what is in front */

static void fg_set(char kind, const char *name, pid_t pid)
{
	fg_kind_now = kind;
	snprintf(fg_name_now, sizeof(fg_name_now), "%s", name);
	fg_pid = pid;
	fg_comm[0] = 0;		/* the finder notes the name it saw */
}

/* the first emulator found, the way standby finds them; 0 = none */
static pid_t emu_find(char *comm, size_t len)
{
	DIR *d = opendir(PROC_DIR);
	struct dirent *e;
	pid_t found = 0;

	if (!d)
		return 0;
	while (!found && (e = readdir(d))) {
		pid_t pid;

		if (e->d_name[0] < '0' || e->d_name[0] > '9')
			continue;
		pid = (pid_t)atoi(e->d_name);
		if (!proc_comm(pid, comm, len) &&
		    (!strcmp(comm, "retroarch") || !strcmp(comm, "pcsx4all") ||
		     !strcmp(comm, "x7-files")))
			found = pid;
	}
	closedir(d);
	return found;
}

/* a user app (x7-launch: /run/x7-app.pid, its id in /run/x7-emu.app), else
 * an emulator (a built-in app like "retroarch" is the emulator itself) */
static void fg_scan(void)
{
	char comm[16], id[64];
	pid_t pid = app_pid_live(comm, sizeof(comm));

	if (pid > 0) {
		if (read_file(EMU_APP, id, sizeof(id)) || !fg_name_ok(id))
			snprintf(id, sizeof(id), "app");
		fg_set('a', id, pid);
		snprintf(fg_comm, sizeof(fg_comm), "%s", comm);
		return;
	}
	pid = emu_find(comm, sizeof(comm));
	if (pid > 0) {
		fg_set('e', comm, pid);
		snprintf(fg_comm, sizeof(fg_comm), "%s", comm);
	}
}

/* one of the files x7-launch makes or removes for every launch: a change
 * (made, replaced, rewritten or gone) since the last look? */
static int fg_watch_changed(struct fg_watch *w)
{
	struct stat st;
	int changed;

	if (stat(w->path, &st)) {
		changed = w->there;
		w->there = 0;
		return changed;
	}
	changed = !w->there || st.st_ino != w->ino ||
		  st.st_mtim.tv_sec != w->mtime.tv_sec ||
		  st.st_mtim.tv_nsec != w->mtime.tv_nsec;
	w->there = 1;
	w->ino = st.st_ino;
	w->mtime = st.st_mtim;
	return changed;
}

static void fg_watch_reset(void)
{
	size_t i;

	for (i = 0; i < sizeof(fg_watches) / sizeof(fg_watches[0]); i++) {
		fg_watches[i].there = 0;
		fg_watches[i].ino = 0;
		memset(&fg_watches[i].mtime, 0, sizeof(fg_watches[i].mtime));
	}
}

/* Every second, without a look through /proc: the program found is
 * checked by its name, so a number the kernel gave to another process
 * since does not count. /proc is searched only for FG_SCAN_S after
 * x7-launch made its command FIFO, wrote the app's id or its pid file, or
 * removed the last game's files, which it does for every launch (it may
 * wait 30 s for the memory before the program starts). */
static void fg_tick(double now)
{
	char comm[16];
	size_t i;
	int changed = 0;

	if (fg_pid > 0 && (proc_comm(fg_pid, comm, sizeof(comm)) ||
			   (fg_comm[0] && strcmp(comm, fg_comm))))
		fg_set('m', "menu", 0);
	for (i = 0; i < sizeof(fg_watches) / sizeof(fg_watches[0]); i++)
		changed |= fg_watch_changed(&fg_watches[i]);
	if (changed) {
		fg_scan_until = now + FG_SCAN_S;
		fg_scan_next = 0;
	}
	if (fg_pid <= 0 && now < fg_scan_until && now >= fg_scan_next) {
		fg_scan_next = now + 2;
		fg_scan();
	}
}

/* --------------------------------------------------------------- OTG port */

static int otg_state = -2;	/* -1 no controller, 0 off, 1 setting up, 2 connected, 3 suspended */

static int otg_now(char *raw, size_t len)
{
	char path[256];

	find_path("/sys/class/udc/*/state", path, sizeof(path));
	if (!path[0] || read_file(path, raw, len))
		return -1;
	if (!strcmp(raw, "not attached"))
		return 0;
	if (!strcmp(raw, "configured"))
		return 2;
	if (!strcmp(raw, "suspended"))
		return 3;
	return 1;
}

static void otg_tick(int initial)
{
	char raw[128] = "";
	int s = otg_now(raw, sizeof(raw));

	if (s == otg_state && !initial)
		return;
	otg_state = s;
	switch (s) {
	case -1:
		say(C_USB, "OTG port: no USB device controller found");
		break;
	case 0:
		say(C_USB, "OTG port: %s", initial ? "not connected" : "DISCONNECTED from the computer");
		break;
	case 1:
		say(C_USB, "OTG port: cable detected, the computer is setting it up (%s)", raw);
		break;
	case 2:
		say(C_USB, "OTG port: CONNECTED to a computer");
		say(C_USB, "  shell: PuTTY > Session > Connection type Serial, Serial line COMx, Speed 115200 > Open, press Enter");
		if (!read_file("/run/x7-usb-shell.state", raw, sizeof(raw)))
			say(C_USB, "  (USB shell: %s)", raw);
		break;
	case 3:
		say(C_USB, "OTG port: connected, the computer has suspended the port");
		break;
	}
}

/* -------------------------------------- extra cards (USB storage, SD 2) */

#define MAX_CARDS 8
static char cards[MAX_CARDS][32];
static int ncards = -1;

static int is_extra_card(const char *name)
{
	if (!strncmp(name, "mmcblk", 6))
		return strcmp(name, "mmcblk0") && !strstr(name, "boot") && !strstr(name, "rpmb");
	return name[0] == 's' && name[1] == 'd' && isalpha((unsigned char)name[2]) && !name[3];
}

static void card_report(const char *name, int inserted)
{
	char path[128], size[32];
	unsigned long long sectors;
	const char *slot = name[0] == 's' ? "USB storage" : "SD card 2";

	if (!inserted) {
		say(C_CARDS, "%s: card REMOVED (%s)", slot, name);
		return;
	}
	snprintf(path, sizeof(path), "/sys/block/%.31s/size", name);	/* cards[] names */
	sectors = (unsigned long long)read_long(path, 0);
	format_size(sectors * 512ULL, size, sizeof(size));
	say(C_CARDS, "%s: card INSERTED - %s (%llu bytes, /dev/%s)", slot, size, sectors * 512ULL, name);
}

static void cards_tick(int initial)
{
	char now[MAX_CARDS][32];
	int n = 0, i, j;
	DIR *d = opendir("/sys/block");
	struct dirent *e;

	(void)initial;
	if (d) {
		while ((e = readdir(d)) && n < MAX_CARDS)
			if (is_extra_card(e->d_name))
				snprintf(now[n++], sizeof(now[0]), "%.31s", e->d_name);
		closedir(d);
	}
	for (i = 0; i < n; i++) {		/* new cards */
		for (j = 0; j < (ncards < 0 ? 0 : ncards); j++)
			if (!strcmp(now[i], cards[j]))
				break;
		if (ncards < 0 || j == ncards)
			card_report(now[i], 1);
	}
	for (j = 0; j < (ncards < 0 ? 0 : ncards); j++) {	/* removed cards */
		for (i = 0; i < n; i++)
			if (!strcmp(now[i], cards[j]))
				break;
		if (i == n)
			card_report(cards[j], 0);
	}
	memcpy(cards, now, sizeof(now));
	ncards = n;
}

/* ---------------------------------------------------------------- status */

/* the data partition (X7DATA at /share, made by /etc/init.d/S05x7data) */
static void data_status(void)
{
	char line[512], fstype[32] = "", state[256], total[32], avail[32];
	struct statvfs st;
	FILE *f = fopen("/proc/mounts", "re");

	if (f) {
		while (fgets(line, sizeof(line), f)) {
			char dev[128], dir[128], type[32];

			if (sscanf(line, "%127s %127s %31s", dev, dir, type) == 3 && !strcmp(dir, "/share")) {
				snprintf(fstype, sizeof(fstype), "%s", type);
				break;
			}
		}
		fclose(f);
	}
	if (fstype[0] && statvfs("/share", &st) == 0) {
		format_size((unsigned long long)st.f_blocks * st.f_frsize, total, sizeof(total));
		format_size((unsigned long long)st.f_bavail * st.f_frsize, avail, sizeof(avail));
		say(C_CARDS, "Data: X7DATA (%s) at /share, %s, %s free - your ROMs, saves and media",
		    fstype, total, avail);
	} else if (!read_file("/run/x7-data.state", state, sizeof(state))) {
		say(C_CARDS, "Data: %s", state);
	} else {
		say(C_CARDS, "Data: no data partition");
	}
}

/* at_boot: 0 = --status, 1 = the monitor's first start, 2 = the monitor
 * started again by init (it had stopped) */
static void status_lines(int at_boot)
{
	char buf[256], release[96] = "X7 Game", path[256];
	struct utsname u;
	struct sysinfo si;
	long xres = 0, yres = 0, bpp;
	int hp;

	if (!read_file("/etc/x7game-release", buf, sizeof(buf))) {
		char *v = strstr(buf, "X7_VERSION=");

		if (v) {
			v += 11;
			v[strcspn(v, "\n")] = 0;
			snprintf(release, sizeof(release), "X7 Game %s", v);
		}
	}
	uname(&u);
	{
		const char *slot = "?";
		char cmdline[1024];	/* the command line is longer than buf */

		if (!read_file("/proc/cmdline", cmdline, sizeof(cmdline)))
			slot = strstr(cmdline, "root=/dev/mmcblk0p2 ") ? "A" :
			       strstr(cmdline, "root=/dev/mmcblk0p3 ") ? "B" : "?";
		say(C_SYS, "%s - Linux %s (%s), system slot %s", release, u.release, u.machine, slot);
	}
	if (at_boot == 1)
		say(C_SYS, "Started in %.1f s (kernel + system; the bootloader's logo time is extra)", uptime());
	else if (at_boot == 2)
		say(C_SYS, "Hardware monitor restarted (up for %.0f s)", uptime());
	else
		say(C_SYS, "Up for %.0f s", uptime());
	if (!read_file("/sys/class/graphics/fb0/virtual_size", buf, sizeof(buf)))
		sscanf(buf, "%ld,%ld", &xres, &yres);
	bpp = read_long("/sys/class/graphics/fb0/bits_per_pixel", 0);
	if (xres)
		say(C_SYS, "Display: %ldx%ld, %ld-bit colour (%s), panel timing from the bootloader",
		    xres, yres, bpp, bpp == 32 ? "16.7 million colours" : "65,536 colours");
	else
		say(C_SYS, "Display: no framebuffer found");
	if (sysinfo(&si) == 0)
		say(C_SYS, "Memory: %lu MiB total, %lu MiB free", si.totalram * si.mem_unit >> 20,
		    si.freeram * si.mem_unit >> 20);
	snprintf(path, sizeof(path), "/sys/block/mmcblk0/size");
	if (read_long(path, 0) > 0) {
		format_size((unsigned long long)read_long(path, 0) * 512ULL, buf, sizeof(buf));
		say(C_CARDS, "TF1: X7 Game system card, %s", buf);
	}
	data_status();
	cards_tick(1);
	battery_tick(1);
	dc_tick(1);
	otg_tick(1);
	hp = headphones_now();
	if (hp >= 0)
		report_headphones(hp, 1);
	else
		say(C_AUDIO, "Headphone jack: detection not available");
	volume = volume_read();
	if (volume >= 0)
		say(C_AUDIO, "Volume: %d%%", (volume * 100 + 127) / 255);
	{
		char buf[32];

		if (!read_file(BACKLIGHT, buf, sizeof(buf)))
			say(C_SYS, "Backlight: %d%%", bl_percent(atoi(buf)));
	}
}

/* init asks us to stop for a poweroff/reboot: leave the loop and write out a
 * pending brightness or timer change before exiting (S00x7boot waits for
 * that before it unmounts /boot) */
static int stop_pipe[2] = { -1, -1 };

static void stop_signal(int sig)
{
	int err = errno;
	ssize_t r;

	(void)sig;
	stopping = 1;
	/* wakes the poll also when the signal came during the ticks, before
	 * it (a check of stopping there would leave a gap) */
	if (stop_pipe[1] >= 0) {
		r = write(stop_pipe[1], "", 1);
		(void)r;
	}
	errno = err;
}

/* the stop signals, through stop_pipe; without the pipe they still stop
 * the loop, only up to a tick later */
static void stop_setup(void)
{
	struct sigaction stop = { .sa_handler = stop_signal };

	if (stop_pipe[0] < 0 && pipe2(stop_pipe, O_NONBLOCK | O_CLOEXEC)) {
		stop_pipe[0] = -1;
		stop_pipe[1] = -1;
	}
	sigemptyset(&stop.sa_mask);
	sigaction(SIGTERM, &stop, NULL);
	sigaction(SIGINT, &stop, NULL);
	sigaction(SIGHUP, &stop, NULL);
	sigaction(SIGQUIT, &stop, NULL);
}

/* sleep until input, the timeout or a stop signal; fds has room for one
 * more entry (the stop pipe's) */
static void wait_events(struct pollfd *fds, int n, int timeout)
{
	if (stop_pipe[0] >= 0) {
		fds[n].fd = stop_pipe[0];
		fds[n].events = POLLIN;
		fds[n++].revents = 0;
	}
	poll(fds, n, timeout);
}

/* init is stopping us. A game paused in standby goes on first (a signal,
 * at once: it saves on its own SIGTERM), then the changes still waiting
 * for their delay go to the card, before S00x7boot unmounts it; the
 * wake's mixer and backlight come last. */
static void monitor_stop(void)
{
	if (standby)
		standby_resume();
	if (bl_save_at)
		bl_save();
	if (disp_save_at)
		display_save();
	battery_save(uptime(), 1);	/* even a partial cycle is kept */
	battlog_save(uptime());		/* the graph and the estimate, ~2 KB */
	standby_exit();
}

/* ------------------------------------------------------------------ main */

/* the two ways to run it besides the monitor; anything else is a mistake,
 * and starting a second monitor for it would double every event in the log
 * and fight over POWER (a "--battery-percent" whose level went missing was
 * exactly that) */
static int usage(void)
{
	fprintf(stderr, "usage: x7-hwmon\n"
		"       x7-hwmon --status\n"
		"       x7-hwmon --battery-percent LEVEL\n");
	return 2;
}

int main(int argc, char **argv)
{
	int ino, restarted, status_only = 0;
	double next_battery, next_fast;
	struct sigaction sa = { .sa_handler = SIG_IGN, .sa_flags = SA_NOCLDWAIT };

	if (argc > 1) {
		/* a calculation only (the boot page): nothing is read or
		 * opened */
		if (argc == 3 && !strcmp(argv[1], "--battery-percent"))
			return battery_percent_cli(argv[2]);
		if (argc == 2 && !strcmp(argv[1], "--status"))
			status_only = 1;
		else
			return usage();
	}
	sigaction(SIGCHLD, &sa, NULL);
	sigaction(SIGPIPE, &sa, NULL);
	setvbuf(stdout, NULL, _IOLBF, 0);
	use_color = isatty(1) && !getenv("NO_COLOR");
	find_path("/sys/bus/platform/devices/*.power/stock_levels", stock_levels, sizeof(stock_levels));
	find_path("/sys/bus/platform/devices/*.audio/headphones", audio_sysfs, sizeof(audio_sysfs));
	scan_inputs();
	if (status_only) {
		status_lines(0);
		return 0;
	}
	/* only the monitor needs to save on the way out; --status is a quick
	 * one-shot and must not be held up by a handler */
	stop_setup();
	/* a monitor that died while switching off left it */
	unlink(POWER_OFF_MARK);
	/* nothing below is urgent: let the kernel run our timeouts up to 50 ms
	 * late, together with its own wakeups (input events still wake us at
	 * once) */
	prctl(PR_SET_TIMERSLACK, 50000000UL);
	/* the log is already there when init starts us again after a crash */
	restarted = access(EVENT_LOG, F_OK) == 0;
	event_log = fopen(EVENT_LOG, "a+e");	/* +: cap_event_log() reads it back */
	to_stdout = isatty(1) || !event_log;
	status_lines(restarted ? 2 : 1);
	read_battery_off_level();
	display_load();
	standby_recover();
	battery_load();
	warn_load();
	battlog_start(uptime());
	overlay_load();
	fg_tick(uptime());
	battery_state_tick(uptime());
	if (isatty(1))
		printf("\n%sWelcome to X7 Game!%s\n\n", use_color ? "\033[1;32m" : "", use_color ? "\033[0m" : "");
	if (event_log) {
		fprintf(event_log, "Welcome to X7 Game!\n");
		fflush(event_log);
	}

	ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (ino >= 0)
		inotify_add_watch(ino, "/dev/input", IN_CREATE);
	/* status_lines() did the first round: the ticks start from now on */
	idle_since = uptime();
	next_fast = uptime() + 0.5;
	next_battery = next_fast + 0.5;
	for (;;) {
		struct pollfd fds[MAX_INPUTS + 2];	/* + inotify, stop pipe */
		int i, n = 0, timeout;
		double now, next;

		for (i = 0; i < ninputs; i++) {
			fds[n].fd = inputs[i].fd;
			fds[n++].events = POLLIN;
		}
		if (ino >= 0) {
			fds[n].fd = ino;
			fds[n++].events = POLLIN;
		}
		/* sleep until the next tick is due (rounded up to whole ms) */
		now = uptime();
		next = next_fast < next_battery ? next_fast : next_battery;
		if (power_down_at > 0 && power_down_at + POWER_HOLD < next)
			next = power_down_at + POWER_HOLD;
		timeout = next > now ? (int)((next - now) * 1000) + 1 : 0;
		wait_events(fds, n, timeout);
		if (stopping)
			break;
		/* inputs first (their slots match the inputs array) */
		for (i = ninputs - 1; i >= 0; i--) {
			struct input_event ev[32];
			ssize_t r;

			if (!(fds[i].revents & (POLLIN | POLLERR | POLLHUP)))
				continue;
			r = read(inputs[i].fd, ev, sizeof(ev));
			if (r < 0 && errno != EAGAIN && errno != EINTR) {
				drop_input(i);
				continue;
			}
			for (ssize_t k = 0; r > 0 && k < r / (ssize_t)sizeof(ev[0]); k++)
				handle_event(&inputs[i], &ev[k]);
		}
		if (ino >= 0 && (fds[n - 1].revents & POLLIN)) {
			char buf[512];

			while (read(ino, buf, sizeof(buf)) > 0)
				;
			usleep(100000);		/* let the device node settle */
			scan_inputs();
		}
		power_tick(uptime());
		/* both ticks keep a fixed rhythm, so the 1 s tick shares a wakeup
		 * with every second 0.5 s tick; after a long stall they start
		 * again from now instead of catching up */
		now = uptime();
		if (now >= next_fast) {		/* every 0.5 s */
			next_fast += 0.5;
			if (next_fast <= now)
				next_fast = now + 0.5;
			dc_tick(0);
			otg_tick(0);
			cards_tick(0);
			power_off_watch(now);
			backlight_tick(now);
			overlay_flush();	/* a line the FIFO refused before */
			warn_flush();
		}
		if (now >= next_battery) {	/* every second */
			next_battery += 1.0;
			if (next_battery <= now)
				next_battery = now + 1.0;
			battery_tick(0);
			fg_tick(now);
			battery_state_tick(now);
			critical_tick();
		}
	}
	monitor_stop();
	if (event_log)
		fclose(event_log);
	return 0;
}
