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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef X7_HEADLESS
#include <sys/prctl.h>
#endif
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>		/* malloc_trim() */
#endif

#include "app.h"
#include "arcadedb.h"
#include "batpage.h"
#include "egg.h"
#include "fb.h"
#include "frame.h"
#include "games.h"
#include "gfx.h"
#include "i18n.h"
#include "ingame.h"
#include "input.h"
#include "launch.h"
#include "main.h"
#include "motion.h"
#include "overlay.h"
#include "r3d.h"
#include "scenes.h"
#include "settings.h"
#include "slide.h"
#include "storage.h"
#include "sysconf.h"
#include "ui.h"
#include "views.h"

#define LAUNCH		"/usr/bin/x7-launch"
#define DATA_REPAIR	"/usr/sbin/x7-datarepair"
#define STATE_FILE	"/share/system/frontend.state"
#define RAM_STATE	"/run/x7-ram.state"

char remember_sys[32];		/* the state file's system */
char remember_game[128];		/* the state file's game file name */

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

static int find_emulators(struct emu_proc *list, int max)
{
	DIR *d = proc_dir() ? opendir(proc_dir()) : NULL;
	struct dirent *e;
	int n = 0;

	if (!d)
		return 0;
	while (n < max && (e = readdir(d))) {
		char path[600], comm[32];
		ssize_t r;
		int fd;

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
		if (strcmp(comm, "retroarch") && strcmp(comm, "pcsx4all"))
			continue;
		list[n].pid = (pid_t)atoi(e->d_name);
		read_status(&list[n]);
		n++;
	}
	closedir(d);
	return n;
}

/* Is an emulator already running (started from the USB shell with
 * x7-launch)? (x7-browser's game_running()) */
static int game_running(void)
{
	struct emu_proc emu[EMU_MAX];

	return find_emulators(emu, EMU_MAX) > 0;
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
	if (quit_sig)
		exit(0);
}

/* At start-up, before the screen is taken: while an orphaned game is there,
 * the screen and the buttons are its. A stopped one (the frontend died with
 * the in-game menu open) can never be got back to, so it is asked to save
 * and quit. A running one is simply being played. Either way, wait until it
 * is gone; the power-off script ends it without our help. */
void end_orphans(void)
{
	struct emu_proc emu[EMU_MAX];
	int i, n = find_emulators(emu, EMU_MAX);

	for (i = 0; i < n; i++) {
		if (emu[i].ppid != 1 || emu[i].state != 'T')
			continue;
		/* in this order: it acts on the one as soon as it runs.
		 * Never a second SIGTERM, which RetroArch takes as "leave
		 * without saving" */
		kill(emu[i].pid, SIGTERM);
		kill(emu[i].pid, SIGCONT);
	}
	if (!orphans_left())
		return;
	do
		wait_or_leave();
	while (orphans_left());
	/* If it was the power-off that ended it, the data partition is about
	 * to be unmounted: give that time before reading from it */
	for (i = 0; i < 4; i++)
		wait_or_leave();
}
/* remember the selection: system=<folder>, game=<file
 * name>, via a temp file + rename; errors are ignored, and a card that is
 * full or read-only keeps the old file */
static void write_state_file(void)
{
	const struct gsystem *s = games_get(cur_sys);
	const char *base;
	char path[600], tmp[620];
	FILE *f;
	int ok;

	if (!s || cur_ngames <= 0 || sel_game >= cur_ngames)
		return;
	base = strrchr(cur_games[sel_game].file, '/');
	base = base ? base + 1 : cur_games[sel_game].file;
	path_of(path, sizeof(path), STATE_FILE);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "we");
	if (!f)
		return;
	/* on the card before the rename, or a power cut can leave the new
	 * name on an empty file */
	ok = fprintf(f, "system=%s\ngame=%s\n", s->folder, base) > 0 &&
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
	char folder[32], gname[128];
	FILE *f;
	int i, n, found = -1;

	folder[0] = gname[0] = 0;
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
}

/* the failure message of the last game, shown as a toast when the
 * return animation ends */
char launch_msg[160];

/* A on a game: check the pad, remember the selection,
 * and start the launch animation */
void start_game(void)
{
	if (cur_ngames <= 0 || sel_game >= cur_ngames)
		return;
	/* listed, never started: no core of this console runs it */
	if (views_game_unsupported(cur_sys, sel_game)) {
		set_toast(views_unsupported_text());
		return;
	}
	if (game_running()) {
		set_toast(T("A game is already running (started from the "
			    "USB shell?)"));
		return;
	}
	write_state_file();
	read_ram_state();
	launch_msg[0] = 0;
	state = ST_LAUNCH;
	trans_t = 0;
	black_done = 0;
	crt_begun = 0;
	/* Reduce motion Max: no stage and no CRT, the first frame is the
	 * black one the game starts from. Mild: the console is on the stage
	 * at once and the cartridge goes in (see stage_steps()) */
	if (motion_level() == MOTION_MAX)
		trans_t = launch_black_at();
	else if (motion_level() == MOTION_MILD)
		trans_t = L_STEPS0;
}

/* ------------------------------------------------- while the game runs */

#ifdef X7_HEADLESS
static pid_t fake_pid;		/* the stand-in game */

/* the tokens the test script sends while it runs */
void script_game(const char *token)
{
	char path[64], line[128];
	FILE *f;

	if (token[0] == 's') {
		fb_overlay_snapshot(token + 1);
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
	}
}
#endif

