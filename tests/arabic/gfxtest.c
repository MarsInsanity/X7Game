// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * gfxtest - Arabic text as the frontend draws it (gfx.c, cjkfont.c,
 * textshape.c) and the layout helpers (mirror.c): what is drawn is where
 * the measure says, Latin text is drawn exactly as before in either UI
 * direction, cuts and line breaks fit, and a sample sheet in both themes.
 *
 *   X7FE_ROOT=<tree with the fonts> gfxtest OUTDIR
 *
 * Prints "ok: ..." / "FAIL: ..." lines; exit 1 on a failure.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cjkfont.h"
#include "games.h"
#include "gfx.h"
#include "i18n.h"
#include "icons.h"
#include "input.h"
#include "mirror.h"
#include "theme.h"

static int fails;
static int rtl_ui;

/* the frontend's (games.c): a path under X7FE_ROOT */
void path_of(char *dst, size_t n, const char *path)
{
	const char *root = getenv("X7FE_ROOT");

	snprintf(dst, n, "%s%s", root ? root : "", path);
}

/* i18n.c's: here the test decides */
int i18n_rtl(void)
{
	return rtl_ui;
}

static void ui(int rtl)
{
	rtl_ui = rtl;
	gfx_text_set_rtl(rtl);
}

static void ck(const char *msg, int ok)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", msg);
	if (!ok)
		fails++;
}

static void clear(uint16_t c)
{
	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, 0, 640, 480, c);
}

/* the columns painted (not 0) in rows y0..y1: [*x0, *x1) */
static void extent(int y0, int y1, int *x0, int *x1)
{
	int x, y;

	*x0 = 640;
	*x1 = 0;
	for (y = y0; y < y1; y++)
		for (x = 0; x < 640; x++)
			if (gfx_hi[y][x]) {
				if (x < *x0)
					*x0 = x;
				if (x + 1 > *x1)
					*x1 = x + 1;
			}
}

static void save_ppm(const char *dir, const char *name)
{
	char path[512];
	FILE *f;
	int x, y;

	snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
	f = fopen(path, "wb");
	ck(path, f != NULL);
	if (!f)
		return;
	fprintf(f, "P6\n640 480\n255\n");
	for (y = 0; y < 480; y++)
		for (x = 0; x < 640; x++) {
			uint16_t p = gfx_hi[y][x];
			unsigned char rgb[3] = {
				(unsigned char)((p >> 11) << 3),
				(unsigned char)(((p >> 5) & 63) << 2),
				(unsigned char)((p & 31) << 3) };

			fwrite(rgb, 1, 3, f);
		}
	fclose(f);
}

static const char *const samples[] = {
	"\xd8\xa7\xd9\x84\xd8\xa5\xd8\xb9\xd8\xaf\xd8\xa7\xd8\xaf\xd8\xa7\xd8"
	"\xaa",					/* الإعدادات */
	"\xd9\x84\xd8\xa7",			/* لا */
	"\xd8\xa5\xd8\xb5\xd8\xaf\xd8\xa7\xd8\xb1 X7 Game 2.0 \xd8\xac\xd8\xa7"
	"\xd9\x87\xd8\xb2",			/* إصدار X7 Game 2.0 جاهز */
	"\xd8\xa7\xd9\x84\xd9\x88\xd8\xb6\xd8\xb9 \xd8\xa7\xd9\x84\xd8\xaf\xd8"
	"\xa7\xd9\x83\xd9\x86\xd8\x8c \xd8\xa7\xd9\x84\xd8\xb3\xd9\x83\xd9\x88"
	"\xd9\x86\xd8\x8c \xd8\xa7\xd9\x84\xd8\xb3\xd8\xb7\xd9\x88\xd8\xb9",
						/* الوضع الداكن، السكون، السطوع */
	"(\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7) 25%",	/* (مرحبا) 25% */
	"\xe2\x80\x8f" "FN (\xd9\x86\xd9\x82\xd8\xb1\xd8\xa9)",	/* RLM FN (نقرة) */
};
#define NSAMPLES	((int)(sizeof(samples) / sizeof(samples[0])))
static const int sizes[] = { 12, 15, 16, 20, 24 };

