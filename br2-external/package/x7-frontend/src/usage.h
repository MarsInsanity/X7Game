// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * usage - the "where does it go" page the Storage and Memory pages share
 * (Settings > Storage, Settings > Memory): a bar of parts standing on a
 * shelf (storage.x7m's segmented bar, its light and shadows), the picked
 * part sliding out of it like a drawer; the parts' labels lying on the
 * shelf in front of it, the pick in a pill; on the shelf's front the
 * picked part at the left (its swatch and name at 24, its lines at 20, 8
 * px apart) and the figure at the right (the number at 75, its unit at
 * 25, a line under it at 16); the bar's grow-in as the page opens; and the
 * list rows their category pages show (listkit's lk_rows48).
 *
 * One page at a time uses it (they are siblings in Settings): it tells
 * which with usage_use(), gives its parts and its numbers through a
 * struct usage_client, and calls usage_release() when it goes. What it
 * draws around this (a breadcrumb's right side, its panels, its lists'
 * contents) stays its own.
 *
 * Right to left it mirrors itself (docs/RTL-PLAN.md 2.1): the scene, the
 * front, usage_crumb_info(), usage_key() (Left and Right the screen's),
 * usage_list_row() and usage_list_track() take the design's
 * (left-to-right) coordinates, which a page must not pass through
 * mirror.h. usage_swatch() alone draws where it is told: its caller
 * mirrors its x.
 */
#ifndef X7_USAGE_H
#define X7_USAGE_H

#include <stddef.h>
#include <stdint.h>

#define USAGE_MAX	10	/* parts, Free (the last) included */

/* the screen rows of the layout */
#define USAGE_SCENE_Y	37	/* the shelf from frame row 74 down */
#define USAGE_FOOT_Y	442	/* the hint row's band starts here */

struct usage_part {
	/* the bar model's category that gives the part its place on the
	 * bar (the bar's order is the model's) */
	const char *slot;
	/* the model's category whose colour it has (the palette); NULL:
	 * slot's own */
	const char *color;
	const char *name;	/* its label, an English key */
	const char *tag;	/* its word in the test build's log */
};

struct usage_numbers {
	int seq;		/* changes whenever a number does */
	int known;		/* the labels have numbers (0: "...", Free's
				   always has) */
	uint64_t total;		/* the bar's whole */
	uint64_t bar[USAGE_MAX];	/* each part's stretch (Free: the rest) */
	uint64_t label[USAGE_MAX];	/* the size under each label */
};

struct usage_client {
	const char *name;	/* the test build's log word ("storage") */
	const char *model;	/* the bar model's file */
	int nparts;		/* the parts, Free the last */
	const struct usage_part *parts;
	uint64_t widest;	/* the widest size a label must have room for */
	/* the legend's room, in rows of labels at least (0: its own): a
	 * page of one row given two has Storage's shelf and front, its
	 * labels in the middle of the room */
	int legend_rows;
	uint16_t (*bg)(void);	/* the page's colour */
	void (*numbers)(struct usage_numbers *n);	/* as they are now */
	int (*panel_up)(void);	/* a panel covers the page (NULL: never) */
};

/* the page that draws (and animates) from now on */
void usage_use(const struct usage_client *c);
/* the page opens (first: not a return from a page above it): the bar
 * grows in once it has slid in (Reduce motion Off) */
void usage_open(int first);
/* the shelf with the bar and the legend; 0 drawn, -1 not (no model, no
 * memory: the page says it could not be drawn) */
int  usage_draw_scene(void);
/* the drawer's slide and the growth, from the page's anim: 1 while the
 * drawer slides (the growth paints the bar's rows alone, frame.c) */
int  usage_anim(double dt);
int  usage_sliding(void);	/* the drawer slides now */
/* Left/Right a part, Up/Down a row of five; 1 used */
int  usage_key(int k);
int  usage_pick(void);
void usage_pick_to(int part);
/* the bar grows in: the legend and the left text wait */
int  usage_growing(void);
/* the growth ends at once (a page opens above) */
void usage_grow_end(void);
/* everything held goes (the model, the shelf, the legend) */
void usage_release(void);
long usage_held(void);		/* bytes held now (0 after a release) */

/* The figure at the right of the shelf's front: used as a number at 75
 * px and its unit with "used" at 25 on one baseline, the caption under
 * them at 16, right-aligned at 633. The leftmost x of what it drew is
 * returned (the left text keeps clear of it); log (ln bytes, may be
 * NULL) gets "<number><unit> | <caption>" for the test build. */
int  usage_figure(uint64_t used, const char *caption, char *log, size_t ln);
/* The picked part at the left of the front: its swatch and name, then
 * lines l2, l3 (may be empty) at 20 and l4 (may be empty) at 16, never
 * past right_l (usage_figure()'s) */
void usage_front_left(const char *l2, const char *l3, const char *l4,
		      int right_l);

uint16_t usage_color(int part);	/* a part's colour (the palette's) */
/* a part's colour square, s px, at x as given (mirrored by the caller) */
void usage_swatch(int x, int y, int s, int part);
uint16_t usage_ink2(void);	/* the front's secondary ink */
int  usage_look_key(void);	/* the theme and language the pictures are of */
/* the breadcrumb's right side: its size and top */
void usage_crumb_info(const char *s);

/* the category pages' lists: rows of listkit's lk_rows48 */
struct usage_list {
	int n, sel, first;
};
void usage_list_clamp(struct usage_list *l);
/* Up/Down a row, L2/R2 a screen; 1 used */
int  usage_list_key(struct usage_list *l, int k);
/* the 4 px track that says where the list is */
void usage_list_track(const struct usage_list *l, int x);
/* one row from x0 to x1: the title and a line under it, the size at the
 * right with a bar under it as long as it is next to the biggest */
void usage_list_row(int x0, int x1, int y, int picked, const char *title,
		    const char *sub, uint64_t bytes, uint64_t big,
		    uint16_t col);
int  usage_list_rows(void);	/* the rows a screen shows */
int  usage_list_row_h(void);	/* a row's height */

/* frame.c's box layer: the growth's frames paint the bar's rows alone.
 * take() says whether the bar moved this frame and its screen rows (this
 * frame's and the last one's), can_repaint() whether those rows may be
 * painted on their own (clear of the legend), repaint() paints them. */
int  usage_bar_take(int *y0, int *y1);
int  usage_bar_can_repaint(void);
void usage_bar_repaint(void);

#endif
