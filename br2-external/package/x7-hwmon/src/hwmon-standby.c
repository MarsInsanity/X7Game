// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-standby - standby: the input grab, pausing and continuing the game,
 * the mute, and what must not be left with a dark screen.
 */
#include "hwmon.h"

#define PAUSED_MAX	8

int standby;		/* screen off, game paused, waiting for a button */
static double standby_since;	/* when it began (or the charger was pulled) */
double standby_retry_at;	/* an automatic standby was refused: not before */
static int auto_off_waiting;	/* an automatic power-off waits for a card job */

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
int grabbed;		/* we hold the input devices */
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

int proc_comm(pid_t pid, char *out, size_t len)
{
	if (proc_read(pid, "comm", out, len) <= 0)
		return -1;
	out[strcspn(out, "\n")] = 0;
	return 0;
}

/* 'T' = stopped, 'Z' = dead...; 0 = gone */
char proc_state(pid_t pid)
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
const char *standby_busy(void)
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
int auto_off_held(double now)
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
int input_key_down(struct input *in, int code)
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
void input_grab_one(struct input *in, int on)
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

void inputs_grab(int on)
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
void input_grab_new(struct input *in)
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
pid_t app_pid_live(char *comm, size_t len)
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
void standby_resume(void)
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
void standby_recover(void)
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
int standby_enter(double now, const char *why)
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

void standby_wake(double now, const char *why)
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
void standby_exit(void)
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
int standby_tick(double now)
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
