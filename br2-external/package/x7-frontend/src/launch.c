// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * launch - running things outside the frontend: the game (with what is
 * given back to the system before it) and the X7DATA repair, and the
 * state file that remembers the last game. While the game runs, a tap of FN
 * opens the in-game menu (ingame.c).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef X7_HEADLESS
#include <sys/prctl.h>
#endif
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>		/* malloc_trim() */
#endif
#ifndef X7_HEADLESS
#include <linux/input.h>	/* EVIOCGKEY, BTN_MODE: the FN hold */
#include <sys/ioctl.h>
#endif

#include "app.h"
#include "arcadedb.h"
#include "batpage.h"
#include "display.h"
#include "egg.h"
#include "fb.h"
#include "frame.h"
#include "games.h"
#include "gfx.h"
#include "ginfo.h"
#include "i18n.h"
#include "ingame.h"
#include "input.h"
#include "launch.h"
#include "main.h"
#include "memstat.h"
#include "motion.h"
#include "overlay.h"
#include "pinpick.h"
#include "ports.h"
#include "positions.h"
#include "safestart.h"
#include "r3d.h"
#include "scenes.h"
#include "security.h"
#include "settings.h"
#include "sfx.h"
#include "slide.h"
#include "storage.h"
#include "switcher.h"
#include "sysconf.h"
#include "toast.h"
#include "usbxfer.h"
#include "views.h"

#define LAUNCH		"/usr/bin/x7-launch"
#define DATA_REPAIR	"/usr/sbin/x7-datarepair"
#define STATE_FILE	"/share/system/frontend.state"
#define RAM_STATE	"/run/x7-ram.state"
#define USER_APPS_DIR	"/share/apps"
#define POSITION_TOOL	"/usr/libexec/x7-position"
#define POWER_RESUME	"/run/x7-power-resume"	/* x7-hwmon reads it on
						   POWER: folder, entry,
						   profile */
/* (how long FN is held alone in a game for the Game Switcher is the
 * setting SC_GS_HOLD_MS, 0.5 s to 5 s, 3 s by default) */
#define POS_SAVE_WAIT_MS 15000	/* x7-position's bounded wait */

static void power_resume_clear(void);
static void power_resume_settled(void);
static void swlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

char remember_sys[32];		/* the state file's system */
char remember_game[128];		/* the state file's game file name */
char remember_key[G_ENTRY_MAX];		/* and its entry key, when that is a
					   path (a game in a folder that sorts
					   games; "" otherwise) */

/* ------------------------------------------------------ starting a game */

#define EMU_MAX	8

/* an emulator process, whoever started it (x7-launch execs it, so it shows
 * under its own name) */
struct emu_proc {
	pid_t pid, ppid;
	char state;		/* as /proc has it: T stopped, Z dead */
};

/* where processes are looked for */
static const char *proc_dir(void)
{
#ifdef X7_HEADLESS
	/* a test build looks only where it is told to, never at the PC's
	 * own processes */
	return getenv("X7FE_PROC");
#else
	return "/proc";
#endif
}

/* state and parent of the process in p->pid; -1: it is gone */
static int read_status(struct emu_proc *p)
{
	char path[600], line[128];
	FILE *f;

	p->state = 0;
	p->ppid = 0;
	snprintf(path, sizeof(path), "%s/%d/status", proc_dir(), (int)p->pid);
	f = fopen(path, "re");
	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		if (!strncmp(line, "State:", 6))
			p->state = line[6 + strspn(line + 6, " \t")];
		else if (!strncmp(line, "PPid:", 5))
			p->ppid = (pid_t)atoi(line + 5);
	}
	fclose(f);
	return 0;
}

static const char *const emu_names[] = { "retroarch", "pcsx4all", "x7-files", NULL };
static const char *const box_names[] = { "x7-sandbox", NULL };

/* the processes whose comm (the executable's name, at most 15 characters)
 * is one of names, with their state and parent */
static int find_named(const char *const *names, struct emu_proc *list, int max)
{
	DIR *d = proc_dir() ? opendir(proc_dir()) : NULL;
	struct dirent *e;
	int n = 0;

	if (!d)
		return 0;
	while (n < max && (e = readdir(d))) {
		char path[600], comm[32];
		ssize_t r;
		int fd, i;

		if (e->d_name[0] < '0' || e->d_name[0] > '9')
			continue;
		snprintf(path, sizeof(path), "%s/%s/comm", proc_dir(),
			 e->d_name);
		fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			continue;
		r = read(fd, comm, sizeof(comm) - 1);
		close(fd);
		if (r <= 0)
			continue;
		comm[r] = 0;
		comm[strcspn(comm, "\n")] = 0;
		for (i = 0; names[i]; i++)
			if (!strcmp(comm, names[i]))
				break;
		if (!names[i])
			continue;
		list[n].pid = (pid_t)atoi(e->d_name);
		read_status(&list[n]);
		n++;
	}
	closedir(d);
	return n;
}

static int find_emulators(struct emu_proc *list, int max)
{
	return find_named(emu_names, list, max);
}

/* Is an emulator, or a card app's box, already running (started from the
 * USB shell with x7-launch)? An app holds the screen and the buttons too:
 * without this, a second start would reach x7-launch and only then be
 * refused with exit 4. (x7-browser's game_running()) */
static int game_running(void)
{
	struct emu_proc list[EMU_MAX];
	int i, n = find_emulators(list, EMU_MAX);

	if (n > 0)
		return 1;
	n = find_named(box_names, list, EMU_MAX);
	for (i = 0; i < n; i++)
		if (list[i].state != 'Z')
			return 1;
	return 0;
}

/* An orphan is a game whose frontend died: init became its parent (a game
 * started from the USB shell has the shell). Is one still there? */
static int orphans_left(void)
{
	struct emu_proc emu[EMU_MAX];
	int i, n = find_emulators(emu, EMU_MAX);

	for (i = 0; i < n; i++)
		if (emu[i].ppid == 1 && emu[i].state != 'Z')
			return 1;
	return 0;
}

/* half a second, unless the console is going down (or we are asked to
 * stop): then leave, having touched nothing */
static void wait_or_leave(void)
{
	if (!quit_sig)
		usleep(500000);
	if (quit_sig) {
		safestart_done();
		exit(0);
	}
}

/* /run/x7-app.pid's pid: x7-launch writes it for an app or a port (it is
 * the waiting x7-sandbox), and it can outlive a crash. 0 when there is no
 * file or it does not hold a number */
static pid_t app_pid(void)
{
	char path[600], buf[24];
	ssize_t n;
	int fd;

	path_of(path, sizeof(path), "/run/x7-app.pid");
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return 0;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return 0;
	buf[n] = 0;
	if (buf[0] < '0' || buf[0] > '9')
		return 0;
	return (pid_t)atoi(buf);
}

/* a pid, or its whole process group, is still there: kill() is the one
 * that knows (a /proc entry can be a corpse its parent has not reaped) */
static int pid_alive(pid_t pid)
{
	return pid > 0 && (kill(pid, 0) == 0 || errno == EPERM);
}

static int group_alive(pid_t pid)
{
	return pid > 0 && (kill(-pid, 0) == 0 || errno == EPERM);
}

/* the first NUL-separated word of a process's cmdline, as x7-launch's
 * app_running() reads it (a synthetic /proc's line can have a newline) */
static int cmdline_first(pid_t pid, char *dst, size_t n)
{
	char path[600];
	ssize_t r;
	int fd;

	dst[0] = 0;
	if (pid <= 0)
		return 0;
	/* a /proc path, not a UI string */
	/* i18n: no */
	snprintf(path, sizeof(path), "%s/%d/cmdline", proc_dir(), (int)pid);
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return 0;
	r = read(fd, dst, n - 1);
	close(fd);
	if (r <= 0) {
		dst[0] = 0;
		return 0;
	}
	dst[r] = 0;
	dst[strcspn(dst, "\n")] = 0;
	return 1;
}

/* Is a user app running, the same rule x7-launch's app_running() uses
 * (S90x7games and x7-hwmon read the same pid file): a live box, or a
 * process of the app's own under /share/apps when it made its own session.
 * The pid file can outlive a crash and its number can belong to another
 * process by now, so the cmdline is the last word. */
int app_running(void)
{
	pid_t pid = app_pid();
	char cmd[256];
	size_t l;

	if (!pid_alive(pid) || !cmdline_first(pid, cmd, sizeof(cmd)))
		return 0;
	l = strlen(cmd);
	/* "/x7-sandbox" is 11 bytes: the compare must be as long */
	if (l >= 11 && !strcmp(cmd + l - 11, "/x7-sandbox"))
		return 1;
	return !strncmp(cmd, USER_APPS_DIR "/", strlen(USER_APPS_DIR "/"));
}

/* Stop a running app from the Settings page: SIGTERM to its whole group
 * (its save), then SIGKILL after 3 s if it ignored that. The pid file is
 * gone either way. 0 when nothing was running. */
int app_force_stop(void)
{
	pid_t pid = app_pid();
	long long end;
	char path[600];
	int stopped = 0;

	if (!pid_alive(pid) && !group_alive(pid))
		return 0;
	stopped = 1;
	kill(-pid, SIGTERM);
	kill(pid, SIGTERM);
	kill(-pid, SIGCONT);
	end = now_ms() + 3000;
	while (now_ms() < end) {
		if (!pid_alive(pid) && !group_alive(pid))
			break;
#ifdef X7_HEADLESS
		/* the test build's clock stands still in usleep(): move it
		 * on like the frame loop does, so a box that ignores the
		 * SIGTERM reaches the SIGKILL (the script's w<ms> tokens
		 * count the same 16 ms steps) */
		vm_now += 16;
#endif
		usleep(50000);
	}
	if (pid_alive(pid) || group_alive(pid)) {
		kill(-pid, SIGKILL);
		kill(pid, SIGKILL);
	}
	path_of(path, sizeof(path), "/run/x7-app.pid");
	unlink(path);
	fb_wc_restore();
	return stopped;
}

/* a box left by a frontend that died: SIGTERM (its save), then SIGCONT (a
 * box stopped by the in-game menu would never see the save otherwise), to
 * its whole group - the app or the port runs a few processes down, and the
 * screen, the buttons and the card are the group's */
static void end_box(pid_t pid)
{
	if (pid <= 0)
		return;
	kill(-pid, SIGTERM);
	kill(pid, SIGTERM);
	kill(-pid, SIGCONT);
	kill(pid, SIGCONT);
}

/* Wait until no box is left: GAME_KILL_MS (the save's time) at most, then
 * the group is killed. Counted on the real clock: this runs at start-up,
 * before the frame loop's clock (the test build's is virtual) */
static void wait_box(pid_t *box, int nbox)
{
	struct timespec ts;
	long long end;
	int i;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	end = ts.tv_sec * 1000LL + ts.tv_nsec / 1000000 + GAME_KILL_MS;
	for (;;) {
		int left = 0;

		for (i = 0; i < nbox; i++)
			if (pid_alive(box[i]) || group_alive(box[i]))
				left = 1;
		if (!left)
			break;
		clock_gettime(CLOCK_MONOTONIC, &ts);
		if (ts.tv_sec * 1000LL + ts.tv_nsec / 1000000 >= end) {
			for (i = 0; i < nbox; i++) {
				fprintf(stderr, "x7-frontend: the box left by a "
					"crash (pid %d) did not leave %d s "
					"after SIGTERM: killed\n",
					(int)box[i], GAME_KILL_MS / 1000);
				kill(-box[i], SIGKILL);
				kill(box[i], SIGKILL);
			}
			break;
		}
		wait_or_leave();
	}
	for (i = 0; i < nbox; i++)
		fprintf(stderr, "x7-frontend: a box left by a crashed frontend "
			"was ended (pid %d)\n", (int)box[i]);
}

/* At start-up, before the screen is taken: while an orphaned game is there,
 * the screen and the buttons are its. A stopped one (the frontend died with
 * the in-game menu open) can never be got back to, so it is asked to save
 * and quit. A running one is simply being played. Either way, wait until it
 * is gone; the power-off script ends it without our help.
 *
 * An app or a port in its box is not that tidy: it is never "being played"
 * after a crash (the frontend that waited for it is gone, so the play clock
 * does not run and x7-launch refuses every start), so one is always ended:
 * /run/x7-app.pid names it, and an x7-sandbox whose parent is 1 is one whose
 * file went first (init adopted it; a game started from the USB shell has
 * the shell). */
