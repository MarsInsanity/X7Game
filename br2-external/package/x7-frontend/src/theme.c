// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * theme - the two palettes. The light one holds the exact values the
 * frontend drew with before there were themes. The dark one is near-black
 * with slightly lighter surfaces, white text, grey secondary text, a lighter
 * accent that keeps its contrast on dark and a selection that is a dark
 * tint of the accent.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "bootfile.h"
#include "pathof.h"
#include "gfx.h"
#include "hooktab.h"
#include "sysconf.h"
#include "theme.h"

#define THEME_MIRROR	"/boot/x7game/theme"
#define ACCENT_MIRROR	"/boot/x7game/accent"
#define ACCENT_STATE	"/run/x7-accent.state"

const struct palette pal_light = {
	.bg = RGB(255, 255, 255),
	.ink = RGB(0, 0, 0),
	.ink2 = RGB(0x70, 0x70, 0x70),
	.ink3 = RGB(0x9A, 0x9A, 0x9A),
	.surface = RGB(0xD9, 0xD9, 0xD9),
	.accent = RGB(0x4F, 0x43, 0xAE),
	.accent_fill = RGB(0x4F, 0x43, 0xAE),
	.on_accent = RGB(255, 255, 255),
	.sel = RGB(0xB5, 0xB6, 0xE4),
	.panel = RGB(255, 255, 255),
	.border = RGB(0xB5, 0xB6, 0xE4),
	.knob = RGB(255, 255, 255),
	/* a cool light grey that the 565 screen shows without a tint
	 * (#EFF3F7) */
	.kb_panel = RGB(0xEE, 0xF0, 0xF6),
	.kb_key = RGB(0xD9, 0xD9, 0xD9),
	.kb_key_sh = RGB(0xB4, 0xB4, 0xBA),
	.kb_spec = RGB(0xC2, 0xC2, 0xC8),
	.kb_spec_sh = RGB(0x9C, 0x9C, 0xA4),
	.kb_acc_sh = RGB(0x32, 0x29, 0x7C),
	.kb_sel_sh = RGB(0x8E, 0x8F, 0xC6),
	.ovl_text = RGB(255, 255, 255),
	.ovl_hi = RGB(0xD9, 0xD9, 0xD9),
	.ovl_text2 = RGB(0x9A, 0x9A, 0x9A),
	.ovl_text3 = RGB(0x70, 0x70, 0x70),
	.ovl_pill = RGB(0xD9, 0xD9, 0xD9),
	.ovl_bar = RGB(0x12, 0x12, 0x1a),
	.ovl_tint = { 0x1e, 0x1e, 0x2a },
};

const struct palette pal_dark = {
	.bg = RGB(0x12, 0x12, 0x14),
	.ink = RGB(0xF0, 0xF0, 0xF4),
	.ink2 = RGB(0xA6, 0xA6, 0xB2),
	.ink3 = RGB(0x6C, 0x6C, 0x78),
	.surface = RGB(0x2C, 0x2C, 0x33),
	.accent = RGB(0xB3, 0xAC, 0xFF),
	.accent_fill = RGB(0x6A, 0x5E, 0xE0),
	.on_accent = RGB(255, 255, 255),
	.sel = RGB(0x2D, 0x2A, 0x5A),
	.panel = RGB(0x1C, 0x1C, 0x22),
	.border = RGB(0x4A, 0x44, 0x8F),
	.knob = RGB(255, 255, 255),
	.kb_panel = RGB(0x1E, 0x1E, 0x24),
	.kb_key = RGB(0x3A, 0x3A, 0x42),
	.kb_key_sh = RGB(0x24, 0x24, 0x2A),
	.kb_spec = RGB(0x2C, 0x2C, 0x34),
	.kb_spec_sh = RGB(0x1A, 0x1A, 0x1F),
	.kb_acc_sh = RGB(0x4A, 0x40, 0xB0),
	.kb_sel_sh = RGB(0x22, 0x1F, 0x49),
	.ovl_text = RGB(0xF0, 0xF0, 0xF4),
	.ovl_hi = RGB(0xC4, 0xC4, 0xCE),
	.ovl_text2 = RGB(0x9A, 0x9A, 0xA6),
	.ovl_text3 = RGB(0x70, 0x70, 0x7C),
	.ovl_pill = RGB(0x34, 0x34, 0x3C),
	.ovl_bar = RGB(0x08, 0x08, 0x0b),
	.ovl_tint = { 0x0c, 0x0c, 0x10 },
};

