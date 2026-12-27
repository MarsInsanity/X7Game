// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * egg - About's Easter egg, see egg.h. The R36S is the settings model
 * (setmodel.h) on a shelf (shelf.h); its face is a picture on the model's
 * screen (the "image" material), drawn again when its mood changes. The
 * mini-game is flat, drawn whole every step, 30 steps a second.
 *
 * Right to left (docs/RTL-PLAN.md 1.3, 2.4) only its UI mirrors: the
 * game-over panel. The R36S on its shelf and its speech bubbles (tied to
 * the scene; their text right-aligns itself), and Charge Hop whole - the
 * playfield, the stacks coming from the right, the player, the bolts and
 * the HUD (battery, score, best) - are game art: they stay as they are,
 * as an emulated game does. The title page is centred, its rules a
 * symmetric box whose paragraphs align by their own direction.
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "egg.h"
#include "games.h"
#include "gfx.h"
#include "handheld.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "frameclock.h"
#include "mirror.h"
#include "motion.h"
#include "page.h"
#include "r3d.h"
#include "setmodel.h"
#include "sfx.h"
#include "shelf.h"
#include "sysconf.h"
#include "theme.h"
#include "toast.h"
#include "views.h"

#define MODEL_FILE	"/usr/share/x7game/frontend/models/settings/r36s.x7m"
#define SC_EGG_BEST	"egg_best"	/* the mini-game's best score */
#define SCENE_Y		37	/* the shelf from screen row 74 down */
#define FACE_W		128	/* the face on the screen, 4:3 as it is */
#define FACE_H		96
#define TO_PLAY		10	/* punches before it gives in */
#define STEP_MS		33	/* 30 steps a second */
#define SAY_MS		2200	/* a bubble stays */
#define CALM_MS		3000	/* left alone this long, it recovers */
#define MOOD_MS		700	/* one face a step better, every */

enum { PH_PUNCH, PH_TITLE, PH_PLAY, PH_OVER };

/* the faces, drawn as strokes like the emoticons they are:
 * (^‿^) (-_-) (>_<) (ᵕ︵ᵕ) (T_T); a punch one step down the list */
enum { F_SMILE, F_NEUTRAL, F_WORRIED, F_SAD, F_CRY };
#define TEAR_MS		200	/* a step of the tears' drip */
#define TEAR_STEPS	6
#define OVER_MS		900	/* the crash's face, then the panel */

/* who says what: the first punch, the player's answer, the reply, then
 * the tenth punch */
static const char *const lines[] = {
	NULL,
	N_("Ow! What was that for?"),
	N_("I want to play a game!"),
	N_("Not right now!"),
	N_("Ok! Fine!"),
};

static struct {
	int phase;
	long long last;		/* the clock of the last step */
	/* the punching */
	int punches, mood, line;
	long long line_until, calm_at;
	float theta, spin;	/* the rock, radians and per second */
	/* the face on the model */
	int face_kind;
	int tear;		/* the drip's step shown */
} E;

/* ------------------------------------------------------------ the game */

#define G_TOP		70	/* the shelf above */
#define G_FLOOR		440	/* the shelf below */
#define G_PX		170	/* the R36S's x (its centre) */
#define G_PW		40
#define G_PH		60
#define G_STACK_W	70
#define G_NSTACK	4
#define G_GRAVITY	1500.0f	/* px/s^2 */
#define G_HOP		(-430.0f)	/* px/s, the hop */
#define G_FALL_MAX	620.0f
#define G_HOP_COST	6.0f	/* battery a hop takes, % */
#define G_BOLT		35.0f	/* and a bolt gives */

static struct {
	float y, vy, battery, speed;
	int score, best, new_best, started, sel;
	struct {
		float x, gap, gap_h;
		int bolt, passed, col;
	} st[G_NSTACK];
	uint32_t rng;
	long long over_at;
	int panel;		/* the game-over panel is up (after the face) */
} G;

/* ------------------------------------------------------------ memory */

static struct x7m *rm;
static int rm_shell = -1;	/* the shell rm was built in */
static struct x7_mesh rest;		/* the shell at rest, posed */
static struct x7_vert *rv, *pv;		/* rest and rocked vertices */
static struct x7_mesh now_mesh;
static uint16_t *face;			/* FACE_W x FACE_H */
static int face_done = -1;		/* the face it holds */
static struct shelf esh;
static int esh_key = -1;

static uint16_t page_bg(void)
{
	return theme_is_dark() ? C_BG : RGB(0xE6, 0xE8, 0xEE);
}

static uint32_t rnd(void)
{
	uint32_t x = G.rng ? G.rng : 2463534242u;

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	G.rng = x;
	return x;
}

/* ------------------------------------------------------------ the faces */

/* n points of an arc around (cx, cy) from angle a0 to a1 (degrees,
 * y down: 90 is straight below), its radius wobbling by wob */
static int arc(float *p, int n, float cx, float cy, float r, float a0,
	       float a1, float wob)
{
	int i;

	for (i = 0; i < n; i++) {
		float a = (a0 + (a1 - a0) * (float)i / (float)(n - 1)) *
			  (float)M_PI / 180.0f;
		float rr = r + wob * sinf(6 * a);

		p[2 * i] = cx + rr * cosf(a);
		p[2 * i + 1] = cy + rr * sinf(a);
	}
	return n;
}