void end_orphans(void)
{
	struct emu_proc emu[EMU_MAX];
	pid_t box[EMU_MAX];
	int i, n, nbox = 0;
	pid_t app = app_pid();

	/* a power-resume file left by a frontend that died with its game
	 * would make the next POWER save that game's position, over
	 * whatever runs then: nothing of it is trusted (it was in /run, but
	 * a frontend can be started again) */
	power_resume_clear();

	/* Only a process that is one of these is ever signalled: the pid in
	 * the file can belong to another process by now (the same test
	 * x7-launch's app_running() makes) */
	n = find_named(box_names, emu, EMU_MAX);
	for (i = 0; i < n; i++) {
		if (emu[i].state == 'Z' || !pid_alive(emu[i].pid))
			continue;
		/* the file's box (the frontend that waited for it is gone),
		 * or one init has adopted (the file went first) */
		if (emu[i].pid == app || emu[i].ppid == 1)
			box[nbox++] = emu[i].pid;
	}
	if (nbox) {
		for (i = 0; i < nbox; i++)
			end_box(box[i]);
		wait_box(box, nbox);
	}

	n = find_emulators(emu, EMU_MAX);
	for (i = 0; i < n; i++) {
		if (emu[i].ppid != 1 || emu[i].state != 'T')
			continue;
		/* in this order: it acts on the one as soon as it runs
		 * (RetroArch saves on it, however many came before) */
		kill(emu[i].pid, SIGTERM);
		kill(emu[i].pid, SIGCONT);
	}
	if (!orphans_left()) {
		fb_wc_restore();
		return;
	}
	do
		wait_or_leave();
	while (orphans_left());
	/* If it was the power-off that ended it, the data partition is about
	 * to be unmounted: give that time before reading from it */
	for (i = 0; i < 4; i++)
		wait_or_leave();
	fb_wc_restore();
}
/* remember the selection: system=<folder>, game=<file
 * name>, via a temp file + rename; errors are ignored, and a card that is
 * full or read-only keeps the old file */
static void write_state_file(void)
{
	const struct gsystem *s = games_get(cur_sys);
	const char *base;
	char path[600], tmp[620], key[G_ENTRY_MAX];
	FILE *f;
	int ok;

	if (!s || cur_ngames <= 0 || sel_game >= cur_ngames ||
	    getenv("X7FE_SAFE"))
		return;
	/* a folder is no game to remember (it has no entry key) */
	if (cur_games[sel_game].dir)
		return;
	base = strrchr(cur_games[sel_game].file, '/');
	base = base ? base + 1 : cur_games[sel_game].file;
	/* the key of a game in a folder that sorts games is its path: the
	 * file name alone would find another game of the same name */
	key[0] = 0;
	if (games_entry(cur_sys, sel_game, key, sizeof(key)))
		key[0] = 0;
	path_of(path, sizeof(path), STATE_FILE);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "we");
	if (!f)
		return;
	/* on the card before the rename, or a power cut can leave the new
	 * name on an empty file */
	ok = fprintf(f, "system=%s\ngame=%s\n", s->folder, base) > 0 &&
	     (!strchr(key, '/') || fprintf(f, "key=%s\n", key) > 0) &&
	     !fflush(f) && !fsync(fileno(f));
	if (fclose(f))
		ok = 0;
	if (!ok || rename(tmp, path))
		unlink(tmp);
}

/* does /run/x7-ram.state say "pending" (the AVP memory is on its way)?
 * x7-launch waits for it by itself; the black frame says so */
static void read_ram_state(void)
{
	char path[600], buf[32];
	FILE *f;

	ram_pending = 0;
	path_of(path, sizeof(path), RAM_STATE);
	f = fopen(path, "re");
	if (!f)
		return;
	if (fgets(buf, sizeof(buf), f)) {
		buf[strcspn(buf, "\r\n")] = 0;
		ram_pending = !strcmp(buf, "pending");
	}
	fclose(f);
}

/* copy at most n-1 chars and NUL-terminate (snprintf("%s") into a smaller
 * buffer would warn about the possible truncation) */
static void copy_str(char *dst, size_t n, const char *src)
{
	size_t m = strlen(src);

	if (m >= n)
		m = n - 1;
	memcpy(dst, src, m);
	dst[m] = 0;
}

/* remember what was launched last: at power-on the
 * user lands on Home with the remembered system selected, and the game
 * file name is remembered for when that system is opened */
void read_state_file(void)
{
	char path[600], line[700];
	char folder[32], gname[128], gkey[G_ENTRY_MAX];
	FILE *f;
	int i, n, found = -1;

	folder[0] = gname[0] = gkey[0] = 0;
	if (getenv("X7FE_SAFE"))
		return;
	path_of(path, sizeof(path), STATE_FILE);
	f = fopen(path, "re");
	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!strncmp(line, "system=", 7))
			copy_str(folder, sizeof(folder), line + 7);
		else if (!strncmp(line, "game=", 5))
			copy_str(gname, sizeof(gname), line + 5);
		else if (!strncmp(line, "key=", 4))
			copy_str(gkey, sizeof(gkey), line + 4);
	}
	fclose(f);
	if (!folder[0])
		return;
	n = games_nshown();
	for (i = 0; i < n; i++) {
		const struct gsystem *s = games_get(i);

		if (s && !strcmp(s->folder, folder)) {
			found = i;
			break;
		}
	}
	if (found < 0)
		return;
	sel_sys = found;
	scroll = scroll_target = (float)found;
	copy_str(remember_sys, sizeof(remember_sys), folder);
	copy_str(remember_game, sizeof(remember_game), gname);
	copy_str(remember_key, sizeof(remember_key), gkey);
}

/* the failure message of the last game, shown as a toast when the
 * return animation ends */
char launch_msg[160];

/* the launch under way loads slot POS_SLOT once the emulator is up
 * (launch_position); taken by the wait loop */
static int position_pending;
/* the 3-second FN hold ended the game: open the Game Switcher on the way
 * back (run_game) */
static int switcher_after_game;
/* ...and the game it was held in: the switcher focuses it (whatever its
 * saved time says), not just the newest */
static char switcher_folder[256], switcher_entry[256];

/* how a game is started (start_game_at): */
#define START_NORMAL	0	/* the Game page's A: resumes the game's
				   position if it has one */
#define START_POSITION	1	/* a position picked in the switcher */
#define START_DIRECT	2	/* the boot resume: no Home, no animation,
				   the emulator at once; back to Home after */

/* After the game: Home (the boot resume came from no page) */
static int return_home;
/* the launch under way is a position picked in the Game Switcher: the stage
 * starts from the one cartridge it slid in (scenes.c) */
static int from_switcher;
/* the direct launch is due: main's loop runs it before any frame */
static int direct_launch;

static int rom_cache_game(const struct gsystem *s, int sys, int game,
			  const struct ggame *list);

/* a refusal of the boot resume says why (it falls back to Home): the other
 * launches have the page they came from to say it on */
static void direct_failed(int mode, const char *msg)
{
	if (mode == START_DIRECT)
		set_toast(msg);
}

/* The checks and the launch animation of a game: the Game page's A
 * (start_game) and a position picked in the switcher or resumed at the
 * boot (launch_position) take the same way. A game with a position of this
 * profile goes back to it whichever way it is started (as SpruceOS's auto
 * save does): the saved place is loaded once the emulator is up. 0 started,
 * -1 not. */
static int start_game_at(int sys, int game, int mode)
{
	const struct gsystem *s = games_get(sys);
	const struct ggame *list;
	char entry[G_ENTRY_MAX];
	int have_entry, n = 0, position = mode != START_NORMAL;

	/* the page the launch comes from (what run_game() reads) is changed
	 * only once the checks have passed: a position that cannot be
	 * started - the switcher, the boot resume - must leave the page the
	 * user is on as it is */
	list = games_list(sys, &n);
	if (!s || !list || n <= 0 || game < 0 || game >= n ||
	    list[game].dir) {	/* a folder is opened (main.c), never started */
		direct_failed(mode, T("This game is no longer on the card"));
		return -1;
	}
	/* listed, never started: no core of this console runs it, or a
	 * port that is damaged or not for this console (its reason) */
	if (views_game_unsupported(sys, game)) {
		set_toast(views_game_why(sys, game));
		return -1;
	}
	/* child mode (docs/SECURITY.md 5.4): the allowance is used up (the
	 * lock is up until the parent's "New day"), or the game is one the
	 * mode hides - the lists leave those out, so this is the last word,
	 * not the usual way */
	have_entry = !games_entry(sys, game, entry, sizeof(entry));
	if (sec_limit_locked()) {
		set_toast(T("Play time is over for today"));
		return -1;
	}
	if (sec_child_on() &&
	    (!have_entry || !sec_game_visible(s->folder, entry))) {
		direct_failed(mode, T("Could not go back into the game"));
		return -1;
	}
	/* a port without the user's game files: what goes where, instead
	 * of a start that could only fail */
	if (list[game].port == GPORT_FILES) {
		/* its page is the answer, on that game */
		cur_sys = sys;
		cur_games = list;
		cur_ngames = n;
		sel_game = game;
		ginfo_open_port(cur_sys, sel_game);
		return -1;
	}
	if (game_running()) {
		set_toast(T("A game is already running (started from the "
			    "USB shell?)"));
		return -1;
	}
	/* the time ran out in this game last time: its state is loaded
	 * once the emulator is up (wait_game()); said with the launch
	 * stage, before the emulator takes the screen (5.5). That state is
	 * newer than a position: it wins over one found on a plain start */
	if (have_entry && sec_resume_pending(s->folder, entry))
		set_toast(T("Continuing where you left off"));
	else if (mode == START_NORMAL && have_entry && !getenv("X7FE_SAFE") &&
		 sysconf_get_bool(SC_GAME_SWITCHER, 1) &&
		 positions_has(s->folder, entry)) {
		position = 1;
		set_toast(T("Continuing where you left off"));
	}
	/* it starts: the page the launch comes from */
	cur_sys = sys;
	cur_games = list;
	cur_ngames = n;
	sel_game = game;
	if (position)
		gscroll = gscroll_target = (float)game;
	write_state_file();
	read_ram_state();
	rom_cache_pending = rom_cache_game(s, sys, game, list);
	launch_msg[0] = 0;
	position_pending = position && have_entry;
	return_home = mode == START_DIRECT;
	from_switcher = mode == START_POSITION;
	state = ST_LAUNCH;
	trans_t = 0;
	black_done = 0;
	crt_begun = 0;
	if (mode == START_DIRECT) {
		/* no stage, no cartridge: the emulator at once (the main loop
		 * runs it before it draws a frame) */
		direct_launch = 1;
		return 0;
	}
	/* Reduce motion Max: no stage and no CRT, the first frame is the
	 * black one the game starts from. Mild: the console is on the stage
	 * at once and the cartridge goes in (see stage_steps()) */
	if (motion_level() == MOTION_MAX)
		trans_t = launch_black_at();
	else if (motion_level() == MOTION_MILD)
		trans_t = L_STEPS0;
	return 0;
}

/* A game or an app asked for while the computer has X7DATA (usbxfer.c)
 * does not start: the question "Transfer files will be turned off" comes
 * up instead, and Continue runs this once X7DATA is back. The game is kept
 * by its folder and entry (the lists are read again by then), an app by
 * its arguments. */
static int launch_at(const char *folder, const char *entry, int mode);

static struct {
	int app;
	char folder[256], entry[G_ENTRY_MAX];
	int mode;
	char exec[96], id[32];
} usbx_held;

static void held_go(void)
{
	if (usbx_held.app)
		start_app(usbx_held.exec, usbx_held.id);
	else
		launch_at(usbx_held.folder, usbx_held.entry, usbx_held.mode);
}

static void hold_game(const char *folder, const char *entry, int mode)
{
	usbx_held.app = 0;
	snprintf(usbx_held.folder, sizeof(usbx_held.folder), "%s", folder);
	snprintf(usbx_held.entry, sizeof(usbx_held.entry), "%s", entry);
	usbx_held.mode = mode;
	usbx_ask_launch(held_go);
}

/* A on a game: check the pad, remember the selection,
 * and start the launch animation */
void start_game(void)
{
	const struct gsystem *s = games_get(cur_sys);
	char entry[G_ENTRY_MAX];

	if (usbx_full()) {
		if (s && !games_entry(cur_sys, sel_game, entry, sizeof(entry)))
			hold_game(s->folder, entry, START_NORMAL);
		return;
	}
	start_game_at(cur_sys, sel_game, START_NORMAL);
}

/* ------------------------------------------------- while the game runs */

#ifdef X7_HEADLESS
static pid_t fake_pid;		/* the stand-in game */
/* the FN hold the script plays: !fnhold (FN down, alone), !fnother (a
 * button pressed with it), !fnclear (that button let go), !fnrelease
 * (fn_held(), below) */
static int script_fn, script_fn_other;

