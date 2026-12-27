// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * secpage - Settings > Security, see secpage.h and docs/SECURITY.md 4.2
 * and 4.3.
 *
 * The page is set up while child mode is off (Settings is gone while it
 * is on), so what the lists will show is worked out here from the rules
 * themselves: security.c's sec_*_visible() answer 1 to everything outside
 * child mode, which is right for the Games tab and useless for a page that
 * prepares it.
 *
 * The depth is the stack's whole: Settings, Security, a list, a system's
 * games and the confirmation over them are NAV_DEPTH (5) pages. A row
 * that opens something here never opens it from deeper than that.
 *
 * Right to left (docs/RTL-PLAN.md): the lists are wlist.c's and listkit's
 * (they mirror themselves); what this page draws itself - the removal's
 * dialog, a system's games (their names at the start side, the switch at
 * the end, on = the knob at the left as wlist.c's) - mirrors here. The
 * PIN wheel is pinpick.c's.
 */
/* rtl: mirrored */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "apps.h"
#include "custpage.h"
#include "games.h"
#include "dialog.h"
#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "listkit.h"
#include "mirror.h"
#include "page.h"
#include "pinpick.h"
#include "ports.h"
#include "radio.h"
#include "secpage.h"
#include "security.h"
#include "stars.h"
#include "sysconf.h"
#include "toast.h"
#include "wlist.h"

#define N(a)	((int)(sizeof(a) / sizeof((a)[0])))

/* a stored list entry: security.c's ITEM_MAX (340) with room to spare */
#define SP_ITEM		344

/* the main page's rows */
enum { M_SETPIN = 1, M_CHANGE, M_REMOVE, M_BOOT, M_CHILD, M_MODE,
       M_START_ALL, M_SYSTEMS, M_APPS, M_GAMES, M_LIMIT };

/* the lists' rows: a base and the app's, the system's or the stale
 * entry's index (apps.c keeps at most 32 apps, games.c G_MAX_SYSTEMS
 * systems, a list at most WL_MAX rows) */
#define R_APP		100
#define R_SYS		200
#define R_STALE		300

/* the review list holds a row for every system, its two headers and the
 * apps' header with at least one app: the stale rows get what is left */
_Static_assert(WL_MAX >= G_MAX_SYSTEMS + 4,
	       "the review list needs a row for every system");
/* APPS_MAX (apps.h) apps and two headers must fit the list; the row id
 * ranges must not overlap either */
_Static_assert(WL_MAX > APPS_MAX + 2,
	       "the Security app list needs APPS_MAX rows and two headers");
_Static_assert(R_SYS - R_APP >= APPS_MAX &&
	       R_STALE - R_SYS >= G_MAX_SYSTEMS,
	       "the row id ranges must not overlap");

static void save_failed(int rc)
{
	if (rc)
		set_toast(T("Could not save the setting"));
}

/* ----------------------------------------------- what child mode shows */

/* a stored game key "folder/entry" is under folder */
static int key_under(const char *key, const char *folder)
{
	size_t n = strlen(folder);

	return !strncmp(key, folder, n) && key[n] == '/';
}

/* the list holds a game of the system */
static int list_has(int kind, const char *folder)
{
	int i, n = sec_list_count(kind);

	for (i = 0; i < n; i++) {
		const char *k = sec_list_item(kind, i);

		if (k && key_under(k, folder))
			return 1;
	}
	return 0;
}

/* the system shows in child mode: sec_system_visible() without its
 * "child mode is off, everything shows" answer. A system that is blocked,
 * or that nobody allowed, still shows with the child's favorites in it,
 * and in Allow selected with a game that was allowed on its own */
static int sys_shown(const char *folder)
{
	return sec_system_rule(folder) || list_has(SEC_LIST_FAV, folder) ||
	       (sec_mode() == SEC_MODE_ALLOW &&
		list_has(SEC_LIST_GAME, folder));
}

/* The Games tab's lists follow the rules only while child mode is on
 * (games.c filters by them then): with it off a rule shows nowhere yet,
 * and counting every system again for nothing is left out */
static void games_changed(void)
{
	if (sec_child_on())
		custpage_hidden_changed();
}

/* child mode itself came or went: everything it filters is made again */
static void child_changed(void)
{
	custpage_hidden_changed();
	apps_vis_changed();
}

/* ------------------------------------------------------- the card */

/* the systems the card has games for (1), by games_sys() index. With child
 * mode on, games.c counts a hidden system's games as none, so those are
 * counted here without the rule (only they: the rest have their count).
 * 0: no game to show. card_names() makes that 2, Customization hides them
 * all, or 3, there is none */
static unsigned char card_has[G_MAX_SYSTEMS];

static void card_scan(void)
{
	int i, n = games_total();

	memset(card_has, 0, sizeof(card_has));
	for (i = 0; i < n && i < G_MAX_SYSTEMS; i++) {
		const struct gsystem *s = games_sys(i);
		struct ggame *g = NULL;
		int ng;

		if (!s)
			continue;
		if (s->ngames > 0 || !sec_child_on()) {
			card_has[i] = s->ngames > 0;
			continue;
		}
		ng = games_scan_folder(s->folder, &g);
		free(g);
		card_has[i] = ng > 0;
	}
}

/* the i-th system when the card has games for it, else NULL */
static const struct gsystem *card_sys(int i)
{
	if (i < 0 || i >= G_MAX_SYSTEMS || card_has[i] != 1)
		return NULL;
	return games_sys(i);
}

/* the card has games in the folder f, be it only ones that Customization
 * hides now (looked at once a visit; no memory for it: nothing is said to be
 * gone) */
static int card_names(const char *f)
{
	int i, n = games_total();

	for (i = 0; i < n && i < G_MAX_SYSTEMS; i++) {
		struct ggame *g = NULL;

		if (strcmp(games_sys(i)->folder, f))
			continue;
		if (!card_has[i]) {
			card_has[i] = games_scan_all(f, &g) ? 2 : 3;
			free(g);
		}
		return card_has[i] != 3;
	}
	return 0;
}

/* the app whose id is id, -1 none */
static int app_index(const char *id)
{
	char a[40];
	int i;

	for (i = 0; i < apps_count(); i++)
		if (!apps_id(i, a, sizeof(a)) && !strcmp(a, id))
			return i;
	return -1;
}

/* ---------------------------------------------------- list helpers */

/* a paragraph as centred lines of text (a text row holds one short line:
 * the lines are cut where they fit the screen and the row) */
static void wl_para(struct wlist *l, const char *s)
{
	char line[sizeof(((struct wrow *)0)->title)];

	while (*s) {
		const char *next = s;
		int maxw = 560;
		size_t len = gfx_text_line(16, maxw, s, &next);

		/* a line of wide characters can be more bytes than the row
		 * holds: a narrower line until it fits */
		while (len >= sizeof(line) && maxw > 160) {
			maxw -= 40;
			len = gfx_text_line(16, maxw, s, &next);
		}
		if (len >= sizeof(line)) {
			/* still too long: cut at a character */
			len = sizeof(line) - 1;
			while (len > 0 &&
			       ((unsigned char)s[len] & 0xC0) == 0x80)
				len--;
			next = s + len;
		}
		if (!len)
			break;
		memcpy(line, s, len);
		line[len] = 0;
		wl_text(l, line);
		s = next > s ? next : s + len;
		while (*s == ' ')
			s++;
	}
}

