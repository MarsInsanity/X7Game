// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * tint - recolouring a cartridge's plastic shell, and the automatic colour
 * taken from a game's label picture. All colours are RGB565, the frontend's
 * only pixel format.
 *
 * The shell triangles are tagged when the model is packed (see
 * tools/frontend/mkmodels.py): a tagged shell is a base hue plus darker and
 * lighter variants for grooves, recesses and edges. Recolouring keeps those
 * lightness differences - a red cartridge still shows darker grooves - while
 * the hue and saturation come from the chosen colour. That is why the work
 * is done in HSV and not by multiplying the RGB channels, which would clip
 * one channel before the others and shift the hue.
 *
 * Recolouring and reading a picture use only integer arithmetic: the
 * frontend runs on a 900 MHz MIPS without a fast path for floating point,
 * and tint_from_picture touches every pixel of a label. tint_shell_ref only
 * does a few multiplies to weigh triangles, once per mesh when it loads.
 */
#include <stdint.h>

#include "i18n.h"
#include "scene.h"
#include "tint.h"

/* x / 255 without a divide, for 0 <= x < 65535 */
#define DIV255(x)	(((x) + 1 + ((x) >> 8)) >> 8)

static void unpack565(uint16_t c, int *r, int *g, int *b)
{
	int r5 = (c >> 11) & 0x1f;
	int g6 = (c >> 5) & 0x3f;
	int b5 = c & 0x1f;

	*r = (r5 << 3) | (r5 >> 2);
	*g = (g6 << 2) | (g6 >> 4);
	*b = (b5 << 3) | (b5 >> 2);
}

static uint16_t pack565(int r, int g, int b)
{
	int r5, g6, b5;

	if (r < 0)
		r = 0;
	if (r > 255)
		r = 255;
	if (g < 0)
		g = 0;
	if (g > 255)
		g = 255;
	if (b < 0)
		b = 0;
	if (b > 255)
		b = 255;
	r5 = DIV255(r * 31 + 127);
	g6 = DIV255(g * 63 + 127);
	b5 = DIV255(b * 31 + 127);
	return (uint16_t)((r5 << 11) | (g6 << 5) | b5);
}

/*
 * HSV with hue in 0..1535 (six sectors of 256), saturation and value 0..255.
 * Value is the largest channel; scaling it leaves the hue (which channel is
 * largest and by how much) and the saturation alone, which is exactly what
 * recolouring the shell wants.
 */
static void rgb2hsv(int r, int g, int b, int *h, int *s, int *v)
{
	int max = r, min = r, d, hh;

	if (g > max)
		max = g;
	if (b > max)
		max = b;
	if (g < min)
		min = g;
	if (b < min)
		min = b;
	d = max - min;
	*v = max;
	if (max == 0) {
		*h = 0;
		*s = 0;
		return;
	}
	*s = (d * 255 + max / 2) / max;
	if (d == 0) {
		*h = 0;
		return;
	}
	if (max == r)
		hh = (256 * (g - b)) / d;
	else if (max == g)
		hh = 512 + (256 * (b - r)) / d;
	else
		hh = 1024 + (256 * (r - g)) / d;
	if (hh < 0)
		hh += 1536;
	*h = hh;
}

static void hsv2rgb(int h, int s, int v, int *r, int *g, int *b)
{
	int region, f, p, q, t;

	if (s <= 0) {
		*r = *g = *b = v;
		return;
	}
	if (h < 0)
		h = 0;
	if (h >= 1536)
		h = 1535;
	region = h >> 8;
	f = h & 255;
	p = (v * (255 - s) + 127) / 255;
	q = (v * (255 - ((s * f + 127) / 255)) + 127) / 255;
	t = (v * (255 - ((s * (255 - f) + 127) / 255)) + 127) / 255;
	switch (region) {
	case 0:
		*r = v; *g = t; *b = p;
		break;
	case 1:
		*r = q; *g = v; *b = p;
		break;
	case 2:
		*r = p; *g = v; *b = t;
		break;
	case 3:
		*r = p; *g = q; *b = v;
		break;
	case 4:
		*r = t; *g = p; *b = v;
		break;
	default:
		*r = v; *g = p; *b = q;
		break;
	}
}

