// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * gfx - the 2D side: the composed 640x480 frame (hi), the 320x240 3D
 * buffers (lo, zb), clipping, rects, circles, text (Roboto, generated
 * header), the 2x blit and the CRT turn-off/on effect.
 *
 * Everything draws into gfx_hi, clipped to the clip rect (half open:
 * x0 <= x < x1, y0 <= y < y1). The clip starts at the whole screen.
 *
 * The big buffers are malloc'd (gfx_alloc/gfx_release) so that nearly all
 * of the memory can be given back before a game is launched: the
 * emulators need nearly all of the ~114 MiB.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "cjkfont.h"
#include "font_roboto.h"
#include "perf.h"
#include "textshape.h"

#define HI_N	(480 * 640)
#define LO_N	(240 * 320)

uint16_t (*gfx_hi)[640];			/* 640x480 RGB565 */
uint16_t (*gfx_lo)[320];			/* 320x240 RGB565 */
float (*gfx_zb)[320];				/* 320x240 depth, 1/distance */

static uint16_t *crt_copy;

int gfx_alloc(void)
{
	gfx_hi = malloc(480 * sizeof(*gfx_hi));
	gfx_lo = malloc(240 * sizeof(*gfx_lo));
	gfx_zb = malloc(240 * sizeof(*gfx_zb));
	crt_copy = malloc(HI_N * sizeof(*crt_copy));
	if (!gfx_hi || !gfx_lo || !gfx_zb || !crt_copy) {
		gfx_release();
		return -1;
	}
	return 0;
}

void gfx_release(void)
{
	free(gfx_hi);
	free(gfx_lo);
	free(gfx_zb);
	free(crt_copy);
	gfx_hi = NULL;		/* the two have different row types */
	gfx_lo = NULL;
	gfx_zb = NULL;
	crt_copy = NULL;
}

static int clip_x0, clip_y0, clip_x1, clip_y1;

/* ------------------------------------------------ the test's draw log */

#ifdef X7_HEADLESS
/* gfx.h: X7FE_DRAWLOG. A record: its kind (T text, P a paragraph's line
 * - bx/bw its paragraph's box -, I an icon, F a flipped icon, R a rect, C
 * a circle or ring, V a shape: a triangle or a stroke, its bounds), its
 * box, the clip it was drawn in, and its tag. */
#define DL_MAX	4096
static struct dl_rec {
	char kind;
	int x, y, w, h, bx, bw, cx0, cy0, cx1, cy1;
	char tag[72];
} dl[DL_MAX];
static int dl_n, dl_para_x = -1, dl_para_w;
/* gfx_text_turned()'s canvas is no place on the screen: nothing drawn
 * there is logged (the turned text is, once, in its box) */
static int dl_mute;

int gfx_drawlog_on(void)
{
	static int on = -1;

	if (on < 0) {
		const char *e = getenv("X7FE_DRAWLOG");

		on = e && e[0] == '1';
	}
	return on;
}

static void dl_add(char kind, int x, int y, int w, int h, const char *tag)
{
	struct dl_rec *r;

	if (!gfx_drawlog_on() || dl_mute || dl_n >= DL_MAX || w <= 0 || h <= 0)
		return;
	/* what the clip hides is not on the picture */
	if (x >= clip_x1 || x + w <= clip_x0 || y >= clip_y1 ||
	    y + h <= clip_y0)
		return;
	r = &dl[dl_n++];
	r->kind = kind;
	r->x = x;
	r->y = y;
	r->w = w;
	r->h = h;
	r->bx = dl_para_x;
	r->bw = dl_para_w;
	r->cx0 = clip_x0;
	r->cy0 = clip_y0;
	r->cx1 = clip_x1;
	r->cy1 = clip_y1;
	snprintf(r->tag, sizeof(r->tag), "%s", tag);
}

static void dl_color(char kind, int x, int y, int w, int h, uint16_t c)
{
	char t[16];

	if (!gfx_drawlog_on())
		return;
	snprintf(t, sizeof(t), "#%04x", c);
	dl_add(kind, x, y, w, h, t);
}

static void dl_points(const float *p, int n, uint16_t c)
{
	float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
	int i;

	if (!gfx_drawlog_on())
		return;
	for (i = 0; i < n; i++) {
		x0 = p[2 * i] < x0 ? p[2 * i] : x0;
		x1 = p[2 * i] > x1 ? p[2 * i] : x1;
		y0 = p[2 * i + 1] < y0 ? p[2 * i + 1] : y0;
		y1 = p[2 * i + 1] > y1 ? p[2 * i + 1] : y1;
	}
	dl_color('V', (int)floorf(x0), (int)floorf(y0),
		 (int)ceilf(x1) - (int)floorf(x0) + 1,
		 (int)ceilf(y1) - (int)floorf(y0) + 1, c);
}

void gfx_drawlog_icon(int id, int x, int y, int w, int h, int flipped)
{
	char t[16];

	snprintf(t, sizeof(t), "icon%d", id);
	dl_add(flipped ? 'F' : 'I', x, y, w, h, t);
}

/* one record a line: kind x y w h bx bw clipx0 clipy0 clipx1 clipy1 tag
 * (tab-separated; the tag last, its tabs and line breaks made spaces) */
void gfx_drawlog_write(const char *path)
{
	FILE *f;
	int i;
	char *p;

	if (!gfx_drawlog_on())
		return;
	f = fopen(path, "we");
	if (!f)
		return;
	for (i = 0; i < dl_n; i++) {
		for (p = dl[i].tag; *p; p++)
			if (*p == '\t' || *p == '\n')
				*p = ' ';
		fprintf(f, "%c\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n",
			dl[i].kind, dl[i].x, dl[i].y, dl[i].w, dl[i].h,
			dl[i].bx, dl[i].bw, dl[i].cx0, dl[i].cy0, dl[i].cx1,
			dl[i].cy1, dl[i].tag);
	}
	fclose(f);
}

/* a whole frame starts: the log of the one before goes */
static void dl_frame(int ly0, int ly1)
{
	if (ly0 <= 0 && ly1 >= 240)
		dl_n = 0;
}

void gfx_drawlog_frame(void)
{
	dl_n = 0;
}
#define DL_TEXT(x, top, w, size, s)	dl_add(dl_para_x >= 0 ? 'P' : 'T', \
					       (x), (top), (w), (size), (s))
#define DL_COLOR(k, x, y, w, h, c)	dl_color((k), (x), (y), (w), (h), (c))
#define DL_POINTS(p, n, c)		dl_points((p), (n), (c))
#define DL_FRAME(a, b)			dl_frame((a), (b))
#else
#define DL_TEXT(x, top, w, size, s)	((void)0)
#define DL_COLOR(k, x, y, w, h, c)	((void)0)
#define DL_POINTS(p, n, c)		((void)0)
#define DL_FRAME(a, b)			((void)0)
#endif

