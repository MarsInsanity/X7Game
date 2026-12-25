// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * wlist - the widget toolkit of the settings pages: a vertical list of
 * rows (a row with a title and a value or a chevron, a toggle, a choice, a
 * slider, a radio entry, an info line, a section header, a spacer, a line
 * of text, and the big entry of the Settings list), one focus that the
 * D-pad moves, and smooth scrolling for pages taller than the screen.
 *
 * A page fills its list from its own data (wl_begin, the adders, wl_end)
 * every time something changed, and acts on what wl_key() reports. The
 * list keeps the focus and the scroll through a refill, so a page can
 * rebuild itself after every change without the selection jumping.
 */
#ifndef X7_WLIST_H
#define X7_WLIST_H

#include "ease.h"

enum wkind {
	W_ENTRY,	/* the Settings list's entry: icon, title, subtitle */
	W_ROW,		/* title, optional subtitle, optional value / chevron */
	W_TOGGLE,	/* a switch */
	W_CHOICE,	/* one of a few options, shown as "‹ value ›" whether
			   focused or not (Left and Right change it) */
	W_SLIDER,	/* a bar the D-pad moves */
	W_RADIO,	/* an entry of a list, ticked when chosen */
	W_INFO,		/* a key on the left and its value on the right */
	W_SECTION,	/* a header over the rows that follow */
	W_SPACER,	/* a gap, optionally with a thin line */
	W_TEXT,		/* a centred line, not focusable */
	W_CARDS,	/* the two Light/Dark preview cards; pos 0 or 1 */
	W_BAR,		/* a wide, tall rounded bar the D-pad fills (the
			   brightness): a slider with an icon inside and no
			   knob */
	W_HERO,		/* a block the page draws itself, not focusable (the
			   About page's banner) */
	W_STRIP,	/* a focusable block the page draws itself: a row of
			   n things side by side, pos the one picked (Left and
			   Right move it, A opens it): the About page's
			   Device facts cards */
};

struct wrow;
/* a W_HERO's or W_STRIP's drawing: y is the block's top on the screen, sel
 * whether it has the focus; it mirrors itself right to left (the page that
 * draws it passes through mirror.h) and clips to the list's area, which is
 * set */
typedef void (*wl_draw_fn)(const struct wrow *r, int y, int sel);

#define WF_DISABLED	1	/* greyed, can be focused but does nothing */
#define WF_CHEVRON	2	/* a row that opens another page or a panel
				   (the only rows with a lone "›") */
#define WF_DIVIDER	4	/* a spacer with a line in it */
#define WF_ACTION	8	/* an info row that A does something on */
#define WF_SECRET	16	/* the same, but no hint says so */

#define WL_MAX		100	/* the most rows of a page: Customization's
				   Systems page has a row per system (up to
				   G_MAX_SYSTEMS, checked there) */
#define WL_NOICON	(-1)

struct wrow {
	unsigned char kind;
	unsigned char flags;
	short id;		/* the page's own number for the row */
	short icon;		/* ICON_*, or WL_NOICON */
	short h;		/* a spacer's height */
	int on;			/* toggle, radio: switched on / chosen */
	int pos, min, max, step;	/* slider; a choice's pos is its index */
	const char *const *opts;	/* a choice's options */
	int nopts;
	wl_draw_fn draw;	/* a W_HERO's, a W_STRIP's */
	/* translated UTF-8 text, kept as a copy: sized for the longest row
	 * strings in assets/i18n (108 / 139 / 115 bytes before the NUL) with
	 * headroom; set_text() never cuts a character in half */
	char title[120];
	char sub[168];
	char value[128];
};

