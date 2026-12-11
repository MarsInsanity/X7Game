// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * icons - the flat UI icons, drawn from the generated alpha masks. The
 * design file's vectors were rasterised by tools/frontend/mkicons.py;
 * icons_data.h holds one mask per icon at each height the pages use, so
 * drawing is a mask blend in one colour, clipped like text.
 */
#include <stdlib.h>

#include "icons.h"

#include "gfx.h"
#include "icons_data.h"

#define NHEIGHTS \
	((int)(sizeof(x7_icon_heights) / sizeof(x7_icon_heights[0])))

/* the mask for id at the rendered height nearest to h */
static const struct x7_icon_img *icon_for(int id, int h)
{
	const struct x7_icon_img *row;
	int i, best = 0, bestd = -1;

	if (id < 0 || id >= ICON_COUNT)
		return NULL;
	row = x7_icon_images[id];
	for (i = 0; i < NHEIGHTS; i++) {
		int d = h > x7_icon_heights[i] ?
			h - x7_icon_heights[i] : x7_icon_heights[i] - h;

		if (bestd < 0 || d < bestd) {
			bestd = d;
			best = i;
		}
	}
	return &row[best];
}

void icon_draw(int id, int x, int y, int h, uint16_t c)
{
	const struct x7_icon_img *img = icon_for(id, h);

	if (!img)
		return;
	gfx_mask(x, y, img->w, img->h, c, &x7_icon_alpha[img->off]);
#ifdef X7_HEADLESS
	gfx_drawlog_icon(id, x, y, img->w, img->h, 0);	/* the test's log */
#endif
}

void icon_draw_flipped(int id, int x, int y, int h, uint16_t c)
{
	const struct x7_icon_img *img = icon_for(id, h);
	uint8_t *m;
	int i, j;

	if (!img)
		return;
	m = malloc((size_t)img->w * img->h);
	if (!m)
		return;
	for (j = 0; j < img->h; j++)
		for (i = 0; i < img->w; i++)
			m[j * img->w + i] = x7_icon_alpha[img->off +
				(size_t)j * img->w + (size_t)(img->w - 1 - i)];
	gfx_mask(x, y, img->w, img->h, c, m);
	free(m);
#ifdef X7_HEADLESS
	gfx_drawlog_icon(id, x, y, img->w, img->h, 1);	/* the test's log */
#endif
}

int icon_width(int id, int h)
{
	const struct x7_icon_img *img = icon_for(id, h);

	return img ? img->w : 0;
}
