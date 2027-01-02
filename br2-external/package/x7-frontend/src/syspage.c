// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * syspage - System: Languages, Buttons and System profiles (not there
 * yet), Time & date, the BIOS Checklist, Developer options (once they are
 * unlocked on the About page) and Reset all settings.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "app.h"
#include "appstore.h"
#include "biospage.h"
#include "bugrep.h"
#include "games.h"
#include "gamepad.h"
#include "clockpick.h"
#include "devopts.h"
#include "devdiag.h"
#include "i18n.h"
#include "frameclock.h"
#include "page.h"
#include "pinpick.h"
#include "radio.h"
#include "reset.h"
#include "security.h"
#include "sysclock.h"
#include "sysconf.h"
#include "syspage.h"
#include "statusbar.h"
#include "toast.h"
#include "usbxfer.h"
#include "wlist.h"
#ifdef X7_HEADLESS
#include "widgetdemo.h"
#endif

/* ------------------------------------------------------------ System */

enum { Y_LANG = 1, Y_BUTTONS, Y_PROFILES, Y_TIME, Y_BIOS, Y_SWITCH, Y_RESUME,
       Y_USB, Y_XFER, Y_DEV, Y_RESET, Y_HOLD, Y_GAMES, Y_DEMO = 100 };

/* "Hold FN for": 0.5 s to 5 s in half seconds (SC_GS_HOLD_* in sysconf.h) */
static const char *const hold_opts[] = {
	N_("0.5 s"), N_("1 s"), N_("1.5 s"), N_("2 s"), N_("2.5 s"),
	N_("3 s"), N_("3.5 s"), N_("4 s"), N_("4.5 s"), N_("5 s"),
};
#define HOLD_N	((int)(sizeof(hold_opts) / sizeof(hold_opts[0])))

/* "Games in the switcher": SC_GS_GAMES_MIN to SC_GS_GAMES_MAX */
static const char *const games_opts[] = {
	/* i18n: no */
	"5", "10", "15", "20", "25", "30", "40", "50", "75", "100",
};
#define GAMES_N	((int)(sizeof(games_opts) / sizeof(games_opts[0])))

/* "When connected to a computer": USB debugging is only offered while the
 * USB debug shell developer option is on */
static const char *const usb_opts_dbg[] = {
	N_("Ask"), N_("Transfer files"), N_("USB debugging"),
	N_("Charge only"),
};
static const char *const usb_opts_plain[] = {
	N_("Ask"), N_("Transfer files"), N_("Charge only"),
};
#define USB_N_DBG	((int)(sizeof(usb_opts_dbg) / sizeof(usb_opts_dbg[0])))
#define USB_N_PLAIN	((int)(sizeof(usb_opts_plain) / \
			       sizeof(usb_opts_plain[0])))

static int usb_pos(int mode, int dbg)
{
	if (mode == USB_CONNECT_FILES)
		return 1;
	if (mode == USB_CONNECT_DEBUG && dbg)
		return 2;
	if (mode == USB_CONNECT_CHARGE)
		return dbg ? 3 : 2;
	return 0;
}

static int usb_mode(int pos, int dbg)
{
	if (pos == 0)
		return USB_CONNECT_ASK;
	if (pos == 1)
		return USB_CONNECT_FILES;
	if (dbg && pos == 2)
		return USB_CONNECT_DEBUG;
	return USB_CONNECT_CHARGE;
}

/* the options the radio list was opened with: the callback maps its row
 * with them, not with the switch as it may stand now */
static int usb_dbg_shown;

static void usb_picked(int idx, void *ctx)
{
	(void)ctx;
	if (usbx_connect_set(usb_mode(idx, usb_dbg_shown)))
		set_toast(T("Could not save the setting"));
}

static int hold_pos(void)
{
	return (sysconf_gs_hold_ms() - SC_GS_HOLD_MIN) / SC_GS_HOLD_STEP;
}

static void hold_picked(int idx, void *ctx)
{
	(void)ctx;
	if (idx >= 0 && idx < HOLD_N &&
	    sysconf_set_int(SC_GS_HOLD_MS,
			    SC_GS_HOLD_MIN + idx * SC_GS_HOLD_STEP))
		set_toast(T("Could not save the setting"));
}

/* the choice in force: the last one that is not above the setting (a number
 * between two of them can be in the file) */
static int games_pos(void)
{
	int i = GAMES_N - 1;

	while (i > 0 && atoi(games_opts[i]) > sysconf_gs_games())
		i--;
	return i;
}

