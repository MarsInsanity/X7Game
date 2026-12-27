// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * scenes - the 3D side of the pages: the cameras, the carousel slots,
 * the floating, the scene builders of the pages, the transitions and
 * the launch/return stage, and the loading of the labels they show.
 */
#include <math.h>
#ifdef X7_HEADLESS
#include <stdio.h>
#endif
#include <string.h>

#include "app.h"
#include "colors.h"
#include "foldermodel.h"
#include "games.h"
#include "handheld.h"
#include "launch.h"
#include "mirror.h"
#include "motion.h"
#include "r3d.h"
#include "scene.h"
#include "scenes.h"
#include "sfx.h"
#include "theme.h"
#include "views.h"

/* ---------------------------------------------------------- easing etc. */

static float clampf(float v, float lo, float hi)
{
	return v < lo ? lo : v > hi ? hi : v;
}

static float clamp01(float f)
{
	return clampf(f, 0.0f, 1.0f);
}

/* smoothstep / ease-in / ease-out */
static float ease_in(float f)
{
	f = clamp01(f);
	return f * f;
}

static float ease_out(float f)
{
	f = clamp01(f);
	return 1.0f - (1.0f - f) * (1.0f - f);
}

/* scene.c's rot3: rot[0] about X, then Y, then Z, degrees */
static void rot3(float p[3], const float r[3])
{
	float a, c, s, t;

	a = r[0] * (float)M_PI / 180.0f;
	c = cosf(a); s = sinf(a);
	t = p[1]; p[1] = t * c - p[2] * s; p[2] = t * s + p[2] * c;
	a = r[1] * (float)M_PI / 180.0f;
	c = cosf(a); s = sinf(a);
	t = p[0]; p[0] = t * c + p[2] * s; p[2] = -t * s + p[2] * c;
	a = r[2] * (float)M_PI / 180.0f;
	c = cosf(a); s = sinf(a);
	t = p[0]; p[0] = t * c - p[1] * s; p[1] = t * s + p[1] * c;
}

/* the media pose applied to a point (console space) */
static void pose_point(const struct x7_pose *po, const float *p, float *out)
{
	float q[3];
	int k;

	for (k = 0; k < 3; k++)
		q[k] = p[k];
	rot3(q, po->rot);
	for (k = 0; k < 3; k++)
		out[k] = q[k] + po->pos[k];
}

/* ------------------------------------------------------- the 3D scenes */

static float float_T;			/* the floating time (s) */

/* the cameras, fitted once per system per page */
static struct r3d_cam cam_home[G_SLOTS];
static int cam_home_ok[G_SLOTS];
static struct r3d_cam cam_game[G_SLOTS];
static int cam_game_ok[G_SLOTS];

/* the launch stage: console + media at path[0] + media at the last
 * waypoint, fitted once per system (the camera must
 * be per-system too, or a refit for another system leaks into this one) */
static struct r3d_cam cam_launch[G_SLOTS];
static int cam_launch_ok[G_SLOTS];

/* struct x7_vert has padding after p[3], so the points are gathered */
static float fit_pts[3 * 6144];

static int gather_mesh(const struct x7_mesh *m, const struct x7_pose *po,
		       float *dst, int cap)
{
	int i, n = 0;

	for (i = 0; i < m->nverts && n + 3 <= cap; i++) {
		if (po) {
			float p[3] = { m->v[i].p[0], m->v[i].p[1],
				       m->v[i].p[2] };

			pose_point(po, p, dst + n);
		} else {
			dst[n] = m->v[i].p[0];
			dst[n + 1] = m->v[i].p[1];
			dst[n + 2] = m->v[i].p[2];
		}
		n += 3;
	}
	return n / 3;
}

/* A system's model as it is drawn: a console whose shell is glass (the
 * Ports R36S) in the Handheld color the console is set to (Settings >
 * Customization > Colors, handheld.c), on every use, so a change shows the
 * next time it is drawn (x7s_shell() does nothing when it is the same) */
static struct x7_system *sys_model(int i)
{
	struct x7_system *s = games_model(i);
	int h;

	if (s && s->console.nshell) {
		h = handheld_current();
		x7s_shell(&s->console, handheld_color(h), handheld_opacity8(h));
	}
	return s;
}

/* the Home carousel camera: yaw 35, pitch 22, the centre box in lo px.
 * The fit belongs to the system, not to its place on the page: the
 * arrays are keyed by the system's own index (games_sys_index()), so a
 * shifted page (a system was removed) does not show another system's
 * fit. */
static const struct r3d_cam *home_cam(int i)
{
	struct x7_system *s = sys_model(i);
	int si;

	if (!s)
		return NULL;
	si = games_sys_index(i);
	if (si < 0)
		return NULL;
	if (!cam_home_ok[si]) {
		int n = gather_mesh(&s->console, NULL, fit_pts,
				    (int)(sizeof(fit_pts) / sizeof(fit_pts[0])));

		r3d_fit(&cam_home[si], 35, 22, fit_pts, n, 168, 101);
		cam_home_ok[si] = 1;
	}
	return &cam_home[si];
}

/* the Game carousel camera: yaw 18, pitch 8, the media model */
static const struct r3d_cam *game_cam(int i)
{
	struct x7_system *s = sys_model(i);
	int si;

	if (!s)
		return NULL;
	si = games_sys_index(i);
	if (si < 0)
		return NULL;
	if (!cam_game_ok[si]) {
		int n = gather_mesh(&s->media, NULL, fit_pts,
				    (int)(sizeof(fit_pts) / sizeof(fit_pts[0])));

		r3d_fit(&cam_game[si], 18, 8, fit_pts, n, 133, 99);
		cam_game_ok[si] = 1;
	}
	return &cam_game[si];
}

