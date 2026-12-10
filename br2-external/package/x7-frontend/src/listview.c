// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * listview - the list views of the Games tab, see listview.h.
 */
#include <math.h>
#include <stdio.h>
#ifdef X7_HEADLESS
#include <time.h>
#endif
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "colors.h"
#include "ease.h"
#include "games.h"
#include "gfx.h"
#include "gmeta.h"
#include "i18n.h"
#include "input.h"
#include "listview.h"
#include "main.h"
#include "motion.h"
#include "r3d.h"
#include "shelf.h"
#include "stars.h"
#include "theme.h"
#include "ui.h"
#include "viewcards.h"
#include "views.h"

/* the rows: Storage > Games's */
#define LIST_Y		78	/* rows of ROW_H from here */
#define ROW_H		40
#define LIST_ROWS	9
#define LIST_X0		10
#define LIST_X1		390
#define TRACK_X		395
/* the shelf's column, in 3D frame pixels, from screen row 74 down */
#define COL_X		202
#define SCENE_Y		37
#define STAR		11	/* the rows' stars */
#define INFO_STAR	13	/* the shelf front's */
#define MODEL_H		62.0f	/* a model's height at most, 3D frame px */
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
/* a pick this soon after the one before is a held button: the slow work
 * waits until the pick has rested REST_MS */
#define FAST_MS		200
#define REST_MS		150
/* a list not drawn for this long is shown again: it starts where it
 * rests, it does not glide in from where it was */
#define AWAY_MS		200

#define DOT		" \xC2\xB7 "	/* " · " between the fields */

/* ------------------------------------------------------------ the shelf */

struct col {
	struct shelf sh;
	struct shelf_mesh pm;	/* the model, posed */
	int console;		/* the systems' column: consoles */
	int have;		/* sh is set up for sys in look */
	int model;		/* pm holds the model */
	int sys, look;
	/* the column as last drawn into gfx_lo, and what it showed */
	uint16_t *pic;
	int ok, psys, pgame;
	uint16_t ptint, pref;
	const uint16_t *ptex;
	unsigned plgen;		/* games_label_gen then: the same pointer
				   may hold another label since */
	/* the pick, and when it changed */
	int last_sys, last_game;
	long long changed_at;
	int pending;		/* the slow work waits for a rest */
	long long rest_at;	/* until then */
};

static struct col cs = { .console = 1, .sys = -1, .last_sys = -1 };
static struct col cg = { .sys = -1, .last_sys = -1 };

static void col_free(struct col *c)
{
	shelf_free(&c->sh);
	shelf_pose_free(&c->pm);
	free(c->pic);
	c->pic = NULL;
	c->have = c->model = c->ok = 0;
	c->sys = -1;
	c->pending = 0;
}

/* the shelf for system sys's console or media, in the theme in use */
static void col_scene(struct col *c, int sys)
{
	static const float box[8 * 3] = {
		-6, 0, -0.5f, 6, 0, -0.5f, -6, 9, -0.5f, 6, 9, -0.5f,
		-6, 0, 0.5f, 6, 0, 0.5f, -6, 9, 0.5f, 6, 9, 0.5f,
	};
	const struct shelf_look *look;
	struct x7_system *s;
	const struct x7_mesh *m;
	float *pts;
	int dark = theme_is_dark();
#ifdef X7_HEADLESS
	struct timespec t0, t1;

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t0);
#endif

	if (c->have && c->sys == sys && c->look == dark)
		return;
	c->ok = 0;
	c->model = 0;
	shelf_pose_free(&c->pm);
	look = shelf_look_end(C_BG, END_INSET, FOOT_Y);
	s = sys >= 0 ? games_model(sys) : NULL;
	/* a console stands as it is, turned like the Home carousel's; a
	 * cartridge or a disc leans back a little, as on Storage > Games */
	if (s && !shelf_pose(&c->pm, c->console ? &s->console : &s->media,
			     c->console ? 0.0f : 9.0f,
			     c->console ? -30.0f : -24.0f)) {
		float fill = c->console ? 0.70f : 0.62f;
		float wid = c->pm.m.bmax[0] - c->pm.m.bmin[0];
		float hei = c->pm.m.bmax[1] - c->pm.m.bmin[1];

		/* the shelf fits the model's width; a tall one (a handheld
		 * standing up) is made narrower so that it stays about
		 * MODEL_H high and the shelf's front keeps room for the
		 * text */
		if (wid > 0 && hei > 0 &&
		    fill * (float)(320 - COL_X) * hei / wid > MODEL_H)
			fill = MODEL_H * wid / (hei * (float)(320 - COL_X));
		pts = shelf_points(&c->pm);
		if (pts && shelf_setup(&c->sh, pts, c->pm.m.nverts,
				       c->console ? 20.0f : 16.0f, fill, COL_X,
				       SCENE_Y, 320 - COL_X, 0, 0, look) >= 0) {
			m = &c->pm.m;
			c->model = shelf_build(&c->sh, &m, 1, NULL, NULL, 0) == 0;
		}
		shelf_points_free(pts);
	}
	if (!c->model) {
		/* no model for it: the shelf alone */
		shelf_pose_free(&c->pm);
		shelf_setup(&c->sh, box, 8, 16, 0.62f, COL_X, SCENE_Y,
			    320 - COL_X, 0, 0, look);
		shelf_build(&c->sh, NULL, 0, NULL, NULL, 0);
	}
	c->have = 1;
	c->sys = sys;
	c->look = dark;
