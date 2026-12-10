// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * listkit - the pieces the list pages share, see listkit.h.
 */
#include "gfx.h"
#include "listkit.h"
#include "theme.h"

const struct lk_rows lk_rows40 = {
	.row_h = LK_ROW_H, .rows = LK_ROWS, .band_dy = 2, .band_r = 10,
	.inset = 12, .name_y = 5, .sub_y = 23, .star_y = 25, .mid_y = 11,
};

const struct lk_rows lk_rows48 = {
	.row_h = 48, .rows = 7, .band_dy = 3, .band_r = 12,
	.inset = 16, .name_y = 6, .sub_y = 26, .star_y = 28, .mid_y = 14,
};

void lk_first_follow_g(const struct lk_rows *g, int *first, int sel, int n)
{
	if (*first > sel)
		*first = sel;
	if (*first < sel - (g->rows - 1))
		*first = sel - (g->rows - 1);
	if (*first > n - g->rows)
		*first = n - g->rows;
	if (*first < 0)
		*first = 0;
}

void lk_track_g(const struct lk_rows *g, float pos, int n, int x)
{
	int h = g->row_h * g->rows - 4, th, ty;

	if (n <= g->rows)
		return;
	gfx_round_rect(x, LK_Y + 2, 4, h, 2, C_SURFACE);
	th = h * g->rows / n;
	if (th < 18)
		th = 18;
	ty = LK_Y + 2 + (int)((float)(h - th) * pos / (float)(n - g->rows) +
			      0.5f);
	gfx_round_rect(x, ty, 4, th, 2, C_INK3);
}

void lk_row_back_g(const struct lk_rows *g, int x0, int x1, int y,
		   int picked)
{
	if (picked)
		gfx_round_rect(x0, y + g->band_dy, x1 - x0,
			       g->row_h - 2 * g->band_dy, g->band_r, C_SEL);
}

uint16_t lk_ink_front(void)
{
	return theme_is_dark() ? C_INK2 : RGB(0x5C, 0x5E, 0x66);
}

void lk_first_follow(int *first, int sel, int n)
{
	lk_first_follow_g(&lk_rows40, first, sel, n);
}

void lk_track(float pos, int n, int x)
{
	lk_track_g(&lk_rows40, pos, n, x);
}

void lk_row_back(int x0, int x1, int y, int picked)
{
	lk_row_back_g(&lk_rows40, x0, x1, y, picked);
}
