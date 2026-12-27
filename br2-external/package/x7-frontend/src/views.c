// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * views - the views of the Games tab's pages, see views.h.
 */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "colors.h"
#include "games.h"
#include "ginfo.h"
#include "i18n.h"
#include "launch.h"
#include "listview.h"
#include "frameclock.h"
#include "ports.h"
#include "scenes.h"
#include "shelfview.h"
#include "sysconf.h"
#include "toast.h"
#include "statusbar.h"
#include "viewcards.h"
#include "views.h"

#define N(a)	((int)(sizeof(a) / sizeof((a)[0])))
#define VIEWS_MAX	4

/* the carousels: scenes.c's builders as they always were */
static const struct view v_carousel = {
	.id = "carousel",
	.name = N_("Carousel"),
	.build = build_home,
	.build_out = build_home_off,
	.build_in = build_home_off2,
	.mock = viewcards_mock_home_carousel,
	.carousel = 1,
};

static const struct view v_cartridges = {
	.id = "cartridges",
	.name = N_("Cartridges"),
	.build = build_game,
	.build_out = build_game_out,
	.build_in = build_game_off,
	.mock = viewcards_mock_game_carts,
	.carousel = 1,
};

/* each page's views, the default first */
static const struct view *const systems_views[] = { &v_carousel,
						    &listview_systems,
						    &shelfview_systems };
static const struct view *const games_views[] = { &v_cartridges,
						  &listview_games,
						  &shelfview_games };

static const struct {
	const char *key;
	const struct view *const *v;
	int n;
} pages[VIEW_NPAGES] = {
	{ SC_SYSTEMS_VIEW, systems_views, N(systems_views) },
	{ SC_GAMES_VIEW, games_views, N(games_views) },
};

int view_count(int page)
{
	return page >= 0 && page < VIEW_NPAGES ? pages[page].n : 0;
}

const struct view *view_nth(int page, int n)
{
	if (page < 0 || page >= VIEW_NPAGES)
		page = VIEW_SYSTEMS;
	if (n < 0 || n >= pages[page].n)
		n = 0;
	return pages[page].v[n];
}

/* The setting is read every time: it is a lookup in memory, and so a
 * settings reset (or a write that failed and put the old value back) is
 * followed at once without anyone telling the views. */
int view_pos(int page)
{
	const char *id;
	int i;

	if (page < 0 || page >= VIEW_NPAGES)
		return 0;
	id = sysconf_get(pages[page].key, NULL);
	if (!id)
		return 0;
	for (i = 0; i < pages[page].n; i++)
		if (!strcmp(pages[page].v[i]->id, id))
			return i;
	return 0;	/* a view this build does not have */
}

const struct view *view_of(int page)
{
	return view_nth(page, view_pos(page));
}

int view_set(int page, int n)
{
	int rc;

	if (page < 0 || page >= VIEW_NPAGES || n < 0 || n >= pages[page].n)
		return -1;
	/* the default is no line at all, as a reset leaves it */
	rc = sysconf_set(pages[page].key, n ? pages[page].v[n]->id : NULL);
	/* the carousel comes back resting on the selection */
	scroll = scroll_target = (float)sel_sys;
	gscroll = gscroll_target = (float)sel_game;
	ui_seq++;
	return rc;
}

const char *const *view_names(int page)
{
	static const char *names[VIEW_NPAGES][VIEWS_MAX];
	int i;

	if (page < 0 || page >= VIEW_NPAGES)
		page = VIEW_SYSTEMS;
	for (i = 0; i < pages[page].n && i < VIEWS_MAX; i++)
		names[page][i] = pages[page].v[i]->name;
	return names[page];
}

/* ---------------------------------------------------- the frame's hooks */

int views_page_up(void)
{
	switch (state) {
	case ST_HOME:
		return VIEW_SYSTEMS;
	case ST_GAME:
		/* the Game info page covers the whole page */
		return ginfo_is_open() ? -1 : VIEW_GAMES;
	case ST_TO_GAME:
		return trans_t >= TO_GAME_END ? VIEW_GAMES : -1;
	case ST_TO_HOME:
		return trans_t >= TO_HOME_END ? VIEW_SYSTEMS : -1;
	case ST_FOLDER_IN:
		return trans_t >= TO_GAME_END ? VIEW_GAMES : -1;
	case ST_FOLDER_OUT:
		return trans_t >= TO_HOME_END ? VIEW_GAMES : -1;
	default:
		return -1;
	}
}

