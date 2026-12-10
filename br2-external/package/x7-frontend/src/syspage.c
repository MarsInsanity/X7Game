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
#include "i18n.h"
#include "nav.h"
#include "radio.h"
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

/* the Languages page: every language in its own name */
static const char *lang_names[16];

static void lang_picked(int idx, void *ctx)
{
	(void)ctx;
	/* not saved: the language stays (a switch now would come undone at
	 * the next start, and the boot partition's copy would disagree) */
	if (sysconf_set(SC_LANGUAGE, i18n_id(idx))) {
		set_toast(T("Could not save the setting"));
		return;
	}
	/* every text changes at once (the pages are filled again as they
	 * come up); the boot partition's copy follows */
	i18n_set(idx);
}

static void open_languages(void)
{
	int i, n = i18n_count();

	if (n > (int)(sizeof(lang_names) / sizeof(lang_names[0])))
		n = (int)(sizeof(lang_names) / sizeof(lang_names[0]));
	for (i = 0; i < n; i++)
		lang_names[i] = i18n_name(i);
	radio_open(N_("Languages"), lang_names, n, i18n_current(),
		   lang_picked, NULL);
}

static void system_build(struct page *p)
{
	struct wlist *l = &p->wl;

	wl_begin(l, l->view_top);
	wl_row(l, Y_LANG, T("Languages"), NULL, i18n_name(i18n_current()),
	       WF_CHEVRON);
	wl_disabled(l, Y_BUTTONS, T("Buttons"));
	wl_disabled(l, Y_PROFILES, T("System profiles"));
	wl_row(l, Y_TIME, T("Time & date"), NULL, NULL, WF_CHEVRON);
	/* unlocked by pressing A on Build number three times (About) */
	if (sysconf_get_bool(SC_DEV_OPTIONS, 0))
		wl_row(l, Y_DEV, T("Developer options"), NULL, NULL,
		       WF_CHEVRON);
	wl_row(l, Y_RESET, T("Reset all settings"), NULL, NULL, WF_CHEVRON);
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
	case Y_LANG:
		open_languages();
		break;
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
	.name = N_("System"),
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
		snprintf(date, dn, "%s", T("Not set"));
		snprintf(time_s, tn, "%s", T("Not set"));
		return;
	}
	snprintf(date, dn, "%04d-%02d-%02d", tm.tm_year + 1900,
		 tm.tm_mon + 1, tm.tm_mday);
	if (sysclock_24h())
		snprintf(time_s, tn, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min,
			 tm.tm_sec);
	else
		snprintf(time_s, tn, tm.tm_hour < 12 ?
			 T("%d:%02d:%02d AM") : T("%d:%02d:%02d PM"),
			 tm.tm_hour % 12 ? tm.tm_hour % 12 : 12, tm.tm_min,
			 tm.tm_sec);
}

static void time_build(struct page *p)
{
	struct wlist *l = &p->wl;

	format_now(shown_date, sizeof(shown_date), shown_time,
		   sizeof(shown_time));
#ifdef X7_HEADLESS
	/* the test build says what the clock shows */
	fprintf(stderr, "x7fe: time row %s 24h=%d\n", shown_time,
		sysclock_24h());
#endif
	wl_begin(l, l->view_top);
	wl_row(l, T_DATE, T("Date"), NULL, shown_date, WF_CHEVRON);
	wl_row(l, T_TIME, T("Time"), NULL, shown_time, WF_CHEVRON);
	wl_toggle(l, T_24H, T("24-hour clock"), NULL, sysclock_24h());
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
			set_toast(T("Could not save the setting"));
		break;
	}
}

const struct page_def pd_time = {
	.name = N_("Time & date"),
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
	wl_toggle(l, V_FRAMETIME, T("Show frame time"),
		  T("A readout in the corner, in ms"),
		  sysconf_get_bool(SC_DEV_FRAMETIME, 0));
	wl_row(l, V_OFF, T("Turn off developer options"), NULL, NULL, 0);
	wl_end(l);
}

static void dev_act(struct page *p, int ev, int id)
{
	if (id == V_FRAMETIME) {
		if (sysconf_set_int(SC_DEV_FRAMETIME,
				    p->wl.rows[p->wl.focus].on))
			set_toast(T("Could not save the setting"));
		frametime_reload();
	} else if (id == V_OFF) {
		if (sysconf_set_int(SC_DEV_OPTIONS, 0)) {
			set_toast(T("Could not save the setting"));
			return;
		}
		frametime_reload();
		set_toast(T("Developer options are off"));
		nav_pop();
	}
}

const struct page_def pd_dev = {
	.name = N_("Developer options"),
	.build = dev_build,
	.act = dev_act,
};
