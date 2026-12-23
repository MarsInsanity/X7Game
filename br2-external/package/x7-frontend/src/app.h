// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * app - the colours, the states and the state of the page that
 * several modules share. All of it is defined in main.c, but for
 * nav_tab() and nav_depth() (nav.c).
 */
#ifndef X7_APP_H
#define X7_APP_H

#include <signal.h>

#include "games.h"
#include "gfx.h"
#include "theme.h"

/* the colours are the theme's (theme.h): C_BG, C_INK, C_ACCENT ... */

/* the states */
enum {
	ST_HOME,	/* the systems carousel */
	ST_TO_GAME,	/* consoles slide down, cartridges come down */
	ST_GAME,	/* the media carousel of one system */
	ST_TO_HOME,	/* cartridges up and out, consoles rise back */
	ST_LAUNCH,	/* the launch animation, then the game runs */
	ST_RETURN,	/* the return animation after the game */
	ST_SEARCH,	/* the Search / Rename page: the keyboard and the
			   results replace the carousel */
	ST_PAGE,	/* the Apps or Settings tab is up (nav.c); the Games
			   page's own state waits in nav.c */
	ST_SLIDE,	/* a move between pages: nav.c puts the frame together
			   from two pictures */
	ST_LOCK,	/* the PIN wheel before anything else: a PIN is set,
			   or the play time is over for today */
	ST_FOLDER_IN,	/* a folder opened: the page goes down, the folder's
			   comes down from above */
	ST_FOLDER_OUT,	/* a folder left: the page goes up, its parent
			   comes up from below */
};

/* asked to stop (SIGTERM/SIGHUP) */
extern volatile sig_atomic_t quit_sig;

extern int state;			/* the enum above */
extern double trans_t;		/* s since the transition started */
extern int sel_sys;			/* the system selected on Home */
extern float scroll, scroll_target;
extern int cur_sys;			/* the system of the Game page */
extern int sel_game;			/* the game selected */
extern float gscroll, gscroll_target;
extern float float_a;			/* the floating amplitude */
extern int repair_open;		/* the X7DATA repair panel is up */
extern int panel;			/* 0 none, 1 options, 2 delete,
					   3 the cartridge colour page,
					   4 the Game info page */
extern int ui_seq;			/* bumped to force a full frame */

/* the tab the header shows as the current one */
int  nav_tab(void);
/* how many pages are open on the Settings tab */
int  nav_depth(void);

/* the games of the current system */
extern const struct ggame *cur_games;
extern int cur_ngames;

#endif