/* the face of kind k at (x, y), s times FACE_W x FACE_H (its own
 * screen); tear is the drip's step. Strokes only, one ink; below half
 * size (the game's sprite) the lines are thicker and the shapes bigger
 * so they still read. */
static void face_paint(int x, int y, float s, int k, int tear)
{
	uint16_t lcd = RGB(0xE4, 0xF3, 0xEE), ink = RGB(0x2A, 0x2F, 0x3A);
	uint16_t blue = RGB(0x6E, 0xC6, 0xF0);
	int small = s < 0.5f;
	float W = small ? 1.7f : 4.5f * s;	/* ~3 px on the model */
	float g = small ? 1.35f : 1;		/* the shapes' growth */
	float cx = (float)x + FACE_W * s / 2, ey = (float)y + 38 * s;
	float my = (float)y + 66 * s, e9 = 9 * s * g;
	float v[2 * 24];
	int i, n;

	/* rtl: placed - game art, at the scene's or the game's own place:
	 * never mirrored */
#define S(v)	((v) * s * g)
	gfx_fill(x, y, (int)(FACE_W * s), (int)(FACE_H * s), lcd);
	/* the eyes, left then right (d: the side, for the mirrored ones) */
	for (i = -1; i <= 1; i += 2) {
		float e = cx + (float)i * 27 * s, d = (float)i;

		switch (k) {
		case F_SMILE:		/* ^ */
			n = arc(v, 9, e, ey + S(5), e9, 205, 335, 0);
			gfx_stroke(v, n, W, ink);
			break;
		case F_NEUTRAL:		/* - */
			v[0] = e - e9;
			v[1] = ey;
			v[2] = e + e9;
			v[3] = ey;
			gfx_stroke(v, 2, W, ink);
			break;
		case F_WORRIED:		/* > on the left, < on the right */
			v[0] = e + d * S(7);
			v[1] = ey - S(7);
			v[2] = e - d * S(6);
			v[3] = ey;
			v[4] = e + d * S(7);
			v[5] = ey + S(7);
			gfx_stroke(v, 3, W, ink);
			break;
		case F_SAD:		/* a drooping cup */
			n = arc(v, 9, e, ey - S(5), e9, 25, 155, 0);
			gfx_stroke(v, n, W, ink);
			break;
		case F_CRY:		/* T, a tear running under it */
			v[0] = e - S(10);
			v[1] = ey - S(6);
			v[2] = e + S(10);
			v[3] = ey - S(6);
			gfx_stroke(v, 2, W, ink);
			v[0] = e;
			v[1] = ey - S(6);
			v[2] = e;
			v[3] = ey + S(6);
			gfx_stroke(v, 2, W, ink);
			/* the tear running down, a drop at its end */
			v[0] = e + d * S(7);
			v[1] = ey + S(10);
			v[2] = v[0];
			v[3] = ey + S(small ? 22 : 16 + 4 * tear);
			gfx_stroke(v, 2, W * 0.8f, blue);
			if (!small)
				gfx_stroke(v + 2, 1, W * 1.5f, blue);
			break;
		}
	}
	/* the mouth */
	switch (k) {
	case F_SMILE:			/* ‿ */
		n = arc(v, 9, cx, my - S(10), S(10), 30, 150, 0);
		break;
	case F_NEUTRAL:			/* _ */
		v[0] = cx - S(10);
		v[1] = my;
		v[2] = cx + S(10);
		v[3] = my;
		n = 2;
		break;
	case F_WORRIED:			/* a little wave */
		for (n = 0; n < 13; n++) {
			v[2 * n] = cx + S(-12 + 2 * n);
			v[2 * n + 1] = my + S(2.5f) * sinf((float)n * 0.8f);
		}
		break;
	case F_SAD:			/* ︵ */
		n = arc(v, 9, cx, my + S(8), S(10), 210, 330, 0);
		break;
	default:			/* ︵, wobbling */
		n = arc(v, 15, cx, my + S(9), S(11), 200, 340, S(1.2f));
		break;
	}
	gfx_stroke(v, n, W, ink);
#undef S
}

/* the face k painted into dst (FACE_W x FACE_H, RGB565), off screen; 0 ok */
static int face_to(uint16_t *dst, int k, int tear)
{
	uint16_t (*save)[640] = gfx_hi, *tmp;
	int c[4], y;

	/* rtl: placed - the model's screen picture, drawn off screen */
	tmp = malloc(640 * FACE_H * sizeof(*tmp));
	if (!tmp)
		return -1;
	gfx_get_clip(&c[0], &c[1], &c[2], &c[3]);
	gfx_hi = (uint16_t (*)[640])tmp;
	gfx_set_clip(0, 0, FACE_W, FACE_H);
	face_paint(0, 0, 1, k, tear);
	gfx_hi = save;
	gfx_set_clip(c[0], c[1], c[2], c[3]);
	for (y = 0; y < FACE_H; y++)
		memcpy(dst + y * FACE_W, tmp + y * 640,
		       FACE_W * sizeof(*dst));
	free(tmp);
	return 0;
}