#ifdef X7_HEADLESS
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t1);
	fprintf(stderr, "x7fe: t=%lld ms: listview shelf %s sys=%d model=%d "
		"%ld us\n", now_ms(), c->console ? "console" : "media", sys,
		c->model,
		(long)((t1.tv_sec - t0.tv_sec) * 1000000L +
		       (t1.tv_nsec - t0.tv_nsec) / 1000));
#endif
}

/* The column into gfx_lo, rows y0..y1: the copy kept when it shows the
 * same as last time, else the shelf and the model drawn again (and
 * kept). */
static void col_put(struct col *c, int game, struct r3d_item *it, int n,
		    int y0, int y1)
{
	const struct shelf *sh = &c->sh;
	int w = sh->w, y;
	uint16_t tint = n ? it->tint : 0, ref = n ? it->tint_ref : 0;
	const uint16_t *tex = n ? it->tex : NULL;

	if (y0 < sh->y0)
		y0 = sh->y0;
	if (y1 > 240)
		y1 = 240;
	if (c->ok && c->pic && c->psys == c->sys && c->pgame == game &&
	    c->ptint == tint && c->pref == ref && c->ptex == tex &&
	    c->plgen == games_label_gen) {
		for (y = y0; y < y1; y++)
			memcpy(gfx_lo[y] + sh->x0,
			       c->pic + (size_t)(y - sh->y0) * (size_t)w,
			       (size_t)w * sizeof(uint16_t));
		return;
	}
	shelf_draw_lo(&c->sh, it, n);
	for (y = FOOT_Y; y < 240; y++) {
		uint16_t *row = gfx_lo[y] + sh->x0;
		int x;

		for (x = 0; x < w; x++)
			row[x] = sh->look.page;
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: t=%lld ms: listview model drawn %s sys=%d "
		"game=%d label=%d\n", now_ms(), c->console ? "console" : "media",
		c->sys, game, tex && tex != r3d_default_label(NULL, NULL));
#endif
	if (!c->pic)
		c->pic = malloc((size_t)w * (size_t)(240 - sh->y0) *
				sizeof(uint16_t));
	c->ok = 0;
	if (!c->pic)
		return;		/* drawn every time, then */
	for (y = sh->y0; y < 240; y++)
		memcpy(c->pic + (size_t)(y - sh->y0) * (size_t)w,
		       gfx_lo[y] + sh->x0, (size_t)w * sizeof(uint16_t));
	c->ok = 1;
	c->psys = c->sys;
	c->pgame = game;
	c->ptint = tint;
	c->pref = ref;
	c->ptex = tex;
	c->plgen = games_label_gen;
}

/* The pick moved: a quick one after another waits for the rest. A
 * console's new shelf (the shadows: the slow part) always waits at least
 * for the next frame, so the row the pick moved to shows at once and the
 * shelf follows a frame later. */
