// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * cjkfont - the Chinese, Japanese, Arabic and Thai glyphs: four tables
 * baked from Noto Sans SC, Noto Sans JP, Noto Sans Arabic and Noto Sans
 * Thai (tools/i18n/mkfont_cjk.py), each with the characters of its
 * language's UI at every text size and, for the Chinese and Japanese
 * ones, the common set for game names (GB2312 level 1 / JIS X 0208 level
 * 1, with their symbols, full-width letters and kana) at 16 and 20 px.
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
 *
 * A fourth, NotoSansThai.x7f, holds the Thai block U+0E01..U+0E5B (the
 * letters, the vowels, the tone marks and punctuation) at every UI size,
 * baked from each code point's own glyph, without shaping: a Thai code
 * point is looked up there alone. The marks carry the font's zero advance
 * and its negative bearing, so they land over the consonant drawn before
 * them. The table holds a second copy of each mark that lands on an
 * upper vowel -- the tone marks U+0E48..U+0E4B and THANTHAT U+0E4C (it
 * follows one in สิทธิ์) -- at cp + CJK_RAISED, the same coverage bytes
 * and zero advance with its yoff lifted by the upper vowel's height
 * (mkfont_cjk.py --raised): gfx.c draws that copy when the mark follows
 * an upper mark (U+0E31, U+0E34..U+0E37,
 * U+0E47) or another raised mark, so two marks of one syllable stack, while
 * a mark straight over a consonant keeps the normal one.
 */
#ifndef X7_CJKFONT_H
#define X7_CJKFONT_H

#include <stdint.h>

#define CJK_DIR		"/usr/share/x7game/frontend/fonts"

/* Where the tables hold a mark's raised copy: cp + CJK_RAISED, a private
 * use plane nothing draws (mkfont_cjk.py --raised) */
#define CJK_RAISED	0xF0000

/* a glyph as font_roboto.h's struct x7_glyph, with its coverage bytes */
struct cjk_glyph {
	uint32_t off;		/* first byte in alpha */
	int w, h, xoff, yoff;	/* bitmap; top-left from the pen on the
				   baseline */
	int adv;		/* 1/64 px */
	const uint8_t *alpha;
};

/* map all the tables now. Not needed: a table is opened when a glyph is
 * asked of it for the first time. For the apps' library, whose program may
 * not see the files later. A table's header is checked when it is opened,
 * and every record found on its own */
void cjk_open(void);
/* the Japanese table first (the UI is Japanese), else the Chinese one */
void cjk_prefer_jp(int on);
/* the glyph of cp at the pixel size of a text size's font (12, 15, 16,
 * 20, 24), or at the nearest size that has it (a 15 px description shows
 * the 16 px glyph of a character baked for game names only). 1 found */
int  cjk_glyph(int size, int cp, struct cjk_glyph *g);
/* The Thai marks a second mark may sit above: the upper vowels U+0E31 and
 * U+0E34..U+0E37 and the tone mark U+0E47 */
int  cjk_thai_upper(int cp);
/* the Thai marks the table holds a raised copy of: the tones 0E48..0E4B
 * and THANTHAT 0E4C */
int  cjk_thai_raised(int cp);
/* that copy (cjkfont.h's CJK_RAISED): the mark lifted by the upper vowel's
 * height, the same bitmap and the same zero advance; 1 found */
int  cjk_glyph_raised(int size, int cp, struct cjk_glyph *g);
/* the glyph of cp at the size asked for and at no other (gfx_text_has):
 * 0 when this size was not baked, where cjk_glyph() would take the
 * nearest one */
int  cjk_glyph_exact(int size, int cp, struct cjk_glyph *g);
/* the tables open by now, for the tests: 1 SC, 2 JP, 4 Arabic, 8 Thai,
 * or'ed */
int  cjk_loaded(void);

#endif