/* the launch stage camera: the system file's view, over the console and
 * the media at path[0] and at the last waypoint, box 420x300 native */
static const struct r3d_cam *launch_cam(int i)
{
	struct x7_system *s = sys_model(i);
	int si;
	int n = 0, cap = (int)(sizeof(fit_pts) / sizeof(fit_pts[0]));

	if (!s)
		return NULL;
	si = games_sys_index(i);
	if (si < 0)
		return NULL;
	if (!cam_launch_ok[si]) {
		/* gather_mesh() counts points; fit_pts holds 3 floats each */
		n = gather_mesh(&s->console, NULL, fit_pts, cap);
		if (s->npath) {
			n += gather_mesh(&s->media, &s->path[0], fit_pts + 3 * n,
					 cap - 3 * n);
			n += gather_mesh(&s->media, &s->path[s->npath - 1],
					 fit_pts + 3 * n, cap - 3 * n);
		} else {
			n += gather_mesh(&s->media, NULL, fit_pts + 3 * n,
					 cap - 3 * n);
		}
		/* 520x360 native: the box also holds the media's starting
		 * pose above the console, so it is larger than the console
		 * box of the Home page (336x202) */
		r3d_fit(&cam_launch[si], s->view_yaw, s->view_pitch, fit_pts,
			n, 260, 180);
		cam_launch_ok[si] = 1;
	}
	return &cam_launch[si];
}

/* right to left the carousels run the other way on the screen: the next
 * item comes in from the left (docs/RTL-PLAN.md 1.2, Android's mirrored
 * RecyclerView). Only the slots move: the models, their cameras and the
 * light stay as they are (a picture of an object is not flipped). x is a
 * lo px of the 320-wide frame */
static float slot_x(float x)
{
	return rtl_on() ? 320.0f - x : x;
}

/* the screen side an item at offset o is on: +1 right, -1 left (its
 * slide off the screen goes that way) */
static float side_of(float o)
{
	return (o > 0) != (rtl_on() != 0) ? 1.0f : -1.0f;
}

/* the slot geometry of the two carousels (native px -> lo px, from the
 * mockups): x = 320 + step*o, size and centre-y interpolate centre ->
 * side by min(|o|,1) */
static void home_slot(float o, float *x, float *y, float *scale)
{
	float t = fabsf(o);
	float bw, bh, cy;

	if (t > 1)
		t = 1;
	bw = 336 + (250 - 336) * t;
	bh = 202 + (132 - 202) * t;
	cy = 249 + (240 - 249) * t;
	*x = slot_x((320.0f + 340.0f * o) * 0.5f);
	*y = cy * 0.5f;
	*scale = bw / 336.0f < bh / 202.0f ? bw / 336.0f : bh / 202.0f;
}

static void game_slot(float o, float *x, float *y, float *scale)
{
	float t = fabsf(o);
	float bw, bh, cy;

	if (t > 1)
		t = 1;
	bw = 266 + (168 - 266) * t;
	bh = 198 + (125 - 198) * t;
	cy = 247 + (240 - 247) * t;
	*x = slot_x((320.0f + 261.0f * o) * 0.5f);
	*y = cy * 0.5f;
	*scale = bw / 266.0f < bh / 198.0f ? bw / 266.0f : bh / 198.0f;
}

/* the floating of the centred item: its clock. The amplitude (float_a)
 * eases 0 -> 1 over 0.3 s once |o| < 0.05 and drops to 0 at once when
 * it leaves, in draw_frame() (frame.c) */
void float_tick(double dt)
{
	float_T += (float)dt;
}

static int float_centred(float o)
{
	return fabsf(o) < 0.05f;
}

/* the tilt and the bob on top of an item's current y; the envelope may
 * be 0 (then this does nothing). The launch lift-off keeps the selected
 * cartridge floating while it leaves. */
static void float_bob(struct r3d_item *it, float o)
{
	float T = float_T;
	/* Reduce motion: half the amplitude, or none */
	float amp = float_a * motion_float();

	/* none at all, not a sine times zero: -0.0 and 0.0 would make two
	 * still frames differ (frame.c redraws only items that changed) */
	if (amp > 0.0f && float_centred(o)) {
		it->tilt[0] = 3.0f * sinf(2.0f * (float)M_PI * T / 2.9f) *
			amp;
		it->tilt[2] = 2.5f * sinf(2.0f * (float)M_PI * T / 3.7f +
					  0.8f) * amp;
		it->tilt[1] = 4.0f * sinf(2.0f * (float)M_PI * T / 4.3f +
					  1.7f) * amp;
		it->y += 1.5f * sinf(2.0f * (float)M_PI * T / 2.9f + 0.4f) *
			amp;
	}
}

void float_item(struct r3d_item *it)
{
	float_bob(it, 0.0f);
}

int float_on(void)
{
	return float_a * motion_float() > 0.0f;
}

static void float_apply(struct r3d_item *it, float o, float y)
{
	it->y = y;
	float_bob(it, o);
}

static void item_init(struct r3d_item *it)
{
	memset(it, 0, sizeof(*it));
}

