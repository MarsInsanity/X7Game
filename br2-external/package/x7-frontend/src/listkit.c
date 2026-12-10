// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * listkit - the pieces the list pages share, see listkit.h.
 */
#include "gfx.h"
#include "listkit.h"
#include "theme.h"

void lk_first_follow(int *first, int sel, int n)
{
	if (*first > sel)
		*first = sel;
	if (*first < sel - (LK_ROWS - 1))
		*first = sel - (LK_ROWS - 1);
	if (*first > n - LK_ROWS)
		*first = n - LK_ROWS;
	if (*first < 0)
		*first = 0;
}

void lk_track(float pos, int n, int x)
{
	int h = LK_ROW_H * LK_ROWS - 4, th, ty;

	if (n <= LK_ROWS)
		return;
	gfx_round_rect(x, LK_Y + 2, 4, h, 2, C_SURFACE);
	th = h * LK_ROWS / n;
	if (th < 18)
		th = 18;
	ty = LK_Y + 2 + (int)((float)(h - th) * pos / (float)(n - LK_ROWS) +
			      0.5f);
	gfx_round_rect(x, ty, 4, th, 2, C_INK3);
}

void lk_row_back(int x0, int x1, int y, int picked)
{
	if (picked)
		gfx_round_rect(x0, y + 2, x1 - x0, LK_ROW_H - 4, 10, C_SEL);
}

uint16_t lk_ink_front(void)
{
	return theme_is_dark() ? C_INK2 : RGB(0x5C, 0x5E, 0x66);
}
