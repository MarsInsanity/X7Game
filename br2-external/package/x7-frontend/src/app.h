// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * app - the colours, the states and the state of the page that
 * several modules share. All of it is defined in main.c.
 */
#ifndef X7_APP_H
#define X7_APP_H

#include "games.h"
#include "gfx.h"

#define C_WHITE	RGB(255, 255, 255)
#define C_BLACK	((uint16_t)0)
#define C_ACCENT	RGB(0x4F, 0x43, 0xAE)
#define C_TRIG	RGB(0xB5, 0xB6, 0xE4)
#define C_GREY	RGB(0xD9, 0xD9, 0xD9)
#define C_LGREY	RGB(0x9A, 0x9A, 0x9A)
#define C_MGREY	RGB(0x70, 0x70, 0x70)	/* the secondary text grey */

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
};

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
					   3 the cartridge colour page */
extern int ui_seq;			/* bumped to force a full frame */

/* the games of the current system */
extern const struct ggame *cur_games;
extern int cur_ngames;

#endif