int egg_face_picture(uint16_t *dst, int w, int h)
{
	/* the smile, as the title and the first punch show it */
	if (w != FACE_W || h != FACE_H)
		return -1;
	return face_to(dst, F_SMILE, 0);
}

/* the face as the model's screen picture */
static void face_make(int k, int tear)
{
	if (face_done == k * TEAR_STEPS + tear && face)
		return;
	if (!face)
		face = malloc(FACE_W * FACE_H * sizeof(*face));
	if (!face || face_to(face, k, tear))
		return;
	face_done = k * TEAR_STEPS + tear;
#ifdef X7_HEADLESS
	if (!tear)
		fprintf(stderr, "x7fe: egg face model=%d\n", k);
#endif
}

/* ------------------------------------------------------------ the model */

static int model_ready(void)
{
	char path[600];
	struct x7_mesh out;
	float yaw = -20.0f * (float)M_PI / 180.0f, lo = 1e30f;
	int i, k;

	/* the handheld colour changed since (Customization > Colors): the
	 * model is made again in it */
	if (rm && rm_shell != handheld_current())
		egg_release();
	if (rm)
		return 0;
	path_of(path, sizeof(path), MODEL_FILE);
	rm = x7m_load(path);
	rm_shell = handheld_current();
	if (!rm || handheld_shell(rm, rm_shell, &out)) {
		x7m_free(rm);
		rm = NULL;
		return -1;
	}
	rv = malloc((size_t)out.nverts * sizeof(*rv));
	pv = malloc((size_t)out.nverts * sizeof(*pv));
	if (!rv || !pv) {
		egg_release();
		return -1;
	}
	/* turned a little to its right, standing on y = 0 */
	for (i = 0; i < out.nverts; i++) {
		float x = out.v[i].p[0], z = out.v[i].p[2];

		rv[i].p[0] = x * cosf(yaw) + z * sinf(yaw);
		rv[i].p[1] = out.v[i].p[1];
		rv[i].p[2] = -x * sinf(yaw) + z * cosf(yaw);
		rv[i].part = 0xFF;
		if (rv[i].p[1] < lo)
			lo = rv[i].p[1];
	}
	rest = out;
	rest.v = rv;
	for (k = 0; k < 3; k++) {
		rest.bmin[k] = 1e30f;
		rest.bmax[k] = -1e30f;
	}
	for (i = 0; i < out.nverts; i++) {
		rv[i].p[1] -= lo;
		for (k = 0; k < 3; k++) {
			rest.bmin[k] = fminf(rest.bmin[k], rv[i].p[k]);
			rest.bmax[k] = fmaxf(rest.bmax[k], rv[i].p[k]);
		}
	}
	now_mesh = rest;
	now_mesh.v = pv;
	return 0;
}

/* the shelf for the look */
static int scene_ready(void)
{
	struct shelf_look look;
	const struct x7_mesh *m = &rest;
	float *pts;
	/* the picture holds the palette's colours and the shell's */
	int key = theme_key() * HANDHELD_N + rm_shell, i;

	if (esh_key == key && esh.pic[0])
		return 0;
	memset(&look, 0, sizeof(look));
	if (theme_is_dark()) {
		look.top[0] = 0x3A;
		look.top[1] = 0x3D;
		look.top[2] = 0x48;
		look.edge_lift = 0.25f;
		look.face = 0.45f;
	} else {
		look.top[0] = 0xF0;
		look.top[1] = 0xF2;
		look.top[2] = 0xF6;
		look.edge_lift = 0.45f;
		look.face = 0.84f;
	}
	look.page = page_bg();
	pts = malloc((size_t)rest.nverts * 3 * sizeof(float));
	if (!pts)
		return -1;
	for (i = 0; i < rest.nverts; i++) {
		pts[3 * i] = rv[i].p[0];
		pts[3 * i + 1] = rv[i].p[1];
		pts[3 * i + 2] = rv[i].p[2];
	}
	shelf_setup(&esh, pts, rest.nverts, 12, 0.24f, 0, SCENE_Y, 320, 0, 0,
		    &look);
	free(pts);
	if (shelf_build(&esh, &m, 1, NULL, NULL, 0))
		return -1;
	esh_key = key;
	return 0;
}

/* the model rocked by E.theta about its base (back is negative) */
static void rock(void)
{
	float c = cosf(E.theta), s = sinf(E.theta);
	int i;

	for (i = 0; i < rest.nverts; i++) {
		float y = rv[i].p[1], z = rv[i].p[2];

		pv[i].p[0] = rv[i].p[0];
		pv[i].p[1] = y * c - z * s;
		pv[i].p[2] = y * s + z * c;
		pv[i].part = 0xFF;
	}
}

/* ------------------------------------------------------------ bubbles */

