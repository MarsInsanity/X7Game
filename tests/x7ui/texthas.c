// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * texthas - gfx_text_has() at the exact size (tests/x7ui, fix3 V8).
 * clockpick asks gfx_text_has(48, buf) to choose the clock's big AM/PM
 * (clockpick.c): the answer must come from the size's own glyphs. The
 * Arabic, Japanese, Chinese and Thai tables are baked at the UI sizes
 * (12..24) only, so the nearest-size fallback of cjk_glyph() would hand
 * back the 24 px glyph and the translated AM/PM would be drawn on the
 * 48 px baseline, about 10 px low. The Latin AM/PM and the digits stay
 * at 48 (Roboto has them), and drawing still falls back to the nearest
 * size: nothing but the answer to gfx_text_has() changes.
 *
 *   X7FE_ROOT=<tree with the fonts> texthas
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

static const char ar_am[] = "\xd8\xb5";		/* ص, the Arabic AM */
static const char ja_am[] = "\xe5\x8d\x88\xe5\x89\x8d";	/* 午前 */
static const char ja_pm[] = "\xe5\x8d\x88\xe5\xbe\x8c";	/* 午後 */
static const char zh_am[] = "\xe4\xb8\x8a\xe5\x8d\x88";	/* 上午 */
static const char zh_pm[] = "\xe4\xb8\x8b\xe5\x8d\x88";	/* 下午 */
static const char th_ka[] = "\xe0\xb8\x81";	/* ก, a Thai consonant */

int main(void)
{
	struct cjk_glyph g;

	if (gfx_alloc()) {
		ck("gfx_alloc", 0);
		return 1;
	}
	cjk_open();
	ck("every glyph table is mapped", cjk_loaded() == 15);

	/* Roboto's 48 px font has the Latin and the digits: clockpick's
	 * big branch stays theirs */
	ck("gfx_text_has(48): Latin AM/PM and digits are there",
	   gfx_text_has(48, "AM") && gfx_text_has(48, "PM") &&
	   gfx_text_has(48, "10") && gfx_text_has(48, "10:30"));
	ck("gfx_text_has(24): the Latin AM/PM are there too",
	   gfx_text_has(24, "AM") && gfx_text_has(24, "PM"));

	/* no table is baked at 48 px: the translated AM/PM must say so,
	 * so clockpick takes the 24 px branch (clockpick.c) */
	ck("gfx_text_has(48): the Arabic AM is not there (no 48 px size)",
	   !gfx_text_has(48, ar_am));
	ck("gfx_text_has(48): the Japanese AM/PM are not there",
	   !gfx_text_has(48, ja_am) && !gfx_text_has(48, ja_pm));
	ck("gfx_text_has(48): the Chinese AM/PM are not there",
	   !gfx_text_has(48, zh_am) && !gfx_text_has(48, zh_pm));
	ck("gfx_text_has(48): the Thai consonant is not there",
	   !gfx_text_has(48, th_ka));

	/* at the sizes they are baked at, they are still there */
	ck("gfx_text_has(24): the translated AM/PM are there",
	   gfx_text_has(24, ar_am) && gfx_text_has(24, ja_am) &&
	   gfx_text_has(24, ja_pm) && gfx_text_has(24, zh_am) &&
	   gfx_text_has(24, zh_pm) && gfx_text_has(24, th_ka));

	/* drawing keeps the nearest-size fallback: a size no table was
	 * baked at still draws its nearest glyph */
	ck("cjk_glyph(13) still falls back to the nearest size",
	   cjk_glyph(13, 0x0E01, &g));
	ck("gfx_text_width(15) still measures Thai text", 
	   gfx_text_width(15, "\xe0\xb8\x81") > 0);

	return fails ? 1 : 0;
}
