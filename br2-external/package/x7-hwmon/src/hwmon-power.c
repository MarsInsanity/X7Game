// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-power - the power-off: the game's position first, then
 * /sbin/poweroff, and the way back when it did not happen.
 */
#include "hwmon.h"

int powering_off;	/* power_off() has run: no light back, no second try */
static double power_off_at;	/* when its /sbin/poweroff was started */
static double power_off_first;	/* ... as power_off_at, but never moved on */

/* ---------------------------------------------------------- power off */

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

/* save: the game's position first (position_save_for_power); not on the
 * critical-battery power-off, which must not spend a second */
void power_off_with(const char *why, int save)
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
void power_off_watch(double now)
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

void power_off(const char *why)
{
	power_off_with(why, 1);
}
