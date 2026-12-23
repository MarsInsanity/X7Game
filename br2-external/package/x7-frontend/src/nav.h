// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * nav - the pages of the frontend and the ways between them.
 *
 * The header has three tabs: Games, Apps and Settings. L1/R1 move between
 * them with a slide (the old page goes out, the next comes in, the header
 * stays). The Games tab keeps its own state (Home, or a system's Game
 * page) while another tab is up. The Settings tab holds a stack of pages:
 * its list, and the pages that open from it. A page opens over the one
 * below: it comes in from the right a short way while fading in, the one
 * below moving a little to the left; closing, it goes back out to the
 * right, fading, and the one below comes back.
 *
 * A settings page is a page_def (page.h, with the calls a page makes; what
 * is here is the shell's: the main loop, the frame, the header).
 */
#ifndef X7_NAV_H
#define X7_NAV_H

#include <stddef.h>

#include "app.h"	/* nav_tab(), nav_depth() */
#include "page.h"	/* what a page needs: its type, the moves */

enum { TAB_GAMES, TAB_APPS, TAB_SETTINGS, TAB_COUNT };	/* L1/R1 go round */

#define NAV_DEPTH	5	/* the Settings list and four pages above it */

/* start: forget the pages (the data was read again) */
void nav_init(void);
/* the data was read again while the Settings or Apps page is up: keep the
 * tab, the page stack and the scroll; the top page is built again */
void nav_reload(void);
/* the card was read again: a Security or Storage page (or one of their
 * sub-pages) is built from what the card held, so close it back to the
 * Settings list; other pages stay */
void nav_card_reloaded(void);
/* the page on top of the Settings stack is a dialog or a prompt (a
 * PF_DIALOG card, the PIN wheel): the USB question waits for it */
int  nav_dialog_open(void);
/* the top Settings page is the on-screen keyboard (About's Rename page):
 * the USB question waits for it */
int  nav_keyboard_open(void);
/* A button; 1 when the page logic used it up. Called for every button
 * after the panels and the Search page had theirs. */
int  nav_key(int k);
/* once per frame, before the frame's rule for a full redraw: scrolls and
 * the pages' timers move, and ask for a redraw by bumping ui_seq */
void nav_tick(double dt);
int  nav_animating(void);	/* something still moves: frames at 60 fps */
/* draw what the shown tab has under the header (assumes the whole screen
 * as the clip, on a white background) */
void nav_draw_page(void);
/* one frame of a slide, whole, header included */
void nav_slide_frame(void);
/* the background of what is shown under the header: the top Settings
 * page's own, else the theme's */
uint16_t nav_bg(void);

/* What two services ask of the screens: the shell knows the pages, they do
 * not. */
/* what holds a new USB connection back (usbxfer.c): a panel, a dialog, the
 * Game Switcher ..., each reason added to buf for the switcher log; the
 * length of them, 0 when the screen is free */
size_t usbx_screen_held(char *buf, size_t n);
/* the pages let go of the memory they hold, before a game or an app starts
 * (launch.c) ... */
void launch_release_pages(void);
/* ... and of what they hold of X7DATA, before the computer gets it
 * (usbxfer.c) */
void usbx_release_pages(void);

#endif
