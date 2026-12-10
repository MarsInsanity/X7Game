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
}

void gfx_round_rect(int x, int y, int w, int h, int r, uint16_t c)
{
	int cx[4], cy[4];
	int i, k;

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
 * control character: '?'. */
static int utf8_next(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	int cp;

	if (p[0] < 0x80) {
		cp = p[0];
		*s += 1;
	} else if ((p[0] & 0xe0) == 0xc0 && (p[1] & 0xc0) == 0x80) {
		cp = ((p[0] & 0x1f) << 6) | (p[1] & 0x3f);
		*s += 2;
	} else if ((p[0] & 0xf0) == 0xe0 && (p[1] & 0xc0) == 0x80 &&
		   (p[2] & 0xc0) == 0x80) {
		cp = ((p[0] & 0x0f) << 12) | ((p[1] & 0x3f) << 6) |
		     (p[2] & 0x3f);
		*s += 3;
	} else if ((p[0] & 0xf8) == 0xf0 && (p[1] & 0xc0) == 0x80 &&
		   (p[2] & 0xc0) == 0x80 && (p[3] & 0xc0) == 0x80) {
		cp = ((p[0] & 0x07) << 18) | ((p[1] & 0x3f) << 12) |
		     ((p[2] & 0x3f) << 6) | (p[3] & 0x3f);
		*s += 4;
	} else {
		cp = '?';
		*s += 1;
	}
	if (cp < 32)
		cp = '?';
	return cp;
}

/* the glyph of cp in the text size whose Latin-1 table is f, and the
 * coverage bytes it points into: Roboto's Latin-1, Roboto's sparse
 * table, then the CJK tables (the UI language's first); NULL when none
 * has it */
static const struct x7_glyph *find_glyph(const struct x7_font *f, int cp,
					 struct x7_glyph *buf,
					 const uint8_t **alpha)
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

		if (cjk_glyph(f->size, cp, &cg)) {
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

/* the same, '?' when no table has it */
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

int gfx_text_has(int size, const char *utf8)
{
	const struct x7_font *f = font_for(size);
	const char *s = utf8;

	while (*s) {
		struct x7_glyph buf;
		const uint8_t *alpha;
		int cp = utf8_next(&s);

		if (!find_glyph(f, cp, &buf, &alpha))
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

int gfx_text_width(int size, const char *utf8)
{
	const struct x7_font *f = font_for(size);
	const char *s = utf8;
	int pen = 0;

	while (*s) {
		struct x7_glyph buf;
		const uint8_t *alpha;
		int cp = utf8_next(&s);

		pen += (int)glyph_of(f, cp, &buf, &alpha)->adv;
	}
	return (pen + 32) >> 6;
}

void gfx_text(int x, int top, int size, uint16_t c, const char *utf8)
{
	const struct x7_font *f = font_for(size);
	const char *s = utf8;
	int pen = x * 64;	/* x may be left of the screen */

	while (*s) {
		struct x7_glyph buf;
		const uint8_t *alpha;
		const struct x7_glyph *g = glyph_of(f, utf8_next(&s), &buf,
						    &alpha);
		/* every glyph, CJK too, on Roboto's baseline */
		int gx = (pen + 32) >> 6;
		int gy = top + (int)f->ascent + g->yoff;
		int i, j;

		pen += (int)g->adv;
		if (g->w == 0 || g->h == 0)
			continue;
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
}

void gfx_text_center(int cx, int top, int size, uint16_t c, const char *utf8)
{
	gfx_text(cx - gfx_text_width(size, utf8) / 2, top, size, c, utf8);
}

void gfx_text_right(int right, int top, int size, uint16_t c, const char *utf8)
{
	gfx_text(right - gfx_text_width(size, utf8), top, size, c, utf8);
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

	if (gfx_text_width(size, utf8) <= maxw) {
		snprintf(dst, n, "%s", utf8);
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

size_t gfx_text_line(int size, int maxw, const char *s, const char **next)
{
	const struct x7_font *f = font_for(size);
	const char *p = s, *best = NULL, *cut = NULL;
	int pen = 0, prev_cjk = 0, prev_cp = 0, limit = maxw * 64;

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
	char line[256];

	while (*s) {
		const char *next;
		size_t n = gfx_text_line(size, maxw, s, &next);

		if (n >= sizeof(line))
			n = sizeof(line) - 1;
		memcpy(line, s, n);
		line[n] = 0;
		gfx_text(x, y, size, c, line);
		y += lh;
		s = next;
	}
	return y;
}

/* ------------------------------------------------------ the 2x blit */

void gfx_double_rows(int ly0, int ly1)
{
	int y;

	if (ly0 < 0)
		ly0 = 0;
	if (ly1 > 240)
		ly1 = 240;
	for (y = ly0; y < ly1; y++) {
		const uint16_t *src = &gfx_lo[y][0];
		uint32_t *d0 = (uint32_t *)&gfx_hi[2 * y][0];
		uint32_t *d1 = (uint32_t *)&gfx_hi[2 * y + 1][0];
		int x;

		for (x = 0; x < 320; x++) {
			uint32_t p = (uint32_t)src[x] | ((uint32_t)src[x] << 16);

			d0[x] = p;
			d1[x] = p;
		}
	}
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