static void col_pick(struct col *c, int sys, int game)
{
	long long now = now_ms();
	int fast;

	if (sys == c->last_sys && game == c->last_game)
		return;
	fast = c->last_sys >= 0 && now - c->changed_at < FAST_MS;
	c->changed_at = now;
	c->last_sys = sys;
	c->last_game = game;
	c->pending = fast || (c->console && c->have && c->sys != sys);
	c->rest_at = now + (fast ? REST_MS : 1);
}

/* 1 when the pick has rested and the waiting work can be done now */
static int col_rested(struct col *c)
{
	if (c->pending && now_ms() >= c->rest_at) {
		c->pending = 0;
		c->ok = 0;
		return 1;
	}
	return 0;
}

/* ------------------------------------------------------------ the rows */

struct rows {
	float pos;		/* the first row on screen, gliding */
	int first;		/* where it heads */
	struct glide g;
	long long seen;		/* when it was last drawn or ticked */
};

static struct rows rs, rg;

/* the rows follow the pick: the first row moves only when the pick would
 * leave the screen */
static void rows_follow(struct rows *r, int sel, int n)
{
	if (r->first > sel)
		r->first = sel;
	if (r->first < sel - (LIST_ROWS - 1))
		r->first = sel - (LIST_ROWS - 1);
	if (r->first > n - LIST_ROWS)
		r->first = n - LIST_ROWS;
	if (r->first < 0)
		r->first = 0;
}

/* where the rows are this frame; 1 while they glide */
static int rows_step(struct rows *r, int sel, int n, double dt)
{
	long long now = now_ms();
	int away = now - r->seen > AWAY_MS;

	r->seen = now;
	rows_follow(r, sel, n);
	if (away || motion_level() == MOTION_MAX) {
		r->pos = (float)r->first;
		memset(&r->g, 0, sizeof(r->g));
		return 0;
	}
	return glide_step(&r->g, &r->pos, (float)r->first,
			  dt * (double)motion_speed(), EASE_SCROLL);
}

/* the 4 px track that says where the list is (Storage's) */
static void rows_track(const struct rows *r, int n)
{
	int h = ROW_H * LIST_ROWS - 4, th, ty;

	if (n <= LIST_ROWS)
		return;
	gfx_round_rect(TRACK_X, LIST_Y + 2, 4, h, 2, C_SURFACE);
	th = h * LIST_ROWS / n;
	if (th < 18)
		th = 18;
	ty = LIST_Y + 2 + (int)((float)(h - th) * r->pos /
				(float)(n - LIST_ROWS) + 0.5f);
	gfx_round_rect(TRACK_X, ty, 4, th, 2, C_INK3);
}

/* the rows on screen: row(i, y, picked) for each, clipped to the list
 * within the frame's own clip */
static void rows_draw(struct rows *r, int sel, int n,
		      void (*row)(int i, int y, int picked))
{
	int cx0, cy0, cx1, cy1, y0, y1, i, i0;
	char buf[24];

	if (now_ms() - r->seen > AWAY_MS)
		rows_step(r, sel, n, 0);	/* a picture of the page */
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	y0 = cy0 > LIST_Y ? cy0 : LIST_Y;
	y1 = cy1 < LIST_Y + LIST_ROWS * ROW_H ? cy1 :
		 LIST_Y + LIST_ROWS * ROW_H;
	if (y0 < y1) {
		gfx_set_clip(cx0, y0, cx1 < TRACK_X ? cx1 : TRACK_X, y1);
		i0 = (int)floorf(r->pos);
		for (i = i0 < 0 ? 0 : i0; i < n && i <= i0 + LIST_ROWS; i++)
			row(i, LIST_Y + (int)lroundf(((float)i - r->pos) *
						      ROW_H), i == sel);
		gfx_set_clip(cx0, cy0, cx1, cy1);
	}
	rows_track(r, n);
	/* where the pick is, as the carousel says it */
	if (n > 0) {
		snprintf(buf, sizeof(buf), "%d/%d", sel + 1, n);
		gfx_text(10, 457, 12, C_INK, buf);
	}
}

static void row_back(int y, int picked)
{
	if (picked)
		gfx_round_rect(LIST_X0, y + 2, LIST_X1 - LIST_X0, ROW_H - 4,
			       10, C_SEL);
}