/* the tokens the test script sends while it runs */
void script_game(const char *token)
{
	char path[64], line[128];
	FILE *f;

	if (token[0] == 's') {
		fb_overlay_snapshot(token + 1);
		/* said as script_snapshot() says it (rtlcheck.py's traces) */
		fprintf(stderr, "x7fe: snapshot %s missing=%d\n", token + 1,
			gfx_missing);
		gfx_missing = 0;
	} else if (!strcmp(token, "!stop")) {	/* someone else stops it */
		kill(fake_pid, SIGSTOP);
	} else if (!strcmp(token, "!poweroff")) {	/* S90x7games */
		kill(fake_pid, SIGTERM);
		kill(fake_pid, SIGCONT);
	} else if (!strcmp(token, "!abort")) {	/* we crash */
		prctl(PR_SET_DUMPABLE, 0);	/* no core to clean up */
		abort();
	} else if (!strcmp(token, "!segv")) {
		prctl(PR_SET_DUMPABLE, 0);
		raise(SIGSEGV);
	} else if (!strcmp(token, "!sig")) {	/* do we catch SIGABRT? */
		f = fopen("/proc/self/status", "re");
		while (f && fgets(line, sizeof(line), f))
			if (!strncmp(line, "SigCgt:", 7))
				fprintf(stderr, "x7fe: game catches-abort %d\n",
					(int)(strtoull(line + 7, NULL, 16) >>
					      (SIGABRT - 1)) & 1);
		if (f)
			fclose(f);
	} else if (!strcmp(token, "!kill")) {	/* it dies */
		kill(fake_pid, SIGKILL);
	} else if (!strcmp(token, "!term")) {	/* the power-off script */
		kill(fake_pid, SIGTERM);
	} else if (!strcmp(token, "!cont")) {	/* someone lets it go on */
		kill(fake_pid, SIGCONT);
	} else if (!strcmp(token, "!quit")) {	/* we are asked to stop */
		raise(SIGTERM);
	} else if (!strcmp(token, "!state")) {	/* running or stopped? */
		snprintf(path, sizeof(path), "/proc/%d/status", (int)fake_pid);
		f = fopen(path, "re");
		while (f && fgets(line, sizeof(line), f))
			if (!strncmp(line, "State:", 6))
				fprintf(stderr, "x7fe: game %s", line);
		if (f)
			fclose(f);
	} else if (!strcmp(token, "!fnhold")) {	/* FN down, alone */
		script_fn = 1;
		script_fn_other = 0;
	} else if (!strcmp(token, "!fnother")) {	/* a button with FN */
		script_fn_other = 1;
	} else if (!strcmp(token, "!fnclear")) {	/* ...let go again */
		script_fn_other = 0;
	} else if (!strcmp(token, "!fnrelease")) {
		script_fn = 0;
	}
}
#endif

/* nothing to do: a SIGCHLD only has to end ppoll() */
static void on_child(int sig)
{
	(void)sig;
}

/* ------------------------------ the play time (security.h, SECURITY.md 5) */

#define EMU_CMD		"/run/x7-emu.cmd"	/* the emulator's command FIFO */
#define EMU_INFO	"/run/x7-emu.info"	/* written once the game is up */
#define POWER_OFF_MARK	"/run/x7-power-off"	/* x7-hwmon: switching off */
#define RESUME_WAIT_MS	30000	/* how long the resume's load waits for an
				   emulator that has described itself to take
				   commands */

static int time_up;		/* the allowance ran out in the last game or
				   app: the lock screen, not the page */
static int after_lock;		/* the state the play-time lock gives back */

/* the play time of the game or app that runs */
struct play {
	const char *folder, *entry;	/* the game; NULL for an app */
	long long started;		/* the launch, now_ms() */
	long long over_at;		/* the limit was reached then; 0 not */
	int resumed;			/* the resume is settled */
	int pos_pending;		/* the switcher's position is still
					   to be loaded (slot POS_SLOT) */
	long long info_at;		/* the emulator's info was first seen
					   then; 0 not there */
	int info_late;			/* said once that it is not */
	const struct position_id *pos_id; /* the place's record at launch */
	int pos_dropped;		/* it could not be marked older and
					   no record of it is left */
	int saved;			/* this game wrote a fresh position */
	char state[600];		/* the time's-up slot's file, "" none */
	int standby;			/* x7-hwmon's standby holds the count */
	char banner[48];		/* a timer banner the emulator did not
					   take yet (it was still starting) */
};

/* One whole line to the emulator's command FIFO, the channel ingame.c's
 * menu uses. No O_CREAT: the FIFO is there only while an emulator listens;
 * O_NONBLOCK fails at once when nobody has it open (the test build's
 * stand-in game may have none). A line is far below PIPE_BUF: it goes
 * whole or not at all. 0 sent, -1 not */
static int emu_send(const char *line)
{
	char path[600];
	struct stat st;
	size_t len = strlen(line);
	ssize_t r = -1;
	int fd;

	path_of(path, sizeof(path), EMU_CMD);
	fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd >= 0) {
		if (!fstat(fd, &st) && S_ISFIFO(st.st_mode))
			do
				r = write(fd, line, len);
			while (r < 0 && errno == EINTR);
		close(fd);
	}
#ifdef X7_HEADLESS
	/* what the emulator took (a line not taken is tried again) */
	if (r == (ssize_t)len)
		fprintf(stderr, "x7fe: t=%lld ms: to the emulator: %s",
			vm_now, line);
#endif
	return r == (ssize_t)len ? 0 : -1;
}

/* The time's-up slot's file of the emulator that runs, from the state=
 * pattern of /run/x7-emu.info (ingame.c's x7_info_get is the one reader,
 * with the budget and CRLF handling), as this build finds it (path_of).
 * 0 ok, -1 no pattern yet or one that does not pass sec_state_path() */
static int limit_state_path(char *dst, size_t n)
{
	char file[600], pattern[600];

	if (x7_info_get("state=", pattern, sizeof(pattern)) ||
	    sec_state_path(file, sizeof(file), pattern, sec_play_limit_slot()))
		return -1;
	path_of(dst, n, file);
	return 0;
}

/* Remove the time's-up slot's old file: path is a checked pattern's
 * (sec_state_pattern_ok(): under /share/ or /tmp/x7-system/, plain names)
 * as path_of() gives it. Below the data partition no link is followed (the
 * save folders are the games' to write: a port could put a link there); a
 * plain file or a link goes, nothing else. 0 removed or not there, -1 not */