/* a paragraph: لا توجد ألعاب على البطاقة. انسخ كل لعبة إلى مجلد نظامها
 * على بطاقة SD. */
static const char para[] =
	"\xd9\x84\xd8\xa7 \xd8\xaa\xd9\x88\xd8\xac\xd8\xaf \xd8\xa3\xd9\x84"
	"\xd8\xb9\xd8\xa7\xd8\xa8 \xd8\xb9\xd9\x84\xd9\x89 \xd8\xa7\xd9\x84"
	"\xd8\xa8\xd8\xb7\xd8\xa7\xd9\x82\xd8\xa9. \xd8\xa7\xd9\x86\xd8\xb3"
	"\xd8\xae \xd9\x83\xd9\x84 \xd9\x84\xd8\xb9\xd8\xa8\xd8\xa9 \xd8\xa5"
	"\xd9\x84\xd9\x89 \xd9\x85\xd8\xac\xd9\x84\xd8\xaf \xd9\x86\xd8\xb8"
	"\xd8\xa7\xd9\x85\xd9\x87\xd8\xa7 \xd8\xb9\xd9\x84\xd9\x89 \xd8\xa8"
	"\xd8\xb7\xd8\xa7\xd9\x82\xd8\xa9 SD.";

/* drawn where measured: gfx_text from x, gfx_text_right to right (a
 * glyph may stick out of its advance by a pixel or two) */
static void test_measure(void)
{
	int s, k, bad = 0, x0, x1, w;
	char msg[160];

	for (k = 0; k < NSAMPLES; k++)
		for (s = 0; s < (int)(sizeof(sizes) / sizeof(sizes[0])); s++) {
			w = gfx_text_width(sizes[s], samples[k]);
			clear(0);
			gfx_text(100, 100, sizes[s], 0xFFFF, samples[k]);
			extent(90, 140, &x0, &x1);
			if (x0 < 100 - 3 || x1 > 100 + w + 3 ||
			    x1 - x0 < w - 8) {
				printf("   %d px: left %d..%d, measured %d\n",
				       sizes[s], x0, x1, w);
				bad++;
			}
			clear(0);
			gfx_text_right(540, 100, sizes[s], 0xFFFF, samples[k]);
			extent(90, 140, &x0, &x1);
			if (x1 > 540 + 3 || x0 < 540 - w - 3)
				bad++;
		}
	snprintf(msg, sizeof(msg), "Arabic and mixed text is drawn where "
		 "it is measured (%d strings x 5 sizes, left and right)",
		 NSAMPLES);
	ck(msg, !bad);
}

/* Latin text in a right-to-left UI goes through the bidi order: the
 * pixels must be those of the plain path */
static void test_latin_same(void)
{
	static uint16_t a[480][640];
	static const char *const latin[] = {
		"Settings 2.0 (beta) - X7 Game", "R36SX (V2.7 protected boot)",
		"FN + left / right", "Size: 12.5 MB", "\xc2\xab" "Caf\xc3\xa9"
		"\xc2\xbb \xd0\x98\xd0\xb3\xd1\x80\xd0\xb0",
	};
	int k, same = 1;

	for (k = 0; k < (int)(sizeof(latin) / sizeof(latin[0])); k++) {
		int w0, w1;

		ui(0);
		w0 = gfx_text_width(20, latin[k]);
		clear(0);
		gfx_text(20, 100, 20, 0xFFFF, latin[k]);
		memcpy(a, gfx_hi, sizeof(a));
		ui(1);
		w1 = gfx_text_width(20, latin[k]);
		clear(0);
		gfx_text(20, 100, 20, 0xFFFF, latin[k]);
		if (memcmp(a, gfx_hi, sizeof(a)) || w0 != w1)
			same = 0;
	}
	ck("Latin text: the same pixels and width in either UI direction",
	   same);
}