const struct palette *pal = &pal_light;

/* ------------------------------------------------------------ the accent */

/* the presets: their primary, the light theme's accent. Purple is the
 * frontend's own (pal_light / pal_dark hold its family as it always was) */
#define ACCENT_ROW(id, r, g, b) { id, RGB(r, g, b), { r, g, b } }
static const struct {
	const char *id;
	uint16_t primary;
	uint8_t rgb[3];		/* the same in 8 bits: the folder model's shade
				   (theme_shade()) takes its hue from it */
} accents[THEME_NACCENTS] = {
	ACCENT_ROW("purple", 0x4F, 0x43, 0xAE),
	ACCENT_ROW("blue", 0x1F, 0x63, 0xD1),
	ACCENT_ROW("teal", 0x00, 0x89, 0x7B),
	ACCENT_ROW("green", 0x2E, 0x8B, 0x3E),
	ACCENT_ROW("orange", 0xD2, 0x60, 0x0F),
	ACCENT_ROW("red", 0xD3, 0x2F, 0x2F),
	ACCENT_ROW("pink", 0xC2, 0x18, 0x5B),
	ACCENT_ROW("graphite", 0x4A, 0x4F, 0x57),
};

static int accent_idx;			/* the one in use */
static int is_dark;			/* the theme in use */
static struct palette built[2];		/* the bases with the accent */
static struct palette preview[2];	/* theme_preview()'s */
static int mirror_accent = -2;		/* the copy's, -2 not read */
static int state_written = -1;		/* the accent the state file has */

const char *theme_accent_id(int i)
{
	return i >= 0 && i < THEME_NACCENTS ? accents[i].id : accents[0].id;
}

uint16_t theme_accent_swatch(int i)
{
	return accents[i >= 0 && i < THEME_NACCENTS ? i : 0].primary;
}

int theme_accent(void)
{
	return accent_idx;
}

static int accent_of(const char *id)
{
	int i;

	for (i = 0; id && i < THEME_NACCENTS; i++)
		if (!strcmp(id, accents[i].id))
			return i;
	return 0;	/* unset or unknown: the purple */
}

/* colours as the screen shows them (RGB565 widened), 0..1 */
static void rgb_of(uint16_t c, double v[3])
{
	v[0] = (double)(((c >> 11) & 31) << 3 | ((c >> 13) & 7)) / 255.0;
	v[1] = (double)(((c >> 5) & 63) << 2 | ((c >> 9) & 3)) / 255.0;
	v[2] = (double)((c & 31) << 3 | ((c >> 2) & 7)) / 255.0;
}

static double hue_part(double m1, double m2, double h)
{
	h -= floor(h);
	if (h < 1.0 / 6)
		return m1 + (m2 - m1) * h * 6;
	if (h < 0.5)
		return m2;
	if (h < 2.0 / 3)
		return m1 + (m2 - m1) * (2.0 / 3 - h) * 6;
	return m1;
}

/* hue (0..1), lightness, saturation to 8 bits a channel (Python's
 * colorsys) */
static void hls8(double h, double l, double s, int out[3])
{
	double m1, m2, r, g, b;

	l = l < 0 ? 0 : l > 1 ? 1 : l;
	s = s < 0 ? 0 : s > 1 ? 1 : s;
	if (s == 0) {
		r = g = b = l;
	} else {
		m2 = l <= 0.5 ? l * (1 + s) : l + s - l * s;
		m1 = 2 * l - m2;
		r = hue_part(m1, m2, h + 1.0 / 3);
		g = hue_part(m1, m2, h);
		b = hue_part(m1, m2, h - 1.0 / 3);
	}
	out[0] = (int)(r * 255 + 0.5);
	out[1] = (int)(g * 255 + 0.5);
	out[2] = (int)(b * 255 + 0.5);
}