static int unlink_state(const char *path)
{
	static const char *const roots[] = { "/share", "/tmp/x7-system" };
	char root[600], part[600];
	const char *p = NULL;
	size_t i, l;
	int fd = -1;

	for (i = 0; i < sizeof(roots) / sizeof(roots[0]) && !p; i++) {
		path_of(root, sizeof(root), roots[i]);
		l = strlen(root);
		if (!strncmp(path, root, l) && path[l] == '/')
			p = path + l + 1;
	}
	if (!p || (fd = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0)
		return -1;
	for (;;) {
		const char *slash = strchr(p, '/');
		struct stat st;
		int nfd;

		l = slash ? (size_t)(slash - p) : strlen(p);
		if (!l || l >= sizeof(part)) {
			close(fd);
			return -1;
		}
		memcpy(part, p, l);
		part[l] = 0;
		if (!slash) {
			int rc = 0;

			/* a link itself goes (its target is not touched) */
			if (!fstatat(fd, part, &st, AT_SYMLINK_NOFOLLOW)) {
				rc = S_ISREG(st.st_mode) || S_ISLNK(st.st_mode) ?
				     unlinkat(fd, part, 0) : -1;
			}
			close(fd);
			return rc;
		}
		nfd = openat(fd, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW |
			     O_CLOEXEC);
		close(fd);
		if (nfd < 0)
			return errno == ENOENT ? 0 : -1;
		fd = nfd;
		p = slash + 1;
	}
}

/* The allowance ran out (5.5): the timer banner has gone out; a game saves
 * a state into the time's-up slot, then quits (play_tick() waits for the
 * file). Only the dedicated slot's old file is removed, so "the file is
 * there" then means "this save wrote it". An app has no state to keep: it
 * is asked to quit at once. */
static void limit_reached(struct play *p, struct game *g, long long now)
{
	char cmd[32];

	p->over_at = now > 0 ? now : 1;
	time_up = 1;
	fprintf(stderr, "x7-frontend: the play time is used up\n");
	if (!p->folder) {
		game_quit(g);
		return;
	}
	/* the place is not loaded yet: a save now would be of the game's
	 * start, and would replace it (or take the state that waits) */
	if (p->pos_pending ||
	    (!p->resumed && sec_resume_pending(p->folder, p->entry))) {
		p->state[0] = 0;
		return;
	}
	if (limit_state_path(p->state, sizeof(p->state))) {
		p->state[0] = 0;	/* no pattern: the banner, then out */
		return;
	}
	if (unlink_state(p->state))
		fprintf(stderr, "x7-frontend: the time's-up slot's old file "
			"was left (a link or no plain file): %s\n", p->state);
	snprintf(cmd, sizeof(cmd), "SAVE_STATE_SLOT %d\n",
		 sec_play_limit_slot());
	emu_send(cmd);
}

/* The time's-up save is on its way: out once the file is there and the
 * banner had its time, or when the wait is over (a save that does not
 * confirm still ends the game: the one SIGTERM still flushes the SRAM) */
static void limit_wait(struct play *p, struct game *g, long long now)
{
	int r;

	if (!p->state[0]) {
		if (now - p->over_at >= SEC_LIMIT_BANNER_MS)
			game_quit(g);
		return;
	}
	r = sec_wait_state(p->state, p->over_at, now);
	if (r == 0 || (r == 1 && now - p->over_at < SEC_LIMIT_BANNER_MS))
		return;
	if (r == 1)
		sec_resume_note(p->folder, p->entry, p->state);
	else
		fprintf(stderr, "x7-frontend: the time's-up state did not "
			"appear: %s\n", p->state);
	game_quit(g);
}

/* The place gets the ".stale" mark, written through to the card: the
 * switcher still offers it, a plain start and the boot resume leave its
 * state 99 alone (it may be older than the in-game saves by then). What
 * cannot be marked is dropped (positions_drop_unmarked()). */
static void place_mark_older(struct play *p, const struct position_id *id)
{
	struct position_id left;

	/* (a slow card can answer twice) */
	if (!positions_mark_stale(p->folder, p->entry, id) ||
	    !positions_mark_stale(p->folder, p->entry, id))
		return;
	positions_drop_unmarked(p->folder, p->entry, id);
	/* a record that has its mark stays (positions.c): the switcher can
	 * still go back to it */
	p->pos_dropped = positions_record_id(p->folder, p->entry, &left) != 0;
	swlog("could not mark %s %s as older: the mark was not written; %s",
	      p->folder, p->entry, p->pos_dropped ?
	      "no record of it can be read now" : "a record is still there");
}

/* The state the time ran out on, loaded once (5.5): when the emulator
 * says where its states go and takes commands. Its slot file must be the
 * one noted (a /run/x7-emu.info left from before is another game's, or
 * says nothing yet). The record goes whether or not the load works: a
 * state that cannot be read is not tried at every start.
 *
 * A position picked in the switcher (launch_position) is slot POS_SLOT:
 * nothing in a record to check, so it is sent as soon as the emulator
 * takes commands; if it never does, the game runs from its start. */
/* An emulator writes its description only once its own start is over:
 * PCSX4All after the BIOS boot and the disc load, at the same point as
 * write_status_files(). A LOAD_STATE_SLOT sent before that is consumed by
 * the pad poll inside psxExecuteBios(); LoadState() there leaves the BIOS
 * waiting for the shell PC forever, so main() never reaches that write and
 * the game never describes itself. Do not send a load until the file is
 * there, however long that takes (a Neo Geo game's first start is over a
 * minute, and the menu's and standby's time pass too): giving up would let
 * the next FN hold or POWER save over a place that was never loaded. */
static int emu_info_ready(void)
{
	char path[600];

	path_of(path, sizeof(path), EMU_INFO);
	return access(path, F_OK) == 0;
}

static void resume_tick(struct play *p, long long now)
{
	char want[600], cmd[32];

	if (!p->resumed && !sec_resume_pending(p->folder, p->entry))
		p->resumed = 1;
	if (p->resumed && !p->pos_pending)
		return;
	if (!emu_info_ready()) {
		p->info_at = 0;
		if (!p->info_late && now - p->started >= RESUME_WAIT_MS) {
			p->info_late = 1;
			fprintf(stderr, "x7-frontend: no emulator info after "
				"%d ms: the saved place waits for it\n",
				RESUME_WAIT_MS);
		}
		return;
	}
	if (!p->info_at)
		p->info_at = now > 0 ? now : 1;
	if (!p->resumed) {
		snprintf(cmd, sizeof(cmd), "LOAD_STATE_SLOT %d\n",
			 sec_play_limit_slot());
		if (!limit_state_path(want, sizeof(want)) &&
		    !strcmp(want, sec_resume_state()) && !emu_send(cmd)) {
			p->resumed = 1;
			/* the time's-up state is the newer: a position of
			 * this game is behind it, and is dropped (also one
			 * still waiting to be loaded) */
			p->pos_pending = 0;
			positions_clear(p->folder, p->entry);
			/* the note goes last, and POWER may save from just
			 * before: cut off in between, it is loaded again */
			power_resume_settled();
			sec_resume_done(p->folder, p->entry);
		} else if (now - p->info_at >= RESUME_WAIT_MS) {
			fprintf(stderr, "x7-frontend: the time's-up state was not "
				"loaded: the emulator did not take it\n");
			sec_resume_done(p->folder, p->entry);
			p->resumed = 1;
		}
	}
	/* after the play-time state is settled: when a switcher pick or the
	 * boot resume has both pending, the play-time one is loaded and the
	 * position dropped above - the newer state wins, deterministically,
	 * not by which line the emulator happened to take second */
	if (p->pos_pending && p->resumed) {
		snprintf(cmd, sizeof(cmd), "LOAD_STATE_SLOT %d\n", POS_SLOT);
		if (!emu_send(cmd)) {
			p->pos_pending = 0;
			/* The place is used once: marked older now, so a plain
			 * start or the boot resume cannot load it over newer
			 * saves, and not when the game ends (a crash or a flat
			 * battery never gets there). The record and picture
			 * stay for the switcher: a game may leave through its
			 * own menu with no fresh save, and the load may be cut
			 * off by a power-off. The next FN hold or POWER writes
			 * a fresh one. No identity to check: nothing could
			 * save over it before this */
			place_mark_older(p, NULL);
		} else if (now - p->info_at >= RESUME_WAIT_MS) {
			fprintf(stderr, "x7-frontend: the position was not loaded: "
				"the emulator did not take it\n");
			p->pos_pending = 0;
			/* the game runs from its start: what is saved in it
			 * from now on is newer than the place */
			place_mark_older(p, NULL);
		}
	}
}

/* x7-hwmon is switching the console off: the games end */
static int power_going_off(void)
{
	char path[600];

	path_of(path, sizeof(path), POWER_OFF_MARK);
	return access(path, F_OK) == 0;
}

/* about twice a second while it runs: the count, the warnings as the
 * emulator's timer banner (5.4), the limit, the resume. x7-hwmon's standby
 * (its state file) holds the count: a game stopped in standby is not
 * played (5.1) - what came before it counts, the standby does not */
static void play_tick(struct play *p, struct game *g)
{
	long long now = now_ms();
	int events, sb;

	display_refresh();
	sb = display_in_standby();
	if (!sb && p->standby) {
		p->standby = 0;
		sec_play_hold(0, now);
	}
	events = sec_play_tick(now);
	if (sb && !p->standby) {
		p->standby = 1;
		sec_play_hold(1, now);
	}

	/* a warning due at the launch (little time left) comes before the
	 * emulator listens: it is sent again until it is taken; a newer
	 * one replaces it */
	sec_play_banner(p->banner, sizeof(p->banner), events);
	if (p->banner[0] && !emu_send(p->banner))
		p->banner[0] = 0;
	if ((events & SEC_OVER) && !p->over_at)
		limit_reached(p, g, now);
	if (p->over_at && !g->term_sent)
		limit_wait(p, g, now);
	/* a game on its way out takes no load: it would be used up and lost */
	if (!p->over_at && !g->term_sent && !power_going_off())
		resume_tick(p, now);
	/* nothing left to load: POWER may save over slot 99 from here */
	if (p->resumed && !p->pos_pending)
		power_resume_settled();
}

/* the play-time lock is over: the parent's PIN and "New day" (pinpick.c)
 * lifted it - no waiting does. B does not end it: there is nothing behind
 * it */
static void play_lock_done(int ok, void *ctx)
{
	(void)ok;
	(void)ctx;
	state = after_lock;
	trans_t = 0;
	force_next_full = 1;
	ui_seq++;
}

/* after a game or an app the time ran out in: the lock screen (5.4);
 * back is the state it gives back */
static void play_lock(int back)
{
	time_up = 0;
	after_lock = back;
	launch_msg[0] = 0;	/* the exit was ours */
	state = ST_LOCK;
	trans_t = 0;
	pinpick_lock_start(PP_LOCK_PLAY, play_lock_done, NULL);
	force_next_full = 1;
	clock_reset = 1;
}

/* The game's environment for child mode's saves (6.1): x7-launch takes
 * X7_SAVE_PROFILE=child to the separate folders. Outside child mode it is
 * not set at all, as before */
static void save_profile_env(void)
{
	const char *p = sec_save_profile();

	if (*p)
		setenv("X7_SAVE_PROFILE", p, 1);
	else
		unsetenv("X7_SAVE_PROFILE");
}

/* ------------------------------------------- positions and the FN hold */

/* Run a tool to its end, at most timeout_ms (a card can hang): its exit
 * status, or -1 when it could not run or had to be killed. The test
 * build's clock is virtual: it steps it as the wait goes by, so a script
 * that hangs still reaches the end. */
static int run_tool(char *const argv[], int timeout_ms)
{
	long long end;
	pid_t pid;
	int st = 0, r;

	pid = fork();
	if (pid == 0) {
		sigset_t none;

		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGQUIT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		/* the wait loop holds signals back for ppoll(): the tool
		 * must not inherit that (its own SIGTERM, its save) */
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		execv(argv[0], argv);
		_exit(127);
	}
	if (pid < 0)
		return -1;
	end = now_ms() + timeout_ms;
	for (;;) {
		r = waitpid(pid, &st, WNOHANG);
		if (r == pid)
			break;
		if (r < 0 && errno != EINTR) {
			kill(pid, SIGKILL);
			while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
				;
			return -1;
		}
		if (now_ms() >= end) {
			fprintf(stderr, "x7-frontend: a tool did not end in "
				"%d s: killed\n", timeout_ms / 1000);
			kill(pid, SIGKILL);
			while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
				;
			return -1;
		}
#ifdef X7_HEADLESS
		vm_now += 100;	/* the 100 ms below, on the script's clock */
#endif
		usleep(100000);
	}
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* The profile the running game belongs to: child mode on at its launch is
 * "child", else "main" (the emulators keep a child''s saves and states
 * apart, so a position is the profile''s own: docs/GAME-SWITCHER.md). */
static char game_profile[8] = "main";

/* x7-position save --profile P <folder> <entry>: the state (slot POS_SLOT)
 * and the picture, written by the one writer of a position. 0 saved, else
 * not (the game goes on). */
static int position_save(const char *folder, const char *entry)
{
	const char *tool = POSITION_TOOL;
	char *argv[8];

#ifdef X7_HEADLESS
	/* the test''s stand-in, which records what it was given */
	if (getenv("X7FE_FAKE_POSITION"))
		tool = getenv("X7FE_FAKE_POSITION");
#endif
	argv[0] = (char *)tool;
	argv[1] = (char *)"save";
	argv[2] = (char *)"--profile";
	argv[3] = game_profile;
	argv[4] = (char *)folder;
	argv[5] = (char *)entry;
	argv[6] = NULL;
	return run_tool(argv, POS_SAVE_WAIT_MS);
}

/* /run/x7-power-resume: what x7-hwmon saves on POWER while the game runs
 * (folder line 1, entry line 2, profile line 3). Written whole by a
 * rename, as the state file; a name with a line break in it cannot be said
 * in lines. It is there only while a game that can be resumed runs and
 * nothing holds it: not while the FN menu is up (the game is stopped then,
 * and POWER must not wait for it - power_resume_hide), not before a start
 * (end_orphans), not for an app, and not while a saved place or the
 * time's-up state is still to be loaded (res_hold): a save then would write
 * slot 99 over the place. */
/* x7-position and x7-hwmon take a folder or entry of 255 bytes at most */
#define RESUME_NAME_MAX	255
static char res_folder[RESUME_NAME_MAX + 1], res_entry[G_ENTRY_MAX];
static char res_profile[8];
static int res_set;		/* the file is wanted while the game runs */
static int res_hold;		/* ...but a load is still to come */

static void power_resume_file(void)
{
	char path[600], tmp[620];
	FILE *f;
	int ok;

	if (res_hold)
		return;
	path_of(path, sizeof(path), POWER_RESUME);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "we");
	if (!f)
		return;
	ok = fprintf(f, "%s\n%s\n%s\n", res_folder, res_entry,
		     res_profile) > 0 &&
	     !fflush(f) && !fsync(fileno(f));
	if (fclose(f))
		ok = 0;
	if (!ok || rename(tmp, path))
		unlink(tmp);
}

/* hold: a load is pending, power_resume_settled() publishes the file */
static void power_resume_write(const char *folder, const char *entry,
			       const char *profile, int hold)
{
	res_set = 0;
	res_hold = hold;
	if (strpbrk(folder, "\r\n") || strpbrk(entry, "\r\n") ||
	    strlen(folder) > RESUME_NAME_MAX ||
	    strlen(entry) > RESUME_NAME_MAX)
		return;
	snprintf(res_folder, sizeof(res_folder), "%s", folder);
	snprintf(res_entry, sizeof(res_entry), "%s", entry);
	snprintf(res_profile, sizeof(res_profile), "%s", profile);
	res_set = 1;
	power_resume_file();
}

/* the FN menu is up: the file goes, so a POWER press then saves nothing and
 * waits for nothing; power_resume_show() puts it back */
static void power_resume_hide(void)
{
	char path[600];

	path_of(path, sizeof(path), POWER_RESUME);
	unlink(path);
}

static void power_resume_show(void)
{
	if (res_set)
		power_resume_file();
}

static void power_resume_settled(void)
{
	if (!res_hold)
		return;
	res_hold = 0;
	power_resume_show();
}

static void power_resume_clear(void)
{
	res_set = 0;
	res_hold = 0;
	power_resume_hide();
}
/* ------------------------------------------------------ the switcher log */

/* The frontend's stderr is on tty1, under the picture: what the FN hold does
 * - or why it does not - would be lost. One line per event is appended to
 * SW_LOG (X7DATA), which x7-position, x7-hwmon and x7-bugreport use too
 * (docs/GAME-SWITCHER.md, "The log"). Bounded: past SW_LOG_MAX the file is
 * cut to its last SW_LOG_KEEP bytes. Every failure is ignored: a card that is
 * read-only or full must cost nothing. */
#define SW_LOG		"/share/system/logs/switcher.log"
#define SW_LOG_MAX	(48 * 1024)
#define SW_LOG_KEEP	(32 * 1024)

static void swlog_trim(const char *path)
{
	char tmp[640], *buf;
	struct stat st;
	size_t skip;
	ssize_t n;
	int in, out;

	in = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (in < 0)
		return;
	if (fstat(in, &st) || st.st_size <= SW_LOG_MAX ||
	    !(buf = malloc(SW_LOG_KEEP))) {
		close(in);
		return;
	}
	n = pread(in, buf, SW_LOG_KEEP, st.st_size - SW_LOG_KEEP);
	close(in);
	if (n > 0) {
		/* from the first whole line */
		for (skip = 0; skip < (size_t)n && buf[skip] != '\n'; skip++)
			;
		skip = skip < (size_t)n ? skip + 1 : 0;
		snprintf(tmp, sizeof(tmp), "%s.tmp", path);
		out = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW |
			   O_CLOEXEC, 0644);
		if (out >= 0) {
			if (write(out, buf + skip, (size_t)n - skip) !=
			    (ssize_t)((size_t)n - skip) ||
			    rename(tmp, path))
				unlink(tmp);
			close(out);
		}
	}
	free(buf);
}

static int vswlog(const char *fmt, va_list ap)
{
	char path[600], line[600];
	struct timespec up;
	struct tm tm;
	time_t t = time(NULL);
	struct stat st;
	int fd, n, len;

	clock_gettime(CLOCK_MONOTONIC, &up);
	localtime_r(&t, &tm);
	n = snprintf(line, sizeof(line),
		     "%04d-%02d-%02d %02d:%02d:%02d up=%ld.%ld frontend: ",
		     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
		     tm.tm_hour, tm.tm_min, tm.tm_sec,
		     (long)up.tv_sec, (long)(up.tv_nsec / 100000000));
	if (n < 0 || (size_t)n >= sizeof(line) - 2)
		return 0;
	vsnprintf(line + n, sizeof(line) - (size_t)n - 1, fmt, ap);
	len = (int)strlen(line);
	line[len++] = '\n';
	path_of(path, sizeof(path), SW_LOG);
	fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW |
		  O_CLOEXEC, 0644);
	if (fd < 0 && errno == ENOENT) {
		char dir[600], *slash;

		snprintf(dir, sizeof(dir), "%s", path);
		slash = strrchr(dir, '/');
		if (slash) {
			*slash = 0;
			mkdir(dir, 0755);
		}
		fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW |
			  O_CLOEXEC, 0644);
	}
	if (fd < 0)
		return 0;
	if (write(fd, line, (size_t)len) != (ssize_t)len) {
		/* full or read-only: the caller keeps the line for later */
		close(fd);
		return 0;
	}
	if (fstat(fd, &st) == 0 && st.st_size > SW_LOG_MAX)
		swlog_trim(path);
	close(fd);