int scenes_console_item(struct r3d_item *it, int sys, float x, float y,
			float scale)
{
	struct x7_system *s = sys_model(sys);

	item_init(it);
	if (!s || !(it->cam = home_cam(sys)))
		return -1;
	it->mesh = &s->console;
	it->x = x;
	it->y = y;
	it->scale = scale;
	r3d_bbox(it);
	return 0;
}

/* every drawing of a game's cartridge asks for its effective colour;
 * the console items never do */
static void item_color(struct r3d_item *it, int i, int g)
{
	/* its colour, or greyed when no core here runs it (views.c) */
	views_game_look(it, i, g);
}

/* The places of the Game carousel near the view: the games i0..i1 whose
 * offset from the scroll is under 1.75 slots, at most 4 (the callers still
 * test |o| < 1.75 for each). A list of thousands is never walked whole on
 * a frame. 0: none */
static int near_games(int *i0, int *i1)
{
	if (cur_ngames <= 0)
		return 0;
	*i0 = (int)floorf(gscroll - 1.75f);
	*i1 = (int)ceilf(gscroll + 1.75f);
	if (*i0 < 0)
		*i0 = 0;
	if (*i1 > cur_ngames - 1)
		*i1 = cur_ngames - 1;
	return *i0 <= *i1;
}

/* a carousel item nearer the middle than this draws all its games */
#define FOLDER_FULL_O	0.5f

/* The folder model, recoloured for the accent in use (the materials
 * folder.json lists become the accent's hue at its lightness; the mesh is
 * the model's own, shared by every folder drawn). NULL: no folder model. */
struct x7_folder *scenes_folder(void)
{
	struct x7_folder *f = games_folder();
	int a = theme_accent();

	if (f && f->color_key != a) {
		uint16_t col[X7F_MAX_ACCENT];
		int i;

		for (i = 0; i < f->naccent; i++)
			col[i] = theme_shade(a, f->accent[i].l, f->accent[i].s);
		x7f_colors(f, col, a);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: ACC %s", theme_accent_id(a));
		for (i = 0; i < f->naccent; i++)
			fprintf(stderr, " %04X", col[i]);
		fprintf(stderr, "\n");
#endif
	}
	return f;
}

/* The camera of the folder model, like the Game carousel's for a medium
 * (the folder.json's view), fitted to the folder alone: it does not move
 * with the games in its pocket. */
static const struct r3d_cam *folder_cam(const struct x7_folder *f)
{
	static struct r3d_cam cam;
	static int ok;

	if (!ok) {
		int n = gather_mesh(&f->mesh, NULL, fit_pts,
				    (int)(sizeof(fit_pts) / sizeof(fit_pts[0])));

		r3d_fit(&cam, f->view_yaw, f->view_pitch, fit_pts, n, 133, 99);
		ok = 1;
	}
	return &cam;
}

/* The games in the pocket of the folder entry g of system sys: up to
 * three of the system's media models, each with the game's box art on its
 * label (the built-in sunset where it has none), put in their places
 * (tools/models/folder.py). base: the transform the page poses the folder
 * with, or NULL. Only the first show are drawn (they stand where they do for
 * all of them): a side item of the carousel draws one, the whole costs a
 * medium three times over (a screen of folders against one of games). Returns
 * how many (0 with none, or when the system has no
 * media model: the folder then shows its papers). */
int scenes_folder_subs(struct r3d_item *it, int sys, int g,
		       const struct r3d_pre *base, int show)
{
	const struct x7_folder *f = scenes_folder();
	struct x7_system *s = sys_model(sys);
	const struct x7_mesh *media[X7F_MAX_GAMES];
	struct r3d_pre pre[X7F_MAX_GAMES];
	struct gpreview pv;
	int k, n;

	it->nsub = 0;
	if (!f)
		return 0;
	games_folder_preview(sys, g, &pv);
	n = pv.n;
	if (n > X7F_MAX_GAMES)
		n = X7F_MAX_GAMES;
	if (!s || s->media.nverts <= 0 || n < 1)
		return 0;
	for (k = 0; k < n; k++)
		media[k] = &s->media;
	if (x7f_place(f, media, n, pre))
		return 0;
	for (k = 0; k < n && k < show; k++) {
		struct r3d_sub *sub = &it->sub[k];

		sub->mesh = media[k];
		sub->tex = pv.px[k];
		sub->tw = pv.w[k];
		sub->th = pv.h[k];
		if (!sub->tex)
			sub->tex = r3d_default_label(&sub->tw, &sub->th);
		if (base)
			x7f_compose(base, &pre[k], &sub->pre);
		else
			sub->pre = pre[k];
	}
	/* the first show of them are drawn (the placement is for all n) */
	it->nsub = n < show ? n : show;
	return it->nsub;
}

/* the cartridge of game i of the Game carousel, at offset o from the
 * scroll: its slot, the system's media, the game's colour and its label
 * (the built-in sunset until it is cached). The caller moves it, floats
 * it and takes its bbox */