int views_build(struct r3d_item *items, int cap, float t)
{
	const struct view *sv = view_of(VIEW_SYSTEMS);
	const struct view *gv = view_of(VIEW_GAMES);
	int n = 0;

	games_labels_frame();	/* the folder pictures of this frame */
	switch (state) {
	case ST_HOME:
		return sv->build ? sv->build(items, cap) : 0;
	case ST_GAME:
		if (ginfo_is_open())
			return 0;	/* nothing to draw under it */
		return gv->build ? gv->build(items, cap) : 0;
	case ST_TO_GAME:
		if (sv->build_out)
			n = sv->build_out(items, cap, t);
		if (t >= (float)TO_GAME_IN && gv->build_in)
			n += gv->build_in(items + n, cap - n, t);
		return n;
	case ST_TO_HOME:
		if (gv->build_out)
			n = gv->build_out(items, cap, t);
		if (sv->build_in)
			n += sv->build_in(items + n, cap - n, t);
		return n;
	case ST_FOLDER_IN:
	case ST_FOLDER_OUT:
		if (ginfo_is_open())
			return 0;
		/* the carousel moves its cartridges itself (scenes.c's
		 * build_game); the lists draw placed by views_place */
		return gv->build ? gv->build(items, cap) : 0;
	default:
		return 0;
	}
}

/* the page goes or comes in a move between Home and a Game page */
static int moves_out(int page)
{
	const struct view *v = view_of(page);

	return v->build_out || v->draws_moves;
}

static int moves_in(int page)
{
	const struct view *v = view_of(page);

	return v->build_in || v->draws_moves;
}

void views_skip_moves(void)
{
#ifdef X7_HEADLESS
	/* the test build says each frame of a move between Home and a Game
	 * page and how far it is (k 1: the end; Reduce motion Mild and Max
	 * draw no frame before it) */
	if (state == ST_TO_GAME || state == ST_TO_HOME)
		fprintf(stderr, "x7fe: t=%lld ms: views move state=%d k=%.3f\n",
			now_ms(), state, trans_t / (state == ST_TO_GAME ?
					   TO_GAME_END : TO_HOME_END));
#endif
	if (state == ST_TO_GAME) {
		if (!moves_out(VIEW_SYSTEMS) && trans_t < TO_GAME_IN)
			trans_t = TO_GAME_IN;
		if (!moves_in(VIEW_GAMES) && trans_t >= TO_GAME_IN)
			trans_t = TO_GAME_END;
	} else if (state == ST_TO_HOME) {
		if (!moves_out(VIEW_GAMES) && trans_t < TO_HOME_IN)
			trans_t = TO_HOME_IN;
		if (!moves_in(VIEW_SYSTEMS) && trans_t >= TO_HOME_IN)
			trans_t = TO_HOME_END;
	}
}

/* ------------------------------------------------- a list page moving */

struct views_place views_place;

/* how far a list page goes in a move: as far as the carousels' items
 * (200 frame px, 400 on the screen): off the page's area below the
 * header and above the hints */
#define MOVE_LO		VIEWS_MOVE_LO
/* the launch: the rows go left by more than their width, the ledge right
 * by more than its column; the model lifts off the top as the carousel's
 * picked cartridge does (scenes.c's OUT_Y) */
#define LAUNCH_ROWS	420
#define LAUNCH_LEDGE	130
#define LAUNCH_LIFT	200

static float clamp01(float f)
{
	return f < 0 ? 0 : f > 1 ? 1 : f;
}

static float ease_in(float f)
{
	f = clamp01(f);
	return f * f;
}

static float ease_out(float f)
{
	f = clamp01(f);
	return 1 - (1 - f) * (1 - f);
}

/* a page moving down (dy > 0) or up, frame px */
static int place_dy(struct views_place *p, float dy)
{
	int d = (int)lroundf(dy);

	p->rows_dy = 2 * d;
	p->ledge_dy = p->model_dy = d;
	return 1;
}

