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

/* --------------------------------------------------------------- text */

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
	if (size <= 36)
		return &x7_roboto24;
	return &x7_roboto48;
}

/* the next code point; *s advances past it. Outside the font: '?'. */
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
	if (cp < 32 || cp > 255)
		cp = '?';
	return cp;
}

static const struct x7_glyph *glyph_of(const struct x7_font *f, int cp)
{
	if (cp < f->first || cp - f->first >= f->count)
		cp = '?';
	return &f->glyphs[cp - f->first];
}

int gfx_text_width(int size, const char *utf8)
{
	const struct x7_font *f = font_for(size);
	const char *s = utf8;
	int pen = 0;

	while (*s) {
		int cp = utf8_next(&s);

		pen += (int)glyph_of(f, cp)->adv;
	}
	return (pen + 32) >> 6;
}

void gfx_text(int x, int top, int size, uint16_t c, const char *utf8)
{
	const struct x7_font *f = font_for(size);
	const char *s = utf8;
	int pen = x << 6;

	while (*s) {
		const struct x7_glyph *g = glyph_of(f, utf8_next(&s));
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
			row = &f->alpha[g->off + (size_t)j * g->w];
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
		const char *from = s;
		int cp = utf8_next(&s);
		int adv = (int)glyph_of(f, cp)->adv;

		if (pen + adv > limit)
			break;
		pen += adv;
		while (from < s && room > 3)
			*p++ = *from++, room--;
	}
	*p++ = '.';
	*p++ = '.';
	*p++ = '.';
	*p = 0;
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