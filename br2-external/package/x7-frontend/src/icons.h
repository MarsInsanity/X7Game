// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * icons - the flat UI icons (the settings list's and the small ones the
 * pages use), drawn from the design file's vectors. They are kept as
 * alpha masks rendered at build time at the heights the pages use, so the
 * console only blends a mask in one colour, the way text is drawn.
 */
#ifndef X7_ICONS_H
#define X7_ICONS_H

#include <stdint.h>

enum icon_id {
	ICON_BATTERY,		/* the settings list: Battery */
	ICON_STORAGE,		/* Storage */
	ICON_DISPLAY,		/* Display */
	ICON_SECURITY,		/* Security */
	ICON_SYSTEM,		/* System */
	ICON_ABOUT,		/* About handheld */
	ICON_CHEVRON,		/* a right-pointing chevron: breadcrumbs, rows
				   that open a page */
	ICON_CHECK,		/* a tick: the chosen entry of a list */
	ICON_SUN,		/* the brightness slider */
	ICON_COUNT
};

/* Draw icon id with its top-left at (x, y), h pixels tall (its width
 * follows its own aspect), in colour c, clipped like the rest of gfx. An
 * h the icon was not rendered at uses the nearest rendered height. */
void icon_draw(int id, int x, int y, int h, uint16_t c);
/* the width icon_draw() uses for that height */
int icon_width(int id, int h);

#endif