/* the launch k of the way (0 at rest, 1 gone) */
static int place_launch(struct views_place *p, float k)
{
	p->rows_dx = -(int)lroundf((float)LAUNCH_ROWS * k);
	p->ledge_dx = (int)lroundf((float)LAUNCH_LEDGE * k);
	p->model_dy = -(int)lroundf((float)LAUNCH_LIFT * k);
	p->fade = k;
	return 1;
}

/* A page that draws its own moves (a list), where it is this frame: 1 and
 * *p, or 0 when it is not on the screen. The carousels' timings: Home ->
 * Game, the Home page goes down (ease-in, 0..TO_GAME_IN) and the Game page
 * comes down from above (ease-out, to TO_GAME_END); Game -> Home, the Game
 * page goes up and Home rises from below. The launch: the rows go left,
 * the ledge right and the model lifts off (ease-in, L_TXT); the return
 * brings them back once the console has gone (ease-out, R_CAR). */
static int page_place(int page, struct views_place *p)
{
	float t = (float)trans_t, k;

	memset(p, 0, sizeof(*p));
	if (!view_of(page)->draws_moves)
		return 0;
	switch (state) {
	case ST_TO_GAME:
		if (page == VIEW_SYSTEMS) {
			if (t >= TO_GAME_IN)
				return 0;
			return place_dy(p, MOVE_LO * ease_in(t / TO_GAME_IN));
		}
		if (t < TO_GAME_IN)
			return 0;
		k = ease_out((t - TO_GAME_IN) / (TO_GAME_END - TO_GAME_IN));
		return place_dy(p, -MOVE_LO * (1 - k));
	case ST_TO_HOME:
		if (page == VIEW_GAMES) {
			if (t >= TO_HOME_IN)
				return 0;
			return place_dy(p, -MOVE_LO * ease_in(t / TO_HOME_IN));
		}
		if (t < TO_HOME_IN)
			return 0;
		k = ease_out((t - TO_HOME_IN) / (TO_HOME_END - TO_HOME_IN));
		return place_dy(p, MOVE_LO * (1 - k));
	case ST_FOLDER_IN:
		/* the same moves as Home -> Game, on the one Game page */
		if (page != VIEW_GAMES)
			return 0;
		if (t < TO_GAME_IN)
			return place_dy(p, MOVE_LO * ease_in(t / TO_GAME_IN));
		k = ease_out((t - TO_GAME_IN) / (TO_GAME_END - TO_GAME_IN));
		return place_dy(p, -MOVE_LO * (1 - k));
	case ST_FOLDER_OUT:
		/* and as Game -> Home */
		if (page != VIEW_GAMES)
			return 0;
		if (t < TO_HOME_IN)
			return place_dy(p, -MOVE_LO * ease_in(t / TO_HOME_IN));
		k = ease_out((t - TO_HOME_IN) / (TO_HOME_END - TO_HOME_IN));
		return place_dy(p, MOVE_LO * (1 - k));
	case ST_LAUNCH:
		/* From the Game Switcher the stage lifts that one cartridge
		 * alone (scenes.c build_stage()): the Game page, even a
		 * list's, was not on screen and is not drawn under it */
		if (page != VIEW_GAMES || t >= L_TXT || launch_is_app() ||
		    launch_from_switcher())
			return 0;
		return place_launch(p, ease_in(t / L_TXT));
	case ST_RETURN:
		/* back to the Game Switcher or to Home: the Game page never
		 * comes back (they arrive where it would) */
		if (page != VIEW_GAMES || t < return_car_at() ||
		    !launch_to_page())
			return 0;
		return place_launch(p, 1 - ease_out((t - return_car_at()) /
						    R_CAR));
	default:
		return 0;
	}
}

/* each page that draws its own moves and is on the screen, placed */
static void each_moving(void (*fn)(const struct view *v, void *ctx), void *ctx)
{
	int p;

	for (p = 0; p < VIEW_NPAGES; p++) {
		if (!page_place(p, &views_place))
			continue;
#ifdef X7_HEADLESS
		{
			/* the test build says when a list starts moving in a
			 * move, the launch or the return */
			static int st = -1;
			static unsigned seen;

			if (st != state) {
				st = state;
				seen = 0;
			}
			if (!(seen & 1u << p)) {
				seen |= 1u << p;
				fprintf(stderr, "x7fe: t=%lld ms: list page %d "
					"moves in state %d\n", now_ms(), p,
					state);
			}
		}
#endif
		fn(view_of(p), ctx);
	}
	memset(&views_place, 0, sizeof(views_place));
}