/* the secondary text on the shelf's front (C_INK2 is too light on the
 * light grey; Storage's) */
static uint16_t ink_front(void)
{
	return theme_is_dark() ? C_INK2 : RGB(0x5C, 0x5E, 0x66);
}

/* where the text goes on the ledge's front (its box, less the margins) */
static int info_x, info_w;

static void front_box(const struct shelf *sh)
{
	info_x = sh->face_x0 + TEXT_PAD;
	info_w = sh->face_x1 - TEXT_RIGHT - info_x;
}

/* the name on the shelf's front: two lines when it needs them, the
 * second cut to fit; the y under it */
static int front_name(int y, const char *s)
{
	char buf[160], rest[160];
	const char *next;
	size_t n = gfx_text_line(NAME_SIZE, info_w, s, &next);

	if (n >= sizeof(buf))
		n = sizeof(buf) - 1;
	memcpy(buf, s, n);
	buf[n] = 0;
	gfx_text(info_x, y, NAME_SIZE, C_INK, buf);
	if (!*next)
		return y + NAME_LH;
	gfx_text_fit(rest, sizeof(rest), NAME_SIZE, info_w, next);
	gfx_text(info_x, y + NAME_LH, NAME_SIZE, C_INK, rest);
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
	int w = LIST_X1 - LIST_X0 - 24;

	if (!s)
		return;
	row_back(y, picked);
	gfx_text_fit(buf, sizeof(buf), 16, w, s->name);
	gfx_text(LIST_X0 + 12, y + 5, 16, picked ? C_ACCENT : C_INK, buf);
	games_count(buf, sizeof(buf), s);
	gfx_text(LIST_X0 + 12, y + 23, 12, picked ? C_ACCENT : C_INK2, buf);
}

/* the console of the shown system on the shelf; while a held button runs
 * through the list the one before stays until the pick rests */
static void sys_draw_lo(int y0, int y1)
{
	struct r3d_item it;
	int sys = cs.pending && cs.have ? cs.sys : sel_sys, n = 0;

	/* no systems: the empty page has the screen (emptyhome.c) */
	if (games_nshown() <= 0)
		return;
	col_scene(&cs, sys);
	if (cs.model) {
		shelf_item(&cs.sh, &it, &cs.pm.m);
		n = 1;
	}
	col_put(&cs, 0, &it, n, y0, y1);
}

