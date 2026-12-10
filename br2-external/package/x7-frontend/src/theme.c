// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * theme - the two palettes. The light one holds the exact values the
 * frontend drew with before there were themes. The dark one is near-black
 * with slightly lighter surfaces, white text, grey secondary text, a lighter
 * accent that keeps its contrast on dark and a selection that is a dark
 * tint of the accent.
 */
#include <string.h>

#include "bootfile.h"
#include "gfx.h"
#include "sysconf.h"
#include "theme.h"

#define THEME_MIRROR	"/boot/x7game/theme"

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

/* What the mirror on the boot partition says, 0 light, 1 dark, -1 not
 * known. The loading screen and the X7DATA repair question are drawn
 * before X7DATA (where the setting lives) is read, so they take the theme
 * from this copy; once X7DATA is read its setting wins and the copy
 * follows it. */
static int mirror_dark = -1;

/* The frontend repaints its pages when the palette changes (hooks.c has
 * the real one). x7ui and the apps that link libx7ui.a draw every frame
 * whole from the palette, so they have nothing to follow it with. */
void __attribute__((weak)) theme_follow(int boot)
{
	(void)boot;
}

static void mirror_sync(void)
{
	int dark = theme_is_dark();

	if (dark == mirror_dark)
		return;
	if (!bootfile_write(THEME_MIRROR, dark ? "dark\n" : "light\n"))
		mirror_dark = dark;
}

void theme_boot(void)
{
	char buf[16];
	int n = bootfile_read(THEME_MIRROR, buf, sizeof(buf));

	/* anything but the line "dark" (missing, empty, garbage) is light;
	 * the read is a few bytes whatever the file holds */
	while (n > 0 && strchr(" \t\r\n", buf[n - 1]))
		buf[--n] = 0;
	mirror_dark = n == 4 && !strcmp(buf, "dark");
	pal = mirror_dark ? &pal_dark : &pal_light;
	theme_follow(1);
}

void theme_set(int dark)
{
	const struct palette *np = dark ? &pal_dark : &pal_light;

	/* the copy is checked even when the theme stays: a write that
	 * failed earlier is tried again */
	if (np == pal) {
		mirror_sync();
		return;
	}
	pal = np;
	/* every pixel of every page changes, the 3D pages' clear colour
	 * with it */
	theme_follow(0);
	mirror_sync();
}

void theme_set_silent(int dark)
{
	pal = dark ? &pal_dark : &pal_light;
}

int theme_is_dark(void)
{
	return pal == &pal_dark;
}

void theme_init(void)
{
	/* settings that could not be read say nothing: the theme stays the
	 * one the mirror gave */
	if (!sysconf_loaded())
		return;
	theme_set(!strcmp(sysconf_get(SC_THEME, "light"), "dark"));
}
