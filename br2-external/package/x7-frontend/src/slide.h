// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * slide - moving one page out and another in. The two pages are taken as
 * pictures of everything under the header (gfx_hi rows SL_Y0..479) and
 * each frame of the move is put together from them, so any page, flat or
 * with 3D models on it, can take part without knowing about the move.
 */
#ifndef X7_SLIDE_H
#define X7_SLIDE_H

#include <stdint.h>

#define SL_Y0	50		/* the first row that moves: under the header */

/* Room for the two pictures of a tab slide (axis 0) or of a page opening
 * or closing (axis 1); -1 when memory is short or Reduce motion has no
 * such move (the caller then changes page without the move). Pair it with
 * slide_end(). */
int  slide_begin(int axis);
void slide_end(void);
int  slide_active(void);
/* the colour the pages stand on (the shared-axis fade goes through it);
 * white until the theme says otherwise */
void slide_set_background(uint16_t c);

#define SLIDE_OUT	0	/* the page that leaves */
#define SLIDE_IN	1	/* the page that arrives */
/* copy what gfx_hi shows under the header into the picture */
void slide_grab(int which);

/* One frame, drawn into gfx_hi under the header. dir is +1 when the
 * content moves left (the next page comes from the right), -1 for the
 * other way; pos is how far it has gone, 0..1, already eased.
 *
 * slide_full: the pages follow each other edge to edge.
 * slide_axis: the shared-axis move of a page that opens another: each
 * page travels only SLIDE_AXIS_DIST px and fades; fade_out and fade_in
 * are 0..1 (1 = fully visible). */
#define SLIDE_AXIS_DIST	128	/* a fifth of the screen */
void slide_full(int dir, float pos);
void slide_axis(int dir, float pos, float fade_out, float fade_in);

#endif
