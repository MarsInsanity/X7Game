// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * appspage - Settings > Apps, see appspage.h.
 *
 * Right to left (docs/RTL-PLAN.md): the rows are mirrored by wlist.c; the
 * two things this page draws itself (the list's row and the app page's
 * header) mirror their boxes and text through mirror.h. The calls to
 * apps_icon_draw() and app_root_chip() pass a place the caller mirrored.
 */
/* rtl: mirrored */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "appicon.h"
#include "appperm.h"
#include "appstore.h"
#include "apps.h"
#include "appspage.h"
#include "dialog.h"
#include "games.h"		/* path_of() */
#include "gfx.h"
#include "i18n.h"
#include "launch.h"
#include "main.h"		/* now_ms() */
#include "mirror.h"
#include "secpage.h"
#include "security.h"
#include "setpages.h"
#include "sysinfo.h"
#include "theme.h"
#include "toast.h"
#include "wlist.h"

#define SCREEN_W	640
#define PAD		20
#define ROW_H		68	/* a wlist row with a subtitle (wlist.c) */
#define A_BASE		100	/* list rows: A_BASE + the apps[] index */
#define HEAD_H		150	/* the app page's wl_hero() */
#define CHIP_W		40	/* the ROOT chip's box (appicon.c) */

enum { A_OPEN = 1, A_STOP, A_PERMS, A_STORAGE, A_UNINSTALL, A_CHILD };

/* nav_push() takes no context: A on a list row remembers the app, and
 * the app page reads the same id through these */
static int page_index = -1;
static char page_id[32];
static char page_desc[400];

/* the child-mode link finishes when pd_app's leave() runs inside the first
 * nav_pop() (state is still ST_PAGE there): pop the list too, then push
 * Security and its Apps list. nav_push() ends the slide a nav_pop began. */
static int child_link;

/* --------------------------------------------------------- the sizes (D) */

/* the list's sizes are filled one app at a time, a slice on every tick:
 * a build shows what is known so far, so no frame walks 64 folders */
static struct appsize list_sz;
static char list_val[APPS_MAX][48];
static char list_id[APPS_MAX][40];
static unsigned char list_state[APPS_MAX];	/* 0 new, 1 walking, 2 done */
static int list_cur = -1;
static int list_dirty;

/* the one app page open gets its own walker and its own formatted values */
static struct appsize page_sz;
static char page_app[48], page_data[48], page_sub[128];
static unsigned char page_sz_state;		/* 0 new, 1 walking, 2 done */
static int page_sz_dirty;

static void size_format(char *dst, size_t n, const struct appsize *s,
			unsigned long long bytes)
{
	char part[48];

	if (s->capped) {
		sysinfo_size(part, sizeof(part), bytes);
		snprintf(dst, n, T("More than %s"), part);
	} else {
		sysinfo_size(dst, n, bytes);
	}
}

static void list_size_done(int i)
{
	size_format(list_val[i], sizeof(list_val[i]), &list_sz,
		    list_sz.app + list_sz.data);
	list_state[i] = 2;
	list_dirty = 1;
	list_cur = -1;
}

static void list_sizes_reset(void)
{
	int i;

	memset(list_state, 0, sizeof(list_state));
	list_cur = -1;
	list_dirty = 1;
	for (i = 0; i < APPS_MAX; i++)
		snprintf(list_val[i], sizeof(list_val[i]), "%s",
			 T("Calculating…"));
}

static void page_size_done(void)
{
	sysinfo_size(page_app, sizeof(page_app), page_sz.app);
	sysinfo_size(page_data, sizeof(page_data), page_sz.data);
	page_sz_state = 2;
	page_sz_dirty = 1;
}

/* --------------------------------------------------------- the app sub */

/* "Version · Author", "Version", "Author" or empty */
static void app_sub(char *dst, size_t n, int i)
{
	const char *v = apps_ver(i);
	const char *a = apps_author(i);

	if (v && *v && a && *a)
		snprintf(dst, n, "%s \302\267 %s", v, a);
	else if (v && *v)
		snprintf(dst, n, "%s", v);
	else if (a && *a)
		snprintf(dst, n, "%s", a);
	else
		dst[0] = 0;
}

/* the app's place in child mode, in the Security page's own words
 * (secpage.c:510-517) */
static const char *child_state(const char *id)
{
	if (sec_app_never_child(id))
		return T("Not available in child mode");
	if (sec_app_rule(id))
		return T("Allowed");
	return T("Hidden");
}

