// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * aboutcards - the top of Settings > About handheld: the banner (the X7
 * mark, the tagline, the R36S in the user's handheld colour on its slanted
 * band) and "Device facts", a row of five cards that scrolls sideways:
 * CPU, Memory, Storage, Display, Battery. A opens Memory, Storage and
 * Battery on their own pages, CPU and Display on a small details page.
 *
 * Both are rows of the About page's list (wlist.h's W_HERO and W_STRIP):
 * they scroll up out of view with the rows below them. The banner stays
 * black in both themes (a brand banner); the picture of its art side (the
 * band, the R36S: 3D, drawn once) is kept for the colourway, the theme and
 * the reading direction it was made for and made again only when one of
 * them changes.
 */
#ifndef X7_ABOUTCARDS_H
#define X7_ABOUTCARDS_H

#include "page.h"
#include "wlist.h"

#define ABOUT_HERO_H	160	/* the banner's row: the banner 4 px under
				   the breadcrumb, 6 px of room below it */
#define ABOUT_STRIP_H	138	/* the cards (128) and 10 px under them */

enum { FACT_CPU, FACT_MEMORY, FACT_STORAGE, FACT_DISPLAY, FACT_BATTERY,
       FACT_N };

/* the cards' texts, read from the system now (the page asks again every
 * second, like its other readings) */
void aboutcards_fill(void);
/* the wl_hero() and wl_strip() drawings */
void aboutcards_hero(const struct wrow *r, int y, int sel);
void aboutcards_strip(const struct wrow *r, int y, int sel);
/* the strip's slide to the card pos; 1 while it moves */
int  aboutcards_anim(int pos, double dt);
/* A on card i: its page */
void aboutcards_open(int i);
/* the banner's picture, the model and the strip's state go (the page left) */
void aboutcards_leave(void);

#endif
