// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * listview - the list views of the Games tab, see listview.h.
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#ifdef X7_HEADLESS
#include <time.h>
#endif
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "ease.h"
#include "foldermodel.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "gmeta.h"
#include "i18n.h"
#include "input.h"
#include "listkit.h"
#include "listview.h"
#include "frameclock.h"
#include "mirror.h"
#include "motion.h"
#include "movelog.h"
#include "r3d.h"
#include "scenes.h"
#include "shelf.h"
#include "spin.h"
#include "stars.h"
#include "theme.h"
#include "viewcards.h"
#include "views.h"

/* the rows: listkit's 56 px ones with a second line, 40 px with the name
 * alone (struct lk_var: vs, vg below) */
static const struct lk_rows *const LV = &lk_rows56;
#define LIST_Y		LK_Y	/* the rows from here, as tall as six of LV */
#define LIST_X0		10
#define LIST_X1		390
#define TRACK_X		395
/* the shelf's column, in 3D frame pixels, from screen row 74 down */
#define COL_X		202
#define SCENE_Y		37
#define STAR		13	/* the rows' stars, beside the line under the name */
#define SUB_TEXT	15	/* that line ("12 Games", the stars, year, genre;
				   12 was too small on the device) */
#define INFO_STAR	13	/* the shelf front's */
#define FAV_STAR	13	/* the favourite mark beside a game's name */
#define FAV_GAP		5
#define FAV_W		(FAV_STAR + FAV_GAP)
/* The model stands on a ledge built into the right wall: it starts a
 * little right of the list (its end shows there) and runs off the right
 * edge. Its front stops above the hint row (hints.c: 450..470), which sits
 * on the page colour across the whole width: drawn half on the list and
 * half on the ledge, a hint had the edge running through its word. */
#define END_INSET	4	/* 3D frame px: the end 13 screen px right of
				   the list's track */
#define FOOT_Y		221	/* 3D frame row: screen row 442 */
#define TEXT_PAD	8	/* the text's margin right of the end */
#define TEXT_RIGHT	16	/* and left of the screen's edge */
#define NAME_SIZE	20	/* the name on the shelf's front, two lines */
#define NAME_LH		24
/* The ledge's height goes with the model on it: as wide as its share of
 * the column, a tall one (a handheld standing up) only as tall as leaves
 * the text on the front its room. The front's top (screen row) at most:
 * a game's name on two lines and four lines of what is known of it, a
 * system's name and its number of games, above the front's foot (442) */
#define PANEL_MAX_GAMES	282
#define PANEL_MAX_SYS	330
/* a list not shown for this long comes back as it rests: no spin from
 * what it showed before, no glide of its rows */
#define AWAY_MS		200

#define DOT		" \xC2\xB7 "	/* " · " between the fields */

/* ------------------------------------------------------------ the shelf */

/* a shelf with a model posed on it, for one system */
struct slot {
	struct shelf sh;
	struct shelf_mesh pm;	/* the model, posed */
	/* a folder: pm without the papers (drawn when it shows games), and
	 * the accent pm's colours are in */
	struct x7_mesh pm_bare;
	int pm_accent;
	int have;		/* sh is set up for sys in look */
	int model;		/* pm holds the model */
	int sys, look;
	int bare;		/* the shelf's picture is the one without the
				   model's shadow (the launch lifted it off);
				   the one with it is the picture before */
};

struct col {
	int console;		/* the systems' column: consoles */
	struct slot s[2];	/* s[cur] is on the ledge; the other is the
				   next system's while a spin brings it */
	int cur;
	int shown, sys, game;	/* what stands there (its front says it) */
	int key;		/* the slot it stands in (slot_key()) */
	/* the pick, when it last changed, and whether that was a held
	 * button's (soon after the change before) */
	int psys, pgame, fast;
	long long picked_at;
	/* the spin on a new pick (spin.h) */
	struct spin spin;
	/* the ledge moves from the old model's height to the new one's in
	 * the spin's second half: from (frame px, old minus new) and where
	 * it is this frame */
	float ledge_from;
	int ledge_dy;
	long long seen;		/* the last tick */
	int r0, r1;		/* the model's rows last frame (r1 <= r0:
				   none) */
#ifdef X7_HEADLESS
	/* the label last drawn, for the test build's line when it changes */
	const uint16_t *ltex;
	unsigned lgen;
	int lsys, lgame;
#endif
};

static struct col cs = { .console = 1, .psys = -1 };
static struct col cg = { .psys = -1 };

/* Right to left (docs/RTL-PLAN.md D2) the page is the mirror image: the
 * list at the right, the shelf's column at the left with its ledge's end
 * at the column's right. The rows and the text are drawn in the design's
 * coordinates through mirror.h; the shelf is set up mirrored (shelf.c),
 * and the moves views.c gives (views_place, in the design's x) go the
 * other way for the shelf and its model (side_dx()). The models are not
 * flipped. */

/* the shelf's look, as a slot keeps it: the theme and the direction */
static int look_code(void)
{
	return theme_is_dark() | (rtl_on() ? 2 : 0);
}

/* the shelf's column, frame px: right of the list, or left of it */
static int col_x(void)
{
	return rtl_on() ? 0 : COL_X;
}

/* a move of the shelf or its model (frame px, the design's x) on the
 * screen */
static int side_dx(int dx)
{
	return rtl_on() ? -dx : dx;
}

static void slot_free(struct slot *s)
{
	shelf_free(&s->sh);
	shelf_pose_free(&s->pm);
	s->have = s->model = s->bare = 0;
	s->sys = -1;
}

static void col_free(struct col *c)
{
	slot_free(&c->s[0]);
	slot_free(&c->s[1]);
	c->shown = 0;
	spin_stop(&c->spin);
	c->ledge_dy = 0;
	c->r0 = c->r1 = 0;
}

