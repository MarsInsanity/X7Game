// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * syspage - System: Languages, Buttons and System profiles (not there
 * yet), Time & date, Developer options (once they are unlocked on the About
 * page) and Reset all settings.
 */
#include <stdio.h>
#include <string.h>

#include "clockpick.h"
#include "frametime.h"
#include "nav.h"
#include "reset.h"
#include "sysclock.h"
#include "sysconf.h"
#include "syspage.h"
#include "ui.h"
#include "wlist.h"
#ifdef X7_HEADLESS
#include "widgetdemo.h"
#endif

/* ------------------------------------------------------------ System */

enum { Y_LANG = 1, Y_BUTTONS, Y_PROFILES, Y_TIME, Y_DEV, Y_RESET,
       Y_DEMO = 100 };

static void system_build(struct page *p)
{
	struct wlist *l = &p->wl;

	wl_begin(l, l->view_top);
	wl_disabled(l, Y_LANG, "Languages");
	wl_disabled(l, Y_BUTTONS, "Buttons");
	wl_disabled(l, Y_PROFILES, "System profiles");
	wl_row(l, Y_TIME, "Time & date", NULL, NULL, WF_CHEVRON);
	/* unlocked by pressing A on Build number three times (About) */
	if (sysconf_get_bool(SC_DEV_OPTIONS, 0))
		wl_row(l, Y_DEV, "Developer options", NULL, NULL, WF_CHEVRON);
	wl_row(l, Y_RESET, "Reset all settings", NULL, NULL, WF_CHEVRON);
#ifdef X7_HEADLESS
	if (widgetdemo_wanted())
		wl_row(l, Y_DEMO, "Widget demo", "Every kind of row", NULL,
		       WF_CHEVRON);
#endif
	wl_end(l);
}

static void system_act(struct page *p, int ev, int id)
{
	switch (id) {
	case Y_TIME:
		nav_push(&pd_time, NULL);
		break;
	case Y_DEV:
		nav_push(&pd_dev, NULL);
		break;
	case Y_RESET:
		reset_open();
		break;
#ifdef X7_HEADLESS
	case Y_DEMO:
		nav_push(&pd_widgetdemo, NULL);
		break;
#endif
	}
}

const struct page_def pd_system = {
	.name = "System",
	.build = system_build,
	.act = system_act,
};

/* ------------------------------------------------------- Time & date */

enum { T_DATE = 1, T_TIME, T_24H };

/* what the two rows said when the page was last built: the beat only
 * redraws the page when the text changes (the seconds do) */
static char shown_date[40], shown_time[40];

static void format_now(char *date, size_t dn, char *time_s, size_t tn)
{
	struct tm tm;

	sysclock_now(&tm);
	if (!sysclock_is_set(&tm)) {
		snprintf(date, dn, "Not set");
		snprintf(time_s, tn, "Not set");
		return;
	}
	snprintf(date, dn, "%04d-%02d-%02d", tm.tm_year + 1900,
		 tm.tm_mon + 1, tm.tm_mday);
	if (sysclock_24h())
		snprintf(time_s, tn, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min,
			 tm.tm_sec);
	else
		snprintf(time_s, tn, "%d:%02d:%02d %s",
			 tm.tm_hour % 12 ? tm.tm_hour % 12 : 12, tm.tm_min,
			 tm.tm_sec, tm.tm_hour < 12 ? "AM" : "PM");
}

static void time_build(struct page *p)
{
	struct wlist *l = &p->wl;

	format_now(shown_date, sizeof(shown_date), shown_time,
		   sizeof(shown_time));
	wl_begin(l, l->view_top);
	wl_row(l, T_DATE, "Date", NULL, shown_date, WF_CHEVRON);
	wl_row(l, T_TIME, "Time", NULL, shown_time, WF_CHEVRON);
	wl_toggle(l, T_24H, "24-hour clock", NULL, sysclock_24h());
	wl_end(l);
}

static int time_poll(struct page *p)
{
	char d[sizeof(shown_date)], t[sizeof(shown_time)];

	format_now(d, sizeof(d), t, sizeof(t));
	return strcmp(d, shown_date) || strcmp(t, shown_time);
}

static void time_act(struct page *p, int ev, int id)
{
	switch (id) {
	case T_DATE:
		pick_open(PICK_DATE);
		break;
	case T_TIME:
		pick_open(PICK_TIME);
		break;
	case T_24H:
		/* the header clock follows: the toggle's own redraw is a full
		 * one */
		if (sysconf_set_int(SC_CLOCK_24H,
				    p->wl.rows[p->wl.focus].on))
			set_toast("Could not save the setting");
		break;
	}
}

const struct page_def pd_time = {
	.name = "Time & date",
	.build = time_build,
	.act = time_act,
	.tick_ms = 1000,
	.poll = time_poll,
};

/* --------------------------------------------------- Developer options */

enum { V_FRAMETIME = 1, V_OFF };

static void dev_build(struct page *p)
{
	struct wlist *l = &p->wl;

	wl_begin(l, l->view_top);
	wl_toggle(l, V_FRAMETIME, "Show frame time",
		  "A readout in the corner, in ms",
		  sysconf_get_bool(SC_DEV_FRAMETIME, 0));
	wl_row(l, V_OFF, "Turn off developer options", NULL, NULL, 0);
	wl_end(l);
}

static void dev_act(struct page *p, int ev, int id)
{
	if (id == V_FRAMETIME) {
		if (sysconf_set_int(SC_DEV_FRAMETIME,
				    p->wl.rows[p->wl.focus].on))
			set_toast("Could not save the setting");
		frametime_reload();
	} else if (id == V_OFF) {
		if (sysconf_set_int(SC_DEV_OPTIONS, 0)) {
			set_toast("Could not save the setting");
			return;
		}
		frametime_reload();
		set_toast("Developer options are off");
		nav_pop();
	}
}

const struct page_def pd_dev = {
	.name = "Developer options",
	.build = dev_build,
	.act = dev_act,
};
