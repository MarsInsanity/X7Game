// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * nav - the tabs, the Settings page stack and the moves between pages.
 *
 * A move is made of two pictures (slide.c): what is on screen under the
 * header now, and what will be there after. The model changes to the
 * destination first, both pictures are taken, and while the state is
 * ST_SLIDE the frame is put together from them. When it ends, the state is
 * the destination's: ST_PAGE for Apps and Settings, the Games page's own
 * state (kept while away) for Games.
 *
 * Right to left (docs/RTL-PLAN.md 1.4, the owner's D1): the tabs keep their
 * order but are laid out from the right, so L1 and R1 stay screen
 * directions - L1 goes to the tab on the left, which is the next one - and
 * every slide goes the other way on the screen: a page that opens comes in
 * from the left. The breadcrumb starts at the right, its chevrons turned.
 */
/* rtl: mirrored */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "apps.h"
#include "appperm.h"
#include "appspage.h"
#include "batpage.h"
#include "dialog.h"
#include "ease.h"
#include "egg.h"
#include "frame.h"
#include "frametime.h"
#include "games.h"
#include "gfx.h"
#include "ginfo.h"
#include "i18n.h"
#include "icons.h"
#include "input.h"
#include "launch.h"
#include "main.h"
#include "mirror.h"
#include "motion.h"
#include "nav.h"
#include "overlay.h"
#include "ripple.h"
#include "security.h"
#include "secpage.h"
#include "setpages.h"
#include "sfx.h"
#include "slide.h"
#include "storage.h"
#include "switcher.h"
#include "sysconf.h"
#include "syspage.h"
#include "ui.h"
#include "usbxfer.h"
#include "views.h"

#define SLIDE_TIME	EASE_PAGE	/* s, both kinds of move */
#define OVER_SHIFT	96	/* how far a page comes in from (opening) or
				   goes out to (closing), px */
#define UNDER_SHIFT	40	/* how far the page under it moves aside */
#define VIEW_ROOT	50	/* the Settings list starts under the header */
#define VIEW_SUB	70	/* a page under its breadcrumb */

static int tab = TAB_GAMES;	/* what the header shows */
static int games_state = ST_HOME;	/* the Games page's state while away */
static struct page stack[NAV_DEPTH];
static int depth;		/* pages on the stack; 0 before Settings
				   was first opened */
static int anim;		/* the top page's scroll still moves */
static int start_after;		/* a game starts when the Games page is up */

/* the move in progress */
static struct {
	int axis;		/* a page opens or closes over another, else
				   the full-width slide of the tabs */
	int dir;		/* the tabs: +1, the content moves left on
				   the screen; a page: +1 opens, -1 closes */
	int to_tab;
} tr;

static float clamp01(float f)
{
	return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}


static struct page *top_page(void);
static void ensure_root(void);
static void page_build(struct page *p);

/* every page on the stack is told it goes */
static void leave_all(void)
{
	int i;

	for (i = depth - 1; i >= 0; i--)
		if (stack[i].def->leave)
			stack[i].def->leave(&stack[i]);
}

void nav_card_reloaded(void)
{
	struct page *p = top_page();
	int i;

	if (state != ST_PAGE || !p)
		return;
	if (!secpage_on_page(p) && !storage_on_page(p))
		return;
	for (i = depth - 1; i >= 1; i--)
		if (stack[i].def->leave)
			stack[i].def->leave(&stack[i]);
	depth = 1;
	ensure_root();
	page_build(&stack[0]);
	anim = 0;
	force_next_full = 1;
	ui_seq++;
}

/* the data was read again: the look, language, motion, frame-time switch
 * and apps, without touching the tabs or the pages that are up */
void nav_reload(void)
{
	theme_init();
	i18n_init();
	motion_init();
	frametime_reload();
	apps_init();	/* the Apps tab's entries, sorted as it says */
}

void nav_init(void)
{
	leave_all();
	tab = TAB_GAMES;
	depth = 0;
	anim = 0;
	/* the settings decide the look, the language and the motion from
	 * the first page */
	nav_reload();
}

int nav_tab(void)
{
	return tab;
}

int nav_depth(void)
{
	return depth;
}

int nav_animating(void)
{
	return state == ST_SLIDE || anim;
}

/* ------------------------------------------------------------- pages */

static struct page *top_page(void)
{
	return depth > 0 ? &stack[depth - 1] : NULL;
}

int nav_dialog_open(void)
{
	const struct page *p = top_page();

	return p && (p->def->flags & (PF_DIALOG | PF_PROMPT));
}

int nav_keyboard_open(void)
{
	const struct page *p = top_page();

	return p && (p->def->flags & PF_KEYBOARD);
}

static void page_build(struct page *p)
{
	if (p->def->build)
		p->def->build(p);
	p->built = 1;
}

/* the page that is up, filled again: a press on its focused row ends if
 * the row is not where it was any more (a page that draws itself keeps
 * its things where they are) */
static void rebuild(struct page *p)
{
	int x, y, w, h, c0, c1;

	page_build(p);
	if (p->def->draw)
		return;
	if (wl_focus_box(&p->wl, &x, &y, &w, &h, &c0, &c1))
		ripple_follow(x, y, w, h);
	else
		ripple_cancel();
}

static void page_init(struct page *p, const struct page_def *def,
		      const char *title, int view_top)
{
	memset(p, 0, sizeof(*p));
	p->def = def;
	snprintf(p->title, sizeof(p->title), "%s", title ? title : def->name);
	p->wl.view_top = view_top;
	p->wl.focus = 0;
	page_build(p);
	/* the page appears already scrolled to its focus (a radio list
	 * opens on its chosen entry): the picture that slides in is the
	 * page as it will rest */
	p->wl.scroll = p->wl.target;
	if (p->def->tick_ms > 0)
		p->next_tick = now_ms() + p->def->tick_ms;
#ifdef X7_HEADLESS
	{
		int i;

		/* the test build lists what a page opens with */
		fprintf(stderr, "x7fe: page %s:", p->title);
		for (i = 0; i < p->wl.n; i++)
			if (p->wl.rows[i].title[0])
				fprintf(stderr, " [%s]", p->wl.rows[i].title);
		fprintf(stderr, "\n");
	}
#endif
}

/* the Settings list is made the first time Settings is shown */
static void ensure_root(void)
{
	if (!depth) {
		page_init(&stack[0], &pd_settings, NULL, VIEW_ROOT);
		depth = 1;
	}
}

/* ------------------------------------------------------------ drawing */

/* the breadcrumb's text (15: legible on the device; it was 12) and its
 * chevrons, on the line under the header (the pages start at VIEW_SUB) */
#define CRUMB_SIZE	15
#define CRUMB_TOP	48
#define CRUMB_CHEV	12	/* (the icon's heights: 12, 16, 24) */

/* the crumb's names, each cut to at most cap px; its width */
static int crumb_width(int cap, int cw)
{
	int i, w = 0;

	for (i = 0; i < depth; i++) {
		char buf[64];

		gfx_text_fit(buf, sizeof(buf), CRUMB_SIZE, cap,
			     T(i ? stack[i].title : "Settings"));
		w += gfx_text_width(CRUMB_SIZE, buf) +
		     (i < depth - 1 ? cw + 12 : 0);
	}
	return w;
}

/* "Settings > About handheld > Third party licenses" under the header, the
 * page that is up in the accent colour; a long name is cut to fit, and
 * cut shorter while the whole line would not fit the screen (a deep page
 * in a long language). Right to left it reads from the right, each
 * chevron turned to point on (left) */
static void draw_breadcrumb(void)
{
	int x = 10, i, cap = 190;
	int cw = icon_width(ICON_CHEVRON, CRUMB_CHEV);

	while (cap > 60 && crumb_width(cap, cw) > 620)
		cap -= 10;
	for (i = 0; i < depth; i++) {
		/* the titles are English keys: translated here */
		const char *name = T(i ? stack[i].title : "Settings");
		int last = i == depth - 1;
		char buf[64];

		gfx_text_fit(buf, sizeof(buf), CRUMB_SIZE, cap, name);
		rtl_text_start(x, CRUMB_TOP, CRUMB_SIZE,
			       last ? C_ACCENT : C_INK2, buf);
		x += gfx_text_width(CRUMB_SIZE, buf);
		if (!last) {
			x += 6;
			rtl_icon(ICON_CHEVRON, x, CRUMB_TOP + 3, CRUMB_CHEV,
				 C_INK2, 1);
			x += cw + 6;
		}
	}
}

/* the hint groups of a list page: the D-pad's CHANGE on a row Left and
 * Right change (the cards, a slider, the brightness bar, a choice), B
 * always, A for what A does on the focused row (none when it does nothing
 * there): CHANGE where it changes the setting (the cards, an entry of a
 * radio list, a choice row: A opens its list), TOGGLE on a switch,
 * OPEN on a row that opens a page or a panel (an entry, a chevron row),
 * SELECT on a row that acts at once (Create bug report ...) */
static void draw_list_hints(const struct page *p)
{
	static const char *const letters[] = { HINT_DPAD_LR, "B", "A" };
	const char *labels[3] = { N_("CHANGE"), N_("BACK"), N_("SELECT") };
	const struct wrow *r = wl_focused(&p->wl);
	int dpad = 0, a = 1;

	if (r && !(r->flags & WF_DISABLED))
		dpad = r->kind == W_CARDS || r->kind == W_SLIDER ||
		       r->kind == W_BAR ||
		       (r->kind == W_CHOICE && r->nopts > 1);
	if (!r || (r->flags & WF_DISABLED) || r->kind == W_SLIDER ||
	    r->kind == W_BAR ||
	    (r->kind == W_INFO && !(r->flags & WF_ACTION)))
		a = 0;
	else if (r->kind == W_TOGGLE)
		labels[2] = N_("TOGGLE");
	else if (r->kind == W_RADIO || r->kind == W_CARDS ||
		 r->kind == W_CHOICE)
		labels[2] = N_("CHANGE");
	else if (r->kind == W_ENTRY || r->kind == W_STRIP ||
		 (r->flags & WF_CHEVRON))
		labels[2] = N_("OPEN");
	/* a strip of things (About's cards): the D-pad moves along it */
	if (r && r->kind == W_STRIP) {
		dpad = 1;
		labels[0] = N_("MOVE");
	}
	draw_hints(letters + !dpad, labels + !dpad, 1 + dpad + a);
}

/* a page's own content and its breadcrumb, no hints */
static void draw_body(struct page *p)
{
	if (p->def->draw)
		p->def->draw(p);
	else
		wl_draw(&p->wl);
	if (depth > 1)
		draw_breadcrumb();
}

static void draw_page(struct page *p)
{
	const char *const *l, *const *n;

	if (p->def->flags & PF_DIALOG) {
		/* a dialog stands over the page below, which its scrim
		 * dims (dialog.h); the dialog has no breadcrumb of its
		 * own, and the hints are the dialog's */
		struct page *below = p > stack ? p - 1 : NULL;

		if (below) {
			depth--;
			draw_body(below);
			depth++;
		}
		p->def->draw(p);
	} else {
		draw_body(p);
	}
	if (p->def->hints) {
		int k = p->def->hints(p, &l, &n);

		if (k > 0)
			draw_hints(l, n, k);
	} else {
		draw_list_hints(p);
	}
}

void nav_draw_page(void)
{
	static const char *const bl[] = { "B" }, *const bn[] = { N_("BACK") };

	if (tab == TAB_APPS) {
		if (!apps_draw()) {
			gfx_text_center(320, 238, 20, C_INK, T("No apps yet"));
			draw_hints(bl, bn, 1);
		}
	} else if (tab == TAB_SETTINGS && depth > 0) {
		draw_page(top_page());
	}
}

uint16_t nav_bg(void)
{
	const struct page *p = top_page();

	if (tab == TAB_SETTINGS && p && p->def->bg)
		return p->def->bg();
	return C_BG;
}

/* the page that is up, as a picture under the header: its background,
 * then the page (without the toast, see grab_shown()) */
static void render_shown(void)
{
	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, SL_Y0, 640, 480 - SL_Y0, nav_bg());
	nav_draw_page();
}

