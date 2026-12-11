// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * custpage - the Customization page, see custpage.h.
 *
 * The colours a user picked for a game are never changed here except by
 * "Reset cartridge colors": the mode only decides what the games without a
 * choice of their own show (colors.c).
 *
 * Right to left (docs/RTL-PLAN.md): the pages are lists (wlist.c mirrors
 * them) and viewcards.c's previews; the reset's dialog mirrors its title,
 * rows and paragraph box here.
 */
/* rtl: mirrored */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "colors.h"
#include "custpage.h"
#include "games.h"
#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "mirror.h"
#include "nav.h"
#include "radio.h"
#include "ui.h"
#include "viewcards.h"
#include "views.h"
#include "wlist.h"

#define N(a)	((int)(sizeof(a) / sizeof((a)[0])))

/* the choice's order, and the setting's mode for each */
static const char *const mode_opts[] = { N_("All systems"),
					 N_("Per system"), N_("Off") };
static const int mode_of[] = { COLORS_AUTO_ALL, COLORS_AUTO_SYSTEMS,
			       COLORS_AUTO_OFF };

enum { C_MODE = 1, C_SYSTEMS, C_RESET, C_NONGAMES, C_UNSCRAPED };

static const struct page_def pd_cust_view, pd_cust_colors, pd_cust_hide,
			     pd_cust_ui;

/* the categories, in their order on the page: a row each (its name, what
 * is in it), opening its page */
static const struct {
	const char *title, *sub;
	const struct page_def *page;
} cats[] = {
	{ N_("Games View"), N_("Systems view, Games view"), &pd_cust_view },
	{ N_("Cartridge Colors"), N_("Automatic colors, reset"),
	  &pd_cust_colors },
	{ N_("Hide Games"), N_("Non-games, unscraped files"), &pd_cust_hide },
	{ N_("Colors"), N_("Accent color, handheld color"), &pd_cust_ui },
};

static int mode_pos(void)
{
	int m = colors_auto_mode(), i;

	for (i = 0; i < N(mode_of); i++)
		if (mode_of[i] == m)
			return i;
	return N(mode_of) - 1;
}

#ifdef X7_HEADLESS
/* the test harness reads what the switches left: every shown system's
 * folder and count */
static void log_counts(const char *why)
{
	int i;

	fprintf(stderr, "x7fe: hide %s nongames=%d unscraped=%d:", why,
		gmeta_hide_nongames(), gmeta_hide_unscraped());
	for (i = 0; i < games_nshown(); i++)
		fprintf(stderr, " %s=%d", games_get(i)->folder,
			games_get(i)->ngames);
	fprintf(stderr, "\n");
}
#endif

static void custom_build(struct page *p)
{
	struct wlist *l = &p->wl;
	int i;

	wl_begin(l, l->view_top);
	for (i = 0; i < N(cats); i++)
		wl_row(l, 1 + i, T(cats[i].title), T(cats[i].sub), NULL,
		       WF_CHEVRON);
	wl_end(l);
}

static void custom_act(struct page *p, int ev, int id)
{
	if (ev == WL_ACTIVATE && id >= 1 && id <= N(cats))
		nav_push(cats[id - 1].page, NULL);
}

const struct page_def pd_custom = {
	.name = N_("Customization"),
	.build = custom_build,
	.act = custom_act,
};

/* --------------------------------------------------------- Games View */

/* the two view rows over the preview (viewcards.c: the preview follows
 * the focused row and the rows' buttons go through viewcards_page_key()) */
static void view_build(struct page *p)
{
	wl_begin(&p->wl, VIEWCARDS_LIST_TOP);
	viewcards_rows(&p->wl);
	wl_end(&p->wl);
}

static const struct page_def pd_cust_view = {
	.name = N_("Games View"),
	.build = view_build,
	.key = viewcards_page_key,
	.draw = viewcards_page_draw,
	.anim = viewcards_page_anim,
};

/* -------------------------------------------------------------- Colors */

