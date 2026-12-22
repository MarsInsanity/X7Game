// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * about - the About handheld page.
 *
 * Its readings come from sysinfo.c and are read again every second while
 * the page is up (the up time is live). The first row, the device name,
 * opens a keyboard page; the Build number row counts presses of A: the
 * seventh one unlocks the Developer options (dev_options=1 in the system
 * settings), the way Android does it, with a countdown on the way.
 *
 * The top of the page is aboutcards.c's: the banner and "Device facts", a
 * row of five cards (CPU, Memory, Storage, Display, Battery). Both are rows
 * of the list, so they scroll up out of view as the list is walked down and
 * come back with Up; the page opens on the cards, A on one opens its page.
 *
 * Right to left (docs/RTL-PLAN.md 2.4) the list mirrors itself (wlist.c);
 * on the Device name page the label and the placeholder are at the right
 * and the name typed follows its own direction, as Search's query does.
 * The keyboard stays unmirrored (D4).
 */
/* rtl: mirrored */
#include <stdio.h>
#include <string.h>

#include "about.h"
#include "aboutcards.h"
#include "egg.h"
#include "app.h"
#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "kbd.h"
#include "legal.h"
#include "mirror.h"
#include "page.h"
#include "sysconf.h"
#include "sysinfo.h"
#include "toast.h"
#include "wlist.h"

enum {
	A_NAME = 1, A_MODEL, A_VERSION, A_KERNEL, A_UPTIME, A_BUILD,
	A_BAT, A_CHG, A_DUSED, A_DFREE, A_DTOTAL, A_SD, A_SDSIZE,
	A_SDNAME, A_SDMAKER, A_RAM, A_LIC, A_ATTR,
	A_FACTS,		/* the Device facts cards */
};

static int card_sel;		/* the card picked (kept over a rebuild) */

#define BUILD_TAPS	7	/* presses of A on Build number that unlock */
#define COUNT_FROM	4	/* steps left when the countdown shows */

static int taps;		/* presses since the page opened */
static int vtaps;		/* the same on X7 Game version */
#define EGG_TAPS	5	/* presses of A on the version that open the
				   Easter egg (egg.c); nothing says so */

/* what does not change while the system runs, read when the page opens
 * (not every second with the up time) */
static char a_model[48], a_version[48], a_kernel[64], a_build[48];

/* the Build number row: A seven times turns the Developer options on. The
 * first presses say nothing, so a single stray press doesn't announce
 * anything; from then on a toast counts the steps that are left. */
static void build_tap(void)
{
	char msg[64];
	int left;

	if (sysconf_get_bool(SC_DEV_OPTIONS, 0)) {
		set_toast(T("No need, you are already a developer"));
		taps = 0;
		return;
	}
	left = BUILD_TAPS - ++taps;
	if (left > COUNT_FROM)
		return;
	if (left > 0) {
		snprintf(msg, sizeof(msg),
			 i18n_ntr("You are now %d steps away from being a "
				  "developer", left), left);
		set_toast(msg);
		return;
	}
	taps = 0;
	if (sysconf_set_int(SC_DEV_OPTIONS, 1))
		set_toast(T("Could not save the setting"));
	else
		set_toast(T("Hooray! You are now a developer"));
}

/* ---------------------------------------------------------- the page */

#ifdef X7_HEADLESS
/* the test build lists the readings once, when the page opens */
static void trace_rows(const struct wlist *l)
{
	int i;

	for (i = 0; i < l->n; i++)
		if (l->rows[i].kind == W_INFO || l->rows[i].kind == W_ROW)
			fprintf(stderr, "x7fe: about %s=%s\n",
				l->rows[i].title, l->rows[i].value);
}
#endif

/* the card picked, as the list holds it now: read before the rows are
 * made again (a press and the next press can come before the animation
 * hook has seen the first) */
static void card_sync(const struct wlist *l)
{
	int i;

	for (i = 0; i < l->n; i++)
		if (l->rows[i].kind == W_STRIP)
			card_sel = l->rows[i].pos;
}