/* A slot is keyed by what stands on its ledge: the system (whose console or
 * medium it is), or FOLDER_KEY, the folder model of a folder entry (its own
 * shelf: it is another shape than the system's medium). */
#define FOLDER_KEY	G_SHOWN_MAX	/* (no shown system's place) */

static int slot_key(const struct col *c, int sys, int game)
{
	int ms;

	if (!c->console && game >= 0 && game < cur_ngames &&
	    cur_games[game].dir && games_folder())
		return FOLDER_KEY;
	/* a favourite wears its own system's cartridge */
	if (!c->console && game >= 0 && game < cur_ngames &&
	    (ms = games_game_sys(sys, game)) >= 0)
		return ms;
	return sys;
}

/* the shelf for system sys's console or media (sys FOLDER_KEY: the folder
 * model), in the theme in use */
static void slot_scene(const struct col *c, struct slot *sl, int sys)
{
	static const float box[8 * 3] = {
		-6, 0, -0.5f, 6, 0, -0.5f, -6, 9, -0.5f, 6, 9, -0.5f,
		-6, 0, 0.5f, 6, 0, 0.5f, -6, 9, 0.5f, 6, 9, 0.5f,
	};
	const struct shelf_look *look;
	struct x7_system *s;
	struct x7_folder *fm;
	const struct x7_mesh *src;
	const struct x7_mesh *m;
	float *pts;
	int dark = look_code();
	long long mt;
#ifdef X7_HEADLESS
	struct timespec t0, t1;

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t0);
#endif

	if (sl->have && sl->sys == sys && sl->look == dark)
		return;
	mt = mv_us();
	sl->model = 0;
	sl->bare = 0;
	shelf_pose_free(&sl->pm);
	/* right to left the ledge is built into the left wall, its end at
	 * the column's right (D2): mirrored geometry, the model as it is */
	look = shelf_look_end_side(C_BG, END_INSET, FOOT_Y, rtl_on());
	fm = sys == FOLDER_KEY ? scenes_folder() : NULL;
	s = sys >= 0 && sys != FOLDER_KEY ? games_model(sys) : NULL;
	src = fm ? &fm->mesh : s ? (c->console ? &s->console : &s->media) :
	      NULL;
	/* a console stands as it is, turned like the Home carousel's; a
	 * cartridge, a disc or a folder leans back a little, as on
	 * Storage > Games */
	if (src && !shelf_pose(&sl->pm, src, c->console ? 0.0f : 9.0f,
			       c->console ? -30.0f : -24.0f)) {
		if (fm) {
			sl->pm_bare = sl->pm.m;
			sl->pm_bare.ntris = fm->nbare;
			sl->pm_accent = fm->color_key;
		}
		pts = shelf_points(&sl->pm);
		if (pts && shelf_setup_room(&sl->sh, pts, sl->pm.m.nverts,
					    c->console ? 20.0f : 16.0f,
					    c->console ? 0.70f : 0.62f, col_x(),
					    SCENE_Y, 320 - COL_X, look,
					    c->console ? PANEL_MAX_SYS :
					    PANEL_MAX_GAMES) >= 0) {
			m = &sl->pm.m;
			sl->model = shelf_build(&sl->sh, &m, 1, NULL, NULL,
						0) == 0;
		}
		shelf_points_free(pts);
	}
	if (!sl->model) {
		/* no model for it: the shelf alone */
		shelf_pose_free(&sl->pm);
		shelf_setup(&sl->sh, box, 8, 16, 0.62f, col_x(), SCENE_Y,
			    320 - COL_X, 0, 0, look);
		shelf_build(&sl->sh, NULL, 0, NULL, NULL, 0);
	}
	sl->have = 1;
	sl->sys = sys;
	sl->look = dark;
	mv_build(mt);
#ifdef X7_HEADLESS
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t1);
	fprintf(stderr, "x7fe: t=%lld ms: listview shelf %s sys=%d model=%d "
		"panel=%d %ld us\n", now_ms(), c->console ? "console" : "media",
		sys, sl->model, sl->sh.panel_top,
		(long)((t1.tv_sec - t0.tv_sec) * 1000000L +
		       (t1.tv_nsec - t0.tv_nsec) / 1000));
#endif
}

/* the slot for sys in the theme and the direction in use is ready */
static int slot_ready(const struct slot *sl, int sys)
{
	return sl->have && sl->sys == sys && sl->look == look_code();
}

/* what stands on the ledge becomes sys / game: its system's shelf (the
 * other slot when it is another system's, made now unless it is ready),
 * the ledge's move from the old height, its label read from the card */
static void col_swap(struct col *c, int sys, int game)
{
	struct slot *now = &c->s[c->cur], *nx = &c->s[!c->cur];
	int top = now->have ? now->sh.panel_top : 0;
	int key = slot_key(c, sys, game);

	if (!slot_ready(now, key)) {
		if (!slot_ready(nx, key))
			slot_scene(c, nx, key);
		c->cur = !c->cur;
		now = nx;
	}
	c->key = key;
	/* the front's top, screen rows; the ledge moves in frame rows */
	c->ledge_from = top && now->have ?
		(float)(top - now->sh.panel_top) / 2.0f : 0.0f;
	c->shown = 1;
	c->sys = sys;
	c->game = game;
	if (!c->console && game >= 0 && game < cur_ngames &&
	    key != FOLDER_KEY && games_label_state(sys, game) == 0)
		games_label_load(sys, game);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: t=%lld ms: listview swap %s sys=%d game=%d "
		"ledge=%.1f\n", now_ms(), c->console ? "console" : "media", sys,
		game, (double)c->ledge_from);
#endif
}

/* what stands there is the pick at once, at its own height */
static void col_snap(struct col *c, int sys, int game)
{
	col_swap(c, sys, game);
	spin_stop(&c->spin);
	c->ledge_from = 0;
	c->ledge_dy = 0;
	slot_free(&c->s[!c->cur]);
}