/* ------------------------------------------------------------- moves */

/* Start the move whose pictures are taken. tab and the stack already
 * describe the destination. */
static void start_move(int axis, int dir)
{
	tr.axis = axis;
	tr.dir = dir;
	tr.to_tab = tab;
	state = ST_SLIDE;
	trans_t = 0;
	float_a = 0;
	ui_seq++;
}

/* the move is over: the destination is the page that is up now */
/* the game nav_open_game_start() asked for: the Games page is up */
static void start_pending(void)
{
	if (start_after && tab == TAB_GAMES && state == ST_GAME) {
		start_after = 0;
		start_game();
	}
	start_after = 0;
}

static void end_move(void)
{
	slide_end();
	state = tr.to_tab == TAB_GAMES ? games_state : ST_PAGE;
	trans_t = 0;
	force_next_full = 1;
	ui_seq++;
	start_pending();
}

/* The destination's picture: the Games page is drawn whole, the others
 * are flat and drawn the way they are on screen. Neither has the toast or
 * the letter badge: the toast is drawn over the moving pages by the slide
 * frame itself, and the badge belongs to the page at rest. */
static void grab_shown(int which)
{
	if (tab == TAB_GAMES)
		frame_render_games(games_state, 0);
	else
		render_shown();
	/* the page that goes shows the press that sent it away */
	if (which == SLIDE_OUT)
		ripple_pressed();
	slide_grab(which);
}