static int luma(int r, int g, int b)
{
	return (r * 77 + g * 150 + b * 29) >> 8;
}

uint16_t tint_recolor(uint16_t orig, uint16_t ref, uint16_t target)
{
	int orr, org, orb, rr, rg, rb, tr, tg, tb;
	int th, ts, tv, ol, rl;
	int ratio, nv, nr, ng, nb;

	unpack565(orig, &orr, &org, &orb);
	unpack565(ref, &rr, &rg, &rb);
	unpack565(target, &tr, &tg, &tb);
	rgb2hsv(tr, tg, tb, &th, &ts, &tv);
	/*
	 * RGB565 stores the channels at different precisions, so an almost
	 * neutral dark colour can expand with a one-step bias on one channel
	 * (38,38,42 becomes 41,36,41). A few units of saturation would then
	 * be interpreted as a real hue - black turning purple - so very low
	 * saturation is treated as exactly neutral. This is limited to dark
	 * colours: the chosen white also has very low saturation, but its
	 * small, deliberate warmth is what keeps it from looking cold.
	 */
	if (ts < 12 && tv < 64)
		ts = 0;

	/*
	 * The reference is the shell's main colour and has to land on the
	 * chosen colour; every other shell colour carries the same ratio of
	 * brightness that it had against the reference. Brightness is the
	 * luminance, not the largest channel: a blue-grey lip can have a
	 * high blue channel yet read much darker than the body, and using
	 * the maximum would flatten that on a black cartridge. A near-black
	 * reference cannot meaningfully be divided by, so it falls back to
	 * 1:1.
	 */
	ol = luma(orr, org, orb);
	rl = luma(rr, rg, rb);
	ratio = rl > 4 ? (ol * 256 + rl / 2) / rl : 256;
	/*
	 * A very dark chosen colour must stay dark: without a ceiling the
	 * lightest groove/edge variant of a high-contrast model would come
	 * out a mid grey, which no longer reads as a black shell. Downward
	 * ratios are left alone so grooves keep their depth.
	 */
	if (tv < 64 && ratio > 460)
		ratio = 460;
	nv = (tv * ratio + 128) >> 8;
	if (nv > 255)
		nv = 255;
	/* a dark chosen colour must still show shading: keep the darkest
	 * grooves off pure black when they had any brightness at all */
	if (tv < 64 && ol > 4 && nv < 6)
		nv = 6;
	hsv2rgb(th, ts, nv, &nr, &ng, &nb);
	return pack565(nr, ng, nb);
}

/*
 * Integer square root (Newton's bit-by-bit form). Only the mesh loader calls
 * this, once per shell triangle, to turn a squared cross product back into a
 * length without touching the soft-float sqrtf.
 */
static uint64_t isqrt64(uint64_t n)
{
	uint64_t x = 0, bit = (uint64_t)1 << 62;

	while (bit > n)
		bit >>= 2;
	while (bit) {
		if (n >= x + bit) {
			n -= x + bit;
			x = (x >> 1) + bit;
		} else {
			x >>= 1;
		}
		bit >>= 2;
	}
	return x;
}