/* the accent and the handheld over the preview (viewcards.c: both themes
 * in the accent, the R36S in its shell; the rows' buttons go through it) */
static void ui_build(struct page *p)
{
	wl_begin(&p->wl, VIEWCARDS_LIST_TOP);
	viewcards_color_rows(&p->wl);
	wl_end(&p->wl);
}

static const struct page_def pd_cust_ui = {
	.name = N_("Colors"),
	.build = ui_build,
	.key = viewcards_page_key,
	.draw = viewcards_page_draw,
	.anim = viewcards_page_anim,
	.leave = viewcards_page_leave,
};

/* --------------------------------------------------- Cartridge Colors */

/* the mode, the systems (per system only) and the reset, over the preview
 * (its shelf of cartridges in the colours the mode gives) */
static void colors_build(struct page *p)
{
	struct wlist *l = &p->wl;
	struct wrow *r;

	wl_begin(l, VIEWCARDS_LIST_TOP);
	r = wl_choice(l, C_MODE, T("Cartridge colors"), mode_opts, N(mode_opts),
		      mode_pos());
	snprintf(r->sub, sizeof(r->sub), "%s",
		 T("Automatic colors from the pictures"));
	if (colors_auto_mode() == COLORS_AUTO_SYSTEMS)
		wl_row(l, C_SYSTEMS, T("Systems"), T("Which systems have them"),
		       NULL, WF_CHEVRON);
	wl_row(l, C_RESET, T("Reset cartridge colors"),
	       T("Forget the colors picked for single games"), NULL,
	       WF_CHEVRON);
	wl_end(l);
}

/* ---------------------------------------------------------- Hide Games */

static void hide_build(struct page *p)
{
	struct wlist *l = &p->wl;

#ifdef X7_HEADLESS
	log_counts("page");
#endif
	wl_begin(l, l->view_top);
	wl_toggle(l, C_NONGAMES, T("Hide non-games"),
		  T("Entries the scraper marked as not a game"),
		  gmeta_hide_nongames());
	wl_toggle(l, C_UNSCRAPED, T("Hide unscraped files"),
		  T("In scraped systems, files the scraper didn't find"),
		  gmeta_hide_unscraped());
	wl_end(l);
}

/* the shown system whose folder is f, -1 when it has no games now */
static int shown_index(const char *f)
{
	int i;

	for (i = 0; f[0] && i < games_nshown(); i++)
		if (!strcmp(games_get(i)->folder, f))
			return i;
	return -1;
}

/* the place of the game <was> in the Game page's new list: the same file
 * (as games_rename() finds it), else, when it is hidden now, the game
 * that took its place in the order, or the last one */
static int find_again(const struct ggame *was)
{
	int i;

	for (i = 0; i < cur_ngames; i++)
		if (!strcmp(cur_games[i].file, was->file))
			return i;
	for (i = 0; i < cur_ngames; i++)
		if (games_cmp(&cur_games[i], was) > 0)	/* the list's order */
			return i;
	return cur_ngames > 0 ? cur_ngames - 1 : 0;
}

/* what hides games changed (a Hide switch, a settings reset, child
 * mode's rules or lists): the lists and counts are made again,
 * so the Games tab's indexes and its list pointer are found again by the
 * systems' folders. The Game page stays open when its
 * system still has games, else the tab goes back to Home. */