struct wlist {
	struct wrow rows[WL_MAX];
	struct wrow sink;	/* where rows go that did not fit */
	int n;
	int focus;		/* the focused row, -1 when none can be */
	int view_top;		/* the first screen row of the list */
	int view_bottom;	/* where its rows end (WL_BOTTOM): a sheet
				   with a pinned footer sets its own */
	int peek;		/* the next entry peeking above the hints says
				   there is more (the Settings list, its rows
				   ENTRY_H tall): no scroll bar */
	int ev_id;		/* the row the last wl_key() event was on */
	int keep_id;		/* the id of the focused row when a refill
				   began: the focus goes back to it (0: none,
				   the place in the list is kept instead) */
	float scroll, target;	/* px; the page's own scroll and where it
				   is heading */
	struct glide glide;	/* how it gets there */
};

/* refilling: wl_begin() empties the list, the adders add rows, wl_end()
 * puts the focus back on the row it was on (found by its id, so rows that
 * come and go above it do not move it; a row with id 0 is found by its
 * place), or on one that can have it, and the scroll where it shows */
void wl_begin(struct wlist *l, int view_top);
void wl_end(struct wlist *l);

struct wrow *wl_entry(struct wlist *l, int id, int icon, const char *title,
		      const char *sub);
struct wrow *wl_row(struct wlist *l, int id, const char *title,
		    const char *sub, const char *value, int flags);
struct wrow *wl_toggle(struct wlist *l, int id, const char *title,
		       const char *sub, int on);
/* the same, with a baked icon at the start of the row (the Settings >
 * Apps > Permissions rows): the title and its note start after the icon */
struct wrow *wl_toggle_icon(struct wlist *l, int id, int icon,
			    const char *title, const char *sub, int on);
struct wrow *wl_choice(struct wlist *l, int id, const char *title,
		       const char *const *opts, int nopts, int pos);
struct wrow *wl_slider(struct wlist *l, int id, const char *title, int icon,
		       int min, int max, int step, int pos);
struct wrow *wl_cards(struct wlist *l, int id, const char *title, int pos);
struct wrow *wl_bar(struct wlist *l, int id, const char *title, int icon,
		    int min, int max, int step, int pos);
struct wrow *wl_radio(struct wlist *l, int id, const char *title,
		      const char *sub, int chosen);
struct wrow *wl_info(struct wlist *l, int id, const char *key,
		     const char *value);
struct wrow *wl_section(struct wlist *l, const char *title);
struct wrow *wl_spacer(struct wlist *l, int h, int divider);
struct wrow *wl_text(struct wlist *l, const char *text);
/* a block h px high that fn draws (not focusable) */
struct wrow *wl_hero(struct wlist *l, int h, wl_draw_fn fn);
/* a focusable block h px high that fn draws: n things, the pos-th picked;
 * Left and Right move pos (WL_MOVED), A is WL_ACTIVATE */
struct wrow *wl_strip(struct wlist *l, int id, int h, int n, int pos,
		      wl_draw_fn fn);
/* a row that is not there yet: greyed, "Coming soon" as its value */
struct wrow *wl_disabled(struct wlist *l, int id, const char *title);

/* what a button did, from wl_key() */
enum {
	WL_NONE,	/* nothing for the list: the page may use the button */
	WL_MOVED,	/* the focus or the scroll moved */
	WL_ACTIVATE,	/* A on a row that opens or does something: l->ev_id */
	WL_CHANGED,	/* a toggle, choice or slider changed: l->ev_id */
};
int wl_key(struct wlist *l, int k);

const struct wrow *wl_focused(const struct wlist *l);
/* the scroll moves toward its target; 1 while it is still moving */
int wl_tick(struct wlist *l, double dt);
/* the focused row's band on the screen (x, y, w, h) and the rows the
 * list shows in (cy0..cy1); 0 when there is none or it is not pressed
 * (the theme cards) */
int wl_focus_box(const struct wlist *l, int *x, int *y, int *w, int *h,
		 int *cy0, int *cy1);
/* draw the rows under l->view_top, clipped to the list's area */
void wl_draw(const struct wlist *l);

/* the list's own metrics, for a page that draws something beside it */
#define WL_BOTTOM	450	/* the rows end here: the hints are below */

#endif
