// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * setpages - the Settings list. The pages that open from it are files of
 * their own: Storage is storage.c, Memory is mempage.c, Display is
 * dispage.c, Sound is sndpage.c, Customization is custpage.c, Security is
 * secpage.c, System is syspage.c, About is about.c, Battery is batpage.c.
 */
#include <stdio.h>

#include "about.h"
#include "appspage.h"
#include "batpage.h"
#include "custpage.h"
#include "dispage.h"
#include "i18n.h"
#include "icons.h"
#include "mempage.h"
#include "nav.h"
#include "secpage.h"
#include "setpages.h"
#include "sndpage.h"
#include "sysconf.h"
#include "sysinfo.h"
#include "syspage.h"
#include "wlist.h"

/* ------------------------------------------------------ the list */

enum { E_BATTERY = 1, E_STORAGE, E_MEMORY, E_DISPLAY, E_SOUND, E_CUSTOM,
       E_APPS, E_SECURITY, E_SYSTEM, E_ABOUT };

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
	p->wl.peek = 1;		/* the fifth entry peeks above the hints */
	wl_entry(&p->wl, E_BATTERY, ICON_BATTERY, T("Battery"),
		 T("View power management"));
	storage_sub(sub, sizeof(sub));
	wl_entry(&p->wl, E_STORAGE, ICON_STORAGE, T("Storage"), sub);
	/* Memory right under Storage (ICON_SYSTEM stands in until a RAM
	 * chip icon exists) */
	mempage_sub(sub, sizeof(sub));
	wl_entry(&p->wl, E_MEMORY, ICON_SYSTEM, T("Memory"), sub);
	wl_entry(&p->wl, E_DISPLAY, ICON_DISPLAY, T("Display"),
		 T("Dark mode, sleep, brightness"));
	/* Sound right under Display (the owner's order) */
	wl_entry(&p->wl, E_SOUND, ICON_VOL3, T("Sound"),
		 T("Button sounds and their volume"));
	wl_entry(&p->wl, E_CUSTOM, ICON_PALETTE, T("Customization"),
		 T("Cartridge colors"));
	/* the owner's order: apps are content, Security is the device.
	 * ICON_APPS/ICON_ROOT have no baked mask (no design document), so
	 * ICON_SYSTEM stands in until one exists, as Memory already does */
	wl_entry(&p->wl, E_APPS, ICON_SYSTEM, T("Apps"),
		 T("Built-in and card apps"));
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
	{
		/* the test build says what the list shows */
		int i, about = 0;

		for (i = 0; i < p->wl.n; i++)
			if (p->wl.rows[i].id == E_ABOUT)
				about = i;
		fprintf(stderr, "x7fe: settings Storage=%s About=%s\n",
			p->wl.rows[1].sub, p->wl.rows[about].sub);
		/* every row's place, id and subtitle: the Settings > Apps
		 * entry's position and its subtitle (phase C, check C18) */
		for (i = 0; i < p->wl.n; i++)
			fprintf(stderr, "x7fe: settings row %d: %d|%s|%s\n", i,
				p->wl.rows[i].id, p->wl.rows[i].title,
				p->wl.rows[i].sub);
	}
#endif
}

static void settings_act(struct page *p, int ev, int id)
{
	switch (id) {
	case E_BATTERY:
		nav_push(&pd_batpage, NULL);
		break;
	case E_STORAGE:
		nav_push(&pd_storage, NULL);
		break;
	case E_MEMORY:
		nav_push(&pd_memory, NULL);
		break;
	case E_DISPLAY:
		nav_push(&pd_display, NULL);
		break;
	case E_CUSTOM:
		nav_push(&pd_custom, NULL);
		break;
	case E_APPS:
		nav_push(&pd_apps, NULL);
		break;
	case E_SECURITY:
		nav_push(&pd_security, NULL);
		break;
	case E_SYSTEM:
		nav_push(&pd_system, NULL);
		break;
	case E_SOUND:
		nav_push(&pd_sound, NULL);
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
