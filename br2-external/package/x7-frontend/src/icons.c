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
#include "mirror.h"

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

/* A slot's height (a Settings row's 32 px) is not one the masks were
 * baked at. Take the nearest one and scale its mask into the box, the same
 * nearest-neighbour rule the app icons use. */
void icon_draw_fit(int id, int x, int y, int w, int h, uint16_t c)
{
	const struct x7_icon_img *img = icon_for(id, h);
	uint8_t *m;
	int i, j;

	if (!img || w < 1 || h < 1)
		return;
	m = malloc((size_t)w * (size_t)h);
	if (!m)
		return;
	for (j = 0; j < h; j++)
		for (i = 0; i < w; i++)
			m[(size_t)j * w + i] = x7_icon_alpha[img->off +
				(size_t)(j * img->h / h) * img->w +
				(size_t)(i * img->w / w)];
	gfx_mask(x, y, w, h, c, m);
	free(m);
}

int icon_width(int id, int h)
{
	const struct x7_icon_img *img = icon_for(id, h);

	return img ? img->w : 0;
}

void rtl_icon(int id, int x, int y, int h, uint16_t c, int flip)
{
	int mx = rtl_x(x, icon_width(id, h));	/* x itself left to right */

	if (flip && rtl_on())
		icon_draw_flipped(id, mx, y, h, c);
	else
		icon_draw(id, mx, y, h, c);
}