void gfx_set_clip(int x0, int y0, int x1, int y1)
{
	if (x0 < 0)
		x0 = 0;
	if (y0 < 0)
		y0 = 0;
	if (x1 > 640)
		x1 = 640;
	if (y1 > 480)
		y1 = 480;
	if (x1 < x0)
		x1 = x0;
	if (y1 < y0)
		y1 = y0;
	clip_x0 = x0;
	clip_y0 = y0;
	clip_x1 = x1;
	clip_y1 = y1;
}

void gfx_get_clip(int *x0, int *y0, int *x1, int *y1)
{
	*x0 = clip_x0;
	*y0 = clip_y0;
	*x1 = clip_x1;
	*y1 = clip_y1;
}

/* dst = dst + (src - dst) * a / 255, per RGB565 channel */
static uint16_t blend565(uint16_t d, uint16_t s, int a)
{
	int dr = (d >> 11) & 0x1f, dg = (d >> 5) & 0x3f, db = d & 0x1f;
	int sr = (s >> 11) & 0x1f, sg = (s >> 5) & 0x3f, sb = s & 0x1f;
	int rr = dr + ((sr - dr) * a) / 255;
	int rg = dg + ((sg - dg) * a) / 255;
	int rb = db + ((sb - db) * a) / 255;

	return (uint16_t)((rr << 11) | (rg << 5) | rb);
}

/* one pixel of a shape, coverage 0..255, clipped */
static void cover(int x, int y, uint16_t c, int a)
{
	if (x < clip_x0 || x >= clip_x1 || y < clip_y0 || y >= clip_y1)
		return;
	if (a >= 255)
		gfx_hi[y][x] = c;
	else if (a > 0)
		gfx_hi[y][x] = blend565(gfx_hi[y][x], c, a);
	else
		return;
	PF(cover_px, 1);
}

/* a square block of one colour, clipped */
static void block(int x, int y, int w, int h, uint16_t c)
{
	int xa = x > clip_x0 ? x : clip_x0;
	int xb = x + w < clip_x1 ? x + w : clip_x1;
	int ya = y > clip_y0 ? y : clip_y0;
	int yb = y + h < clip_y1 ? y + h : clip_y1;
	int i;

	if (xa >= xb || ya >= yb)
		return;
	PF(fill_px, (xb - xa) * (yb - ya));
	for (; ya < yb; ya++) {
		uint16_t *row = &gfx_hi[ya][xa];

		for (i = xa; i < xb; i++)
			row[i - xa] = c;
	}
}

/* an 8-bit coverage mask (rows of w bytes), blended and clipped like a
 * glyph: the icon bitmaps use it instead of carrying their own copy */
void gfx_mask(int x, int y, int w, int h, uint16_t c, const uint8_t *mask)
{
	int i, j;

	for (j = 0; j < h; j++) {
		int py = y + j;
		const uint8_t *row = &mask[(size_t)j * w];

		if (py < clip_y0 || py >= clip_y1)
			continue;
		for (i = 0; i < w; i++) {
			int a = row[i];

			if (a)
				cover(x + i, py, c, a);
		}
	}
}

void gfx_fill(int x, int y, int w, int h, uint16_t c)
{
	block(x, y, w, h, c);
	DL_COLOR('R', x, y, w, h, c);
}

void gfx_round_rect(int x, int y, int w, int h, int r, uint16_t c)
{
	int cx[4], cy[4];
	int i, k;

	DL_COLOR('R', x, y, w, h, c);
	if (w <= 0 || h <= 0)
		return;
	if (r > w / 2)
		r = w / 2;
	if (r > h / 2)
		r = h / 2;
	if (r <= 0) {
		block(x, y, w, h, c);
		return;
	}
	/* the cross: the full width band and the full height band */
	block(x + r, y, w - 2 * r, h, c);
	block(x, y + r, w, h - 2 * r, c);
	/* the four corner squares: a quarter disc each, anti-aliased. The
	 * centres sit so the arcs reach the rectangle's edges: the covered
	 * pixels of a corner are those with dist < r + 0.5 from the centre. */
	cx[0] = x + r;
	cy[0] = y + r;
	cx[1] = x + w - r;
	cy[1] = y + r;
	cx[2] = x + r;
	cy[2] = y + h - r;
	cx[3] = x + w - r;
	cy[3] = y + h - r;
	for (k = 0; k < 4; k++) {
		/* the r x r square at this corner of the rectangle */
		int qx = (k & 1) ? x + w - r : x;
		int qy = (k >> 1) ? y + h - r : y;

		for (i = 0; i < r; i++) {
			int j;

			for (j = 0; j < r; j++) {
				int px = qx + j;
				int py = qy + i;
				float dx = (float)px + 0.5f - (float)cx[k];
				float dy = (float)py + 0.5f - (float)cy[k];
				float cov = (float)r + 0.5f - sqrtf(dx * dx + dy * dy);
				int a;

				if (cov <= 0)
					continue;
				a = cov >= 1.0f ? 255 : (int)(cov * 255.0f);
				cover(px, py, c, a);
			}
		}
	}
}

void gfx_circle(float cx, float cy, float r, uint16_t c)
{
	int x0 = (int)floorf(cx - r) - 1, x1 = (int)ceilf(cx + r) + 1;
	int y0 = (int)floorf(cy - r) - 1, y1 = (int)ceilf(cy + r) + 1;
	int x, y;

	DL_COLOR('C', x0, y0, x1 - x0 + 1, y1 - y0 + 1, c);
	for (y = y0; y <= y1; y++)
		for (x = x0; x <= x1; x++) {
			float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
			float cov = r + 0.5f - sqrtf(dx * dx + dy * dy);
			int a;

			if (cov <= 0)
				continue;
			a = cov >= 1.0f ? 255 : (int)(cov * 255.0f);
			cover(x, y, c, a);
		}
}

void gfx_ring(float cx, float cy, float r, float width, uint16_t c)
{
	float ri = r - width;
	int x0 = (int)floorf(cx - r) - 1, x1 = (int)ceilf(cx + r) + 1;
	int y0 = (int)floorf(cy - r) - 1, y1 = (int)ceilf(cy + r) + 1;
	int x, y;

	DL_COLOR('C', x0, y0, x1 - x0 + 1, y1 - y0 + 1, c);
	for (y = y0; y <= y1; y++)
		for (x = x0; x <= x1; x++) {
			float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
			float d = sqrtf(dx * dx + dy * dy);
			float co = r + 0.5f - d, ci = d - ri + 0.5f;
			float cov = co < ci ? co : ci;
			int a;

			if (cov <= 0)
				continue;
			a = cov >= 1.0f ? 255 : (int)(cov * 255.0f);
			cover(x, y, c, a);
		}
}