static void about_build(struct page *p)
{
	struct sys_battery bat;
	struct sys_sd sd;
	unsigned long long total, avail;
	char a[48], b[48], c[112];
	int fresh = !p->built;
	struct wlist *l = &p->wl;

	if (!fresh)
		card_sync(l);
	if (fresh) {
		taps = 0;
		vtaps = 0;
		card_sel = 0;
		sysinfo_model(a_model, sizeof(a_model));
		sysinfo_version(a_version, sizeof(a_version));
		sysinfo_kernel(a_kernel, sizeof(a_kernel));
		sysinfo_build(a_build, sizeof(a_build));
	}
	wl_begin(l, l->view_top);
	/* the banner and the cards, read again with the rest every second */
	aboutcards_fill();
	wl_hero(l, ABOUT_HERO_H, aboutcards_hero);
	wl_section(l, T("Device facts"));
	wl_strip(l, A_FACTS, ABOUT_STRIP_H, FACT_N, card_sel, aboutcards_strip);
	wl_row(l, A_NAME, T("Device name"), NULL, sysconf_device_name(),
	       WF_CHEVRON);
	wl_info(l, A_MODEL, T("Model"), a_model);
	wl_info(l, A_VERSION, T("X7 Game version"), a_version)->flags |=
		WF_SECRET;
	wl_info(l, A_KERNEL, T("Kernel version"), a_kernel);
	sysinfo_uptime(a, sizeof(a));
	wl_info(l, A_UPTIME, T("Up time"), a);
	wl_info(l, A_BUILD, T("Build number"), a_build)->flags |= WF_ACTION;

	wl_section(l, T("Status"));
	sysinfo_battery(&bat);
	if (bat.pct >= 0)
		snprintf(a, sizeof(a), "%d%%", bat.pct);
	else
		snprintf(a, sizeof(a), "%s", T("Not available"));
	wl_info(l, A_BAT, T("Battery"), a);
	wl_info(l, A_CHG, T("Charger"), bat.charging ? T("Plugged in") :
						    T("Not plugged in"));
	if (!sysinfo_data(&total, &avail)) {
		if (avail > total)
			avail = total;
		sysinfo_size(a, sizeof(a), total - avail);
		sysinfo_size(b, sizeof(b), avail);
		sysinfo_size(c, sizeof(c), total);
		wl_info(l, A_DUSED, T("X7DATA used"), a);
		wl_info(l, A_DFREE, T("X7DATA free"), b);
		wl_info(l, A_DTOTAL, T("X7DATA total"), c);
	} else {
		wl_info(l, A_DUSED, "X7DATA", T("Not available"));
	}
	sysinfo_sd(&sd);
	if (sd.bytes) {
		sysinfo_size(a, sizeof(a), sd.bytes);
		wl_info(l, A_SDSIZE, T("SD card size"), a);
	} else if (!sd.name[0] && !sd.maker[0]) {
		wl_info(l, A_SD, T("SD card"), T("Not available"));
	}
	if (sd.name[0])
		wl_info(l, A_SDNAME, T("SD card name"), sd.name);
	if (sd.maker[0])
		wl_info(l, A_SDMAKER, T("SD card maker"), sd.maker);
	if (!sysinfo_ram(&avail, &total)) {
		sysinfo_size(a, sizeof(a), avail);
		sysinfo_size(b, sizeof(b), total);
		snprintf(c, sizeof(c), T("%s of %s"), a, b);
		wl_info(l, A_RAM, T("Free memory"), c);
	}

	wl_section(l, T("Legal"));
	wl_row(l, A_LIC, T("Third party licenses"), NULL, NULL, WF_CHEVRON);
	wl_row(l, A_ATTR, T("Attribution"), NULL, NULL, WF_CHEVRON);
	wl_end(l);
#ifdef X7_HEADLESS
	if (fresh)
		trace_rows(l);
#endif
}

static void rename_open(void);

static void about_act(struct page *p, int ev, int id)
{
	if (id != A_BUILD)
		taps = 0;
	if (id != A_VERSION)
		vtaps = 0;
	switch (id) {
	case A_FACTS:
		aboutcards_open(p->wl.rows[p->wl.focus].pos);
		break;
	case A_VERSION:
		if (++vtaps >= EGG_TAPS) {
			vtaps = 0;
			egg_open();
		}
		break;
	case A_NAME:
		rename_open();
		break;
	case A_BUILD:
		build_tap();
		break;
	case A_LIC:
		nav_push(&pd_licenses, NULL);
		break;
	case A_ATTR:
		nav_push(&pd_attribution, NULL);
		break;
	}
}