/* dir is the step in the tabs' order: +1 to the next tab (R1, also from
 * Settings round to Games; L1 right to left), -1 back (L1, and B to
 * Games). On the screen the next tab comes in from the right, or from the
 * left when the tabs are laid out right to left (rtl_dir()) */
static void switch_tab(int to, int dir)
{
	int from = tab;

	/* step over a tab the mode hides: child mode takes Settings
	 * away, and its Apps tab goes when no app the card has is
	 * visible (outside child mode an empty Apps tab stays, with its
	 * "No apps yet"). Games is always there, so the stepping ends */
	while ((to == TAB_SETTINGS && !sec_settings_allowed()) ||
	       (to == TAB_APPS && sec_child_on() && !apps_any_visible())) {
		to += dir;
		if (to >= TAB_COUNT)
			to = TAB_GAMES;	/* the wrap the tabs make */
	}
	if (to < 0 || to >= TAB_COUNT || to == from)
		return;
	if (from == TAB_GAMES)
		games_state = state;
	if (to == TAB_GAMES)
		list_resync();	/* another page may have opened a folder */
	if (slide_begin(0)) {
		/* no memory for the pictures (or Reduce motion Max): change
		 * page without the move */
		if (from == TAB_GAMES) {
			scroll = scroll_target;
			gscroll = gscroll_target;
		}
		if (from == TAB_SETTINGS)
			leave_all();
		tab = to;
		if (to == TAB_APPS)
			apps_init();	/* a folder copied onto the card */
		if (to == TAB_SETTINGS) {
			ensure_root();
			page_build(top_page());
		}
		state = to == TAB_GAMES ? games_state : ST_PAGE;
		force_next_full = 1;
		ui_seq++;
		start_pending();
		return;
	}
	if (from == TAB_GAMES) {
		/* the page as it is on screen, floating included, but without
		 * the toast and the badge; then the carousels rest where they
		 * were going, so the page comes back still */
		frame_render_games(games_state, 1);
		slide_grab(SLIDE_OUT);
		scroll = scroll_target;
		gscroll = gscroll_target;
	} else {
		grab_shown(SLIDE_OUT);
	}
	/* the pages left behind may give back what they hold */
	if (from == TAB_SETTINGS)
		leave_all();
	tab = to;
	if (to == TAB_APPS)
		apps_init();	/* a folder copied onto the card */
	if (to == TAB_SETTINGS) {
		ensure_root();
		page_build(top_page());
	}
	grab_shown(SLIDE_IN);
	start_move(0, rtl_dir(dir > 0));
}