/* the same as RGB565 */
static uint16_t hls(double h, double l, double s)
{
	int c[3];

	hls8(h, l, s, c);
	return RGB(c[0], c[1], c[2]);
}

/* hue, lightness and saturation of a colour (channels 0..1) */
static void hls_of(const double v[3], double *h, double *l, double *s)
{
	double mx, mn, d;

	mx = fmax(v[0], fmax(v[1], v[2]));
	mn = fmin(v[0], fmin(v[1], v[2]));
	*l = (mx + mn) / 2;
	d = mx - mn;
	if (d == 0) {
		*h = *s = 0;
		return;
	}
	*s = *l <= 0.5 ? d / (mx + mn) : d / (2 - mx - mn);
	if (mx == v[0])
		*h = (v[1] - v[2]) / d;
	else if (mx == v[1])
		*h = 2 + (v[2] - v[0]) / d;
	else
		*h = 4 + (v[0] - v[1]) / d;
	*h /= 6;
	*h -= floor(*h);
}

static void to_hls(uint16_t c, double *h, double *l, double *s)
{
	double v[3];

	rgb_of(c, v);
	hls_of(v, h, l, s);
}

uint16_t theme_shade(int i, double l, double s)
{
	double h, lp, sp, v[3];
	int c[3], k;

	/* the primary's own 8 bits: Python's folder.py takes its hue from
	 * the #RRGGBB, and 565 would move it by a step */
	i = i >= 0 && i < THEME_NACCENTS ? i : 0;
	for (k = 0; k < 3; k++)
		v[k] = accents[i].rgb[k] / 255.0;
	hls_of(v, &h, &lp, &sp);
	sp *= s;
	hls8(h, l, sp > 1 ? 1 : sp, c);
	/* the nearest RGB565 (RGB() truncates; x7model.py rgb565() rounds) */
	return (uint16_t)((((c[0] * 31 + 127) / 255) << 11) |
			  (((c[1] * 63 + 127) / 255) << 5) |
			  ((c[2] * 31 + 127) / 255));
}

/* WCAG's relative luminance and contrast ratio */
static double luminance(uint16_t c)
{
	double v[3];
	int i;

	rgb_of(c, v);
	for (i = 0; i < 3; i++)
		v[i] = v[i] <= 0.03928 ? v[i] / 12.92 :
		       pow((v[i] + 0.055) / 1.055, 2.4);
	return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2];
}

static double contrast(uint16_t a, uint16_t b)
{
	double la = luminance(a), lb = luminance(b);

	return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}

#define WHITE565	RGB(255, 255, 255)

/* The accent family of a theme from the primary: the hue and saturation
 * of the primary, the lightness of the purple's family (the targets are
 * its values), the saturation held near the purple's so no tint turns
 * garish. Then the contrast: the accent reads on the page and white on
 * the filled accent at 4.5:1 or more (WCAG's for text), the accent on the
 * selection at 3.5:1 or more (the purple's own 3.9; the selected rows'
 * text is large); a colour that does not is darkened (or the tint made
 * lighter) a step at a time until it does. */
