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
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "apps.h"
#include "colors.h"
#include "custpage.h"
#include "dialog.h"
#include "devopts.h"
#include "display.h"
#include "frametime.h"
#include "i18n.h"
#include "gfx.h"
#include "input.h"
#include "mirror.h"
#include "motion.h"
#include "page.h"
#include "reset.h"
#include "ripple.h"
#include "settings.h"
#include "sysconf.h"
#include "theme.h"
#include "toast.h"

/* ------------------------------------------------------------ the reset */

/* 0 when everything was reset, -1 in a safe start, else how many things could
 * not be */
static int do_reset(void)
{
	int bad = 0;

	if (getenv("X7FE_SAFE"))
		return -1;	/* a safe start: nothing is touched */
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

/* An Android dialog (dialog.h) over the Settings page: CANCEL (focused
 * first: a reset is destructive) and RESET ALL SETTINGS */
static struct dlg dlg;
static char msg[1400];

static void reset_draw(struct page *p)
{
	dlg_draw(&dlg);
}

static int reset_key(struct page *p, int k)
{
	switch (dlg_key(&dlg, k)) {
	case DLG_CANCEL:
		return 0;	/* B closes the page, like CANCEL */
	case DLG_PRESS:
		if (dlg.pick == 1) {
			int bad = do_reset();

			nav_pop();
			set_toast(bad < 0 ? T("Safe start: settings and game "
					      "positions are not saved") :
				  bad ? T("Reset, but not everything could be "
					  "saved") : T("Settings reset"));
		} else {
			nav_pop();
		}
		return 1;
	}
	return 1;
}

static int reset_hints(struct page *p, const char *const **letters,
		       const char *const **labels)
{
	return dlg_hints(&dlg, letters, labels);
}

static const struct page_def pd_reset = {
	.name = N_("Reset all settings"),
	.key = reset_key,
	.draw = reset_draw,
	.hints = reset_hints,
	.anim = nav_dialog_anim,
	.flags = PF_DIALOG,
};

void reset_open(void)
{
	/* the text is made now (the language does not change under it): the
	 * paragraph, the three things it puts back, what it leaves alone */
	snprintf(msg, sizeof(msg), "%s\n%s\n%s\n%s\n%s",
		 T("This puts these back to what they were when the console "
		   "was new:"),
		 T("- the system settings: theme, reduce motion, clock "
		   "format, device name and the rest of x7-settings.cfg"),
		 T("- the per-game choices: emulators and cartridge colors"),
		 T("- the display settings: brightness, auto-dim and "
		   "auto-sleep"),
		 T("Games, saves, save states, screenshots and the emulators' "
		   "own settings are not touched."));
	dlg_begin(&dlg, T("Reset all settings?"), msg, DLG_DESTRUCTIVE);
	dlg_button(&dlg, T("Cancel"));		/* picked first */
	dlg_button(&dlg, T("Reset all settings"));
	dlg_default_focus(&dlg);
	nav_push(&pd_reset, NULL);
}