static void test_has_and_fit(void)
{
	char out[256];
	int w, k, ok = 1;

	ui(1);
	ck("every sample has its glyphs (the Arabic table is mapped)",
	   (cjk_loaded() & 4) && gfx_text_has(20, samples[0]) &&
	   gfx_text_has(12, samples[3]) && gfx_text_has(24, samples[5]));
	ck("Hebrew is not baked: gfx_text_has says so",
	   !gfx_text_has(20, "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d"));
	ui(0);
	w = gfx_text_width(20, samples[0]);
	ui(1);
	ck("Arabic is shaped in a left-to-right UI too (game names)",
	   w == gfx_text_width(20, samples[0]) && w > 0);

	for (k = 60; k <= 400; k += 34) {
		gfx_text_fit(out, sizeof(out), 16, k, para);
		if (gfx_text_width(16, out) > k ||
		    strncmp(out, para, strlen(out) - 3) ||
		    strcmp(out + strlen(out) - 3, "..."))
			ok = 0;
	}
	ck("gfx_text_fit: an Arabic cut fits (60..400 px), ends in \"...\", "
	   "whole characters", ok);
	gfx_text_fit(out, 8, 16, 300, para);
	ck("gfx_text_fit: a small buffer still gets whole characters",
	   strlen(out) < 8 && !strcmp(out + strlen(out) - 3, "...") &&
	   !strncmp(out, para, strlen(out) - 3));
}

static void test_lines(void)
{
	const char *s = para, *next;
	char joined[512] = "";
	int n = 0, ok = 1, x0, x1;

	ui(1);
	while (*s) {
		size_t len = gfx_text_line(16, 200, s, &next);
		char line[256];

		memcpy(line, s, len);
		line[len] = 0;
		if (gfx_text_width(16, line) > 200 || !len)
			ok = 0;
		if (n++)
			strcat(joined, " ");
		strncat(joined, line, sizeof(joined) - strlen(joined) - 1);
		s = next;
	}
	ck("gfx_text_line: the Arabic lines fit 200 px and keep every word",
	   ok && n >= 3 && !strcmp(joined, para));

	clear(0);
	gfx_text_para(40, 100, 16, 22, 300, 0xFFFF, para);
	ok = 1;
	for (n = 0; n < 2; n++) {
		extent(100 + 22 * n, 100 + 22 * n + 22, &x0, &x1);
		if (x1 < 340 - 3 || x1 > 340 + 3 || x0 < 40 - 3)
			ok = 0;
	}
	ck("gfx_text_para: a right-to-left paragraph's lines end at its "
	   "right edge", ok);
}

static void test_mirror(void)
{
	int x0, x1, y, x, ok = 1;

	ui(0);
	ck("mirror.h, left-to-right UI: the identity",
	   rtl_x(10, 100) == 10 && rtl_px(30) == 30 &&
	   rtl_key(K_LEFT) == K_LEFT && rtl_dir(1) == 1 &&
	   rtl_x_in(10, 20, 100, 300) == 10);
	ui(1);
	ck("mirror.h, right-to-left UI: boxes, points, keys and arrows "
	   "mirror", rtl_x(10, 100) == 530 && rtl_px(30) == 610 &&
	   rtl_key(K_LEFT) == K_RIGHT && rtl_key(K_RIGHT) == K_LEFT &&
	   rtl_key(K_UP) == K_UP && rtl_dir(1) == -1 && rtl_dir(0) == 1 &&
	   rtl_x_in(110, 20, 100, 300) == 270);
	clear(0);
	rtl_text_start(30, 100, 20, 0xFFFF, samples[0]);
	extent(90, 140, &x0, &x1);
	ck("rtl_text_start: right to left, the text starts at the mirrored "
	   "x (its right edge at 610)", x1 >= 607 && x1 <= 613);
	clear(0);
	rtl_text_end(600, 100, 20, 0xFFFF, samples[0]);
	extent(90, 140, &x0, &x1);
	ck("rtl_text_end: right to left, the text ends at the mirrored x "
	   "(its left edge at 40)", x0 >= 37 && x0 <= 43);

	/* the flipped chevron is the plain one turned round */
	{
		static uint16_t a[480][640];
		int w = icon_width(ICON_CHEVRON, 24);

		ui(0);
		clear(0);
		rtl_icon(ICON_CHEVRON, 100, 100, 24, 0xFFFF, 1);
		memcpy(a, gfx_hi, sizeof(a));
		ui(1);
		clear(0);
		rtl_icon(ICON_CHEVRON, 100, 100, 24, 0xFFFF, 1);
		for (y = 100; y < 124; y++)
			for (x = 100; x < 100 + w; x++)
				if (a[y][x] != gfx_hi[y][640 - 1 - x])
					ok = 0;
		ck("rtl_icon: a directional icon is mirrored in place", ok && w);
	}
}