static void media_item(struct r3d_item *it, struct x7_system *s, int i,
		       float o)
{
	float x, y, scale;
	struct x7_folder *fm = games_is_dir(cur_sys, i) ?
			       scenes_folder() : NULL;
	int ms = games_game_sys(cur_sys, i);

	if (ms < 0)
		ms = cur_sys;
	if (ms != cur_sys) {
		/* a favourite wears its own system's cartridge, or without
		 * one Favorites' (the mesh and its camera go together) */
		struct x7_system *sm = sys_model(ms);

		if (sm)
			s = sm;
		else
			ms = cur_sys;
	}
	item_init(it);
	if (fm) {
		/* a folder takes the place of the cartridge, its games
		 * standing in its pocket */
		it->cam = folder_cam(fm);
		game_slot(o, &x, &y, &scale);
		it->x = x;
		it->y = y;
		it->scale = scale;
		/* the folder in the middle shows all its games, those beside it
		 * the front one (the screen of folders: foldertest.c perf) */
		it->mesh = x7f_mesh(fm, scenes_folder_subs(it, cur_sys, i, NULL,
				    fabsf(o) < FOLDER_FULL_O ? 3 : 1));
		return;
	}
	it->mesh = s ? &s->media : NULL;
	it->cam = game_cam(ms);
	game_slot(o, &x, &y, &scale);
	it->x = x;
	it->y = y;
	it->scale = scale;
	item_color(it, cur_sys, i);
	it->tex = games_label(cur_sys, i, &it->tw, &it->th);
	if (!it->tex)
		it->tex = r3d_default_label(&it->tw, &it->th);
}

int scenes_media_item(struct r3d_item *it, int game, float x, float y,
		       float scale)
{
	struct x7_system *s = sys_model(cur_sys);

	item_init(it);
	if (!s || game < 0 || game >= cur_ngames ||
	    (!s->media.nverts && !games_is_dir(cur_sys, game)))
		return -1;
	media_item(it, s, game, 0.0f);
	if (!it->cam || !it->mesh)
		return -1;
	it->x = x;
	it->y = y;
	it->scale *= scale;
	r3d_bbox(it);
	return 0;
}

int scenes_cart_item(struct r3d_item *it, int sys, int game)
{
	struct x7_system *s = sys_model(sys);
	float x, y, scale;

	item_init(it);
	if (!s || !s->media.nverts)
		return -1;
	it->mesh = &s->media;
	it->cam = game_cam(sys);
	if (!it->cam)
		return -1;
	game_slot(0.0f, &x, &y, &scale);
	it->x = x;
	it->y = y;
	it->scale = scale;
	item_color(it, sys, game);
	it->tex = games_label(sys, game, &it->tw, &it->th);
	if (!it->tex)
		it->tex = r3d_default_label(&it->tw, &it->th);
	/* the selected cartridge keeps floating as the launch lifts it */
	float_bob(it, 0.0f);
	return 0;
}

/* the offsets that take an item fully off the screen (lo px, 400 native):
 * every slide off/on uses them (an item must be fully outside 0..240 lo,
 * checked by its bbox, before it is dropped) */
#define OUT_Y		(-200.0f)	/* above the top */
#define OUT_X		200.0f	/* sideways and below the bottom */

/* the system whose console the stage shows: the game's own, also when it is
 * started from the Favorites page */
static int stage_sys(void)
{
	int i = games_game_sys(cur_sys, sel_game);

	return i < 0 ? cur_sys : i;
}

/* that system's step time (s), 1 when it has no model */
float stage_total(void)
{
	struct x7_system *s = sys_model(stage_sys());

	return s ? s->total : 1.0f;
}

float stage_steps(void)
{
	return motion_level() == MOTION_MILD ? MILD_STEPS : stage_total();
}

static float stage_hold(void)
{
	return motion_level() == MOTION_MILD ? 0.0f : L_HOLD;
}

static float stage_crt(void)
{
	return motion_level() == MOTION_MILD ? 0.0f : L_CRT;
}

float launch_black_at(void)
{
	return L_STEPS0 + stage_hold() + stage_steps() + stage_crt();
}

/* Mild: the cartridge comes out, then the Game page is there (no media
 * rising, no console sliding, no carousel coming back) */
float return_end(void)
{
	if (motion_level() == MOTION_MILD)
		return R_CRT + stage_steps();
	/* back to the Game Switcher (the FN hold): it takes over the moment
	 * the Game page would start coming back - its frames rise and the
	 * cartridge drops back into its picture (switcher.c), in the Game
	 * page's place and time. So does Home after the boot resume */
	if (!launch_to_page())
		return return_car_at();
	/* the Game page comes back once the console has gone, a carousel or
	 * a list (its rows and its ledge slide back in, views.c) */
	return return_car_at() + R_CAR;
}

float return_car_at(void)
{
	return R_CRT + stage_steps() + 0.1f + R_RISE;
}

/* at most one label is loaded per frame (SD-card I/O): the visible game
 * (|o| < 1.75) nearest the centre that is not cached yet. Runs before the
 * items are built, so the label shows up in the same frame; no full
 * redraw is forced - the carousel items are on screen in every frame
 * label_tick runs in, so their rows are dirty anyway.
 *
 * The stage states load the selected game's label first, because the
 * stage shows that one label and not the carousel's: on the return the
 * media card is up while the carousel is still away (and running the
 * game freed the cache), and on the launch the same card is up while
 * the console rises. A label that is missing is marked as missing as
 * usual, so it is loaded at most once per game.
 *
 * The carousel loop only runs while the carousel is up: the home page
 * has none, and the way out needs no loading. On the way in the
 * carousel has not slid in yet (it does at L_TXT), so loading before
 * that preloads it; on the launch the carousel is up and leaving, so
 * loading stops at L_TXT. On the return the carousel comes back once
 * the console has left (the moment build_stage() draws it again), and
 * the loading resumes then. */
