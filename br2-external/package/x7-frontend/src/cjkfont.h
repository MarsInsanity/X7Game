// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * cjkfont - the Chinese and Japanese glyphs: two tables baked from Noto
 * Sans SC and Noto Sans JP (tools/i18n/mkfont_cjk.py), each with the
 * characters of its language's UI at every text size and the common set
 * for game names (GB2312 level 1 / JIS X 0208 level 1, with their
 * symbols, full-width letters and kana) at 16 and 20 px.
 *
 * The files are mapped read-only, not copied: their pages are file-backed
 * and the kernel can drop them when the emulators need the memory. A
 * table that is missing or does not hold together is left out, and its
 * characters show as '?' (as every non-Latin character did before).
 *
 * gfx.c asks here for what Roboto does not draw. The UI language decides
 * which table is asked first: Japanese takes the JP shapes, every other
 * language the SC ones, the other table filling in what the first lacks.
 *
 * A third table in the same format, NotoSansArabic.x7f, holds the Arabic
 * glyphs textshape.c's shaping draws (the contextual forms and lam-alef
 * ligatures of Modern Standard Arabic, Arabic punctuation) at every UI
 * size: an Arabic code point is looked up there alone.
 */
#ifndef X7_CJKFONT_H
#define X7_CJKFONT_H

#include <stdint.h>

#define CJK_DIR		"/usr/share/x7game/frontend/fonts"

/* a glyph as font_roboto.h's struct x7_glyph, with its coverage bytes */
struct cjk_glyph {
	uint32_t off;		/* first byte in alpha */
	int w, h, xoff, yoff;	/* bitmap; top-left from the pen on the
				   baseline */
	int adv;		/* 1/64 px */
	const uint8_t *alpha;
};

/* map the tables (once, at start): their headers are checked, and every
 * record found is checked on its own */
void cjk_open(void);
/* after the first frame: every record of the tables walked once; a
 * table with a broken one is left out */
void cjk_verify(void);
/* the Japanese table first (the UI is Japanese), else the Chinese one */
void cjk_prefer_jp(int on);
/* the glyph of cp at the pixel size of a text size's font (12, 15, 16,
 * 20, 24), or at the nearest size that has it (a 15 px description shows
 * the 16 px glyph of a character baked for game names only). 1 found */
int  cjk_glyph(int size, int cp, struct cjk_glyph *g);
/* the tables mapped, for the tests: 1 SC, 2 JP, 4 Arabic, or'ed */
int  cjk_loaded(void);

#endif