/* where the pick is: sys / game */
static int col_pick(struct col *c, int sys, int game, long long now)
{
	if (sys == c->psys && game == c->pgame)
		return 0;
	c->fast = c->psys >= 0 && now - c->picked_at < SPIN_FAST_MS;
	c->picked_at = now;
	c->psys = sys;
	c->pgame = game;
	return 1;
}

/* A frame's time: the spin and the ledge's height. 2: it moves (frames
 * at 60 fps), 1 with it: the page is drawn whole (what the front says
 * or where it is changed). */
static int col_tick(struct col *c, int sys, int game, double dt)
{
	long long now = now_ms();
	int away = now - c->seen > AWAY_MS, rested, r = 0, dy;
	float k;

	c->seen = now;
	col_pick(c, sys, game, now);
	rested = !c->fast || now - c->picked_at >= SPIN_REST_MS;
	/* back after a while, or the theme changed: as it rests */
	if (!c->shown || away || !slot_ready(&c->s[c->cur], c->key)) {
		col_snap(c, sys, game);
		return 1;
	}
	if (motion_level() != MOTION_OFF) {
		/* Mild and Max: no spin (nor the ledge's move with it): the
		 * new one at once, once a held button rests. It still floats
		 * at Mild (col_item(): float_item()) */
		if ((sys != c->sys || game != c->game) && rested) {
			col_snap(c, sys, game);
			return 1;
		}
		if (c->spin.on) {
			/* Reduce motion switched on while it turned: stop it
			 * where it is, on the front, and settle the ledge */
			spin_stop(&c->spin);
			c->ledge_from = 0;
			c->ledge_dy = 0;
			slot_free(&c->s[!c->cur]);
			return 1;
		}
		if (c->s[!c->cur].have)
			slot_free(&c->s[!c->cur]);
		return 0;
	}
	if (!c->spin.on) {
		if (sys == c->sys && game == c->game) {
			if (c->s[!c->cur].have)
				slot_free(&c->s[!c->cur]);
			/* a label not read yet (the pick came back here
			 * while a held button ran) */
			if (c->key == FOLDER_KEY) {
				/* a folder's pictures, one a tick */
				struct gpreview pv;

				games_folder_preview(sys, game, &pv);
				return pv.more;
			}
			if (!c->console && game < cur_ngames &&
			    games_label_state(sys, game) == 0) {
				games_label_load(sys, game);
				return 1;
			}
			return 0;
		}
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: t=%lld ms: listview spin %s\n", now_ms(),
			c->console ? "console" : "media");
#endif
		spin_start(&c->spin,
			   c->console ? sys - c->sys : game - c->game);
		/* a single press: the next console's shelf now, in the
		 * frame that draws the moved pick anyway, not at the turn */
		if (c->console && sys != c->sys && !c->fast &&
		    !slot_ready(&c->s[!c->cur], sys))
			slot_scene(c, &c->s[!c->cur], sys);
	} else if (!c->console && !c->spin.swapped && rested &&
		   slot_key(c, sys, game) != FOLDER_KEY &&
		   games_label_state(sys, game) == 0) {
		/* the new pick's label now, in a frame after the press's:
		 * the swap's frame draws the page whole and need not wait
		 * for the card too */
		games_label_load(sys, game);
	}
	r = spin_step(&c->spin, dt, rested);
	if (r & SPIN_SWAP)
		col_swap(c, sys, game);
	if (c->spin.swapped) {
		k = c->spin.p >= 1.0f ? 1.0f :
		    ease_fosi((c->spin.p - 0.5f) / 0.5f);
		dy = (int)lroundf(c->ledge_from * (1.0f - k));
		if (dy != c->ledge_dy)
			r |= 1;		/* the front and its text moved */
		c->ledge_dy = dy;
		if (!c->spin.on) {
			/* at the front: its rows are drawn once more (col_rows
			 * keeps last frame's), nothing else changed */
			c->ledge_from = 0;
			c->ledge_dy = 0;
			slot_free(&c->s[!c->cur]);
		}
	}
	return r;
}

/* the model as it stands this frame (where views.c places the page, the
 * spin, the floating): 0 when there is none */
static int col_item(struct col *c, struct r3d_item *it)
{
	struct slot *sl = &c->s[c->cur];
	struct r3d_item f;
	float angle = views_place.model_dy || views_place.model_dx ? 0.0f :
		      spin_angle(&c->spin);

	if (!c->shown || !sl->have || !sl->model)
		return 0;
	shelf_item(&sl->sh, it, &sl->pm.m);
	it->x += (float)side_dx(views_place.model_dx);
	it->y += (float)(c->ledge_dy + views_place.model_dy);
	/* the carousel's floating over the spin (it only floats where the
	 * carousel would: the page at rest, the launch's lift-off) */
	f = *it;
	float_item(&f);
	it->tilt[0] = f.tilt[0];
	it->tilt[1] = angle + f.tilt[1];
	it->tilt[2] = f.tilt[2];
	it->y = f.y;
	if (!c->console) {
		int g = c->game;

		if (c->key == FOLDER_KEY) {
			/* the folder, in the accent's colours, with its first
			 * three games in its pocket (their media, the box art
			 * on their labels), posed as the folder is */
			const struct x7_folder *fm = scenes_folder();

			if (fm && sl->pm_accent != fm->color_key) {
				int i;

				for (i = 0; i < sl->pm.m.ntris; i++)
					sl->pm.t[i].color = fm->mesh.t[i].color;
				sl->pm_accent = fm->color_key;
			}
			it->mesh = scenes_folder_subs(it, c->sys, g,
						      &sl->pm.pose, 3) ?
				   &sl->pm_bare : &sl->pm.m;
			return 1;
		}
		if (g >= 0 && g < cur_ngames) {
			it->tex = games_label(c->sys, g, &it->tw, &it->th);
			views_game_look(it, c->sys, g);
		}
		if (!it->tex)
			it->tex = r3d_default_label(&it->tw, &it->th);
	}
	return 1;
}