/* "4h 20m", "45m": the Battery page's durations */
static void fmt_dur(char *dst, size_t n, int minutes)
{
	if (minutes >= 60)
		snprintf(dst, n, T("%dh %02dm"), minutes / 60, minutes % 60);
	else
		snprintf(dst, n, T("%dm"), minutes);
}

/* ------------------------------------------------- the confirmation */

/* the confirmation's look is the Customization reset's (custpage.c) */
#define PANEL_X		60
#define PANEL_Y		120
#define PANEL_W		520
#define PANEL_H		270
#define TEXT_X		84
#define TEXT_W		400	/* the paragraphs' lines */

enum { RM_APP, RM_SYS, RM_GAME };

/* what X asked to remove, kept by value: the row and the list it came
 * from are built again while the panel is up */
static struct {
	int what;		/* RM_* */
	int stale;		/* an entry of a list the card no longer has */
	int cover;		/* an entry of a folder that covers games (sg) */
	int kind;		/* its SEC_LIST_* (stale only) */
	char key[SP_ITEM];	/* the app id, the folder, or the stale entry
				   as the list holds it */
	char entry[G_ENTRY_MAX];	/* a game's entry key (not stale) */
	char name[SP_ITEM];	/* what the panel calls it */
	int sel;		/* 0 Cancel, 1 Remove / Delete */
} rm;

static const struct page_def pd_sec_confirm;

/* the confirmation and the questions below are Android dialogs
 * (dialog.h) over the page they came from */
static struct dlg rm_dlg;
static char rm_head[SP_ITEM + 64], rm_msg[SP_ITEM + 256];

static void rm_open(void)
{
	const char *p1, *p2 = NULL;

	if (rm.stale) {
		/* the name in the question when it fits the line, else
		 * under it */
		snprintf(rm_head, sizeof(rm_head), T("Delete %s?"), rm.name);
		if (gfx_text_width(20, rm_head) <= DLG_W - 2 * DLG_PAD) {
			p1 = T("Not on the card");
		} else {
			snprintf(rm_head, sizeof(rm_head), "%s", T("Delete?"));
			p1 = rm.name;
			p2 = T("Not on the card");
		}
	} else {
		snprintf(rm_head, sizeof(rm_head), "%s", T("Remove?"));
		p1 = rm.name;
		p2 = T("Child mode hides it. Nothing is deleted from the "
		       "card.");
	}
	snprintf(rm_msg, sizeof(rm_msg), "%s%s%s", p1, p2 ? "\n" : "",
		 p2 ? p2 : "");
	dlg_begin(&rm_dlg, rm_head, rm_msg, DLG_DESTRUCTIVE);
	dlg_button(&rm_dlg, T("Cancel"));	/* picked first */
	dlg_button(&rm_dlg, rm.stale ? T("Delete") : T("Remove"));
	dlg_default_focus(&rm_dlg);
	nav_push(&pd_sec_confirm, rm.stale ? N_("Delete") : N_("Remove"));
}

/* the removal itself; 0 saved */
static int rm_apply(void)
{
	int rc;

	if (rm.stale || rm.cover) {
		rc = sec_list_remove(rm.kind, rm.key);
		if (rc == -1)
			rc = 0;		/* not on the list any more: gone */
	} else if (rm.what == RM_APP) {
		rc = sec_app_set(rm.key, 0);
	} else if (rm.what == RM_SYS) {
		rc = sec_system_set(rm.key, 0);
	} else {
		rc = sec_game_set(rm.key, rm.entry, 0);
	}
	/* in Allow selected a stale single game still showed its system */
	if (rm.what == RM_APP)
		apps_vis_changed();
	else
		games_changed();
	return rc;
}

static void rm_draw(struct page *p)
{
	dlg_draw(&rm_dlg);
}

static int rm_key(struct page *p, int k)
{
	switch (dlg_key(&rm_dlg, k)) {
	case DLG_CANCEL:
		return 0;	/* B closes it, like CANCEL */
	case DLG_PRESS:
		if (rm_dlg.pick == 1) {
			/* the change first: closing builds the page below
			 * again, which then shows it */
			int bad = rm_apply();

			nav_pop();
			save_failed(bad);
		} else {
			nav_pop();
		}
		return 1;
	}
	return 1;
}

static int rm_hints(struct page *p, const char *const **letters,
		    const char *const **labels)
{
	return dlg_hints(&rm_dlg, letters, labels);
}

static const struct page_def pd_sec_confirm = {
	.name = N_("Remove"),
	.key = rm_key,
	.draw = rm_draw,
	.hints = rm_hints,
	.anim = nav_dialog_anim,
	.flags = PF_DIALOG,
};

/* --------------------------------------------------- a question */

/* A question as a dialog: a title, a paragraph and two buttons (the
 * negative one first, as Android sets them). A on the one that does it
 * closes the dialog and then calls yes() (which may open the PIN wheel). B,
 * or the other button, closes it and nothing changes. destructive: the
 * dialog opens on the negative button (Remove PIN), else on the positive
 * one (Turn on child mode). */
static struct {
	const char *title;		/* English key, for the log */
	void (*yes)(void *ctx);
	void *ctx;
} ask;
static struct dlg ask_dlg;

static const struct page_def pd_sec_ask;

static void ask_open(const char *crumb, const char *title, const char *text,
		     const char *neg, const char *pos, int destructive,
		     void (*yes)(void *ctx), void *ctx)
{
	ask.title = title;
	ask.yes = yes;
	ask.ctx = ctx;
	dlg_begin(&ask_dlg, T(title), T(text),
		  destructive ? DLG_DESTRUCTIVE : 0);
	dlg_button(&ask_dlg, T(neg));
	dlg_button(&ask_dlg, T(pos));
	dlg_default_focus(&ask_dlg);
	nav_push(&pd_sec_ask, crumb);
}

static void ask_draw(struct page *p)
{
	dlg_draw(&ask_dlg);
}

static int ask_key(struct page *p, int k)
{
	switch (dlg_key(&ask_dlg, k)) {
	case DLG_CANCEL:
		return 0;
	case DLG_PRESS:
		nav_pop();
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: security ask %s: %s\n", ask.title,
			ask_dlg.pick == 1 ? "yes" : "no");
#endif
		if (ask_dlg.pick == 1 && ask.yes)
			ask.yes(ask.ctx);
		return 1;
	}
	return 1;
}

static int ask_hints(struct page *p, const char *const **letters,
		     const char *const **labels)
{
	return dlg_hints(&ask_dlg, letters, labels);
}

static const struct page_def pd_sec_ask = {
	.name = N_("Security"),
	.key = ask_key,
	.draw = ask_draw,
	.hints = ask_hints,
	.anim = nav_dialog_anim,
	.flags = PF_DIALOG,
};

/* ------------------------------------------------- the switch pages */

/* Every system the card has, a switch each: on means usable in child
 * mode, in either rule (Block selected: not blocked; Allow selected:
 * allowed, with all its games).
 *
 * docs/SECURITY.md 4.2 puts a search field over this list, the way the
 * Games page has one; it waits for a case-blind substring match the
 * frontend does not have yet (the tree has no strcasestr()) */
