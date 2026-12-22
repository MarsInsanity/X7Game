// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * launch_apps - running an app, and what is said when an app or a port has
 * ended. (start_app(), the way in, is in launch.c.)
 */
#define _GNU_SOURCE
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
#include "batpage.h"
#include "egg.h"
#include "fb.h"
#include "frame.h"
#include "games.h"
#include "gfx.h"
#include "i18n.h"
#include "ingame.h"
#include "input.h"
#include "launch_int.h"
#include "main.h"
#include "memstat.h"
#include "overlay.h"
#include "ports.h"
#include "r3d.h"
#include "sfx.h"
#include "slide.h"
#include "storage.h"
#include "toast.h"

#define APP_ARGS	8
#define APP_FILE	"/run/x7-emu.app"	/* x7-launch: an app runs */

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

void run_app(void)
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
void port_msg(char *msg, size_t n, pid_t pid, int status,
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