/* a page drawn off its place shows its pick as it rests */
static void col_placed(struct col *c, int sys, int game)
{
	if (!c->shown || c->sys != sys || c->game != game || c->spin.on ||
	    !slot_ready(&c->s[c->cur], slot_key(c, sys, game)))
		col_snap(c, sys, game);
	if (c->s[!c->cur].have)
		slot_free(&c->s[!c->cur]);
	c->seen = now_ms();
}

static int placed(void)
{
	return views_place.rows_dx || views_place.rows_dy ||
	       views_place.ledge_dx || views_place.ledge_dy ||
	       views_place.model_dx || views_place.model_dy;
}

/* the column into gfx_lo, rows y0..y1: the shelf's picture where the
 * ledge is this frame, the model over it */
static void col_draw_lo(struct col *c, int sys, int game, int y0, int y1)
{
	struct slot *sl;
	struct r3d_item it;
	int n, top, y;

	if (placed() || !c->shown)
		col_placed(c, sys, game);
	sl = &c->s[c->cur];
	if (!sl->have)
		return;
	/* the launch lifts the model off the ledge: its shadow fades as it
	 * goes (the ledge's picture without it, worked out once: only the
	 * rows the shadow reached), and comes back with it on the return */
	if (views_place.fade > 0 && sl->model && !sl->bare) {
		if (!shelf_build(&sl->sh, NULL, 0, NULL, NULL, 0))
			sl->bare = 1;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: t=%lld ms: listview shadow fades "
			"bare=%d\n", now_ms(), sl->bare);
#endif
	} else if (views_place.fade <= 0 && sl->bare) {
		sl->sh.cur = !sl->sh.cur;	/* the one with the shadow */
		sl->bare = 0;
	}
	n = col_item(c, &it);
#ifdef X7_HEADLESS
	/* the test build says which label the model is drawn with, when it
	 * changes (a pick, a label read, another game in the same place) */
	if (n && !c->console &&
	    (it.tex != c->ltex || games_label_gen != c->lgen ||
	     c->sys != c->lsys || c->game != c->lgame)) {
		c->ltex = it.tex;
		c->lgen = games_label_gen;
		c->lsys = c->sys;
		c->lgame = c->game;
		fprintf(stderr, "x7fe: t=%lld ms: listview label media sys=%d "
			"game=%d label=%d\n", now_ms(), c->sys, c->game,
			it.tex != r3d_default_label(NULL, NULL));
	}
#endif
	/* the ledge stays under the header, and so does the model, but for
	 * the launch, which lifts it off the top as the carousel does (the
	 * rows above the ledge's picture: their depth is cleared here) */
	top = y0 > SCENE_Y ? y0 : SCENE_Y;
	for (y = y0; views_place.ledge_dx && y < top && y < y1; y++)
		memset(&gfx_zb[y][0], 0, 320 * sizeof(float));
	shelf_draw_lo_at(&sl->sh, &it, n, side_dx(views_place.ledge_dx),
			 c->ledge_dy + views_place.ledge_dy,
			 views_place.ledge_dy, top, y1,
			 views_place.ledge_dx ? y0 : top,
			 y1 < FOOT_Y ? y1 : FOOT_Y,
			 sl->bare ? views_place.fade : 1.0f);
}

/* the rows the model takes this frame and took the last: drawn again
 * while it floats or spins, nothing else of the page */
static int col_rows(struct col *c, int *y0, int *y1)
{
	struct r3d_item it;
	int r0 = 240, r1 = 0, moving = c->spin.on || float_on();

	if (moving && col_item(c, &it)) {
		r3d_bbox(&it);
		r0 = it.bbox[1] - 1;
		r1 = it.bbox[3] + 1;
		r0 = r0 < 0 ? 0 : r0;
		r1 = r1 > FOOT_Y ? FOOT_Y : r1;
	}
	*y0 = r0;
	*y1 = r1;
	if (c->r1 > c->r0) {
		*y0 = c->r0 < *y0 ? c->r0 : *y0;
		*y1 = c->r1 > *y1 ? c->r1 : *y1;
	}
	c->r0 = r0;
	c->r1 = r1;
	return *y1 > *y0;
}

/* ------------------------------------------------------------ the rows */

/* A game's row has a second line when the list knows something of it
 * (stars, a year, a genre) or it does not start ("Not supported"): 56 px;
 * a name alone is a 40 px row. Every system's row says its number of
 * games: all tall. */
static int game_tall(int i)
{
	const struct gmeta *m = &cur_games[i].meta;

	/* a folder says how many games are in it; Favorites says the
	 * game's console */
	if (cur_games[i].dir || games_is_favorites(cur_sys))
		return 1;
	/* (a port's note: "Needs game files", why it does not start) */
	return views_game_note(&cur_games[i]) || m->rating >= 0 || m->year ||
	       m->genre[0];
}

static struct lk_var vs = { .g = &lk_rows56, .s = &lk_rows56_short };
static struct lk_var vg = { .g = &lk_rows56, .s = &lk_rows56_short,
			    .tall = game_tall };

struct rows {
	struct lk_var *v;
	const char *what;	/* the test build's word for it */
	float pos;		/* the first pixel on screen, gliding */
	int off;		/* where it heads: a row's top */
	struct glide g;
	long long seen;		/* when it was last drawn or ticked */
	int moving;		/* the rows glide: their band is dirty */
#ifdef X7_HEADLESS
	int lsel, loff, ln;	/* the resting place last said */
#endif
};

static struct rows rs = { .v = &vs, .what = "sys" };
static struct rows rg = { .v = &vg, .what = "games" };

