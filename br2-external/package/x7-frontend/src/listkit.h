// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * listkit - the pieces the list pages share: the Games tab's list views
 * (listview.c) and Storage's lists (storage.c) look the same and must stay
 * so - the rows' geometry, the track beside them, the picked row, the
 * second ink on a shelf's ledge, and how the first row follows the pick.
 */
#ifndef X7_LISTKIT_H
#define X7_LISTKIT_H

#include <stdint.h>

#define LK_Y		78	/* the first row's top */
#define LK_ROW_H	40	/* a row */
#define LK_ROWS		9	/* the rows on screen */

/* the first row on screen once the pick is sel of n: it moves only when
 * the pick would leave the screen */
void lk_first_follow(int *first, int sel, int n);
/* the 4 px track that says where the list is, at x: the list's first row
 * on screen pos (a gliding one may be between two rows); none when every
 * row fits */
void lk_track(float pos, int n, int x);
/* the picked row's background, x0..x1 */
void lk_row_back(int x0, int x1, int y, int picked);
/* the secondary text on a shelf's ledge (the theme's C_INK2 is too light
 * on the light grey) */
uint16_t lk_ink_front(void);

#endif