/* ------------------------------------------- the two drawings the page owns */

/* wlist's per-row draw hook (wlist.c's draw_row()): focus, keys, scroll and
 * clipping stay the list's; these are the row's pixels. */
static void apps_row_draw(const struct wrow *r, int y, int sel)
{
	uint16_t ink = sel ? C_ACCENT : C_INK;
	uint16_t subc = sel ? C_ACCENT : C_INK2;
	uint16_t sizec = sel ? C_ACCENT : C_INK3;
	int ix = rtl_x(PAD, 32);
	char fit[128];
	char first[2];
	int i = r->id - A_BASE;

	if (sel)
		gfx_fill(0, y, SCREEN_W, ROW_H, C_SEL);

	/* the icon on its tinted square */
	gfx_round_rect(ix, y + 6, 32, 32, 6, C_FILL);
	if (!apps_icon_draw(i, ix, y + 6, 32, C_ONACC)) {
		first[0] = r->title[0] ? r->title[0] : '?';
		first[1] = 0;
		/* rtl: placed - the letter sits in the mirrored square */
		rtl_text_start(PAD + 5, y + 12, 24, C_ONACC, first);
	}

	/* the name, the "Version · Author" line, the size at the end */
	gfx_text_fit(fit, sizeof(fit), 16, 320, r->title);
	rtl_text_start(PAD + 44, y + 7, 16, ink, fit);
	gfx_text_fit(fit, sizeof(fit), 12, 320, r->sub);
	rtl_text_start(PAD + 44, y + 32, 12, subc, fit);
	rtl_text_end(SCREEN_W - PAD, y + 33, 12, sizec, r->value);

	if (i >= 0 && (apps_flags(i) & APPF_ROOT_ASK)) {
		/* rtl: placed - the chip's box is mirrored; the word keeps
		 * its own order (appicon.c) */
		app_root_chip(rtl_x(SCREEN_W - PAD - CHIP_W, CHIP_W), y + 7);
	}
}

/* the app page's header (a wl_hero): icon, name, "Version · Author" and
 * the card app's Description (built-ins have none) */
static void apps_head_draw(const struct wrow *r, int y, int sel)
{
	char sub[128], first[2];
	int i = page_index;
	int ix = rtl_x(PAD, 64);

	(void)r;
	(void)sel;
	/* an Uninstall rescans apps[] under this page: the old index may be
	 * gone before nav_pop() draws the page again */
	if (i < 0 || i >= apps_count() || !apps_name(i))
		return;
	gfx_round_rect(ix, y + 8, 64, 64, 10, C_FILL);
	if (!apps_icon_draw(i, ix, y + 8, 64, C_ONACC)) {
		first[0] = apps_name(i) ? apps_name(i)[0] : '?';
		first[1] = 0;
		/* rtl: placed - the letter sits in the mirrored square */
		rtl_text_start(rtl_x(PAD + 8, 48), y + 24, 40, C_ONACC, first);
	}
	app_sub(sub, sizeof(sub), i);
	rtl_text_start(PAD + 100, y + 12, 20, C_INK, apps_name(i));
	rtl_text_start(PAD + 100, y + 42, 12, C_INK2, sub);
	if (page_desc[0])
		gfx_text_para(rtl_x(PAD, 560), y + 70, 15, 20, 560, C_INK2,
			      page_desc);
}

/* ------------------------------------------------------------- the list */

static void apps_list_build(struct page *p)
{
	struct wlist *l = &p->wl;
	int i, n = apps_count();

	if (!p->built) {
		/* a fresh scan: every size starts over on the page's first
		 * build (the first frame always says "Calculating…") */
		list_sizes_reset();
		list_dirty = 0;
	}
	wl_begin(l, l->view_top);
	for (i = 0; i < n && i + A_BASE < 300; i++) {
		char id[40], sub[128];
		const char *name = apps_name(i);
		struct wrow *row;

		if (apps_id(i, id, sizeof(id)) || !name || !*name)
			continue;
		app_sub(sub, sizeof(sub), i);
		row = wl_row(l, A_BASE + i, name, sub,
			     i < APPS_MAX ? list_val[i] : T("Calculating…"),
			     WF_CHEVRON);
		if (row)
			row->draw = apps_row_draw;
#ifdef X7_HEADLESS
		/* one line per row, on the opening build only: the timer's
		 * refills would otherwise repeat the same rows many times */
		if (!p->built)
			fprintf(stderr,
				"x7fe: apps-page: %d|%s|%s|%s|%s|%d|%d\n",
				i, id, name, sub, row ? row->value : "",
				apps_user(i),
				apps_flags(i) & APPF_ROOT_ASK ? 1 : 0);
#endif
	}
	if (!n)
		wl_text(l, T("No apps yet"));
	wl_end(l);
}