/* the list's rows as they are now: the tops worked out again only when
 * the list changed (another system, a scan, the hide filter, a delete, a
 * rename: games_lists_gen) */
static struct lk_var *rows_sync(struct rows *r, int n)
{
	if (r == &rg)
		lk_var_sync(r->v, n, games_lists_gen ^ (unsigned)cur_sys << 20,
			    cur_games);
	else
		lk_var_sync(r->v, n, 0, NULL);
	return r->v;
}

/* where the rows are this frame; 1 while they glide */
static int rows_step(struct rows *r, int sel, int n, double dt)
{
	long long now = now_ms();
	int away = now - r->seen > AWAY_MS;
	struct lk_var *v = rows_sync(r, n);

	r->seen = now;
	lk_var_follow(v, &r->off, sel);
#ifdef X7_HEADLESS
	/* the test build says where the pick rests: its row's place on the
	 * screen and its height (the pictures are checked against it) */
	if (n > 0 && (sel != r->lsel || r->off != r->loff || n != r->ln)) {
		r->lsel = sel;
		r->loff = r->off;
		r->ln = n;
		fprintf(stderr, "x7fe: t=%lld ms: listview rows %s sel=%d "
			"off=%d y=%d h=%d n=%d\n", now_ms(), r->what, sel,
			r->off, LIST_Y + lk_var_top(v, sel) - r->off,
			lk_var_h(v, sel), n);
	}
#endif
	if (away || motion_level() == MOTION_MAX) {
		r->pos = (float)r->off;
		memset(&r->g, 0, sizeof(r->g));
		r->moving = 0;
		return 0;
	}
	r->moving = glide_step(&r->g, &r->pos, (float)r->off,
			       dt * (double)motion_speed(), EASE_SCROLL);
	return r->moving;
}

/* the list rows' band (hi screen rows) in lo rows, added to a dirty box */
static void rows_band(const struct rows *r, int *y0, int *y1)
{
	int a, b;

	if (!r->moving)
		return;
	a = LIST_Y / 2;
	b = (LIST_Y + lk_var_view(r->v) + 1) / 2;
	if (a < *y0)
		*y0 = a;
	if (b > *y1)
		*y1 = b;
}

/* the rows' x this frame (the launch moves them left) */
static int row_x0(void)
{
	return LIST_X0 + views_place.rows_dx;
}

static int row_x1(void)
{
	return LIST_X1 + views_place.rows_dx;
}

/* the rows on screen: row(i, y, picked) for each, clipped to the list
 * within the frame's own clip, off their place as views.c says */
static void rows_draw(struct rows *r, int sel, int n,
		      void (*row)(int i, int y, int picked))
{
	int cx0, cy0, cx1, cy1, y0, y1, i, y, off, dy = views_place.rows_dy;
	int view;
	struct lk_var *v;
	char buf[24];

	if (now_ms() - r->seen > AWAY_MS || placed())
		rows_step(r, sel, n, 0);	/* a picture of the page */
	v = rows_sync(r, n);
	view = lk_var_view(v);
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	y0 = cy0 > LIST_Y ? cy0 : LIST_Y;
	y1 = cy1 < LIST_Y + view ? cy1 : LIST_Y + view;
	if (y0 < y1) {
		/* the rows and their track's side of the page (the left;
		 * the right, mirrored), within the frame's own clip */
		int lx = rtl_x(0, TRACK_X + 6), rx = lx + TRACK_X + 6;

		gfx_set_clip(cx0 > lx ? cx0 : lx, y0, cx1 < rx ? cx1 : rx,	/* rtl: same - lx from rtl_x */
			     y1);
		/* from the row at the list's top (a page moving down shows
		 * rows from above it) to the first below the list */
		off = (int)lroundf(r->pos);
		for (i = n > 0 ? lk_var_at(v, off - dy) : 0; i < n; i++) {
			y = LIST_Y + dy + lk_var_top(v, i) - off;
			if (y >= LIST_Y + view)
				break;
			row(i, y, i == sel);
		}
		/* the track goes with the rows sideways; in a move up or
		 * down the rows alone go (the track would stand still) */
		if (!dy)
			lk_var_track(v, r->pos, TRACK_X + views_place.rows_dx);
		gfx_set_clip(cx0, cy0, cx1, cy1);	/* rtl: same - the clip as it was */
	}
	/* where the pick is, as the carousel says it (the page at rest) */
	if (n > 0 && !placed()) {
		snprintf(buf, sizeof(buf), "%d/%d", sel + 1, n);
		/* at the start side, clear of the hint line, which starts
		 * at the other (hints.c) */
		rtl_text_start(10, HINT_TOP, HINT_TEXT, C_INK, buf);
	}
}

/* where the text goes on the ledge's front (its box, less the margins),
 * in the design's x (the text is drawn through mirror.h), and how far down
 * it is this frame (the ledge's height, a move) */
static int info_x, info_w, info_dy;

/* the front's box: 1 and the clip set to it, 0 when it is off the frame's
 * clip (the caller sets the clip back) */
static int front_box(const struct col *c)
{
	const struct shelf *sh = &c->s[c->cur].sh;
	int cx0, cy0, cx1, cy1, y0, y1;
	/* on the screen: TEXT_PAD from the ledge's end, TEXT_RIGHT from the
	 * screen's edge (mirrored, the end is at the front's right) */
	int bx0 = sh->face_x0 + (rtl_on() ? TEXT_RIGHT : TEXT_PAD);
	int bx1 = sh->face_x1 - (rtl_on() ? TEXT_PAD : TEXT_RIGHT);

	info_w = bx1 - bx0;
	/* back in the design's x, the move as views.c gives it */
	info_x = rtl_x(bx0, info_w) + 2 * views_place.ledge_dx;
	info_dy = 2 * (c->ledge_dy + views_place.ledge_dy);
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	y0 = sh->panel_top + info_dy;
	y0 = y0 > 2 * SCENE_Y ? y0 : 2 * SCENE_Y;
	y0 = y0 > cy0 ? y0 : cy0;
	/* the page covers the front from its foot, which a page moving up
	 * takes along (shelf_draw_lo_at()) */
	y1 = sh->face_y1 + (views_place.ledge_dy < 0 ? 2 * views_place.ledge_dy :
			    0);
	y1 = y1 < cy1 ? y1 : cy1;
	if (y0 >= y1)
		return 0;
	gfx_set_clip(cx0, y0, cx1, y1);	/* rtl: same - the frame's own clip */
	return 1;
}

