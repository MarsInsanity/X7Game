// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * stars - a rating as five small stars, whole or half filled. The font has
 * no star character (Latin-1 only), so the star is a shape: a coverage mask
 * made once per size and blended like a glyph.
 */
#ifndef X7_STARS_H
#define X7_STARS_H

#include <stdint.h>

#define STARS_MAX_SIZE	20

/* the five stars' width at size s (px, s <= STARS_MAX_SIZE) */
int  stars_width(int s);
/* halves 0..10 half-stars filled in on, the rest in off; top-left at x, y,
 * within the clip */
void stars_draw(int x, int y, int s, int halves, uint16_t on, uint16_t off);

#endif
