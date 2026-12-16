// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * thaitest - Thai text as the frontend draws it (gfx.c, cjkfont.c): a tone
 * mark after an upper vowel takes the raised copy the table holds
 * (mkfont_cjk.py --raised), so the tone's ink is strictly above the
 * vowel's; a mark straight over a consonant, or after a vowel below the
 * base, keeps the normal copy, in the band it always had. The tone is a
 * zero advance, so measuring and the drawn width do not change.
 *
 *   X7FE_ROOT=<tree with the fonts> thaitest OUTDIR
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
#include "theme.h"

static int fails;

/* the frontend's (games.c): a path under X7FE_ROOT */
void path_of(char *dst, size_t n, const char *path)
{
	const char *root = getenv("X7FE_ROOT");

	snprintf(dst, n, "%s%s", root ? root : "", path);
}

/* i18n.c's: a left-to-right UI (mirror.c asks) */
int i18n_rtl(void)
{
	return 0;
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

/* the rows of a 480-row frame that have ink, 1 each */
static void rows_of(const char *s, int size, uint8_t *rows)
{
	int x, y;

	clear(0);
	gfx_text(10, 120, size, 0xFFFF, s);
	for (y = 0; y < 480; y++) {
		rows[y] = 0;
		for (x = 0; x < 640; x++)
			if (gfx_hi[y][x]) {
				rows[y] = 1;
				break;
			}
	}
}

/* the first and the last row set (both -1 when none is) */
static void span(const uint8_t *rows, int *y0, int *y1)
{
	int y;

	*y0 = *y1 = -1;
	for (y = 0; y < 480; y++)
		if (rows[y]) {
			if (*y0 < 0)
				*y0 = y;
			*y1 = y;
		}
}

/* a word: the full text; the same without its first tone; the base with
 * the vowel under that tone (and nothing else), and the base alone: the
 * rows one has and the other not are that mark's ink. upper: the vowel
 * is an upper vowel (the below vowel of "pum" has no claim on the band
 * above the base). */
static const struct {
	const char *name, *full, *notone, *stack, *base;
	int upper;
} words[] = {
	{ "thi", "\xe0\xb8\x97\xe0\xb8\xb5\xe0\xb9\x88",
	  "\xe0\xb8\x97\xe0\xb8\xb5", "\xe0\xb8\x97\xe0\xb8\xb5",
	  "\xe0\xb8\x97", 1 },
	{ "ni", "\xe0\xb8\x99\xe0\xb8\xb5\xe0\xb9\x88",
	  "\xe0\xb8\x99\xe0\xb8\xb5", "\xe0\xb8\x99\xe0\xb8\xb5",
	  "\xe0\xb8\x99", 1 },
	{ "khuen", "\xe0\xb8\x82\xe0\xb8\xb6\xe0\xb9\x89",
	  "\xe0\xb8\x82\xe0\xb8\xb6", "\xe0\xb8\x82\xe0\xb8\xb6",
	  "\xe0\xb8\x82", 1 },
	{ "tang khah", "\xe0\xb8\x95\xe0\xb8\xb1\xe0\xb9\x89\xe0\xb8\x87"
	  "\xe0\xb8\x84\xe0\xb9\x88\xe0\xb8\xb2",
	  "\xe0\xb8\x95\xe0\xb8\xb1\xe0\xb8\x87\xe0\xb8\x84\xe0\xb9\x88"
	  "\xe0\xb8\xb2", "\xe0\xb8\x95\xe0\xb8\xb1", "\xe0\xb8\x95", 1 },
	{ "sue", "\xe0\xb8\x8b\xe0\xb8\xb7\xe0\xb9\x89\xe0\xb8\xad",
	  "\xe0\xb8\x8b\xe0\xb8\xb7\xe0\xb8\xad", "\xe0\xb8\x8b\xe0\xb8\xb7",
	  "\xe0\xb8\x8b", 1 },
	/* THANTHAT after SARA I, as in สิทธิ์ (App permissions) */
	{ "sit", "\xe0\xb8\x97\xe0\xb8\xb4\xe0\xb9\x8c",
	  "\xe0\xb8\x97\xe0\xb8\xb4", "\xe0\xb8\x97\xe0\xb8\xb4",
	  "\xe0\xb8\x97", 1 },
	{ "pum", "\xe0\xb8\x9b\xe0\xb8\xb8\xe0\xb9\x88\xe0\xb8\xa1",
	  "\xe0\xb8\x9b\xe0\xb8\xb8\xe0\xb8\xa1", "\xe0\xb8\x9b\xe0\xb8\xb8",
	  "\xe0\xb8\x9b", 0 },
	{ "ko (one mark)", "\xe0\xb8\x81\xe0\xb9\x88", "\xe0\xb8\x81",
	  "\xe0\xb8\x81", "\xe0\xb8\x81", 0 },
};
#define NWORDS	((int)(sizeof(words) / sizeof(words[0])))
static const int sizes[] = { 12, 15, 16, 20, 24 };
#define NSIZES	((int)(sizeof(sizes) / sizeof(sizes[0])))

/* The stack: the tone's rows strictly above the upper vowel's, the base's
 * rows below them both; the single mark keeps the band it had. */
static void test_stack(void)
{
	uint8_t full[480], notone[480], stack[480], base[480], tone[480];
	uint8_t up[480];
	int s, k, y, n = 0, bad = 0, badw = 0;
	char msg[200];

	for (s = 0; s < NSIZES; s++) {
		int size = sizes[s];
		int nt0, nt1;

		/* the normal tone's band, one mark over a consonant */
		rows_of(words[NWORDS - 1].full, size, full);
		rows_of(words[NWORDS - 1].base, size, base);
		for (y = 0; y < 480; y++)
			tone[y] = full[y] && !base[y];
		span(tone, &nt0, &nt1);
		printf("  %2d px: one mark over a consonant: tone y %d..%d\n",
		       size, nt0, nt1);
		for (k = 0; k < NWORDS - 1; k++) {
			int t0, t1, u0, u1, b0, b1;

			rows_of(words[k].full, size, full);
			rows_of(words[k].notone, size, notone);
			rows_of(words[k].stack, size, stack);
			rows_of(words[k].base, size, base);
			for (y = 0; y < 480; y++) {
				tone[y] = full[y] && !notone[y];
				up[y] = stack[y] && !base[y];
			}
			span(tone, &t0, &t1);
			span(up, &u0, &u1);
			span(base, &b0, &b1);
			printf("  %2d px: %-14s tone y %3d..%3d, %s y %3d..%3d, "
			       "the rest y %3d..%3d\n", size, words[k].name,
			       t0, t1, words[k].upper ? "vowel" : "below",
			       u0, u1, b0, b1);
			n++;
			if (t0 < 0 || u0 < 0) {
				printf("   no ink for the tone or the vowel\n");
				bad++;
				continue;
			}
			if (words[k].upper) {
				/* strictly above: the tone's last row is
				 * above the vowel's first */
				if (t1 >= u0)
					bad++;
				/* and lifted: above the band of the same mark
				 * straight over a consonant */
				if (t0 >= nt0)
					bad++;
			} else {
				/* a mark after a below vowel: the band it
				 * always had, never lifted */
				if (t0 != nt0)
					bad++;
				/* and the below vowel's ink under the base */
				if (u0 <= b1)
					bad++;
			}
			/* the tone is a zero advance: the same width */
			if (gfx_text_width(size, words[k].full) !=
			    gfx_text_width(size, words[k].notone))
				badw++;
			/* measured = drawn */
			gfx_text(10, 120, size, 0xFFFF, words[k].full);
			if (gfx_text_drawn_width() !=
			    gfx_text_width(size, words[k].full))
				badw++;
		}
	}
	snprintf(msg, sizeof(msg),
		 "a tone after an upper vowel is drawn strictly above it "
		 "(%d words x 5 sizes); a mark over a consonant or after a "
		 "below vowel stays in its band", n);
	ck(msg, !bad);
	ck("the tone keeps its zero advance: the width and the drawn width "
	   "are those without it (all sizes, all words)", !badw);
}

/* every tone mark has its raised copy at every size, same bitmap, same
 * zero advance, only yoff lifted; the predicate sets are the table's */
static void test_copies(void)
{
	static const int tones[] = {
		0x0E48, 0x0E49, 0x0E4A, 0x0E4B, 0x0E4C
	};
	int s, k, ok = 1, pred = 1;

	for (s = 0; s < NSIZES; s++)
		for (k = 0; k < (int)(sizeof(tones) / sizeof(tones[0])); k++) {
			struct cjk_glyph n, r;

			if (!cjk_glyph(sizes[s], tones[k], &n) ||
			    !cjk_glyph_raised(sizes[s], tones[k], &r)) {
				printf("   %d px, U+%04X: no copy\n",
				       sizes[s], tones[k]);
				ok = 0;
				continue;
			}
			if (r.off != n.off || r.w != n.w || r.h != n.h ||
			    r.xoff != n.xoff || r.adv != n.adv || r.adv != 0 ||
			    r.yoff >= n.yoff)
				ok = 0;
		}
	/* the same copy for a size baked at none: the nearest one */
	{
		struct cjk_glyph a, b;

		if (!cjk_glyph_raised(13, 0x0E48, &a) ||
		    !cjk_glyph_raised(12, 0x0E48, &b) || a.yoff != b.yoff)
			ok = 0;
	}
	ck("every raised mark (the four tones and THANTHAT U+0E4C) has a "
	   "raised copy at 12, 15, 16, 20 and 24 px: "
	   "the same bitmap, advance 0, yoff lifted (and the nearest size "
	   "for one not baked)", ok);

	for (k = 0; k < (int)(sizeof(tones) / sizeof(tones[0])); k++)
		if (!cjk_thai_raised(tones[k]))
			pred = 0;
	if (cjk_thai_raised(0x0E47) || cjk_thai_raised(0x0E34) ||
	    cjk_thai_raised('a'))
		pred = 0;
	if (!cjk_thai_upper(0x0E31) || !cjk_thai_upper(0x0E34) ||
	    !cjk_thai_upper(0x0E37) || !cjk_thai_upper(0x0E47) ||
	    cjk_thai_upper(0x0E38) || cjk_thai_upper(0x0E48) ||
	    cjk_thai_upper(0x0E4C) || cjk_thai_upper('a'))
		pred = 0;
	ck("cjk_thai_upper: U+0E31, U+0E34..U+0E37 and U+0E47 alone; "
	   "cjk_thai_raised: the four tones and THANTHAT U+0E4C alone", pred);
}

/* a line drawn in a right-to-left UI goes through the bidi order: the
 * pixels of Thai text alone must be the plain path's, stacked marks
 * included */
static void test_rtl_same(void)
{
	static uint16_t a[480][640];
	int k, same = 1;

	for (k = 0; k < NWORDS; k++) {
		clear(0);
		gfx_text_set_rtl(0);
		gfx_text(20, 120, 20, 0xFFFF, words[k].full);
		memcpy(a, gfx_hi, sizeof(a));
		clear(0);
		gfx_text_set_rtl(1);
		gfx_text(20, 120, 20, 0xFFFF, words[k].full);
		gfx_text_set_rtl(0);
		if (memcmp(a, gfx_hi, sizeof(a)))
			same = 0;
	}
	ck("Thai text in a right-to-left UI: the same pixels (plain path, "
	   "the stack kept)", same);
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

/* the words at every size in one theme: the stacked ones and, last, the
 * single mark for comparison */
static void sheet(const char *dir, const char *name,
		  const struct palette *p)
{
	int y = 10, k, s;

	clear(p->bg);
	for (s = 0; s < NSIZES; s++) {
		for (k = 0; k < NWORDS; k++) {
			gfx_text(10 + ((k & 3) * 150), y, sizes[s], p->ink,
				 words[k].full);
			if ((k & 3) == 3)
				y += sizes[s] + 8;
		}
		y += 8;
	}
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
	ck("the Thai glyph table is mapped", (cjk_loaded() & 8) != 0);
	test_copies();
	test_stack();
	test_rtl_same();
	sheet(dir, "TH-sheet-light", &pal_light);
	sheet(dir, "TH-sheet-dark", &pal_dark);
	return fails ? 1 : 0;
}