/* a speech bubble with its text, its tail towards (tx, ty) */
static void bubble(int x, int y, int tx, int ty, const char *s)
{
	int w = 250, n = gfx_text_nlines(16, w - 24, s), h = 22 * n + 18;
	int i, wide = 0;
	const char *p = s, *next;
	float tail[6], in[6];

	/* rtl: placed - tied to the 3D scene, whose speakers do not move;
	 * gfx_text_para() right-aligns a right-to-left text in it */
	/* as wide as its longest line */
	for (i = 0; i < n && *p; i++) {
		char line[200];
		size_t len = gfx_text_line(16, w - 24, p, &next);

		snprintf(line, sizeof(line), "%.*s", (int)len, p);
		if (gfx_text_width(16, line) > wide)
			wide = gfx_text_width(16, line);
		p = next;
	}
	w = wide + 26;
	if (x + w > 630)
		x = 630 - w;
	/* a short tail (at most 16 px) towards the speaker: out of the
	 * left side towards a speaker at the left, else out of the bottom */
	if (tx < x) {
		float t[6] = { (float)x, (float)(y + 10), (float)x,
			       (float)(y + 24), (float)(x - 12), (float)(y + 26) };
		memcpy(tail, t, sizeof(t));
	} else {
		float t[6] = { (float)(x + 16), (float)(y + h), (float)(x + 30),
			       (float)(y + h), (float)(x + 12), (float)(y + h + 12) };
		memcpy(tail, t, sizeof(t));
	}
	(void)ty;
	gfx_round_rect(x - 2, y - 2, w + 4, h + 4, 14, C_BORDER);
	gfx_triangle(tail, C_BORDER);
	gfx_round_rect(x, y, w, h, 12, C_PANEL);
	/* the tail's inside, the panel's colour, joined to the bubble */
	memcpy(in, tail, sizeof(in));
	for (i = 0; i < 3; i++) {
		in[2 * i] += tx < x ? 2.0f : 0;
		in[2 * i + 1] -= tx < x ? 0 : 2.0f;
	}
	gfx_triangle(in, C_PANEL);
	gfx_text_para(x + 13, y + 9, 16, 22, w - 24, C_INK, s);
}

/* ------------------------------------------------------------ the game */

static void stack_new(int i, float x)
{
	float gh = 150 - (float)G.score * 1.5f;
	float room;

	if (gh < 120)
		gh = 120;
	room = (float)(G_FLOOR - G_TOP) - gh - 60;
	G.st[i].x = x;
	G.st[i].gap_h = gh;
	G.st[i].gap = (float)G_TOP + 30 + (float)(rnd() % 1000) / 1000.0f *
		      room;
	G.st[i].bolt = rnd() % 100 < 45;
	G.st[i].passed = 0;
	G.st[i].col = (int)(rnd() % 6);
}

static void game_new(void)
{
	int i;

	memset(&G.st, 0, sizeof(G.st));
	G.y = (float)(G_TOP + G_FLOOR) / 2;
	G.vy = 0;
	G.battery = 100;
	G.speed = 150;
	G.score = 0;
	G.new_best = 0;
	G.started = 0;
	G.sel = 0;
	G.best = sysconf_get_int(SC_EGG_BEST, 0);
#ifdef X7_HEADLESS
	{
		/* the test build plays the same stacks every time */
		const char *e = getenv("X7FE_EGG_SEED");

		G.rng = e ? (uint32_t)strtoul(e, NULL, 10) : 12345u;
	}
#else
	G.rng = (uint32_t)time(NULL) * 2654435761u;
#endif
	for (i = 0; i < G_NSTACK; i++)
		stack_new(i, 640 + 230.0f * (float)i);
	E.phase = PH_PLAY;
}

static void game_over(void)
{
	sfx_play(SFX_CRASH);
	E.phase = PH_OVER;
	G.sel = 0;
	G.panel = 0;
	G.over_at = now_ms();
	if (G.score > G.best) {
		G.best = G.score;
		G.new_best = 1;
		sysconf_set_int(SC_EGG_BEST, G.best);
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: egg crash score=%d best=%d\n", G.score,
		G.best);
#endif
}

static void hop(void)
{
	if (!G.started)
		G.started = 1;
	if (G.battery < G_HOP_COST)
		return;		/* flat: it can only glide down */
	G.battery -= G_HOP_COST;
	G.vy = G_HOP;
	sfx_play(SFX_HOP);
}