#ifdef X7_HEADLESS
	/* the test build has no X7DATA log to read back: the checks read
	 * this line, once it is really in the file */
	line[len - 1] = 0;
	fprintf(stderr, "x7fe: log %s\n", line + n);
#endif
	return 1;
}

static void swlog(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	(void)vswlog(fmt, ap);
	va_end(ap);
}

/* the same line for the other files of the frontend (usbxfer.c's cable and
 * transfer lines): "<date> up=<s> frontend: <text>" in the switcher log.
 * 1 when it was written, 0 when not. */
int fe_log(const char *fmt, ...)
{
	va_list ap;
	int ok;

	va_start(ap, fmt);
	ok = vswlog(fmt, ap);
	va_end(ap);
	return ok;
}

/* ------------------------------------------------------------ FN, held */

/* What the kernel's key bitmaps of the watched devices say, for the log (and
 * as a second opinion on "FN is down"): the device with BTN_MODE set, and
 * the first other key set anywhere. */
#ifndef X7_HEADLESS
struct fn_scan {
	int fn;
	char fn_dev[64];
	int other;		/* a key other than FN is down on some device */
	int ocode;
	char odev[64];
};

static void fn_scan(struct fn_scan *s)
{
	memset(s, 0, sizeof(*s));
	{
		struct pollfd fds[WATCH_MAX];
		unsigned char keys[(KEY_MAX + 8) / 8];
		int i, n = watch_fds(fds, WATCH_MAX), b;

		for (i = 0; i < n; i++) {
			char name[64] = "?";

			if (fds[i].fd < 0 ||
			    ioctl(fds[i].fd, EVIOCGKEY(sizeof(keys)), keys))
				continue;
			for (b = 0; b <= KEY_MAX; b++) {
				if (!(keys[b / 8] & (1 << (b % 8))))
					continue;
				ioctl(fds[i].fd, EVIOCGNAME(sizeof(name)), name);
				if (b == BTN_MODE && !s->fn) {
					s->fn = 1;
					snprintf(s->fn_dev, sizeof(s->fn_dev),
						 "%s", name);
				} else if (b != BTN_MODE && !s->other) {
					s->other = 1;
					s->ocode = b;
					snprintf(s->odev, sizeof(s->odev),
						 "%s", name);
				}
			}
		}
	}
}
#endif

/* Is FN held right now, and is another button held with it?
 * The events say it (input.c reads them for the tap too, which is proven on
 * the console): FN went down and nothing else was pressed since. The key
 * bitmap (EVIOCGKEY) is only a second opinion for "FN is down" - it is
 * what a device rescan loses - and never says "another key": a bit stuck
 * on some device must not make the hold impossible. A button already held
 * when FN goes down is not seen, as a tap never saw it either. */
static int fn_held(int *other)
{
#ifdef X7_HEADLESS
	*other = script_fn_other;
	return script_fn;
#else
	struct fn_scan sc;
	long long since;
	int down, eother, code;
	const char *dev;

	fn_scan(&sc);
	watch_fn_info(&down, &eother, &since, &code, &dev);
	*other = eother;
	return down || sc.fn;
#endif
}

/* One line of what both sources say, for the log */
static void fn_describe(char *buf, size_t n)
{
#ifdef X7_HEADLESS
	snprintf(buf, n, "script: fn=%d other=%d", script_fn, script_fn_other);
#else
	struct fn_scan sc;
	long long since;
	int down, eother, code;
	const char *dev;

	fn_scan(&sc);
	watch_fn_info(&down, &eother, &since, &code, &dev);
	/* which key it was is not logged: the log goes into bug reports */
	snprintf(buf, n, "events: fn_down=%d other=%d(on '%s'); "
		 "key state: fn on '%s', other %d(on '%s')",
		 down, eother, eother ? dev : "",
		 sc.fn ? sc.fn_dev : "-", sc.other,
		 sc.other ? sc.odev : "");
#endif
}

/* the devices the game is watched with, once per game */
static void swlog_devices(void)
{
#ifndef X7_HEADLESS
	struct pollfd fds[WATCH_MAX];
	char list[400] = "";
	int i, n = watch_fds(fds, WATCH_MAX);
	size_t o = 0;

	for (i = 0; i < n && o < sizeof(list) - 80; i++) {
		unsigned long keys[(KEY_MAX + 8 * sizeof(long)) /
				   (8 * sizeof(long))];
		char name[64] = "?";
		int fn = 0;

		if (fds[i].fd < 0)
			continue;
		ioctl(fds[i].fd, EVIOCGNAME(sizeof(name)), name);
		memset(keys, 0, sizeof(keys));
		if (ioctl(fds[i].fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0)
			fn = (keys[BTN_MODE / (8 * sizeof(long))] >>
			      (BTN_MODE % (8 * sizeof(long)))) & 1;
		/* i18n: no */
		o += (size_t)snprintf(list + o, sizeof(list) - o, "%s'%s'%s",
				      o ? ", " : "", name, fn ? " (FN)" : "");
	}
	swlog("watching %d device(s): %s", n, list);
#endif
}

struct fn_hold {
	int on;			/* FN down alone since */
	long long since;
	int done;		/* acted: wait for the release */
	int logged;		/* HL_* : what this hold has said already */
	int voided;		/* another key was pressed since FN went down:
				   no hold for the rest of this press */
	long long t_down;	/* when FN went down, for the log */
};
#define HL_DOWN		1
#define HL_OTHER	2
#define HL_WHY		4

/* One loop: FN held alone for the set time in a game saves the position,
 * ends the game as Exit Game does and opens the switcher on the way back.
 * A tap is input.c's (the menu); anything else held with FN cancels it, and
 * so does a failure: the game goes on. Every step is in the switcher log. */
static void fn_hold_tick(struct fn_hold *h, struct game *g, struct play *p,
			 const char *folder, const char *entry)
{
	int other, held = fn_held(&other);
	const char *why = NULL;
	long long t0;
	int rc, hold_ms;

	if (held && !(h->logged & HL_DOWN)) {
		char d[320];

		h->logged |= HL_DOWN;
		h->t_down = now_ms();
		fn_describe(d, sizeof(d));
		swlog("FN down. %s", d);
	}
	/* FN, VOL+ for the brightness, VOL+ let go: the press stays void until
	 * FN itself is let go, or the timer would start again and end the game
	 * (easy at 0.5 s). The events forget the other key at a rescan too */
	if (held && other)
		h->voided = 1;
	if (held && h->voided)
		other = 1;
	if (held && other && !(h->logged & HL_OTHER)) {
		char d[320];

		h->logged |= HL_OTHER;
		fn_describe(d, sizeof(d));
		swlog("FN with another key: this is no hold. %s", d);
	}
	if (p->over_at)
		why = "the play-time limit is up";
	else if (p->standby)
		why = "the console is in standby";
	else if (g->term_sent)
		why = "the game is already ending";
	else if (quit_sig)
		why = "the console is going down";
	if (held && !other && why && !(h->logged & HL_WHY)) {
		h->logged |= HL_WHY;
		swlog("FN held but not acted on: %s", why);
	}
	if (!held || other || why) {
		h->on = 0;
		h->since = 0;
		if (!held) {
			if (h->logged & HL_DOWN)
				swlog("FN up after %lld ms%s", now_ms() - h->t_down,
				      h->done ? " (the hold had acted)" :
				      " (shorter than the hold time: no hold)");
			h->done = 0;
			h->logged = 0;
			h->voided = 0;
		}
		return;
	}
	if (h->done)
		return;
	if (!h->on) {
		h->on = 1;
		h->since = now_ms();
		return;
	}
	hold_ms = sysconf_gs_hold_ms();
	if (now_ms() - h->since < hold_ms)
		return;
	h->done = 1;
	swlog("FN held alone for %d ms: the hold is complete (game %s / %s, "
	      "app=%d, Game Switcher setting %s)", hold_ms,
	      folder ? folder : "(none)", entry ? entry : "(none)",
	      g->app != 0, sysconf_get_bool(SC_GAME_SWITCHER, 1) ? "on" : "off");
	if (!folder || !entry) {
		swlog("skipped: this game has no folder/entry to keep a "
		      "position under");
		return;
	}
	if (g->app) {
		swlog("skipped: an app has no state to save");
		return;
	}
	if (!sysconf_get_bool(SC_GAME_SWITCHER, 1)) {
		swlog("skipped: the Game Switcher setting is off");
		return;
	}
	if (getenv("X7FE_SAFE")) {
		/* slot 99 would be saved over the place never loaded */
		swlog("skipped: a safe start saves no position");
		g->notice = T("Safe start: settings and game positions are "
			      "not saved");
		return;
	}
	if (!p->resumed || p->pos_pending) {
		/* slot 99 would be saved over a place not yet loaded. The
		 * FN menu says so: nothing else of ours shows over a game,
		 * and Exit Game is there if the emulator never gets ready */
		swlog("skipped: the saved place is not loaded yet");
		g->notice = T("The game can't take commands yet.");
		return;
	}
	t0 = now_ms();
	rc = position_save(folder, entry);
	swlog("x7-position save %s %s (profile %s): exit %d after %lld ms "
	      "(0 saved, 1 it failed - its own line says why, 2 usage, "
	      "127 could not be run, -1 killed after %d s)", folder, entry,
	      game_profile, rc, now_ms() - t0, POS_SAVE_WAIT_MS / 1000);
	if (rc) {
		/* The save is the only copy of this session's progress: a
		 * card full or a write error must never be turned into a
		 * quit, boot resume or not. Say why and keep playing. */
		fprintf(stderr, "x7-frontend: the position was not saved: "
			"the game goes on\n");
		/* said by the FN menu, as a refusal above: a toast of ours
		 * is not drawn over a running game */
		g->notice = T("Could not save the position: the game goes on");
		return;
	} else
		p->saved = 1;		/* a fresh position: no older mark to keep */
	game_check(g);
	if (g->exited) {
		swlog("the game had ended meanwhile: no switcher");
		return;
	}
	switcher_after_game = 1;
	snprintf(switcher_folder, sizeof(switcher_folder), "%s", folder);
	snprintf(switcher_entry, sizeof(switcher_entry), "%s", entry);
	swlog("the game is asked to quit (SIGTERM, as Exit Game); the "
	      "switcher follows");
	game_quit(g);		/* as Exit Game: one SIGTERM, its save */
}

/* The menu was up: FN's presses in it are the menu's, not a hold. One still
 * held when it closes (Continue) starts nothing. */
static void fn_hold_after_menu(struct fn_hold *h)
{
	int other;

	h->on = 0;
	h->since = 0;
	h->done = fn_held(&other);
}

/* Wait for the game, watching the buttons beside it for a tap of FN and
 * for FN held alone (the Game Switcher); returns its wait status. group: a
 * user app, whose x7-sandbox leads the process group the in-game menu stops
 * (struct game). folder and entry: the game's (its resume, position and
 * time's-up save), NULL for an app. position: load slot POS_SLOT once the
 * emulator is up. */
static int wait_game(pid_t pid, const char *emu, int group, int app,
		     const char *folder, const char *entry, int position)
{
	struct game g = { .pid = pid, .emu = emu, .group = group,
			  .app = app, .folder = folder, .entry = entry };
	struct sigaction sa, old_sa;
	sigset_t block, old_mask;
	struct fn_hold hold;
	struct play p;
	struct position_id pos_id;
	int have_pos_id, fn, cut;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_child;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGCHLD, &sa, &old_sa);
	/* held back except inside ppoll(): a signal between looking and
	 * sleeping would otherwise not be seen until the next one */
	sigemptyset(&block);
	sigaddset(&block, SIGCHLD);
	sigaddset(&block, SIGTERM);
	sigaddset(&block, SIGHUP);
	sigprocmask(SIG_BLOCK, &block, &old_mask);
	g.wait_mask = old_mask;
	sigdelset(&g.wait_mask, SIGCHLD);
	sigdelset(&g.wait_mask, SIGTERM);
	sigdelset(&g.wait_mask, SIGHUP);

	/* the play time counts from the launch (docs/SECURITY.md 5.1);
	 * nothing is counted or written without an allowance in force */
	memset(&p, 0, sizeof(p));
	p.folder = folder;
	p.entry = entry;
	p.resumed = !folder || !entry;
	p.pos_pending = position && folder && entry;
	/* remember the record we picked: a POWER save during this game
	 * replaces it (and writes boot-resume), and must not be marked older */
	have_pos_id = p.pos_pending &&
		      !positions_record_id(folder, entry, &pos_id);
	p.pos_id = have_pos_id ? &pos_id : NULL;
	p.started = now_ms();
	/* a start that does not load the saved place (a safe start, the Game
	 * Switcher off, the time's-up state, a record or mark the card does
	 * not give) plays on: what is saved in the game from here is newer.
	 * Marked now, as a crash or a flat battery never gets to the end; the
	 * switcher still offers it */
	if (!p.pos_pending && folder && entry &&
	    positions_unmarked(folder, entry)) {
		positions_boot_drop(folder, entry);
		place_mark_older(&p, NULL);
	}
	memset(&hold, 0, sizeof(hold));
	time_up = 0;
	sec_play_start(p.started);
	watch_open();
	/* a tap of FN must end before the hold begins, whatever the time set */
	watch_set_tap_ms(sysconf_gs_hold_ms());
	swlog("game started: %s / %s (%s, profile %s, Game Switcher %s, "
	      "power resume %s)", folder ? folder : "(app)",
	      entry ? entry : "-", emu, game_profile,
	      sysconf_get_bool(SC_GAME_SWITCHER, 1) ? "on" : "off",
	      sysconf_get_bool(SC_POWER_RESUME, 1) ? "on" : "off");
	swlog_devices();
	for (;;) {
		struct pollfd fds[WATCH_MAX];
		struct timespec ts = { 0, 500 * 1000000L };
		int n;

		game_check(&g);
		if (g.exited)
			break;
		/* asked to stop while the game runs (also just before it
		 * started): pass it on once, so it saves and quits */
		if (quit_sig)
			game_quit(&g);
		play_tick(&p, &g);
		/* a box that ignores the SIGTERM (Exit Game, the time's-up
		 * save): ended, or nothing could (SF1) */
		game_reap(&g, now_ms());
		mem_note_game(pid);	/* the Memory page: the game's peak */
		/* the FN hold is timed from the kernel's key state, not
		 * from an event: it is read before the wait, so that its
		 * own 3 seconds start at once and the wait is short while
		 * it runs */
		fn_hold_tick(&hold, &g, &p, folder, entry);
		n = watch_fds(fds, WATCH_MAX);
#ifdef X7_HEADLESS
		ts.tv_nsec = 16 * 1000000L;
		vm_now += 16;
#else
		/* the 3-second hold is timed to the 100 ms it needs, not
		 * the half second the loop waits at most */
		if (hold.on && ts.tv_nsec > 100 * 1000000L)
			ts.tv_nsec = 100 * 1000000L;
#endif
		ppoll(fds, n, &ts, &g.wait_mask);
		/* no menu once the time is up: the save and the exit are
		 * under way (FN is taken and dropped). The play up to the
		 * press counts first - its warnings, the limit itself (then
		 * no menu) - and the menu's own time does not (5.1): the
		 * count is held while it is up */
		fn = watch_read();
		if (g.notice)		/* a refused hold */
			fn = 1;
		if (fn && !quit_sig && !p.over_at) {
			play_tick(&p, &g);
			if (!p.over_at) {
				sec_play_hold(1, now_ms());
				/* the game is stopped while the menu is up: no
				 * POWER save then (x7-hwmon would wait for a
				 * game that cannot answer) */
				power_resume_hide();
				g.place_pending = !p.resumed || p.pos_pending ||
						  getenv("X7FE_SAFE");
				ingame_menu(&g);
				g.notice = NULL;
				if (!g.term_sent && !g.exited)
					power_resume_show();
				if (!p.standby)
					sec_play_hold(0, now_ms());
				fn_hold_after_menu(&hold);
			}
		} else {
			fn_hold_tick(&hold, &g, &p, folder, entry);
		}
#ifdef X7_HEADLESS
		if (script_done())
			kill(pid, SIGKILL);	/* the test is over */
#endif
	}
	/* The power went off before the place was loaded (S90x7games ends
	 * the games before it stops us). The place is as it was: the next
	 * start goes back to it (POWER wrote nothing, as the load was
	 * pending; the boot resume's own marker was used up as it started).
	 * Not after Exit Game: that game was left. */
	cut = p.pos_pending && !g.left && power_going_off();
	if (cut && sysconf_get_bool(SC_POWER_RESUME, 1) &&
	    positions_has(folder, entry) &&
	    positions_boot_mark(folder, entry))
		swlog("could not point the next start at %s %s", folder, entry);
	/* A switcher pick keeps its position, marked older when the load was
	 * sent (resume_tick); a game that ends without a fresh save (its own
	 * Quit/Exit, a crash, a kill) is marked again. A no-op when the hold
	 * saved, the time's-up state cleared it, a POWER save replaced it,
	 * or a boot marker names it. One never loaded is left as it was:
	 * marked, the next save would take its place. None without the
	 * record's identity from the launch (it could not be read then):
	 * nothing would tell POWER's save from the old place, which the
	 * load has already marked or dropped. */
	if (from_switcher && !p.saved && folder && entry) {
		if (!p.pos_pending && !p.pos_dropped && p.pos_id)
			place_mark_older(&p, p.pos_id);
		if (!p.pos_dropped) {
			/* Exit from either menu keeps the position; come back
			 * to the switcher on it, not to the game's cartridge
			 * or page. The FN hold's fresh save set this already
			 * (p.saved). Use the record's entry: a legacy record
			 * names the folder, not the game now inside it. */
			char rec_entry[sizeof(switcher_entry)];

			switcher_after_game = 1;
			snprintf(switcher_folder, sizeof(switcher_folder),
				 "%s", folder);
			if (!positions_record_entry(folder, entry, rec_entry,
						    sizeof(rec_entry)))
				snprintf(switcher_entry, sizeof(switcher_entry),
					 "%s", rec_entry);
			else
				snprintf(switcher_entry, sizeof(switcher_entry),
					 "%s", entry);
		}
	}
	watch_close();
	mem_game_end();
	sec_play_stop(now_ms());
	/* an app may have made wrong PIN tries (the File Manager asks for the
	 * PIN itself): the count and the wait are on the card, and the lock
	 * screens that follow show them */
	sec_refresh_fail();
	/* the limit reached in the last count, as the game ended by
	 * itself: the lock screen all the same */
	if (sec_limit_locked())
		time_up = 1;
	sigprocmask(SIG_SETMASK, &old_mask, NULL);
	sigaction(SIGCHLD, &old_sa, NULL);
	/* Exit Game before the emulator could catch it (x7-launch still
	 * waiting for memory): asked for, not a crash */
	fb_wc_restore();
	if (g.term_sent && WIFSIGNALED(g.status) &&
	    (WTERMSIG(g.status) == SIGTERM ||
	     (g.killed && WTERMSIG(g.status) == SIGKILL)))
		return 0;
	return g.status;
}