void gfx_stroke(const float *p, int n, float width, uint16_t c)
{
	float h = width / 2, lo_x = 1e30f, lo_y = 1e30f, hi_x = -1e30f;
	float hi_y = -1e30f;
	int x, y, i, x0, x1, y0, y1;

	if (n < 1)
		return;
	DL_POINTS(p, n, c);
	for (i = 0; i < n; i++) {
		lo_x = fminf(lo_x, p[2 * i]);
		hi_x = fmaxf(hi_x, p[2 * i]);
		lo_y = fminf(lo_y, p[2 * i + 1]);
		hi_y = fmaxf(hi_y, p[2 * i + 1]);
	}
	x0 = (int)floorf(lo_x - h) - 1;
	x1 = (int)ceilf(hi_x + h) + 1;
	y0 = (int)floorf(lo_y - h) - 1;
	y1 = (int)ceilf(hi_y + h) + 1;
	/* each pixel once, by its distance to the nearest segment: the
	 * joints are not covered twice, so no dark knots on the curves */
	for (y = y0; y <= y1; y++)
		for (x = x0; x <= x1; x++) {
			float px = (float)x + 0.5f, py = (float)y + 0.5f;
			float best = 1e30f, cov;
			int a;

			for (i = 0; i < (n > 1 ? n - 1 : 1); i++) {
				float ax = p[2 * i], ay = p[2 * i + 1];
				float bx = n > 1 ? p[2 * i + 2] : ax;
				float by = n > 1 ? p[2 * i + 3] : ay;
				float vx = bx - ax, vy = by - ay;
				float wx = px - ax, wy = py - ay;
				float l2 = vx * vx + vy * vy, t = 0, dx, dy;

				if (l2 > 0) {
					t = (wx * vx + wy * vy) / l2;
					t = t < 0 ? 0 : t > 1 ? 1 : t;
				}
				dx = wx - t * vx;
				dy = wy - t * vy;
				if (dx * dx + dy * dy < best)
					best = dx * dx + dy * dy;
			}
			cov = h + 0.5f - sqrtf(best);
			if (cov <= 0)
				continue;
			a = cov >= 1.0f ? 255 : (int)(cov * 255.0f);
			cover(x, y, c, a);
		}
}

/* --------------------------------------------------------------- text */

#ifdef X7_HEADLESS
int gfx_missing;
#endif

/* Roboto's Latin-1 table for a text size, and beside it the sparse one
 * (Cyrillic, typographic marks; none at 48, the clock's digits). Above
 * 60 px the Storage page's figure: a sparse table of digits alone. */
static const struct x7_font *font_for(int size)
{
	if (size <= 13)
		return &x7_roboto12;
	if (size <= 15)
		return &x7_roboto15;
	if (size <= 18)
		return &x7_roboto16;
	if (size <= 22)
		return &x7_roboto20;
	if (size <= 24)
		return &x7_roboto24;
	if (size <= 36)
		return &x7_roboto25;
	if (size <= 60)
		return &x7_roboto48;
	return &x7_roboto75x;
}

static const struct x7_font *extra_for(const struct x7_font *f)
{
	if (f->cps)
		return NULL;	/* a sparse table is all there is */
	switch (f->size) {
	case 12: return &x7_roboto12x;
	case 15: return &x7_roboto15x;
	case 16: return &x7_roboto16x;
	case 20: return &x7_roboto20x;
	case 24: return &x7_roboto24x;
	case 25: return &x7_roboto25x;
	}
	return NULL;
}

/* cp's place in a sparse table, -1 */
static int sparse_find(const struct x7_font *x, int cp)
{
	int lo = 0, hi = (int)x->count - 1;

	while (lo <= hi) {
		int mid = (lo + hi) / 2;

		if (x->cps[mid] < cp)
			lo = mid + 1;
		else if (x->cps[mid] > cp)
			hi = mid - 1;
		else
			return mid;
	}
	return -1;
}

/* the next code point; *s advances past it. A broken sequence or a
 * control character: '?'. (textshape.c reads the same way.) */
static int utf8_next(const char **s)
{
	return ts_utf8_next(s);
}

/* the glyph of cp in the text size whose Latin-1 table is f, and the
 * coverage bytes it points into: Roboto's Latin-1, Roboto's sparse
 * table, then the CJK tables (the UI language's first); NULL when none
 * has it. exact: the CJK tables only at the size asked for, no
 * nearest-size fallback (gfx_text_has). */
static const struct x7_glyph *find_glyph_q(const struct x7_font *f, int cp,
					   struct x7_glyph *buf,
					   const uint8_t **alpha, int exact)
{
	const struct x7_font *x;
	int i;

	*alpha = f->alpha;
	if (f->cps) {
		i = sparse_find(f, cp);
		return i >= 0 ? &f->glyphs[i] : NULL;
	}
	if (cp >= f->first && cp - f->first < f->count)
		return &f->glyphs[cp - f->first];
	x = extra_for(f);
	if (x) {
		i = sparse_find(x, cp);
		if (i >= 0) {
			*alpha = x->alpha;
			return &x->glyphs[i];
		}
	}
	if (cp > 255) {
		struct cjk_glyph cg;

		if (exact ? cjk_glyph_exact(f->size, cp, &cg) :
			    cjk_glyph(f->size, cp, &cg)) {
			buf->off = cg.off;
			buf->w = (uint8_t)cg.w;
			buf->h = (uint8_t)cg.h;
			buf->xoff = (int8_t)cg.xoff;
			buf->yoff = (int8_t)cg.yoff;
			buf->adv = (uint16_t)cg.adv;
			*alpha = cg.alpha;
			return buf;
		}
	}
	return NULL;
}

static const struct x7_glyph *find_glyph(const struct x7_font *f, int cp,
					 struct x7_glyph *buf,
					 const uint8_t **alpha)
{
	return find_glyph_q(f, cp, buf, alpha, 0);
}

/* The same, '?' when no table has it */
static const struct x7_glyph *glyph_of(const struct x7_font *f, int cp,
				       struct x7_glyph *buf,
				       const uint8_t **alpha)
{
	const struct x7_glyph *g = find_glyph(f, cp, buf, alpha);

	if (g)
		return g;
#ifdef X7_HEADLESS
	gfx_missing++;		/* the tests: a character no table has */
#endif
	if (f->cps)		/* the digits' table has no '?' */
		f = &x7_roboto48;
	*alpha = f->alpha;
	return &f->glyphs['?' - f->first];
}

