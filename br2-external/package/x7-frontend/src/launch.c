// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * launch - running things outside the frontend: the game (with what is
 * given back to the system before it) and the X7DATA repair, and the
 * state file that remembers the last game.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>		/* malloc_trim() */
#endif

#include "app.h"
#include "fb.h"
#include "frame.h"
#include "games.h"
#include "gfx.h"
#include "input.h"
#include "launch.h"
#include "main.h"
#include "r3d.h"
#include "settings.h"
#include "ui.h"

#define LAUNCH		"/usr/bin/x7-launch"
#define DATA_REPAIR	"/usr/sbin/x7-datarepair"
#define STATE_FILE	"/share/system/frontend.state"
#define RAM_STATE	"/run/x7-ram.state"

char remember_sys[32];		/* the state file's system */
char remember_game[128];		/* the state file's game file name */

/* ------------------------------------------------------ starting a game */

/* Is an emulator already running (started from the USB shell with
 * x7-launch, which execs it, so it shows under its own name)?
 * (x7-browser's game_running()) */
static int game_running(void)
{
#ifdef X7_HEADLESS
	return 0;	/* no games to find in a test build */
#else
	DIR *d = opendir("/proc");
	struct dirent *e;
	int found = 0;

	if (!d)
		return 0;
	while (!found && (e = readdir(d))) {
		char path[288], comm[32];
		ssize_t r;
		int fd;

		if (e->d_name[0] < '0' || e->d_name[0] > '9')
			continue;
		snprintf(path, sizeof(path), "/proc/%s/comm", e->d_name);
		fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			continue;
		r = read(fd, comm, sizeof(comm) - 1);
		close(fd);
		if (r <= 0)
			continue;
		comm[r] = 0;
		comm[strcspn(comm, "\n")] = 0;
		found = !strcmp(comm, "retroarch") ||
			!strcmp(comm, "pcsx4all");
	}
	closedir(d);
	return found;
#endif
}

/* remember the selection: system=<folder>, game=<file
 * name>, via a temp file + rename; errors are ignored */
static void write_state_file(void)
{
	const struct gsystem *s = games_get(cur_sys);
	const char *base;
	char path[600], tmp[620];
	FILE *f;

	if (!s || cur_ngames <= 0 || sel_game >= cur_ngames)
		return;
	base = strrchr(cur_games[sel_game].file, '/');
	base = base ? base + 1 : cur_games[sel_game].file;
	path_of(path, sizeof(path), STATE_FILE);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "we");
	if (!f)
		return;
	fprintf(f, "system=%s\ngame=%s\n", s->folder, base);
	fclose(f);
	rename(tmp, path);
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
	if (game_running()) {
		set_toast("A game is already running (started from the USB shell?)");
		return;
	}
	write_state_file();
	read_ram_state();
	launch_msg[0] = 0;
	state = ST_LAUNCH;
	trans_t = 0;
	black_done = 0;
	crt_begun = 0;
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

	black_done = 0;
	/* the emulator to launch: the game's own choice, else the
	 * system's default, else the first installed one; a saved name
	 * that is not installed any more is ignored. The system default
	 * is looked up even when the entry cannot be read: the game's
	 * own choice then simply does not exist */
	emu = NULL;
	if (s && s->nemu) {
		int i;
		int have_entry =
			!games_entry(cur_sys, sel_game, entry,
				     sizeof(entry));

		saved = have_entry ?
			settings_get_own(s->folder, entry, "emulator") :
			NULL;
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
		set_toast("A game is already running (started from the USB shell?)");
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
	if (pid == 0) {
		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGQUIT, SIG_DFL);
		/* not our flag-only handler: S90x7games and init stop the
		 * emulator with SIGTERM, which makes it write its saves */
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		execl(LAUNCH, LAUNCH, emu_name, game_path, (char *)NULL);
		_exit(127);
	}
	if (pid > 0) {
		int passed = 0;

		/* a request that came just before the fork */
		if (quit_sig) {
			kill(pid, SIGTERM);
			passed = 1;
		}
		while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
			/* asked to stop while the game runs: pass it on
			 * once, so the emulator saves and quits */
			if (quit_sig && !passed) {
				kill(pid, SIGTERM);
				passed = 1;
			}
		}
	}
	pad_poll(16);
	/* the emulator has just written its saves and its config: get
	 * them onto the card now, not at the next writeback ~30 s later
	 * (x7-browser) */
	sync();
	if (fb_open())
		to_browser();	/* no usable screen any more */
#else
	/* the test build: the game "ran" and went well */
	pid = 0;
	fprintf(stderr, "x7fe: t=%lld ms: launching %s on %s (headless)\n",
		vm_now, game_path, emu_name);
#endif

	msg[0] = 0;
	if (pid < 0)
		snprintf(msg, sizeof(msg), "Could not start the emulator.");
	else if (WIFSIGNALED(status))
		snprintf(msg, sizeof(msg),
			 "The emulator crashed (signal %d). Log: "
			 "/share/system/logs/last-game.log",
			 WTERMSIG(status));
	else if (WIFEXITED(status) && WEXITSTATUS(status))
		snprintf(msg, sizeof(msg),
			 "The emulator stopped with error %d. Log: "
			 "/share/system/logs/last-game.log",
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
	if (gfx_alloc())
		to_browser();
	input_open(1000);
	state = ST_RETURN;
	trans_t = 0;
	crt_begun = 0;
	force_next_full = 1;
	clock_reset = 1;	/* the game took time: the frame clock
				   resyncs */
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
	while (input_poll(-1) != K_A)
		;
#else
	/* the test build does not run the tool: pretend it went well */
	pid = 0;
#endif
	if (pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status) >= 2)
		set_toast("X7DATA still has problems: check the card on a PC.");
#ifndef X7_HEADLESS
	if (fb_open())
		to_browser();
#endif
	clock_reset = 1;	/* the repair took time */
}