/* one beat: walk a slice of the current app, or start the next one; 1
 * while a rebuild is needed to show what changed. The time budget keeps
 * a 64-app list from stalling a single frame. */
static int apps_list_poll(struct page *p)
{
	long long end = now_ms() + 6;
	int i, n = apps_count();

	(void)p;
	if (list_cur >= 0) {
		do {
			if (appsize_step(list_id[list_cur], &list_sz, 2))
				list_size_done(list_cur);
		} while (list_cur >= 0 && now_ms() < end);
	}
	if (list_cur < 0) {
		for (i = 0; i < n && i < APPS_MAX; i++) {
			char id[40];

			if (list_state[i] || apps_id(i, id, sizeof(id)))
				continue;
			list_state[i] = 1;
			snprintf(list_id[i], sizeof(list_id[i]), "%s", id);
			memset(&list_sz, 0, sizeof(list_sz));
			list_cur = i;
			break;
		}
	}
	if (list_dirty) {
		list_dirty = 0;
		return 1;
	}
	return list_cur >= 0;
}

static void apps_list_act(struct page *p, int ev, int id)
{
	char name[56];

	(void)p;
	if (ev != WL_ACTIVATE || id < A_BASE || id >= A_BASE + 300)
		return;
	page_index = id - A_BASE;
	if (apps_id(page_index, page_id, sizeof(page_id)) || !page_id[0])
		return;
	snprintf(name, sizeof(name), "%s", apps_name(page_index));
	/* the breadcrumb is the app's own name, no new string */
	nav_push(&pd_app, name);
}

/* ------------------------------------------------------------ the app page */

static void apps_app_build(struct page *p)
{
	struct wlist *l = &p->wl;
	struct wrow *row;
	int user = apps_user(page_index);

	page_desc[0] = 0;
	if (user)
		ua_conf_get(page_id, "Description", page_desc,
			    sizeof(page_desc));
	if (!p->built) {
		page_sz_state = 0;
		page_sz_dirty = 0;
		memset(&page_sz, 0, sizeof(page_sz));
		snprintf(page_app, sizeof(page_app), "%s", T("Calculating…"));
		snprintf(page_data, sizeof(page_data), "%s", T("Calculating…"));
	}

	wl_begin(l, l->view_top);
	wl_hero(l, HEAD_H, apps_head_draw);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: app-running: %s %d\n", page_id, app_running());
#endif

	row = wl_row(l, A_OPEN, T("Open"), NULL, NULL, WF_CHEVRON);
	(void)row;

	{
		int running = app_running();
		row = wl_row(l, A_STOP, T("Force stop"),
			     running ? T("Running") : T("Stop the app first"),
			     NULL, WF_CHEVRON);
		if (row && !running)
			row->flags |= WF_DISABLED;
	}

	wl_row(l, A_PERMS, T("Permissions"), NULL, NULL, WF_CHEVRON);

	/* the two on-card folders, filled in a slice at a time; A on the
	 * row opens the Clear data confirmation */
	snprintf(page_sub, sizeof(page_sub), "%s %s · %s %s",
		 T("App size"), page_app, T("Data size"), page_data);
	wl_row(l, A_STORAGE, T("Storage & cache"), page_sub, NULL,
	       WF_CHEVRON);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: appsize: %s app=%s data=%s "
		"appb=%llu datab=%llu\n", page_id, page_app, page_data,
		page_sz.app, page_sz.data);
#endif

	if (user)
		wl_row(l, A_UNINSTALL, T("Uninstall"), NULL, NULL,
		       WF_CHEVRON);
	else
		wl_text(l, T("Part of X7 Game"));

	wl_row(l, A_CHILD, T("Show in child mode"),
	       child_state(page_id), NULL, WF_CHEVRON);
	wl_end(l);