void custpage_hidden_changed(void)
{
	const struct gsystem *s;
	/* the picked game, kept by value: its list goes below */
	static struct ggame was;
	char self[32] = "", curf[32] = "";
	int i, old_sel = sel_sys, had = 0;

	if (cur_games && sel_game >= 0 && sel_game < cur_ngames) {
		was = cur_games[sel_game];
		had = 1;
	}
	s = games_get(sel_sys);
	if (s)
		snprintf(self, sizeof(self), "%s", s->folder);
	s = games_get(cur_sys);
	if (s)
		snprintf(curf, sizeof(curf), "%s", s->folder);
	/* every list goes and every system is counted again, as at start
	 * (the systems keep their places: systems.txt has not changed) */
	games_lists_free(-1);
	games_init();
	colors_invalidate();
	views_release();	/* a list view's shelf was keyed by index */
	/* Home stays on its system; when that one is gone, on the one that
	 * took its place */
	i = shown_index(self);
	sel_sys = i >= 0 ? i : old_sel;
	if (sel_sys >= games_nshown())
		sel_sys = games_nshown() > 0 ? games_nshown() - 1 : 0;
	scroll = scroll_target = (float)sel_sys;
	cur_games = NULL;
	cur_ngames = 0;
	/* only a Game page is kept (anything else that held a list, as
	 * Search, starts again from Home) */
	i = shown_index(curf);
	if (nav_games_state_get() == ST_GAME && i >= 0) {
		cur_sys = i;
		cur_games = games_list(i, &cur_ngames);
	}
	if (nav_games_state_get() != ST_HOME && cur_ngames <= 0) {
		nav_games_state(ST_HOME);
		cur_games = NULL;
		cur_ngames = 0;
	}
	/* the same game again, wherever it is now: games that appear or go
	 * before it move its place in the list */
	if (cur_ngames > 0 && had)
		sel_game = find_again(&was);
	if (sel_game >= cur_ngames)
		sel_game = cur_ngames > 0 ? cur_ngames - 1 : 0;
	gscroll = gscroll_target = (float)sel_game;
#ifdef X7_HEADLESS
	log_counts("changed");
	fprintf(stderr, "x7fe: hide games tab state=%d cur=%s n=%d sel=%d\n",
		nav_games_state_get(), curf, cur_ngames, sel_game);
	fprintf(stderr, "x7fe: hide list:");
	for (i = 0; i < cur_ngames; i++)
		fprintf(stderr, " [%s]", cur_games[i].name);
	fprintf(stderr, "\n");
#endif
}

static void set_hide(const char *which, int on)
{
	if (gmeta_set_hide(which, on))
		set_toast(T("Could not save the setting"));
	custpage_hidden_changed();
}

static void set_mode(int pos)
{
	if (colors_auto_set_mode(mode_of[pos]))
		set_toast(T("Could not save the setting"));
	/* the carousels show the new colours: every cached answer goes */
	colors_invalidate();
}

static void mode_picked(int idx, void *ctx)
{
	set_mode(idx);
}

static void reset_colors_open(void);
static const struct page_def pd_systems;

/* the Cartridge Colors and Hide Games rows */
static void rows_act(struct page *p, int ev, int id)
{
	const struct wrow *r = &p->wl.rows[p->wl.focus];

	switch (id) {
	case C_MODE:
		if (ev == WL_ACTIVATE)
			radio_open("Cartridge colors", mode_opts, N(mode_opts),
				   r->pos, mode_picked, NULL);
		else
			set_mode(r->pos);
		break;
	case C_SYSTEMS:
		nav_push(&pd_systems, NULL);
		break;
	case C_RESET:
		reset_colors_open();
		break;
	case C_NONGAMES:
		set_hide(SC_HIDE_NONGAMES, r->on);
		break;
	case C_UNSCRAPED:
		set_hide(SC_HIDE_UNSCRAPED, r->on);
		break;
	}
}

static const struct page_def pd_cust_colors = {
	.name = N_("Cartridge Colors"),
	.build = colors_build,
	.act = rows_act,
	.key = viewcards_page_key,
	.draw = viewcards_page_draw,
	.anim = viewcards_page_anim,
};

static const struct page_def pd_cust_hide = {
	.name = N_("Hide Games"),
	.build = hide_build,
	.act = rows_act,
};

/* ------------------------------------------------------- the systems */

/* a row per shown system: a row past the list's end could not be reached */
_Static_assert(WL_MAX >= G_MAX_SYSTEMS + 1,
	       "the Systems page needs a row for every system");

