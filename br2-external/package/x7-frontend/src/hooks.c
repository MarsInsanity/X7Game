// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hooks - the frontend's side of the table of hooks (hooktab.h): what the
 * shared files (theme, i18n, ripple, lift, input, security) ask of it.
 * Those files are also built into programs that have no pages, no slides
 * and no toast of their own, where the hook stays NULL.
 */
#include "app.h"
#include "apps.h"
#include "devopts.h"
#include "frame.h"
#include "ginfo.h"
#include "hooktab.h"
#include "i18n.h"
#include "nav.h"
#include "options.h"
#include "ripple.h"
#include "security.h"
#include "slide.h"
#include "theme.h"
#include "thumb.h"
#include "toast.h"
#include "usbxfer.h"

static void theme_follow(int boot)
{
	slide_set_background(pal->bg);
	if (!boot) {
		force_next_full = 1;
		ui_seq++;
	}
}

static void i18n_follow(void)
{
	/* a card app's Name.<lang> is picked at the scan, so a language
	 * change re-reads the manifests (apps.h) */
	apps_init();
	toast_drop();
	force_next_full = 1;
	ui_seq++;
}

static long screen_id(void)
{
	return (long)state * 1000003L + (long)nav_tab() * 7919L +
	       (long)nav_depth() * 523L + (long)panel * 61L +
	       (long)apps_mode() * 11L + (long)color_page_open() * 5L +
	       (long)repair_open * 3L + (long)ginfo_is_open();
}

/* every hook: a NULL here fails tests/frontend/builds.sh */
void hooks_set(void)
{
	x7ui__hooks = (struct hooktab){
		.theme_follow = theme_follow,
		.i18n_follow = i18n_follow,
		.screen_id = screen_id,
		.sec_press = sec_press,
		.devopts_set = devopts_set,
		.sec_init = sec_init,
		.usbx_manual = usbx_manual,
		.thumb_job = thumb_job,
	};
}
