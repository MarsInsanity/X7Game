// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * listkit - the pieces the list pages share, see listkit.h.
 */
/* rtl: mirrored */
#include <stdlib.h>

#include "gfx.h"
#include "listkit.h"
#include "mirror.h"
#include "theme.h"

const struct lk_rows lk_rows40 = {
	.row_h = LK_ROW_H, .rows = LK_ROWS, .band_dy = 2, .band_r = 10,
	.inset = 12, .name_y = 5, .sub_y = 23, .star_y = 25, .mid_y = 11,
};

const struct lk_rows lk_rows48 = {
	.row_h = 48, .rows = 7, .band_dy = 3, .band_r = 12,
	.inset = 16, .name_y = 6, .sub_y = 26, .star_y = 28, .mid_y = 14,
};

/* The name's ink starts 3 px under its top and ends 11 px later; the
 * second line's (15 px) starts 2 px under its top, as tall. Here: 12 px
 * of room above the name's ink and 12 below the second line's, 8 between
 * them (9, 5 and 11 between the text boxes); a name alone has its ink in
 * the middle. The band keeps the 48 px rows' share of the height. */
const struct lk_rows lk_rows56 = {
	.row_h = 56, .rows = 6, .band_dy = 4, .band_r = 14,
	.inset = 16, .name_y = 9, .sub_y = 30, .star_y = 32, .mid_y = 19,
};

/* The short row: a name alone, its ink (rows 3..13 of its box) in the
 * middle of 40 px, 14 above and 15 below as in today's rows; the band
 * the tall row's share of the height (48 of 56: 34 of 40), its radius as
 * round. Its text is as far in as the tall rows'. */
const struct lk_rows lk_rows56_short = {
	.row_h = 40, .rows = 0, .band_dy = 3, .band_r = 10,
	.inset = 16, .name_y = 11, .sub_y = 0, .star_y = 0, .mid_y = 11,
};

/* ------------------------------------------- rows of two heights */

static int var_kept(const struct lk_var *v)
{
	return v->tall && v->top;
}

const struct lk_rows *lk_var_geom(const struct lk_var *v, int i)
{
	if (!var_kept(v) || i < 0 || i >= v->n)
		return v->g;
	return v->top[i + 1] - v->top[i] == v->g->row_h ? v->g : v->s;
}

int lk_var_top(const struct lk_var *v, int i)
{
	i = i < 0 ? 0 : i > v->n ? v->n : i;
	return var_kept(v) ? v->top[i] : i * v->g->row_h;
}

int lk_var_h(const struct lk_var *v, int i)
{
	return lk_var_geom(v, i)->row_h;
}

int lk_var_view(const struct lk_var *v)
{
	return v->g->row_h * v->g->rows;
}

int lk_var_at(struct lk_var *v, int px)
{
	int lo, hi, i, k;

	if (v->n <= 0)
		return 0;
	if (px <= 0)
		return 0;
	if (px >= lk_var_top(v, v->n))
		return v->n - 1;
	if (!var_kept(v))
		return px / v->g->row_h;
	/* from last time's row: a glide or a press moves a few rows a
	 * frame */
	i = v->hint < 0 ? 0 : v->hint >= v->n ? v->n - 1 : v->hint;
	for (k = 0; k < 8; k++) {
		if (px < v->top[i])
			i--;
		else if (px >= v->top[i + 1])
			i++;
		else
			return v->hint = i;
	}
	/* a jump: the tops are in order */
	lo = 0;
	hi = v->n - 1;
	while (lo < hi) {
		i = (lo + hi + 1) / 2;
		if (v->top[i] <= px)
			lo = i;
		else
			hi = i - 1;
	}
	return v->hint = lo;
}

/* the first row whose top is at px or below it */
static int var_from(struct lk_var *v, int px)
{
	int r = lk_var_at(v, px);

	return lk_var_top(v, r) < px ? r + 1 : r;
}