void label_tick(void)
{
	float best = 1.75f;
	float t = (float)trans_t;
	int i, i0, i1, pick = -1;

	if (state == ST_HOME || state == ST_TO_HOME ||
	    state == ST_SEARCH || state == ST_PAGE || !cur_ngames)
		return;
	if (state == ST_RETURN &&
	    t < R_CRT + stage_steps() + 0.1f + R_RISE) {
		/* the stage card shows the selected game's label, and
		 * the cache was freed when the game ran */
		if (games_label_state(cur_sys, sel_game) == 0)
			games_label_load(cur_sys, sel_game);
		return;
	}
	if (state == ST_LAUNCH &&
	    games_label_state(cur_sys, sel_game) == 0) {
		/* the stage card shows the selected game's label */
		games_label_load(cur_sys, sel_game);
		return;
	}
	if ((state == ST_TO_GAME || state == ST_LAUNCH) && t >= L_TXT)
		return;
	/* a Game page that is no carousel loads its own pictures, when its
	 * pick rests (listview.c) */
	if (!views_games_carousel() || !near_games(&i0, &i1))
		return;
	for (i = i0; i <= i1; i++) {
		float o = fabsf((float)i - gscroll);

		if (o < best && games_label_state(cur_sys, i) == 0) {
			best = o;
			pick = i;
		}
	}
	if (pick >= 0)
		games_label_load(cur_sys, pick);
}

/* --------------------------------------------------- the scene builders */

/* Every build_* function calls r3d_bbox() per item: the bbox rows drive
 * the dirty-row union. */

/* ------------------------------------------------ the endless carousel */

#define HOME_SLOTS	8	/* more than can be in view at once (4) */

void home_move(int steps)
{
	int n = games_nshown(), cur;

	if (n < 2)
		return;
	/* the target counts on from where the carousel is heading, so a
	 * second press during a move adds to it; sel_sys is the same place
	 * wrapped into the range of the systems */
	cur = (int)floorf(scroll_target + 0.5f) + steps;
	/* Never more than a loop away from where the carousel is: with a
	 * few systems five steps are more than a turn, which would spin it
	 * round, and a held button would run away from the scroll. The
	 * system it lands on stays the same (a whole turn is n steps). */
	while ((float)cur > scroll + (float)(n - 1))
		cur -= n;
	while ((float)cur < scroll - (float)(n - 1))
		cur += n;
	scroll_target = (float)cur;
	sel_sys = ((cur % n) + n) % n;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: home %+d: target %d, system %d of %d\n", steps,
		cur, sel_sys, n);
#endif
}

void home_settle(void)
{
	int n = games_nshown(), shift;

	if (n < 1 || scroll != scroll_target)
		return;
	if (scroll_target >= 0.0f && scroll_target < (float)n)
		return;
	shift = (int)floorf(scroll_target / (float)n) * n;
	scroll -= (float)shift;
	scroll_target -= (float)shift;
}

/* The places of the Home carousel that are in view: for each the shown
 * system and its offset from the centre (the scroll counts past the ends
 * of the list, so the system at the other end shows beside the first and
 * the last). A single system has no neighbours to repeat; with two, the
 * other one is on both sides. */
static int home_slots(int *sys, float *off, int cap)
{
	int n = games_nshown(), c = 0, k, k0, k1;

	if (n <= 0)
		return 0;
	if (n == 1) {
		sys[0] = 0;
		off[0] = -scroll;
		return fabsf(off[0]) < 1.75f ? 1 : 0;
	}
	k0 = (int)floorf(scroll - 1.75f);
	k1 = (int)ceilf(scroll + 1.75f);
	for (k = k0; k <= k1 && c < cap; k++) {
		float o = (float)k - scroll;

		if (fabsf(o) >= 1.75f)
			continue;	/* off the carousel: do not load it */
		sys[c] = ((k % n) + n) % n;
		off[c] = o;
		c++;
	}
	return c;
}

/* the Home carousel: the consoles, closed, no label picture */
int build_home(struct r3d_item *items, int cap)
{
	int nit = 0, j, ns, sys[HOME_SLOTS];
	float off[HOME_SLOTS];

	ns = home_slots(sys, off, HOME_SLOTS);
	for (j = 0; j < ns && nit < cap; j++) {
		int i = sys[j];
		float o = off[j], x, y, scale;
		struct x7_system *s;
		struct r3d_item *it;

		s = sys_model(i);
		if (!s)
			continue;
		it = &items[nit++];
		item_init(it);
		it->mesh = &s->console;
		it->cam = home_cam(i);
		home_slot(o, &x, &y, &scale);
		it->x = x;
		it->y = y;
		it->scale = scale;
		float_apply(it, o, y);
		r3d_bbox(it);
	}
	return nit;
}

/* how far the cartridges are off their places in a folder move: the
 * pages' own moves (views.c) as the carousels' transitions run them, an
 * opening page down and the new one from above, a closing one up and its
 * parent from below; 0 at rest */
static float folder_yoff(void)
{
	float t = (float)trans_t, k;

	if (state == ST_FOLDER_IN) {
		if (t < TO_GAME_IN)
			return (float)VIEWS_MOVE_LO * ease_in(t / TO_GAME_IN);
		k = ease_out((t - TO_GAME_IN) / (TO_GAME_END - TO_GAME_IN));
		return -(float)VIEWS_MOVE_LO * (1.0f - k);
	}
	if (state == ST_FOLDER_OUT) {
		if (t < TO_HOME_IN)
			return -(float)VIEWS_MOVE_LO * ease_in(t / TO_HOME_IN);
		k = ease_out((t - TO_HOME_IN) / (TO_HOME_END - TO_HOME_IN));
		return (float)VIEWS_MOVE_LO * (1.0f - k);
	}
	return 0.0f;
}