/* After the game or the app. The console is going down (a SIGTERM came
 * while it ran, and was passed on to it): its saves are on the card
 * (sync), so the screen and the buttons are not taken back - the main
 * loop leaves at once, without a mode set or a wait for the pad. 1: leave
 * now */
static int quitting_after_game(void)
{
	return quit_sig != 0;
}

/* the screen, the buttons and the buffers again, for the menu */
static void back_to_menu(void)
{
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: t=%lld ms: back to the menu: the screen and "
		"the buttons again\n", vm_now);
#endif
	if (gfx_alloc())
		to_browser();
	input_open(1000);
}

/* ------------------------------------------------------------ the apps */

#define APP_ARGS	8
#define APP_FILE	"/run/x7-emu.app"	/* x7-launch: an app runs */

static int app_launch;		/* the launch under way is an app's */
static char app_exec[96], app_name[32];

void start_app(const char *exec, const char *id)
{
	if (usbx_full()) {
		usbx_held.app = 1;
		snprintf(usbx_held.exec, sizeof(usbx_held.exec), "%s", exec);
		snprintf(usbx_held.id, sizeof(usbx_held.id), "%s", id);
		usbx_ask_launch(held_go);
		return;
	}
	/* child mode: the allowance counts apps too; an app the mode hides
	 * is not on the Apps tab - this is the last word (5.4) */
	if (sec_limit_locked()) {
		set_toast(T("Play time is over for today"));
		return;
	}
	if (!sec_app_visible(id))
		return;
	if (game_running()) {
		set_toast(T("A game is already running (started from the "
			    "USB shell?)"));
		return;
	}
	snprintf(app_exec, sizeof(app_exec), "%s", exec);
	snprintf(app_name, sizeof(app_name), "%s", id);
	read_ram_state();
	rom_cache_pending = 0;
	launch_msg[0] = 0;
	app_launch = 1;
	/* no stage for an app: the first frame is the black one */
	state = ST_LAUNCH;
	trans_t = 0;
	black_done = 0;
	crt_begun = 0;
}

int launch_is_app(void)
{
	return app_launch;
}

/* the child: x7-launch with the app's arguments */
static void __attribute__((noreturn)) exec_app(char *exec)
{
	char *argv[APP_ARGS + 2], *save;
	int n = 0;

	signal(SIGPIPE, SIG_DFL);
	signal(SIGINT, SIG_DFL);
	signal(SIGQUIT, SIG_DFL);
	signal(SIGTERM, SIG_DFL);
	signal(SIGHUP, SIG_DFL);
	setenv("X7_EXTERNAL_MENU", "1", 1);
	save_profile_env();
	/* the launcher is always ours: a .app gives only its arguments
	 * (no shell, no other program) */
	argv[n++] = (char *)LAUNCH;
	for (argv[n] = strtok_r(exec, " \t", &save); argv[n] && n <= APP_ARGS;
	     argv[n] = strtok_r(NULL, " \t", &save))
		n++;
	argv[n] = NULL;
#ifdef X7_HEADLESS
	{
		/* the stand-in gets the same arguments: "$@" */
		char *sh[APP_ARGS + 6];
		int i, k = 0;

		sh[k++] = (char *)"sh";
		sh[k++] = (char *)"-c";
		sh[k++] = getenv("X7FE_FAKE_GAME");
		for (i = 0; i < n; i++)
			sh[k++] = argv[i];
		sh[k] = NULL;
		execv("/bin/sh", sh);
	}
#else
	execv(LAUNCH, argv);
#endif
	_exit(127);
}

static void run_app(void)
{
	char msg[160], path[600];
	pid_t pid;
	int status = 0;

	black_done = 0;
	app_launch = 0;
	power_resume_clear();	/* an app leaves no position: nothing for POWER */
	if (game_running()) {
		set_toast(T("A game is already running (started from the "
			    "USB shell?)"));
		state = ST_PAGE;
		trans_t = 0;
		force_next_full = 1;
		return;
	}
	/* the same memory as for a game: the emulators need nearly all
	 * of it. The Games tab's open system keeps its list */
	slide_end();
	storage_release();	/* the Storage pages' scan and shelves */
	egg_release();		/* About's Easter egg */
	batpage_release();	/* the Battery page's picture */
	games_models_free(cur_sys);
	games_lists_free(cur_sys);
	gfx_release();
	r3d_release();
	games_label_free();
#ifdef __GLIBC__
	malloc_trim(0);
#endif
	sfx_release();		/* the sound card is the app's now */
	/* a card app has no emulator: the Memory page says "App", not
	 * "RetroArch · <id>" (§7 Q13). Built-ins keep NULL = "App" too. */
	mem_game_begin(app_name,
		       !strncmp(app_exec, "--userapp ", 10) ? "" : NULL);
#ifndef X7_HEADLESS
	fb_release();
	input_close();
	pad_poll(8);
	pid = fork();
	if (pid == 0)
		exec_app(app_exec);
	if (pid > 0)
		status = wait_game(pid, app_name, 1, GAME_APP, NULL, NULL, 0);
	pad_poll(16);
	sync();
	if (!quitting_after_game() && fb_open())
		to_browser();
#else
	pid = 0;
	fprintf(stderr, "x7fe: t=%lld ms: launching app: %s %s (headless)\n",
		vm_now, LAUNCH, app_exec);
	if (getenv("X7FE_FAKE_GAME")) {
		pid = fork();
		if (pid == 0)
			exec_app(app_exec);
		if (pid > 0) {
			fake_pid = pid;
			status = wait_game(pid, app_name, 1, GAME_APP, NULL,
					   NULL, 0);
			fprintf(stderr, "x7fe: t=%lld ms: app over, status "
				"%d\n", vm_now, status);
		}
	}
#endif
	/* x7-launch exec'd the app: nothing else says it is gone */
	path_of(path, sizeof(path), APP_FILE);
	unlink(path);
	if (quitting_after_game())
		return;
	overlay_resync();

	msg[0] = 0;
	if (pid < 0)
		snprintf(msg, sizeof(msg), "%s", T("Could not start the app."));
	else if (WIFSIGNALED(status))
		snprintf(msg, sizeof(msg), T("The app crashed (signal %d). "
			 "Log: /share/system/logs/last-game.log"),
			 WTERMSIG(status));
	else if (WIFEXITED(status) && WEXITSTATUS(status) == 6)
		/* x7-launch refused it: one of the two built-in emulators,
		 * which child mode never offers */
		snprintf(msg, sizeof(msg), "%s",
			 T("Not available in child mode"));
	else if (WIFEXITED(status) && WEXITSTATUS(status))
		snprintf(msg, sizeof(msg), T("The app stopped with error %d. "
			 "Log: /share/system/logs/last-game.log"),
			 WEXITSTATUS(status));
	back_to_menu();
	/* the time ran out in the app: the lock screen, then the Apps tab */
	if (time_up) {
		play_lock(ST_PAGE);
		return;
	}
	/* back on the Apps tab, where it was left: no return animation */
	state = ST_PAGE;
	trans_t = 0;
	force_next_full = 1;
	ui_seq++;
	if (msg[0])
		set_toast(msg);
	clock_reset = 1;
}

