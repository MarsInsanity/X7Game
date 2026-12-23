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
	ICON_PALETTE,		/* the settings list: Customization (drawn in
				   mkicons.py, not from the design) */
	ICON_VOL0,		/* the volume pill: a speaker, no wave ... */
	ICON_VOL1,
	ICON_VOL2,
	ICON_VOL3,		/* ... three waves */
	ICON_MUTE,		/* the speaker crossed out (0 %) */
	ICON_APP_RETROARCH,	/* the Apps tab (assets/icons/retroarch.svg) */
	ICON_APP_PCSX4ALL,	/* (assets/icons/pcsx4all.svg) */
	ICON_APP_FILES,		/* the File Manager (assets/icons/files.svg) */
	ICON_FACT_CPU,		/* About handheld's Device facts cards (drawn
				   in mkicons.py): the processor, */
	ICON_FACT_RAM,		/* the memory module, */
	ICON_FACT_SD,		/* the microSD card, */
	ICON_FACT_SCREEN,	/* the display, */
	ICON_FACT_BATTERY,	/* the battery */
	ICON_COUNT
};

/* Draw icon id with its top-left at (x, y), h pixels tall (its width
 * follows its own aspect), in colour c, clipped like the rest of gfx. An
 * h the icon was not rendered at uses the nearest rendered height. */
void icon_draw(int id, int x, int y, int h, uint16_t c);
/* the same, turned round left to right (a chevron in a right-to-left
 * page, mirror.h) */
void icon_draw_flipped(int id, int x, int y, int h, uint16_t c);
/* draw the nearest rendered mask fitted by nearest-neighbour scaling into
 * an arbitrary w x h box (a 32 px slot has no mask of its own) */
void icon_draw_fit(int id, int x, int y, int w, int h, uint16_t c);
/* the width icon_draw() uses for that height */
int icon_width(int id, int h);

/* mirror.h's icon: at x, y (left edge in the design): mirrored in place; flip: a
 * directional icon (a chevron, an arrow) also turns round */
void rtl_icon(int id, int x, int y, int h, uint16_t c, int flip);

#endif
