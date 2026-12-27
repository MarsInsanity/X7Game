// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * launch - running things outside the frontend: the game (with what is
 * given back to the system before it) and the X7DATA repair, and the
 * state file that remembers the last game. While the game runs, a tap of FN
 * opens the in-game menu (ingame.c). Its other parts: launch_play.c (while
 * the game runs, the play time), launch_fnhold.c (positions, the FN hold,
 * the switcher log), launch_apps.c (apps and ports), launch_emu.c (the
 * emulator a saved place is of).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>		/* malloc_trim() */
#endif

#include "app.h"
#include "arcadedb.h"
#include "bioscheck.h"
#include "emus.h"
#include "fb.h"
#include "frame.h"
#include "gamecount.h"
#include "games.h"
#include "gfx.h"
#include "ginfo.h"
#include "i18n.h"
#include "ingame.h"
#include "input.h"
#include "launch.h"
#include "launch_int.h"
#include "main.h"
#include "memstat.h"
#include "motion.h"
#include "nav.h"
#include "overlay.h"
#include "ports.h"
#include "positions.h"
#include "r3d.h"
#include "safestart.h"
#include "scenes.h"
#include "security.h"
#include "settings.h"
#include "sfx.h"
#include "slide.h"
#include "switcher.h"
#include "sysconf.h"
#include "toast.h"
#include "usbxfer.h"
#include "views.h"

#define DATA_REPAIR	"/usr/sbin/x7-datarepair"
#define STATE_FILE	"/share/system/frontend.state"
#define RAM_STATE	"/run/x7-ram.state"
#define RAM_DRIVER	"/sys/bus/platform/devices/*avp-free-ram"
#define USER_APPS_DIR	"/share/apps"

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
int game_running(void)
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
/* remember the game <game> of <sys> (g: its entry): system=<folder>,
 * game=<file name>, via a temp file + rename; errors are ignored, and a card
 * that is full or read-only keeps the old file */