/* the child: x7-launch, which execs the emulator */
static void __attribute__((noreturn)) exec_game(const char *emu,
						const char *file)
{
	signal(SIGPIPE, SIG_DFL);
	signal(SIGINT, SIG_DFL);
	signal(SIGQUIT, SIG_DFL);
	/* not our flag-only handler: S90x7games and init stop the
	 * emulator with SIGTERM, which makes it write its saves */
	signal(SIGTERM, SIG_DFL);
	signal(SIGHUP, SIG_DFL);
	/* FN belongs to our menu, not to PCSX4All's */
	setenv("X7_EXTERNAL_MENU", "1", 1);
	save_profile_env();
#ifdef X7_HEADLESS
	/* the stand-in gets the launcher's arguments: $0 the launcher, $1
	 * and $2 what it would be given (a port's: --port <id>) */
	execl("/bin/sh", "sh", "-c", getenv("X7FE_FAKE_GAME"), LAUNCH, emu,
	      file, (char *)NULL);
#else
	execl(LAUNCH, LAUNCH, emu, file, (char *)NULL);
#endif
	_exit(127);
}

#define PORT_FILE	"/run/x7-emu.port"	/* x7-launch: a port runs */

/* What a port's end says. x7-launch --port refuses before the port runs
 * with 6 (child mode does not allow it), 7 (damaged, or not for this
 * console: it checked the port again, the card may have changed since the
 * list was read; x7-portcfg asked again says which), 8 (its game files
 * are missing), 4 (a game or an app is running already), 3 or 2 (no data
 * partition or no config for the box; bad usage); it writes /run/x7-emu.port only once it starts the port,
 * so a 6-8 with that file there is the port's own exit status (refused:
 * the file was not there). 125 is the box itself failing (x7-sandbox
 * fails closed after the file is written: the kernel lacks what a port
 * needs, CONFIG_IPC_NS). Else as for a game */
static void port_msg(char *msg, size_t n, pid_t pid, int status,
		     int refused, const char *id)
{
	struct portinfo *pi = NULL;

	int code = WIFEXITED(status) ? WEXITSTATUS(status) : 0;

	if (pid < 0)
		snprintf(msg, n, "%s", T("Could not start the port."));
	else if (WIFSIGNALED(status))
		snprintf(msg, n, T("The port crashed (signal %d). Log: "
				   "/share/system/logs/last-game.log"),
			 WTERMSIG(status));
	else if (refused && code == 6)
		snprintf(msg, n, "%s", T("Not available in child mode"));
	else if (refused && code == 7)
		snprintf(msg, n, "%s",
			 (pi = malloc(sizeof(*pi))) && !ports_check(id, pi) &&
			 pi->state == GPORT_ARCH ?
			 T("Not a port for this console") : T("Damaged port"));
	else if (refused && code == 8)
		snprintf(msg, n, "%s", T("Needs game files"));
	/* 4: something else started a game or an app meanwhile (the USB
	 * shell: the frontend looked just before); 2, 3: x7-launch's own
	 * usage or no data partition / no config for the box */
	else if (refused && code == 4)
		snprintf(msg, n, "%s", T("A game is already running (started "
					 "from the USB shell?)"));
	else if (refused && (code == 2 || code == 3))
		snprintf(msg, n, "%s", T("Could not start the port."));
	/* 125: x7-sandbox fails closed before the port runs - on a console
	 * whose kernel has no IPC namespace (CONFIG_IPC_NS), which a port
	 * needs. It is the box's own "the box could not be built" code; the
	 * mirror of a port that itself exits 125 is told apart only in the
	 * log (the sandbox's one line comes first there) */
	else if (code == 125)
		snprintf(msg, n, "%s", T("This port needs a newer X7 Game system."));
	else if (code)
		snprintf(msg, n, T("The port stopped with error %d. Log: "
				   "/share/system/logs/last-game.log"), code);
	else {
		const char *warn = games_share_problem();

		if (warn)
			snprintf(msg, n, "%s", warn);
	}
	free(pi);
}

/* The emulator a game of system <s> (games_get(sys)) is started with: the
 * game's own choice, else for an arcade system the core that runs the set,
 * else the system's default, else the first installed one. A name that is
 * not installed any more ends the search there: the first installed one is
 * used, the steps between are not tried again. The system default is
 * looked up even when the entry cannot be read: the game's own choice then
 * simply does not exist. *have_entry and entry: the game's key (n bytes).
 * NULL: the system has no emulator. */
static const char *launch_emu_of(const struct gsystem *s, int sys, int game,
				 const struct ggame *list, char *entry,
				 size_t n, int *have_entry)
{
	const char *emu = NULL, *saved;
	int i;

	*have_entry = 0;
	if (!s || !s->nemu)
		return NULL;
	*have_entry = !games_entry(sys, game, entry, n);
	saved = *have_entry ? games_setting_own(sys, game, "emulator") : NULL;
	/* an arcade system: the core that runs the set, before the
	 * system's default (the game's own choice still wins) */
	if (!saved && s->nemu > 1) {
		const char *cores[G_MAX_EMU];
		struct arcade_info a;
		char set[32];
		int k;

		for (k = 0; k < s->nemu; k++)
			cores[k] = s->emu[k];
		if (!arcadedb_set_of(list[game].file, set, sizeof(set)) &&
		    !arcadedb_find_any(cores, s->nemu, set, &a))
			saved = a.core;
	}
	if (!saved)
		saved = settings_get(s->folder, "*", "emulator");
	if (saved)
		for (i = 0; i < s->nemu; i++)
			if (!strcmp(saved, s->emu[i]))
				emu = s->emu[i];
	return emu ? emu : s->emu[0];
}

/* Is the Neo Geo core's cache file of set <set> for the game file <file>
 * there already, and complete? The core keeps it in the save folder
 * RetroArch gives it, which x7-launch sets up: saves/<system>/ for a game
 * at the top of its system's folder, saves/.folders/<system>/<sub-folders>/
 * for one below, both under saves-<profile>/ instead for a save profile
 * (child mode). Its header (neo_romcache.cpp NeoCacheHeader) starts with
 * the magic, the version and "complete", which is 1 once the build is
 * done: a build cut short (power off) leaves 0 and is built again. 0 when
 * it cannot tell (a file outside /share/roms). */
static int rom_cache_built(const char *file, const char *set)
{
	static const char magic[] = "FBA2012 NEOCACHE";
	char roms[600], logical[900], path[1100];
	const char *rel, *slash, *last, *profile = sec_save_profile();
	unsigned char h[24];
	size_t n;
	ssize_t got;
	int w, fd;

	path_of(roms, sizeof(roms), "/share/roms/");
	n = strlen(roms);
	if (strncmp(file, roms, n))
		return 0;
	rel = file + n;			/* <system>/[<folders>/]<file> */
	slash = strchr(rel, '/');
	last = strrchr(rel, '/');
	if (!slash || slash == rel)
		return 0;
	if (last == slash)		/* at the top of its system's folder */
		w = snprintf(logical, sizeof(logical), "/share/saves%s%s/%.*s",
			     *profile ? "-" : "", profile,
			     (int)(slash - rel), rel);
	else
		w = snprintf(logical, sizeof(logical),
			     "/share/saves%s%s/.folders/%.*s", *profile ? "-" : "",
			     profile, (int)(last - rel), rel);
	if (w < 0 || (size_t)w >= sizeof(logical) - 64)
		return 0;
	snprintf(logical + w, sizeof(logical) - (size_t)w,
		 "/fbalpha2012_neogeo_cache/%s.cache", set);
	path_of(path, sizeof(path), logical);
	fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	if (fd < 0)
		return 0;
	got = read(fd, h, sizeof(h));
	close(fd);
	return got == (ssize_t)sizeof(h) && !memcmp(h, magic, 16) &&
	       h[20] == 1 && !h[21] && !h[22] && !h[23];	/* LE 1 */
}

/* Does the game start with the Neo Geo core, and is it one of the sets
 * that core keeps in a ROM cache file (arcade_db.h's ARCADE_ROM_CACHE:
 * about 60 MB of graphics and sound and up), with no cache file yet? Its
 * first start builds the file on the black frame, for 15 s to over a
 * minute: the frame says about how long. The estimate in seconds, or 0. */
static int rom_cache_game(const struct gsystem *s, int sys, int game,
			  const struct ggame *list)
{
	char entry[G_ENTRY_MAX], set[32];
	struct arcade_info a;
	const char *emu;
	int have_entry;

	if (!s || ports_is(s->folder))
		return 0;
	emu = launch_emu_of(s, sys, game, list, entry, sizeof(entry),
			    &have_entry);
	if (!emu || strcmp(emu, "fbalpha2012_neogeo") ||
	    arcadedb_set_of(list[game].file, set, sizeof(set)) ||
	    arcadedb_find(emu, set, &a) || !a.rom_cache)
		return 0;
	if (rom_cache_built(list[game].file, a.set)) {
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: rom cache of %s: built\n", a.set);
#endif
		return 0;
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: rom cache of %s: about %d s\n", a.set,
		a.rom_cache_secs);
#endif
	return a.rom_cache_secs;
}

/* the game runs now (the black frame is up): free the memory the
 * emulators need, hand over the screen, wait for the game, and come
 * back */