static void games_picked(int idx, void *ctx)
{
	(void)ctx;
	if (idx >= 0 && idx < GAMES_N &&
	    sysconf_set_int(SC_GS_GAMES, atoi(games_opts[idx])))
		set_toast(T("Could not save the setting"));
}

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
#ifdef X7_SOON
	/* hidden for now (docs/FRONTEND-HANDOFF.md "Hidden for now"): build
	 * with -DX7_SOON to bring the two greyed rows back */
	wl_disabled(l, Y_BUTTONS, T("Buttons"));
	wl_disabled(l, Y_PROFILES, T("System profiles"));
#endif
	wl_row(l, Y_TIME, T("Time & date"), NULL, NULL, WF_CHEVRON);
	/* Game Switcher and power resume (docs/GAME-SWITCHER.md): both on
	 * by default, as the features are */
	wl_toggle(l, Y_SWITCH, T("Game Switcher"),
		  T("Hold FN on Home; hold FN in a game to save and switch"),
		  sysconf_get_bool(SC_GAME_SWITCHER, 1));
	/* only while the switcher is on: the in-game hold's time, and how
	 * many games it shows */
	if (sysconf_get_bool(SC_GAME_SWITCHER, 1)) {
		wl_choice(l, Y_HOLD, T("Hold FN for"), hold_opts, HOLD_N,
			  hold_pos());
		wl_choice(l, Y_GAMES, T("Games in the switcher"), games_opts,
			  GAMES_N, games_pos());
	}
	wl_toggle(l, Y_RESUME, T("Resume after power off"),
		  T("POWER in a game saves your place; the next start goes back to it"),
		  sysconf_get_bool(SC_POWER_RESUME, 1));
	{
		int dbg = devopts_get(DEVOPT_USB_SHELL);

		wl_choice(l, Y_USB, T("When connected to a computer"),
			  dbg ? usb_opts_dbg : usb_opts_plain,
			  dbg ? USB_N_DBG : USB_N_PLAIN,
			  usb_pos(usbx_connect_get(), dbg));
	}
	wl_row(l, Y_XFER, T("Transfer files"), NULL, NULL, 0);
	/* unlocked by pressing A on Build number seven times (About) */
	if (sysconf_get_bool(SC_DEV_OPTIONS, 0))
		wl_row(l, Y_DEV, T("Developer options"), NULL, NULL,
		       WF_CHEVRON);
	wl_row(l, Y_RESET, T("Reset all settings"), NULL, NULL, WF_CHEVRON);
#ifdef X7_HEADLESS
	if (widgetdemo_wanted())
		wl_row(l, Y_DEMO, "Widget demo", "Every kind of row", NULL,
		       WF_CHEVRON);
#endif
	/* last, so every row above keeps its place in scripts and muscle
	 * memory: the checklist opens from here */
	wl_row(l, Y_BIOS, T("BIOS Checklist"), NULL,
	       T("BIOS files, checked by MD5"), WF_CHEVRON);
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
	case Y_BIOS:
		nav_push(&pd_bios, NULL);
		break;
	case Y_SWITCH:
		if (sysconf_set_int(SC_GAME_SWITCHER,
				    p->wl.rows[p->wl.focus].on))
			set_toast(T("Could not save the setting"));
		break;
	case Y_HOLD:
		if (ev == WL_ACTIVATE)
			radio_open(N_("Hold FN for"), hold_opts, HOLD_N,
				   p->wl.rows[p->wl.focus].pos, hold_picked,
				   NULL);
		else
			hold_picked(p->wl.rows[p->wl.focus].pos, NULL);
		break;
	case Y_GAMES:
		if (ev == WL_ACTIVATE)
			radio_open(N_("Games in the switcher"), games_opts,
				   GAMES_N, p->wl.rows[p->wl.focus].pos,
				   games_picked, NULL);
		else
			games_picked(p->wl.rows[p->wl.focus].pos, NULL);
		break;
	case Y_RESUME:
		if (sysconf_set_int(SC_POWER_RESUME,
				    p->wl.rows[p->wl.focus].on))
			set_toast(T("Could not save the setting"));
		break;
	case Y_USB: {
		/* the row's own options: the switch may have changed since it
		 * was filled */
		const struct wrow *r = wl_focused(&p->wl);
		int dbg = r->opts == usb_opts_dbg;

		if (ev == WL_ACTIVATE) {
			usb_dbg_shown = dbg;
			radio_open(N_("When connected to a computer"),
				   dbg ? usb_opts_dbg : usb_opts_plain,
				   dbg ? USB_N_DBG : USB_N_PLAIN,
				   r->pos, usb_picked, NULL);
		} else if (usbx_connect_set(usb_mode(r->pos, dbg))) {
			set_toast(T("Could not save the setting"));
			system_build(p);
		}
		break;
	}
	case Y_XFER:
		if (ev == WL_ACTIVATE)
			usbx_manual();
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