/* one step of 1/30 s */
static void game_step(void)
{
	float dt = STEP_MS / 1000.0f, top, bot, l, r;
	int i;

	if (!G.started)
		return;		/* it waits for the first hop */
#ifdef X7_HEADLESS
	{
		/* the test build can play itself: a hop whenever it falls
		 * below the middle of the next gap */
		static int autop = -1, stop;

		if (autop < 0) {
			const char *e = getenv("X7FE_EGG_STOP");

			autop = getenv("X7FE_EGG_AUTO") != NULL;
			/* and lets go at this score: a crash on cue */
			stop = e ? atoi(e) : 0;
		}
		if (autop && (!stop || G.score < stop)) {
			float aim = (float)(G_TOP + G_FLOOR) / 2, nx = 1e9f;

			for (i = 0; i < G_NSTACK; i++)
				if (G.st[i].x + G_STACK_W > G_PX - G_PW / 2 &&
				    G.st[i].x < nx) {
					nx = G.st[i].x;
					aim = G.st[i].gap + G.st[i].gap_h / 2;
				}
			if (G.vy > 0 && G.y > aim + 12)
				hop();
		}
	}
#endif
	G.vy += G_GRAVITY * dt;
	if (G.vy > G_FALL_MAX)
		G.vy = G_FALL_MAX;
	G.y += G.vy * dt;
	G.speed = 150 + (float)G.score * 6;
	if (G.speed > 230)
		G.speed = 230;
	top = G.y - G_PH / 2 + 5;
	bot = G.y + G_PH / 2 - 5;
	l = G_PX - G_PW / 2 + 5;
	r = G_PX + G_PW / 2 - 5;
	if (top < G_TOP || bot > G_FLOOR) {
		game_over();
		return;
	}
	for (i = 0; i < G_NSTACK; i++) {
		float sx = G.st[i].x;

		G.st[i].x -= G.speed * dt;
		sx = G.st[i].x;
		/* into a stack */
		if (r > sx && l < sx + G_STACK_W &&
		    (top < G.st[i].gap || bot > G.st[i].gap + G.st[i].gap_h)) {
			game_over();
			return;
		}
		/* a bolt in its gap */
		if (G.st[i].bolt) {
			float bx = sx + G_STACK_W / 2, by = G.st[i].gap +
							  G.st[i].gap_h / 2;

			if (fabsf(bx - G_PX) < 26 && fabsf(by - G.y) < 34) {
				G.st[i].bolt = 0;
				G.battery += G_BOLT;
				if (G.battery > 100)
					G.battery = 100;
				sfx_play(SFX_SCORE);
#ifdef X7_HEADLESS
				fprintf(stderr, "x7fe: egg bolt battery=%d\n",
					(int)G.battery);
#endif
			}
		}
		if (!G.st[i].passed && sx + G_STACK_W < l) {
			G.st[i].passed = 1;
			G.score++;
			sfx_play(SFX_SCORE);
		}
		/* gone at the left: in again at the right */
		if (sx + G_STACK_W < 0) {
			float far = 0;
			int k;

			for (k = 0; k < G_NSTACK; k++)
				if (G.st[k].x > far)
					far = G.st[k].x;
			stack_new(i, far + 230);
		}
	}
}

/* the face the R36S makes in the game */
static int game_face(void)
{
	int i;

	if (E.phase == PH_OVER)
		return F_CRY;
	if (E.phase != PH_PLAY)
		return F_SMILE;		/* the title: no game yet */
	if (G.battery < 20)
		return F_WORRIED;
	for (i = 0; i < G_NSTACK; i++) {
		float d = G.st[i].x - (G_PX + G_PW / 2);

		/* a stack close ahead, and not lined up with its gap */
		if (d > -G_STACK_W && d < 90 &&
		    (G.y - G_PH / 2 < G.st[i].gap + 6 ||
		     G.y + G_PH / 2 > G.st[i].gap + G.st[i].gap_h - 6))
			return F_WORRIED;
	}
	return F_SMILE;
}

/* the cartridge colours of the storage bar */
static uint16_t cart_col(int i)
{
	static const uint8_t c[6][3] = {
		{ 0xF7, 0xCB, 0x31 }, { 0xF7, 0x92, 0x39 }, { 0xEF, 0x49, 0x4A },
		{ 0xC6, 0x4D, 0xDE }, { 0x39, 0x7D, 0xF7 }, { 0x42, 0xD3, 0x7B },
	};

	return RGB(c[i % 6][0], c[i % 6][1], c[i % 6][2]);
}

/* a stack of cartridges from y0 to y1 */
static void stack_draw(int x, int y0, int y1, int col)
{
	uint16_t shell = theme_is_dark() ? RGB(0x5A, 0x5D, 0x6B) :
					   RGB(0x9A, 0x9C, 0xA6);
	int y;

	/* rtl: placed - Charge Hop's playfield: game art, never mirrored */
	for (y = y1; y > y0; y -= 24) {
		int top = y - 22 > y0 ? y - 22 : y0;

		if (y - top < 4)
			break;
		gfx_round_rect(x, top, G_STACK_W, y - top, 4, shell);
		gfx_round_rect(x + 8, top + 4, G_STACK_W - 16,
			       y - top - 8 > 2 ? y - top - 8 : 2, 2,
			       cart_col(col + (y / 24)));
	}
}

/* the R36S, flat, its face on its screen */
static void player_draw(int cx, int cy)
{
	uint16_t body = handheld_color(handheld_current());
	uint16_t dark = RGB(0x2A, 0x2B, 0x33);
	int x = cx - G_PW / 2, y = cy - G_PH / 2;

	/* rtl: placed - the game's sprite: game art, never mirrored */
	gfx_round_rect(x, y, G_PW, G_PH, 7, body);
	face_paint(x + 5, y + 5, 30.0f / FACE_W, game_face(), 0);
#ifdef X7_HEADLESS
	{
		static int last = -1;

		if (game_face() != last) {
			last = game_face();
			fprintf(stderr, "x7fe: egg face game=%d t=%lld\n", last,
				now_ms());
		}
	}
#endif
	/* the D-pad and the buttons */
	gfx_fill(x + 7, y + 38, 10, 3, dark);
	gfx_fill(x + 10, y + 35, 4, 10, dark);
	gfx_circle((float)x + 30, (float)y + 37, 2.5f, dark);
	gfx_circle((float)x + 30, (float)y + 45, 2.5f, dark);
	gfx_circle((float)x + 26, (float)y + 41, 2.5f, dark);
	gfx_circle((float)x + 34, (float)y + 41, 2.5f, dark);
}

