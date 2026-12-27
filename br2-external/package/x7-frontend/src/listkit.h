// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * listkit - the pieces the list pages share: the Games tab's list views
 * (listview.c) and Storage's lists (storage.c) look the same and must stay
 * so - the rows' geometry, the track beside them, the picked row, the
 * second ink on a shelf's ledge, and how the first row follows the pick.
 *
 * The rows come in two sizes, a list's choice (struct lk_rows): the 40 px
 * the lists started with, and the roomier 48 px the owner asked for (a
 * little towards the settings rows, 68 with a second line, well short of
 * them). The list views use the roomy one; a list that has not moved its
 * own text to the roomy offsets yet keeps the old one, which the
 * functions and names without a geometry are. The list views' rows are
 * of two heights (struct lk_var): 56 px with a second line, 40 with the
 * name alone; Storage's keep one height.
 *
 * The pieces that draw (the picked row's band, the track) mirror
 * themselves right to left (docs/RTL-PLAN.md 1.1): the callers pass the
 * design's x and never wrap it in rtl_*.
 */
#ifndef X7_LISTKIT_H
#define X7_LISTKIT_H

#include <stdint.h>

#define LK_Y		78	/* the first row's top, every list */

/* a list's rows: their height and how many are on the screen, the picked
 * row's band inside one, and where the text goes in one */
struct lk_rows {
	int row_h, rows;
	int band_dy, band_r;	/* the band: row_h - 2 * band_dy high, radius */
	int inset;		/* the text, in from the row's sides */
	int name_y;		/* the name (16 px), from the row's top */
	int sub_y;		/* the line under it (15 px in the roomy rows,
				   12 in today's) */
	int star_y;		/* stars on that line */
	int mid_y;		/* a name with nothing under it */
};

/* today's rows (40 px, nine), the roomy ones (48 px, seven), and the list
 * views' (56 px, six: as much room above the name as below the second
 * line, now that the second line is 15 px) */
extern const struct lk_rows lk_rows40, lk_rows48, lk_rows56;

/* the list views' rows with a name alone (40 px, the name in the middle):
 * a list of lk_rows56 rows whose rows without a second line are these */
extern const struct lk_rows lk_rows56_short;

/* the favorite mark (stars.h) before a game's name, and what it moves the
 * name by */
#define LK_FAV_STAR	13
#define LK_FAV_W	(LK_FAV_STAR + 5)

/* ------------------------------------------- rows of two heights
 *
 * A list whose rows are tall (g: a second line under the name) or short
 * (s: the name alone), the row's own say (tall(i)). Where each row starts
 * is worked out once and kept (n + 1 tops, in pixels from the first row's
 * top), and again only when the list changes: lk_var_sync() is given the
 * list's identity every frame and compares it. A frame then costs a few
 * steps whatever the list's length: the tops are looked up, and the row
 * at a pixel is found from the one found last (a binary search for a far
 * jump). Without tall() every row is tall and nothing is kept. Scrolling
 * is in pixels: off, the first pixel on screen, always a row's top (no
 * row cut under the header) once the list rests. */
struct lk_var {
	const struct lk_rows *g, *s;
	int (*tall)(int i);	/* NULL: every row is tall */
	/* the list worked out: its rows, identity and tops */
	int n, built;
	unsigned key;
	const void *id;
	int *top, cap;
	int maxoff;		/* the last offset: the end of the list at
				   (or a little above) the screen's foot */
	int hint;		/* the row lk_var_at() found last */
};

/* the list is n rows, key and id what it is (a generation, the array):
 * the tops worked out again if any differs; -1 out of memory (every row
 * is then taken as tall) */
int lk_var_sync(struct lk_var *v, int n, unsigned key, const void *id);
/* the row's geometry, its top (i = n: the list's height) and height */
const struct lk_rows *lk_var_geom(const struct lk_var *v, int i);
int lk_var_top(const struct lk_var *v, int i);
int lk_var_h(const struct lk_var *v, int i);
/* the pixels the rows have on screen */
int lk_var_view(const struct lk_var *v);
/* the row at pixel px of the list (0..n-1) */
int lk_var_at(struct lk_var *v, int px);
/* the offset once the pick is sel: it moves only when the pick would
 * leave the screen, to a row's top, at most maxoff */
void lk_var_follow(struct lk_var *v, int *off, int sel);
/* a page down (dir 1) or up (-1) from sel: the row a screen's height of
 * pixels away */
int lk_var_page(struct lk_var *v, int sel, int dir);
/* the track for the list scrolled to off (pixels, a gliding one between
 * rows): as long as the screen's share of the list's height */
void lk_var_track(const struct lk_var *v, float off, int x);
/* row i's background at y when it is the pick */
void lk_var_back(const struct lk_var *v, int i, int x0, int x1, int y,
		 int picked);

/* the first row on screen once the pick is sel of n: it moves only when
 * the pick would leave the screen */
void lk_first_follow_g(const struct lk_rows *g, int *first, int sel, int n);
/* the 4 px track that says where the list is, at x: the list's first row
 * on screen pos (a gliding one may be between two rows); none when every
 * row fits */
void lk_track_g(const struct lk_rows *g, float pos, int n, int x);
/* the picked row's background, x0..x1 */
void lk_row_back_g(const struct lk_rows *g, int x0, int x1, int y,
		   int picked);
/* the secondary text on a shelf's ledge (the theme's C_INK2 is too light
 * on the light grey) */
uint16_t lk_ink_front(void);

/* the same with today's rows (lk_rows40), for the lists that keep them */
#define LK_ROW_H	40	/* a row */
#define LK_ROWS		9	/* the rows on screen */
void lk_first_follow(int *first, int sel, int n);
void lk_track(float pos, int n, int x);
void lk_row_back(int x0, int x1, int y, int picked);

#endif