int lk_var_sync(struct lk_var *v, int n, unsigned key, const void *id)
{
	int i, total, view = lk_var_view(v), rc = 0;

	n = n < 0 ? 0 : n;
	if (v->built && v->n == n && v->key == key && v->id == id)
		return 0;
	v->built = 1;
	v->n = n;
	v->key = key;
	v->id = id;
	v->hint = 0;
	if (v->tall) {
		if (n + 1 > v->cap) {
			int *t = realloc(v->top, (size_t)(n + 1) * sizeof(*t));

			if (!t) {
				/* every row tall: the list still works */
				free(v->top);
				v->top = NULL;
				v->cap = 0;
				rc = -1;
			} else {
				v->top = t;
				v->cap = n + 1;
			}
		}
		if (v->top) {
			v->top[0] = 0;
			for (i = 0; i < n; i++)
				v->top[i + 1] = v->top[i] + (v->tall(i) ?
					v->g->row_h : v->s->row_h);
		}
	}
	total = lk_var_top(v, n);
	v->maxoff = total <= view ? 0 : lk_var_top(v, var_from(v, total - view));
	return rc;
}

void lk_var_follow(struct lk_var *v, int *off, int sel)
{
	int view = lk_var_view(v), t, b;

	if (v->n <= 0) {
		*off = 0;
		return;
	}
	sel = sel < 0 ? 0 : sel >= v->n ? v->n - 1 : sel;
	/* a row's top: the list may have changed under it */
	*off = lk_var_top(v, lk_var_at(v, *off));
	t = lk_var_top(v, sel);
	b = lk_var_top(v, sel + 1);
	if (*off > t)
		*off = t;
	if (b - *off > view)
		*off = lk_var_top(v, var_from(v, b - view));
	if (*off > v->maxoff)
		*off = v->maxoff;
	if (*off < 0)
		*off = 0;
}

int lk_var_page(struct lk_var *v, int sel, int dir)
{
	int px = lk_var_top(v, sel) + dir * lk_var_view(v);

	if (v->n <= 0)
		return 0;
	return px < 0 ? 0 : lk_var_at(v, px);
}

void lk_var_track(const struct lk_var *v, float off, int x)
{
	int view = lk_var_view(v), total = lk_var_top(v, v->n);
	int h = view - 4, th, ty;

	if (total <= view || v->maxoff <= 0)
		return;
	gfx_round_rect(rtl_x(x, 4), LK_Y + 2, 4, h, 2, C_SURFACE);
	th = (int)((long long)h * view / total);
	if (th < 18)
		th = 18;
	if (off > (float)v->maxoff)
		off = (float)v->maxoff;
	if (off < 0.0f)
		off = 0.0f;
	ty = LK_Y + 2 + (int)((float)(h - th) * off / (float)v->maxoff + 0.5f);
	gfx_round_rect(rtl_x(x, 4), ty, 4, th, 2, C_INK3);
}

void lk_var_back(const struct lk_var *v, int i, int x0, int x1, int y,
		 int picked)
{
	const struct lk_rows *g = lk_var_geom(v, i);

	if (picked)
		gfx_round_rect(rtl_x(x0, x1 - x0), y + g->band_dy, x1 - x0,
			       g->row_h - 2 * g->band_dy, g->band_r, C_SEL);
}

/* ------------------------------------------------ rows of one height */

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
	gfx_round_rect(rtl_x(x, 4), LK_Y + 2, 4, h, 2, C_SURFACE);
	th = h * g->rows / n;
	if (th < 18)
		th = 18;
	ty = LK_Y + 2 + (int)((float)(h - th) * pos / (float)(n - g->rows) +
			      0.5f);
	gfx_round_rect(rtl_x(x, 4), ty, 4, th, 2, C_INK3);
}

void lk_row_back_g(const struct lk_rows *g, int x0, int x1, int y,
		   int picked)
{
	if (picked)
		gfx_round_rect(rtl_x(x0, x1 - x0), y + g->band_dy, x1 - x0,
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
