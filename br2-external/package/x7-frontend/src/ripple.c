// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ripple - the press feedback, see ripple.h.
 */
#include <math.h>
#ifdef X7_HEADLESS
#include <stdio.h>
#endif
#include <stdlib.h>

#include "app.h"
#include "apps.h"
#include "ease.h"
#include "gfx.h"
#include "ginfo.h"
#include "layer.h"
#include "main.h"
#include "motion.h"
#include "nav.h"
#include "options.h"
#include "ripple.h"

#define GROW_MS		250
#define FADE_MS		150

struct box {
	int x, y, w, h, r, cy0, cy1;
	uint16_t ink;
};


static struct {
	int on;
	struct box b;		/* the shape */
	int lx, ly, lw, lh;	/* the part of it on the screen (the layer) */
	long ctx;
	long long from;
	float grow;		/* this frame's radius, 0..1 */
	int a;			/* this frame's alpha, of 256 (0: gone) */
	int seq;		/* bumped as it changes: the layer's content */
} rp;

static struct layer rl = LAYER_INIT(NULL, 0, 0);

void ripple_times(int *grow, int *fade)
{
	int l = motion_level();

	*grow = l == MOTION_MAX ? 0 : l == MOTION_MILD ? GROW_MS / 2 : GROW_MS;
	*fade = l == MOTION_MAX ? 0 : l == MOTION_MILD ? FADE_MS / 2 : FADE_MS;
}

/* the ink's alpha at its fullest, of 256: 16 % on the dark theme (light
 * ink shows less on a dark page), 12 % on the light one */
static int peak_alpha(void)
{
	return theme_is_dark() ? 41 : 31;
}

int ripple_at(long long t, float *grow, int *a256)
{
	int g, f, peak = peak_alpha();

	ripple_times(&g, &f);
	if (!g || t < 0 || t >= g + f)
		return 0;
	if (t < g) {
		*grow = ease_fosi((float)t / (float)g);
		*a256 = peak;
	} else {
		*grow = 1.0f;
		*a256 = (int)((float)peak *
			      (1.0f - ease_foli((float)(t - g) / (float)f)));
	}
	return 1;
}

long screen_id(void)
{
	return (long)state * 1000003L + (long)nav_tab() * 7919L +
	       (long)nav_depth() * 523L + (long)panel * 61L +
	       (long)apps_mode() * 11L + (long)color_page_open() * 5L +
	       (long)repair_open * 3L + (long)ginfo_is_open();
}

static void drop(void)
{
	rp.on = 0;
	rp.a = 0;
}

void ripple_press(int x, int y, int w, int h, int r, uint16_t ink, int cy0,
		  int cy1)
{
	const struct box box = { x, y, w, h, r, cy0, cy1, ink };
	const struct box *b = &box;
	int g, f, x0, y0, x1, y1;

	ripple_times(&g, &f);
	if (!g)
		return;		/* Reduce motion Max: none */
	x0 = b->x > 0 ? b->x : 0;
	x1 = b->x + b->w < 640 ? b->x + b->w : 640;
	y0 = b->y > b->cy0 ? b->y : b->cy0;
	y1 = b->y + b->h < b->cy1 ? b->y + b->h : b->cy1;
	if (y0 < 0)
		y0 = 0;
	if (y1 > 480)
		y1 = 480;
	if (x1 <= x0 || y1 <= y0)
		return;
	/* a new press over an old one: the old one's pixels go back
	 * first, then the buffer is the new box's. Where the old one was
	 * stays on record, so that its rows are drawn again too */
	if (rl.on && rl.under_ok)
		layer_restore(&rl);
	if ((x1 - x0) * (y1 - y0) > rl.cap_w * rl.cap_h || !rl.under) {
		free(rl.under);
		rl.under = malloc((size_t)(x1 - x0) * (size_t)(y1 - y0) *
				  sizeof(uint16_t));
	}
	if (!rl.under) {
		/* no memory: no ripple, and nothing kept to put back (the
		 * press's own change draws the page again) */
		rl.cap_w = rl.cap_h = 0;
		rl.on = 0;
		rl.alpha = 0;
		drop();
		return;
	}
	rl.cap_w = x1 - x0;
	rl.cap_h = y1 - y0;
	rl.under_ok = 0;
	rp.on = 1;
	rp.b = *b;
	rp.lx = x0;
	rp.ly = y0;
	rp.lw = x1 - x0;
	rp.lh = y1 - y0;
	rp.ctx = screen_id();
	rp.from = now_ms();
	rp.grow = 0;
	rp.a = 0;
	rp.seq++;
#ifdef X7_HEADLESS
	/* the test build says where it is */
	fprintf(stderr, "x7fe: ripple at %d,%d %dx%d\n", b->x, b->y, b->w,
		b->h);
#endif
}

void ripple_cancel(void)
{
	drop();
}

void ripple_follow(int x, int y, int w, int h)
{
	if (rp.on && (x != rp.b.x || y != rp.b.y || w != rp.b.w ||
		      h != rp.b.h))
		drop();
}

void ripple_tick(void)
{
	if (rp.on && screen_id() != rp.ctx) {
		/* its screen went: what drew the new one drew over it */
		drop();
		rl.on = 0;
	}
	if (rp.on && !ripple_at(now_ms() - rp.from, &rp.grow, &rp.a))
		drop();
	if (rp.on)
		rp.seq++;	/* it changes every frame it is up */
	/* once it is off the screen, its buffer goes */
	if (!rp.on && !rl.on && rl.under) {
		free(rl.under);
		rl.under = NULL;
		rl.cap_w = rl.cap_h = 0;
	}
}

