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
#include "hwmon.h"

volatile sig_atomic_t stopping;	/* SIGTERM from init: save and exit */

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

/* The start is over with the menu's first picture: the frontend writes the
 * uptime of it into this file then. This program starts beside the menu, so
 * its own start says nothing about that. */
#define MENU_UP		"/run/x7-menu-up"
static int menu_due;		/* the line below is still to be written */

static void menu_tick(double now)
{
	char buf[32];
	double up;

	if (!menu_due)
		return;
	if (!read_file(MENU_UP, buf, sizeof(buf)) && sscanf(buf, "%lf", &up) == 1)
		say(C_SYS, "Started in %.1f s (kernel + system; the bootloader's logo time is extra)", up);
	else if (now < 60)
		return;
	else
		say(C_SYS, "The menu did not come up within a minute");
	menu_due = 0;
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
		menu_due = 1;	/* menu_tick() says how long the start took */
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
	if (!restarted)
		volume_start();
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
	/* status_lines() did the first round: the ticks start from now on.
	 * Only the brightness is set at once: the game list's first picture
	 * comes now, and the bootloader's level is bright in a dark room */
	idle_since = uptime();
	backlight_tick(idle_since);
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
			dc_feeds_tick(now);
			fg_tick(now);
			battery_state_tick(now);
			critical_tick();
			menu_tick(now);
		}
	}
	monitor_stop();
	if (event_log)
		fclose(event_log);
	return 0;
}
