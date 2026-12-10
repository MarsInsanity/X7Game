// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hinttest - the hint line's D-pad pills (hints.c): HINT_DPAD_H "◄►" and
 * HINT_DPAD_V "▲▼", a 34 x 20 pill in the hint-button grey with two
 * triangles in the ink, in both themes, left to right and mirrored for a
 * right-to-left UI (the pill's place moves, the triangles do not turn).
 *
 *   hinttest OUTDIR    (snapshots HT-<theme>-<pill>-<dir>.ppm)
 *
 * Prints "ok: ..." / "FAIL: ..." lines; exit 1 on a failure.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "theme.h"

static int fails, rtl_ui;

/* the frontend's (games.c) and i18n.c's, as the test needs them */
void path_of(char *dst, size_t n, const char *path)
{
	snprintf(dst, n, "%s", path);
}

const char *i18n_tr(const char *key)
{
	return key;
}

int i18n_rtl(void)
{
	return rtl_ui;
}

static void ck(const char *msg, int ok)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", msg);
	if (!ok)
		fails++;
}

static void save(const char *dir, const char *name)
{
	char path[512];
	FILE *f;
	int x, y;

	snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
	f = fopen(path, "wb");
	if (!f)
		return;
	fprintf(f, "P6\n640 480\n255\n");
	for (y = 0; y < 480; y++)
		for (x = 0; x < 640; x++) {
			uint16_t p = gfx_hi[y][x];
			unsigned char c[3] = {
				(unsigned char)((p >> 11) << 3),
				(unsigned char)(((p >> 5) & 63) << 2),
				(unsigned char)((p & 31) << 3) };

			fwrite(c, 1, 3, f);
		}
	fclose(f);
}

/* the pill's left edge as draw_hints() lays out "[pill label] [B BACK]"
 * (the labels at the hints' size, hints.h's HINT_TEXT) */
static int pill_x(const char *label)
{
	int b = 630 - (25 + gfx_text_width(HINT_TEXT, "BACK"));
	int x = b - 10 - (34 + 5 + gfx_text_width(HINT_TEXT, label));

	return rtl_ui ? 640 - x - 34 : x;
}

static int is(int x, int y, uint16_t c)
{
	return gfx_hi[y][x] == c;
}

static void one(const char *dir, const struct palette *p, const char *th,
		int vertical, int rtl)
{
	static const char *const lv[] = { HINT_DPAD_H, "B" };
	static const char *const ll[] = { HINT_DPAD_V, "B" };
	const char *const lab_h[] = { "VIEW", "BACK" };
	const char *const lab_v[] = { "MOVE", "BACK" };
	char name[64], msg[200];
	int x, ok = 1;

	pal = p;
	rtl_ui = rtl;
	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, 0, 640, 480, C_BG);
	draw_hints(vertical ? ll : lv, vertical ? lab_v : lab_h, 2);
	x = pill_x(vertical ? "MOVE" : "VIEW");

	/* the pill: 34 x 20 at (x, 450) in the hint-button grey */
	ok &= is(x + 17, 451, C_SURFACE) && is(x + 17, 468, C_SURFACE) &&
	      is(x + 2, 460, C_SURFACE) && is(x + 31, 460, C_SURFACE) &&
	      is(x + 17, 460, C_SURFACE);
	ok &= is(x - 1, 460, C_BG) && is(x + 34, 460, C_BG) &&
	      is(x + 17, 449, C_BG) && is(x + 17, 470, C_BG) &&
	      is(x, 450, C_BG) && is(x + 33, 469, C_BG);	/* round */
	if (!vertical)		/* ◄ then ►, 8 px apart */
		ok &= is(x + 11, 460, C_INK) && is(x + 22, 460, C_INK) &&
		      is(x + 5, 460, C_SURFACE) && is(x + 28, 460, C_SURFACE) &&
		      is(x + 11, 454, C_SURFACE) && is(x + 22, 465, C_SURFACE);
	else			/* ▲ on the left, ▼ on the right, either way */
		ok &= is(x + 11, 461, C_INK) && is(x + 23, 459, C_INK) &&
		      is(x + 11, 466, C_SURFACE) && is(x + 23, 454, C_SURFACE) &&
		      is(x + 11, 454, C_SURFACE) && is(x + 23, 466, C_SURFACE);
	/* ◄► is its own mirror image: column i is column 33 - i */
	if (!vertical) {
		int i, y;

		for (y = 450; y < 470; y++)
			for (i = 0; i < 17; i++)
				ok &= gfx_hi[y][x + i] == gfx_hi[y][x + 33 - i];
	}
	snprintf(msg, sizeof(msg), "%s, %s, %s: the %s pill at x %d, 34 x 20, "
		 "its triangles in the ink", th, vertical ? "MOVE" : "VIEW",
		 rtl ? "right to left" : "left to right",
		 vertical ? "up/down" : "left/right", x);
	ck(msg, ok);
	snprintf(name, sizeof(name), "HT-%s-%s-%s", th, vertical ? "v" : "h",
		 rtl ? "rtl" : "ltr");
	save(dir, name);
}

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : ".";
	int v, r;

	if (gfx_alloc())
		return 1;
	for (v = 0; v < 2; v++)
		for (r = 0; r < 2; r++) {
			one(dir, &pal_light, "light", v, r);
			one(dir, &pal_dark, "dark", v, r);
		}
	return fails ? 1 : 0;
}
