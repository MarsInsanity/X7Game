// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * stars - the rating stars, see stars.h. They mirror themselves right to
 * left: the callers pass the design's x.
 */
/* rtl: mirrored */
#include <math.h>

#include "gfx.h"
#include "mirror.h"
#include "stars.h"

#define SS	4	/* samples per pixel and axis */

/* two sizes are kept: the Game page's and the Game info page's */
static struct {
	int s;
	uint8_t m[STARS_MAX_SIZE * STARS_MAX_SIZE];
} cache[2];
static int next_slot;

static int gap_of(int s)
{
	return s / 4 > 2 ? s / 4 : 2;
}

int stars_width(int s)
{
	return 5 * s + 4 * gap_of(s);
}

/* a five-pointed star in an s x s box, point up: ten vertices, the inner
 * ones at 0.45 of the outer radius */
static int inside(float px, float py, float s)
{
	float vx[10], vy[10], cx = s / 2.0f, cy = s * 0.53f, r = s * 0.5f;
	int i, j, in = 0;

	for (i = 0; i < 10; i++) {
		float a = (float)(-M_PI / 2.0 + i * M_PI / 5.0);
		float rr = i & 1 ? r * 0.45f : r;

		vx[i] = cx + rr * cosf(a);
		vy[i] = cy + rr * sinf(a);
	}
	for (i = 0, j = 9; i < 10; j = i++)
		if ((vy[i] > py) != (vy[j] > py) &&
		    px < (vx[j] - vx[i]) * (py - vy[i]) / (vy[j] - vy[i]) +
			 vx[i])
			in = !in;
	return in;
}

static const uint8_t *mask_for(int s)
{
	int i, x, y, a, b, n;
	uint8_t *m;

	for (i = 0; i < 2; i++)
		if (cache[i].s == s)
			return cache[i].m;
	i = next_slot;
	next_slot = !next_slot;
	cache[i].s = s;
	m = cache[i].m;
	for (y = 0; y < s; y++)
		for (x = 0; x < s; x++) {
			n = 0;
			for (a = 0; a < SS; a++)
				for (b = 0; b < SS; b++)
					n += inside(x + (b + 0.5f) / SS,
						    y + (a + 0.5f) / SS,
						    (float)s);
			m[y * s + x] = (uint8_t)(n * 255 / (SS * SS));
		}
	return m;
}

/* Right to left the stars run from the right and fill from it (Android's
 * RatingBar is a progress bar and mirrors): the caller passes the left
 * edge in the design; the star itself is symmetric and never flipped. */
void stars_draw(int x, int y, int s, int halves, uint16_t on, uint16_t off)
{
	const uint8_t *m;
	int i, cx0, cy0, cx1, cy1, step = s + gap_of(s);

	if (s < 4 || s > STARS_MAX_SIZE)
		return;
	m = mask_for(s);
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	for (i = 0; i < 5; i++, x += step) {
		int left = halves - 2 * i, sx = rtl_x(x, s), split;

		if (left >= 2 || left <= 0) {
			gfx_mask(sx, y, s, s, left >= 2 ? on : off, m);
			continue;
		}
		/* a half star: its start half filled (the left; the right,
		 * mirrored), the end half empty, each inside the clip that
		 * was set */
		split = rtl_on() ? sx + s - s / 2 : sx + s / 2;
		gfx_set_clip(cx0, cy0, split < cx1 ? split : cx1, cy1);	/* rtl: same - split from the mirrored star */
		gfx_mask(sx, y, s, s, rtl_on() ? off : on, m);
		gfx_set_clip(split > cx0 ? split : cx0, cy0, cx1, cy1);	/* rtl: same - split from the mirrored star */
		gfx_mask(sx, y, s, s, rtl_on() ? on : off, m);
		gfx_set_clip(cx0, cy0, cx1, cy1);	/* rtl: same - the clip as it was */
	}
}

void star_draw(int x, int y, int s, uint16_t c)
{
	/* rtl: placed - the caller mirrored x; the star is symmetric */
	if (s < 4 || s > STARS_MAX_SIZE)
		return;
	gfx_mask(x, y, s, s, c, mask_for(s));
}
