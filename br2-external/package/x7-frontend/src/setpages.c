// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * setpages - the Settings list, and the pages that open from it. Display,
 * Security and System list what they will hold as rows that are not there
 * yet; Battery and Storage say that their page is coming.
 */
#include <stdio.h>

#include "about.h"
#include "icons.h"
#include "nav.h"
#include "setpages.h"
#include "sysconf.h"
#include "sysinfo.h"
#include "wlist.h"
#ifdef X7_HEADLESS
#include "widgetdemo.h"
#endif

/* ------------------------------------------------------ the list */

enum { E_BATTERY = 1, E_STORAGE, E_DISPLAY, E_SECURITY, E_SYSTEM, E_ABOUT };

/* "<N>% used - <X> free" of X7DATA, read now */
static void storage_sub(char *dst, size_t n)
{
	unsigned long long total, avail;
	char free_s[24];

	if (sysinfo_data(&total, &avail)) {
		snprintf(dst, n, "Not available");
		return;
	}
	if (avail > total)
		avail = total;
	sysinfo_size(free_s, sizeof(free_s), avail);
	snprintf(dst, n, "%d%% used - %s free",
		 (int)(((total - avail) * 100 + total / 2) / total), free_s);
}

static void settings_build(struct page *p)
{
	char sub[88], ver[48];

	wl_begin(&p->wl, p->wl.view_top);
	p->wl.peek = 1;		/* the sixth entry shows under the hints */
	wl_entry(&p->wl, E_BATTERY, ICON_BATTERY, "Battery",
		 "View power management");
	storage_sub(sub, sizeof(sub));
	wl_entry(&p->wl, E_STORAGE, ICON_STORAGE, "Storage", sub);
	wl_entry(&p->wl, E_DISPLAY, ICON_DISPLAY, "Display",
		 "Dark mode, sleep, brightness");
	wl_entry(&p->wl, E_SECURITY, ICON_SECURITY, "Security",
		 "Device lock, child mode");
	wl_entry(&p->wl, E_SYSTEM, ICON_SYSTEM, "System",
		 "Languages, buttons, time");
	sysinfo_version(ver, sizeof(ver));
	snprintf(sub, sizeof(sub), "%s, X7 Game %s", sysconf_device_name(),
		 ver);
	wl_entry(&p->wl, E_ABOUT, ICON_ABOUT, "About handheld", sub);
	wl_end(&p->wl);
#ifdef X7_HEADLESS
	/* the test build says what the list shows */
	fprintf(stderr, "x7fe: settings Storage=%s About=%s\n",
		p->wl.rows[1].sub, p->wl.rows[5].sub);
#endif
}

static void settings_act(struct page *p, int ev, int id)
{
	switch (id) {
	case E_BATTERY:
		nav_push(&pd_battery, NULL);
		break;
	case E_STORAGE:
		nav_push(&pd_storage, NULL);
		break;
	case E_DISPLAY:
		nav_push(&pd_display, NULL);
		break;
	case E_SECURITY:
		nav_push(&pd_security, NULL);
		break;
	case E_SYSTEM:
		nav_push(&pd_system, NULL);
		break;
	case E_ABOUT:
		nav_push(&pd_about, NULL);
		break;
	}
}

const struct page_def pd_settings = {
	.name = "Settings",
	.build = settings_build,
	.act = settings_act,
};

/* ------------------------------------------- the pages to come */

/* a page that is not made yet: one line, in the middle of the screen */
static void coming(struct page *p, const char *what)
{
	char line[64];

	wl_begin(&p->wl, p->wl.view_top);
	wl_spacer(&p->wl, 150, 0);
	snprintf(line, sizeof(line), "The %s page is coming soon.", what);
	wl_text(&p->wl, line);
	wl_end(&p->wl);
}

static void battery_build(struct page *p)
{
	coming(p, "Battery");
}

static void storage_build(struct page *p)
{
	coming(p, "Storage");
}

const struct page_def pd_battery = { .name = "Battery",
				     .build = battery_build };
const struct page_def pd_storage = { .name = "Storage",
				     .build = storage_build };

static void display_build(struct page *p)
{
	wl_begin(&p->wl, p->wl.view_top);
	wl_disabled(&p->wl, 1, "Dark mode");
	wl_disabled(&p->wl, 2, "Screen brightness");
	wl_disabled(&p->wl, 3, "Auto-dim");
	wl_disabled(&p->wl, 4, "Auto-sleep");
	wl_disabled(&p->wl, 5, "Blue light care");
	wl_disabled(&p->wl, 6, "Reading mode");
	wl_disabled(&p->wl, 7, "Color profiles");
	wl_disabled(&p->wl, 8, "Reduce motion");
	wl_end(&p->wl);
}

static void security_build(struct page *p)
{
	wl_begin(&p->wl, p->wl.view_top);
	wl_disabled(&p->wl, 1, "Device lock");
	wl_disabled(&p->wl, 2, "Child mode");
	wl_end(&p->wl);
}

enum { S_DEMO = 100 };

static void system_build(struct page *p)
{
	wl_begin(&p->wl, p->wl.view_top);
	wl_disabled(&p->wl, 1, "Languages");
	wl_disabled(&p->wl, 2, "Buttons");
	wl_disabled(&p->wl, 3, "System profiles");
	wl_disabled(&p->wl, 4, "Time & date");
	/* unlocked by pressing A on Build number three times (About) */
	if (sysconf_get_bool(SC_DEV_OPTIONS, 0))
		wl_disabled(&p->wl, 5, "Developer options");
	wl_disabled(&p->wl, 6, "Reset all settings");
#ifdef X7_HEADLESS
	if (widgetdemo_wanted())
		wl_row(&p->wl, S_DEMO, "Widget demo", "Every kind of row",
		       NULL, WF_CHEVRON);
#endif
	wl_end(&p->wl);
}

static void system_act(struct page *p, int ev, int id)
{
#ifdef X7_HEADLESS
	if (id == S_DEMO)
		nav_push(&pd_widgetdemo, NULL);
#endif
}

const struct page_def pd_display = { .name = "Display",
				     .build = display_build };
const struct page_def pd_security = { .name = "Security",
				      .build = security_build };
const struct page_def pd_system = { .name = "System",
				    .build = system_build,
				    .act = system_act };