static void bolt_draw(float x, float y)
{
	uint16_t yel = RGB(0xFF, 0xD2, 0x3C);
	float a[6] = { x + 4, y - 14, x - 7, y + 2, x + 1, y + 2 };
	float b[6] = { x - 1, y - 2, x + 7, y - 2, x - 4, y + 14 };

	/* rtl: placed - Charge Hop's playfield: game art, never mirrored */
	gfx_ring(x, y, 15, 2, RGB(0xFF, 0xEC, 0xA0));
	gfx_triangle(a, yel);
	gfx_triangle(b, yel);
}

static void game_draw(void)
{
	uint16_t shelf = theme_is_dark() ? RGB(0x3A, 0x3D, 0x48) :
					   RGB(0xC9, 0xCC, 0xD4);
	char buf[96];
	int i, bw;

	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, SCENE_Y * 2 - 10, 640, 480 - SCENE_Y * 2 + 10, page_bg());
	gfx_fill(0, G_TOP - 6, 640, 6, shelf);
	gfx_fill(0, G_FLOOR, 640, 6, shelf);
	gfx_set_clip(0, G_TOP, 640, G_FLOOR);
	for (i = 0; i < G_NSTACK; i++) {
		int sx = (int)G.st[i].x;

		if (sx > 640 || sx + G_STACK_W < 0)
			continue;
		stack_draw(sx, G_TOP, (int)G.st[i].gap, G.st[i].col);
		stack_draw(sx, (int)(G.st[i].gap + G.st[i].gap_h), G_FLOOR,
			   G.st[i].col + 3);
		if (G.st[i].bolt)
			bolt_draw((float)sx + G_STACK_W / 2.0f,
				  G.st[i].gap + G.st[i].gap_h / 2);
	}
	player_draw(G_PX, (int)G.y);
	gfx_set_clip(0, 0, 640, 480);
	/* the score, the battery: the game's HUD, game art (1.3: it stays
	 * as it is right to left, as the game does) */
	snprintf(buf, sizeof(buf), "%d", G.score);
	gfx_text_center(320, 84, 48, C_INK, buf);
	gfx_round_rect(20, 84, 44, 20, 4, C_INK3);	/* rtl: same - the HUD */
	gfx_fill(64, 90, 4, 8, C_INK3);	/* rtl: same - the HUD */
	bw = (int)(40 * G.battery / 100);
	if (bw > 0)
		gfx_round_rect(22, 86, bw, 16, 3, G.battery < 20 ?	/* rtl: same - the HUD */
			       RGB(0xEF, 0x49, 0x4A) : RGB(0x42, 0xD3, 0x7B));
	snprintf(buf, sizeof(buf), T("Best: %d"), G.best);
	gfx_text_right(620, 86, 16, C_INK2, buf);	/* rtl: same - the HUD */
	if (!G.started && E.phase == PH_PLAY)
		gfx_text_center(320, 300, 20, C_INK, T("Press A to hop"));
	if (E.phase == PH_OVER && G.panel) {
		static const char *const rows[3] = {
			N_("Retry"), N_("Play a random game from your library"),
			N_("Back"),
		};
		int h = 70 + 22 + 34 * 3, T0 = (480 - h) / 2, y;

		/* the game-over panel is UI: it mirrors (a symmetric box,
		 * its text at the start side) */
		draw_panel_chrome(90, T0, 460, h);
		rtl_text_start(110, T0 + 16, 20, C_INK,
			       G.new_best ? T("New best!") : T("Crash!"));
		snprintf(buf, sizeof(buf), T("Score: %d   Best: %d"), G.score,
			 G.best);
		rtl_text_start(110, T0 + 48, 15, C_INK, buf);
		y = T0 + 80;
		for (i = 0; i < 3; i++, y += 34) {
			char fit[160];

			gfx_text_fit(fit, sizeof(fit), 16, 400, T(rows[i]));
			if (i == G.sel) {
				gfx_round_rect(100, y, 440, 30, 10, C_SEL);
				rtl_text_start(110, y + 7, 16, C_ACCENT, fit);
			} else {
				rtl_text_start(110, y + 7, 16, C_INK, fit);
			}
		}
	}
}

static void title_draw(void)
{
	static const char *const rules[] = {
		N_("A: hop. Every hop uses some battery."),
		N_("Catch the lightning bolts to charge up."),
		N_("Slip through the gaps in the cartridge stacks!"),
	};
	char buf[64];
	int y = 210, i;

	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, SCENE_Y * 2 - 10, 640, 480 - SCENE_Y * 2 + 10, page_bg());
	player_draw(320, 130);
	gfx_text_center(320, 170, 24, C_ACCENT, T("Charge Hop"));
	y = 214;
	for (i = 0; i < 3; i++)
		y = gfx_text_para(140, y, 16, 24, 360, C_INK, T(rules[i]));
	snprintf(buf, sizeof(buf), T("Best: %d"), sysconf_get_int(SC_EGG_BEST,
								  0));
	gfx_text_center(320, y + 14, 16, C_INK2, buf);
	gfx_text_center(320, y + 46, 20, C_INK, T("Press A to start"));
}