/* the pixel blended toward ink by a/256 */
static uint16_t mix256(uint16_t d, uint16_t s, int a)
{
	int dr = d >> 11, dg = (d >> 5) & 63, db = d & 31;
	int sr = s >> 11, sg = (s >> 5) & 63, sb = s & 31;

	dr += ((sr - dr) * a) / 256;
	dg += ((sg - dg) * a) / 256;
	db += ((sb - db) * a) / 256;
	return (uint16_t)((dr << 11) | (dg << 5) | db);
}

static float clampf01(float v)
{
	return v < 0 ? 0 : v > 1 ? 1 : v;
}

void ripple_paint(int x, int y, int w, int h, int r, float grow, int a256,
		  uint16_t ink, int cy0, int cy1)
{
	float cx = x + w / 2.0f, cy = y + h / 2.0f;
	/* at its fullest it reaches the box's far corners */
	float rad = grow * sqrtf((float)(w * w + h * h)) / 2.0f;
	int c0, c1, c2, c3, x0, y0, x1, y1, i, j;

	if (a256 <= 0 || rad <= 0)
		return;
	gfx_get_clip(&c0, &c1, &c2, &c3);
	x0 = x > c0 ? x : c0;
	x1 = x + w < c2 ? x + w : c2;
	y0 = y > c1 ? y : c1;
	y0 = y0 > cy0 ? y0 : cy0;
	y1 = y + h < c3 ? y + h : c3;
	y1 = y1 < cy1 ? y1 : cy1;
	for (j = y0; j < y1; j++) {
		uint16_t *d = &gfx_hi[j][0];
		float py = j + 0.5f, dy = py - cy, ady = fabsf(dy);
		float out = rad + 0.5f, in = rad - 0.5f, ho, hi;
		int i0, i1;

		/* the circle's span in this row (ho: beyond it nothing,
		 * hi: within it all covered); the pixels outside the span
		 * are not looked at */
		if (ady >= out)
			continue;
		ho = sqrtf(out * out - dy * dy);
		hi = ady < in ? sqrtf(in * in - dy * dy) : -1.0f;
		i0 = (int)floorf(cx - ho);
		i1 = (int)ceilf(cx + ho);
		if (i0 < x0)
			i0 = x0;
		if (i1 > x1)
			i1 = x1;
		for (i = i0; i < i1; i++) {
			float px = i + 0.5f, dx = px - cx, cov = 1.0f;

			if (fabsf(dx) > hi) {
				/* its soft edge */
				cov = clampf01(rad - sqrtf(dx * dx + dy * dy) +
					       0.5f);
				if (cov <= 0)
					continue;
			}
			if (r > 0) {
				/* the item's rounded corners (only in a
				 * corner's square is anything cut) */
				float ex = fmaxf(fmaxf(x + r - px,
						       px - (x + w - r)), 0);
				float ey = fmaxf(fmaxf(y + r - py,
						       py - (y + h - r)), 0);

				if (ex > 0 && ey > 0) {
					cov *= clampf01(r - sqrtf(ex * ex +
								  ey * ey) +
							0.5f);
					if (cov <= 0)
						continue;
				}
			}
			d[i] = mix256(d[i], ink, (int)(cov * a256));
		}
	}
}

static void draw_cb(const void *ctx)
{
	(void)ctx;
	ripple_paint(rp.b.x, rp.b.y, rp.b.w, rp.b.h, rp.b.r, rp.grow, rp.a,
		     rp.b.ink, rp.b.cy0, rp.b.cy1);
}

void ripple_draw(void)
{
	if (!rp.on && !rl.on)
		return;		/* nothing up, nothing to take off */
	layer_draw(&rl, rp.lx, rp.ly, rp.lw, rp.lh, rp.on ? 32 : 0, rp.seq,
		   draw_cb, NULL);
}

void ripple_pressed(void)
{
	int c0, c1, c2, c3;
	float grow = rp.grow;
	int a = rp.a;

	if (!rp.on || screen_id() != rp.ctx)
		return;
	/* pressed just now (the usual case: A opened the page): as it
	 * shows a little into its growth */
	if (grow < 0.6f) {
		grow = 0.6f;
		a = peak_alpha();
	}
	gfx_get_clip(&c0, &c1, &c2, &c3);
	gfx_set_clip(0, 0, 640, 480);
	ripple_paint(rp.b.x, rp.b.y, rp.b.w, rp.b.h, rp.b.r, grow, a,
		     rp.b.ink, rp.b.cy0, rp.b.cy1);
	gfx_set_clip(c0, c1, c2, c3);
	drop();
	rl.on = 0;
}

int ripple_changed(void)
{
	if (!rp.on && !rl.on)
		return 0;
	return layer_changed(&rl, rp.on ? 32 : 0, rp.seq);
}

int ripple_animating(void)
{
	return rp.on;
}

int ripple_rows(int *y0, int *y1)
{
	return layer_rows(&rl, rp.on ? 32 : 0, rp.ly, rp.lh, y0, y1);
}

int ripple_can_repaint(void)
{
	return layer_can_repaint(&rl);
}

void ripple_repaint(void)
{
	layer_restore(&rl);
	ripple_draw();
}