/* Child mode has just gone on (secpage.c): the moment the console is
 * handed over (the review's B1). Settings closes at once - every page on
 * its stack is told it goes, a move under way ends - and Home is up, with
 * no Settings tab to go back to. No slide: nothing of the parent's pages
 * is left on the screen. secpage.c has made the lists again (custpage's
 * hidden_changed()) before this; Home starts on them. */
void nav_child_mode_entered(void)
{
	/* a first-start grant prompt the parent left unanswered (it is
	 * hosted by the Apps tab) must not be handed to the child: its
	 * switches write the grants at once */
	appperm_modal_close();
	apps_panel_close();
	if (state == ST_SLIDE)
		slide_end();
	leave_all();
	depth = 0;
	tab = TAB_GAMES;
	games_state = ST_HOME;
	start_after = 0;
	state = ST_HOME;
	trans_t = 0;
	float_a = 0;
	anim = 0;
	ripple_cancel();
	force_next_full = 1;
	ui_seq++;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: child mode on: Settings closed, Home\n");
#endif
}

struct page *nav_push(const struct page_def *def, const char *title)
{
	struct page *np;
	int moving;

	/* a page that closed this very moment (a PIN wheel's done() opening
	 * the question that comes next, Security's): its move is cut short
	 * and the new page opens over the one below */
	if (state == ST_SLIDE && tr.axis && tab == TAB_SETTINGS)
		end_move();
	if (state != ST_PAGE || tab != TAB_SETTINGS || depth < 1 ||
	    depth >= NAV_DEPTH)
		return NULL;
	/* a dialog opens in place (its own fade and scale), no slide */
	moving = !(def->flags & PF_DIALOG) && slide_begin(1) == 0;
	if (moving)
		grab_shown(SLIDE_OUT);
	np = &stack[depth];
	page_init(np, def, title, VIEW_SUB);
	depth++;
	if (!moving) {
		force_next_full = 1;
		ui_seq++;
		return np;
	}
	grab_shown(SLIDE_IN);
	start_move(1, 1);
	return np;
}