/* measured = drawn to the pixel: the width gfx_text_width() gives and
 * the pen's travel of gfx_text(), in both UI directions, with brackets
 * alone and unbalanced (mirrored on a right-to-left level) */
static void test_exact(void)
{
	static const char *const br[] = {
		"(", ")", "((", "a(", "<", ">", "\xe2\x80\xb9", "\xe2\x80\xba",
		"\xe2\x80\xb9 \xd8\xb1\xd8\xac\xd9\x88\xd8\xb9",  /* ‹ رجوع */
		"\xd8\xa8(", "(\xd8\xa8", "\xd8\xa8 <", "[x", "{\xd8\xa8",
		"(\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7",      /* (مرحبا */
		"\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7)",      /* مرحبا) */
		"\xc2\xab\xd8\xa8\xc2\xbb", "-5", "3 / 4", "(3)",
	};
	int u, s, k, bad = 0, n = 0;

	for (u = 0; u < 2; u++) {
		ui(u);
		for (s = 0; s < (int)(sizeof(sizes) / sizeof(sizes[0])); s++) {
			for (k = 0; k < (int)(sizeof(br) / sizeof(br[0])) +
				    NSAMPLES; k++) {
				const char *t = k < (int)(sizeof(br) /
						sizeof(br[0])) ? br[k] :
					samples[k - (int)(sizeof(br) /
							   sizeof(br[0]))];

				gfx_text(10, 100, sizes[s], 0xFFFF, t);
				if (gfx_text_drawn_width() !=
				    gfx_text_width(sizes[s], t)) {
					printf("   %d px, ui %d: %s drawn %d, "
					       "measured %d\n", sizes[s], u, t,
					       gfx_text_drawn_width(),
					       gfx_text_width(sizes[s], t));
					bad++;
				}
				n++;
			}
		}
	}
	printf("%s: measured = drawn to the pixel, brackets alone and "
	       "unbalanced, ‹ › < >, both UIs (%d cases)\n",
	       bad ? "FAIL" : "ok", n);
	if (bad)
		fails++;
}

/* hostile text: whatever comes in, nothing is read or written out of
 * bounds (ASan), measuring matches drawing, cuts and lines hold */
static void hostile_one(const char *t, int *bad)
{
	static char out[16384];
	const char *s = t, *next;
	size_t total = 0, len = strlen(t);
	int lines = 0, w;

	w = gfx_text_width(16, t);
	gfx_text(10, 200, 16, 0xFFFF, t);
	if (gfx_text_drawn_width() != w)
		(*bad)++;
	(void)gfx_text_has(16, t);
	gfx_text_fit(out, 256, 16, 300, t);
	if (gfx_text_width(16, out) > 300 || strlen(out) >= 256)
		(*bad)++;
	gfx_text_fit(out, sizeof(out), 16, 300, t);
	if (gfx_text_width(16, out) > 300 ||
	    (strcmp(out, t) && (strlen(out) < 3 ||
				strcmp(out + strlen(out) - 3, "...") ||
				strncmp(out, t, strlen(out) - 3))))
		(*bad)++;
	while (*s) {
		size_t n = gfx_text_line(16, 300, s, &next);

		if (next <= s || n > (size_t)(next - s)) {
			(*bad)++;
			break;
		}
		if (n < sizeof(out)) {
			memcpy(out, s, n);
			out[n] = 0;
			/* one character wider than the line is all right */
			if (gfx_text_width(16, out) > 300 && n > 4)
				(*bad)++;
		}
		total += (size_t)(next - s);
		s = next;
		if (++lines > (int)len + 1) {
			(*bad)++;
			break;
		}
	}
	if (total != len)
		(*bad)++;
	clear(0);
	gfx_text_para(20, 0, 16, 2, 300, 0xFFFF, t);
}