static void write_state_file(int sys, int game, const struct ggame *g)
{
	const struct gsystem *s = games_get(sys);
	const char *base;
	char path[600], tmp[620], key[G_ENTRY_MAX];
	FILE *f;
	int ok;

	/* a folder is no game to remember (it has no entry key) */
	if (!s || g->dir || getenv("X7FE_SAFE"))
		return;
	base = strrchr(g->file, '/');
	base = base ? base + 1 : g->file;
	/* the key of a game in a folder that sorts games is its path: the
	 * file name alone would find another game of the same name */
	key[0] = 0;
	if (games_entry(sys, game, key, sizeof(key)))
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

/* is the AVP memory still on its way: /run/x7-ram.state says "pending", or
 * its driver is there and nothing is said yet (the menu is up before
 * S40x7ram runs)? x7-launch waits for it by itself, by the same rule; the
 * black frame says so */
static void read_ram_state(void)
{
	char path[600], buf[32];
	glob_t g;
	FILE *f;

	ram_pending = 0;
	path_of(path, sizeof(path), RAM_STATE);
	f = fopen(path, "re");
	if (!f) {
		path_of(path, sizeof(path), RAM_DRIVER);
		if (!glob(path, 0, NULL, &g)) {
			ram_pending = 1;
			globfree(&g);
		}
		return;
	}
	if (!fgets(buf, sizeof(buf), f))
		buf[0] = 0;	/* S40x7ram has only just made it */
	buf[strcspn(buf, "\r\n")] = 0;
	ram_pending = !buf[0] || !strcmp(buf, "pending");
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

/* the launch under way loads slot X7EMU_POS_SLOT once the emulator is up
 * (launch_position); taken by the wait loop */
static int position_pending;
/* the 3-second FN hold ended the game: open the Game Switcher on the way
 * back (run_game) */
int switcher_after_game;
/* ...and the game it was held in: the switcher focuses it (whatever its
 * saved time says), not just the newest */
char switcher_folder[256], switcher_entry[256];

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
int from_switcher;
/* the launch under way leaves the game's place out: the emulator that saved
 * it is gone, or not known. Exit Game keeps the place then (wait_game()) */
int place_left_out;
/* the direct launch is due: main's loop runs it before any frame */
static int direct_launch;

/* the emulator of the launch under way (start_game_at()) when it loads a
 * state; "" is the game's usual one */
static char start_emu[32];

static const char *launch_emu_of(const struct gsystem *s, int sys, int game,
				 const struct ggame *list, char *entry,
				 size_t n, int *have_entry);
static int rom_cache_game(const struct gsystem *s, const char *file,
			  const char *emu);

/* a refusal of the boot resume says why (it falls back to Home): the other
 * launches have the page they came from to say it on */
static void direct_failed(int mode, const char *msg)
{
	if (mode == START_DIRECT)
		set_toast(msg);
}

/* A game of the Favorites page runs as its own system's page would run it.
 * That page stays up for the launch's and the return's animation (scenes.c
 * takes the game's own console for the stage); while the game runs
 * (run_game()) the page is its own system's */
static int fav_return;		/* it is: back to Favorites after it */
static char fav_return_file[512];

/* the Favorites page's game <game>: its own system and its place in that
 * list, read if needed (the folder it is in is opened). -1 not there */
static int fav_own(int sys, int game, int *ri)
{
	char entry[G_ENTRY_MAX];

	return games_real(sys, game, ri, entry, sizeof(entry)) ? -1 :
	       games_find_exact(*ri, entry);
}

/* the page is the game's own system's from here on. -1 it is not there */
static int fav_to_own(void)
{
	int ri, rg;

	if (!games_is_favorites(cur_sys))
		return 0;
	rg = fav_own(cur_sys, sel_game, &ri);
	if (rg < 0)
		return -1;
	snprintf(fav_return_file, sizeof(fav_return_file), "%s",
		 cur_games[sel_game].file);
	fav_return = 1;
	cur_sys = ri;
	cur_games = games_list(ri, &cur_ngames);
	sel_game = rg;
	return 0;
}

/* back on the Favorites page, on the game just played (if it is still
 * there: the list is made from the cache again) */
static void fav_restore_page(void)
{
	int i, j;

	if (!fav_return)
		return;
	fav_return = 0;
	for (i = 0; i < games_nshown(); i++)
		if (games_is_favorites(i))
			break;
	if (i >= games_nshown())
		return;
	cur_sys = i;
	cur_games = games_list(i, &cur_ngames);
	sel_game = 0;
	for (j = 0; cur_games && j < cur_ngames; j++)
		if (!strcmp(cur_games[j].file, fav_return_file)) {
			sel_game = j;
			break;
		}
	if (sel_game >= cur_ngames)
		sel_game = cur_ngames > 0 ? cur_ngames - 1 : 0;
	if (sel_game < 0)
		sel_game = 0;
	gscroll = gscroll_target = (float)sel_game;
	views_release();
	force_next_full = 1;
	ui_seq++;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: back in favorites sel=%d n=%d\n", sel_game,
		cur_ngames);
#endif
}

/* The checks and the launch animation of a game: the Game page's A
 * (start_game) and a position picked in the switcher or resumed at the
 * boot (launch_position) take the same way. A game with a position of this
 * profile goes back to it whichever way it is started (as SpruceOS's auto
 * save does): the saved place is loaded once the emulator is up. 0 started,
 * -1 not. */
static int start_game_at(int sys, int game, int mode)
{
	const struct gsystem *s;
	const struct ggame *list;
	const char *emu, *state_emu = NULL;
	char entry[G_ENTRY_MAX];
	int have_entry, limit, n = 0, position = mode != START_NORMAL;
	int left_out = 0, rsys = sys, rgame = game;

	/* Favorites starts the game through its own system's checks and
	 * list: exactly as if its system page had done it */
	if (games_is_favorites(sys)) {
		rgame = fav_own(sys, game, &rsys);
		if (rgame < 0) {
			set_toast(T("This game is no longer on the card"));
			return -1;
		}
	}
	s = games_get(rsys);
	/* the page the launch comes from (what run_game() reads) is changed
	 * only once the checks have passed: a position that cannot be
	 * started - the switcher, the boot resume - must leave the page the
	 * user is on as it is */
	list = games_list(rsys, &n);
	if (!s || !list || n <= 0 || rgame < 0 || rgame >= n ||
	    list[rgame].dir) {	/* a folder is opened (main.c), never started */
		direct_failed(mode, T("This game is no longer on the card"));
		return -1;
	}
	/* listed, never started: no core of this console runs it, or a
	 * port that is damaged or not for this console (its reason) */
	if (views_game_unsupported(rsys, rgame)) {
		set_toast(views_game_why(rsys, rgame));
		return -1;
	}
	/* child mode (docs/SECURITY.md 5.4): the allowance is used up (the
	 * lock is up until the parent's "New day"), or the game is one the
	 * mode hides - the lists leave those out, so this is the last word,
	 * not the usual way */
	have_entry = !games_entry(rsys, rgame, entry, sizeof(entry));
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
	if (list[rgame].port == GPORT_FILES) {
		/* its page is the answer, on that game */
		cur_sys = rsys;
		cur_games = list;
		cur_ngames = n;
		sel_game = rgame;
		ginfo_open_port(cur_sys, sel_game);
		return -1;
	}
	if (game_running()) {
		set_toast(T("A game is already running (started from the "
			    "USB shell?)"));
		return -1;
	}
	emu = launch_emu_of(s, rsys, rgame, list, entry, sizeof(entry),
			    &have_entry);
	limit = have_entry && sec_resume_pending(s->folder, entry);
	/* the time ran out in this game last time: its state is loaded
	 * once the emulator is up (wait_game()); said with the launch
	 * stage, before the emulator takes the screen (5.5). That state is
	 * newer than a position: it wins over one found on a plain start */
	if (!limit && mode == START_NORMAL && have_entry &&
	    !getenv("X7FE_SAFE") && sysconf_get_bool(SC_GAME_SWITCHER, 1) &&
	    positions_has(s->folder, entry))
		position = 1;
	/* either is loaded in the emulator it was saved in, whatever is chosen
	 * now (a port has its own, and says it in no such file) */
	if (have_entry && emu && !ports_is(s->folder)) {
		const char *file = list[rgame].file;

		if (position)
			state_emu = launch_emu_place(s, entry, file, emu);
		if (limit) {
			const char *of = launch_emu_limit(s, file, emu);

			/* a place in another one is not loaded there */
			position = position && state_emu == of;
			state_emu = of;
		} else if (position && !state_emu) {
			/* That emulator is gone, or not known. A plain start
			 * plays from the start, and the place stays for the
			 * switcher (wait_game() marks it older) */
			if (mode != START_NORMAL) {
				set_toast(T("Could not go back into the game"));
				return -1;
			}
			position = 0;
			left_out = 1;
		}
	}
	if (limit || (mode == START_NORMAL && position))
		set_toast(T("Continuing where you left off"));
	snprintf(start_emu, sizeof(start_emu), "%s", state_emu ? state_emu : "");
	write_state_file(rsys, rgame, &list[rgame]);
	/* it starts: the page the launch comes from */
	cur_sys = sys;
	cur_games = games_list(sys, &cur_ngames);
	sel_game = game;
	if (position)
		gscroll = gscroll_target = (float)game;
	read_ram_state();
	rom_cache_pending = rom_cache_game(s, list[rgame].file,
					   state_emu ? state_emu : emu);
	launch_msg[0] = 0;
	position_pending = position && have_entry;
	place_left_out = left_out;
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
	const struct gsystem *s;
	char entry[G_ENTRY_MAX];
	int ri;

	if (usbx_full()) {
		if (!games_real(cur_sys, sel_game, &ri, entry,
				sizeof(entry)) &&
		    (s = games_get(ri)))
			hold_game(s->folder, entry, START_NORMAL);
		return;
	}
	start_game_at(cur_sys, sel_game, START_NORMAL);
}

/* After the game or the app. The console is going down (a SIGTERM came
 * while it ran, and was passed on to it): its saves are on the card
 * (sync), so the screen and the buttons are not taken back - the main
 * loop leaves at once, without a mode set or a wait for the pad. 1: leave
 * now */
int quitting_after_game(void)
{
	return quit_sig != 0;
}

/* the screen, the buttons and the buffers again, for the menu */
void back_to_menu(void)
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

int app_launch;		/* the launch under way is an app's */
char app_exec[96], app_name[32];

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

/* The emulator a game of system <s> (games_get(sys)) is started with: the
 * game's own choice, else the system's default, else the first installed
 * one; one that cannot run the game's file, or does not know the arcade
 * set, is left out (emus_pick(), emus.h). The system default
 * is looked up even when the entry cannot be read: the game's own choice
 * then simply does not exist. *have_entry and entry: the game's key (n
 * bytes). NULL: the system has no emulator. */
static const char *launch_emu_of(const struct gsystem *s, int sys, int game,
				 const struct ggame *list, char *entry,
				 size_t n, int *have_entry)
{
	const char *own;

	*have_entry = 0;
	if (!s || !s->nemu)
		return NULL;
	*have_entry = !games_entry(sys, game, entry, n);
	own = *have_entry ? games_setting_own(sys, game, "emulator") : NULL;
	return s->emu[emus_pick(s, list[game].file, own,
				settings_get(s->folder, "*", "emulator"))];
}

/* Is <logical> a Neo Geo cache file, and complete? Its header
 * (neo_romcache.cpp NeoCacheHeader) starts with the magic, the version and
 * "complete", which is 1 once the build is done: a build cut short (power
 * off) leaves 0 and is built again. */
static int rom_cache_whole(const char *logical)
{
	static const char magic[] = "FBA2012 NEOCACHE";
	char path[1100];
	unsigned char h[24];
	ssize_t got;
	int fd;

	path_of(path, sizeof(path), logical);
	fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	if (fd < 0)
		return 0;
	got = read(fd, h, sizeof(h));
	close(fd);
	return got == (ssize_t)sizeof(h) && !memcmp(h, magic, 16) &&
	       h[20] == 1 && !h[21] && !h[22] && !h[23];	/* LE 1 */
}

/* Is the Neo Geo core's cache file of set <set> for the game file <file>
 * there already, and complete? The core keeps it in the save folder
 * RetroArch gives it: the one x7-launch sets up, and in it one with the
 * core's own name (not when the user turned RetroArch's "Sort Saves into
 * Folders by Core Name" off). x7-launch's is saves/<system>/ for a game
 * at the top of its system's folder, saves/.folders/<system>/<sub-folders>/
 * for one below, both under saves-<profile>/ instead for a save profile
 * (child mode). 0 when it cannot tell (a file outside /share/roms). */
static int rom_cache_built(const char *file, const char *set)
{
	/* i18n: no */
	static const char core[] = "/FB Alpha 2012 Neo Geo";
	char roms[600], logical[900];
	const char *rel, *slash, *last, *profile = sec_save_profile();
	size_t n;
	int w, i;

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
	if (w < 0 || (size_t)w >= sizeof(logical) - 96)
		return 0;
	for (i = 0; i < 2; i++) {
		snprintf(logical + w, sizeof(logical) - (size_t)w,
			 /* i18n: no */
			 "%s/fbalpha2012_neogeo_cache/%s.cache",
			 i ? "" : core, set);
		if (rom_cache_whole(logical))
			return 1;
	}
	return 0;
}

/* Does the game start with the Neo Geo core, and is it one of the sets
 * that core keeps in a ROM cache file (arcade_db.h's ARCADE_ROM_CACHE:
 * about 60 MB of graphics and sound and up), with no cache file yet? Its
 * first start builds the file on the black frame, for 15 s to over a
 * minute: the frame says about how long. The estimate in seconds, or 0. */
static int rom_cache_game(const struct gsystem *s, const char *file,
			  const char *emu)
{
	char set[32];
	struct arcade_info a;

	if (ports_is(s->folder) || !emu || strcmp(emu, "fbalpha2012_neogeo") ||
	    arcadedb_set_of(file, set, sizeof(set)) ||
	    arcadedb_find(emu, set, &a) || !a.rom_cache)
		return 0;
	if (rom_cache_built(file, a.set)) {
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

/* an emulator ran and ended with an error, as RetroArch does when a core
 * refuses the game (3, 4 and 5 are x7-launch's own: none ran) */
static int emu_gave_up(int status)
{
	return WIFEXITED(status) && WEXITSTATUS(status) &&
	       WEXITSTATUS(status) != 3 && WEXITSTATUS(status) != 4 &&
	       WEXITSTATUS(status) != 5;
}

/* Is MAME 2000 worth a try when <emu> gives the game up? FB Alpha goes by
 * the set's name but wants the files of its own version; MAME 0.37b5 has
 * sets of the same names with other files. */
static int mame_may_run(const struct gsystem *s, const char *file,
			const char *emu)
{
	struct arcade_info a;
	char set[32];
	int i;

	if (strncmp(emu, "fbalpha2012_", 12) ||
	    arcadedb_set_of(file, set, sizeof(set)) ||
	    arcadedb_find("mame2000", set, &a))
		return 0;
	for (i = 0; i < s->nemu; i++)
		if (!strcmp(s->emu[i], "mame2000"))
			return 1;
	return 0;
}

/* The game is over: go on with MAME 2000? Then emu_name (n bytes) names it
 * now. *may: mame_may_run(); 0 after the one try. */
static int go_on_with_mame(int *may, int status, char *emu_name, size_t n)
{
	if (!*may || !emu_gave_up(status) || time_up || quitting_after_game())
		return 0;
	*may = 0;
	swlog("%s gave the game up: MAME 2000 is tried", emu_name);
	/* i18n: no */
	snprintf(emu_name, n, "mame2000");
	mem_game_begin(cur_games[sel_game].name, emu_name);
	return 1;
}

/* the emulator <emu> ran and gave up on a game of <folder>: what it most
 * likely lacks, or NULL */
static const char *emu_lacks(const char *folder, const char *emu)
{
	/* (Beetle Lynx refuses without lynxboot.img; Handy, the system's first
	 * one, does without it) */
	if (bios_folder_lacks(folder) || !strcmp(emu, "mednafen_lynx"))
		return T("This system needs a BIOS file; see Settings > "
			 "System > BIOS Checklist.");
	/* it goes by the set's name, but wants the files of its own time: a
	 * newer MAME's or FB Neo's set has others for about one game in three */
	if (!strcmp(emu, "mame2000"))
		return T("MAME 2000 could not start this game. It needs the "
			 "romset of MAME 0.37b5.");
	return NULL;
}

/* the launch ends before the game ran: the page it came from is there */
static void launch_undone(void)
{
	state = ST_GAME;
	trans_t = 0;
	force_next_full = 1;
	launch_after_return();
}

/* the game runs now (the black frame is up): free the memory the
 * emulators need, hand over the screen, wait for the game, and come
 * back */
void run_game(void)
{
	const struct gsystem *s;
	/* the entry buffer is as wide as the stored keys can get
	 * (G_ENTRY_MAX): a long name must not cut the lookup short */
	char emu_name[32], game_path[600], msg[160], entry[G_ENTRY_MAX];
	char folder[32];	/* gsystem.folder's size */
	const char *emu, *arg1, *lacks;
	pid_t pid;
	int status = 0, have_entry = 0, port = 0, native = 0;
	int position = position_pending, try_mame, tried_mame;

	position_pending = 0;	/* one launch, one try */
	sysconf_flush();	/* a settings change still waiting */
	if (app_launch) {
		run_app();
		return;
	}
	black_done = 0;
	if (fav_to_own()) {
		set_toast(T("This game is no longer on the card"));
		launch_undone();
		return;
	}
	s = games_get(cur_sys);
	/* a port (docs/PORTS-PLAN.md): x7-launch --port <id> reads its
	 * config.json again and starts it in its sandbox. A native one
	 * draws itself and has no save states: the menu over it is an
	 * app's (Continue, Exit) */
	if (s && ports_is(s->folder)) {
		if (sel_game >= cur_ngames ||
		    ports_id(&cur_games[sel_game], entry, sizeof(entry))) {
			launch_undone();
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
		launch_undone();
		return;
	}
	if (start_emu[0])	/* a state's own (start_game_at()) */
		emu = start_emu;
	/* x7-browser checks right before the fork: a game started from the
	 * USB shell during the launch animation would make x7-launch refuse
	 * (exit 4); say so instead and stay on the Game page */
	if (game_running()) {
		set_toast(T("A game is already running (started from the "
			    "USB shell?)"));
		launch_undone();
		return;
	}
	/* copy what the fork needs before the memory goes: a port's id
	 * (its entry key), for --port */
	snprintf(emu_name, sizeof(emu_name), "%s", emu);
	snprintf(game_path, sizeof(game_path), "%s",
		 port ? entry : cur_games[sel_game].file);
	arg1 = port ? "--port" : emu_name;
	/* (a saved place belongs to its emulator) */
	try_mame = !port && !position && !start_emu[0] &&
		   mame_may_run(s, game_path, emu_name);
	tried_mame = try_mame;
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
	gamecount_stop();
	slide_end();		/* the move's pictures, should one be left */
	launch_release_pages();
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
	do {
		pid = fork();
		if (pid == 0)
			exec_game(arg1, game_path);
		if (pid > 0)
			status = wait_game(pid, emu_name, port,
					   native ? GAME_PORT : 0, folder,
					   have_entry ? entry : NULL,
					   position);
	} while (pid > 0 && go_on_with_mame(&try_mame, status, emu_name,
					    sizeof(emu_name)));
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
	do {
		pid = 0;
		if (port)
			fprintf(stderr, "x7fe: t=%lld ms: launching port: %s "
				"--port %s (%s, headless)\n", vm_now, LAUNCH,
				game_path, native ? "native" : "libretro");
		else
			fprintf(stderr, "x7fe: t=%lld ms: launching %s on %s "
				"(headless)\n", vm_now, game_path, emu_name);
		if (!getenv("X7FE_FAKE_GAME"))
			break;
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
	} while (pid > 0 && go_on_with_mame(&try_mame, status, emu_name,
					    sizeof(emu_name)));
#endif
	tried_mame = tried_mame && !try_mame;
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
	else if (emu_gave_up(status) &&
		 (lacks = emu_lacks(folder, emu_name)) != NULL)
		snprintf(msg, sizeof(msg), "%s", lacks);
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
		/* the next start needs no first try (the emulator can be
		 * chosen in the game's options as ever). Not for a child:
		 * the choice is the parent's */
		else if (tried_mame && !sec_child_on())
			games_setting_set(cur_sys, sel_game, "emulator",
					  emu_name);
	}
	snprintf(launch_msg, sizeof(launch_msg), "%s", msg);

	/* back: the buffers (if they do not fit any more,
	 * the text list), the buttons, then the return animation, on the
	 * page the game was started from */
	back_to_menu();
	fav_restore_page();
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
	gamecount_stop();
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
	g = mode == START_DIRECT ? games_only(sys, entry) : -1;
	if (g < 0)
		g = games_find(sys, entry);
	if (g < 0) {
		/* gone from the card: nothing else */
		games_dir_goto(sys, prev);
		direct_failed(mode, missing_msg(folder, entry));
		return -1;
	}
	if (start_game_at(sys, g, mode)) {
		/* refused: the page the user is on stays as it is */
		games_only_end();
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
 * where the Game page would have come back (launch_to_page()), and
 * the switcher's arrival goes on from there - its frames rise, the
 * cartridge drops back into its picture - with its open sound. The boot
 * resume's game came from no page, so Home is what follows it. */
void launch_after_return(void)
{
	/* the boot resume listed its one game: what comes now reads the
	 * whole system */
	if (games_only_end()) {
		cur_games = NULL;
		cur_ngames = 0;
		sel_game = 0;
		gscroll = gscroll_target = 0;
		views_release();
	}
	fav_restore_page();	/* (a launch that ended early) */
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

int launch_to_page(void)
{
	return !switcher_after_game && !return_home;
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