void nav_pop(void)
{
	int moving;

	if (state != ST_PAGE || tab != TAB_SETTINGS || depth < 2)
		return;
	moving = !(stack[depth - 1].def->flags & PF_DIALOG) &&
		 slide_begin(1) == 0;
	if (moving)
		grab_shown(SLIDE_OUT);
	depth--;
	if (stack[depth].def->leave)
		stack[depth].def->leave(&stack[depth]);
	page_build(top_page());	/* what the page above changed shows */
	if (!moving) {
		force_next_full = 1;
		ui_seq++;
		return;
	}
	grab_shown(SLIDE_IN);
	start_move(1, -1);
}

void nav_refresh(void)
{
	struct page *p = top_page();

	if (p && state == ST_PAGE) {
		rebuild(p);
		ui_seq++;
	}
}

void nav_slide_frame(void)
{
	float t = (float)(trans_t / SLIDE_TIME), pos;
	/* +1; -1 right to left, where a page opens from the left */
	int s = rtl_dir(1);

	if (t > 1.0f)
		t = 1.0f;
	if (!tr.axis) {
		/* the tabs: both pages move together, FastOutSlowIn */
		slide_full(tr.dir, ease_fosi(t));
	} else if (tr.dir > 0) {
		/* a page opens (Android 5 to 11): the new one comes in from
		 * the right over the old one, fading in (LinearOutSlowIn,
		 * it enters); the old one moves aside a little, left
		 * (FastOutSlowIn, it moves on the screen) */
		pos = ease_losi(t);
		slide_layers(SLIDE_OUT,
			     -s * (int)(UNDER_SHIFT * ease_fosi(t) + 0.5f),
			     SLIDE_IN, s * (int)(OVER_SHIFT * (1.0f - pos) + 0.5f),
			     ease_losi(clamp01(t / 0.6f)));
	} else {
		/* a page closes: it goes out to the right, fading
		 * (FastOutLinearIn, it leaves); the one below comes back
		 * from the left */
		pos = ease_foli(t);
		slide_layers(SLIDE_IN,
			     -s * (int)(UNDER_SHIFT * (1.0f - ease_fosi(t)) + 0.5f),
			     SLIDE_OUT, s * (int)(OVER_SHIFT * pos + 0.5f),
			     1.0f - pos);
	}
	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, 0, 640, SL_Y0, nav_bg());
	draw_header();
	draw_toast_if_up();
	overlay_draw_if_up();
	if (t >= 1.0f)
		end_move();
}

