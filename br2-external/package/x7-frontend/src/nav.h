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
 * A settings page is a page_def: it fills a widget list (wlist.h) from its
 * own data and acts on what the list reports, or draws and handles the
 * buttons itself.
 */
#ifndef X7_NAV_H
#define X7_NAV_H

#include <stdint.h>

#include "wlist.h"

enum { TAB_GAMES, TAB_APPS, TAB_SETTINGS, TAB_COUNT };	/* L1/R1 go round */

#define NAV_DEPTH	5	/* the Settings list and four pages above it */

/* the page types text: L1/R1 are for it, not page switches */
#define PF_KEYBOARD	1
/* a dialog (dialog.h): opens and closes in place over the page below,
 * which it draws itself first (dimmed by its scrim); no breadcrumb, no
 * tab behind it. Its .draw is required, and .anim should return
 * dialog_animating() */
#define PF_DIALOG	2
/* a prompt of the Settings stack that is not a PF_DIALOG card (the PIN
 * wheel): the plug-in question waits while it is up */
#define PF_PROMPT	4

struct page;

/* the .anim of a dialog page (PF_DIALOG): while its opening plays */
int nav_dialog_anim(struct page *p, double dt);

struct page_def {
	const char *name;	/* the breadcrumb's word for the page */
	/* fill p->wl (wl_begin(&p->wl, p->wl.view_top) ... wl_end()); called
	 * when the page opens, when it comes back to the top, after every
	 * change it acted on, and every tick_ms */
	void (*build)(struct page *p);
	/* a row changed or was activated (ev WL_CHANGED / WL_ACTIVATE) */
	void (*act)(struct page *p, int ev, int id);
	/* a button before the list sees it; 1 when the page used it up. The
	 * back button that nobody used closes the page. */
	int (*key)(struct page *p, int k);
	/* draws the content instead of the list (under the breadcrumb) */
	void (*draw)(struct page *p);
	/* the hint groups instead of the list's; returns how many */
	int (*hints)(struct page *p, const char *const **letters,
		     const char *const **labels);
	/* moves what the page animates (a scroll of its own); 1 while it
	 * still moves. The list's own scroll is moved by nav otherwise. */
	int (*anim)(struct page *p, double dt);
	/* the page's own background, the whole screen while it is up
	 * (NULL: the theme's) */
	uint16_t (*bg)(void);
	/* the page goes away: it is closed, or the Settings tab is left
	 * with it on the stack. What it holds can go; build() runs again
	 * when it is back on top */
	void (*leave)(struct page *p);
	int tick_ms;		/* > 0: build again this often while on top */
	/* with tick_ms: asked at every beat, and the page is built (and
	 * redrawn) only when it says 1; without it every beat builds */
	int (*poll)(struct page *p);
	unsigned flags;
};

struct page {
	const struct page_def *def;
	struct wlist wl;
	char title[48];		/* the breadcrumb's word (def->name unless
				   the opener gave one) */
	long long next_tick;
	int built;		/* build() has run once: a build that finds it
				   0 is the page opening */
};

/* start: forget the pages (the data was read again) */
void nav_init(void);
/* the data was read again while the Settings or Apps page is up: keep the
 * tab, the page stack and the scroll; the top page is built again */
void nav_reload(void);
/* the card was read again: a Security or Storage page (or one of their
 * sub-pages) is built from what the card held, so close it back to the
 * Settings list; other pages stay */
void nav_card_reloaded(void);
/* child mode has just gone on (secpage.c, after it made the lists again):
 * Settings closes and Home is up - the console is handed over here */
void nav_child_mode_entered(void);
/* the tab the header shows as the current one */
int  nav_tab(void);
/* how many pages are open on the Settings tab */
int  nav_depth(void);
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

/* Open a page above the top one (title NULL: the def's name), moving in
 * over it; the page that was filled in is returned, NULL when
 * the stack is full or no Settings page is up. */
struct page *nav_push(const struct page_def *def, const char *title);
/* close the top page, back to the one below (not the Settings list) */
void nav_pop(void);
/* the top page again (its data changed outside its own buttons) */
void nav_refresh(void);
/* the background of what is shown under the header: the top Settings
 * page's own, else the theme's */
uint16_t nav_bg(void);
/* From a Settings page: the Games tab comes in with the Game page of
 * shown system sys up and game selected */
void nav_open_game(int sys, int game);
/* From the Apps tab: the Settings tab comes in on Settings > Apps > the
 * app with this id, its page up and the Apps list below it (B goes back
 * to that list) */
void nav_open_app_info(const char *id);
/* From a Settings page: the Apps tab comes in, where the first-start
 * grant prompt is drawn (Settings cannot show it) */
void nav_show_apps_tab(void);
/* the same, and the game starts as the Games page is up (the launch the
 * Game page's A makes) */
void nav_open_game_start(int sys, int game);
/* the state the Games page comes back in (a Settings page deleted the
 * last game of the system it showed: Home) */
void nav_games_state(int st);
int  nav_games_state_get(void);

#endif