/* the name on the shelf's front: two lines when it needs them, the
 * second cut to fit; the y under it */
static int front_name(int y, const char *s, int fav)
{
	char buf[160], rest[160];
	const char *next;
	int sw = fav ? FAV_STAR + FAV_GAP - 1 : 0;
	size_t n = gfx_text_line(NAME_SIZE, info_w - sw, s, &next);

	if (n >= sizeof(buf))
		n = sizeof(buf) - 1;
	memcpy(buf, s, n);
	buf[n] = 0;
	if (fav)
		star_draw(rtl_x(info_x, FAV_STAR), y + 4, FAV_STAR,
			  C_ACCENT);
	rtl_text_start(info_x + sw, y, NAME_SIZE, C_INK, buf);
	if (!*next)
		return y + NAME_LH;
	gfx_text_fit(rest, sizeof(rest), NAME_SIZE, info_w, next);
	rtl_text_start(info_x, y + NAME_LH, NAME_SIZE, C_INK, rest);
	return y + 2 * NAME_LH;
}

/* ------------------------------------------------------------- Systems */

/* "12 Games", the way Home's carousel says it */
static void games_count(char *b, size_t n, const struct gsystem *s)
{
	int c = s->ngames;

	snprintf(b, n, i18n_ntr("%d Games", c), c);
}

static void sys_row(int i, int y, int picked)
{
	const struct gsystem *s = games_get(i);
	char buf[160];
	int x0 = row_x0(), x1 = row_x1(), w = x1 - x0 - 2 * LV->inset;

	if (!s)
		return;
	lk_var_back(&vs, i, x0, x1, y, picked);
	gfx_text_fit(buf, sizeof(buf), 16, w, s->name);
	rtl_text_start(x0 + LV->inset, y + LV->name_y, 16,
		       picked ? C_ACCENT : C_INK, buf);
	games_count(buf, sizeof(buf), s);
	rtl_text_start(x0 + LV->inset, y + LV->sub_y, SUB_TEXT,
		       picked ? C_ACCENT : C_INK2, buf);
}

/* the console of the picked system on the shelf (while a held button runs
 * through the list, the one it turned away from until the pick rests) */
static void sys_draw_lo(int y0, int y1)
{
	/* no systems: the empty page has the screen (emptyhome.c) */
	if (games_nshown() <= 0)
		return;
	col_draw_lo(&cs, sel_sys, 0, y0, y1);
}

static void sys_draw(void)
{
	const struct gsystem *s;
	char buf[160], cnt[64];
	int n = games_nshown(), p0, cx0, cy0, cx1, cy1;

	if (n <= 0)
		return;
	rows_draw(&rs, sel_sys, n, sys_row);
	/* the system whose console stands there */
	s = cs.shown && cs.s[cs.cur].have ? games_get(cs.sys) : NULL;
	if (!s)
		return;
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	if (front_box(&cs)) {
		p0 = front_name(cs.s[cs.cur].sh.panel_top + 14 + info_dy,
				s->name, 0);
		games_count(cnt, sizeof(cnt), s);
		gfx_text_fit(buf, sizeof(buf), 15, info_w, cnt);
		rtl_text_start(info_x, p0 + 2, 15, lk_ink_front(), buf);
	}
	gfx_set_clip(cx0, cy0, cx1, cy1);	/* rtl: same - the clip as it was */
}

static int sys_key(int k)
{
	int n = games_nshown(), s = sel_sys;

	switch (k) {
	case K_UP:
		s--;
		break;
	case K_DOWN:
		s++;
		break;
	case K_LEFT:
	case K_RIGHT:
		/* a screen's height of rows; right to left the next page is
		 * Left, the reading side (as L1 is the next tab) */
		s = lk_var_page(rows_sync(&rs, n), s,
				rtl_key(k) == K_RIGHT ? 1 : -1);
		break;
	case K_L2:
		s -= 5;
		break;
	case K_R2:
		s += 5;
		break;
	default:
		return 0;
	}
	if (n <= 0)
		return 1;
	/* a list has ends: no going round as the carousel does */
	if (s >= n)
		s = n - 1;
	if (s < 0)
		s = 0;
	sel_sys = s;
	scroll = scroll_target = (float)s;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: t=%lld ms: listview pick sys=%d\n", now_ms(), s);
#endif
	return 1;
}

static int sys_tick(double dt)
{
	int r = 0;

	if (games_nshown() > 0)
		r = col_tick(&cs, sel_sys, 0, dt);
	if (rows_step(&rs, sel_sys, games_nshown(), dt))
		r |= 2;		/* the rows glide: their band only */
	return r;
}

static int sys_rows(int *y0, int *y1)
{
	int has, o0 = 240, o1 = 0;

	if (games_nshown() <= 0)
		return 0;
	has = col_rows(&cs, y0, y1);
	rows_band(&rs, &o0, &o1);
	if (o1 > o0) {
		if (!has || o0 < *y0)
			*y0 = o0;
		if (!has || o1 > *y1)
			*y1 = o1;
		has = 1;
	}
	return has;
}

static void sys_release(void)
{
	col_free(&cs);
}