static void systems_build(struct page *p)
{
	struct wlist *l = &p->wl;
	int n = games_nshown(), i;

	wl_begin(l, l->view_top);
	for (i = 0; i < n; i++) {
		const struct gsystem *s = games_get(i);

		if (s)
			wl_toggle(l, 1 + i, s->name, NULL, colors_auto_sys(i));
	}
	if (!n)
		wl_text(l, T("No systems with games"));
	wl_end(l);
}

static void systems_act(struct page *p, int ev, int id)
{
	if (id < 1)
		return;
	if (colors_auto_sys_set(id - 1, p->wl.rows[p->wl.focus].on))
		set_toast(T("Could not save the setting"));
	colors_invalidate();
}

static const struct page_def pd_systems = {
	.name = N_("Systems"),
	.build = systems_build,
	.act = systems_act,
};

/* ------------------------------------------- the reset of the colours */

#define PANEL_X		60
#define PANEL_Y		120
#define PANEL_W		520
#define PANEL_H		270
#define TEXT_X		84
#define TEXT_W		400	/* the paragraphs' lines */

static int sel;			/* 0 Cancel, 1 Reset */

static void reset_draw(struct page *p)
{
	static const char *const rows[2] = { N_("Cancel"),
					     N_("Reset cartridge colors") };
	const char *p1 = T("The colors picked for single games are "
			   "forgotten: those games show what the Cartridge "
			   "colors setting gives them.");
	const char *p2 = T("The setting itself, the emulators and the games "
			   "stay.");
	/* the panel grows down when a language needs more lines */
	int n = gfx_text_nlines(15, TEXT_W, p1) +
		gfx_text_nlines(15, TEXT_W, p2) + 1;
	int extra = 56 + 22 * n + 46 - (PANEL_H - 80), i;

	if (extra < 0)
		extra = 0;
	/* the panel and the rows' bands are symmetric about the middle; the
	 * title and the rows start at the start side, the paragraphs' box
	 * is mirrored (each paragraph aligns by its own direction in it) */
	draw_panel_chrome(PANEL_X, PANEL_Y, PANEL_W, PANEL_H + extra);
	rtl_text_start(TEXT_X, PANEL_Y + 16, 20, C_INK,
		       T("Reset cartridge colors?"));
	gfx_text_para(rtl_x(TEXT_X, TEXT_W),
		      gfx_text_para(rtl_x(TEXT_X, TEXT_W), PANEL_Y + 56, 15, 22,
				    TEXT_W, C_INK, p1) + 22,
		      15, 22, TEXT_W, C_INK, p2);
	for (i = 0; i < 2; i++) {
		int ry = PANEL_Y + PANEL_H + extra - 80 + i * 36;

		if (i == sel) {
			gfx_round_rect(PANEL_X + 16, ry, PANEL_W - 32, 30, 10,
				       C_SEL);
			rtl_text_start(TEXT_X, ry + 7, 16, C_ACCENT,
				       T(rows[i]));
		} else {
			rtl_text_start(TEXT_X, ry + 7, 16, C_INK, T(rows[i]));
		}
	}
}

static int reset_key(struct page *p, int k)
{
	if (k == K_UP || k == K_DOWN) {
		sel = k == K_DOWN;
		return 1;
	}
	if (k != K_A)
		return 0;	/* B cancels, like the Cancel row */
	if (sel) {
		int bad = colors_reset_choices();

		nav_pop();
		set_toast(bad ? T("Could not reset the cartridge colors") :
				T("Cartridge colors reset"));
	} else {
		nav_pop();
	}
	return 1;
}

static int reset_hints(struct page *p, const char *const **letters,
		       const char *const **labels)
{
	static const char *const l[] = { "B", "A" };
	static const char *const n[] = { N_("CANCEL"), N_("SELECT") };

	*letters = l;
	*labels = n;
	return 2;
}

static const struct page_def pd_reset_colors = {
	.name = N_("Reset cartridge colors"),
	.key = reset_key,
	.draw = reset_draw,
	.hints = reset_hints,
};

static void reset_colors_open(void)
{
	sel = 0;		/* Cancel is picked first */
	nav_push(&pd_reset_colors, NULL);
}