/* the Game carousel: the system's media, every game the same model with
 * its label picture (the built-in sunset when it is not cached yet) */
int build_game(struct r3d_item *items, int cap)
{
	struct x7_system *s = sys_model(cur_sys);
	int nit = 0, i, i0, i1, fold = state == ST_FOLDER_IN ||
					state == ST_FOLDER_OUT;
	float fdy = fold ? folder_yoff() : 0.0f;

	if (!s || !near_games(&i0, &i1))
		return 0;
	for (i = i0; i <= i1 && nit < cap; i++) {
		float o = (float)i - gscroll;
		struct r3d_item *it;

		if (fabsf(o) >= 1.75f)
			continue;
		it = &items[nit++];
		media_item(it, s, i, o);
		if (fold)
			it->y += fdy;
		else
			float_apply(it, o, it->y);
		r3d_bbox(it);
	}
	return nit;
}

/* Home -> Game: the consoles slide DOWN off the screen, the
 * centre one first, the sides 0.05 s later per unit of |o|; y += 200 lo px
 * (400 native) with ease-in over 0.35 s. An item that has finished is
 * off the screen and is not drawn. */
int build_home_off(struct r3d_item *items, int cap, float t)
{
	int nit = 0, j, ns, sys[HOME_SLOTS];
	float off[HOME_SLOTS];

	ns = home_slots(sys, off, HOME_SLOTS);
	for (j = 0; j < ns && nit < cap; j++) {
		int i = sys[j];
		float o = off[j], x, y, scale, p, yoff;
		struct x7_system *s;
		struct r3d_item *it;

		s = sys_model(i);
		if (!s)
			continue;
		p = clamp01((t - 0.05f * fminf(fabsf(o), 1.0f)) / 0.35f);
		if (p >= 1.0f)
			continue;
		yoff = 200.0f * ease_in(p);
		it = &items[nit++];
		item_init(it);
		it->mesh = &s->console;
		it->cam = home_cam(i);
		home_slot(o, &x, &y, &scale);
		it->x = x;
		it->y = y + yoff;
		it->scale = scale;
		r3d_bbox(it);
	}
	return nit;
}

/* Home -> Game: then the cartridges come down from above into
 * their slots: y starts at -200 lo px (400 native, fully above the top
 * edge at the start) and eases out to the slot over 0.35 s,
 * starting at t = 0.35. */
int build_game_off(struct r3d_item *items, int cap, float t)
{
	struct x7_system *s = sys_model(cur_sys);
	int nit = 0, i, i0, i1;

	if (!s || !near_games(&i0, &i1))
		return 0;
	for (i = i0; i <= i1 && nit < cap; i++) {
		float o = (float)i - gscroll, p;
		struct r3d_item *it;

		if (fabsf(o) >= 1.75f)
			continue;
		p = clamp01((t - 0.35f) / 0.35f);
		it = &items[nit++];
		media_item(it, s, i, o);
		it->y += -200.0f * (1.0f - ease_out(p));
		r3d_bbox(it);
	}
	return nit;
}
/* Game -> Home: the cartridges go up and out, ease-in over
 * 0.3 s (y -= 200 lo px, 400 native: fully above the top edge). */
int build_game_out(struct r3d_item *items, int cap, float t)
{
	struct x7_system *s = sys_model(cur_sys);
	int nit = 0, i, i0, i1;

	if (!s || !near_games(&i0, &i1))
		return 0;
	for (i = i0; i <= i1 && nit < cap; i++) {
		float o = (float)i - gscroll, yoff;
		struct r3d_item *it;

		if (fabsf(o) >= 1.75f)
			continue;
		yoff = -200.0f * ease_in(clamp01(t / 0.3f));
		if (yoff <= -200.0f)
			continue;	/* fully off the top */
		it = &items[nit++];
		media_item(it, s, i, o);
		it->y += yoff;
		r3d_bbox(it);
	}
	return nit;
}

/* Game -> Home: then the consoles rise back from below, the
 * sides first and the centre last (the Home -> Game delay mirrored),
 * ease-out over 0.35 s starting at t = 0.3. */
int build_home_off2(struct r3d_item *items, int cap, float t)
{
	int nit = 0, j, ns, sys[HOME_SLOTS];
	float off[HOME_SLOTS];

	ns = home_slots(sys, off, HOME_SLOTS);
	for (j = 0; j < ns && nit < cap; j++) {
		int i = sys[j];
		float o = off[j], x, y, scale, p, yoff;
		struct x7_system *s;
		struct r3d_item *it;

		s = sys_model(i);
		if (!s)
			continue;
		p = clamp01((t - 0.3f -
			     0.05f * (1.0f - fminf(fabsf(o), 1.0f))) /
			    0.35f);
		if (p <= 0.0f)
			continue;	/* still below the screen */
		yoff = 200.0f * (1.0f - ease_out(p));
		it = &items[nit++];
		item_init(it);
		it->mesh = &s->console;
		it->cam = home_cam(i);
		home_slot(o, &x, &y, &scale);
		it->x = x;
		it->y = y + yoff;
		it->scale = scale;
		r3d_bbox(it);
	}
	return nit;
}