const struct view listview_systems = {
	.id = "list",
	.name = N_("List"),
	.draw_lo = sys_draw_lo,
	.draw = sys_draw,
	.key = sys_key,
	.tick = sys_tick,
	.release = sys_release,
	.mock = viewcards_mock_home_list,
	.draws_moves = 1,
	.rows = sys_rows,
};

/* --------------------------------------------------------------- Games */

/* "1992 · Beat'em Up", " · " first when stars come before it */
static void meta_text(char *t, size_t n, const struct gmeta *m, int stars)
{
	size_t k = 0;

	t[0] = 0;
	if (stars && (m->year || m->genre[0]))
		k += (size_t)snprintf(t + k, n - k, "%s", DOT);
	if (m->year && k < n)
		k += (size_t)snprintf(t + k, n - k, "%u", m->year);
	if (m->genre[0] && k < n)
		snprintf(t + k, n - k, "%s%.*s", m->year ? DOT : "",
			 GMETA_GENRE_MAX, m->genre);
}

/* meta_text()'s t fitted to w. Right to left, a line that reads left to
 * right (a Latin genre: its own direction is its first strong letter's)
 * would show the " · " that follows the stars at its far end, away from
 * them: it goes last instead, which is next to the stars */
static void meta_fit(char *buf, size_t n, const char *t, int w)
{
	size_t dl = strlen(DOT);

	if (rtl_on() && !strncmp(t, DOT, dl) && !gfx_text_is_rtl(t + dl)) {
		gfx_text_fit(buf, n - dl, SUB_TEXT,
			     w - gfx_text_width(SUB_TEXT, DOT), t + dl);
		strcat(buf, DOT);
		return;
	}
	gfx_text_fit(buf, n, SUB_TEXT, w, t);
}

static void game_row(int i, int y, int picked)
{
	const struct ggame *g = &cur_games[i];
	const struct gmeta *m = &g->meta;
	uint16_t ink = picked ? C_ACCENT : C_INK;
	char buf[160], t[96];
	int x0 = row_x0(), x = x0 + LV->inset;
	int w = row_x1() - x0 - 2 * LV->inset, sw = 0;
	int fav = g->fav, fx = fav ? FAV_W : 0;

	lk_var_back(&vg, i, x0, row_x1(), y, picked);
	/* Favorites: the name, its star and the console's name under it */
	if (games_is_favorites(cur_sys) && !g->dir) {
		int ms = games_game_sys(cur_sys, i);
		const struct gsystem *sys = ms >= 0 ? games_get(ms) : NULL;

		if (m->flags & GMETA_UNSUPPORTED)
			ink = picked ? C_INK2 : C_INK3;
		gfx_text_fit(buf, sizeof(buf), 16, w - fx, g->name);
		star_draw(rtl_x(x, FAV_STAR), y + LV->name_y + 1, FAV_STAR,
			  C_ACCENT);
		rtl_text_start(x + fx, y + LV->name_y, 16, ink, buf);
		gfx_text_fit(buf, sizeof(buf), SUB_TEXT, w,
			     sys ? sys->name : "");
		rtl_text_start(x, y + LV->sub_y, SUB_TEXT,
			       picked ? C_ACCENT : C_INK2, buf);
		return;
	}
	gfx_text_fit(buf, sizeof(buf), 16, w - fx, g->name);
	/* a folder: its name, and how many games are in it */
	if (g->dir) {
		rtl_text_start(x, y + LV->name_y, 16, ink, buf);
		snprintf(t, sizeof(t), i18n_ntr("%d Games", g->nsub), g->nsub);
		gfx_text_fit(buf, sizeof(buf), SUB_TEXT, w, t);
		rtl_text_start(x, y + LV->sub_y, SUB_TEXT,
			       picked ? C_ACCENT : C_INK2, buf);
		return;
	}
	if (fav && game_tall(i))
		star_draw(rtl_x(x, FAV_STAR), y + LV->name_y + 1, FAV_STAR,
			  C_ACCENT);
	/* a set no core here runs: greyed, and why in place of what is
	 * known of it */
	if (m->flags & GMETA_UNSUPPORTED) {
		ink = picked ? C_INK2 : C_INK3;
		rtl_text_start(x + fx, y + LV->name_y, 16, ink, buf);
		gfx_text_fit(buf, sizeof(buf), SUB_TEXT, w,
			     views_game_note(g));
		rtl_text_start(x, y + LV->sub_y, SUB_TEXT, ink, buf);
		return;
	}
	/* a port without its game files: not greyed (A says what goes
	 * where), the note where what is known of a game goes */
	if (g->port == GPORT_FILES) {
		rtl_text_start(x + fx, y + LV->name_y, 16, ink, buf);
		gfx_text_fit(buf, sizeof(buf), SUB_TEXT, w,
			     views_game_note(g));
		rtl_text_start(x, y + LV->sub_y, SUB_TEXT,
			       picked ? C_ACCENT : C_INK2, buf);
		return;
	}
	meta_text(t, sizeof(t), m, m->rating >= 0);
	/* a game the list knows nothing about: its name in the middle of
	 * its short row (game_tall()) */
	if (m->rating < 0 && !t[0]) {
		if (fav)
			star_draw(rtl_x(x, FAV_STAR),
				  y + lk_var_geom(&vg, i)->mid_y + 1,
				  FAV_STAR, C_ACCENT);
		rtl_text_start(x + fx, y + lk_var_geom(&vg, i)->mid_y, 16,
			       ink, buf);
		return;
	}
	rtl_text_start(x + fx, y + LV->name_y, 16, ink, buf);
	/* the stars at the start (they mirror themselves), what is known
	 * after them */
	if (m->rating >= 0) {
		stars_draw(x, y + LV->star_y, STAR, m->rating, C_ACCENT, C_INK3);
		sw = stars_width(STAR);
	}
	if (t[0]) {
		meta_fit(buf, sizeof(buf), t, w - sw);
		rtl_text_start(x + sw, y + LV->sub_y, SUB_TEXT,
			       picked ? C_ACCENT : C_INK2, buf);
	}
}

