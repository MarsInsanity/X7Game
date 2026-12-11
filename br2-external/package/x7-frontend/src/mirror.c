// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * mirror - the layout helpers for a right-to-left UI, see mirror.h.
 */
#include "gfx.h"
#include "i18n.h"
#include "icons.h"
#include "input.h"
#include "mirror.h"

#define SCREEN_W	640

int rtl_on(void)
{
	return i18n_rtl();
}

int rtl_x_in(int x, int w, int left, int right)
{
	return i18n_rtl() ? left + right - x - w : x;
}

int rtl_x(int x, int w)
{
	return rtl_x_in(x, w, 0, SCREEN_W);
}

int rtl_px(int x)
{
	return i18n_rtl() ? SCREEN_W - x : x;
}

void rtl_points(float *p, int n)
{
	int i;

	if (!i18n_rtl())
		return;
	for (i = 0; i < n; i++)
		p[2 * i] = (float)SCREEN_W - p[2 * i];
}

void rtl_text_start_in(int x, int left, int right, int top, int size,
		       uint16_t c, const char *s)
{
	if (i18n_rtl())
		gfx_text_right(left + right - x, top, size, c, s);
	else
		gfx_text(x, top, size, c, s);
}

void rtl_text_start(int x, int top, int size, uint16_t c, const char *s)
{
	rtl_text_start_in(x, 0, SCREEN_W, top, size, c, s);
}

void rtl_text_end_in(int end, int left, int right, int top, int size,
		     uint16_t c, const char *s)
{
	if (i18n_rtl())
		gfx_text(left + right - end, top, size, c, s);
	else
		gfx_text_right(end, top, size, c, s);
}

void rtl_text_end(int right, int top, int size, uint16_t c, const char *s)
{
	if (i18n_rtl())
		gfx_text(SCREEN_W - right, top, size, c, s);
	else
		gfx_text_right(right, top, size, c, s);
}

void rtl_icon(int id, int x, int y, int h, uint16_t c, int flip)
{
	int w = icon_width(id, h);

	if (!i18n_rtl())
		icon_draw(id, x, y, h, c);
	else if (flip)
		icon_draw_flipped(id, SCREEN_W - x - w, y, h, c);
	else
		icon_draw(id, SCREEN_W - x - w, y, h, c);
}

int rtl_key(int k)
{
	if (!i18n_rtl())
		return k;
	return k == K_LEFT ? K_RIGHT : k == K_RIGHT ? K_LEFT : k;
}

int rtl_key_side(int k)
{
	if (!i18n_rtl())
		return k;
	return k == K_L2 ? K_R2 : k == K_R2 ? K_L2 : rtl_key(k);
}

const char *rtl_arrow(int next)
{
	/* U+203A / U+2039, in logical order: the bidi order mirrors them
	 * on a right-to-left level */
	return next ? "\xe2\x80\xba" : "\xe2\x80\xb9";
}

int rtl_dir(int next)
{
	int d = next ? 1 : -1;

	return i18n_rtl() ? -d : d;
}