/* nothing to do: a SIGCHLD only has to end ppoll() */
static void on_child(int sig)
{
	(void)sig;
}

/* Wait for the game, watching the buttons beside it for a tap of FN;
 * returns its wait status. group: a user app, whose x7-sandbox leads the
 * process group the in-game menu stops (struct game) */
static int wait_game(pid_t pid, const char *emu, int group)
{
	struct game g = { .pid = pid, .emu = emu, .group = group };
	struct sigaction sa, old_sa;
	sigset_t block, old_mask;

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

	watch_open();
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
		n = watch_fds(fds, WATCH_MAX);
#ifdef X7_HEADLESS
		ts.tv_nsec = 16 * 1000000L;
		vm_now += 16;
#endif
		ppoll(fds, n, &ts, &g.wait_mask);
		if (watch_read() && !quit_sig)
			ingame_menu(&g);
#ifdef X7_HEADLESS
		if (script_done())
			kill(pid, SIGKILL);	/* the test is over */
#endif
	}
	watch_close();
	sigprocmask(SIG_SETMASK, &old_mask, NULL);
	sigaction(SIGCHLD, &old_sa, NULL);
	/* Exit Game before the emulator could catch it (x7-launch still
	 * waiting for memory): asked for, not a crash */
	if (g.term_sent && WIFSIGNALED(g.status) &&
	    WTERMSIG(g.status) == SIGTERM)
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
	if (game_running()) {
		set_toast(T("A game is already running (started from the "
			    "USB shell?)"));
		return;
	}
	snprintf(app_exec, sizeof(app_exec), "%s", exec);
	snprintf(app_name, sizeof(app_name), "%s", id);
	read_ram_state();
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
#ifndef X7_HEADLESS
	fb_release();
	input_close();
	pad_poll(8);
	pid = fork();
	if (pid == 0)
		exec_app(app_exec);
	if (pid > 0)
		status = wait_game(pid, app_name, 1);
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
			status = wait_game(pid, app_name, 1);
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
	else if (WIFEXITED(status) && WEXITSTATUS(status))
		snprintf(msg, sizeof(msg), T("The app stopped with error %d. "
			 "Log: /share/system/logs/last-game.log"),
			 WEXITSTATUS(status));
	back_to_menu();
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
#ifdef X7_HEADLESS
	(void)emu;
	(void)file;
	execl("/bin/sh", "sh", "-c", getenv("X7FE_FAKE_GAME"), (char *)NULL);
#else
	execl(LAUNCH, LAUNCH, emu, file, (char *)NULL);
#endif
	_exit(127);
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
	const char *emu, *saved;
	pid_t pid;
	int status = 0;

	sysconf_flush();	/* a settings change still waiting */
	if (app_launch) {
		run_app();
		return;
	}
	black_done = 0;
	/* the emulator to launch: the game's own choice, else the
	 * system's default, else the first installed one. A name that
	 * is not installed any more ends the search there: the first
	 * installed one is used, the steps between are not tried
	 * again. The system default is looked up even when the entry
	 * cannot be read: the game's own choice then simply does not
	 * exist */
	emu = NULL;
	if (s && s->nemu) {
		int i;
		int have_entry =
			!games_entry(cur_sys, sel_game, entry,
				     sizeof(entry));

		saved = have_entry ?
			settings_get_own(s->folder, entry, "emulator") :
			NULL;
		/* an arcade system: the core that runs the set, before the
		 * system's default (the game's own choice still wins) */
		if (!saved && s->nemu > 1) {
			const char *cores[G_MAX_EMU];
			struct arcade_info a;
			char set[32];
			int k;

			for (k = 0; k < s->nemu; k++)
				cores[k] = s->emu[k];
			if (!arcadedb_set_of(cur_games[sel_game].file, set, sizeof(set)) &&
			    !arcadedb_find_any(cores, s->nemu, set, &a))
				saved = a.core;
		}
		if (!saved)
			saved = settings_get(s->folder, "*",
					    "emulator");
		if (saved)
			for (i = 0; i < s->nemu; i++)
				if (!strcmp(saved, s->emu[i]))
					emu = s->emu[i];
		if (!emu)
			emu = s->emu[0];
	}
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
	/* copy what the fork needs before the memory goes */
	snprintf(emu_name, sizeof(emu_name), "%s", emu);
	snprintf(game_path, sizeof(game_path), "%s",
		 cur_games[sel_game].file);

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

#ifndef X7_HEADLESS
	fb_release();		/* keep KD_GRAPHICS, the mode and the black
				   frame on screen: the text
				   console must not flash up before the
				   emulator takes over */
	input_close();
	pad_poll(8);		/* the game samples the pad at 8 ms */
	pid = fork();
	if (pid == 0)
		exec_game(emu_name, game_path);
	if (pid > 0)
		status = wait_game(pid, emu_name, 0);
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
	fprintf(stderr, "x7fe: t=%lld ms: launching %s on %s (headless)\n",
		vm_now, game_path, emu_name);
	if (getenv("X7FE_FAKE_GAME")) {
		pid = fork();
		if (pid == 0)
			exec_game(emu_name, game_path);
		if (pid > 0) {
			fake_pid = pid;
			status = wait_game(pid, emu_name, 0);
			fprintf(stderr, "x7fe: t=%lld ms: game over, status "
				"%d\n", vm_now, status);
		}
	}
#endif
	if (quitting_after_game())
		return;

	overlay_resync();	/* the game showed its own volume steps */
	msg[0] = 0;
	if (pid < 0)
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
