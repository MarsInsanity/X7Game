// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ingame - the running game and the menu a tap of FN opens over it
 * (ingame.c). launch.c starts the game and waits for it.
 */
#ifndef X7_INGAME_H
#define X7_INGAME_H

#include <signal.h>
#include <sys/types.h>

/* the child that execs the emulator, so its pid is the emulator's */
struct game {
	pid_t pid;
	const char *emu;	/* "pcsx4all", or a RetroArch core's name */
	int status;		/* from waitpid(), once exited */
	int exited;
	int stopped;
	int term_sent;		/* SIGTERM is on its way: never a second */
	int group;		/* a user app: pid is the x7-sandbox that leads
				   the app's own session, and the menu stops
				   and continues that whole process group */
	int app;		/* the menu is an app's (Continue, Exit):
				   GAME_APP an app, GAME_PORT a native port
				   (x7-launch's /run/x7-emu.app says so too);
				   0 the full menu */
	const char *folder;	/* the game's, as launch.c names it (its
				   position: Exit Game clears it); NULL for
				   an app */
	const char *entry;
	int place_pending;	/* a saved place or the time's-up state is
				   still to be loaded, or the place's load was
				   given up: Exit Game keeps the position */
	int left;		/* Exit Game was chosen */
	const char *notice;	/* said as the menu opens, or NULL */
	long long term_at;	/* when the SIGTERM went (game_quit()) */
	int killed;		/* and the SIGKILL after it (game_reap()) */
	sigset_t wait_mask;	/* for ppoll(): what may wake it */
};

/* A port or an app in its box (group) that does not leave within
 * GAME_KILL_MS of the SIGTERM (it ignores it, or hangs in its saving) is
 * ended by SIGKILL to its group: nothing else can stop it (the menu and FN
 * are refused once the SIGTERM is out, and the time's-up lock waits for
 * it). x7-sandbox is that group's leader, and its death ends the box: the
 * box's process 1 follows it (PR_SET_PDEATHSIG) and the PID namespace ends
 * with its init. An emulator is not touched: its one SIGTERM is its save,
 * however long the card takes. Called from the wait loop; 1 when the
 * SIGKILL went just now. */
#define GAME_KILL_MS	5000
int game_reap(struct game *g, long long now);

enum { GAME_APP = 1, GAME_PORT = 2 };	/* struct game's app */

void game_check(struct game *g);	/* take in what the child did */
void game_quit(struct game *g);		/* ask it to quit, once */
/* the menu, from stopping the game to letting it go on */
void ingame_menu(struct game *g);

/* One value of /run/x7-emu.info, the file an emulator describes the running
 * content in ("state=", "cheats=", "last="): key is the whole prefix. The
 * menu and launch_play.c's play-time limit read that file through this, so its
 * budget, its line endings and "the first one wins" are one rule. 0 with
 * the value in dst, -1 when there is no such line or it does not fit n. */
int x7_info_get(const char *key, char *dst, size_t n);

#endif