/* the launch stage: the console rises from below, the media
 * drops onto it from DROP_CM up (console space), the system's steps run,
 * then the CRT turns off; on the return everything runs backwards and the
 * game carousel comes back. */
#define STAGE_X		160.0f	/* the stage's centre, lo px */
#define STAGE_Y		125.0f
/* the media's height above path[0], cm: the SAME on the launch drop and
 * the return rise. The rise must clear the TOP of the screen on its own,
 * also for a model with a tall stack (the fit scale drops to ~3.75 lo/cm
 * there), hence 90 cm. */
#define DROP_CM		90.0f
#define RISE_PX		200.0f	/* the console's rise/slide, lo px */

/* The cartridge's sounds, once each per launch and per return: on the
 * launch it slides as it starts to drop and clicks as the steps seat it;
 * on the return it clicks as it comes loose and slides as it rises out.
 * Reduce motion Max has no stage, and no sound for one. */
static void stage_sounds(float t)
{
	static int st = -1, slid, clicked;

	if (state != st) {
		st = state;
		slid = clicked = 0;
	}
	if (motion_level() == MOTION_MAX)
		return;
	if (state == ST_LAUNCH) {
		if (!slid && t >= L_DROP0) {
			slid = 1;
			sfx_play(SFX_SLIDE);
		}
		if (!clicked && t >= L_STEPS0 + stage_steps()) {
			clicked = 1;
			sfx_play(SFX_CLICK);
		}
	} else if (state == ST_RETURN) {
		if (!clicked && t >= R_CRT) {
			clicked = 1;
			sfx_play(SFX_CLICK);
		}
		if (!slid && t >= R_CRT + stage_steps()) {
			slid = 1;
			sfx_play(SFX_SLIDE);
		}
	}
}