/* the picked game's cartridge or disc, with its label and its colour */
static void games_draw_lo(int y0, int y1)
{
	/* the folder emptied (the card was changed): no shelf, only B */
	if (cur_ngames <= 0)
		return;
	col_draw_lo(&cg, cur_sys, sel_game < cur_ngames ? sel_game : 0, y0,
		    y1);
}

/* the game on the ledge's information on its front: what the list knows
 * of it, the unknown left out */
static void games_info(void)
{
	const struct ggame *g;
	const struct gmeta *m;
	char buf[160], v[48];
	uint16_t ink2 = lk_ink_front();
	int y;

	if (!cg.shown || !cg.s[cg.cur].have || cg.sys != cur_sys ||
	    cg.game < 0 || cg.game >= cur_ngames || !front_box(&cg))
		return;
	g = &cur_games[cg.game];
	m = &g->meta;
	y = front_name(cg.s[cg.cur].sh.panel_top + 14 + info_dy, g->name,
		       g->fav) + 8;
	/* a folder: how many games it holds */
	if (g->dir) {
		snprintf(v, sizeof(v), i18n_ntr("%d Games", g->nsub), g->nsub);
		gfx_text_fit(buf, sizeof(buf), 15, info_w, v);
		rtl_text_start(info_x, y, 15, ink2, buf);
		return;
	}
	/* a port's note ("Needs game files", why it does not start): a
	 * label of the page, at the start side when it fits one line */
	if (g->port && views_game_note(g) &&
	    gfx_text_width(15, views_game_note(g)) <= info_w) {
		rtl_text_start(info_x, y, 15, ink2, views_game_note(g));
		return;
	}
	if ((m->flags & GMETA_UNSUPPORTED) || g->port == GPORT_FILES) {
		/* only why it does not start (or a port's "Needs game
		 * files"): the rest would invite A (a paragraph: aligned by
		 * its own direction in the box) */
		gfx_text_para(rtl_x(info_x, info_w), y, 15, 20, info_w, ink2,
			      views_game_note(g));
		return;
	}
	if (m->rating >= 0) {
		rtl_text_start(info_x, y, 15, ink2, T("Rating"));
		stars_draw(info_x + info_w - stars_width(INFO_STAR), y + 2,
			   INFO_STAR, m->rating, C_ACCENT, C_INK3);
		y += 22;
	}
	if (m->year) {
		snprintf(v, sizeof(v), "%u", m->year);
		rtl_text_start(info_x, y, 15, ink2, T("Released"));
		rtl_text_end(info_x + info_w, y, 15, C_INK, v);
		y += 22;
	}
	if (m->genre[0]) {
		int lw = gfx_text_width(15, T("Genre")) + 12;

		rtl_text_start(info_x, y, 15, ink2, T("Genre"));
		gfx_text_fit(buf, sizeof(buf), 15, info_w - lw, m->genre);
		rtl_text_end(info_x + info_w, y, 15, C_INK, buf);
		y += 22;
	}
	if (m->players[0]) {
		rtl_text_start(info_x, y, 15, ink2, T("Players"));
		rtl_text_end(info_x + info_w, y, 15, C_INK, m->players);
	}
}

static void games_draw(void)
{
	int cx0, cy0, cx1, cy1;

	rows_draw(&rg, sel_game, cur_ngames, game_row);
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	games_info();
	gfx_set_clip(cx0, cy0, cx1, cy1);	/* rtl: same - the clip as it was */
}

static int games_key(int k)
{
	int s = sel_game;

	switch (k) {
	case K_UP:
		s--;
		break;
	case K_DOWN:
		s++;
		break;
	case K_LEFT:
	case K_RIGHT:
		/* a screen's height of rows: more of the short ones;
		 * right to left the next page is Left (sys_key()) */
		s = lk_var_page(rows_sync(&rg, cur_ngames), s,
				rtl_key(k) == K_RIGHT ? 1 : -1);
		break;
	case K_L2:
	case K_R2:
		views_letter_jump(k == K_R2 ? 1 : -1);
		s = sel_game;
		break;
	default:
		return 0;
	}
	if (cur_ngames <= 0)
		return 1;
	if (s >= cur_ngames)
		s = cur_ngames - 1;
	if (s < 0)
		s = 0;
	sel_game = s;
	gscroll = gscroll_target = (float)s;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: t=%lld ms: listview pick game=%d\n", now_ms(), s);
#endif
	return 1;
}

static int games_tick(double dt)
{
	int r = 0;

	if (cur_ngames > 0)
		r = col_tick(&cg, cur_sys, sel_game < cur_ngames ? sel_game : 0,
			     dt);
	if (rows_step(&rg, sel_game, cur_ngames, dt))
		r |= 2;		/* the rows glide: their band only */
	return r;
}

static int games_rows(int *y0, int *y1)
{
	int has, o0 = 240, o1 = 0;

	if (cur_ngames <= 0)
		return 0;
	has = col_rows(&cg, y0, y1);
	rows_band(&rg, &o0, &o1);
	if (o1 > o0) {
		if (!has || o0 < *y0)
			*y0 = o0;
		if (!has || o1 > *y1)
			*y1 = o1;
		has = 1;
	}
	return has;
}

static void games_release(void)
{
	col_free(&cg);
	/* the tops go too (up to 16 KB): worked out again when shown */
	free(vg.top);
	vg.top = NULL;
	vg.cap = 0;
	vg.built = 0;
}

const struct view listview_games = {
	.id = "list",
	.name = N_("List"),
	.draw_lo = games_draw_lo,
	.draw = games_draw,
	.key = games_key,
	.tick = games_tick,
	.release = games_release,
	.mock = viewcards_mock_game_list,
	.draws_moves = 1,
	.rows = games_rows,
};