void run_game(void)
{
	const struct gsystem *s = games_get(cur_sys);
	/* the entry buffer is as wide as the stored keys can get
	 * (G_ENTRY_MAX): a long name must not cut the lookup short */
	char emu_name[32], game_path[600], msg[160], entry[G_ENTRY_MAX];
	char folder[32];	/* gsystem.folder's size */
	const char *emu, *arg1;
	pid_t pid;
	int status = 0, have_entry = 0, port = 0, native = 0;
	int position = position_pending;

	position_pending = 0;	/* one launch, one try */
	sysconf_flush();	/* a settings change still waiting */
	if (app_launch) {
		run_app();
		return;
	}
	black_done = 0;
	/* a port (docs/PORTS-PLAN.md): x7-launch --port <id> reads its
	 * config.json again and starts it in its sandbox. A native one
	 * draws itself and has no save states: the menu over it is an
	 * app's (Continue, Exit) */
	if (s && ports_is(s->folder)) {
		if (sel_game >= cur_ngames ||
		    ports_id(&cur_games[sel_game], entry, sizeof(entry))) {
			state = ST_GAME;
			trans_t = 0;
			return;
		}
		port = 1;
		native = cur_games[sel_game].port_native;
	}
	/* the emulator to launch: the game's own choice, else the
	 * system's default, else the first installed one. A name that
	 * is not installed any more ends the search there: the first
	 * installed one is used, the steps between are not tried
	 * again. The system default is looked up even when the entry
	 * cannot be read: the game's own choice then simply does not
	 * exist */
	emu = launch_emu_of(s, cur_sys, sel_game, cur_games, entry,
			    sizeof(entry), &have_entry);
	if (!emu) {
		/* cannot happen: a shown system always has an emulator */
		state = ST_GAME;
		trans_t = 0;
		return;
	}
	/* x7-browser checks right before the fork: a game started from the
	 * USB shell during the launch animation would make x7-launch refuse
	 * (exit 4); say so instead and stay on the Game page */
	if (game_running()) {
		set_toast(T("A game is already running (started from the "
			    "USB shell?)"));
		state = ST_GAME;
		trans_t = 0;
		force_next_full = 1;
		return;
	}
	/* copy what the fork needs before the memory goes: a port's id
	 * (its entry key), for --port */
	snprintf(emu_name, sizeof(emu_name), "%s", emu);
	snprintf(game_path, sizeof(game_path), "%s",
		 port ? entry : cur_games[sel_game].file);
	arg1 = port ? "--port" : emu_name;
	if (port)
		have_entry = !native;	/* a libretro port's resume and
					   time's-up save are RetroArch's */
	/* the game's identity for the play time's resume and time's-up
	 * save (wait_game()) */
	snprintf(folder, sizeof(folder), "%s", s->folder);
	/* the Memory page's "last game": its peak is noted while it runs */
	mem_game_begin(cur_games[sel_game].name, emu_name);

	/* POWER while it runs: x7-hwmon saves the position and the next
	 * start goes back into it (docs/GAME-SWITCHER.md). Only a game with
	 * a state to save has one to resume; an app or a native port leaves
	 * nothing for the power-off */
	snprintf(game_profile, sizeof(game_profile), "%s",
		 sec_child_on() ? "child" : "main");
	if (sysconf_get_bool(SC_POWER_RESUME, 1) && folder[0] && have_entry &&
	    !getenv("X7FE_SAFE"))
		power_resume_write(folder, entry, game_profile,
				   position ||
				   sec_resume_pending(folder, entry));
	else
		power_resume_clear();

	/* the emulators need nearly all of the ~114 MiB:
	 * free the other models, the other game lists, the gfx buffers,
	 * the label picture and the label cache, then give the freed
	 * memory back */
	slide_end();		/* the move's pictures, should one be left */
	storage_release();	/* the Storage pages' scan and shelves */
	egg_release();		/* About's Easter egg */
	batpage_release();	/* the Battery page's picture */
	games_models_free(cur_sys);
	games_lists_free(cur_sys);
	gfx_release();
	r3d_release();
	games_label_free();
#ifdef __GLIBC__
	malloc_trim(0);
#endif
	/* the sound card is the game's now, its menu (FN) included */
	sfx_release();

#ifndef X7_HEADLESS
	fb_release();		/* keep KD_GRAPHICS, the mode and the black
				   frame on screen: the text
				   console must not flash up before the
				   emulator takes over */
	input_close();
	pad_poll(8);		/* the game samples the pad at 8 ms */
	pid = fork();
	if (pid == 0)
		exec_game(arg1, game_path);
	if (pid > 0)
		status = wait_game(pid, emu_name, port,
				   native ? GAME_PORT : 0, folder,
				   have_entry ? entry : NULL, position);
	pad_poll(16);
	/* the emulator has just written its saves and its config: get
	 * them onto the card now, not at the next writeback ~30 s later
	 * (x7-browser) */
	sync();
	if (!quitting_after_game() && fb_open())
		to_browser();	/* no usable screen any more */
#else
	/* the test build: with X7FE_FAKE_GAME set, that command stands in
	 * for the game; else it "ran" and went well */
	pid = 0;
	if (port)
		fprintf(stderr, "x7fe: t=%lld ms: launching port: %s --port "
			"%s (%s, headless)\n", vm_now, LAUNCH, game_path,
			native ? "native" : "libretro");
	else
		fprintf(stderr, "x7fe: t=%lld ms: launching %s on %s "
			"(headless)\n", vm_now, game_path, emu_name);
	if (getenv("X7FE_FAKE_GAME")) {
		pid = fork();
		if (pid == 0)
			exec_game(arg1, game_path);
		if (pid > 0) {
			fake_pid = pid;
			status = wait_game(pid, emu_name, port,
					   native ? GAME_PORT : 0, folder,
					   have_entry ? entry : NULL, position);
			fprintf(stderr, "x7fe: t=%lld ms: game over, status "
				"%d\n", vm_now, status);
		}
	}
#endif
	/* the game is over, whatever it did: the next POWER starts nothing
	 * (x7-hwmon may still be reading it for the one that is going on) */
	power_resume_clear();
	if (quitting_after_game())
		return;

	overlay_resync();	/* the game showed its own volume steps */
	msg[0] = 0;
	if (port) {
		char path[600];
		int refused;

		/* there: x7-launch started the port (and nothing else says
		 * it is gone) */
		path_of(path, sizeof(path), PORT_FILE);
		refused = access(path, F_OK) != 0;
		unlink(path);
		/* (game_path holds the port's id) */
		port_msg(msg, sizeof(msg), pid, status, refused, game_path);
	} else if (pid < 0)
		snprintf(msg, sizeof(msg), "%s",
			 T("Could not start the emulator."));
	else if (WIFSIGNALED(status))
		snprintf(msg, sizeof(msg),
			 T("The emulator crashed (signal %d). Log: "
			 "/share/system/logs/last-game.log"),
			 WTERMSIG(status));
	else if (WIFEXITED(status) && WEXITSTATUS(status) == 5)
		snprintf(msg, sizeof(msg), "%s",
			 T("This arcade game needs another emulator; see "
			   "last-game.log."));
	else if (WIFEXITED(status) && WEXITSTATUS(status))
		snprintf(msg, sizeof(msg),
			 T("The emulator stopped with error %d. Log: "
			 "/share/system/logs/last-game.log"),
			 WEXITSTATUS(status));
	else {
		/* the exFAT driver turns X7DATA read-only after an error,
		 * e.g. during the game: say so on the way back, as
		 * x7-browser did on every redraw */
		const char *warn = games_share_problem();

		if (warn)
			snprintf(msg, sizeof(msg), "%s", warn);
	}
	snprintf(launch_msg, sizeof(launch_msg), "%s", msg);

	/* back: the buffers (if they do not fit any more,
	 * the text list), the buttons, then the return animation */
	back_to_menu();
	/* the time ran out in the game: the lock screen (docs/SECURITY.md
	 * 5.4), then the Game page, without the return stage */
	if (time_up) {
		/* the lock owns the screen: the switcher the hold asked for
		 * (when the time ran out in the same game) does not come up */
		switcher_after_game = 0;
		play_lock(ST_GAME);
		return;
	}
	/* the 3-second FN hold, or the boot resume, asked for Home (and the
	 * switcher): the way back is the same as for any game - the return
	 * stage, the CRT, their sounds - and launch_after_return() takes
	 * over where that ends */
	if (switcher_after_game)
		swlog("back from the game (status %d): the return animation, "
		      "then the switcher on %s / %s", status, switcher_folder,
		      switcher_entry);
	state = ST_RETURN;
	trans_t = 0;
	crt_begun = 0;
	force_next_full = 1;
	/* Reduce motion Max: straight back to the Game page, not one frame
	 * of the return stage or the CRT */
	if (motion_level() == MOTION_MILD)
		trans_t = R_CRT;	/* Mild: no CRT, the cartridge comes
					   out */
	if (motion_level() == MOTION_MAX) {
		state = ST_GAME;
		if (launch_msg[0]) {
			set_toast(launch_msg);
			launch_msg[0] = 0;
		}
		launch_after_return();
	}
	clock_reset = 1;	/* the game took time: the frame clock
				   resyncs */
}

/* The repair's "Press A to continue". A power-off (SIGTERM) ends the wait
 * too: the frontend must not hold the console up until init kills it.
 * input_poll() returns after at most half a second, so quit_sig is looked
 * at even while no button comes (or there is no pad at all). The test
 * build waits as well, its script's w<ms> in real time */
static void wait_for_a(void)
{
	for (;;) {
		int k;

		if (quit_sig)
			return;
#ifdef X7_HEADLESS
		if (script_done())
			return;
#endif
		k = input_poll(500);
		if (k == K_A)
			return;
#ifdef X7_HEADLESS
		if (k < 0)
			usleep(16000);
#endif
	}
}

/* the X7DATA repair, x7-browser's repair_prompt() */
void run_repair(void)
{
	pid_t pid;
	int status = 0;

	repair_open = 0;
#ifndef X7_HEADLESS
	fb_close();
	/* let x7-datarepair print on the console as it goes */
	printf("\033[0m\033[2J\033[H\033[?7h");
	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGQUIT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		dup2(1, 2);	/* not into the log in RAM (x7-fe-start) */
		execl(DATA_REPAIR, DATA_REPAIR, (char *)NULL);
		_exit(127);
	}
	if (pid > 0)
		while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
			;
	printf("\nPress A to continue.\n");
	fflush(stdout);
	/* buttons pressed during the check are stale */
	input_open(1000);
#else
	/* the test build does not run the tool: pretend it went well */
	pid = 0;
#endif
	wait_for_a();
	if (quit_sig)
		return;		/* the console is going down: main() leaves */
	if (pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status) >= 2)
		set_toast(T("X7DATA still has problems: check the card on "
			    "a PC."));
#ifndef X7_HEADLESS
	if (fb_open())
		to_browser();
#endif
	clock_reset = 1;	/* the repair took time */
}

/* Game Switcher / power resume (docs/GAME-SWITCHER.md): start the game the
 * usual way (the Game page's checks, the cartridge animation) and load its
 * position once the emulator is up; -1 when the game cannot be started.
 * The game is found as the card lists it: its system's folder and its
 * entry key. Every refusal of a launch from the Game page holds here too
 * (start_game_at): child mode's hidden games, the play-time limit, an
 * unsupported game, a game already running. */
/* why a position's game is not in the lists: child mode leaves out what it
 * hides (that list is not the card's), else it is gone from the card */
static const char *missing_msg(const char *folder, const char *entry)
{
	if (sec_child_on() && !sec_game_visible(folder, entry))
		return T("Could not go back into the game");
	return T("This game is no longer on the card");
}

static int launch_at(const char *folder, const char *entry, int mode)
{
	char prev[G_KEY_MAX + 1];
	const struct gsystem *s;
	int i, g, sys = -1;

	if (!folder || !folder[0] || !entry || !entry[0])
		return -1;
	/* the computer has X7DATA: nothing is looked up in it, nothing
	 * starts; the question is asked instead */
	if (usbx_full()) {
		hold_game(folder, entry, mode);
		return -1;
	}
	/* the start-up lock owns the screen: never behind it (the boot
	 * resume runs after it; the switcher only over Home) */
	if (state == ST_LOCK || repair_open)
		return -1;
	for (i = 0; i < games_nshown() && sys < 0; i++) {
		s = games_get(i);
		if (s && !strcmp(s->folder, folder))
			sys = i;
	}
	if (sys < 0) {
		direct_failed(mode, missing_msg(folder, entry));
		return -1;
	}
	/* the game in whichever folder it is: that folder opens (the page
	 * comes back to it) and the game is its place there */
	snprintf(prev, sizeof(prev), "%s", games_dir_path(sys));
	g = games_find(sys, entry);
	if (g < 0) {
		/* gone from the card: nothing else */
		games_dir_goto(sys, prev);
		direct_failed(mode, missing_msg(folder, entry));
		return -1;
	}
	if (start_game_at(sys, g, mode)) {
		/* refused: the page the user is on stays as it is */
		games_dir_goto(sys, prev);
		return -1;
	}
	return 0;
}

int launch_position(const char *folder, const char *entry)
{
	return launch_at(folder, entry, START_POSITION);
}

/* The way back from the FN hold's game or the boot resume: called where the
 * return stage ends (main.c), or at once with Reduce motion Max. The Game
 * Switcher opens over Home, on the game just left: the return stage ended
 * where the Game page would have come back (launch_to_switcher()), and
 * the switcher's arrival goes on from there - its frames rise, the
 * cartridge drops back into its picture - with its open sound. The boot
 * resume's game came from no page, so Home is what follows it. */
void launch_after_return(void)
{
	if (switcher_after_game) {
		switcher_after_game = 0;
		return_home = 0;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: switcher requested\n");
#endif
		state = ST_HOME;
		trans_t = 0;
		force_next_full = 1;
		ui_seq++;
		/* state is Home again: the switcher takes no other */
		switcher_open_game(switcher_folder, switcher_entry);
		swlog("switcher %s (state %d)",
		      switcher_is_open() ? "is open" : "did NOT open", state);
		return;
	}
	if (return_home) {
		return_home = 0;
		state = ST_HOME;
		trans_t = 0;
		force_next_full = 1;
		ui_seq++;
	}
}

int launch_from_switcher(void)
{
	return from_switcher;
}

int launch_to_switcher(void)
{
	return switcher_after_game;
}

/* the boot resume's launch is due: main's loop runs the game before it
 * draws anything (no Home, no carousel, no cartridge) */
int launch_direct_due(void)
{
	if (!direct_launch || state != ST_LAUNCH)
		return 0;
	direct_launch = 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: direct launch: no Home drawn (screen presents "
		"so far: %d)\n", fb_presents);
#endif
	return 1;
}

/* At start-up, after the start-up lock (main.c calls it once the lock is
 * down): the boot marker POWER left goes back into its game, when
 * power_resume is on. One try only: the marker is taken before the game
 * starts (positions_boot_take), so a game that fails to start does not trap
 * the console. Nothing in repair mode. */
void launch_boot_resume(void)
{
	static int done;
	char folder[256], entry[256];

	/* not behind the lock, and not under the repair question */
	if (done || state == ST_LOCK || repair_open || getenv("X7FE_SAFE"))
		return;
	done = 1;
	if (!sysconf_get_bool(SC_POWER_RESUME, 1))
		return;
	/* the marker goes here, whether or not the game starts; it names a
	 * position of the profile now in use (positions.c): another
	 * profile's is dropped unused */
	if (positions_boot_take(folder, sizeof(folder), entry, sizeof(entry)))
		return;
	/* straight into the game: no Home, no carousel, no cartridge (the
	 * start-up lock, if there is one, was the only thing shown). A
	 * refusal leaves Home, with a toast saying why. */
	launch_at(folder, entry, START_DIRECT);
}