static void sys_draw(void)
{
	const struct gsystem *s;
	char buf[160], cnt[64];
	int n = games_nshown(), p0;

	if (n <= 0)
		return;
	rows_draw(&rs, sel_sys, n, sys_row);
	/* the system whose console stands there (a held button: the one
	 * before, until the pick rests) */
	s = cs.have ? games_get(cs.sys) : NULL;
	if (!s)
		return;
	front_box(&cs.sh);
	p0 = front_name(cs.sh.panel_top + 14, s->name);
	games_count(cnt, sizeof(cnt), s);
	gfx_text_fit(buf, sizeof(buf), 15, info_w, cnt);
	gfx_text(info_x, p0 + 2, 15, ink_front(), buf);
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
		s -= LIST_ROWS;
		break;
	case K_RIGHT:
		s += LIST_ROWS;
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
	int moved;

	col_pick(&cs, sel_sys, 0);
	moved = rows_step(&rs, sel_sys, games_nshown(), dt);
	return col_rested(&cs) | moved;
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

static void game_row(int i, int y, int picked)
{
	const struct ggame *g = &cur_games[i];
	const struct gmeta *m = &g->meta;
	uint16_t ink = picked ? C_ACCENT : C_INK;
	char buf[160], t[96];
	int x = LIST_X0 + 12, w = LIST_X1 - LIST_X0 - 24, sw = 0;

	row_back(y, picked);
	gfx_text_fit(buf, sizeof(buf), 16, w, g->name);
	/* a set no core here runs: greyed, and why in place of what is
	 * known of it */
	if (m->flags & GMETA_UNSUPPORTED) {
		ink = picked ? C_INK2 : C_INK3;
		gfx_text(x, y + 5, 16, ink, buf);
		gfx_text_fit(buf, sizeof(buf), 12, w, views_unsupported_text());
		gfx_text(x, y + 23, 12, ink, buf);
		return;
	}
	meta_text(t, sizeof(t), m, m->rating >= 0);
	/* a game the list knows nothing about: its name in the middle */
	if (m->rating < 0 && !t[0]) {
		gfx_text(x, y + 11, 16, ink, buf);
		return;
	}
	gfx_text(x, y + 5, 16, ink, buf);
	if (m->rating >= 0) {
		stars_draw(x, y + 25, STAR, m->rating, C_ACCENT, C_INK3);
		sw = stars_width(STAR);
	}
	if (t[0]) {
		gfx_text_fit(buf, sizeof(buf), 12, w - sw, t);
		gfx_text(x + sw, y + 23, 12, picked ? C_ACCENT : C_INK2, buf);
	}
}

/* the picked game's cartridge or disc, with its label and its colour */
static void games_draw_lo(int y0, int y1)
{
	struct r3d_item it;
	int n = 0, tw = 0, th = 0, g = sel_game;

	/* the folder emptied (the card was changed): no shelf, only B */
	if (cur_ngames <= 0)
		return;
	col_scene(&cg, cur_sys);
	if (cg.model && g >= 0 && g < cur_ngames) {
		shelf_item(&cg.sh, &it, &cg.pm.m);
		it.tex = games_label(cur_sys, g, &tw, &th);
		/* the label is read from the card only once the pick
		 * rests: a held button runs on with the plain one */
		if (!it.tex && !cg.pending &&
		    games_label_state(cur_sys, g) == 0 &&
		    games_label_load(cur_sys, g))
			it.tex = games_label(cur_sys, g, &tw, &th);
		if (!it.tex)
			it.tex = r3d_default_label(&tw, &th);
		it.tw = tw;
		it.th = th;
		views_game_look(&it, cur_sys, g);
		n = 1;
	}
	col_put(&cg, n ? g : -1, &it, n, y0, y1);
}

/* the picked game's information on the shelf's front: what the list
 * knows of it, the unknown left out */
static void games_info(void)
{
	const struct ggame *g;
	const struct gmeta *m;
	char buf[160], v[48];
	uint16_t ink2 = ink_front();
	int y;

	if (!cg.have || cur_ngames <= 0 || sel_game >= cur_ngames)
		return;
	g = &cur_games[sel_game];
	m = &g->meta;
	front_box(&cg.sh);
	y = front_name(cg.sh.panel_top + 14, g->name) + 8;
	if (m->flags & GMETA_UNSUPPORTED) {
		/* only why it does not start: the rest would invite A */
		gfx_text_para(info_x, y, 15, 20, info_w, ink2,
			      views_unsupported_text());
		return;
	}
	if (m->rating >= 0) {
		gfx_text(info_x, y, 15, ink2, T("Rating"));
		stars_draw(info_x + info_w - stars_width(INFO_STAR), y + 2,
			   INFO_STAR, m->rating, C_ACCENT, C_INK3);
		y += 22;
	}
	if (m->year) {
		snprintf(v, sizeof(v), "%u", m->year);
		gfx_text(info_x, y, 15, ink2, T("Released"));
		gfx_text_right(info_x + info_w, y, 15, C_INK, v);
		y += 22;
	}
	if (m->genre[0]) {
		int lw = gfx_text_width(15, T("Genre")) + 12;

		gfx_text(info_x, y, 15, ink2, T("Genre"));
		gfx_text_fit(buf, sizeof(buf), 15, info_w - lw, m->genre);
		gfx_text_right(info_x + info_w, y, 15, C_INK, buf);
		y += 22;
	}
	if (m->players[0]) {
		gfx_text(info_x, y, 15, ink2, T("Players"));
		gfx_text_right(info_x + info_w, y, 15, C_INK, m->players);
	}
}

static void games_draw(void)
{
	rows_draw(&rg, sel_game, cur_ngames, game_row);
	games_info();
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
		s -= LIST_ROWS;
		break;
	case K_RIGHT:
		s += LIST_ROWS;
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
	return 1;
}

static int games_tick(double dt)
{
	int moved;

	col_pick(&cg, cur_sys, sel_game);
	moved = rows_step(&rg, sel_game, cur_ngames, dt);
	return col_rested(&cg) | moved;
}

static void games_release(void)
{
	col_free(&cg);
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
};