static void lo_moving(const struct view *v, void *ctx)
{
	const int *r = ctx;

	if (v->draw_lo)
		v->draw_lo(r[0], r[1]);
}

void views_draw_lo(int y0, int y1)
{
	int page = views_page_up();
	const struct view *v;

	if (y0 >= y1)
		return;
	if (page < 0) {
		int r[2] = { y0, y1 };

		each_moving(lo_moving, r);
		return;
	}
	v = view_of(page);
	if (v->draw_lo)
		v->draw_lo(y0, y1);
}

static void over_moving(const struct view *v, void *ctx)
{
	if (v->draw)
		v->draw();
}

void views_draw_over(void)
{
	if (views_page_up() < 0)
		each_moving(over_moving, NULL);
}

int views_rows(int *y0, int *y1)
{
	int page = views_page_up();
	const struct view *v;

	/* a list in a move between Home and a Game page: every row, until
	 * the move is over (the frame after its last place clears it) */
	if ((state == ST_TO_GAME || state == ST_TO_HOME) &&
	    (view_of(VIEW_SYSTEMS)->draws_moves ||
	     view_of(VIEW_GAMES)->draws_moves)) {
		*y0 = 0;
		*y1 = 240;
		return 1;
	}
	if ((state == ST_FOLDER_IN || state == ST_FOLDER_OUT) &&
	    view_of(VIEW_GAMES)->draws_moves) {
		*y0 = 0;
		*y1 = 240;
		return 1;
	}
	if (page < 0)
		return 0;
	v = view_of(page);
	return v->rows ? v->rows(y0, y1) : 0;
}

int views_draw(void)
{
	int page = views_page_up();
	const struct view *v;

	if (page < 0)
		return 0;
	v = view_of(page);
	if (!v->draw)
		return 0;
	v->draw();
	return 1;
}

int views_key(int k)
{
	const struct view *v;

	if (state == ST_HOME)
		v = view_of(VIEW_SYSTEMS);
	else if (state == ST_GAME)
		v = view_of(VIEW_GAMES);
	else
		return 0;
	return v->key ? v->key(k) : 0;
}

void views_release(void)
{
	int p, i;

	for (p = 0; p < VIEW_NPAGES; p++)
		for (i = 0; i < pages[p].n; i++)
			if (pages[p].v[i]->release)
				pages[p].v[i]->release();
}

static int animating;

/* "Not supported on this console" speaks of the game A was pressed on: it
 * goes when the selection moves to another one (carousel or list), so it
 * never seems to say it of the next game. The game it came on is the one
 * picked the first frame it is seen. */
static int why_toast(const char *t);

static void unsupported_toast_follow(void)
{
	static int on_sys = -1, on_game = -1;

	if (!toast[0] || !why_toast(toast)) {
		on_sys = -1;
		return;
	}
	if (on_sys < 0) {
		on_sys = cur_sys;
		on_game = sel_game;
	} else if (on_sys != cur_sys || on_game != sel_game) {
		/* its end brought forward, not toast_drop(): the way out it
		 * always takes, so the frame repaints the rows it was in */
		long long end = now_ms() + 120;

		if (toast_until > end)
			toast_until = end;
		on_sys = -1;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: toast ends: the selection moved\n");
#endif
	}
}

int views_tick(double dt)
{
	int page = views_page_up(), r;
	const struct view *v;

	unsupported_toast_follow();
	animating = 0;
	/* a game is about to need the memory (once a list has slid out),
	 * or another tab is up: what the views hold is made again when the
	 * page is back */
	if ((state == ST_LAUNCH && (trans_t >= L_TXT || launch_is_app())) ||
	    state == ST_PAGE) {
		views_release();
		return 0;
	}
	if (page < 0)
		return 0;
	v = view_of(page);
	/* 1: drawn whole; 2: it moves (frames at 60 fps), its rows say
	 * where (views_rows()) */
	r = v->tick ? v->tick(dt) : 0;
	animating = r != 0;
	return r & 1;
}

int views_animating(void)
{
	return animating;
}

int views_games_carousel(void)
{
	return view_of(VIEW_GAMES)->carousel;
}

/* ------------------------------------------------- the letter jumps */