void nav_open_game(int sys, int game)
{
	int n = 0;

	if (state != ST_PAGE || tab != TAB_SETTINGS || !games_get(sys))
		return;
	/* the Game page of that system, resting, the game in the middle:
	 * what open_system() and a Search result set, without the
	 * transition (the tabs' slide is the move) */
	cur_sys = sys;
	cur_games = games_list(sys, &n);
	cur_ngames = n;
	games_label_forget(sys);
	sel_game = game < 0 ? 0 : game >= n ? n - 1 : game;
	if (sel_game < 0)
		sel_game = 0;
	gscroll = gscroll_target = (float)sel_game;
	sel_sys = sys;
	scroll = scroll_target = (float)sys;
	letter_badge = 0;
	games_state = ST_GAME;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: open game %s / %s\n", games_get(sys)->folder,
		n > 0 ? cur_games[sel_game].name : "-");
#endif
	switch_tab(TAB_GAMES, 1);
}

/* From the Apps tab: the Settings tab comes in on Settings > Apps > the
 * app with this id, its app page up and the Apps list below it. Only the
 * Apps tab and only while Settings is there (child mode takes it away). */
void nav_open_app_info(const char *id)
{
	const char *name;

	if (state != ST_PAGE || tab != TAB_APPS || !sec_settings_allowed())
		return;
	name = appspage_select(id);
	if (!name)
		return;
	/* the old Settings pages let go what they hold, then the stack is
	 * the three pages the move lands on: root, list, the app page (the
	 * same titles and view tops nav_push() gives them) */
	leave_all();
	depth = 0;
	ensure_root();
	page_init(&stack[1], &pd_apps, NULL, VIEW_SUB);
	depth = 2;
	page_init(&stack[2], &pd_app, name, VIEW_SUB);
	depth = 3;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: open app info %s\n", id);
#endif
	/* the tabs' slide is the move; Settings is the next tab, dir +1 */
	switch_tab(TAB_SETTINGS, 1);
}

/* From a Settings page: bring the Apps tab up, where the first-start
 * grant prompt is hosted (Settings has no way to draw it). Only from the
 * Settings tab, once it is at rest. */
void nav_show_apps_tab(void)
{
	if (state != ST_PAGE || tab != TAB_SETTINGS)
		return;
	/* Apps is the tab before Settings: dir -1 */
	switch_tab(TAB_APPS, -1);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: nav show apps tab: tab=%d\n", tab);
#endif
}