/* ------------------------------------------------------------ the page */

static void punch_draw(void)
{
	struct r3d_item it;
	int k;

	if (model_ready() || scene_ready()) {
		/* i18n: no */
		gfx_text_center(320, 238, 16, C_INK, "R36S");
		return;
	}
	face_make(E.mood, E.tear);
	rock();
	shelf_item(&esh, &it, &now_mesh);
	it.tex = face;
	it.tw = FACE_W;
	it.th = FACE_H;
	shelf_draw(&esh, 1, &it, face ? 1 : 0);
	gfx_set_clip(0, 0, 640, 480);
	k = E.line;
	if (k == 2)		/* the player, from below */
		bubble(40, esh.panel_top + 30, 30, 470, T(lines[k]));
	else if (k)		/* the R36S, beside its screen */
		bubble(400, 100, 360, 150, T(lines[k]));
}

static void egg_draw(struct page *p)
{
	(void)p;
	switch (E.phase) {
	case PH_PUNCH:
		punch_draw();
		break;
	case PH_TITLE:
		title_draw();
		break;
	default:
		game_draw();
		break;
	}
}

static void say(int line, int ms)
{
	E.line = line;
	E.line_until = now_ms() + ms;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: egg say %d\n", line);
#endif
}

static void punch(void)
{
	int level = motion_level();

	E.punches++;
	sfx_play(SFX_PUNCH);
	if (E.mood < F_CRY)
		E.mood++;
	E.calm_at = now_ms() + CALM_MS;
	/* it rocks back and springs forward: the answer to the press, so it
	 * plays with Reduce motion Max too (without it a punch shows nothing
	 * moving at all). It is the model's own move about its base, not the
	 * screen's or the camera's; Mild rocks it half as far */
	E.spin -= level == MOTION_MILD ? 1.4f : 2.8f;
	if (E.punches == 1)
		say(1, SAY_MS);
	else if (E.punches == TO_PLAY)
		say(4, 1600);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: egg punch n=%d mood=%d t=%lld\n", E.punches,
		E.mood, now_ms());
#endif
}

/* a random game of the library, the way the Games page starts one:
 * every game as likely as any other, whatever its system. The systems
 * are the ones the Games page shows (games_nshown()), so a filter of
 * what may be played (child mode's list) applies here once it applies
 * there. The counts are the ones taken at start; only the chosen
 * system's list is read (it may have changed since: the pick is kept
 * within what it really holds). */
static void random_game(void)
{
	const struct ggame *all;
	int n = games_nshown(), sys, ng = 0, total = 0, pick, k;

	for (sys = 0; sys < n; sys++)
		if (games_get(sys) && !games_is_favorites(sys) &&
		    games_get(sys)->ngames > 0)
			total += games_get(sys)->ngames;
	if (total <= 0) {
		set_toast(T("There are no games in your library yet."));
		return;
	}
	pick = (int)(rnd() % (uint32_t)total);
	for (sys = 0; sys < n; sys++) {
		int c = games_get(sys) && !games_is_favorites(sys) ?
			games_get(sys)->ngames : 0;

		if (c <= 0)
			continue;
		if (pick < c)
			break;
		pick -= c;
	}
	if (sys >= n)
		return;
	/* every game of the system, in every folder */
	all = games_all(sys, &ng);
	if (!all || ng <= 0) {
		set_toast(T("There are no games in your library yet."));
		return;
	}
	if (pick >= ng)
		pick = ng - 1;
	/* a set no core here runs is listed but never starts: the next one
	 * in its list that does */
	for (k = 0; k < ng &&
	     (all[(pick + k) % ng].meta.flags & GMETA_UNSUPPORTED); k++)
		;
	if (k == ng) {
		set_toast(views_unsupported_text());
		return;
	}
	/* its folder is opened, and the place it has there is the pick */
	pick = games_reveal(sys, all[(pick + k) % ng].file);
	if (pick < 0) {
		set_toast(T("There are no games in your library yet."));
		return;
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: egg random %s %d/%d\n", games_get(sys)->folder,
		pick, total);
#endif
	nav_open_game_start(sys, pick);
}

static int egg_key(struct page *p, int k)
{
	(void)p;
	switch (E.phase) {
	case PH_PUNCH:
		if (k == K_A) {
			/* "Ok! Fine!": it gave in, no more punches */
			if (E.line != 4)
				punch();
			return 1;
		}
		return 0;
	case PH_TITLE:
		if (k == K_A) {
			game_new();
#ifdef X7_HEADLESS
			fprintf(stderr, "x7fe: egg game start\n");
#endif
			return 1;
		}
		return 0;
	case PH_PLAY:
		if (k == K_A) {
			hop();
			return 1;
		}
		return 0;
	default:
		/* the crash face first; the keys wait for the panel */
		if (!G.panel)
			return k == K_A || k == K_UP || k == K_DOWN;
		if (k == K_UP && G.sel > 0)
			G.sel--;
		else if (k == K_DOWN && G.sel < 2)
			G.sel++;
		else if (k == K_A && G.sel == 0)
			game_new();
		else if (k == K_A && G.sel == 1)
			random_game();
		else if (k == K_A)
			nav_pop();
		else
			return 0;
		return 1;
	}
}