/* the cards slide to the one picked (the list scrolls as it does); the
 * pick is kept for the next build */
static int about_anim(struct page *p, double dt)
{
	int moving = wl_tick(&p->wl, dt);

	card_sync(&p->wl);
	return aboutcards_anim(card_sel, dt) | moving;
}

static void about_leave(struct page *p)
{
	(void)p;
	aboutcards_leave();
}

const struct page_def pd_about = {
	.name = N_("About handheld"),
	.build = about_build,
	.act = about_act,
	.anim = about_anim,
	.leave = about_leave,
	.tick_ms = 1000,
};

/* ------------------------------------------------- the device name */

static char ren[SC_NAME_LIMIT + 8];	/* the text being typed */

static void rename_open(void)
{
	snprintf(ren, sizeof(ren), "%s", sysconf_device_name());
	kbd_open(1, ren);	/* a name starts each word in a capital */
	nav_push(&pd_rename, NULL);
}

/* the name without the spaces round it; an empty one gives the default
 * name back */
static void rename_save(void)
{
	char name[sizeof(ren)];
	char *s = ren;
	size_t n;

	while (*s == ' ')
		s++;
	n = strlen(s);
	while (n && s[n - 1] == ' ')
		n--;
	memcpy(name, s, n);
	name[n] = 0;
	if (sysconf_set(SC_DEVICE_NAME, n ? name : NULL)) {
		set_toast(T("Could not save the name"));
		return;		/* the page stays: fix it, or cancel */
	}
	nav_pop();
}

static int rename_key(struct page *p, int k)
{
	/* SELECT cancels; B on an empty field closes the page, as on the
	 * Rename page of a game */
	if (k == K_SELECT || (k == K_B && !ren[0])) {
		nav_pop();
		return 1;
	}
	if (kbd_key(k, ren, sizeof(ren), SC_NAME_LIMIT))
		rename_save();
	return 1;
}

/* the field the way the Rename page has it, then the keyboard */
static void rename_draw(struct page *p)
{
	rtl_text_start(40, 70, 15, C_INK2, T("Device name"));
	gfx_round_rect(40, 96, 560, 40, 10, C_BORDER);
	gfx_round_rect(42, 98, 556, 36, 8, C_PANEL);
	if (ren[0]) {
		int tw = gfx_text_width(20, ren);

		gfx_set_clip(42, 98, 598, 134);
		/* by the name's own direction (search.c's field) */
		if (gfx_text_is_rtl(ren)) {
			gfx_text_right(588, 106, 20, C_INK, ren);	/* rtl: same - the text's own direction */
			gfx_fill(584 - tw, 104, 2, 24, C_ACCENT);	/* rtl: same - its caret */
		} else {
			gfx_text(52, 106, 20, C_INK, ren);	/* rtl: same - the text's own direction */
			gfx_fill(52 + tw + 2, 104, 2, 24, C_ACCENT);	/* rtl: same - its caret */
		}
		gfx_set_clip(0, 0, 640, 480);
	} else {
		rtl_text_start(52, 106, 20, C_INK2, T("Type a name"));
	}
	kbd_draw();
}

static int rename_hints(struct page *p, const char *const **letters,
			const char *const **labels)
{
	static const char *const l[] = { "SELECT", "X", "Y", "B", "START",
					 "A" };
	static const char *n[] = { N_("CANCEL"), N_("SHIFT"), N_("SPACE"),
				   N_("DELETE"), N_("SAVE"), N_("TYPE") };

	n[3] = ren[0] ? N_("DELETE") : N_("CLOSE");
	*letters = l;
	*labels = n;
	return 6;
}

const struct page_def pd_rename = {
	.name = N_("Device name"),
	.key = rename_key,
	.draw = rename_draw,
	.hints = rename_hints,
	.flags = PF_KEYBOARD,
};