static void test_hostile(void)
{
	static const char *const broken[] = {
		"\xd8", "\xd9\x84\xd8", "\xe2\x80", "\xf0\x9f", "\xff\xfe\xfd",
		"\xc0\xaf", "\xed\xa0\x80", "\xd8\xa8\xd8 \xd8\xa8\x80\x80",
		"\xe2\x80\x8f", "\xe2\x80\x8d\xe2\x80\x8c", "a\xd9\x8e\xd9\x8e",
		"(((((((", ")))))", "\xd8\xa8 \xff (\xd8\xa8", "\x01\x02\x7f",
	};
	static char big[5][16000];
	int u, k, bad = 0, i;

	/* > 640 characters: Arabic words, one Arabic word, Latin words,
	 * Latin with no space, broken bytes among Arabic */
	for (i = 0; i < 1500; i++)
		memcpy(big[0] + 7 * i, "\xd8\xa8\xd9\x8a\xd8\xaa ", 7);
	for (i = 0; i < 3000; i++)
		memcpy(big[1] + 2 * i, "\xd8\xa8", 2);
	for (i = 0; i < 2000; i++)
		memcpy(big[2] + 5 * i, "word ", 5);
	memset(big[3], 'x', 5000);
	for (i = 0; i < 2000; i++)
		memcpy(big[4] + 4 * i, "\xd8\xa8\xff ", 4);
	for (u = 0; u < 2; u++) {
		ui(u);
		for (k = 0; k < (int)(sizeof(broken) / sizeof(broken[0])); k++)
			hostile_one(broken[k], &bad);
		for (k = 0; k < 5; k++)
			hostile_one(big[k], &bad);
	}
	ck("hostile text (broken and cut UTF-8, joiners alone, > 640 "
	   "characters, both UIs): measured = drawn, cuts fit, lines keep "
	   "every byte", !bad);
}

/* the sample sheet: every size, the mixed strings, a cut, a paragraph,
 * in one theme */
static void sheet(const char *dir, const char *name,
		  const struct palette *p)
{
	char out[256];
	int y = 12, k, s;

	ui(1);
	clear(p->bg);
	for (s = 0; s < (int)(sizeof(sizes) / sizeof(sizes[0])); s++) {
		gfx_text_right(628, y, sizes[s], p->ink, samples[0]);
		gfx_text(12, y, sizes[s], p->ink2, samples[2]);
		y += sizes[s] + 10;
	}
	for (k = 1; k < NSAMPLES; k++) {
		if (k == 2)
			continue;
		gfx_text_right(628, y, 20, p->ink, samples[k]);
		y += 30;
	}
	gfx_text_fit(out, sizeof(out), 16, 240, para);
	gfx_fill(388, y - 2, 240, 24, p->surface);
	gfx_text_right(628, y, 16, p->ink, out);
	y += 34;
	gfx_text_para(328, y, 16, 24, 300, p->ink, para);
	ui(0);
	gfx_text(12, 440, 16, p->ink2, "LTR UI: X7 Game 2.0 \xd9\x84\xd8\xa7 "
		 "(\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7) end");
	save_ppm(dir, name);
}

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : ".";

	if (gfx_alloc()) {
		ck("gfx_alloc", 0);
		return 1;
	}
	cjk_open();
	ck("the Arabic glyph table is mapped", cjk_loaded() & 4);
	test_measure();
	test_latin_same();
	test_has_and_fit();
	test_lines();
	test_mirror();
	test_exact();
	test_hostile();
	sheet(dir, "AR-sheet-light", &pal_light);
	sheet(dir, "AR-sheet-dark", &pal_dark);
	return fails ? 1 : 0;
}