enum { T_DATE = 1, T_TIME, T_24H, T_SHOW };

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
	/* off by default: there is no clock battery, so the time is often
	 * wrong after the console was off */
	wl_toggle(l, T_SHOW, T("Show time in status bar"), NULL, ui_clock_shown());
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
	case T_SHOW:
		/* the same: the header shows or drops the time at once (the
		 * toggle's redraw is a full one, and the minute changes) */
		if (sysconf_set_int(SC_CLOCK_SHOW,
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

enum { V_FRAMETIME = 1, V_USB, V_CONSOLE, V_REPORT, V_NEOCACHE, V_OFF,
       V_GAMEPAD, V_SYSTEMS };

/* Create bug report: 1 asked (the row says so in the next frame), 2 that
 * frame is up, the report is made at the next step */
static int report_step;
/* Delete Neo Geo cache: the same steps */
static int neocache_step;

/* a Developer options run still stepping (report or cache delete): the
 * USB question waits for it */
int syspage_busy(void)
{
	return report_step != 0 || neocache_step != 0;
}

/* The Neo Geo core's ROM cache files (launch.c's rom_cache_built()): a
 * folder fbalpha2012_neogeo_cache in a game's save folder, under
 * /share/saves and every /share/saves-<profile>, at the top of a system's
 * folder or under .folders/. Each one found goes with rm_tree() (no links
 * followed, never off the card's file system); the next start of the game
 * builds its file again. Bounded in depth. Folders deleted, -1 on a
 * failure; *freed the bytes. */
#define NEOCACHE_DIR	"fbalpha2012_neogeo_cache"

static int neocache_walk(const char *dir, dev_t dev, int depth,
			 unsigned long long *freed)
{
	char child[700];
	struct dirent *de;
	struct stat st;
	int n = 0, r;
	DIR *d;

	if (depth > 8 || !(d = opendir(dir)))
		return 0;
	while ((de = readdir(d))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (snprintf(child, sizeof(child), "%s/%s", dir, de->d_name) >=
		    (int)sizeof(child))
			continue;
		if (lstat(child, &st) || !S_ISDIR(st.st_mode) ||
		    st.st_dev != dev)
			continue;
		if (!strcmp(de->d_name, NEOCACHE_DIR)) {
			unsigned long long f = 0;

			if (rm_tree(child, &f))
				n = -1;
			else if (n >= 0)
				n++;
			*freed += f;
		} else {
			r = neocache_walk(child, dev, depth + 1, freed);
			if (r < 0)
				n = -1;
			else if (n >= 0)
				n += r;
		}
	}
	closedir(d);
	return n;
}

static int neocache_delete(unsigned long long *freed)
{
	char share[600], dir[600 + 1 + 256];
	struct dirent *de;
	struct stat st;
	int n = 0, r;
	DIR *d;

	*freed = 0;
	path_of(share, sizeof(share), "/share");
	if (!(d = opendir(share)))
		return 0;
	while ((de = readdir(d))) {
		if (strcmp(de->d_name, "saves") && strncmp(de->d_name, "saves-", 6))
			continue;
		snprintf(dir, sizeof(dir), "%s/%s", share, de->d_name);
		if (lstat(dir, &st) || !S_ISDIR(st.st_mode))
			continue;
		r = neocache_walk(dir, st.st_dev, 0, freed);
		if (r < 0)
			n = -1;
		else if (n >= 0)
			n += r;
	}
	closedir(d);
	return n;
}

static void neocache_now(void)
{
	unsigned long long freed;
	char msg[200];
	int n = neocache_delete(&freed);

	neocache_step = 0;
	fprintf(stderr, "x7fe: neo geo cache: %d folders, %llu bytes\n", n,
		freed);
	if (n < 0)
		set_toast(T("Could not delete all of the Neo Geo cache"));
	else if (!n)
		set_toast(T("There is no Neo Geo cache to delete"));
	else {
		snprintf(msg, sizeof(msg), T("Neo Geo cache deleted: %llu MB"),
			 (freed + (1 << 19)) >> 20);
		set_toast(msg);
	}
}

static void dev_build(struct page *p)
{
	struct wlist *l = &p->wl;

	wl_begin(l, l->view_top);
	wl_toggle(l, V_FRAMETIME, T("Show frame time"),
		  T("A readout in the corner, in ms"),
		  sysconf_get_bool(SC_DEV_FRAMETIME, 0));
	/* the system's own, from /boot/x7game/devopts */
	wl_toggle(l, V_USB, T("USB debug shell"),
		  T("A root shell on the USB cable"),
		  devopts_get(DEVOPT_USB_SHELL));
	wl_toggle(l, V_CONSOLE, T("Boot and shutdown text"),
		  T("Show the system messages while starting and stopping"),
		  devopts_get(DEVOPT_BOOT_CONSOLE));
	wl_row(l, V_REPORT, T("Create bug report"),
	       report_step ? T("Creating the report...") :
	       T("A file for a PC, in x7game/logs"), NULL, 0);
	wl_row(l, V_NEOCACHE, T("Delete Neo Geo cache"),
	       neocache_step ? T("Deleting...") :
	       T("The big games' graphics and sound files: made again at their next start"),
	       NULL, 0);
	wl_row(l, V_GAMEPAD, T("Gamepad tester"),
	       T("Show each button as you press it"), NULL, WF_CHEVRON);
	wl_row(l, V_SYSTEMS, T("System visibility"),
	       T("Show why systems and files are hidden"), NULL, WF_CHEVRON);
	wl_row(l, V_OFF, T("Turn off developer options"), NULL, NULL, 0);
	wl_end(l);
}

/* x7-bugreport, run once its row has said so on the screen */
static void report_now(void)
{
	char where[200], msg[260];
	int rc = bugrep_run(where, sizeof(where));

	report_step = 0;
	if (rc == 0) {
		snprintf(msg, sizeof(msg), T("Bug report saved: %s"), where);
		set_toast(msg);
	} else {
		set_toast(T("Could not create the bug report"));
	}
}

static int dev_anim(struct page *p, double dt)
{
	static long long asked;

	if (report_step == 1) {
		report_step = 2;	/* drawn after this step */
		asked = now_ms();
	} else if (report_step == 2) {
#ifdef X7_HEADLESS
		/* the test build can hold the frame, for its picture */
		const char *e = getenv("X7FE_BUGREPORT_HOLD_MS");

		if (e && now_ms() < asked + atoll(e))
			return 1;
#endif
		(void)asked;
		report_now();
		dev_build(p);
		ui_seq++;
	}
	if (neocache_step == 1) {
		neocache_step = 2;	/* "Deleting..." drawn after this step */
	} else if (neocache_step == 2) {
		neocache_now();
		dev_build(p);
		ui_seq++;
	}
	return wl_tick(&p->wl, dt);
}

/* the buttons wait while the report is made or the cache deleted */
static int dev_key(struct page *p, int k)
{
	(void)p;
	(void)k;
	return report_step != 0 || neocache_step != 0;
}

/* left with a report asked for (the tab switched): it is made all the
 * same, its toast shows where the user is; so is the cache deleted */
static void dev_leave(struct page *p)
{
	(void)p;
	if (report_step)
		report_now();
	if (neocache_step)
		neocache_now();
}

/* the wheel guarded the root shell: ok when the PIN matched */
static void usb_guard_done(int ok, void *ctx)
{
	struct page *p = ctx;

	if (!ok)
		return;		/* the page below shows the shell still shut */
	if (devopts_set(DEVOPT_USB_SHELL, 1))
		set_toast(T("Could not save the setting"));
	/* the wheel's close built the page below before this ran, with the
	 * saved state of that moment, and while the close still slides
	 * nav_refresh() does nothing: fill the page here, as secpage.c's
	 * refresh() does, so the row shows the shell as it is now */
	if (p && p->def->build)
		p->def->build(p);
	nav_refresh();	/* the row shows what is saved now */
}

static void dev_act(struct page *p, int ev, int id)
{
	if (id == V_USB || id == V_CONSOLE) {
		int on = p->wl.rows[p->wl.focus].on;

		if (id == V_USB && on && sec_pin_set()) {
			/* the root shell is what a PIN guards: the wheel
			 * comes up first and the shell opens only when the
			 * PIN matched. The row sits flipped meanwhile; the
			 * wheel's close builds the page below from the
			 * saved state before done() runs, so a cancel or a
			 * wrong PIN leaves it showing the shell shut again
			 * and a right PIN rebuilds it in usb_guard_done() */
			sec_confirm_pin(T("USB debug shell"),
					usb_guard_done, p);
			return;
		}
		if (devopts_set(id == V_USB ? DEVOPT_USB_SHELL :
				DEVOPT_BOOT_CONSOLE, on))
			set_toast(T("Could not save the setting"));
	} else if (id == V_REPORT) {
		report_step = 1;
	} else if (id == V_NEOCACHE) {
		neocache_step = 1;
	} else if (id == V_FRAMETIME) {
		if (sysconf_set_int(SC_DEV_FRAMETIME,
				    p->wl.rows[p->wl.focus].on))
			set_toast(T("Could not save the setting"));
		frametime_reload();
	} else if (id == V_GAMEPAD) {
		nav_push(&pd_gamepad, NULL);
	} else if (id == V_SYSTEMS) {
		nav_push(&pd_devsystems, NULL);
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
	.key = dev_key,
	.anim = dev_anim,
	.leave = dev_leave,
};
