// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * usage - see usage.h. Made from storage.c's main page (its bar, its
 * shelf and legend, its front, its grow-in, its list rows), which Storage
 * draws exactly as before through it; the Memory page draws the same.
 *
 * Right to left (docs/RTL-PLAN.md 2.1) it mirrors itself: the pages pass
 * the design's (left-to-right) coordinates. The bar's stretches run from
 * the right (the geometry is mirrored about the model's middle, which is
 * the screen's; the light stays where it is: the bar is a lit object), so
 * its growth goes leftwards from the right end; the legend is laid out
 * mirrored inside its canvas (never the canvas's pixels); the figure, the
 * picked part's text, the list rows and their size bars swap sides, and
 * Left and Right are the screen's (D1).
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "ease.h"
#include "games.h"
#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "listkit.h"
#include "main.h"
#include "mirror.h"
#include "motion.h"
#include "r3d.h"
#include "setmodel.h"
#include "shelf.h"
#include "sysinfo.h"
#include "theme.h"
#include "ui.h"
#include "usage.h"

#define SCENE_Y		USAGE_SCENE_Y
#define FOOT_Y		USAGE_FOOT_Y
#define LEGEND_GAP	1.33f	/* bar to legend, shelf units */
#define DRAWER_DZ	1.1f	/* the picked stretch: forward, in U */
#define DRAWER_DY	0.3f	/* and up */
#define DRAWER_S	0.25f	/* the slide, s (Reduce motion speeds it) */
/* the light page's bar (bar_light()): Free a light grey, apart from
 * System's #ADAAC6; the faces turned from the light lifted this share of
 * the way back to full light; the bar's shadows on the shelf this strong */
#define LIGHT_FREE	RGB(0xD9, 0xDC, 0xE3)
#define LIGHT_SIDE	0.45f
#define LIGHT_SHADOW	0.55f

/* the lists' rows: the list views' roomy ones (listkit.h) */
static const struct lk_rows *const LR = &lk_rows48;

/* the page that uses it now, and its numbers as last asked */
static const struct usage_client *cl;
static struct usage_numbers N;
#define NP		(cl->nparts)
#define FREE_P		(cl->nparts - 1)
#define PANEL_UP	(cl->panel_up && cl->panel_up())
/* the test build's lines, in the page's word ("x7fe: storage ...") */
#define ULOG(fmt, ...)	fprintf(stderr, "x7fe: %s " fmt, cl->name, \
				##__VA_ARGS__)

#ifdef X7_HEADLESS
/* the test build reports what the scenes cost (CPU time, this PC's) */
static long cpu_us(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
	return (long)ts.tv_sec * 1000000L + ts.tv_nsec / 1000;
}
#endif

/* ------------------------------------------------------------ memory */

static long u_held;		/* bytes this module holds (shelf.c counts
				   its own) */

/* zeroed, as storage.c's st_alloc() (the bar's vertices rely on it) */
static void *u_alloc(size_t n)
{
	size_t *p = calloc(1, n + sizeof(size_t) * 2);

	if (!p)
		return NULL;
	p[0] = n;
	u_held += (long)n;
	return p + 2;
}

static void u_free(void *q)
{
	size_t *p = q;

	if (!p)
		return;
	u_held -= (long)p[-2];
	free(p - 2);
}

long usage_held(void)
{
	return u_held;
}

static void u_size(char *dst, size_t n, uint64_t bytes)
{
	sysinfo_size(dst, n, (unsigned long long)bytes);
}

/* the front's secondary ink, as the owner's frame: black at 30 % over
 * the shelf's grey face (dark: the theme's secondary ink) */
uint16_t usage_ink2(void)
{
	return theme_is_dark() ? C_INK2 : RGB(0x84, 0x85, 0x8A);
}

/* the numbers as the page has them now */
static void numbers_now(void)
{
	if (cl && cl->numbers)
		cl->numbers(&N);
}

/* ------------------------------------------------------------ the bar */

static struct x7m *model;
static int model_bad;		/* the file is missing or broken */
static int cat_of_model[USAGE_MAX];	/* our category -> the model's, -1 */
static uint16_t cat_col[USAGE_MAX];
static int nseg;		/* source triangles of one stretch */
static float ring[64][2];	/* the bar's cross-section (y, z) */
static int nring;
static float ring_c[2];
static float bar_mid;		/* the model's middle in x: right to left
				   the bar is mirrored about it (shelf.c
				   centres the model on the screen) */

/* the bar built for the numbers: which stretch is which */
static struct x7_mesh seg_out;	/* x7m_segments()'s, in its buffers */
static int slot_cat[USAGE_MAX];	/* stretch k's category */
static int nslot;
static int first_cat = -1, last_cat = -1;
static float span[USAGE_MAX][2];
static int free_end;		/* the free part has room after the last */
static uint16_t free_col;
static uint8_t free_flags;
static int bar_seq = -1;

/* the bar as drawn: seg_out with drawers out, and the caps they need */
static struct x7_vert *bar_v;
static struct x7_tri *bar_t;
static int bar_vcap, bar_tcap;
static struct x7_mesh bar;

static uint16_t col_of(const char *hex)
{
	unsigned v = (unsigned)strtoul(hex + (hex[0] == '#'), NULL, 16);

	return RGB((v >> 16) & 255, (v >> 8) & 255, v & 255);
}

static int model_load(void)
{
	char path[600];
	const struct x7_mesh *m;
	int i, k;

	if (model || model_bad)
		return model ? 0 : -1;
	path_of(path, sizeof(path), cl->model);
	model = x7m_load(path);
	if (!model || model->type != X7M_SEGMENTS || model->cfg.seg.axis) {
		x7m_free(model);
		model = NULL;
		model_bad = 1;
		return -1;
	}
	for (i = 0; i < NP; i++) {
		cat_of_model[i] = -1;
		cat_col[i] = col_of("#404450");
		for (k = 0; k < model->cfg.seg.ncat; k++)
			if (!strcmp(model->cfg.seg.cat[k].id, cl->parts[i].slot)) {
				cat_of_model[i] = k;
				cat_col[i] = model->cfg.seg.cat[k].color;
			}
	}
	/* a part with another category's colour (the palette's): its slot
	 * is drawn in that colour (this copy of the model is the page's) */
	for (i = 0; i < NP; i++) {
		if (!cl->parts[i].color || cat_of_model[i] < 0)
			continue;
		for (k = 0; k < model->cfg.seg.ncat; k++)
			if (!strcmp(model->cfg.seg.cat[k].id, cl->parts[i].color))
				cat_col[i] = model->cfg.seg.cat[k].color;
	}
	for (i = 0; i < NP; i++)
		if (cl->parts[i].color && cat_of_model[i] >= 0)
			model->cfg.seg.cat[cat_of_model[i]].color = cat_col[i];
	/* one stretch's triangles, and its end ring */
	m = &model->mesh;
	{
		float lo = 1e30f, hi = -1e30f;

		/* (shelf_setup()'s cx: the middle of the points it frames) */
		for (i = 0; i < m->nverts; i++) {
			lo = fminf(lo, m->v[i].p[0]);
			hi = fmaxf(hi, m->v[i].p[0]);
		}
		bar_mid = (lo + hi) / 2;
	}
	nseg = 0;
	nring = 0;
	for (i = 0; i < m->ntris; i++) {
		const struct x7_tri *t = &m->t[i];
		uint16_t idx[3] = { t->a, t->b, t->c };

		if (t->group != model->cfg.seg.segment)
			continue;
		nseg++;
		for (k = 0; k < 3; k++) {
			const float *p = m->v[idx[k]].p;
			int r;

			if (fabsf(p[0] - model->cfg.seg.from) > 1e-4f)
				continue;
			for (r = 0; r < nring; r++)
				if (fabsf(ring[r][0] - p[1]) < 1e-4f &&
				    fabsf(ring[r][1] - p[2]) < 1e-4f)
					break;
			if (r == nring && nring < 64) {
				ring[nring][0] = p[1];
				ring[nring][1] = p[2];
				nring++;
			}
		}
	}
	ring_c[0] = ring_c[1] = 0;
	for (i = 0; i < nring; i++) {
		ring_c[0] += ring[i][0] / (float)nring;
		ring_c[1] += ring[i][1] / (float)nring;
	}
	/* round the centre: the fan's triangles in order */
	for (i = 1; i < nring; i++)
		for (k = i; k > 0; k--) {
			float a = atan2f(ring[k - 1][0] - ring_c[0],
					 ring[k - 1][1] - ring_c[1]);
			float b = atan2f(ring[k][0] - ring_c[0],
					 ring[k][1] - ring_c[1]);
			float t0, t1;

			if (b >= a)
				break;
			t0 = ring[k][0];
			t1 = ring[k][1];
			ring[k][0] = ring[k - 1][0];
			ring[k][1] = ring[k - 1][1];
			ring[k - 1][0] = t0;
			ring[k - 1][1] = t1;
		}
	bar_vcap = model->ov_cap + 8 * 65;
	bar_tcap = model->ot_cap + 8 * 64;
	bar_v = u_alloc((size_t)bar_vcap * sizeof(*bar_v));
	bar_t = u_alloc((size_t)bar_tcap * sizeof(*bar_t));
	if (!bar_v || !bar_t) {
		u_free(bar_v);
		u_free(bar_t);
		bar_v = NULL;
		bar_t = NULL;
		x7m_free(model);
		model = NULL;
		return -1;	/* tried again next time */
	}
	return 0;
}

/* each part's share of the bar for the page's numbers (the model's
 * preview shares while it has none), and the shares the bar has now */
static float bar_target[USAGE_MAX], bar_shape_of[USAGE_MAX];
static int bar_have_target, bar_shaped = -1;

static void bar_shape(const float share[USAGE_MAX], int have);
static void grow_change(const float was[USAGE_MAX]);

/* the bar for the page's numbers (bar_target); the shape itself is made
 * by bar_shape(), for these shares or for those of a growth on its way */
static void bar_segments(void)
{
	float was[USAGE_MAX];
	int i, had = bar_have_target;

	if (bar_seq == N.seq)
		return;
	bar_seq = N.seq;
	memcpy(was, bar_target, sizeof(was));
	bar_have_target = 0;
	for (i = 0; i < NP; i++) {
		bar_target[i] = 0;
		if (i < FREE_P && cat_of_model[i] >= 0 && N.total) {
			/* (the page's stretch: Storage's System holds what
			 * no category explains, its used being statvfs's) */
			uint64_t b = N.bar[i];

			bar_target[i] = (float)((double)b / (double)N.total);
			bar_have_target = 1;
		}
	}
	bar_shaped = -1;	/* made again for the new numbers */
	if (had && bar_have_target && memcmp(was, bar_target, sizeof(was)))
		grow_change(was);
}

/* the bar's triangles for these shares (have 0: the model's preview);
 * nothing when they are the ones it has */
static void bar_shape(const float share[USAGE_MAX], int have)
{
	struct x7m_share sh[USAGE_MAX];
	int n = 0, i, k;

	if (bar_shaped == have &&
	    !memcmp(bar_shape_of, share, sizeof(bar_shape_of)))
		return;
	memcpy(bar_shape_of, share, sizeof(bar_shape_of));
	bar_shaped = have;
	for (i = 0; i < FREE_P && have; i++)
		if (cat_of_model[i] >= 0 && share[i] > 0) {
			sh[n].category = cat_of_model[i];
			sh[n].share = share[i];
			n++;
		}
	/* a growth's first frame, nothing grown yet: the first stretch at
	 * the model's least width (x7m_segments() makes every stretch at
	 * least that), never a bar of no stretch, which has no start cap */
	if (have && !n) {
		int best = -1;

		for (i = 0; i < FREE_P; i++)
			if (cat_of_model[i] >= 0 && bar_target[i] > 0 &&
			    (best < 0 || cat_of_model[i] < cat_of_model[best]))
				best = i;
		sh[0].category = cat_of_model[best >= 0 ? best : 0] >= 0 ?
				 cat_of_model[best >= 0 ? best : 0] : 0;
		sh[0].share = 1e-6f;
		n = 1;
	}
	if (x7m_segments(model, have ? sh : NULL, have ? n : 0, &seg_out)) {
		seg_out.ntris = 0;
		seg_out.nverts = 0;
	}
	/* the stretches are made in the model's category order, one per
	 * category with a share; ours is the same order */
	nslot = 0;
	first_cat = last_cat = -1;
	for (k = 0; k < model->cfg.seg.ncat; k++) {
		int c = -1;
		float sv = -1;

		for (i = 0; i < FREE_P; i++)
			if (cat_of_model[i] == k)
				c = i;
		for (i = 0; i < n; i++)
			if (sh[i].category == k)
				sv = sh[i].share;
		if (!have)
			sv = model->cfg.seg.cat[k].preview;
		if (!(sv > 0) || c < 0)
			continue;
		slot_cat[nslot++] = c;
		if (first_cat < 0)
			first_cat = c;
		last_cat = c;
	}
	for (i = 0; i < NP; i++)
		span[i][0] = span[i][1] = 0;
	for (k = 0; k < nslot; k++) {
		float a = 1e30f, b = -1e30f;

		for (i = k * nseg; i < (k + 1) * nseg && i < seg_out.ntris;
		     i++) {
			const struct x7_tri *t = &seg_out.t[i];
			uint16_t idx[3] = { t->a, t->b, t->c };
			int j;

			for (j = 0; j < 3; j++) {
				float x = seg_out.v[idx[j]].p[0];

				a = fminf(a, x);
				b = fmaxf(b, x);
			}
		}
		span[slot_cat[k]][0] = a;
		span[slot_cat[k]][1] = b;
	}
	free_end = last_cat >= 0 &&
		   span[last_cat][1] < model->cfg.seg.to - 1e-3f;
	free_col = RGB(0x31, 0x34, 0x39);
	free_flags = 0;
	for (i = 0; i < seg_out.ntris; i++) {
		const struct x7_tri *t = &seg_out.t[i];
		int j;

		for (j = 0; j < model->cfg.seg.nfree; j++)
			if (t->group == model->cfg.seg.free_group[j]) {
				free_col = t->color;
				free_flags = t->flags;
				i = seg_out.ntris;
				break;
			}
	}
}

/* a flat cap at x over the ring, facing +x (dir 1) or -x, moved by off */
static void add_cap(float x, int dir, float off, uint16_t col, uint8_t fl)
{
	float U = (model->cfg.seg.to - model->cfg.seg.from) / 12.0f;
	float dy = off * DRAWER_DY * U, dz = off * DRAWER_DZ * U;
	int base = bar.nverts, i;

	if (nring < 3 || bar.nverts + nring + 1 > bar_vcap ||
	    bar.ntris + nring > bar_tcap)
		return;
	bar_v[base].p[0] = x;
	bar_v[base].p[1] = ring_c[0] + dy;
	bar_v[base].p[2] = ring_c[1] + dz;
	bar_v[base].part = 0xFF;
	for (i = 0; i < nring; i++) {
		bar_v[base + 1 + i].p[0] = x;
		bar_v[base + 1 + i].p[1] = ring[i][0] + dy;
		bar_v[base + 1 + i].p[2] = ring[i][1] + dz;
		bar_v[base + 1 + i].part = 0xFF;
	}
	for (i = 0; i < nring; i++) {
		struct x7_tri *t = &bar_t[bar.ntris++];
		int ia = base + 1 + i, ib = base + 1 + (i + 1) % nring;
		/* the normal's x: (a - c) x (b - c) */
		float ay = ring[i][0] - ring_c[0], az = ring[i][1] - ring_c[1];
		float by = ring[(i + 1) % nring][0] - ring_c[0];
		float bz = ring[(i + 1) % nring][1] - ring_c[1];
		float nx = ay * bz - az * by;

		memset(t, 0, sizeof(*t));
		t->a = (uint16_t)base;
		t->b = (uint16_t)(nx * (float)dir > 0 ? ia : ib);
		t->c = (uint16_t)(nx * (float)dir > 0 ? ib : ia);
		t->color = col;
		t->flags = fl;
	}
	bar.nverts += nring + 1;
}

uint16_t usage_color(int part)
{
	return part >= 0 && part < USAGE_MAX ? cat_col[part] : 0;
}

/* a category's colour square, s px; Free's as the bar draws it: on the
 * light page a light grey, ringed so it still shows on the light shelf */
void usage_swatch(int x, int y, int s, int c)
{
	/* rtl: placed - x is the caller's, mirrored there (on the screen
	 * or inside the legend's canvas) */
	if (c != FREE_P) {
		gfx_round_rect(x, y, s, s, 3, cat_col[c]);
	} else if (theme_is_dark()) {
		gfx_round_rect(x, y, s, s, 3, RGB(0x8C, 0x90, 0x9C));
	} else {
		gfx_round_rect(x, y, s, s, 3, RGB(0x9A, 0x9E, 0xA8));
		gfx_round_rect(x + 1, y + 1, s - 2, s - 2, 2, LIGHT_FREE);
	}
}

static int is_free_group(int group)
{
	int j;

	for (j = 0; j < model->cfg.seg.nfree; j++)
		if (group == model->cfg.seg.free_group[j])
			return 1;
	return 0;
}

/* The light page's bar: on a card mostly free, the model's near-black
 * Free was a heavy block on the light page; there it is a light grey,
 * still apart from System's. And the faces turned from the light are
 * less dark: each triangle's colour is lifted by what r3d's own shading
 * (r3d_draw(): k = 0.42 + 0.58 d1 + 0.18 d2) will take off it, by
 * LIGHT_SIDE of the way back to full light. The dark page keeps both. */
static void bar_light(void)
{
	const float L[3] = { -0.45f, 0.80f, 0.55f }, F[3] = { 0.6f, 0.2f, -0.4f };
	float ln[3], fn[3], l1 = 0, l2 = 0;
	int i, k;

	for (k = 0; k < 3; k++) {
		l1 += L[k] * L[k];
		l2 += F[k] * F[k];
	}
	for (k = 0; k < 3; k++) {
		ln[k] = L[k] / sqrtf(l1);
		fn[k] = F[k] / sqrtf(l2);
	}
	for (i = 0; i < bar.ntris; i++) {
		struct x7_tri *t = &bar_t[i];
		const float *a = bar_v[t->a].p, *b = bar_v[t->b].p,
			    *c = bar_v[t->c].p;
		float e1[3], e2[3], n[3], len, d1, d2, kk, lift;
		int r, g, bl;

		if (is_free_group(t->group))
			t->color = LIGHT_FREE;
		if (t->flags & (X7_TRI_GLOW | X7_TRI_GLASS | X7_TRI_IMAGE))
			continue;
		for (k = 0; k < 3; k++) {
			e1[k] = b[k] - a[k];
			e2[k] = c[k] - a[k];
		}
		n[0] = e1[1] * e2[2] - e1[2] * e2[1];
		n[1] = e1[2] * e2[0] - e1[0] * e2[2];
		n[2] = e1[0] * e2[1] - e1[1] * e2[0];
		len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
		if (len <= 0)
			continue;
		d1 = (n[0] * ln[0] + n[1] * ln[1] + n[2] * ln[2]) / len;
		d2 = (n[0] * fn[0] + n[1] * fn[1] + n[2] * fn[2]) / len;
		kk = 0.42f + 0.58f * fmaxf(d1, 0) + 0.18f * fmaxf(d2, 0);
		if (kk >= 1)
			continue;
		lift = (1 - (1 - kk) * (1 - LIGHT_SIDE)) / kk;
		r = (int)(((t->color >> 11) & 31) * lift + 0.5f);
		g = (int)(((t->color >> 5) & 63) * lift + 0.5f);
		bl = (int)((t->color & 31) * lift + 0.5f);
		t->color = (uint16_t)((r > 31 ? 31 : r) << 11 |
				      (g > 63 ? 63 : g) << 5 |
				      (bl > 31 ? 31 : bl));
	}
}

/* the bar with each category's drawer out by off[c] (0 in .. 1 out) */
static void bar_build(const float off[USAGE_MAX])
{
	float U = (model->cfg.seg.to - model->cfg.seg.from) / 12.0f;
	int i, k, c;

	bar.nverts = 0;
	bar.ntris = 0;
	bar.v = bar_v;
	bar.t = bar_t;
	bar.aspect = seg_out.aspect;
	bar.fallback = seg_out.fallback;
	if (seg_out.nverts > bar_vcap || seg_out.ntris > bar_tcap)
		return;
	memcpy(bar_v, seg_out.v, (size_t)seg_out.nverts * sizeof(*bar_v));
	memcpy(bar_t, seg_out.t, (size_t)seg_out.ntris * sizeof(*bar_t));
	bar.nverts = seg_out.nverts;
	bar.ntris = seg_out.ntris;
	for (i = 0; i < seg_out.ntris; i++) {
		struct x7_tri *t = &bar_t[i];
		uint16_t idx[3] = { t->a, t->b, t->c };

		c = -1;
		if (i < nslot * nseg)
			c = slot_cat[i / nseg];
		else if (t->group == model->cfg.seg.start_cap)
			c = first_cat;
		else if (t->group == model->cfg.seg.end_cap)
			c = last_cat;
		if (c < 0 || off[c] <= 0)
			continue;
		/* the triangles are independent: their vertices are theirs */
		for (k = 0; k < 3; k++) {
			bar_v[idx[k]].p[1] = seg_out.v[idx[k]].p[1] +
					     off[c] * DRAWER_DY * U;
			bar_v[idx[k]].p[2] = seg_out.v[idx[k]].p[2] +
					     off[c] * DRAWER_DZ * U;
		}
	}
	/* the ends a drawer leaves open, and the ends of its neighbours */
	for (k = 0; k < nslot; k++) {
		c = slot_cat[k];
		if (off[c] <= 0)
			continue;
		if (c != first_cat) {
			int nb = slot_cat[k - 1];

			add_cap(span[c][0], -1, off[c], cat_col[c], 0);
			add_cap(span[c][0], 1, off[nb], cat_col[nb], 0);
		}
		if (c != last_cat) {
			int nb = slot_cat[k + 1];

			add_cap(span[c][1], 1, off[c], cat_col[c], 0);
			add_cap(span[c][1], -1, off[nb], cat_col[nb], 0);
		} else if (free_end) {
			add_cap(span[c][1], -1, 0, theme_is_dark() ? free_col :
				LIGHT_FREE, free_flags);
		}
	}
	/* right to left the stretches run from the right: the geometry
	 * mirrored about the model's middle (each triangle turned round so
	 * it still faces out), before the light pass, which lights the faces
	 * as they now stand */
	if (rtl_on()) {
		for (i = 0; i < bar.nverts; i++)
			bar_v[i].p[0] = 2 * bar_mid - bar_v[i].p[0];
		for (i = 0; i < bar.ntris; i++) {
			uint16_t b = bar_t[i].b;

			bar_t[i].b = bar_t[i].c;
			bar_t[i].c = b;
		}
	}
	if (!theme_is_dark())
		bar_light();
	for (k = 0; k < 3; k++) {
		bar.bmin[k] = 1e30f;
		bar.bmax[k] = -1e30f;
	}
	for (i = 0; i < bar.nverts; i++)
		for (k = 0; k < 3; k++) {
			bar.bmin[k] = fminf(bar.bmin[k], bar_v[i].p[k]);
			bar.bmax[k] = fmaxf(bar.bmax[k], bar_v[i].p[k]);
		}
}

/* ------------------------------------------------------------ the page */

static struct shelf msh;		/* the page's shelf */
static struct shelf_canvas legend;
static int pick, was_pick = -1;
static float drawer_t = 1;		/* the slide, 0..1 */
static int scene_key = -1;		/* look and language it was set for */
static int scene_seq = -1, scene_pick = -1;
static int leg_ns = 20, leg_ss = 16;	/* the legend's text sizes */
static int leg_h, leg_row_h, leg_line1, leg_line2;
static char leg_size[USAGE_MAX][24];
static int leg_rect[USAGE_MAX][4];		/* each label's pill, on the canvas */

/* the shelf's look on a page of colour bg; the legend gap 0: the
 * shelf's own */
static const struct shelf_look *look_for(uint16_t bg, float gap)
{
	static struct shelf_look l;

	l = *shelf_look_theme(bg, gap);
	/* on the light page the long bar's shadow is a dark band under it:
	 * softer there (the dark page keeps its own) */
	if (!theme_is_dark())
		l.shadow = LIGHT_SHADOW;
	return &l;
}

/* the pictures hold the palette's colours (the legend's pick in the
 * accent) and the language's words */
int usage_look_key(void)
{
	return theme_key() * 64 + i18n_current();
}

/* the legend's labels: rows of five (Storage's ten in two, Memory's five
 * in one) */
static int leg_cols(void)
{
	return NP < 5 ? NP : 5;
}

static int leg_rows(void)
{
	return (NP + 4) / 5;
}

/* the rows the legend's room takes: its own, or the page's least */
static int leg_room(void)
{
	return cl->legend_rows > leg_rows() ? cl->legend_rows : leg_rows();
}

/* the labels' first row from the room's top: in the middle of a room
 * larger than they need */
static int leg_y_off(void)
{
	return (leg_room() - leg_rows()) * (leg_row_h + 8) / 2;
}

/* the middle of the legend's nearest row, canvas units */
static float leg_front_mid(void)
{
	return (float)(5 + leg_y_off() + (leg_rows() - 1) * (leg_row_h + 8)) +
	       (float)leg_row_h / 2;
}

/* the legend's measures for its text sizes */
static void legend_measure(void)
{
	int ad = (leg_ss + 3) / 4;	/* the size line's descent */

	leg_line1 = gfx_text_ascent(leg_ns);
	leg_line2 = leg_line1 + 3 + gfx_text_ascent(leg_ss);
	leg_row_h = leg_line2 + ad;
	leg_h = leg_room() * leg_row_h + (leg_room() - 1) * 8 + 2 * 5;
}

struct legend_ctx {
	int cw;
	int colw[5], iw[USAGE_MAX];
	float space;
	char name[USAGE_MAX][48];
};

static void legend_draw(void *vctx)
{
	const struct legend_ctx *c = vctx;
	uint16_t name_ink = theme_is_dark() ? RGB(0xE4, 0xE6, 0xEE) :
					      RGB(40, 44, 56);
	uint16_t size_ink = theme_is_dark() ? RGB(0x9C, 0xA0, 0xAE) :
					      RGB(108, 114, 130);
	int n;

	/* the canvas is laid on the shelf centred on the model, which is
	 * centred on the screen: a layout mirrored inside it (rtl_*_in, the
	 * canvas 0..cw) is mirrored on the screen, the first label at the
	 * right, its swatch at its right */
	for (n = 0; n < NP; n++) {
		int r = n / 5, k = n % 5, x, y, j;
		float fx = 10;

		for (j = 0; j < k; j++)
			fx += (float)c->colw[j] + c->space;
		x = (int)lroundf(fx);
		y = 5 + leg_y_off() + r * (leg_row_h + 8);
		leg_rect[n][0] = rtl_x_in(x - 10, c->iw[n] + 20, 0, c->cw);
		leg_rect[n][1] = y - 6;
		leg_rect[n][2] = c->iw[n] + 20;
		leg_rect[n][3] = leg_row_h + 10;
		if (n == pick) {
			gfx_round_rect(rtl_x_in(x - 8, c->iw[n] + 16, 0, c->cw),
				       y - 4, c->iw[n] + 16, leg_row_h + 6, 9,
				       C_SEL);
		}
		usage_swatch(rtl_x_in(x, 11, 0, c->cw),
			     y + leg_line1 - gfx_text_ascent(leg_ns) + 3, 11, n);
		rtl_text_start_in(x + 17, 0, c->cw,
				  y + leg_line1 - gfx_text_ascent(leg_ns),
				  leg_ns, n == pick ? C_ACCENT : name_ink,
				  c->name[n]);
		rtl_text_start_in(x + 17, 0, c->cw,
				  y + leg_line2 - gfx_text_ascent(leg_ss),
				  leg_ss, size_ink, leg_size[n]);
	}
}

/* lay the columns out for the canvas width; 0 when they fit */
static int legend_layout(struct legend_ctx *c, int fit_names)
{
	int n, k, r, sum = 0, cols = leg_cols();

	for (n = 0; n < NP; n++) {
		const char *nm = T(cl->parts[n].name);

		if (fit_names)
			gfx_text_fit(c->name[n], sizeof(c->name[n]), leg_ns,
				     (c->cw - 20 - (cols - 1) * 8) / cols - 17,
				     nm);
		else
			snprintf(c->name[n], sizeof(c->name[n]), "%s", nm);
		c->iw[n] = 17 + (gfx_text_width(leg_ns, c->name[n]) >
				 gfx_text_width(leg_ss, leg_size[n]) ?
				 gfx_text_width(leg_ns, c->name[n]) :
				 gfx_text_width(leg_ss, leg_size[n]));
	}
	/* a column as wide as its widest label */
	for (k = 0; k < cols; k++) {
		c->colw[k] = 0;
		for (r = 0; r * 5 + k < NP; r++)
			if (c->iw[r * 5 + k] > c->colw[k])
				c->colw[k] = c->iw[r * 5 + k];
		sum += c->colw[k];
	}
	c->space = cols > 1 ? (float)(c->cw - 20 - sum) / (cols - 1) : 0;
	return c->space < 12 ? -1 : 0;
}

/* the scene's geometry for the look and the language (the legend's text
 * sizes decide how deep the shelf is) */
static int scene_setup(void)
{
	float *pts;
	int n = model->mesh.nverts, i, cw, tries;

	if (scene_key == usage_look_key() && msh.pic[0])
		return 0;
	pts = u_alloc((size_t)n * 3 * sizeof(float));
	if (!pts)
		return -1;
	for (i = 0; i < n; i++) {
		pts[3 * i] = model->mesh.v[i].p[0];
		pts[3 * i + 1] = model->mesh.v[i].p[1];
		pts[3 * i + 2] = model->mesh.v[i].p[2];
	}
	/* the names at 20 and the sizes at 16; a language whose names do
	 * not fit takes 16 and 15 (never smaller: 12 could not be read on
	 * the console) */
	for (tries = 0; tries < 2; tries++) {
		struct legend_ctx c;

		leg_ns = tries ? 16 : 20;
		leg_ss = tries ? 15 : 16;
		legend_measure();
		cw = shelf_setup(&msh, pts, n, 30, 0.56f, 0, SCENE_Y, 320,
				 leg_h, leg_front_mid(),
				 /* the owner's frame: the legend a little
				  * further from the bar, the shelf deeper */
				 look_for(cl->bg(), LEGEND_GAP));
		if (cw <= 0)
			break;
		memset(&c, 0, sizeof(c));
		c.cw = cw;
		for (i = 0; i < NP; i++)
			/* the widest a size gets, in the language */
			u_size(leg_size[i], sizeof(leg_size[i]), cl->widest);
		if (!legend_layout(&c, 0))
			break;
	}
	u_free(pts);
	if (cw <= 0)
		return -1;
	legend.w = cw;
	scene_key = usage_look_key();
	scene_seq = scene_pick = -1;
	return 0;
}

/* the bar with the drawers where the slide has them */
static void bar_now(void)
{
	float off[USAGE_MAX] = { 0 };
	float e = ease_fosi(drawer_t);

	if (pick != FREE_P)
		off[pick] = e;
	if (was_pick >= 0 && was_pick != pick && was_pick != FREE_P)
		off[was_pick] = 1 - e;
	bar_build(off);
}

/* the shelf's picture and legend for the numbers and the pick */
static void scene_build(void)
{
	struct legend_ctx c;
	float off[USAGE_MAX] = { 0 };
	const struct x7_mesh *m = &bar;
	int i, cw = legend.w, redo[2][4], nredo = 0;

	if (scene_seq == N.seq && scene_pick == pick && msh.pic[0])
		return;
	/* only the pick moved: the legend changes in its two pills */
	if (scene_seq == N.seq && scene_pick >= 0 && msh.pic[0]) {
		memcpy(redo[0], leg_rect[scene_pick], sizeof(redo[0]));
		memcpy(redo[1], leg_rect[pick], sizeof(redo[1]));
		nredo = 2;
	}
	for (i = 0; i < NP; i++) {
		if (!N.known && i != FREE_P)
			snprintf(leg_size[i], sizeof(leg_size[i]), "%s", "...");
		else
			u_size(leg_size[i], sizeof(leg_size[i]), N.label[i]);
	}
	memset(&c, 0, sizeof(c));
	c.cw = cw;
	if (legend_layout(&c, 0))
		legend_layout(&c, 1);
	shelf_canvas_free(&legend);
	shelf_canvas_make(&legend, cw, leg_h, legend_draw, &c);
	legend.front_mid = leg_front_mid();
	/* the shadows of the bar at rest, the picked drawer out */
	if (pick != FREE_P)
		off[pick] = 1;
	bar_build(off);
	{
#ifdef X7_HEADLESS
		long t0 = cpu_us();
#endif
		if (shelf_build(&msh, &m, 1, &legend, nredo ? redo : NULL,
				nredo) == 0) {
			scene_seq = N.seq;
			scene_pick = pick;
		}
#ifdef X7_HEADLESS
		ULOG("build bar %ld us\n",
			cpu_us() - t0);
#endif
	}
}

void usage_crumb_info(const char *s)
{
	/* the breadcrumb's own size and top (nav.c), at its end */
	rtl_text_end(630, 48, 15, C_INK2, s);
}

/* ------------------------------------------------------- the front */

/* the shelf's front as the owner's Storage frame has it: the figure at
 * the right (right-aligned at 633, from y 330), the picked part at the
 * left (below). The frame's text tops are the tops gfx_text() takes. */
int usage_figure(uint64_t used, const char *caption, char *log, size_t ln)
{
	char num[24], unit_s[96], buf[160];
	const char *unit;
	int nw, uw, base, cap_l;

	/* "37.6" at 75 px and "GB used" at 25 px on one baseline */
	sysinfo_size_split(num, sizeof(num), &unit, (unsigned long long)used);
	nw = gfx_text_width(75, num);
	snprintf(buf, sizeof(buf), T("%s used"), unit);
	gfx_text_fit(unit_s, sizeof(unit_s), 25, 633 - 200 - nw, buf);
	uw = gfx_text_width(25, unit_s);
	base = 330 + gfx_text_ascent(75);
	/* right to left the group is at the left, mirrored as a whole: the
	 * number at its right, read first, the unit after it (each piece
	 * reads by itself: the bidi engine keeps the digits in order) */
	rtl_text_start(633 - uw - nw, 330, 75, C_INK, num);
	rtl_text_start(633 - uw, base - gfx_text_ascent(25), 25, C_INK, unit_s);
	rtl_text_end(633, 408, 16, usage_ink2(), caption);
	cap_l = 633 - gfx_text_width(16, caption);
	if (log)
		/* i18n: no */	/* the test build's log line, not text */
		snprintf(log, ln, "%s%s | %s", num, unit_s, caption);
	return 633 - uw - nw < cap_l ? 633 - uw - nw : cap_l;
}

/* The picked category under the bar, at the left: its swatch and name at
 * 24 px, its lines at 20 (the owner's sizes, to be read on the 3.5"
 * screen), never into the figure at the right (right_l: the leftmost x
 * of what is drawn there). Each block sits on the figure's lines: the
 * name's capitals level with the figure's digits, then the lines right
 * under it as one block, each line's capitals FRONT_LEAD below the
 * baseline above (the block may end above the figure's baseline: the
 * name and its lines read together). A fourth line (space no category
 * explains) follows the same way at 16 px, below the others in rank; even
 * then the block ends above the hint row. A language whose name does not fit
 * takes 20 for it; whose lines do not, 16 for them all (one size, not a
 * mix); only then is a text cut with "...". The CJK and Arabic tables
 * have their UI glyphs at 24 and 20 too: no language falls back. */
#define FRONT_NAME	24
#define FRONT_LINE	20
#define FRONT_SMALL	16
#define FRONT_GAP	20	/* to the figure */
#define FRONT_LEAD	8	/* a baseline to the capitals under it */

/* Roboto's capitals: 0.711 of the size (17 px at 24, 14 at 20, 11 at
 * 16) */
static int cap_h(int size)
{
	return (size * 711 + 500) / 1000;
}

void usage_front_left(const char *l2, const char *l3, const char *l4,
		      int right_l)
{
	const char *lines[3];
	char buf[160];
	uint16_t ink2 = usage_ink2();
	int w = right_l - FRONT_GAP - 10, ns = FRONT_NAME, ls = FRONT_LINE;
	int n = 0, i, cut = 0, nb, b[3];
	int fig_b = 330 + gfx_text_ascent(75);
	const char *name = T(cl->parts[pick].name);

	if (l2[0])
		lines[n++] = l2;
	if (l3[0])
		lines[n++] = l3;
	if (l4[0] && n < 2) {
		lines[n++] = l4;	/* a free row: its slot, its size */
		l4 = "";
	} else if (l4[0] && gfx_text_width(FRONT_SMALL, l4) > w) {
		cut |= 4;
	}
	/* the name beside its swatch (18 + 8): 24, else 20 */
	if (gfx_text_width(ns, name) > w - 26)
		ns = FRONT_LINE;
	for (i = 0; i < n; i++)
		if (gfx_text_width(ls, lines[i]) > w)
			ls = FRONT_SMALL;
	/* each line's capitals FRONT_LEAD under the baseline above it */
	nb = fig_b - 35;
	b[0] = nb + FRONT_LEAD + cap_h(ls);
	b[1] = b[0] + FRONT_LEAD + cap_h(ls);
	b[2] = b[1] + FRONT_LEAD + cap_h(FRONT_SMALL);
	/* (right to left the block is at the right, the swatch at its
	 * start: the design's x through mirror.h) */
	usage_swatch(rtl_x(10, 18), nb - 18, 18, pick);
	if (gfx_text_width(ns, name) > w - 26)
		cut |= 1;
	gfx_text_fit(buf, sizeof(buf), ns, w - 26, name);
	rtl_text_start(36, nb - gfx_text_ascent(ns), ns, C_INK, buf);
	for (i = 0; i < n; i++) {
		if (gfx_text_width(ls, lines[i]) > w)
			cut |= 2;
		gfx_text_fit(buf, sizeof(buf), ls, w, lines[i]);
		rtl_text_start(10, b[i] - gfx_text_ascent(ls), ls,
			       lines[i] == l2 || lines[i] == l3 ? ink2 : C_INK,
			       buf);
	}
	if (l4[0]) {
		gfx_text_fit(buf, sizeof(buf), FRONT_SMALL, w, l4);
		rtl_text_start(10, b[2] - gfx_text_ascent(FRONT_SMALL),
			       FRONT_SMALL, C_INK, buf);
	}
#ifdef X7_HEADLESS
	{
		/* the test build says the sizes it took and what it cut */
		static char last[200];
		char now[200];

		/* and where the block ends: its last baseline and the
		 * descent under it, against the hint row's band */
		int end = l4[0] ? b[2] + (FRONT_SMALL + 3) / 4 :
			  b[n - 1] + (ls + 3) / 4;

		snprintf(now, sizeof(now), "%s name=%d lines=%d width=%d "
			 "end=%d/%d cut=%s%s%s%s", cl->parts[pick].tag, ns, ls, w,
			 end, FOOT_Y, cut & 1 ? "name," : "",
			 cut & 2 ? "line," : "", cut & 4 ? "unseen," : "",
			 cut ? "" : "none");
		if (strcmp(now, last)) {
			snprintf(last, sizeof(last), "%s", now);
			ULOG("left %s\n", now);
		}
	}
#endif
}

/* ------------------------------------------------------- the bar's growth */

/* Opening, the bar fills like a stacked chart (the owner's HyperOS
 * reference, the same spec as the Battery page's fill): each stretch grows
 * from its left end to its size, left to right, the next starting a
 * stagger later (right to left the same shares on the mirrored bar: each
 * from its right end, leftwards, the first at the right), along LinearOutSlowIn (ease_losi(): the decelerating
 * curve a list opening uses); Free is what is left at the right, as it
 * always is. A stretch grows over GROW_SEG_MS; the stagger is 40-60 ms,
 * as much as lets the last end by GROW_END_MS (with many stretches it
 * stays 40 and each growth is shorter instead). It starts once the page
 * has slid in; a return from a category's page does not play it again.
 * New numbers on the open page (a scan, a delete) move the stretches
 * that changed to their new sizes in GROW_CHANGE_MS. Reduce motion Mild
 * and Max: the bar as it ends, at once.
 *
 * The legend on the shelf and the text under the bar at the left appear
 * as the bar finishes (made once for the numbers, in the shelf's picture:
 * counting up would make them again every frame). The shelf's picture,
 * its shadows included, is the final one throughout: the bar keeps its
 * outline, only its stretches move. The frames in between paint the
 * bar's rows alone (frame.c's box layer, usage_bar_take()). */
#define GROW_SEG_MS		600.0f
#define GROW_END_MS		760.0f
#define GROW_STAGGER_MIN	40.0f
#define GROW_STAGGER_MAX	60.0f
#define GROW_CHANGE_MS		250.0f
enum { GROW_NONE, GROW_ARMED, GROW_OPEN, GROW_CHANGE };
static int grow_state;
static float grow_ms;
static float grow_from[USAGE_MAX];		/* GROW_CHANGE: the shares it left */
static float grow_shown[USAGE_MAX];		/* the bar's shares now */
static float grow_seg, grow_stagger;
static int grow_rank[USAGE_MAX];		/* a stretch's place from the left */
static int grow_dirty;			/* the bar moved: its rows again */
static int grow_ly0 = 240, grow_ly1;	/* the bar's lo rows last painted */
static int grow_rp0, grow_rp1;		/* and the box's: those and these */

/* the bar grows as the page opens (or waits to): the legend and the
 * text wait. (New numbers' move keeps them: they are the new ones) */
static int grow_on(void)
{
	return grow_state == GROW_ARMED || grow_state == GROW_OPEN;
}

/* the stagger and a stretch's time for the stretches the bar has */
static void grow_plan(void)
{
	int i, n = 0;

	for (i = 0; i < NP; i++) {
		grow_rank[i] = -1;
		if (i < FREE_P && bar_target[i] > 0 && cat_of_model[i] >= 0)
			n++;
	}
	/* the model's order is the bar's, left to right */
	for (i = 0; i < FREE_P; i++) {
		int j, r = 0;

		if (!(bar_target[i] > 0) || cat_of_model[i] < 0)
			continue;
		for (j = 0; j < FREE_P; j++)
			r += bar_target[j] > 0 && cat_of_model[j] >= 0 &&
			     cat_of_model[j] < cat_of_model[i];
		grow_rank[i] = r;
	}
	grow_stagger = n > 1 ? (GROW_END_MS - GROW_SEG_MS) / (float)(n - 1) :
		       0;
	if (n > 1 && grow_stagger < GROW_STAGGER_MIN)
		grow_stagger = GROW_STAGGER_MIN;
	if (grow_stagger > GROW_STAGGER_MAX)
		grow_stagger = GROW_STAGGER_MAX;
	grow_seg = GROW_END_MS - (float)(n > 1 ? n - 1 : 0) * grow_stagger;
	if (grow_seg > GROW_SEG_MS)
		grow_seg = GROW_SEG_MS;
#ifdef X7_HEADLESS
	{
		/* the test build says the plan: each stretch's place from
		 * the left and its size */
		char buf[300];
		int o = 0;

		for (i = 0; i < FREE_P; i++)
			if (grow_rank[i] >= 0)
				o += snprintf(buf + o, sizeof(buf) - (size_t)o,
					      " %s:%d:%.5f", cl->parts[i].tag,
					      grow_rank[i], bar_target[i]);
		ULOG("grow plan n=%d stagger=%.1f "
			"seg=%.1f end=%.1f%s\n", n, grow_stagger, grow_seg,
			(float)(n > 1 ? n - 1 : 0) * grow_stagger + grow_seg,
			o ? buf : "");
	}
#endif
}

/* the shares at grow_ms; 1 when the move is over */
static int grow_shares(void)
{
	int i, done = 1;

	for (i = 0; i < NP; i++) {
		float e;

		if (grow_state == GROW_CHANGE) {
			e = ease_losi(grow_ms / GROW_CHANGE_MS);
			grow_shown[i] = grow_from[i] +
					(bar_target[i] - grow_from[i]) * e;
			done &= grow_ms >= GROW_CHANGE_MS;
			continue;
		}
		grow_shown[i] = 0;
		if (grow_rank[i] < 0)
			continue;
		e = (grow_ms - (float)grow_rank[i] * grow_stagger) / grow_seg;
		done &= e >= 1;
		/* started: there, at the model's least width at first */
		if (e >= 0)
			grow_shown[i] = fmaxf(bar_target[i] * ease_losi(e), 1e-6f);
	}
	return done;
}

/* the bar's shares for this frame: a growth's, or the numbers' */
static void grow_sync(void)
{
	if (grow_state == GROW_NONE) {
		bar_shape(bar_target, bar_have_target);
		return;
	}
	if (grow_state == GROW_ARMED)
		grow_plan();
	grow_shares();
	bar_shape(grow_shown, 1);
}

/* the growth is over: the bar as the numbers have it, the legend and
 * the text up (a whole frame) */
static void grow_end(void)
{
	if (grow_state == GROW_NONE)
		return;
	/* an opening's end shows the legend and the text: a whole frame;
	 * a change's last box is its end */
	if (grow_state != GROW_CHANGE)
		ui_seq++;
	else
		grow_dirty = 1;
	grow_state = GROW_NONE;
	memcpy(grow_shown, bar_target, sizeof(grow_shown));
	if (model) {
		bar_shape(bar_target, bar_have_target);
		bar_now();
	}
#ifdef X7_HEADLESS
	ULOG("grow done ms=%.0f\n", grow_ms);
#endif
}

/* the page opens: the growth waits for the slide's end (Reduce motion
 * Mild and Max: none) */
static void grow_arm(void)
{
	grow_state = motion_level() == MOTION_OFF ? GROW_ARMED : GROW_NONE;
	grow_ms = 0;
	grow_dirty = 0;
	grow_ly0 = 240;
	grow_ly1 = 0;
#ifdef X7_HEADLESS
	ULOG("grow %s\n",
		grow_state ? "armed" : "off (Reduce motion)");
#endif
}

static int grow_page_up;		/* the page is up and was drawn */

/* New numbers on the open page (a scan, a delete): the stretches move
 * from what the bar showed (was, or a move on its way) to them. Not while
 * it opens (that growth heads for the new numbers itself), nor before the
 * page is up, nor with Reduce motion. */
static void grow_change(const float was[USAGE_MAX])
{
	if (!grow_page_up || motion_level() != MOTION_OFF || grow_on())
		return;
	if (grow_state == GROW_CHANGE)
		memcpy(grow_from, grow_shown, sizeof(grow_from));
	else
		memcpy(grow_from, was, sizeof(grow_from));
	grow_state = GROW_CHANGE;
	grow_ms = 0;
	memcpy(grow_shown, grow_from, sizeof(grow_shown));
#ifdef X7_HEADLESS
	ULOG("grow change\n");
#endif
}

/* a frame of the growth, from the page's anim (the page is up, slid in) */
static void grow_step(double dt)
{
	if (!model)
		return;
	grow_page_up = 1;
	bar_segments();
	if (grow_state == GROW_NONE)
		return;
	/* a panel over the page: done at once */
	if (PANEL_UP) {
		grow_end();
		return;
	}
	if (grow_state == GROW_ARMED) {
		grow_plan();
		grow_state = GROW_OPEN;
		grow_ms = 0;
		if (!bar_have_target) {
			grow_end();	/* nothing read yet: nothing grows */
			return;
		}
	} else {
		grow_ms += (float)(dt * 1000.0);
	}
	if (grow_shares()) {
		grow_end();
		return;
	}
	bar_shape(grow_shown, 1);
	bar_now();
	grow_dirty = 1;
#ifdef X7_HEADLESS
	{
		char buf[200];
		int i, o = 0;

		for (i = 0; i < FREE_P; i++)
			o += snprintf(buf + o, sizeof(buf) - (size_t)o, " %s=%.5f",
				      cl->parts[i].tag, grow_shown[i]);
		ULOG("grow ms=%.0f%s\n", grow_ms, buf);
	}
#endif
}

/* frame.c's box layer: 1 when the bar moved this frame; its rows (hi),
 * this frame's and the last one's */
int usage_bar_take(int *y0, int *y1)
{
	struct r3d_item it;
	int r = cl && grow_dirty && msh.pic[0] && !PANEL_UP, a, b;

	grow_dirty = 0;
	if (!r) {
		*y0 = *y1 = 0;
		return 0;
	}
	shelf_item(&msh, &it, &bar);
	r3d_bbox(&it);
	a = it.bbox[1] - 1;
	b = it.bbox[3] + 1;
	a = a < msh.y0 ? msh.y0 : a;
	b = b > 240 ? 240 : b;
	grow_rp0 = a < grow_ly0 ? a : grow_ly0;
	grow_rp1 = b > grow_ly1 ? b : grow_ly1;
	grow_ly0 = a;
	grow_ly1 = b;
	*y0 = 2 * grow_rp0;
	*y1 = 2 * grow_rp1;
	return *y1 > *y0;
}

/* the box may be painted alone: it stays above the legend laid on the
 * shelf (which a whole frame lays over the doubled rows) */
int usage_bar_can_repaint(void)
{
	return grow_rp1 > grow_rp0 && (!msh.leg_col ||
				       2 * grow_rp1 <= msh.leg_y0);
}

void usage_bar_repaint(void)
{
	struct r3d_item it;
	int y0 = grow_rp0, y1 = grow_rp1;

	shelf_item(&msh, &it, &bar);
	shelf_draw_lo_at(&msh, &it, 1, 0, 0, 0, y0, y1, y0, y1, 1.0f);
	gfx_double_rows(y0, y1);
#ifdef X7_HEADLESS
	ULOG("bar box rows=%d..%d\n", 2 * y0, 2 * y1);
#endif
}

/* ------------------------------------------------------- the page's calls */

void usage_use(const struct usage_client *c)
{
	if (cl != c) {
		usage_release();
		pick = 0;
	}
	cl = c;
}

void usage_open(int first)
{
	if (first)
		grow_arm();
}

int usage_draw_scene(void)
{
	struct r3d_item it;

	if (!cl)
		return -1;
	numbers_now();
	if (model_load() || scene_setup())
		return -1;
	bar_segments();
	/* the shelf's picture, shadows and legend are the final bar's;
	 * then the bar as this frame has it (a growth on its way) */
	if (!(scene_seq == N.seq && scene_pick == pick && msh.pic[0]))
		bar_shape(bar_target, bar_have_target);
	scene_build();
	grow_sync();
	bar_now();
	shelf_item(&msh, &it, &bar);
	if (grow_on()) {
		/* the legend appears as the bar finishes */
		uint16_t *leg = msh.leg_col;

		msh.leg_col = NULL;
		shelf_draw(&msh, ease_fosi(drawer_t), &it, 1);
		msh.leg_col = leg;
	} else {
		shelf_draw(&msh, ease_fosi(drawer_t), &it, 1);
	}
	gfx_set_clip(0, 0, 640, 480);
	return 0;
}

int usage_anim(double dt)
{
	if (!cl)
		return 0;
	numbers_now();
	/* the bar's growth: its frames paint the bar's rows alone (frame.c's
	 * box layer), so they ask for no whole frame here */
	grow_step(dt);
	if (drawer_t < 1) {
		drawer_t += (float)(dt / DRAWER_S);
		if (drawer_t >= 1) {
			drawer_t = 1;
			was_pick = -1;
		}
		return 1;
	}
	return 0;
}

int usage_sliding(void)
{
	return drawer_t < 1;
}

void usage_pick_to(int c)
{
	if (c < 0 || c >= NP || c == pick)
		return;
	was_pick = pick;
	pick = c;
	drawer_t = 0;
#ifdef X7_HEADLESS
	ULOG("pick %s\n", cl->parts[pick].tag);
#endif
}

int usage_key(int k)
{
	if (!cl)
		return 0;
	/* Left and Right are the screen's (D1): right to left the first
	 * part is at the right, so Left goes on to the next */
	switch (rtl_key(k)) {
	case K_LEFT:
		usage_pick_to(pick - 1);
		return 1;
	case K_RIGHT:
		usage_pick_to(pick + 1);
		return 1;
	case K_UP:
		usage_pick_to(pick - 5);
		return 1;
	case K_DOWN:
		usage_pick_to(pick + 5);
		return 1;
	}
	return 0;
}

int usage_pick(void)
{
	return pick;
}

int usage_growing(void)
{
	return grow_on();
}

void usage_grow_end(void)
{
	if (cl)
		grow_end();
}

void usage_release(void)
{
	x7m_free(model);
	model = NULL;
	model_bad = 0;
	u_free(bar_v);
	u_free(bar_t);
	bar_v = NULL;
	bar_t = NULL;
	bar_seq = -1;
	/* (the next visit's numbers are no change: they grow afresh) */
	bar_shaped = -1;
	bar_have_target = 0;
	grow_state = GROW_NONE;
	grow_page_up = 0;
	grow_dirty = 0;
	shelf_free(&msh);
	shelf_canvas_free(&legend);
	scene_key = scene_seq = scene_pick = -1;
	drawer_t = 1;
	was_pick = -1;
}

/* ------------------------------------------------------------ the lists */

int usage_list_rows(void)
{
	return LR->rows;
}

int usage_list_row_h(void)
{
	return LR->row_h;
}

void usage_list_clamp(struct usage_list *l)
{
	if (l->sel >= l->n)
		l->sel = l->n - 1;
	if (l->sel < 0)
		l->sel = 0;
	lk_first_follow_g(LR, &l->first, l->sel, l->n);
}

/* Up/Down a row, L2/R2 a screen; 1 used */
int usage_list_key(struct usage_list *l, int k)
{
	if (k == K_UP)
		l->sel--;
	else if (k == K_DOWN)
		l->sel++;
	else if (k == K_L2)
		l->sel -= LR->rows;
	else if (k == K_R2)
		l->sel += LR->rows;
	else
		return 0;
	usage_list_clamp(l);
	return 1;
}

/* the 4 px track that says where the list is */
void usage_list_track(const struct usage_list *l, int x)
{
	lk_track_g(LR, (float)l->first, l->n, x);
}

/* one row: the title and a line under it, the size at the right with a
 * bar under it as long as it is next to the biggest. x0..x1 are the
 * design's: right to left the row mirrors itself (the text at the right,
 * the size and its bar at the left, the bar filling from the right) */
void usage_list_row(int x0, int x1, int y, int picked, const char *title,
		     const char *sub, uint64_t bytes, uint64_t big,
		     uint16_t col)
{
	char sz[32], buf[200];
	int sw, bw = 72, bx = x1 - LR->inset - bw, len;

	u_size(sz, sizeof(sz), bytes);
	sw = gfx_text_width(16, sz);
	lk_row_back_g(LR, x0, x1, y, picked);
	gfx_text_fit(buf, sizeof(buf), 16, x1 - x0 - 2 * LR->inset -
		     (sw > bw ? sw : bw) - 12, title);
	rtl_text_start(x0 + LR->inset, y + LR->name_y, 16,
		       picked ? C_ACCENT : C_INK, buf);
	/* the second line at 15, as the list views have it */
	gfx_text_fit(buf, sizeof(buf), 15, x1 - x0 - 2 * LR->inset - bw - 12,
		     sub);
	rtl_text_start(x0 + LR->inset, y + LR->sub_y, 15,
		       picked ? C_ACCENT : C_INK2, buf);
	rtl_text_end(x1 - LR->inset, y + LR->name_y, 16,
		     picked ? C_ACCENT : C_INK, sz);
	/* the size bar beside the second line (its fill mirrored as a box:
	 * from the bar's right end, right to left) */
	gfx_round_rect(rtl_x(bx, bw), y + LR->sub_y + 7, bw, 5, 2,
		       picked ? C_PANEL : C_SURFACE);
	len = big ? (int)((double)bw * (double)bytes / (double)big + 0.5) : 0;
	if (len < 4)
		len = 4;
	if (len > bw)
		len = bw;
	gfx_round_rect(rtl_x(bx, len), y + LR->sub_y + 7, len, 5, 2, col);
}