static void systems_build(struct page *p)
{
	struct wlist *l = &p->wl;
	int i, any = 0;

	if (!p->built)
		card_scan();
	wl_begin(l, l->view_top);
	for (i = 0; i < G_MAX_SYSTEMS; i++) {
		const struct gsystem *s = card_sys(i);

		if (!s)
			continue;
		wl_toggle(l, R_SYS + i, s->name, NULL,
			  sec_system_rule(s->folder));
		any = 1;
	}
	if (!any)
		wl_text(l, T("No systems with games"));
	wl_end(l);
}

static void systems_act(struct page *p, int ev, int id)
{
	const struct gsystem *s = card_sys(id - R_SYS);

	if (!s || ev != WL_CHANGED)
		return;
	/* off in Allow selected also drops the system's single games and
	 * exceptions (security.c): the switch is the whole system */
	save_failed(sec_system_set(s->folder, p->wl.rows[p->wl.focus].on));
	games_changed();
}

static const struct page_def pd_sec_systems = {
	.name = N_("Systems"),
	.build = systems_build,
	.act = systems_act,
};

/* Every app, a switch each, the systems' meaning. The names are the
 * apps' own (RetroArch, PCSX4All): no translation */
static void apps_build(struct page *p)
{
	struct wlist *l = &p->wl;
	int i;

	wl_begin(l, l->view_top);
	for (i = 0; i < apps_count() && i < R_SYS - R_APP; i++) {
		char id[40];
		struct wrow *r;

		if (apps_id(i, id, sizeof(id)) || !id[0])
			continue;
		/* the two built-in emulators are never available in child
		 * mode, whatever the parent allows (the owner's decision):
		 * greyed, the switch inert, the line says why. The page is
		 * only reached with child mode off - the parent sees here
		 * what child mode will do with them */
		if (sec_app_never_child(id)) {
			r = wl_toggle(l, R_APP + i, apps_name(i),
				      T("Not available in child mode"), 0);
			if (r)
				r->flags |= WF_DISABLED;
			continue;
		}
		wl_toggle(l, R_APP + i, apps_name(i), NULL, sec_app_rule(id));
	}
	if (!apps_count())
		wl_text(l, T("No apps yet"));
	wl_end(l);
}

static void apps_act(struct page *p, int ev, int id)
{
	char app[40];

	if (ev != WL_CHANGED || id < R_APP || id >= R_SYS ||
	    apps_id(id - R_APP, app, sizeof(app)) || !app[0])
		return;
	save_failed(sec_app_set(app, p->wl.rows[p->wl.focus].on));
	apps_vis_changed();	/* the Apps tab walks its apps again */
}

/* Apps page's "Show in child mode" link opens this page (appspage.c) */
const struct page_def pd_sec_apps = {
	.name = N_("Apps"),
	.build = apps_build,
	.act = apps_act,
};

/* ------------------------------------------------- a system's games */

/* Every game of one system folder, as the card holds it (with only
 * Customization's hiding, never child mode's: a hidden game must be here
 * to be allowed), with its own switch, then the entries the lists hold
 * for this folder whose file is gone. A folder can hold far more games
 * than a settings list has rows (WL_MAX): the rows are Storage's long
 * list (storage.c, listkit.h). Y marks a game as one of the child's
 * favorites, which child mode always shows (security.h). */
#define SG_X0		10
#define SG_X1		622	/* the track is beside it */
#define SG_INFO_Y	422	/* the line under the rows */

static const struct lk_rows *const SR = &lk_rows48;

static struct {
	char folder[32];
	char name[64];
	struct ggame *g;	/* the card's games, a row each */
	char **key;		/* their entry keys (NULL: one did not fit) */
	int ng;
	char **all;		/* the keys of every game in the folder, sorted:
				   the ones Customization hides too, which are
				   on the card but have no row */
	int nall;		/* -1: the folder could not be read */
	struct {
		int kind, idx;	/* sec_list_item(kind, idx): read again after
				   every change, the lists move */
		int cover;	/* not stale: the entry of a folder that
				   covers the games below it */
	} *stale;
	int nstale, cap;
	int n, sel, first;	/* the rows: games, then stale entries */
	int loaded;
} sg;

static const char *sg_key_at(int i)
{
	return i >= 0 && i < sg.ng && sg.key && sg.key[i] ? sg.key[i] : "";
}

/* what a game row says: its name; a game in a folder that sorts games
 * is told from another of the same name by its folders ("Cat / Sub / Name") */
static void sg_label(char *dst, size_t n, int i)
{
	const char *key = sg_key_at(i), *slash = strrchr(key, '/');
	size_t o = 0;

	dst[0] = 0;
	for (; slash && key < slash && o + 4 < n; key++) {
		if (*key == '/') {
			dst[o++] = ' ';
			dst[o++] = '/';
			dst[o++] = ' ';
		} else {
			dst[o++] = *key;
		}
	}
	if (o) {
		dst[o++] = ' ';
		dst[o++] = '/';
		dst[o++] = ' ';
	}
	dst[o] = 0;
	snprintf(dst + o, n - o, "%s", sg.g[i].name);
}

static void sg_free(void)
{
	int i;

	for (i = 0; sg.key && i < sg.ng; i++)
		free(sg.key[i]);
	for (i = 0; i < sg.nall; i++)
		free(sg.all[i]);
	free(sg.key);
	free(sg.all);
	free(sg.g);
	free(sg.stale);
	sg.key = sg.all = NULL;
	sg.g = NULL;
	sg.stale = NULL;
	sg.ng = sg.nall = sg.nstale = sg.cap = sg.n = 0;
	sg.loaded = 0;
}

