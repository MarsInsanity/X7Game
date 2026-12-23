// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * lift - the focus elevation, see lift.h.
 */
#include <math.h>

#include "ease.h"
#include "gfx.h"
#include "hooktab.h"
#include "lift.h"
#include "motion.h"
#include "ripple.h"
#include "theme.h"

#define SHADOW_BLUR	6	/* px of the soft edge */
#define SHADOW_DROP	2	/* the shadow reaches this far below the box
				   (on top of the rise) */

static int cur_key = LIFT_NONE;
static float rise = 1.0f;	/* 0..1 of the rise */
static int seen;		/* something rising was drawn this frame */
static long screen;		/* the screen it was drawn on */

float lift_amount(int key)
{
	long s = hook_screen_id();

	seen = 1;
	if (key != cur_key) {
		/* the focus moved to it: it rises. On a screen that has
		 * just come (a page, a panel) it is there risen, as the
		 * page is */
		cur_key = key;
		rise = s != screen || motion_level() == MOTION_MAX ? 1.0f : 0.0f;
	}
	screen = s;
	return key == LIFT_NONE ? 0.0f : ease_fosi(rise);
}

int lift_animating(void)
{
	return rise < 1.0f && cur_key != LIFT_NONE;
}

int lift_dy(float a)
{
	return (int)(LIFT_PX * a + 0.5f);
}

int lift_tick(double dt)
{
	float dur = EASE_SMALL;
	int drawn = seen;

	seen = 0;
	if (rise >= 1.0f)
		return 0;
	/* what rose is not on the screen any more (a frame only draws
	 * the page when something changed, and while it rises every
	 * frame does): no frames for it */
	if (!drawn || cur_key == LIFT_NONE) {
		rise = 1.0f;
		return 0;
	}
	if (motion_level() == MOTION_MILD)
		dur /= 2;
	rise += (float)(dt / dur);
	if (rise > 1.0f)
		rise = 1.0f;
	return 1;
}

/* the pixel darkened toward black by a/256 */
static uint16_t shade(uint16_t d, int a)
{
	int r = d >> 11, g = (d >> 5) & 63, b = d & 31;

	r -= (r * a) / 256;
	g -= (g * a) / 256;
	b -= (b * a) / 256;
	return (uint16_t)((r << 11) | (g << 5) | b);
}

void lift_shadow(int x, int y, int w, int h, int r, float amount)
{
	/* the dark theme needs a deeper shadow to be seen at all */
	int peak = (int)((theme_is_dark() ? 150.0f : 60.0f) * amount);
	int drop = lift_dy(amount) + SHADOW_DROP;
	int c0, c1, c2, c3, x0, y0, x1, y1, i, j;
	float sy = (float)(y + drop);

	if (peak <= 0)
		return;
	gfx_get_clip(&c0, &c1, &c2, &c3);
	x0 = x - SHADOW_BLUR > c0 ? x - SHADOW_BLUR : c0;
	x1 = x + w + SHADOW_BLUR < c2 ? x + w + SHADOW_BLUR : c2;
	y0 = y + r > c1 ? y + r : c1;	/* above that the box covers it */
	y1 = y + h + drop + SHADOW_BLUR < c3 ?
	     y + h + drop + SHADOW_BLUR : c3;
	for (j = y0; j < y1; j++) {
		float py = j + 0.5f;
		uint16_t *d = &gfx_hi[j][0];

		for (i = x0; i < x1; i++) {
			float px = i + 0.5f;
			float ex = fmaxf(fmaxf(x + r - px, px - (x + w - r)), 0);
			float ey = fmaxf(fmaxf(sy + r - py,
					       py - (sy + h - r)), 0);
			float dist = sqrtf(ex * ex + ey * ey) - (float)r;
			float k;

			/* the dropped shape, its edge fading out over
			 * SHADOW_BLUR px */
			if (dist <= 0)
				k = 1.0f;
			else if (dist >= SHADOW_BLUR)
				continue;
			else {
				k = 1.0f - dist / SHADOW_BLUR;
				k *= k;
			}
			d[i] = shade(d[i], (int)(peak * k));
		}
	}
}