/* The glyph of cp as the text draws it after prev (whose glyph was
 * raised): a Thai tone over an upper mark (U+0E31, U+0E34..U+0E37,
 * U+0E47) or over another raised mark takes the copy the table holds
 * lifted above it (cjkfont.h), so two marks of one syllable stack; a
 * mark straight over a consonant keeps the normal one. Advances are the
 * same (the mark's zero), so measuring does not change. *raised says
 * which copy it is, for the next character. */
static const struct x7_glyph *stacked_glyph(const struct x7_font *f, int cp,
					    int prev, int prev_raised,
					    struct x7_glyph *buf,
					    const uint8_t **alpha,
					    int *raised)
{
	struct cjk_glyph cg;

	*raised = cjk_thai_raised(cp) &&
		  (cjk_thai_upper(prev) || prev_raised);
	if (*raised && cjk_glyph_raised(f->size, cp, &cg)) {
		buf->off = cg.off;
		buf->w = (uint8_t)cg.w;
		buf->h = (uint8_t)cg.h;
		buf->xoff = (int8_t)cg.xoff;
		buf->yoff = (int8_t)cg.yoff;
		buf->adv = (uint16_t)cg.adv;
		*alpha = cg.alpha;
		return buf;
	}
	*raised = 0;
	return glyph_of(f, cp, buf, alpha);
}

/* ------------------------------------------------- right-to-left text */

static int ui_rtl;		/* the UI reads right to left */
static int para_dir = -1;	/* gfx_text_para()'s direction for all its
				   lines (TS_LTR, TS_RTL); -1 each line its
				   first strong character's */

void gfx_text_set_rtl(int rtl)
{
	ui_rtl = rtl != 0;
}

int gfx_text_is_rtl(const char *utf8)
{
	return ts_direction(utf8, ui_rtl);
}

/* the bytes looked at for right-to-left characters: the most a line's
 * layout reads (TS_MAX characters), so that breaking a long text into
 * lines does not read the rest of it again for every line */
#define SCAN_BYTES	((size_t)TS_MAX * 4)

/* Text drawn as it always was. Every function here asks the same
 * question of the same bytes, so a text is measured the way it is drawn.
 * Plain: no right-to-left character, joiner or direction mark in it, and
 * either a left-to-right UI, or a line that reads left to right anyway
 * (its first strong character is Latin, or gfx_text_para() said so): then
 * every level is 0 and nothing is reshaped, reordered or mirrored, the
 * very pixels of the plain path. Anything else is shaped and put in bidi
 * order (in a right-to-left UI "(3)" and "-5" turn). */
static int plain(const char *utf8)
{
	if (ts_has_rtl(utf8, SCAN_BYTES))
		return 0;
	if (!ui_rtl || para_dir == TS_LTR)
		return 1;
	return para_dir != TS_RTL && ts_direction(utf8, 1) == 0;
}

static int line_dir(void)
{
	return para_dir >= 0 ? para_dir : ui_rtl ? TS_AUTO_RTL : TS_AUTO_LTR;
}

/* a shaped character's advance, 1/64 px (0: not drawn) */
static int adv_of(const struct x7_font *f, uint32_t cp)
{
	struct x7_glyph buf;
	const uint8_t *alpha;

	return cp ? (int)glyph_of(f, (int)cp, &buf, &alpha)->adv : 0;
}

static int shaped_adv(const struct x7_font *f, const struct ts_char *c)
{
	return adv_of(f, c->cp);
}

/* The glyphs of one line: shaped, with their levels. A bracket on a
 * right-to-left level is drawn mirrored (ts_reorder() swaps it), and its
 * mirror image may be wider or narrower: drawn() is the glyph drawing and
 * measuring both use. */
static int shape_line(const char *utf8, struct ts_char *c)
{
	int n = ts_shape(utf8, c, TS_MAX);

	ts_levels(c, n, line_dir());
	return n;
}

static uint32_t drawn(const struct ts_char *c)
{
	return (c->level & 1) && c->cp ? ts_mirror(c->cp) : c->cp;
}

/* the width of shaped text: exactly the glyphs complex_text() draws (the
 * order does not change it, so it is not made) */
static int complex_width(const struct x7_font *f, const char *utf8)
{
	struct ts_char c[TS_MAX];
	int n = shape_line(utf8, c), pen = 0, i;

	for (i = 0; i < n; i++)
		pen += adv_of(f, drawn(&c[i]));
	return (pen + 32) >> 6;
}

int gfx_text_has(int size, const char *utf8)
{
	/* exact: the glyphs of this size and of no other. The tables are
	 * baked at the UI sizes (12..24), so a question about 48 px (the
	 * clock's big AM/PM, clockpick.c) must not be answered by the
	 * nearest size: the translated AM/PM would draw 10 px low. */
	const struct x7_font *f = font_for(size);
	const char *s = utf8;

	if (!plain(utf8)) {
		struct ts_char c[TS_MAX];
		int n = shape_line(utf8, c), i;

		for (i = 0; i < n; i++) {
			struct x7_glyph buf;
			const uint8_t *alpha;

			if (c[i].cp && !find_glyph_q(f, (int)drawn(&c[i]),
						     &buf, &alpha, 1))
				return 0;
		}
		return 1;
	}
	while (*s) {
		struct x7_glyph buf;
		const uint8_t *alpha;
		int cp = utf8_next(&s);

		if (!find_glyph_q(f, cp, &buf, &alpha, 1))
			return 0;
	}
	return 1;
}

void gfx_triangle(const float p[6], uint16_t c)
{
	uint8_t mask[16 * 16];
	float mnx = fminf(p[0], fminf(p[2], p[4]));
	float mny = fminf(p[1], fminf(p[3], p[5]));
	int x0 = (int)floorf(mnx), y0 = (int)floorf(mny), x, y, i, j, k;

	DL_POINTS(p, 3, c);
	memset(mask, 0, sizeof(mask));
	for (y = 0; y < 16; y++)
		for (x = 0; x < 16; x++) {
			int hit = 0;

			for (j = 0; j < 4; j++)
				for (i = 0; i < 4; i++) {
					float sx = (float)(x0 + x) +
						   ((float)i + 0.5f) / 4;
					float sy = (float)(y0 + y) +
						   ((float)j + 0.5f) / 4;
					int in = 1;

					/* inside: on the same side of the
					 * three edges */
					for (k = 0; k < 3; k++) {
						const float *a = &p[2 * k];
						const float *b = &p[2 * ((k + 1) % 3)];
						const float *o = &p[2 * ((k + 2) % 3)];
						float e = (b[0] - a[0]) * (sy - a[1]) -
							  (b[1] - a[1]) * (sx - a[0]);
						float eo = (b[0] - a[0]) * (o[1] - a[1]) -
							   (b[1] - a[1]) * (o[0] - a[0]);

						if (e * eo < 0)
							in = 0;
					}
					hit += in;
				}
			mask[y * 16 + x] = (uint8_t)(hit * 255 / 16);
		}
	gfx_mask(x0, y0, 16, 16, c, mask);
}

