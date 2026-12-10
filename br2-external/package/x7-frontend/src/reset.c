// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * reset - Reset all settings.
 *
 * What it puts back: the system settings (every line of x7-settings.cfg:
 * theme, reduce motion, clock format, device name, developer options ...),
 * the per-game choices (the emulators and the cartridge colors in
 * frontend-games.cfg) and the display settings (brightness, auto-dim and
 * auto-sleep, by a request to x7-hwmon). What it never touches: games,
 * saves, save states, screenshots, the settings of RetroArch and PCSX4All,
 * and the clock itself. Then everything that was read from those files is
 * read again, so the frontend looks and behaves as new at once.
 */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "apps.h"
#include "colors.h"
#include "display.h"
#include "frametime.h"
#include "gfx.h"
#include "input.h"
#include "motion.h"
#include "nav.h"
#include "reset.h"
#include "ripple.h"
#include "settings.h"
#include "sysconf.h"
#include "theme.h"
#include "ui.h"

#define PANEL_X		60
#define PANEL_Y		76
#define PANEL_W		520
#define PANEL_H		352
#define ROW_Y(i)	(PANEL_Y + PANEL_H - 80 + (i) * 36)	/* Cancel,
								   Reset */
#define TEXT_X		84
#define TEXT_W		470

static int sel;			/* 0 Cancel, 1 Reset */

/* ------------------------------------------------------------ the reset */

/* 0 when everything was reset, else how many things could not be */
static int do_reset(void)
{
	int bad = 0;

	if (sysconf_clear())
		bad++;
	if (settings_reset_all())
		bad++;
	if (display_reset())
		bad++;
	/* read it all again: the look, the motion, the developer option, the
	 * cartridge colors the games showed */
	colors_invalidate();
	theme_init();
	motion_init();
	frametime_reload();
	apps_resort();
	return bad;
}

/* ------------------------------------------------------- the confirmation */

/* The words of s on lines of at most w px at size 15, the first at x, the
 * others indented; the lines go at y, y + 22 ... Returns the y below. */
static int wrap(const char *s, int x, int y, int w, int indent)
{
	char line[200];
	int first = 1;

	while (*s) {
		int avail = first ? w : w - indent;
		const char *end = s, *we = s;

		/* the longest run of whole words that fits */
		for (;;) {
			size_t n;

			while (*we && *we != ' ')
				we++;
			n = (size_t)(we - s);
			if (n >= sizeof(line))
				break;
			memcpy(line, s, n);
			line[n] = 0;
			if (end != s && gfx_text_width(15, line) > avail)
				break;
			end = we;
			if (!*we)
				break;
			we++;
		}
		memcpy(line, s, (size_t)(end - s));
		line[end - s] = 0;
		gfx_text(x + (first ? 0 : indent), y, 15, C_INK, line);
		y += 22;
		first = 0;
		s = end;
		while (*s == ' ')
			s++;
	}
	return y;
}

static void reset_draw(struct page *p)
{
	static const char *const rows[2] = { "Cancel", "Reset all settings" };
	int y, i;

	draw_panel_chrome(PANEL_X, PANEL_Y, PANEL_W, PANEL_H);
	gfx_text(TEXT_X, PANEL_Y + 16, 20, C_INK, "Reset all settings?");
	y = PANEL_Y + 52;
	y = wrap("This puts these back to what they were when the console "
		 "was new:", TEXT_X, y, TEXT_W, 0);
	y = wrap("- the system settings: theme, reduce motion, clock "
		 "format, device name and the rest of x7-settings.cfg",
		 TEXT_X, y + 4, TEXT_W, 12);
	y = wrap("- the per-game choices: emulators and cartridge colors",
		 TEXT_X, y, TEXT_W, 12);
	y = wrap("- the display settings: brightness, auto-dim and "
		 "auto-sleep", TEXT_X, y, TEXT_W, 12);
	wrap("Games, saves, save states, screenshots and the emulators' "
	     "own settings are not touched.", TEXT_X, y + 8, TEXT_W, 0);
	for (i = 0; i < 2; i++) {
		int ry = ROW_Y(i);

		if (i == sel) {
			gfx_round_rect(PANEL_X + 16, ry, PANEL_W - 32, 30, 10,
				       C_SEL);
			gfx_text(TEXT_X, ry + 7, 16, C_ACCENT, rows[i]);
		} else {
			gfx_text(TEXT_X, ry + 7, 16, C_INK, rows[i]);
		}
	}
}

static int reset_key(struct page *p, int k)
{
	if (k == K_UP || k == K_DOWN) {
		sel = k == K_DOWN;
		return 1;
	}
	if (k != K_A)
		return 0;	/* B cancels, like the Cancel row */
	/* the press on the row; the page carries it as it closes */
	ripple_press(PANEL_X + 16, ROW_Y(sel), PANEL_W - 32, 30, 10, C_INK, 0,
		     480);
	if (sel) {
		int bad = do_reset();

		nav_pop();
		set_toast(bad ? "Reset, but not everything could be saved" :
				"Settings reset");
	} else {
		nav_pop();
	}
	return 1;
}

static int reset_hints(struct page *p, const char *const **letters,
		       const char *const **labels)
{
	static const char *const l[] = { "B", "A" };
	static const char *const n[] = { "CANCEL", "SELECT" };

	*letters = l;
	*labels = n;
	return 2;
}

static const struct page_def pd_reset = {
	.name = "Reset all settings",
	.key = reset_key,
	.draw = reset_draw,
	.hints = reset_hints,
};

void reset_open(void)
{
	sel = 0;		/* Cancel is picked first */
	nav_push(&pd_reset, NULL);
}