static void derive(struct palette *p, int dark, uint16_t primary,
		   int fill8[3])
{
	double h, lp, sp, l;

	to_hls(primary, &h, &lp, &sp);
	if (!dark) {
		for (l = lp; l > 0.1 && contrast(hls(h, l, sp), WHITE565) < 4.5;
		     l -= 0.01)
			;
		p->accent = p->accent_fill = hls(h, l, sp);
		{
			double ls;

			for (ls = 0.80;; ls += 0.01) {
				p->sel = hls(h, ls, fmin(0.55, sp * 1.05));
				if (contrast(p->accent, p->sel) >= 3.5 ||
				    ls >= 0.9)
					break;
			}
			p->kb_sel_sh = hls(h, ls - 0.135, fmin(0.40, sp * 0.74));
		}
		p->border = p->sel;
		p->kb_acc_sh = hls(h, l * 0.685, fmin(0.75, sp * 1.13));
	} else {
		double lf, sf = fmin(0.75, sp * 1.52);

		p->accent = hls(h, 0.84, sp > 0.15 ? 1.0 : sp);
		for (lf = 0.62; lf > 0.1 &&
		     contrast(WHITE565, hls(h, lf, sf)) < 4.5; lf -= 0.01)
			;
		p->accent_fill = hls(h, lf, sf);
		if (fill8)
			hls8(h, lf, sf, fill8);
		/* the selection's text (the ink) at 7:1 or more: a hue that
		 * looks lighter (green, teal) gets a darker tint */
		{
			double ls;

			for (ls = 0.26; ls > 0.12; ls -= 0.01) {
				p->sel = hls(h, ls, fmin(0.40, sp * 0.82));
				if (contrast(p->ink, p->sel) >= 7.0)
					break;
			}
		}
		p->border = hls(h, 0.414, fmin(0.45, sp * 0.80));
		p->kb_acc_sh = hls(h, 0.471 * lf / 0.62, fmin(0.55, sp * 1.05));
		p->kb_sel_sh = hls(h, 0.204, fmin(0.45, sp * 0.91));
	}
	p->on_accent = WHITE565;
}

/* a theme's palette with accent i */
static void make(struct palette *p, int dark, int i)
{
	*p = dark ? pal_dark : pal_light;
	if (i > 0 && i < THEME_NACCENTS)
		derive(p, dark, accents[i].primary, NULL);
}

/* both palettes for the accent in use; pal at the theme in use */
static void rebuild(void)
{
	make(&built[0], 0, accent_idx);
	make(&built[1], 1, accent_idx);
	pal = &built[is_dark];
#ifdef X7_HEADLESS
	{
		static int traced = -1;
		int k = theme_key();

		if (k != traced) {
			traced = k;
			fprintf(stderr, "x7fe: accent %s dark=%d accent=%04X "
				"fill=%04X on=%04X sel=%04X border=%04X "
				"bg=%04X ink=%04X ink2=%04X panel=%04X\n",
				accents[accent_idx].id, is_dark, pal->accent,
				pal->accent_fill, pal->on_accent, pal->sel,
				pal->border, pal->bg, pal->ink, pal->ink2,
				pal->panel);
		}
	}
#endif
}

const struct palette *theme_preview(int dark, int accent)
{
	dark = dark != 0;
	make(&preview[dark], dark, accent);
	return &preview[dark];
}

int theme_key(void)
{
	return is_dark + 2 * accent_idx;
}

/* The in-game pills (volume, brightness, battery, the play-time banner),
 * drawn by the emulators over the game, take the accent from
 * /run/x7-accent.state: key=value lines, the colours as six hex digits
 * (RGB888, no #):
 *   accent=<id>     the preset (for a reader's log)
 *   fill=RRGGBB     the level's fill: the dark theme's filled accent
 *   track=RRGGBB    the empty part: the dark theme's surface
 *   text=RRGGBB     text and icons on it: the dark theme's ink
 * The dark theme's colours: the pill is drawn over the game whatever the
 * theme, as the pill always was (the purple's are #6A5EE0, #2C2C33,
 * #F0F0F4, the values the emulators had built in). The battery's amber
 * and red stay the emulators' own. Written with a temporary file and a
 * rename, 0644; by the frontend only (x7ui does not set the accent). */
static int accent_state_write(void)
{
	char path[600], tmp[620];
	int fill[3] = { 0x6A, 0x5E, 0xE0 };	/* the purple's, exactly */
	struct palette scratch;
	FILE *f;
	int ok;

	if (accent_idx > 0)
		derive(&scratch, 1, accents[accent_idx].primary, fill);
	path_of(path, sizeof(path), ACCENT_STATE);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "we");
	if (!f)
		return -1;
	ok = fprintf(f, "accent=%s\nfill=%02X%02X%02X\ntrack=2C2C33\n"
		     "text=F0F0F4\n", accents[accent_idx].id, fill[0], fill[1],
		     fill[2]) > 0;
	ok &= fchmod(fileno(f), 0644) == 0;
	ok &= fclose(f) == 0;
	if (!ok || rename(tmp, path)) {
		unlink(tmp);
		return -1;
	}
	state_written = accent_idx;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: accent state %s fill=%02X%02X%02X\n",
		accents[accent_idx].id, fill[0], fill[1], fill[2]);