#ifdef X7_HEADLESS
	{
		int i;

		fprintf(stderr, "x7fe: app-head: name=%s sub=", apps_name(page_index));
		{
			char sub[128];

			app_sub(sub, sizeof(sub), page_index);
			fprintf(stderr, "%s desc=%s\n", sub, page_desc);
		}
		for (i = 0; i < l->n; i++) {
			const struct wrow *r = &l->rows[i];

			fprintf(stderr, "x7fe: app-page: %d|%s|%s|%d\n",
				r->id, r->title, r->sub,
				r->flags & WF_DISABLED ? 1 : 0);
		}
	}
#endif
}

/* the app page fills its two sizes the same way as the list: a slice on
 * each beat until both folders are done, then the polls stop. */
static int apps_app_poll(struct page *p)
{
	long long end = now_ms() + 6;

	(void)p;
	if (page_sz_state == 2)
		return 0;
	do {
		if (appsize_step(page_id, &page_sz, 2))
			page_size_done();
	} while (page_sz_state != 2 && now_ms() < end);
	if (page_sz_dirty) {
		page_sz_dirty = 0;
		return 1;
	}
	return 1;
}

/* ------------------------------------------------- the two confirmations */

/* Clear data: a destructive dialog over the app page. The folder is made
 * again after the walk, so a link left inside it is untouched and the app
 * still has its data folder. */
static struct dlg clr_dlg;
static const struct page_def pd_clear_confirm;

static void clr_open(void)
{
	dlg_begin(&clr_dlg, T("Clear data?"),
		  T("All of this app's saved data goes. The app itself stays. "
		    "This cannot be undone."), DLG_DESTRUCTIVE);
	dlg_button(&clr_dlg, T("Cancel"));
	dlg_button(&clr_dlg, T("Clear data"));
	dlg_default_focus(&clr_dlg);
	nav_push(&pd_clear_confirm, NULL);
}

static void clr_apply(void)
{
	char path[600], parent[600], sz[48], msg[200];
	unsigned long long freed = 0;

	appstore_dir(path, sizeof(path), page_id, 1);
	if (!path[0])
		return;
	rm_tree(path, &freed);
	/* mkdir on a folder a link kept is harmless */
	path_of(parent, sizeof(parent), "/share/appdata");
	mkdir(parent, 0755);
	mkdir(path, 0755);
	sysinfo_size(sz, sizeof(sz), freed);
	snprintf(msg, sizeof(msg), T("Data cleared: %s freed"), sz);
	set_toast(msg);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: clear %s freed=%llu\n", page_id, freed);
#endif
}

static void clr_draw(struct page *p)
{
	(void)p;
	dlg_draw(&clr_dlg);
}

static int clr_key(struct page *p, int k)
{
	(void)p;
	switch (dlg_key(&clr_dlg, k)) {
	case DLG_CANCEL:
		nav_pop();
		return 1;
	case DLG_PRESS:
		if (clr_dlg.pick == 1)
			clr_apply();
		nav_pop();
		return 1;
	}
	return 1;
}

static int clr_hints(struct page *p, const char *const **letters,
		     const char *const **labels)
{
	(void)p;
	return dlg_hints(&clr_dlg, letters, labels);
}

static const struct page_def pd_clear_confirm = {
	.name = N_("Clear data"),
	.key = clr_key,
	.draw = clr_draw,
	.hints = clr_hints,
	.anim = nav_dialog_anim,
	.flags = PF_DIALOG,
};

/* Uninstall: the same destructive dialog with one row, "Also delete its
 * data". A on the row flips it; the dialog is refilled without an
 * animation and the focus stays on the row. */
static struct dlg un_dlg;
static int un_data;
static const struct page_def pd_uninstall;
static char un_title[200];	/* the dlg keeps the pointer: not a local */

static void un_fill(int flags)
{
	snprintf(un_title, sizeof(un_title), T("Uninstall %s?"),
		 apps_name(page_index));
	dlg_begin(&un_dlg, un_title, NULL, flags);
	dlg_row(&un_dlg, T("Also delete its data"),
		un_data ? T("On") : T("Off"), 0);
	dlg_button(&un_dlg, T("Cancel"));
	dlg_button(&un_dlg, T("Uninstall"));
	dlg_default_focus(&un_dlg);
}

static void un_open(void)
{
	un_data = 0;
	un_fill(DLG_DESTRUCTIVE);
	nav_push(&pd_uninstall, NULL);
}