int gfx_text_ascent(int size)
{
	return (int)font_for(size)->ascent;
}

/* the width gfx_text() draws the text at, whichever path it takes */
static int text_width(const struct x7_font *f, const char *utf8)
{
	const char *s = utf8;
	int pen = 0;

	if (!plain(utf8))
		return complex_width(f, utf8);
	while (*s) {
		struct x7_glyph buf;
		const uint8_t *alpha;
		int cp = utf8_next(&s);

		pen += (int)glyph_of(f, cp, &buf, &alpha)->adv;
	}
	return (pen + 32) >> 6;
}

int gfx_text_width(int size, const char *utf8)
{
	return text_width(font_for(size), utf8);
}

/* one glyph with its pen at pen (1/64 px), on Roboto's baseline (every
 * glyph, CJK and Arabic too) */
static void put_glyph(const struct x7_font *f, const struct x7_glyph *g,
		      const uint8_t *alpha, int pen, int top, uint16_t c)
{
	int gx = (pen + 32) >> 6;
	int gy = top + (int)f->ascent + g->yoff;
	int i, j;

	if (g->w == 0 || g->h == 0)
		return;
	PF(glyphs, 1);
	for (j = 0; j < (int)g->h; j++) {
		int y = gy + j;
		const uint8_t *row;

		if (y < clip_y0 || y >= clip_y1)
			continue;
		row = &alpha[g->off + (size_t)j * g->w];
		for (i = 0; i < (int)g->w; i++) {
			int a = row[i];

			if (a)
				cover(gx + g->xoff + i, y, c, a);
		}
	}
}

#ifdef X7_HEADLESS
/* the test build: how far the last gfx_text() moved its pen, 1/64 px */
static int drawn_adv;

int gfx_text_drawn_width(void)
{
	return (drawn_adv + 32) >> 6;
}
#define DRAWN(adv)	(drawn_adv = (adv))
#else
#define DRAWN(adv)	((void)0)
#endif

/* right-to-left text: shaped, in bidi order, from the left at x */
static void complex_text(const struct x7_font *f, int x, int top,
			 uint16_t c, const char *utf8)
{
	struct ts_char ch[TS_MAX];
	uint16_t order[TS_MAX];
	int n = shape_line(utf8, ch), pen = x * 64, i;
	int prev = 0, prev_raised = 0;

	ts_reorder(ch, n, order);	/* mirrors as drawn() says */
	for (i = 0; i < n; i++) {
		const struct ts_char *t = &ch[order[i]];
		struct x7_glyph buf;
		const uint8_t *alpha;
		const struct x7_glyph *g;

		if (!t->cp)
			continue;
		g = stacked_glyph(f, (int)t->cp, prev, prev_raised, &buf,
				  &alpha, &prev_raised);
		put_glyph(f, g, alpha, pen, top, c);
		pen += (int)g->adv;
		prev = (int)t->cp;
	}
	DRAWN(pen - x * 64);
}

/* Could a line of text at top in this size reach a row of the clip? Its
 * glyphs stay within top - size .. top + 2 size (a CJK glyph baked at
 * another size included). A line wholly outside is not even laid out: a
 * frame that redraws only the 3D items' rows (the floating carousel)
 * draws the page's text clipped to them, and most of it misses them */
static int line_in_clip(int top, int size)
{
	return top + 2 * size > clip_y0 && top - size < clip_y1;
}

void gfx_text(int x, int top, int size, uint16_t c, const char *utf8)
{
	const struct x7_font *f = font_for(size);
	const char *s = utf8;
	int pen = x * 64;	/* x may be left of the screen */
	int prev = 0, prev_raised = 0;

	if (!line_in_clip(top, size)) {
		DRAWN(0);
		return;
	}
	PF(texts, 1);
	if (!plain(utf8)) {
		complex_text(f, x, top, c, utf8);
		DL_TEXT(x, top, gfx_text_drawn_width(), size, utf8);
		return;
	}
	while (*s) {
		struct x7_glyph buf;
		const uint8_t *alpha;
		int cp = utf8_next(&s);
		const struct x7_glyph *g = stacked_glyph(f, cp, prev,
							 prev_raised, &buf,
							 &alpha, &prev_raised);

		put_glyph(f, g, alpha, pen, top, c);
		pen += (int)g->adv;
		prev = cp;
	}
	DRAWN(pen - x * 64);
	DL_TEXT(x, top, gfx_text_drawn_width(), size, utf8);
}

void gfx_text_center(int cx, int top, int size, uint16_t c, const char *utf8)
{
	if (line_in_clip(top, size))	/* else not even measured */
		gfx_text(cx - gfx_text_width(size, utf8) / 2, top, size, c,
			 utf8);
}

/* One glyph drawn a quarter turn (gfx_text_turned()), with its pen at pen
 * (1/64 px) and on canvas row gy (the box across the line). A canvas
 * pixel (u, v) is the screen's (x + w - 1 - v, y + u); drawn straight
 * onto the screen, no copy of the box there and back. */
static void put_glyph_turned(const struct x7_font *f,
			     const struct x7_glyph *g, const uint8_t *alpha,
			     int pen, int top, int x, int y, int w,
			     int u0, int u1, uint16_t c)
{
	int gx = (pen + 32) >> 6;
	int gy = top + (int)f->ascent + g->yoff;
	int i, j;

	if (g->w == 0 || g->h == 0)
		return;
	PF(glyphs, 1);
	for (j = 0; j < (int)g->h; j++) {
		int v = gy + j, sx;
		const uint8_t *row;

		if (v < 0 || v >= w)
			continue;
		sx = x + w - 1 - v;
		if (sx < clip_x0 || sx >= clip_x1)
			continue;
		row = &alpha[g->off + (size_t)j * g->w];
		for (i = 0; i < (int)g->w; i++) {
			int a = row[i], u;

			if (!a)
				continue;
			u = gx + g->xoff + i;
			if (u < u0 || u >= u1)
				continue;
			cover(sx, y + u, c, a);
		}
	}
}

/* The text of a box turned a quarter (the box's right column is the
 * line's start, the glyphs across the box): straight onto the screen, as
 * a canvas of the box would be drawn and copied back. The capitals sit in
 * the middle across the spine. */