static int egg_hints(struct page *p, const char *const **l,
		     const char *const **n)
{
	static const char *const letters[] = { "B", "A" };
	static const char *const punch_l[] = { N_("BACK"), N_("PUNCH") };
	static const char *const start_l[] = { N_("BACK"), N_("START") };
	static const char *const hop_l[] = { N_("BACK"), N_("HOP") };
	static const char *const over_l[] = { N_("BACK"), N_("SELECT") };

	(void)p;
	*l = letters;
	*n = E.phase == PH_PUNCH ? punch_l : E.phase == PH_TITLE ? start_l :
	     E.phase == PH_PLAY ? hop_l : over_l;
	return 2;
}

/* how long the crash's face shows before the panel (the test build can
 * hold it longer, for its pictures) */
static long long over_ms(void)
{
#ifdef X7_HEADLESS
	const char *e = getenv("X7FE_EGG_OVER_MS");

	if (e)
		return atoll(e);
#endif
	return OVER_MS;
}

/* 30 steps a second on the clock itself (the game is not an animation:
 * Reduce motion does not speed it up); 1 when the page is to be drawn.
 * After a stall (a slow frame, the card) it catches up 3 steps at most
 * and lets the rest go, never a blind replay of a second of play. */
static int egg_step(void)
{
	long long now = now_ms();
	int moved = 0, tear;

	if (!E.last || now - E.last > 3 * STEP_MS)
		E.last = now - STEP_MS;
	while (now - E.last >= STEP_MS) {
		E.last += STEP_MS;
		if (E.phase == PH_PUNCH) {
			float dt = STEP_MS / 1000.0f;
			float was = E.theta;

			/* a damped spring back to standing */
			E.spin += (-158.0f * E.theta - 5.5f * E.spin) * dt;
			E.theta += E.spin * dt;
			if (fabsf(E.theta) < 0.002f && fabsf(E.spin) < 0.02f) {
#ifdef X7_HEADLESS
				/* the test build says when the rock ends */
				if (was != 0)
					fprintf(stderr, "x7fe: egg rock still "
						"t=%lld\n", now);
#endif
				E.theta = E.spin = 0;
			}
			if (E.theta != was)
				moved = 1;
		} else if (E.phase == PH_PLAY) {
			game_step();
			moved = 1;
		}
	}
	if (E.phase == PH_OVER && !G.panel && now - G.over_at >= over_ms()) {
		G.panel = 1;
		moved = 1;
		sfx_play(SFX_GAMEOVER);	/* with the panel, after the crash's */
	}
	if (E.phase != PH_PUNCH)
		return moved;
	/* the tears drip (Reduce motion Max: they stand still: a loop that
	 * goes on by itself, not an answer to a press) */
	tear = E.mood == F_CRY && motion_level() != MOTION_MAX ?
	       (int)(now / TEAR_MS % TEAR_STEPS) : 0;
	if (tear != E.tear) {
		E.tear = tear;
		moved = 1;
	}
	/* the bubbles one after the other */
	if (E.line && now >= E.line_until) {
		if (E.line == 1)
			say(2, SAY_MS);
		else if (E.line == 2)
			say(3, SAY_MS);
		else if (E.line == 4) {
			E.line = 0;
			E.phase = PH_TITLE;
		} else {
			E.line = 0;
		}
		moved = 1;
	}
	/* left alone, it feels better, a face at a time */
	if (E.mood > 0 && now >= E.calm_at) {
		E.mood--;
		E.calm_at = now + MOOD_MS;
		moved = 1;
	}
	return moved;
}

static int egg_anim(struct page *p, double dt)
{
	(void)p;
	(void)dt;
	if (egg_step())
		ui_seq++;	/* drawn again, at the static pages' 30 fps */
	/* playing: a frame for every step, so none carries two (a 14 px
	 * jump of the stacks) */
	return E.phase == PH_PLAY;
}

static void egg_leave(struct page *p)
{
	(void)p;
	egg_release();
}

static const struct page_def pd_egg = {
	.name = N_("R36S"),
	.key = egg_key,
	.draw = egg_draw,
	.hints = egg_hints,
	.anim = egg_anim,
	.bg = page_bg,
	.leave = egg_leave,
};

void egg_open(void)
{
	memset(&E, 0, sizeof(E));
	E.phase = PH_PUNCH;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: egg open\n");
#endif
	nav_push(&pd_egg, NULL);
}

void egg_release(void)
{
	int had = rm != NULL || face != NULL;

	x7m_free(rm);
	rm = NULL;
	free(rv);
	free(pv);
	rv = pv = NULL;
	memset(&rest, 0, sizeof(rest));
	memset(&now_mesh, 0, sizeof(now_mesh));
	free(face);
	face = NULL;
	face_done = -1;
	shelf_free(&esh);
	esh_key = -1;
	/* back on the page later, the clock starts afresh */
	E.last = 0;
#ifdef X7_HEADLESS
	if (had)
		fprintf(stderr, "x7fe: egg released shelf=%ld\n",
			shelf_bytes());
#endif
	(void)had;
}