void nav_open_game_start(int sys, int game)
{
	start_after = 1;
	nav_open_game(sys, game);
	if (tab != TAB_GAMES)
		start_after = 0;	/* it did not go */
}

void nav_games_state(int st)
{
	games_state = st;
}

int nav_games_state_get(void)
{
	return games_state;
}

/* ----------------------------------------------------------- buttons */


/* the page's buttons: its own first, then the list's */
static int page_key(struct page *p, int k)
{
	int ev;

	if (p->def->key && p->def->key(p, k)) {
		ui_seq++;
		return 1;
	}
	if (p->def->draw)
		return 0;
	ev = wl_key(&p->wl, k);
	if (ev == WL_NONE)
		return 0;
	if (ev == WL_MOVED) {
		ui_seq++;
		return 1;
	}
	/* a switch, a choice or a slider changed: its own sound (main.c's
	 * loop would take it for an opening); a page's preview that follows
	 * replaces it (sfx_preview()) */
	if (ev == WL_CHANGED)
		sfx_play(SFX_TOGGLE);
	/* A on a row: the press shows on it, where it is now (a change
	 * with Left/Right is no press) */
	if (k == K_A) {
		int x, y, w, h, c0, c1;

		if (wl_focus_box(&p->wl, &x, &y, &w, &h, &c0, &c1))
			ripple_press(x, y, w, h, 0, C_INK, c0, c1);
	}
	if (p->def->act)
		p->def->act(p, ev, p->wl.ev_id);
	/* the page may have opened or closed a page: rebuild only if it is
	 * still the one that is up */
	if (state == ST_PAGE && tab == TAB_SETTINGS && p == top_page())
		rebuild(p);
	ui_seq++;
	return 1;
}

int nav_key(int k)
{
	struct page *p;

	if (state == ST_SLIDE)
		return 1;		/* the move is not interrupted */
	if (state == ST_HOME || state == ST_GAME) {
		if (k != K_L1 && k != K_R1)
			return 0;	/* Games is Games's own */
		/* the shoulder toward the next tab on the screen (R1; L1
		 * right to left) opens Apps, the other one Settings, round
		 * the other way */
		if (rtl_dir(k == K_R1) > 0)
			switch_tab(TAB_APPS, 1);
		else
			switch_tab(TAB_SETTINGS, -1);
		return 1;
	}
	if (state != ST_PAGE)
		return 0;

	p = tab == TAB_SETTINGS ? top_page() : NULL;
	/* an app's options are up: every button is theirs */
	if (!p && apps_modal()) {
		apps_key(k);
		return 1;
	}
	if ((k == K_L1 || k == K_R1) && p && (p->def->flags & PF_DIALOG))
		return 1;	/* a dialog is modal: no tab behind it */
	if (k == K_L1 || k == K_R1) {
		if (!p || !(p->def->flags & (PF_KEYBOARD | PF_SHOULDERS))) {
			/* a screen direction: the tab on the button's
			 * side, the next one for R1 (L1 right to left) */
			int dir = rtl_dir(k == K_R1);
			int to = tab + dir;

			if (to >= TAB_COUNT)
				to = TAB_GAMES;	/* Settings, on: round to Games */
			switch_tab(to, dir);
			return 1;
		}
	}
	if (!p) {			/* Apps */
		if (!apps_key(k) && k == K_B)
			switch_tab(TAB_GAMES, -1);
		return 1;
	}
	if (page_key(p, k))
		return 1;
	if (k == K_B) {
		if (depth > 1)
			nav_pop();
		else
			switch_tab(TAB_GAMES, -1);
	}
	return 1;
}

int nav_dialog_anim(struct page *p, double dt)
{
	(void)p;
	(void)dt;
	return dialog_animating();
}