void gfx_text_turned(int x, int y, int w, int h, int pad, int size,
		     uint16_t c, const char *utf8)
{
	const struct x7_font *f = font_for(size);
	const char *s = utf8;
	int cx0 = clip_x0, cy0 = clip_y0, cx1 = clip_x1, cy1 = clip_y1;
	int u0, u1, cap, top, pen, prev = 0, prev_raised = 0;

	if (w <= 0 || h <= 0 || w > 640 || h > 640 || !*utf8)
		return;
	PF(turned, 1);
	/* the box's rows and columns the clip leaves */
	u0 = cy0 - y > 0 ? cy0 - y : 0;
	u1 = cy1 - y < h ? cy1 - y : h;
	if (u0 >= u1 || x >= cx1 || x + w <= cx0)
		return;
	cap = size * 72 / 100;
	top = (w - cap) / 2 - (gfx_text_ascent(size) - cap);
	if (!(top + 2 * size > 0 && top - size < w))
		return;
	if (!plain(utf8)) {
		struct ts_char ch[TS_MAX];
		uint16_t order[TS_MAX];
		int n = shape_line(utf8, ch), i;

		ts_reorder(ch, n, order);
		pen = pad * 64;
		for (i = 0; i < n; i++) {
			const struct ts_char *t = &ch[order[i]];
			struct x7_glyph buf;
			const uint8_t *alpha;
			const struct x7_glyph *g;

			if (!t->cp)
				continue;
			g = stacked_glyph(f, (int)t->cp, prev, prev_raised,
					  &buf, &alpha, &prev_raised);
			put_glyph_turned(f, g, alpha, pen, top, x, y, w, u0,
					 u1, c);
			pen += (int)g->adv;
			prev = (int)t->cp;
		}
		DL_TEXT(x, y, w, h, utf8);
		return;
	}
	pen = pad * 64;
	while (*s) {
		struct x7_glyph buf;
		const uint8_t *alpha;
		int cp = utf8_next(&s);
		const struct x7_glyph *g = stacked_glyph(f, cp, prev,
							 prev_raised, &buf,
							 &alpha, &prev_raised);

		put_glyph_turned(f, g, alpha, pen, top, x, y, w, u0, u1, c);
		pen += (int)g->adv;
		prev = cp;
	}
	DL_TEXT(x, y, w, h, utf8);
}

void gfx_text_right(int right, int top, int size, uint16_t c, const char *utf8)
{
	if (line_in_clip(top, size))
		gfx_text(right - gfx_text_width(size, utf8), top, size, c,
			 utf8);
}

/* Shaped text cut with "...": whole characters in logical order (the
 * "..." then goes to the line's end, the left in right-to-left text).
 * The cut changes the last letter's form, so the result is measured
 * shaped and shortened until it fits. */
static void complex_fit(char *dst, size_t n, const struct x7_font *f,
			int maxw, const char *utf8)
{
	struct ts_char c[TS_MAX];
	int cnt = ts_shape(utf8, c, TS_MAX), k, pen = 0, limit;
	size_t len;

	/* a first guess from the logical advances, then the exact width */
	limit = (maxw - text_width(f, "...")) * 64;
	for (k = 0; k < cnt; k++) {
		int adv = shaped_adv(f, &c[k]);

		if (pen + adv > limit)
			break;
		pen += adv;
	}
	for (;;) {
		/* k characters kept (a text longer than TS_MAX characters
		 * keeps at most those) */
		len = k < cnt ? c[k].src :
		      cnt ? (size_t)c[cnt - 1].src + c[cnt - 1].len : 0;
		if (len + 4 > n) {
			k--;
			continue;
		}
		memcpy(dst, utf8, len);
		memcpy(dst + len, "...", 4);
		if (k <= 0 || text_width(f, dst) <= maxw)
			return;
		k--;
	}
}

/* cut with "..." so the text fits maxw px; the result is in dst */
void gfx_text_fit(char *dst, size_t n, int size, int maxw, const char *utf8)
{
	const struct x7_font *f = font_for(size);
	const char *s = utf8;
	char *p = dst;
	int pen = 0, limit;
	size_t room;

	if (n < 4) {			/* no room for "...": nothing */
		if (n)
			dst[0] = 0;
		return;
	}
	room = n - 4;			/* keep room for "..." and the NUL */
	PF(fits, 1);

	if (gfx_text_width(size, utf8) <= maxw) {
		snprintf(dst, n, "%s", utf8);
		return;
	}
	if (!plain(utf8)) {
		complex_fit(dst, n, f, maxw, utf8);
		return;
	}
	limit = (maxw - gfx_text_width(size, "...")) * 64;
	if (limit < 0)
		limit = 0;
	while (*s && room > 3) {
		struct x7_glyph buf;
		const uint8_t *alpha;
		const char *from = s;
		int cp = utf8_next(&s);
		int adv = (int)glyph_of(f, cp, &buf, &alpha)->adv;

		if (pen + adv > limit)
			break;
		/* a whole character or none (room keeps 3 for "...") */
		if ((size_t)(s - from) > room - 3)
			break;
		pen += adv;
		while (from < s) {
			*p++ = *from++;
			room--;
		}
	}
	*p++ = '.';
	*p++ = '.';
	*p++ = '.';
	*p = 0;
}

/* -------------------------------------------------------- line breaks */

/* Han, kana, Hangul, the CJK marks and the full-width forms: a line may
 * break before or after any of them */
static int cjk_cp(int cp)
{
	return (cp >= 0x2E80 && cp <= 0x9FFF) ||
	       (cp >= 0xAC00 && cp <= 0xD7A3) ||
	       (cp >= 0xF900 && cp <= 0xFAFF) ||
	       (cp >= 0xFF00 && cp <= 0xFFEF);
}

/* what may not start a line: closing marks, the long vowel and the small
 * kana (the usual kinsoku rule, the common part of it) */
static int no_line_start(int cp)
{
	static const uint16_t marks[] = {
		0x3001, 0x3002, 0x3005, 0x3009, 0x300B, 0x300D, 0x300F,
		0x3011, 0x3015, 0x3017, 0x3019, 0x301F, 0x3041, 0x3043,
		0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087,
		0x308E, 0x309D, 0x309E, 0x30A1, 0x30A3, 0x30A5, 0x30A7,
		0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, 0x30EE, 0x30F5,
		0x30F6, 0x30FB, 0x30FC, 0x30FD, 0x30FE, 0xFF01, 0xFF09,
		0xFF0C, 0xFF0E, 0xFF1A, 0xFF1B, 0xFF1F, 0xFF3D, 0xFF5D,
	};
	size_t i;

	if (cp < 0x3000)
		return cp == 0x2019 || cp == 0x201D || cp == 0x2026 ||
		       cp == 0x060C || cp == 0x061B || cp == 0x061F ||
		       (cp > 0 && cp < 0x80 && strchr(",.;:!?)]}", cp));
	for (i = 0; i < sizeof(marks) / sizeof(marks[0]); i++)
		if (marks[i] == cp)
			return 1;
	return 0;
}

