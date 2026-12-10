// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * setpages - the Settings list, and the pages that open from it that are
 * small: Security lists what it will hold as rows that are not there yet,
 * Battery and Storage say that their page is coming. Display is dispage.c,
 * Customization is custpage.c, System is syspage.c, About is about.c.
 */
#include <stdio.h>

#include "about.h"
#include "custpage.h"
#include "dispage.h"
#include "i18n.h"
#include "icons.h"
#include "nav.h"
#include "setpages.h"
#include "sysconf.h"
#include "sysinfo.h"
#include "syspage.h"
#include "wlist.h"

/* ------------------------------------------------------ the list */

enum { E_BATTERY = 1, E_STORAGE, E_DISPLAY, E_CUSTOM, E_SECURITY, E_SYSTEM,
       E_ABOUT };

/* "<N>% used - <X> free" of X7DATA, read now */
static void storage_sub(char *dst, size_t n)
{
	unsigned long long total, avail;
	char free_s[24];

	if (sysinfo_data(&total, &avail)) {
		snprintf(dst, n, "%s", T("Not available"));
		return;
	}
	if (avail > total)
		avail = total;
	sysinfo_size(free_s, sizeof(free_s), avail);
	snprintf(dst, n, T("%d%% used - %s free"),
		 (int)(((total - avail) * 100 + total / 2) / total), free_s);
}

static void settings_build(struct page *p)
{
	char sub[88], ver[48];

	wl_begin(&p->wl, p->wl.view_top);
	p->wl.peek = 1;		/* the sixth entry shows under the hints */
	wl_entry(&p->wl, E_BATTERY, ICON_BATTERY, T("Battery"),
		 T("View power management"));
	storage_sub(sub, sizeof(sub));
	wl_entry(&p->wl, E_STORAGE, ICON_STORAGE, T("Storage"), sub);
	wl_entry(&p->wl, E_DISPLAY, ICON_DISPLAY, T("Display"),
		 T("Dark mode, sleep, brightness"));
	wl_entry(&p->wl, E_CUSTOM, ICON_PALETTE, T("Customization"),
		 T("Cartridge colors"));
	wl_entry(&p->wl, E_SECURITY, ICON_SECURITY, T("Security"),
		 T("Device lock, child mode"));
	wl_entry(&p->wl, E_SYSTEM, ICON_SYSTEM, T("System"),
		 T("Languages, buttons, time"));
	sysinfo_version(ver, sizeof(ver));
	snprintf(sub, sizeof(sub), T("%s, X7 Game %s"), sysconf_device_name(),
		 ver);
	wl_entry(&p->wl, E_ABOUT, ICON_ABOUT, T("About handheld"), sub);
	wl_end(&p->wl);
#ifdef X7_HEADLESS
	/* the test build says what the list shows */
	fprintf(stderr, "x7fe: settings Storage=%s About=%s\n",
		p->wl.rows[1].sub, p->wl.rows[6].sub);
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
	case E_CUSTOM:
		nav_push(&pd_custom, NULL);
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
	.name = N_("Settings"),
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
	snprintf(line, sizeof(line), T("The %s page is coming soon."),
		 T(what));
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

const struct page_def pd_battery = { .name = N_("Battery"),
				     .build = battery_build };
const struct page_def pd_storage = { .name = N_("Storage"),
				     .build = storage_build };

static void security_build(struct page *p)
{
	wl_begin(&p->wl, p->wl.view_top);
	wl_disabled(&p->wl, 1, T("Device lock"));
	wl_disabled(&p->wl, 2, T("Child mode"));
	wl_end(&p->wl);
}

const struct page_def pd_security = { .name = N_("Security"),
				      .build = security_build };
