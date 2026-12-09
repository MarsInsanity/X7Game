// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * layer - a fading layer over the page, see layer.h.
 */
#include <string.h>

#include "blend.h"
#include "gfx.h"
#include "layer.h"

void layer_draw(struct layer *l, int x, int y, int w, int h, int a, int seq,
		void (*draw)(const void *ctx), const void *ctx)
{
	int cx0, cy0, cx1, cy1, x0, y0, x1, y1, i, j, whole, keep;

	if (w > l->cap_w || h > l->cap_h)
		a = 0;
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	x0 = x > cx0 ? x : cx0;
	y0 = y > cy0 ? y : cy0;
	x1 = x + w < cx1 ? x + w : cx1;
	y1 = y + h < cy1 ? y + h : cy1;
	whole = x0 == x && y0 == y && x1 == x + w && y1 == y + h;
	/* What is recorded is what the whole screen shows. A change drawn
	 * into only some of its rows leaves the rest showing the old one:
	 * the record stays the old one, so the next frame still sees a
	 * change and draws all of it (the old box's rows too) */
	keep = layer_changed(l, a, seq) && !whole;
	if (keep) {
		l->under_ok = 0;
	} else {
		l->alpha = a;
		l->seq = seq;
		l->on = a > 0;
		l->x = x;
		l->y = y;
		l->w = w;
		l->h = h;
		l->under_ok = l->on && whole;
	}
	if (a <= 0 || x1 <= x0 || y1 <= y0)
		return;
	for (j = y0; j < y1; j++)
		memcpy(&l->under[(j - y) * l->cap_w + (x0 - x)], &gfx_hi[j][x0],
		       (size_t)(x1 - x0) * sizeof(uint16_t));
	draw(ctx);
	if (a >= 32)
		return;
	/* the fade: what was drawn over what was there */
	for (j = y0; j < y1; j++) {
		const uint16_t *u = &l->under[(j - y) * l->cap_w + (x0 - x)];
		uint16_t *d = &gfx_hi[j][x0];

		for (i = 0; i < x1 - x0; i++)
			d[i] = mix565(u[i], d[i], (uint32_t)a);
	}
}

int layer_changed(const struct layer *l, int a, int seq)
{
	return a != l->alpha || (a > 0 && seq != l->seq);
}

int layer_rows(const struct layer *l, int a, int y, int h, int *y0, int *y1)
{
	int a0 = 480, a1 = 0;

	if (l->on) {
		a0 = l->y;
		a1 = l->y + l->h;
	}
	if (a > 0) {
		if (y < a0)
			a0 = y;
		if (y + h > a1)
			a1 = y + h;
	}
	*y0 = a0;
	*y1 = a1;
	return a1 > a0;
}

int layer_can_repaint(const struct layer *l)
{
	return !l->on || l->under_ok;
}

void layer_restore(struct layer *l)
{
	int j;

	gfx_set_clip(0, 0, 640, 480);
	if (!l->on || !l->under_ok)
		return;
	for (j = 0; j < l->h; j++)
		memcpy(&gfx_hi[l->y + j][l->x], &l->under[j * l->cap_w],
		       (size_t)l->w * sizeof(uint16_t));
}