uint16_t tint_shell_ref(const struct x7_mesh *m)
{
	/*
	 * One entry per distinct shell colour: the models have a handful of
	 * them. A fixed array keeps the function allocation-free; at 16 bytes
	 * an entry (padding included) the table costs about 2 KiB of stack.
	 */
	enum { MAXCOL = 128 };
	struct entry {
		uint16_t color;
		uint64_t weight;	/* 2 * area, in fixed-point units */
	} tab[MAXCOL];
	int n = 0, i, best = -1;

	if (!m || !m->t || m->ntris <= 0)
		return 0;
	for (i = 0; i < m->ntris; i++) {
		const struct x7_tri *t = &m->t[i];
		const float *pa, *pb, *pc;
		long long e1[3], e2[3], cr[3];
		uint64_t w;
		int k, j;

		if (!(t->flags & X7_TRI_SHELL))
			continue;
		/*
		 * Work in 1/256 cm and 64-bit integers: the coordinates are at
		 * most a few tens of centimetres, so the squared cross product
		 * stays well inside uint64_t, and no float square root is
		 * needed. The fixed scale is the same for every triangle.
		 */
		pa = m->v[t->a].p;
		pb = m->v[t->b].p;
		pc = m->v[t->c].p;
		for (k = 0; k < 3; k++) {
			e1[k] = (long long)(pb[k] * 256.0f) -
				(long long)(pa[k] * 256.0f);
			e2[k] = (long long)(pc[k] * 256.0f) -
				(long long)(pa[k] * 256.0f);
		}
		cr[0] = e1[1] * e2[2] - e1[2] * e2[1];
		cr[1] = e1[2] * e2[0] - e1[0] * e2[2];
		cr[2] = e1[0] * e2[1] - e1[1] * e2[0];
		w = (uint64_t)(cr[0] * cr[0]) + (uint64_t)(cr[1] * cr[1]) +
		    (uint64_t)(cr[2] * cr[2]);
		if (w == 0)
			continue;
		/* |cross| is twice the triangle area: comparing its sum keeps
		 * the reference area-weighted, exactly as a square root would */
		w = isqrt64(w);
		for (j = 0; j < n; j++)
			if (tab[j].color == t->color)
				break;
		if (j == n) {
			if (n == MAXCOL)
				continue;	/* more colours than expected */
			tab[n].color = t->color;
			tab[n].weight = 0;
			n++;
		}
		tab[j].weight += w;
	}
	for (i = 0; i < n; i++)
		if (best < 0 || tab[i].weight > tab[best].weight)
			best = i;
	return best < 0 ? 0 : tab[best].color;
}

/*
 * A coarse hue histogram weighted by saturation and count finds the colour
 * that actually defines the picture; near-greys, near-blacks and near-whites
 * are left out so white text or a dark frame does not win. When almost
 * nothing is saturated the picture reads as grey, and a neutral grey from the
 * average brightness is friendlier than a random faint tint.
 */
