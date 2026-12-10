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
	sigset_t wait_mask;	/* for ppoll(): what may wake it */
};

void game_check(struct game *g);	/* take in what the child did */
void game_quit(struct game *g);		/* ask it to quit, once */
/* the menu, from stopping the game to letting it go on */
void ingame_menu(struct game *g);

#endif