/* what may not end a line: the opening brackets and quotes */
static int no_line_end(int cp)
{
	static const uint16_t marks[] = {
		0x2018, 0x201C, 0x00AB, 0x3008, 0x300A, 0x300C, 0x300E,
		0x3010, 0x3014, 0x3016, 0x3018, 0x301D, 0xFF08, 0xFF3B,
		0xFF5B, 0xFF1C,
	};
	size_t i;

	if (cp > 0 && cp < 0x80)
		return strchr("([{", cp) != NULL;
	for (i = 0; i < sizeof(marks) / sizeof(marks[0]); i++)
		if (marks[i] == cp)
			return 1;
	return 0;
}

/* the width [s, s + len) is drawn at, alone on its line */
static int span_width(const struct x7_font *f, const char *s, size_t len)
{
	char tmp[TS_MAX * 4 + 1];

	if (len >= sizeof(tmp))
		len = sizeof(tmp) - 1;
	memcpy(tmp, s, len);
	tmp[len] = 0;
	return text_width(f, tmp);
}

/* gfx_text_line() for shaped text: the same rules over the shaped
 * advances. A bracket counts at the wider of its two shapes (its level,
 * and so whether it is mirrored, is only known for the line). The line
 * chosen is then measured as it will be drawn (its last letter may take
 * another form alone) and goes back a break, or a character, while it is
 * too wide. A line's worth of characters is shaped, with a margin: every
 * drawn character is 2 px wide or more. */
/* what complex_line()'s first pass found, as byte offsets into the text
 * (the shaped characters are gone by then: the stack stays shallow while
 * the line is measured) */
struct line_scan {
	uint16_t at[TS_MAX + 1];	/* each character's start, then the end */
	uint16_t brk[TS_MAX];		/* the breaks that fit */
	int n, nb;
	size_t best;
};

static __attribute__((noinline)) void
line_scan(const struct x7_font *f, int maxw, const char *s,
	  struct line_scan *ls)
{
	struct ts_char c[TS_MAX];
	int want = maxw / 2 + 64, n, i;
	size_t best = 0, cut = 0, end;
	int have_best = 0, have_cut = 0;
	int pen = 0, prev_cjk = 0, prev_cp = 0, limit = maxw * 64;

	n = ts_shape(s, c, want < TS_MAX ? want : TS_MAX);
	end = n ? (size_t)c[n - 1].src + c[n - 1].len : 0;
	ls->nb = 0;
	for (i = 0; i < n; i++) {
		size_t at = c[i].src;
		int cp = (int)c[i].orig, cjk = cjk_cp(cp);
		int adv = shaped_adv(f, &c[i]), alt;

		ls->at[i] = (uint16_t)at;
		alt = adv_of(f, ts_mirror(c[i].cp));
		if (alt > adv)
			adv = alt;
		if (at > 0 && !no_line_end(prev_cp) &&
		    (cp == ' ' || ((cjk || prev_cjk) && !no_line_start(cp)))) {
			if (pen + 32 > limit + 63)
				break;
			best = at;
			have_best = 1;
			ls->brk[ls->nb++] = (uint16_t)at;
		}
		if (!have_cut && pen + adv + 32 > limit + 63) {
			cut = at;
			have_cut = 1;
		}
		pen += adv;
		prev_cjk = cjk;
		prev_cp = cp;
		if (have_cut && pen + 32 > limit + 63)
			break;		/* no later break can fit */
	}
	for (; i < n; i++)
		ls->at[i] = c[i].src;
	ls->at[n] = (uint16_t)end;
	ls->n = n;
	if (n && i == n && !s[end] && pen + 32 <= limit + 63) {
		best = end;
		have_best = 1;
	}
	if (!have_best)
		best = have_cut && cut > 0 ? cut : i == n ? end : 0;
	ls->best = best;
}

static size_t complex_line(const struct x7_font *f, int maxw, const char *s,
			   const char **next)
{
	struct line_scan ls;
	const char *best;
	int nb, k;

	line_scan(f, maxw, s, &ls);
	best = s + ls.best;
	nb = ls.nb;
	/* measured as drawn: back to the break before, else a character */
	while (best > s && span_width(f, s, (size_t)(best - s)) > maxw) {
		const char *was = best;

		while (nb > 0 && s + ls.brk[nb - 1] >= best)
			nb--;
		if (nb > 0) {
			best = s + ls.brk[--nb];
			continue;
		}
		for (k = ls.n - 1; k > 0 && s + ls.at[k] >= best; k--)
			;
		best = s + ls.at[k];
		if (best == was || k == 0)
			break;
	}
	if (best == s && *s)
		utf8_next(&best);
	for (*next = best; **next == ' '; (*next)++)
		;
	while (best > s && best[-1] == ' ')
		best--;
	return (size_t)(best - s);
}

size_t gfx_text_line(int size, int maxw, const char *s, const char **next)
{
	const struct x7_font *f = font_for(size);
	const char *p = s, *best = NULL, *cut = NULL;
	int pen = 0, prev_cjk = 0, prev_cp = 0, limit = maxw * 64;

	if (!plain(s))
		return complex_line(f, maxw, s, next);
	while (*p) {
		struct x7_glyph buf;
		const uint8_t *alpha;
		const char *at = p;
		int cp = utf8_next(&p), cjk = cjk_cp(cp);
		int adv = (int)glyph_of(f, cp, &buf, &alpha)->adv;

		/* a break before this character: after a space (the
		 * spaces are left at the line's end), or next to a CJK
		 * character that may start a line; never right after an
		 * opening bracket */
		if (at > s && !no_line_end(prev_cp) &&
		    (cp == ' ' || ((cjk || prev_cjk) && !no_line_start(cp)))) {
			if (pen + 32 > limit + 63)
				break;		/* [s, at) is too wide */
			best = at;
		}
		if (!cut && pen + adv + 32 > limit + 63)
			cut = at;	/* the first character that overflows */
		pen += adv;
		prev_cjk = cjk;
		prev_cp = cp;
		/* past the edge no later break can fit: the rest of a long
		 * text with no space is not read for every line */
		if (cut && pen + 32 > limit + 63)
			break;
	}
	if (!*p && pen + 32 <= limit + 63)
		best = p;		/* the whole rest fits */
	if (!best)			/* one word wider than the line */
		best = cut && cut > s ? cut : s;
	if (best == s && *s)		/* at least one whole character */
		utf8_next(&best);
	for (*next = best; **next == ' '; (*next)++)
		;
	while (best > s && best[-1] == ' ')
		best--;
	return (size_t)(best - s);
}