#endif
	return 0;
}

static void accent_mirror_sync(void)
{
	char line[32];

	/* a safe start writes nothing: the copy stays the setting's */
	if (accent_idx == mirror_accent || getenv("X7FE_SAFE"))
		return;
	snprintf(line, sizeof(line), "%s\n", accents[accent_idx].id);
	if (!bootfile_write(ACCENT_MIRROR, line))
		mirror_accent = accent_idx;
}

/* The frontend repaints its pages when the palette changes (hooks.c). x7ui
 * and the apps that link libx7ui.a draw every frame whole from the
 * palette, so they have nothing to follow it with. */
static void follow(int boot)
{
	if (x7ui__hooks.theme_follow)
		x7ui__hooks.theme_follow(boot);
}

void theme_set_accent(int i)
{
	if (i < 0 || i >= THEME_NACCENTS)
		i = 0;
	if (i != accent_idx || pal != &built[is_dark]) {
		accent_idx = i;
		rebuild();
		/* every accent of every page changes */
		follow(0);
	}
	accent_mirror_sync();
	/* the emulators' pills: a write that failed is tried again */
	if (state_written != accent_idx)
		accent_state_write();
}

/* What the mirror on the boot partition says, 0 light, 1 dark, -1 not
 * known. The loading screen and the X7DATA repair question are drawn
 * before X7DATA (where the setting lives) is read, so they take the theme
 * from this copy; once X7DATA is read its setting wins and the copy
 * follows it. */
static int mirror_dark = -1;

static void mirror_sync(void)
{
	int dark = theme_is_dark();

	if (dark == mirror_dark || getenv("X7FE_SAFE"))
		return;
	if (!bootfile_write(THEME_MIRROR, dark ? "dark\n" : "light\n"))
		mirror_dark = dark;
}

/* a mirror's one line, its end trimmed */
static int read_line(const char *file, char *buf, int size)
{
	int n = bootfile_read(file, buf, size);

	if (n < 0)
		n = 0;
	if (n >= size)
		n = size - 1;
	buf[n] = 0;
	while (n > 0 && strchr(" \t\r\n", buf[n - 1]))
		buf[--n] = 0;
	return n;
}

void theme_boot(void)
{
	char buf[16];
	int n = read_line(THEME_MIRROR, buf, sizeof(buf));

	/* anything but the line "dark" (missing, empty, garbage) is light;
	 * the read is a few bytes whatever the file holds */
	mirror_dark = n == 4 && !strcmp(buf, "dark");
	/* the accent the same way: an unknown one is the purple */
	read_line(ACCENT_MIRROR, buf, sizeof(buf));
	mirror_accent = accent_of(buf);
	is_dark = mirror_dark;
	accent_idx = mirror_accent;
	rebuild();
	/* the pills' colours from the start, before X7DATA is read */
	accent_state_write();
	follow(1);
}

void theme_set(int dark)
{
	dark = dark != 0;
	/* the copy is checked even when the theme stays: a write that
	 * failed earlier is tried again */
	if (dark == is_dark && pal == &built[dark]) {
		mirror_sync();
		return;
	}
	is_dark = dark;
	rebuild();
	/* every pixel of every page changes, the 3D pages' clear colour
	 * with it */
	follow(0);
	mirror_sync();
}

void theme_set_silent(int dark)
{
	/* an app's dialogs (x7ui) take the accent too, when the settings
	 * were read */
	if (sysconf_loaded())
		accent_idx = accent_of(sysconf_get(SC_ACCENT, NULL));
	is_dark = dark != 0;
	rebuild();
}

int theme_is_dark(void)
{
	return is_dark;
}

void theme_init(void)
{
	/* settings that could not be read say nothing: the theme stays the
	 * one the mirror gave */
	if (!sysconf_loaded())
		return;
	theme_set(!strcmp(sysconf_get(SC_THEME, "light"), "dark"));
	theme_set_accent(accent_of(sysconf_get(SC_ACCENT, NULL)));
}