static int by_key(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

/* the card has a game whose entry key is e */
static int sg_has_key(const char *e)
{
	return sg.nall > 0 && bsearch(&e, sg.all, (size_t)sg.nall,
				      sizeof(*sg.all), by_key) != NULL;
}

static void sg_load(void)
{
	struct ggame *g = NULL;
	char k[G_ENTRY_MAX];
	int n, i;

	sg_free();
	n = games_scan_all(sg.folder, &g);
	sg.g = g;
	sg.loaded = 1;
	if (n > 0) {
		sg.key = calloc((size_t)n, sizeof(*sg.key));
		sg.all = calloc((size_t)n, sizeof(*sg.all));
	}
	for (i = 0; i < n && sg.key && sg.all; i++) {
		if (games_key_of(sg.folder, &g[i], k, sizeof(k)))
			continue;
		sg.all[sg.nall] = strdup(k);
		if (!sg.all[sg.nall])
			break;
		sg.nall++;
	}
	if (n < 0 || i < n) {
		/* out of memory: no rows rather than wrong ones */
		sg_free();
		sg.nall = -1;
		sg.loaded = 1;
		return;
	}
	if (sg.nall > 1)
		qsort(sg.all, (size_t)sg.nall, sizeof(*sg.all), by_key);
	/* the rows: without what Customization hides */
	sg.ng = gmeta_keep_shown(g, n);
	for (i = 0; i < sg.ng; i++)
		if (!games_key_of(sg.folder, &g[i], k, sizeof(k)))
			sg.key[i] = strdup(k);
}

/* the card has games whose entry keys are under the folder entry e (a key of
 * a folder, not of a game: a block the parent made when the folder was one
 * game covers the games in it, security.c list_covers): 1 with a row here,
 * -1 all of them hidden by Customization, 0 none */
static int sg_covers(const char *e)
{
	size_t n = strlen(e);
	int i;

	for (i = 0; i < sg.ng; i++) {
		const char *k = sg_key_at(i);

		if (!strncmp(k, e, n) && k[n] == '/')
			return 1;
	}
	for (i = 0; i < sg.nall; i++)
		if (!strncmp(sg.all[i], e, n) && sg.all[i][n] == '/')
			return -1;
	return 0;
}

/* the favorite e has the row of a game list that holds the same key
 * (sec_list_remove() takes the two away together) */
static int fav_listed(const char *e)
{
	static const int kinds[] = { SEC_LIST_GAME, SEC_LIST_GAME_HIDDEN };
	int k, i;

	for (k = 0; k < N(kinds); k++)
		for (i = 0; i < sec_list_count(kinds[k]); i++)
			if (!strcmp(sec_list_item(kinds[k], i), e))
				return 1;
	return 0;
}

/* the entries of the lists under this folder whose game is gone, and the ones
 * of a folder that covers games here (rows of their own, or nothing could
 * switch them off); read again after every change, as the stored places
 * move */
static void sg_stale_scan(void)
{
	static const int kinds[] = { SEC_LIST_GAME, SEC_LIST_GAME_HIDDEN,
				     SEC_LIST_FAV };
	size_t fl = strlen(sg.folder);
	int k, i, want = 0;

	for (k = 0; k < N(kinds); k++)
		want += sec_list_count(kinds[k]);
	if (want > sg.cap) {
		void *v = realloc(sg.stale, (size_t)want * sizeof(*sg.stale));

		if (v) {
			sg.stale = v;
			sg.cap = want;
		}
	}
	sg.nstale = 0;
	/* (a folder that could not be read: nothing is said to be gone) */
	for (k = 0; k < N(kinds) && sg.nall >= 0; k++) {
		int n = sec_list_count(kinds[k]);

		for (i = 0; i < n && sg.nstale < sg.cap; i++) {
			const char *e = sec_list_item(kinds[k], i);
			int cover;

			if (!e || !key_under(e, sg.folder) ||
			    sg_has_key(e + fl + 1))
				continue;
			cover = sg_covers(e + fl + 1);
			if (kinds[k] == SEC_LIST_FAV) {
				/* a favorite is one game: a folder that sorts
				 * games now is none, and it covers nothing.
				 * (cover -1: a list's entry has no row) */
				if (fav_listed(e) && cover >= 0)
					continue;
				cover = 0;
			} else if (cover < 0) {
				continue;	/* none of its games is here */
			}
			sg.stale[sg.nstale].kind = kinds[k];
			sg.stale[sg.nstale].idx = i;
			sg.stale[sg.nstale].cover = cover;
			sg.nstale++;
		}
	}
	sg.n = sg.ng + sg.nstale;
	if (sg.sel >= sg.n)
		sg.sel = sg.n - 1;
	if (sg.sel < 0)
		sg.sel = 0;
	lk_first_follow_g(SR, &sg.first, sg.sel, sg.n);
#ifdef X7_HEADLESS
	{
		/* the test build lists the rows: a game's key and switch and
		 * the child's favorites, a folder entry that covers games
		 * ("*"), a stale entry ("?") */
		fprintf(stderr, "x7fe: secgames %s sel=%d:", sg.folder, sg.sel);
		for (i = 0; i < sg.ng; i++)
			fprintf(stderr, " [%s %s%s]", sg_key_at(i),
				sec_game_rule(sg.folder, sg_key_at(i)) ?
				"on" : "off",
				sec_game_fav(sg.folder, sg_key_at(i)) ?
				" fav" : "");
		for (i = 0; i < sg.nstale; i++) {
			const char *e = sec_list_item(sg.stale[i].kind,
						      sg.stale[i].idx);

			fprintf(stderr, " [%s%s]", sg.stale[i].cover ? "*" :
				"?", e ? e + fl + 1 : "");
		}
		fprintf(stderr, "\n");
	}
#endif
}

/* the game e (an entry key of this page) is switched on, and a folder's
 * entry covers it (a cover row): each other game that entry covered gets an
 * entry of its own, then the folder's entry goes. What the folder's entry
 * did to the other games stays the same; only this one is free. The games
 * are all the folder holds, the ones Customization hides now too (this
 * page does not list those): a game unhidden later must still be blocked.
 * A folder's entry in the allowed list blocks nothing and stays. A save that
 * fails stops it (the entry is then kept). */
static void sg_uncover(const char *e)
{
	size_t fl = strlen(sg.folder);
	struct ggame *all = NULL;
	int nall = -1, j;

	for (j = 0; j < sg.nstale; j++) {
		const char *c;
		char ckey[G_ENTRY_MAX + 40];
		size_t cl;
		int kind = sg.stale[j].kind, i, rc;

		if (!sg.stale[j].cover ||
		    (kind == SEC_LIST_GAME && sec_mode() == SEC_MODE_ALLOW))
			continue;
		c = sec_list_item(kind, sg.stale[j].idx);
		if (!c)
			continue;
		snprintf(ckey, sizeof(ckey), "%s", c);
		c = ckey + fl + 1;
		cl = strlen(c);
		if (strncmp(e, c, cl) || e[cl] != '/')
			continue;
		if (nall < 0) {
			nall = games_scan_all(sg.folder, &all);
			if (nall < 0) {
				/* out of memory: nothing changes, the game
				 * stays as it was */
				save_failed(-1);
				return;
			}
		}
		for (i = 0; i < nall; i++) {
			char k[G_ENTRY_MAX];

			if (games_key_of(sg.folder, &all[i], k, sizeof(k)) ||
			    !strcmp(k, e) || strncmp(k, c, cl) || k[cl] != '/')
				continue;
			/* (a favorite among them stays one) */
			rc = sec_game_list_off(sg.folder, k);
			if (rc) {
				save_failed(rc);
				free(all);
				return;
			}
		}
		rc = sec_list_remove(kind, ckey);
		if (rc == -1)
			rc = 0;		/* not on the list any more: gone */
		if (rc) {
			save_failed(rc);
			free(all);
			return;
		}
		sg_stale_scan();	/* the lists moved */
		j = -1;			/* read the rows again */
	}
	free(all);
}
/* row i's stored entry when it is a stale one ("folder/entry"), else
 * NULL */
static const char *sg_stale_item(int i)
{
	i -= sg.ng;
	if (i < 0 || i >= sg.nstale)
		return NULL;
	return sec_list_item(sg.stale[i].kind, sg.stale[i].idx);
}

/* X does something on row i: a game that shows, or a stale entry */
static int sg_removable(int i)
{
	const char *e = sg_key_at(i);

	if (i < sg.ng)
		return e[0] && sec_game_rule(sg.folder, e);
	return sg_stale_item(i) != NULL;
}

/* Y marks row i as a favorite of the child's, or takes the mark away: a
 * game, and no port, as with the parent's favorites */
static int sg_markable(int i)
{
	return i < sg.ng && sg_key_at(i)[0] && !ports_is(sg.folder);
}

static void sg_build(struct page *p)
{
	if (!p->built) {
		/* a fresh visit: the folder may be another one */
		sg_free();
		sg.sel = sg.first = 0;
	}
	if (!sg.loaded)
		sg_load();
	sg_stale_scan();
}

static void sg_leave(struct page *p)
{
	sg_free();	/* a big folder's list is not kept behind */
}

/* a switch: the track and the knob, as a settings row draws it (x the
 * design's left edge; right to left mirrored, on = the knob at the left) */
static void draw_switch(int x, int cy, int on, int picked)
{
	gfx_round_rect(rtl_x(x, 44), cy - 12, 44, 24, 12,
		       on ? C_FILL : picked ? C_INK2 : C_INK3);
	gfx_circle((float)rtl_px(x + (on ? 32 : 12)), (float)cy, 9.0f,
		   C_KNOB);
}

/* the system's place in child mode, in the rule's words */
static const char *sys_state(const char *folder)
{
	if (sec_mode() == SEC_MODE_ALLOW && sec_system_rule(folder))
		return T("Allowed");
	/* a blocked system: its games' switches do not say it */
	if (sec_mode() == SEC_MODE_BLOCK && !sec_system_rule(folder) &&
	    sys_shown(folder))
		return T("Only favorites");
	return sys_shown(folder) ? T("Visible") : T("Hidden");
}

static void sg_draw(struct page *p)
{
	char buf[200], cnt[48];
	int i, tw = SG_X1 - SG_X0 - 2 * SR->inset;

	gfx_set_clip(0, 0, 640, 480);
	if (!sg.n)
		gfx_text_center(320, 238, 16, C_INK2, T("No games found"));
	for (i = sg.first; i < sg.n && i < sg.first + SR->rows; i++) {
		int y = LK_Y + (i - sg.first) * SR->row_h;
		int picked = i == sg.sel;

		lk_row_back_g(SR, SG_X0, SG_X1, y, picked);
		if (i < sg.ng) {
			int on = sec_game_rule(sg.folder, sg_key_at(i));
			int fx = sec_game_fav(sg.folder, sg_key_at(i)) ?
				 LK_FAV_W : 0;
			char lab[G_KEY_MAX + 64];

			draw_switch(SG_X1 - SR->inset - 44, y + SR->row_h / 2,
				    on, picked);
			if (fx)
				star_draw(rtl_x(SG_X0 + SR->inset, LK_FAV_STAR),
					  y + SR->mid_y + 1, LK_FAV_STAR,
					  C_ACCENT);
			sg_label(lab, sizeof(lab), i);
			gfx_text_fit(buf, sizeof(buf), 16, tw - 44 - 12 - fx,
				     lab);
			rtl_text_start(SG_X0 + SR->inset + fx, y + SR->mid_y,
				       16, picked ? C_ACCENT : C_INK, buf);
		} else {
			/* greyed as a settings row that does nothing: only
			 * X removes it */
			const char *e = sg_stale_item(i);
			uint16_t ink = picked ? C_INK2 : C_INK3;
			char lab[G_KEY_MAX + 64];
			int cover = sg.stale[i - sg.ng].cover;

			/* a folder entry that covers games here says so (its
			 * games' switches follow it), and what it does */
			if (cover) {
				snprintf(lab, sizeof(lab), T("%s (all games)"),
					 e + strlen(sg.folder) + 1);
				ink = picked ? C_ACCENT : C_INK;
			} else {
				snprintf(lab, sizeof(lab), "%s",
					 e ? e + strlen(sg.folder) + 1 : "");
			}
			gfx_text_fit(buf, sizeof(buf), 16, tw, lab);
			rtl_text_start(SG_X0 + SR->inset, y + SR->name_y, 16,
				       ink, buf);
			gfx_text_fit(buf, sizeof(buf), 15, tw,
				     !cover ? T("Not on the card") :
				     sg.stale[i - sg.ng].kind ==
				     SEC_LIST_GAME_HIDDEN ||
				     sec_mode() == SEC_MODE_BLOCK ?
				     T("Hidden") : T("Allowed"));
			rtl_text_start(SG_X0 + SR->inset, y + SR->sub_y, 15,
				       ink, buf);
		}
	}
	lk_track_g(SR, (float)sg.first, sg.n, SG_X1 + 4);
	snprintf(cnt, sizeof(cnt), i18n_ntr("%d games", sg.ng), sg.ng);
	snprintf(buf, sizeof(buf), "%s · %s", sys_state(sg.folder), cnt);
	rtl_text_start(SG_X0 + SR->inset, SG_INFO_Y, 15, C_INK2, buf);
}

static int sg_key(struct page *p, int k)
{
	switch (k) {
	case K_UP:
		sg.sel--;
		break;
	case K_DOWN:
		sg.sel++;
		break;
	case K_L2:
		sg.sel -= SR->rows;
		break;
	case K_R2:
		sg.sel += SR->rows;
		break;
	case K_A:
		/* A adds, A again removes (docs/SECURITY.md 4.3) */
		if (sg.sel < sg.ng && sg_key_at(sg.sel)[0]) {
			const char *e = sg_key_at(sg.sel);

			/* switched on while a folder's entry (one the parent
			 * made when the folder was one game) blocks it: that
			 * entry is replaced by one for each of the other
			 * games it covered, or this switch would do nothing */
			int on = !sec_game_rule(sg.folder, e);

			if (on)
				sg_uncover(e);
			save_failed(sec_game_set(sg.folder, e, on));
			games_changed();
			sg_stale_scan();	/* the lists moved */
		}
		return 1;
	case K_Y:
		if (sg_markable(sg.sel)) {
			const char *e = sg_key_at(sg.sel);

			save_failed(sec_game_fav_set(sg.folder, e,
						     !sec_game_fav(sg.folder,
								   e)));
			games_changed();
			sg_stale_scan();
		}
		return 1;
	case K_X:
		if (!sg_removable(sg.sel))
			return 1;
		memset(&rm, 0, sizeof(rm));
		rm.what = RM_GAME;
		if (sg.sel < sg.ng) {
			snprintf(rm.key, sizeof(rm.key), "%s", sg.folder);
			snprintf(rm.entry, sizeof(rm.entry), "%s",
				 sg_key_at(sg.sel));
			sg_label(rm.name, sizeof(rm.name), sg.sel);
		} else {
			int j = sg.sel - sg.ng;
			const char *e = sg_stale_item(sg.sel);

			rm.kind = sg.stale[j].kind;
			snprintf(rm.key, sizeof(rm.key), "%s", e);
			if (sg.stale[j].cover) {
				/* removed as a switch is: nothing on the card
				 * changes */
				rm.cover = 1;
				snprintf(rm.name, sizeof(rm.name),
					 T("%s (all games)"),
					 e + strlen(sg.folder) + 1);
			} else {
				rm.stale = 1;
				snprintf(rm.name, sizeof(rm.name), "%s",
					 e + strlen(sg.folder) + 1);
			}
		}
		rm_open();
		return 1;
	default:
		return 0;	/* B closes the page */
	}
	if (sg.sel >= sg.n)
		sg.sel = sg.n - 1;
	if (sg.sel < 0)
		sg.sel = 0;
	lk_first_follow_g(SR, &sg.first, sg.sel, sg.n);
	return 1;
}

static int sg_hints(struct page *p, const char *const **letters,
		    const char *const **labels)
{
	static const char *const all_letters[] = { "Y", "X", "B", "A" };
	static const char *const all_labels[] = { N_("FAVORITE"), N_("REMOVE"),
						  N_("BACK"), N_("TOGGLE") };
	static const char *hl[4], *hn[4];
	int n = 0;

	if (sg_markable(sg.sel)) {
		hl[n] = all_letters[0];
		hn[n++] = all_labels[0];
	}
	if (sg.n && sg_removable(sg.sel)) {
		hl[n] = all_letters[1];
		hn[n++] = all_labels[1];
	}
	hl[n] = all_letters[2];
	hn[n++] = all_labels[2];
	if (sg.sel < sg.ng && sg_key_at(sg.sel)[0]) {
		hl[n] = all_letters[3];
		hn[n++] = all_labels[3];
	}
	*letters = hl;
	*labels = hn;
	return n;
}

static const struct page_def pd_sec_sys = {
	.name = N_("Games"),
	.build = sg_build,
	.key = sg_key,
	.draw = sg_draw,
	.hints = sg_hints,
	.leave = sg_leave,
};

/* --------------------------------------------------- the review list */

/* What a child can use (docs/SECURITY.md 4.3): the apps child mode
 * shows, then every system the card has, the ones it shows and the ones
 * it hides (A opens a system's games, to allow or block them one by one),
 * then, greyed, what the lists hold that the card no longer has. X removes
 * a row, after the confirmation. The rows are WL_MAX at most: a system
 * always has its row, the stale entries get what is left (a system's
 * stale games are on its own games page) */
static struct {
	int kind;		/* SEC_LIST_* */
	char entry[SP_ITEM];	/* as the list holds it */
} stale[WL_MAX];
static int nstale;

/* the stale entry's name on its row and in the panel: the game's entry
 * without its folder */
static const char *stale_name(int k)
{
	const char *e = stale[k].entry, *slash;

	if (stale[k].kind == SEC_LIST_APP || stale[k].kind == SEC_LIST_SYS)
		return e;
	slash = strchr(e, '/');
	return slash ? slash + 1 : e;
}

/* an entry of the lists that names nothing the card has; the stale games
 * of a card system are left to that system's own page */
static int is_stale(int kind, const char *e)
{
	char f[32];
	const char *slash;

	switch (kind) {
	case SEC_LIST_APP:
		return app_index(e) < 0;
	case SEC_LIST_SYS:
		return !card_names(e);
	}
	slash = strchr(e, '/');
	if (!slash || (size_t)(slash - e) >= sizeof(f))
		return 1;
	snprintf(f, sizeof(f), "%.*s", (int)(slash - e), e);
	return !card_names(f);
}

static void review_build(struct page *p)
{
	static const int kinds[] = { SEC_LIST_APP, SEC_LIST_SYS,
				     SEC_LIST_GAME, SEC_LIST_GAME_HIDDEN,
				     SEC_LIST_FAV };
	struct wlist *l = &p->wl;
	int i, k, pass, ncard = 0, room, any = 0, anysys = 0;

	if (!p->built)
		card_scan();
	for (i = 0; i < G_MAX_SYSTEMS; i++)
		ncard += card_sys(i) != NULL;
	wl_begin(l, l->view_top);
	/* the apps on top, as many as leave every system its row (and the
	 * systems' two headers) */
	room = WL_MAX - ncard - 2;
	for (i = 0; i < apps_count() && i < R_SYS - R_APP; i++) {
		char id[40];

		if (apps_id(i, id, sizeof(id)) || !id[0] ||
		    !sec_app_rule(id))
			continue;
		/* the two built-in emulators are never available in child
		 * mode, whatever the lists say (the owner's decision):
		 * the review says what the child will see, so they are not
		 * listed as allowed even when the rule would let them */
		if (sec_app_never_child(id))
			continue;
		if (room < (any ? 1 : 2)) {
			fprintf(stderr, "x7fe: security: review: no room for "
				"every app after %d systems\n", ncard);
			break;
		}
		if (!any) {
			wl_section(l, T("Apps"));
			room--;
			any = 1;
		}
		wl_row(l, R_APP + i, apps_name(i), NULL, NULL, 0);
		room--;
	}
	/* the systems that show, then the ones that do not */
	for (pass = 1; pass >= 0; pass--) {
		int head = 0;

		for (i = 0; i < G_MAX_SYSTEMS; i++) {
			const struct gsystem *s = card_sys(i);

			if (!s || sys_shown(s->folder) != pass)
				continue;
			if (!head) {
				wl_section(l, pass ? T("Visible") :
						     T("Hidden"));
				head = 1;
			}
			wl_row(l, R_SYS + i, s->name, NULL, NULL, WF_CHEVRON);
			anysys = 1;
		}
	}
	if (!anysys)
		wl_text(l, T("No systems with games"));
	/* the stale entries, greyed, in what is left (the header takes
	 * one) */
	nstale = 0;
	room = WL_MAX - l->n - 1;
	for (k = 0; k < N(kinds) && nstale < room; k++) {
		int n = sec_list_count(kinds[k]);

		for (i = 0; i < n && nstale < room; i++) {
			const char *e = sec_list_item(kinds[k], i);
			const char *se, *name, *sub = NULL;
			char f[32];

			if (!e || !is_stale(kinds[k], e) ||
			    (kinds[k] == SEC_LIST_FAV && fav_listed(e)))
				continue;
			if (!nstale)
				wl_section(l, T("Not on the card"));
			stale[nstale].kind = kinds[k];
			snprintf(stale[nstale].entry,
				 sizeof(stale[nstale].entry), "%s", e);
			se = stale[nstale].entry;
			name = stale_name(nstale);
			if (name != se) {
				/* a game: its folder under it */
				snprintf(f, sizeof(f), "%.*s",
					 (int)(name - se - 1), se);
				sub = f;
			}
			wl_row(l, R_STALE + nstale, name, sub, NULL,
			       WF_DISABLED);
			nstale++;
		}
	}
	wl_end(l);
}

/* X on this row removes something */
static int review_removable(int id)
{
	if (id >= R_APP && id < R_SYS)
		return 1;	/* only the apps that show have a row */
	if (id >= R_SYS && id < R_SYS + G_MAX_SYSTEMS) {
		const struct gsystem *s = card_sys(id - R_SYS);

		return s && sys_shown(s->folder);
	}
	return id >= R_STALE && id < R_STALE + nstale;
}

static void sys_open(int i)
{
	const struct gsystem *s = card_sys(i);

	if (!s)
		return;
	snprintf(sg.folder, sizeof(sg.folder), "%s", s->folder);
	snprintf(sg.name, sizeof(sg.name), "%s", s->name);
	sg.loaded = 0;		/* another folder: read when it opens */
	nav_push(&pd_sec_sys, sg.name);
}

static void review_act(struct page *p, int ev, int id)
{
	if (ev == WL_ACTIVATE && id >= R_SYS && id < R_SYS + G_MAX_SYSTEMS)
		sys_open(id - R_SYS);
}

/* X: the list never sees it (wl_key() has no use for it), so the page
 * takes it before the list. The panel's open and close build this page
 * again */
static int review_key(struct page *p, int k)
{
	const struct wrow *r = wl_focused(&p->wl);
	int id;

	if (k != K_X)
		return 0;
	if (!r || !review_removable(r->id))
		return 1;
	id = r->id;
	memset(&rm, 0, sizeof(rm));
	if (id < R_SYS) {
		rm.what = RM_APP;
		apps_id(id - R_APP, rm.key, sizeof(rm.key));
		snprintf(rm.name, sizeof(rm.name), "%s",
			 apps_name(id - R_APP) ? apps_name(id - R_APP) :
			 rm.key);
	} else if (id < R_STALE) {
		const struct gsystem *s = card_sys(id - R_SYS);

		rm.what = RM_SYS;
		snprintf(rm.key, sizeof(rm.key), "%s", s->folder);
		snprintf(rm.name, sizeof(rm.name), "%s", s->name);
	} else {
		int j = id - R_STALE;

		rm.stale = 1;
		rm.kind = stale[j].kind;
		rm.what = rm.kind == SEC_LIST_APP ? RM_APP :
			  rm.kind == SEC_LIST_SYS ? RM_SYS : RM_GAME;
		snprintf(rm.key, sizeof(rm.key), "%s", stale[j].entry);
		snprintf(rm.name, sizeof(rm.name), "%s", stale_name(j));
	}
	rm_open();
	return 1;
}

static int review_hints(struct page *p, const char *const **letters,
			const char *const **labels)
{
	static const char *const all_letters[] = { "X", "B", "A" };
	static const char *const all_labels[] = { N_("REMOVE"), N_("BACK"),
						  N_("OPEN") };
	static const char *hl[3], *hn[3];
	const struct wrow *r = wl_focused(&p->wl);
	int n = 0;

	if (r && review_removable(r->id)) {
		hl[n] = all_letters[0];
		hn[n++] = all_labels[0];
	}
	hl[n] = all_letters[1];
	hn[n++] = all_labels[1];
	if (r && r->id >= R_SYS && r->id < R_SYS + G_MAX_SYSTEMS) {
		hl[n] = all_letters[2];
		hn[n++] = all_labels[2];
	}
	*letters = hl;
	*labels = hn;
	return n;
}

static const struct page_def pd_sec_review = {
	.name = N_("Games"),
	.build = review_build,
	.act = review_act,
	.key = review_key,
	.hints = review_hints,
};

/* --------------------------------------------------------- Security */

static const char *const mode_opts[] = { N_("Block selected"),
					 N_("Allow selected") };
/* the play time choices (docs/SECURITY.md 8: 0, 30, 60, 90, 120, 180). The
 * last one, 1 min, is there to try the limit out: see limit_n() */
static const char *const limit_opts[] = { N_("Off"), N_("30 min"),
	N_("1 h"), N_("1 h 30"), N_("2 h"), N_("3 h"), N_("1 min") };
static const int limit_mins[] = { 0, 30, 60, 90, 120, 180, 1 };

_Static_assert(N(limit_opts) == N(limit_mins), "a minute count per choice");

/* how many of them are offered: 1 min only with the Developer options on,
 * or while it is the one set (the row must not show another) */
static int limit_n(void)
{
	return N(limit_mins) - (!sysconf_get_bool(SC_DEV_OPTIONS, 0) &&
				sec_limit_min() != 1);
}

/* the choice the allowance is: its own, else the nearest (the file may
 * hold another number: the usage line still says the real one) */
static int limit_pos(void)
{
	int m = sec_limit_min(), i, best = 0;

	for (i = 1; i < limit_n(); i++) {
		int d = abs(limit_mins[i] - m), bd = abs(limit_mins[best] - m);

		if (d < bd)
			best = i;
	}
	return best;
}

/* "1h 12m of the 2 h allowance played"; empty without an allowance */
static void usage_line(char *dst, size_t n)
{
	int lim = sec_limit_min(), i;
	char allow[48];
	size_t u;

	dst[0] = 0;
	if (!lim)
		return;
	fmt_dur(allow, sizeof(allow), lim);
	for (i = 1; i < N(limit_mins); i++)
		if (limit_mins[i] == lim)
			snprintf(allow, sizeof(allow), "%s", T(limit_opts[i]));
	/* the time played, then the rest of the sentence after a space */
	fmt_dur(dst, n, sec_play_used_s() / 60);
	u = strlen(dst);
	if (u + 1 < n) {
		dst[u++] = ' ';
		snprintf(dst + u, n - u, T("of the %s allowance played"),
			 allow);
	}
}

static void set_limit(int pos)
{
	if (pos < 0 || pos >= N(limit_mins))
		return;
	/* every change starts a fresh round (security.c) */
	save_failed(sec_limit_set(limit_mins[pos]));
}

static void limit_picked(int idx, void *ctx)
{
	set_limit(idx);
}

static void set_mode(int allow)
{
	int was = sec_mode();

	save_failed(sec_mode_set(allow ? SEC_MODE_ALLOW : SEC_MODE_BLOCK));
	/* the lists are rebuilt for the rule that survived the save, not
	 * for the one that was asked for: a failed save left the old mode */
	if (sec_mode() != was) {
		/* the other rule's lists are what shows now */
		games_changed();
		apps_vis_changed();
	}
}

/* the page is built again after a wheel: the wheel's close builds it
 * before done() has changed anything, and while the close still slides
 * nav_refresh() does nothing, so the page is filled here directly */
static void refresh(void *ctx)
{
	struct page *p = ctx;

	if (p && p->def->build)
		p->def->build(p);
	nav_refresh();
}

/* the wheel stored a new PIN (or was left): the rows say which. "Set
 * PIN" and the start-up switch make it with the start-up lock on
 * (pinpick_open's PP_SET) */
static void pin_set_done(int ok, void *ctx)
{
	refresh(ctx);
}

/* a new PIN keeps child mode, its lists and the start-up lock
 * (security.c): nothing came or went, the rows only say the new length */
static void pin_change_done(int ok, void *ctx)
{
	refresh(ctx);
}

/* the PIN matched: the PIN goes, child mode and the start-up lock with
 * it */
static void pin_remove_done(int ok, void *ctx)
{
	if (ok) {
		int had = sec_child_on();

		save_failed(sec_remove_pin());
		/* a failed save left the PIN and child mode as they were
		 * (security.c): only a removal that took effect changes
		 * what the filters must show */
		if (had && !sec_child_on())
			child_changed();
	}
	refresh(ctx);
}

/* "Remove the PIN?" said yes: the PIN guards its own removal */
static void pin_remove_ask(void *ctx)
{
	sec_confirm_pin(N_("Remove PIN"), pin_remove_done, ctx);
}

/* "Lock at start-up" off: the PIN matched */
static void boot_off_done(int ok, void *ctx)
{
	if (ok)
		save_failed(sec_boot_lock_set(0));
	refresh(ctx);
}

static void child_on(void)
{
	int rc = sec_child_set(1);

	if (rc != SEC_OK) {
		/* not saved: security.c left child mode off, so the page
		 * stays (its switch is built again, off) and says so */
		save_failed(rc);
		return;
	}
	child_changed();
	/* the console is the child's now: nav closes every page of
	 * Settings and puts Home up (nav_child_mode_entered), so there is
	 * nothing of this page left to fill again */
	nav_child_mode_entered();
}

/* "Turn on child mode?" said yes. When it went on, nav left this page
 * for the Games tab: there is nothing here to refresh (the page is gone) */
static void child_on_ask_yes(void *ctx)
{
	child_on();
	if (!sec_child_on())
		refresh(ctx);
}

/* Before child mode goes on, how to leave it (docs/SECURITY.md 4.2):
 * after the PIN exists, so a PIN made for it is confirmed first */
static void child_on_ask(void *ctx)
{
	ask_open(N_("Child mode"), N_("Turn on child mode?"),
		 N_("To leave child mode, press SELECT on the Games page and "
		    "enter your PIN."),
		 N_("Cancel"), N_("Turn on"), 0, child_on_ask_yes, ctx);
}

/* child mode needs a PIN to be on: the wheel made one (with the start-up
 * lock off: child mode starts without the PIN anyway), then the question */
static void child_pin_done(int ok, void *ctx)
{
	refresh(ctx);
	if (ok && sec_pin_set())
		child_on_ask(ctx);
}

/* turning child mode off is the PIN's business (docs/SECURITY.md 4) */
static void child_off_done(int ok, void *ctx)
{
	if (ok) {
		int was = sec_child_on();

		save_failed(sec_child_set(0));
		/* a failed save leaves child mode on: the filters then
		 * stay as child mode has them */
		if (was && !sec_child_on())
			child_changed();
	}
	refresh(ctx);
}

/* Allow selected before anything was allowed shows nothing at all */
static int allow_empty(void)
{
	return sec_mode() == SEC_MODE_ALLOW &&
	       !sec_list_count(SEC_LIST_SYS) &&
	       !sec_list_count(SEC_LIST_GAME) && !sec_list_count(SEC_LIST_FAV);
}

/* "Start from all systems, then remove": a line per system in the file */
static void start_all(void)
{
	int i, bad = 0;

	for (i = 0; i < G_MAX_SYSTEMS; i++) {
		const struct gsystem *s = card_sys(i);

		if (s && sec_system_set(s->folder, 1))
			bad = 1;
	}
	save_failed(bad);
	games_changed();
}

static void security_build(struct page *p)
{
	struct wlist *l = &p->wl;
	struct wrow *r;
	int pin = sec_pin_set(), child = sec_child_on();
	int allow = sec_mode() == SEC_MODE_ALLOW;

	if (!p->built)
		card_scan();
	wl_begin(l, l->view_top);
	/* the PIN, then what it locks (docs/SECURITY.md 4.2): the start-up
	 * lock is a switch of its own, there only with a PIN; child mode
	 * makes one when there is none */
	if (!pin) {
		wl_row(l, M_SETPIN, T("Set PIN"), NULL, NULL, WF_CHEVRON);
	} else {
		r = wl_row(l, M_CHANGE, T("Change PIN"), NULL, NULL,
			   WF_CHEVRON);
		snprintf(r->sub, sizeof(r->sub),
			 i18n_ntr("PIN, %d digits", sec_pin_len()),
			 sec_pin_len());
		wl_row(l, M_REMOVE, T("Remove PIN"), NULL, NULL, WF_CHEVRON);
	}
	/* active without a PIN too: on then makes one (Set PIN's steps) */
	wl_toggle(l, M_BOOT, T("Lock at start-up"), NULL,
		  pin && sec_boot_lock());
	wl_spacer(l, 16, 1);
	wl_toggle(l, M_CHILD, T("Child mode"), NULL, child);
	/* the rule is visible and settable with child mode off too (B1):
	 * it is what child mode will do, and the parent sets it before
	 * turning child mode on. With child mode on the page itself is
	 * out of reach (nav steps over the Settings tab), so this row is
	 * the parent's while the console is still theirs */
	r = wl_choice(l, M_MODE, T("Rule"), mode_opts, N(mode_opts), allow);
	snprintf(r->sub, sizeof(r->sub), "%s",
		 allow ? T("Only what is allowed") :
			 T("Everything except what is blocked"));
	if (allow_empty()) {
		wl_para(l, T("Nothing is allowed yet - add systems or games "
			     "below"));
		wl_row(l, M_START_ALL, T("Start from all systems, then remove"),
		       NULL, NULL, 0);
	}
	wl_row(l, M_SYSTEMS, T("Systems"), NULL, NULL, WF_CHEVRON);
	wl_row(l, M_APPS, T("Apps"), NULL, NULL, WF_CHEVRON);
	wl_row(l, M_GAMES, T("Games"), NULL, NULL, WF_CHEVRON);
	wl_spacer(l, 16, 1);
	r = wl_choice(l, M_LIMIT, T("Play time"), limit_opts, limit_n(),
		      limit_pos());
	usage_line(r->sub, sizeof(r->sub));
	/* what the allowance counts (docs/SECURITY.md 5.1): a game or an
	 * app running - not the menus, not the FN menu, not standby */
	wl_para(l, T("Only time in games and apps counts"));
	wl_spacer(l, 16, 1);
	/* the recovery: both "security" and the "security.tmp" a crash may
	 * leave beside it (security.c); the second line is the start-up
	 * lock's own when the file cannot be read */
	wl_para(l, T("Forgot the PIN?"));
	wl_para(l, T("Delete the security files in X7GAME/x7game on a PC."));
	wl_end(l);
}

static void security_act(struct page *p, int ev, int id)
{
	const struct wrow *r = &p->wl.rows[p->wl.focus];
	int allow = sec_mode() == SEC_MODE_ALLOW;

	switch (id) {
	case M_SETPIN:
		/* a PIN made here locks the start-up (docs/SECURITY.md 4.2) */
		pinpick_open_new(1, pin_set_done, p);
		break;
	case M_CHANGE:
		pinpick_open(PP_CHANGE, pin_change_done, p);
		break;
	case M_REMOVE:
		/* what goes with it, then the PIN */
		ask_open(N_("Remove PIN"), N_("Remove the PIN?"),
			 N_("Child mode is turned off too, and the console no "
			    "longer locks at start-up."),
			 N_("Cancel"), N_("Remove PIN"), 1, pin_remove_ask, p);
		break;
	case M_BOOT:
		/* Off opens the console at start-up, so it is the PIN's to
		 * allow; on only adds the lock, as child mode's on does.
		 * On without a PIN makes one first (length, enter, confirm):
		 * the lock is on once it is confirmed; backing out leaves
		 * no PIN and the lock off */
		if (!r->on)
			sec_confirm_pin(N_("Lock at start-up"), boot_off_done,
					p);
		else if (!sec_pin_set())
			pinpick_open_new(1, pin_set_done, p);
		else
			save_failed(sec_boot_lock_set(1));
		break;
	case M_CHILD:
		if (!r->on)
			sec_confirm_pin(N_("Child mode"), child_off_done, p);
		else if (!sec_pin_set())
			/* the PIN first (its start-up lock off: child mode
			 * starts without the PIN), then the question */
			pinpick_open_new(0, child_pin_done, p);
		else
			child_on_ask(p);
		break;
	case M_MODE:
		set_mode(ev == WL_CHANGED ? r->pos : !allow);
		break;
	case M_START_ALL:
		start_all();
		break;
	case M_SYSTEMS:
		nav_push(&pd_sec_systems, allow ? N_("Allowed systems") :
						  N_("Blocked systems"));
		break;
	case M_APPS:
		nav_push(&pd_sec_apps, allow ? N_("Allowed apps") :
					       N_("Blocked apps"));
		break;
	case M_GAMES:
		nav_push(&pd_sec_review, allow ? N_("Allowed games") :
						 N_("Blocked games"));
		break;
	case M_LIMIT:
		if (ev == WL_ACTIVATE)
			radio_open(N_("Play time"), limit_opts, limit_n(),
				   r->pos, limit_picked, NULL);
		else
			set_limit(r->pos);
		break;
	}
}

const struct page_def pd_security = {
	.name = N_("Security"),
	.build = security_build,
	.act = security_act,
};

int secpage_on_page(const struct page *p)
{
	const struct page_def *d = p ? p->def : NULL;

	return d == &pd_security || d == &pd_sec_systems ||
	       d == &pd_sec_apps || d == &pd_sec_sys ||
	       d == &pd_sec_review || d == &pd_sec_ask ||
	       d == &pd_sec_confirm;
}