/* the letter a game jumps by: the first character of its display name
 * uppercased, or '#' for anything that is not an ASCII letter. The '#'
 * group comes first: games_cmp() in games.c sorts the names that do not
 * start with an ASCII letter before the A-Z ones, so the groups are
 * contiguous and ordered */
static char game_letter(int i)
{
	unsigned char c = (unsigned char)cur_games[i].name[0];

	/* in a system's list the favourites are one group of their own,
	 * at the top; on the Favorites page they are all favourites, so
	 * the letters count there */
	if (cur_games[i].fav && !games_is_favorites(cur_sys))
		return VIEWS_FAV_LETTER;
	return isalpha(c) ? (char)toupper(c) : '#';
}

void views_letter_jump(int dir)
{
	char cur;
	int i;

	if (cur_ngames <= 0)
		return;
	if (sel_game >= cur_ngames)
		sel_game = cur_ngames - 1;
	cur = game_letter(sel_game);
	if (dir > 0) {
		for (i = sel_game + 1; i < cur_ngames &&
		     game_letter(i) == cur; i++)
			;
		sel_game = i < cur_ngames ? i : cur_ngames - 1;
	} else if (sel_game > 0 && game_letter(sel_game - 1) == cur) {
		for (i = sel_game - 1; i > 0 && game_letter(i - 1) == cur; i--)
			;
		sel_game = i;
	} else if (sel_game > 0) {
		for (i = sel_game - 1; i > 0 &&
		     game_letter(i - 1) == game_letter(i); i--)
			;
		sel_game = i;
	} else {
		sel_game = 0;
	}
	gscroll_target = (float)sel_game;
	/* say which letter the jump landed on */
	letter_badge = game_letter(sel_game);
	badge_until = now_ms() + 700;
}

/* ---------------------------------------- the games no core here runs */

/* The list a game's number is a place in: the folder open in games.c, which
 * is not always the Game page's (the switcher looks a game up in another one
 * of the same system, games_dir_goto()). The page's own only for Favorites:
 * games_list() makes that anew after a change of the marks */
static const struct ggame *list_of(int sys, int *n)
{
	if (sys != cur_sys || !cur_games || !games_is_favorites(sys))
		return games_list(sys, n);
	*n = cur_ngames;
	return cur_games;
}

int views_game_unsupported(int sys, int game)
{
	int n;
	const struct ggame *g = list_of(sys, &n);

	return g && game >= 0 && game < n &&
	       (g[game].meta.flags & GMETA_UNSUPPORTED);
}

int views_game_tint(int sys, int game, uint16_t *tint, uint16_t *ref)
{
	int ms = games_game_sys(sys, game);

	if (ms < 0)
		ms = sys;
	/* greyed: a cartridge that looks like no colour was ever picked for
	 * it, whatever its label or the user's choice says */
	if (views_game_unsupported(sys, game) && colors_shell_ref(ms, ref)) {
		*tint = VIEWS_GREY;
		return 1;
	}
	return colors_game_tint(sys, game, tint, ref);
}

void views_game_look(struct r3d_item *it, int sys, int game)
{
	uint16_t tint, ref;

	if (views_game_unsupported(sys, game)) {
#ifdef R3D_GREY
		/* the whole model and its label in greys: a board without
		 * a shell to recolour (the arcade PCB) greys too */
		it->grey = 1;
		return;
#endif
	}
	if (views_game_tint(sys, game, &tint, &ref)) {
		it->tint = tint;
		it->tint_ref = ref;
	}
}

const char *views_unsupported_text(void)
{
	return T("Not supported on this console");
}

const char *views_game_note(const struct ggame *g)
{
	const char *n = ports_note(g);

	if (n)
		return n;
	return (g->meta.flags & GMETA_UNSUPPORTED) ?
		views_unsupported_text() : NULL;
}

const char *views_game_why(int sys, int game)
{
	int k;
	const struct ggame *g = list_of(sys, &k);
	const char *n = g && game >= 0 && game < k ? views_game_note(&g[game]) :
						     NULL;

	return n ? n : views_unsupported_text();
}

/* a toast that says why a greyed game does not start */
static int why_toast(const char *t)
{
	return !strcmp(t, views_unsupported_text()) ||
	       !strcmp(t, T("Not a port for this console")) ||
	       !strcmp(t, T("Damaged port"));
}
