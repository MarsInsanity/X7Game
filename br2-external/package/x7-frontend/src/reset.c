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
 *
 * Right to left (docs/RTL-PLAN.md): the panel and the rows' bands are
 * symmetric; the title, the lines and the rows start at the start side,
 * a bullet's following lines indented on that side.
 */
/* rtl: mirrored */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "apps.h"
#include "colors.h"
#include "custpage.h"
#include "devopts.h"
#include "display.h"
#include "frametime.h"
#include "i18n.h"
#include "gfx.h"
#include "input.h"
#include "mirror.h"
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
	/* the system's developer options too: the USB shell is off by
	 * default, so a reset closes it (and never opens one the PIN guards) */
	if (devopts_reset())
		bad++;
	/* read it all again: the look, the motion, the developer option, the
	 * cartridge colors the games showed */
	colors_invalidate();
	theme_init();
	i18n_init();		/* English again */
	motion_init();
	frametime_reload();
	apps_resort();
	/* non-games hidden again, unscraped files shown: the lists */
	custpage_hidden_changed();
	return bad;
}

/* ------------------------------------------------------- the confirmation */

/* The paragraph s on lines of at most w px at size 15, the first at x,
 * the others indented; the lines go at y, y + 22 ... Returns the y below.
 */
static int wrap(const char *s, int x, int y, int w, int indent)
{
	char line[200];
	int first = 1;

	while (*s) {
		const char *next;
		size_t n = gfx_text_line(15, first ? w : w - indent, s, &next);

		if (n >= sizeof(line))
			n = sizeof(line) - 1;
		memcpy(line, s, n);
		line[n] = 0;
		rtl_text_start(x + (first ? 0 : indent), y, 15, C_INK, line);
		y += 22;
		first = 0;
		s = next;
	}
	return y;
}
static void reset_draw(struct page *p)
{
	static const char *const rows[2] = { N_("Cancel"),
					     N_("Reset all settings") };
	int y, i;

	draw_panel_chrome(PANEL_X, PANEL_Y, PANEL_W, PANEL_H);
	rtl_text_start(TEXT_X, PANEL_Y + 16, 20, C_INK,
		       T("Reset all settings?"));
	y = PANEL_Y + 52;
	y = wrap(T("This puts these back to what they were when the console "
		 "was new:"), TEXT_X, y, TEXT_W, 0);
	y = wrap(T("- the system settings: theme, reduce motion, clock "
		 "format, device name and the rest of x7-settings.cfg"),
		 TEXT_X, y + 4, TEXT_W, 12);
	y = wrap(T("- the per-game choices: emulators and cartridge colors"),
		 TEXT_X, y, TEXT_W, 12);
	y = wrap(T("- the display settings: brightness, auto-dim and "
		 "auto-sleep"), TEXT_X, y, TEXT_W, 12);
	wrap(T("Games, saves, save states, screenshots and the emulators' "
	     "own settings are not touched."), TEXT_X, y + 8, TEXT_W, 0);
	for (i = 0; i < 2; i++) {
		int ry = ROW_Y(i);

		if (i == sel) {
			gfx_round_rect(PANEL_X + 16, ry, PANEL_W - 32, 30, 10,
				       C_SEL);
			rtl_text_start(TEXT_X, ry + 7, 16, C_ACCENT,
				       T(rows[i]));
		} else {
			rtl_text_start(TEXT_X, ry + 7, 16, C_INK, T(rows[i]));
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
		set_toast(bad ? T("Reset, but not everything could be saved") :
				T("Settings reset"));
	} else {
		nav_pop();
	}
	return 1;
}

static int reset_hints(struct page *p, const char *const **letters,
		       const char *const **labels)
{
	static const char *const l[] = { "B", "A" };
	static const char *const n[] = { N_("CANCEL"), N_("SELECT") };

	*letters = l;
	*labels = n;
	return 2;
}

static const struct page_def pd_reset = {
	.name = N_("Reset all settings"),
	.key = reset_key,
	.draw = reset_draw,
	.hints = reset_hints,
};

void reset_open(void)
{
	sel = 0;		/* Cancel is picked first */
	nav_push(&pd_reset, NULL);
}
