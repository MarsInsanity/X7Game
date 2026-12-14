// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hooks - what the shared drawing files (theme, i18n, ripple) ask of the
 * frontend. Those files are also built into libx7ui.a for x7ui and the
 * apps, which have no pages, no slides and no toast of their own: there
 * the same names are weak no-ops in the files themselves, and these, the
 * frontend's, win when the frontend is linked.
 */
#include "app.h"
#include "apps.h"
#include "frame.h"
#include "ginfo.h"
#include "i18n.h"
#include "nav.h"
#include "options.h"
#include "ripple.h"
#include "slide.h"
#include "theme.h"
#include "toast.h"

void theme_follow(int boot)
{
	slide_set_background(pal->bg);
	if (!boot) {
		force_next_full = 1;
		ui_seq++;
	}
}

void i18n_follow(void)
{
	/* a card app's Name.<lang> is picked at the scan, so a language
	 * change re-reads the manifests (apps.h) */
	apps_init();
	toast_drop();
	force_next_full = 1;
	ui_seq++;
}

long screen_id(void)
{
	return (long)state * 1000003L + (long)nav_tab() * 7919L +
	       (long)nav_depth() * 523L + (long)panel * 61L +
	       (long)apps_mode() * 11L + (long)color_page_open() * 5L +
	       (long)repair_open * 3L + (long)ginfo_is_open();
}