int gfx_text_nlines(int size, int maxw, const char *s)
{
	int n = 0;

	while (*s) {
		gfx_text_line(size, maxw, s, &s);
		n++;
	}
	return n;
}

int gfx_text_para(int x, int y, int size, int lh, int maxw, uint16_t c,
		  const char *s)
{
	char line[TS_MAX * 4 + 1];	/* the longest line laid out */
	int saved = para_dir;

	/* every line in the paragraph's direction (a line of an Arabic
	 * paragraph that starts with a Latin word stays right-to-left),
	 * and a right-to-left paragraph's lines end at its right edge */
	if (ui_rtl || ts_has_rtl(s, SCAN_BYTES))
		para_dir = ts_direction(s, ui_rtl) ? TS_RTL : TS_LTR;
#ifdef X7_HEADLESS
	dl_para_x = x;		/* the lines' records carry the box */
	dl_para_w = maxw;
#endif
	while (*s) {
		const char *next;
		size_t n = gfx_text_line(size, maxw, s, &next);

		if (n >= sizeof(line))
			n = sizeof(line) - 1;
		memcpy(line, s, n);
		line[n] = 0;
		if (para_dir == TS_RTL)
			gfx_text_right(x + maxw, y, size, c, line);
		else
			gfx_text(x, y, size, c, line);
		y += lh;
		s = next;
	}
	para_dir = saved;
#ifdef X7_HEADLESS
	dl_para_x = -1;
#endif
	return y;
}

/* ------------------------------------------------------ the 2x blit */

void gfx_double_rows_x(int ly0, int ly1, int lx0, int lx1)
{
	int y;

	if (ly0 < 0)
		ly0 = 0;
	if (ly1 > 240)
		ly1 = 240;
	if (lx0 < 0)
		lx0 = 0;
	if (lx1 > 320)
		lx1 = 320;
	if (ly0 >= ly1 || lx0 >= lx1) {
		PF(double_px, 0);
		return;
	}
	PF(double_px, (ly1 - ly0) * (lx1 - lx0));
	for (y = ly0; y < ly1; y++) {
		const uint16_t *src = &gfx_lo[y][0];
		uint32_t *d0 = (uint32_t *)&gfx_hi[2 * y][0];
		uint32_t *d1 = (uint32_t *)&gfx_hi[2 * y + 1][0];
		int x;

		for (x = lx0; x < lx1; x++) {
			uint32_t p = (uint32_t)src[x] | ((uint32_t)src[x] << 16);

			d0[x] = p;
			d1[x] = p;
		}
	}
}

void gfx_double_rows(int ly0, int ly1)
{
	DL_FRAME(ly0, ly1);
	gfx_double_rows_x(ly0, ly1, 0, 320);
}

/* ------------------------------------------------------------ the CRT */

/* The turn-off: the picture squashes vertically toward the
 * middle row (height -> 2 px) while brightening toward white, everything
 * else black; then the white line shrinks horizontally to a dot; then the
 * dot fades. gfx_crt(t, 0) is the same effect reversed (turn on).
 *
 * gfx_crt_begin() copies the frame once, at the start of the effect;
 * gfx_crt() then only reads the copy, and brightens through three small
 * per-frame tables instead of per-pixel arithmetic. */

void gfx_crt_begin(void)
{
	memcpy(crt_copy, gfx_hi, HI_N * sizeof(*crt_copy));
}

void gfx_crt(float t, int off)
{
	float u = off ? t : 1.0f - t;	/* turn on: the effect reversed */
	int x, y;

	if (u < 0)
		u = 0;
	if (u > 1)
		u = 1;
	if (u < 0.6f) {
		/* squash toward the middle row, brightening toward white:
		 * the brighten tables for this p, pre-shifted into 565 */
		float p = u / 0.6f;
		float k = 1.0f - p + p * (2.0f / 480.0f);
		uint16_t R[32], G[64], B[32];
		int i;

		for (i = 0; i < 32; i++) {
			int v = i + (int)((31 - i) * p + 0.5f);

			if (v > 31)
				v = 31;
			R[i] = (uint16_t)(v << 11);
			B[i] = (uint16_t)v;
		}
		for (i = 0; i < 64; i++) {
			int v = i + (int)((63 - i) * p + 0.5f);

			if (v > 63)
				v = 63;
			G[i] = (uint16_t)(v << 5);
		}
		for (y = 0; y < 480; y++) {
			float d = (float)y - 240.0f;
			float sf = 240.0f + d / k;
			int sy = (int)sf;
			uint16_t *dst = &gfx_hi[y][0];

			if (sy < 0 || sy >= 480) {
				memset(dst, 0, 640 * sizeof(*dst));
				continue;
			}
			{
				const uint16_t *src =
					&crt_copy[(size_t)sy * 640];

				for (x = 0; x < 640; x++) {
					uint16_t s = src[x];

					dst[x] = R[s >> 11] |
						 G[(s >> 5) & 63] | B[s & 31];
				}
			}
		}
	} else if (u < 0.9f) {
		/* the white line shrinks horizontally to a dot */
		float q = (u - 0.6f) / 0.3f;
		float kw = 1.0f - q + q * (2.0f / 640.0f);
		int half = (int)(320.0f * kw);

		for (y = 0; y < 480; y++) {
			uint16_t *dst = &gfx_hi[y][0];

			if (y < 239 || y > 240) {
				memset(dst, 0, 640 * sizeof(*dst));
				continue;
			}
			for (x = 0; x < 640; x++) {
				int dx = x - 320;

				dst[x] = (dx >= -half && dx < half) ? 0xFFFF : 0;
			}
		}
	} else {
		/* the dot fades: white -> black */
		float r = (u - 0.9f) / 0.1f;
		float f = 1.0f - r;
		uint16_t c = (uint16_t)(((int)(31 * f + 0.5f) << 11) |
					((int)(63 * f + 0.5f) << 5) |
					((int)(31 * f + 0.5f)));

		for (y = 0; y < 480; y++) {
			uint16_t *dst = &gfx_hi[y][0];

			if (y < 239 || y > 240) {
				memset(dst, 0, 640 * sizeof(*dst));
				continue;
			}
			for (x = 0; x < 640; x++)
				dst[x] = (x >= 318 && x < 322) ? c : 0;
		}
	}
}