void nav_tick(double dt)
{
	struct page *p;
	double mdt = dt * (double)motion_speed();

	anim = 0;
	if (state == ST_PAGE && tab == TAB_APPS) {
		anim = apps_tick(mdt);	/* the grid's scroll */
		if (anim) {
			ui_seq++;
			ripple_cancel();
		}
		return;
	}
	if (state != ST_PAGE || tab != TAB_SETTINGS)
		return;
	p = top_page();
	if (!p)
		return;
	/* the scroll lands at once with Reduce motion Max */
	anim = p->def->anim ? p->def->anim(p, mdt) : wl_tick(&p->wl, mdt);
	if (p->def->tick_ms > 0 && now_ms() >= p->next_tick) {
		/* on the beat, not a little later each time; a long stall
		 * does not make it catch up in a burst */
		p->next_tick += p->def->tick_ms;
		if (p->next_tick <= now_ms())
			p->next_tick = now_ms() + p->def->tick_ms;
		if (!p->def->poll || p->def->poll(p)) {
			rebuild(p);
			ui_seq++;
		}
	}
	if (anim) {
		ui_seq++;
		ripple_cancel();	/* the rows move under it */
	}
}

/* a line added to a reason list (the switcher log only) */
static void why_add(char *buf, size_t n, size_t *len, const char *fmt, ...)
	__attribute__((format(printf, 4, 5)));
static void why_add(char *buf, size_t n, size_t *len, const char *fmt, ...)
{
	va_list ap;
	int w;

	if (*len >= n)
		return;
	va_start(ap, fmt);
	w = vsnprintf(buf + *len, n - *len, fmt, ap);
	va_end(ap);
	if (w > 0) {
		*len += (size_t)w;
		if (*len >= n)
			*len = n - 1;
	}
}

/* What on the screen holds a new USB connection back (usbxfer.h): each
 * reason is added to buf, for the switcher log; the length of them */
size_t usbx_screen_held(char *buf, size_t n)
{
	size_t len = 0;
	int safe = state == ST_HOME || state == ST_GAME || state == ST_PAGE;
	const struct {
		int on;
		const char *why;
	} held_by[] = {
		/* i18n: no */
		{ state == ST_SEARCH, "on-screen keyboard open" },
		/* i18n: no */
		{ repair_open, "repair question open" },
		/* i18n: no */
		{ switcher_is_open(), "Game Switcher open" },
		/* i18n: no */
		{ ginfo_is_open(), "game info open" },
		/* i18n: no */
		{ nav_dialog_open(), "a dialog is open" },
		/* i18n: no */
		{ nav_keyboard_open(), "on-screen keyboard open" },
		/* i18n: no */
		{ syspage_busy(), "Developer options busy" },
		/* i18n: no */
		{ apps_modal(), "an Apps dialog is open" },
	};
	size_t i;

	buf[0] = 0;
	for (i = 0; i < sizeof(held_by) / sizeof(held_by[0]); i++)
		if (held_by[i].on)
			why_add(buf, n, &len, "%s%s", len ? ", " : "",
				held_by[i].why);
	if (!safe && state != ST_SEARCH)
		why_add(buf, n, &len, "%sstate=%d (%s)", len ? ", " : "",
			(int)state, state == ST_LOCK ? "lock" : "transition");
	if (panel)
		why_add(buf, n, &len, "%spanel=%d", len ? ", " : "",
			(int)panel);
	return len;
}

/* A page that holds memory or card data between frames is let go here:
 * before a program starts (launch.h) ... */
void launch_release_pages(void)
{
	storage_release();	/* the Storage pages' scan and shelves */
	egg_release();		/* About's Easter egg */
	batpage_release();	/* the Battery page's picture */
}

/* ... and before a computer gets X7DATA (usbxfer.h) */
void usbx_release_pages(void)
{
	storage_release();
	games_label_free();
	views_release();
}