static void un_apply(void)
{
	char appdir[600], datadir[600], rel[600], perms[700];
	unsigned long long freed = 0;
	int ok = 1;

	appstore_dir(appdir, sizeof(appdir), page_id, 0);
	appstore_dir(datadir, sizeof(datadir), page_id, 1);
	if (!appdir[0] || rm_tree(appdir, &freed))
		ok = 0;
	if (ok && un_data && datadir[0])
		rm_tree(datadir, &freed);
	if (ok) {
		path_of(rel, sizeof(rel), PERMS_DIR);
		/* i18n: no */
		snprintf(perms, sizeof(perms), "%s/%.31s.perms", rel, page_id);
		unlink(perms);
		apps_init();
		apps_vis_changed();
		/* apps[] shifted: the list's cached sizes belong to old rows */
		list_sizes_reset();
		page_index = -1;	/* this app is gone from apps[] now */
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: uninstall %s data=%d ok=%d\n", page_id,
		un_data, ok);
#endif
	set_toast(ok ? T("App uninstalled") : T("Could not uninstall the app"));
}

static void un_draw(struct page *p)
{
	(void)p;
	dlg_draw(&un_dlg);
}

static int un_key(struct page *p, int k)
{
	(void)p;
	switch (dlg_key(&un_dlg, k)) {
	case DLG_CANCEL:
		nav_pop();
		return 1;
	case DLG_SELECT:
		un_data = !un_data;
		un_fill(DLG_NOANIM);
		dlg_focus(&un_dlg, 0);
		return 1;
	case DLG_PRESS:
		if (un_dlg.pick == 1) {
			un_apply();
			nav_pop();	/* the dialog */
			nav_pop();	/* the app page: the app is gone */
		} else {
			nav_pop();
		}
		return 1;
	}
	return 1;
}

static int un_hints(struct page *p, const char *const **letters,
		    const char *const **labels)
{
	(void)p;
	return dlg_hints(&un_dlg, letters, labels);
}

static const struct page_def pd_uninstall = {
	.name = N_("Uninstall"),
	.key = un_key,
	.draw = un_draw,
	.hints = un_hints,
	.anim = nav_dialog_anim,
	.flags = PF_DIALOG,
};

static void apps_app_act(struct page *p, int ev, int id)
{
	(void)p;
	if (ev != WL_ACTIVATE)
		return;
	switch (id) {
	case A_OPEN:
		/* the same first-start gate as the Apps tab; an app whose
		 * manifest has not been answered yet asks there. There is no
		 * exec accessor yet (phase D can add one): a card app is
		 * "--userapp <id>", a built-in "--app <id>" */
		if (appperm_gate(page_id)) {
			char exec[96];
			char idbuf[32];

			/* i18n: no - x7-launch's command tokens */
			if (apps_user(page_index)) {
				/* i18n: no */
				snprintf(exec, sizeof(exec), "--userapp %s",
					 page_id);
			} else {
				/* i18n: no */
				snprintf(exec, sizeof(exec), "--app %s",
					 page_id);
			}
			snprintf(idbuf, sizeof(idbuf), "%s", page_id);
			start_app(exec, idbuf);
		}
		break;
	case A_STOP:
		if (app_running()) {
			app_force_stop();
			nav_refresh();
		}
		break;
	case A_PERMS:
		appperm_page_set(page_id);
		nav_push(&pd_app_perms, NULL);
		break;
	case A_STORAGE:
		clr_open();
		break;
	case A_UNINSTALL:
		un_open();
		break;
	case A_CHILD:
		child_link = 1;
		nav_pop();		/* leave() does the rest */
		break;
	}
}

/* pd_app's leave() runs from nav_pop() while state is still ST_PAGE: pop
 * the list under it and push Security > Apps. Reaching depth 1 here means
 * both nav_pop()s have landed; nav_push() ends each slide on the way. */
static void apps_app_leave(struct page *p)
{
	(void)p;
	if (!child_link)
		return;
	child_link = 0;
	nav_pop();
	nav_push(&pd_security, NULL);
	nav_push(&pd_sec_apps, NULL);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: apps child link %s depth=%d\n", page_id,
		nav_depth());
#endif
}

const struct page_def pd_apps = {
	.name = N_("Apps"),
	.build = apps_list_build,
	.act = apps_list_act,
	.tick_ms = 200,			/* the sizes fill in over a second */
	.poll = apps_list_poll,
};

const struct page_def pd_app = {
	.name = N_("App"),
	.build = apps_app_build,
	.act = apps_app_act,
	.leave = apps_app_leave,
	.tick_ms = 200,
	.poll = apps_app_poll,
};
