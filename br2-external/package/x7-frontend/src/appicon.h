// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * appicon - a card app's icon (the X7I/X7C reader and drawer the frontend
 * uses), a small bounded cache of them, and the ROOT marker on a tile.
 */
#ifndef X7_APPICON_H
#define X7_APPICON_H

#include <stdint.h>

/* The cache is keyed by the app's apps[] index: a scan or a sort changes
 * what an index means, so both call app_icon_reset() when they do it. */
void app_icon_reset(void);

/* Draw a card app's icon into a size x size box at (x, y), which is the
 * caller's, already mirrored, place. folder is the app's plain path
 * (already through path_of()); stem is a validated plain name; colour
 * selects stem.x7c over stem.x7i. 0 when there is no readable icon - the
 * caller then draws the first letter. */
int  app_icon_draw(int index, const char *folder, const char *stem, int colour,
		   int x, int y, int size, uint16_t c);
/* 1 when the icon of this index was refused (bad header, cut short, too
 * big, a link): the caller draws the first letter instead */
int  app_icon_bad(int index);

/* §2.6's ROOT chip: 10 px "ROOT" in the on-accent colour on the accent
 * fill, at the caller's (x, y), 3 px corners. */
void app_root_chip(int x, int y);

#endif