int tint_from_picture(const uint16_t *px, int w, int h, uint16_t *out)
{
	enum { NBINS = 12 };
	uint32_t hist[NBINS], wsr[NBINS], wsg[NBINS], wsb[NBINS];
	uint32_t grey_sum = 0, sat_px = 0, wgt;
	int grey_n = 0, i, n, best = -1;

	if (!px || !out || w <= 0 || h <= 0)
		return 0;
	/* labels are at most 256x256; this also keeps w*h inside an int */
	if ((long long)w * h > 65536)
		return 0;
	for (i = 0; i < NBINS; i++)
		hist[i] = wsr[i] = wsg[i] = wsb[i] = 0;
	n = w * h;
	for (i = 0; i < n; i++) {
		int r, g, b, max, min, d, bin;

		unpack565(px[i], &r, &g, &b);
		max = r;
		if (g > max)
			max = g;
		if (b > max)
			max = b;
		min = r;
		if (g < min)
			min = g;
		if (b < min)
			min = b;
		d = max - min;
		if (max < 20)		/* near black: no usable colour */
			continue;
		if (d * 13 < max) {	/* ~ saturation < 20/255: near grey */
			grey_sum += (uint32_t)((r * 77 + g * 150 + b * 29) >> 8);
			grey_n++;
			continue;
		}
		/*
		 * A 12-bin hue histogram, 30 degrees a bin. The bin is found
		 * by comparing a channel difference with d, using only
		 * multiply and compare: the inner loop must not divide, as
		 * the target CPU has no fast integer divide.
		 */
		if (max == r) {
			if (g >= b)	/* hue 0..60: bin 0, then 1 */
				bin = (g - b) * 2 < d ? 0 : 1;
			else		/* hue 300..360: bin 10, then 11 */
				bin = (b - g) * 2 < d ? 11 : 10;
		} else if (max == g) {
			if (b >= r)	/* hue 120..180: bin 4, then 5 */
				bin = (b - r) * 2 < d ? 4 : 5;
			else		/* hue 60..120: bin 2 (low), 3 (high) */
				bin = (r - b) * 2 < d ? 3 : 2;
		} else {
			if (r >= g)	/* hue 240..300: bin 8, then 9 */
				bin = (r - g) * 2 < d ? 8 : 9;
			else		/* hue 180..240: bin 6 (low), 7 (high) */
				bin = (g - r) * 2 < d ? 7 : 6;
		}
		/* chroma is saturation times brightness: a large, vivid area
		 * outweighs a small or washed-out one without a divide */
		wgt = (uint32_t)d;
		hist[bin] += wgt;
		wsr[bin] += (uint32_t)r * wgt;
		wsg[bin] += (uint32_t)g * wgt;
		wsb[bin] += (uint32_t)b * wgt;
		sat_px++;
	}
	for (i = 0; i < NBINS; i++)
		if (best < 0 || hist[i] > hist[best])
			best = i;

	/* under ~3% saturated pixels the picture is essentially grey */
	if (best < 0 || sat_px * 100 < (uint32_t)n * 3) {
		int lum = grey_n > 0 ? (int)(grey_sum / (uint32_t)grey_n) : 128;
		int v = lum < 60 ? 60 : (lum > 200 ? 200 : lum);

		*out = pack565(v, v, v);
		return 1;
	}
	{
		int r = (int)(wsr[best] / hist[best]);
		int g = (int)(wsg[best] / hist[best]);
		int b = (int)(wsb[best] / hist[best]);
		int hh, ss, vv, nr, ng, nb;

		rgb2hsv(r, g, b, &hh, &ss, &vv);
		/* tasteful plastic, not a neon sign and not a muddy smear */
		if (ss < 70)
			ss = 70;
		if (ss > 185)
			ss = 185;
		if (vv < 85)
			vv = 85;
		if (vv > 205)
			vv = 205;
		hsv2rgb(hh, ss, vv, &nr, &ng, &nb);
		*out = pack565(nr, ng, nb);
	}
	return 1;
}

/*
 * Slightly desaturated colours that read as coloured plastic rather than as
 * glowing pixels. The constants are RGB565, so they are chosen by what the
 * hardware expands them back to (shown in the comments), not by their raw
 * bits: a neutral grey needs r == g == b after expansion, otherwise a
 * one-step channel bias becomes a visible tint.
 */
const uint16_t tint_presets[TINT_NPRESETS] = {
	0x2104,	/* black  ( 33,  32,  33) neutral dark grey */
	0xEF5C,	/* white  (239, 235, 231) very slightly warm off-white */
	0xB9C7,	/* red    (189,  56,  57) */
	0xCBC6,	/* orange (206, 121,  49) */
	0xCD88,	/* yellow (206, 178,  66) */
	0x54AA,	/* green  ( 82, 150,  82) */
	0x3CB2,	/* teal   ( 57, 150, 148) */
	0x4376,	/* blue   ( 66, 109, 181) */
	0x7AD4,	/* purple (123,  89, 165) */
	0xC3D2,	/* pink   (198, 121, 148) */
	0xC52A,	/* gold   (198, 166,  82) */
	0x6B8E,	/* smoke  (107, 113, 115) neutral translucent grey */
};

const char *const tint_preset_names[TINT_NPRESETS] = {
	N_("Black"), N_("White"), N_("Red"), N_("Orange"), N_("Yellow"),
	N_("Green"), N_("Teal"), N_("Blue"), N_("Purple"), N_("Pink"),
	N_("Gold"), N_("Smoke"),
};
