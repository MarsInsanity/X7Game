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
 * functions and names without a geometry are.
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

/* today's rows (40 px, nine), and the roomy ones (48 px, seven) */
extern const struct lk_rows lk_rows40, lk_rows48;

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