int build_stage(struct r3d_item *items, int cap, float t, int *crt)
{
	int ss = stage_sys();
	/* the page's own model is what its carousel falls back to */
	struct x7_system *s = sys_model(ss), *ps = sys_model(cur_sys);
	/* static: the items keep these pointers until r3d_draw(), which
	 * runs after build_stage() has returned */
	static struct x7_pose pose;
	static float open[8];
	int nit = 0, i, console_vis = 1, media_vis = 1;
	int i0 = 0, i1 = -1;	/* the carousel's games near the view */
	float step_t = 0, yoff = 0;

#ifdef X7_HEADLESS
	static int start_logged, step1_logged, start_state = -1;

	if (state != start_state) {
		start_state = state;
		start_logged = 0;
		step1_logged = 0;
	}
#endif
	memset(open, 0, sizeof(open));	/* the console starts closed */
	*crt = 0;
	if (!s)
		return 0;
	stage_sounds(t);

	if (state == ST_LAUNCH) {
		/* 1. the game carousel leaves: the sides slide out (x +-200
		 * lo px, 400 native), the selected one lifts up
		 * (OUT_Y), ease-in over L_TXT s */
		float p = ease_in(clamp01(t / L_TXT));

		/* From the Game Switcher: the one cartridge it slid in lifts
		 * from where it ended (scenes_cart_item), on a list view too -
		 * there are no neighbours to slide out, and none may appear */
		if (t < L_TXT && launch_from_switcher()) {
			/* no model for it: nothing lifts, and nothing else
			 * may stand in for it */
			if (nit < cap &&
			    !scenes_cart_item(&items[nit], cur_sys, sel_game)) {
				struct r3d_item *it = &items[nit++];

				it->y += OUT_Y * p;
#ifdef X7_HEADLESS
				if (!start_logged)
					fprintf(stderr, "x7fe: stage cart start "
						"x=%.1f y=%.1f s=%.3f t=%.3f\n",
						(double)it->x, (double)it->y,
						(double)it->scale, (double)t);
				start_logged = 1;
#endif
				r3d_bbox(it);
			}
		/* a Game page that is no carousel (a list) is gone at once:
		 * the stage plays alone */
		} else if (t < L_TXT && views_games_carousel() && ps &&
			   near_games(&i0, &i1)) {
			for (i = i0; i <= i1 && nit < cap; i++) {
				float o = (float)i - gscroll;
				struct r3d_item *it;

				if (fabsf(o) >= 1.75f)
					continue;
				it = &items[nit++];
				media_item(it, ps, i, o);
				if (i == sel_game) {
					it->y += OUT_Y * p;
					float_bob(it, o);	/* keeps floating */
#ifdef X7_HEADLESS
					/* where the launch starts: the
					 * Game Switcher's pick must end
					 * there (its "cart end") */
					if (!start_logged)
						fprintf(stderr, "x7fe: stage cart "
							"start x=%.1f y=%.1f s=%.3f "
							"t=%.3f\n", (double)it->x,
							(double)it->y,
							(double)it->scale, (double)t);
					start_logged = 1;
#endif
				} else {
					it->x += side_of(o) * OUT_X * p;
				}
				r3d_bbox(it);
			}
		}
#ifdef X7_HEADLESS
		/* the test build: how many cartridges step 1 shows on the
		 * launch's first frame (from the Game Switcher: its one) */
		if (!step1_logged)
			fprintf(stderr, "x7fe: stage step1 items=%d switcher=%d\n",
				nit, launch_from_switcher());
		step1_logged = 1;
#endif
		/* 2. the console rises from below into the stage: +200 -> 0
		 * lo px, ease-out, 0.15..0.60 */
		if (t < L_RISE0) {
			yoff = RISE_PX;
		} else if (t < L_RISE0 + L_RISE) {
			yoff = RISE_PX *
				(1.0f - ease_out((t - L_RISE0) / L_RISE));
		}
		if (yoff >= RISE_PX)
			console_vis = 0;
		/* 3. the media drops from path[0] + DROP_CM to path[0],
		 * ease-out, 0.20..0.65 (it ends when the steps start);
		 * hidden before that */
		if (t < L_DROP0) {
			media_vis = 0;
		} else {
			x7s_state(s, 0, &pose, open);
			if (t < L_DROP0 + L_DROP)
				pose.pos[1] += DROP_CM *
					(1.0f - ease_out((t - L_DROP0) / L_DROP));
		}
		/* 4. the steps run from 0.65 over the system's total time */
		if (t >= L_STEPS0) {
			step_t = clamp01((t - L_STEPS0) / stage_steps());
			x7s_state(s, step_t, &pose, open);
		}
		/* 6. the CRT turns off over the last 0.40 s (not with
		 * Reduce motion Mild) */
		if (stage_crt() > 0 &&
		    t >= L_STEPS0 + stage_hold() + stage_steps())
			*crt = 1;
	} else {
		/* ST_RETURN, in order: */
		float t1 = R_CRT + stage_steps();	/* the steps end */

		/* 1. the CRT turns on over 0.30 s on the stage with the
		 * media seated (steps t = 1); Mild starts after it */
		if (t < R_CRT && motion_level() != MOTION_MILD)
			*crt = 1;
		/* 2. the steps run backwards, 1 -> 0, over the total time */
		step_t = 1.0f - clamp01((t - R_CRT) / stage_steps());
		x7s_state(s, step_t, &pose, open);
		/* 3. the media rises off the top on its own (ease-out,
		 * 0.40, DROP_CM clears the screen for every model)
		 * while the console slides down off the bottom (starts
		 * 0.1 later, ease-in, 0.40) */
		if (t >= t1) {
			pose.pos[1] += DROP_CM *
				ease_out(clamp01((t - t1) / R_RISE));
		}
		if (t >= t1 + 0.1f)
			yoff = RISE_PX * ease_in(clamp01((t - t1 - 0.1f) /
							 R_RISE));
		if (yoff >= RISE_PX)
			console_vis = 0;
		/* 4. the game carousel comes back: the selected cartridge
		 * drops from the top into the centre slot, the sides slide in
		 * from the sides (ease-out, 0.40), once the console is gone -
		 * not on the way back to the Game Switcher or to Home, which
		 * arrive there instead (the stage's last frame may already be
		 * past that moment) */
		if (t >= t1 + 0.1f + R_RISE && nit + 4 <= cap &&
		    views_games_carousel() && launch_to_page()) {
			float p = ease_out(clamp01((t - t1 - 0.1f - R_RISE) /
						   R_CAR));

			if (ps)
				near_games(&i0, &i1);	/* none: i0 > i1 stays */
			for (i = i0; i <= i1 && nit < cap; i++) {
				float o = (float)i - gscroll;
				struct r3d_item *it;

				if (fabsf(o) >= 1.75f)
					continue;
				it = &items[nit++];
				media_item(it, ps, i, o);
				if (i == sel_game)
					it->y += OUT_Y * (1.0f - p);
				else
					it->x += side_of(o) * OUT_X *
						 (1.0f - p);
				r3d_bbox(it);
			}
			console_vis = 0;	/* the carousel takes the screen */
			media_vis = 0;
		}
	}

	if (console_vis && nit < cap) {
		struct r3d_item *it = &items[nit++];

		item_init(it);
		it->mesh = &s->console;
		it->cam = launch_cam(ss);
		it->x = STAGE_X;
		it->y = STAGE_Y + yoff;
		it->scale = 1.0f;
		it->parts = s->part;
		it->open = open;
		it->nparts = s->nparts;
		r3d_bbox(it);
	}
	if (media_vis && nit < cap) {
		struct r3d_item *it = &items[nit++];

		item_init(it);
		it->mesh = &s->media;
		it->cam = launch_cam(ss);
		it->x = STAGE_X;
		/* on the launch the media rides the rising console; on the
		 * return it rises off the top on its own */
		it->y = STAGE_Y + (state == ST_LAUNCH ? yoff : 0);
		it->scale = 1.0f;
		item_color(it, cur_sys, sel_game);
		it->tex = games_label(cur_sys, sel_game, &it->tw, &it->th);
		if (!it->tex)
			it->tex = r3d_default_label(&it->tw, &it->th);
		it->pose = &pose;
		r3d_bbox(it);
		if (it->bbox[1] >= it->bbox[3] || it->bbox[0] >= it->bbox[2])
			nit--;	/* fully off the screen: nothing to draw */
	}
	return nit;
}
/* ------------------------------------------------ the CRT effect timing */

/* on the launch the CRT turns off over the last L_CRT seconds
 * of the stage; on the return it turns on over the first R_CRT seconds
 * (gfx_crt() reverses the phases itself when off == 0) */
float crt_frac(float t, int st)
{
	if (st == ST_LAUNCH)
		return clamp01((t - (L_STEPS0 + L_HOLD + stage_steps())) /
			      L_CRT);
	return clamp01(t / R_CRT);
}
