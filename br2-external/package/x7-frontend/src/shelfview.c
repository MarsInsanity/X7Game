// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * shelfview - the Shelf views of the Games tab, see shelfview.h.
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "colors.h"
#include "ease.h"
#include "foldermodel.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "gmeta.h"
#include "i18n.h"
#include "input.h"
#include "listview.h"
#include "frameclock.h"
#include "mirror.h"
#include "motion.h"
#include "movelog.h"
#include "perf.h"
#include "r3d.h"
#include "scenes.h"
#include "shelf.h"
#include "shelfview.h"
#include "spin.h"
#include "stars.h"
#include "theme.h"
#include "viewcards.h"
#include "views.h"

/* The page, screen px in the left-to-right design. The ledge's front face
 * starts at TOP_LEDGE; the model stands on its top in the column DISP_X ..
 * DISP_X + DISP_W, its text in the column right of it from DISP_TOP down
 * to the ledge's back edge. The shelf's top is FOOT: the spines stand on it,
 * between SH_X0 and SH_X1; a top face LEDGE_H deep over a front LIP_H high
 * with a soft shadow under it. The hint row (hints.c, from 450) stays on
 * the page colour. */
#define SH_X0		20
#define SH_X1		620
#define TOP_LEDGE	262
#define FOOT		404
#define LEDGE_H		7
#define LIP_H		7
#define SHADOW_H	5
#define DISP_X		40
#define DISP_W		248
#define DISP_TOP	80
#define TEXT_X		(DISP_X + DISP_W + 28)
#define TEXT_W		(SH_X1 - 8 - TEXT_X)
/* the spines: as wide as this, so far apart, as tall as the base and up
 * to VARY more (by the name); the pick stands LIFT higher. A system's
 * spine is a box's: wider and taller */
#define G_W		28
#define G_GAP		3
#define G_H		92
#define G_VARY		18
#define S_W		44
#define S_GAP		4
#define S_H		102
#define S_VARY		12
#define LIFT		12
#define ROW_PAD		8	/* the row's ends, in from the shelf's sides */
#define CAP_H		6	/* a spine's top band */
#define FOOT_BAND	14	/* and its foot's, where a folder's count goes */
/* the shelf scrolls so that this many spines stay beside the pick */
#define KEEP		2
/* a page not shown for this long comes back as it rests */
#define AWAY_MS		200

#define DOT		" \xC2\xB7 "	/* " · " between the fields */

/* ------------------------------------------------------------ colours */

/* the spines' own colours, muted, light and dark ones mixed: a game whose
 * colour nobody picked takes one by its name */
static const uint16_t palette[] = {
	RGB(0x4E, 0x6A, 0x7A),	/* slate */
	RGB(0x3F, 0x7F, 0x78),	/* teal */
	RGB(0x7A, 0x7F, 0x3A),	/* olive */
	RGB(0xC2, 0x9A, 0x3A),	/* mustard */
	RGB(0x7A, 0x4E, 0x73),	/* plum */
	RGB(0xA0, 0x52, 0x3F),	/* brick */
	RGB(0x34, 0x46, 0x6E),	/* navy */
	RGB(0x8F, 0xA0, 0x7E),	/* sage */
	RGB(0xD8, 0xC7, 0xA0),	/* sand */
	RGB(0x3E, 0x3E, 0x44),	/* charcoal */
};
#define NPAL	((int)(sizeof(palette) / sizeof(palette[0])))

static unsigned name_hash(const char *s)
{
	unsigned h = 2166136261u;

	while (*s)
		h = (h ^ (unsigned char)*s++) * 16777619u;
	return h;
}

static int c5(uint16_t c, int sh, int max)
{
	return (c >> sh) & max;
}

/* c made lighter (f > 0, toward white) or darker (f < 0, toward black) */
static uint16_t shade(uint16_t c, float f)
{
	int r = c5(c, 11, 31) * 255 / 31, g = c5(c, 5, 63) * 255 / 63;
	int b = c5(c, 0, 31) * 255 / 31;

	if (f >= 0) {
		r += (int)((float)(255 - r) * f);
		g += (int)((float)(255 - g) * f);
		b += (int)((float)(255 - b) * f);
	} else {
		r = (int)((float)r * (1 + f));
		g = (int)((float)g * (1 + f));
		b = (int)((float)b * (1 + f));
	}
	return RGB(r, g, b);
}

/* the ink that reads on c: near black on a light colour, else near white */
static uint16_t ink_on(uint16_t c)
{
	int lum = (c5(c, 11, 31) * 255 / 31 * 30 + c5(c, 5, 63) * 255 / 63 * 59 +
		   c5(c, 0, 31) * 255 / 31 * 11) / 100;

	return lum > 150 ? RGB(0x22, 0x22, 0x22) : RGB(0xFA, 0xFA, 0xF7);
}

/* the shelves' wood: lighter on the light page, darker on the dark one */
static uint16_t wood_top(void)
{
	return theme_is_dark() ? RGB(0x6E, 0x4E, 0x34) : RGB(0xC9, 0xA2, 0x76);
}

static uint16_t wood_front(void)
{
	return theme_is_dark() ? RGB(0x4E, 0x36, 0x24) : RGB(0x9A, 0x70, 0x4C);
}

/* a game's spine: the colour picked for it (greyed when no core here runs
 * it), else the palette's by its name */
static uint16_t game_color(int g)
{
	const struct ggame *gm = &cur_games[g];
	const char *ch;
	uint16_t tint, ref;

	if (gm->dir)
		return C_ACCENT;
	if (views_game_unsupported(cur_sys, g))
		return VIEWS_GREY;
	ch = colors_choice(cur_sys, g);
	if (ch && strcmp(ch, "auto") && strcmp(ch, "original") &&
	    views_game_tint(cur_sys, g, &tint, &ref))
		return tint;
	return palette[name_hash(gm->name) % NPAL];
}

static uint16_t sys_color(int i)
{
	const struct gsystem *s = games_get(i);

	return palette[name_hash(s ? s->folder : "") % NPAL];
}

/* ---------------------------------------------------------- the clip */

/* the frame's clip, intersected with a box (design x): 1 when some of it
 * is left; the caller puts the clip back */
static int clip_in(int x, int y, int w, int h)
{
	int cx0, cy0, cx1, cy1, x0 = rtl_x(x, w), x1 = x0 + w, y1 = y + h;

	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	x0 = x0 > cx0 ? x0 : cx0;
	x1 = x1 < cx1 ? x1 : cx1;
	y = y > cy0 ? y : cy0;
	y1 = y1 < cy1 ? y1 : cy1;
	if (x0 >= x1 || y >= y1)
		return 0;
	gfx_set_clip(x0, y, x1, y1);	/* rtl: placed - x0 from rtl_x */
	return 1;
}

/* The page stays under the header, in a move too (a page coming down from
 * above, the launch lifting the box art off): the clip from PAGE_TOP
 * down, the one in use kept in was[4] for page_unclip() */
#define PAGE_TOP	74

static void page_clip(int *was)
{
	gfx_get_clip(&was[0], &was[1], &was[2], &was[3]);
	gfx_set_clip(was[0], was[1] > PAGE_TOP ? was[1] : PAGE_TOP, was[2],	/* rtl: same - the frame's own clip */
		     was[3]);
}

static void page_unclip(const int *was)
{
	gfx_set_clip(was[0], was[1], was[2], was[3]);	/* rtl: same - the clip as it was */
}

/* ------------------------------------------------------------- shelves */

/* what is on the screen in a box (screen x) darkened to f of itself, in
 * the clip: a shadow on whatever it falls on (the ledge's face) */
static void dim(int x, int y, int w, int h, float f)
{
	int cx0, cy0, cx1, cy1, r, c, k = (int)(f * 256);

	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	for (r = y > cy0 ? y : cy0; r < y + h && r < cy1; r++)
		for (c = x > cx0 ? x : cx0; c < x + w && c < cx1; c++) {
			uint16_t p = gfx_hi[r][c];

			PF(dim_px, 1);
			gfx_hi[r][c] = (uint16_t)(
				((((p >> 11) & 31) * k >> 8) << 11) |
				((((p >> 5) & 63) * k >> 8) << 5) |
				((p & 31) * k >> 8));
		}
}

/* a shelf from x0 to x1 (design x) whose top face starts at y, fixed to
 * the ledge's face: its shadow falls on the face under it */
static void ledge(int x0, int x1, int y)
{
	int w = x1 - x0;

	PF(ledges, 1);
	gfx_fill(rtl_x(x0, w), y, w, LEDGE_H, wood_top());
	gfx_fill(rtl_x(x0, w), y, w, 1, shade(wood_top(), 0.25f));
	gfx_fill(rtl_x(x0, w), y + LEDGE_H, w, LIP_H, wood_front());
	gfx_fill(rtl_x(x0, w), y + LEDGE_H + LIP_H - 1, w, 1,
		 shade(wood_front(), -0.3f));
	/* the shadow under it, fading into the face */
	dim(rtl_x(x0 + 2, w - 4), y + LEDGE_H + LIP_H, w - 4, 2, 0.62f);
	dim(rtl_x(x0 + 6, w - 12), y + LEDGE_H + LIP_H + 2, w - 12,
	    SHADOW_H - 2, 0.8f);
	/* the brackets that hold it to the face, at its ends */
	gfx_fill(rtl_x(x0 + 14, 8), y + LEDGE_H + LIP_H, 8, 10,
		 shade(wood_front(), -0.25f));
	gfx_fill(rtl_x(x1 - 22, 8), y + LEDGE_H + LIP_H, 8, 10,
		 shade(wood_front(), -0.25f));
}

/* --------------------------------------------------------------- spines */

/* a spine standing with its foot at foot: its body, a light edge at the
 * left and a dark one at the right, a band at the top and one at the foot,
 * its name down it; a folder's has a tab and its count at the foot; the
 * pick an outline in the accent */
static void spine(int x, int foot, int w, int h, uint16_t c, const char *name,
		  int count, int picked)
{
	uint16_t ink = ink_on(c), dk = shade(c, -0.22f);
	int y = foot - h, sx = rtl_x(x, w), tsize = w >= 40 ? 16 : 15;
	int band = count >= 0 ? FOOT_BAND : 8;
	char buf[160];

	PF(spines, 1);
	if (picked) {
		/* the outline, round the spine (and a folder's tab) with two
		 * pixels of the face between */
		int up = count >= 0 ? 8 : 4;

		gfx_fill(rtl_x(x - 4, w + 8), y - up, w + 8, 2, C_ACCENT);
		gfx_fill(rtl_x(x - 4, 2), y - up, 2, h + up, C_ACCENT);
		gfx_fill(rtl_x(x + w + 2, 2), y - up, 2, h + up, C_ACCENT);
	}
	if (count >= 0)	/* a folder's tab, over its left half */
		gfx_round_rect(rtl_x(x + 2, w / 2), y - 4, w / 2, 6, 2, dk);
	gfx_fill(sx, y, w, h, c);
	gfx_fill(rtl_x(x, 2), y, 2, h, shade(c, 0.18f));
	gfx_fill(rtl_x(x + w - 2, 2), y, 2, h, dk);
	gfx_fill(sx, y, w, CAP_H, dk);
	gfx_fill(sx, foot - band, w, band, dk);
	gfx_fill(sx, foot - band, w, 1, shade(c, 0.3f));
	gfx_text_fit(buf, sizeof(buf), tsize, h - CAP_H - band - 8, name);
	/* the text is not mirrored: its box is */
	gfx_text_turned(sx, y + CAP_H, w, h - CAP_H - band, 4, tsize, ink, buf);	/* rtl: placed - sx from rtl_x */
	if (count >= 0) {
		snprintf(buf, sizeof(buf), "%d", count);
		gfx_text_center(rtl_px(x + w / 2), foot - band + 1, 12, ink,
				buf);
	}
}

/* ------------------------------------------------------------ the row */

struct row {
	const char *what;	/* the test build's word for it */
	int w, gap, h, vary;	/* its spines */
	float pos;		/* the first pixel shown, gliding */
	int off;		/* where it heads */
	struct glide g;
	/* the pick's lift: the pick rises, the one before sinks */
	int sel, prev;
	float lift;		/* 0..1 of the way */
	unsigned id;		/* the list shown (a new one: at rest) */
	long long seen;
	int moving;		/* the row glides or lifts: its band is dirty */
};

static struct row rs = { .what = "sys", .w = S_W, .gap = S_GAP, .h = S_H,
			 .vary = S_VARY, .sel = -1, .prev = -1 };
static struct row rg = { .what = "games", .w = G_W, .gap = G_GAP, .h = G_H,
			 .vary = G_VARY, .sel = -1, .prev = -1 };

static int pitch(const struct row *r)
{
	return r->w + r->gap;
}

/* the room the row has */
static int view_w(void)
{
	return SH_X1 - SH_X0 - 2 * ROW_PAD;
}

/* the offset that shows the pick with KEEP spines beside it */
static void row_follow(struct row *r, int sel, int n)
{
	int p = pitch(r), len = n * p - r->gap, vw = view_w();
	int left = sel * p, right = left + r->w, m = KEEP * p;
	int max = len - vw > 0 ? len - vw : 0;

	if (left - m < r->off)
		r->off = left - m;
	if (right + m > r->off + vw)
		r->off = right + m - vw;
	r->off = r->off < 0 ? 0 : r->off > max ? max : r->off;
}

/* the row this frame: the glide and the lift. 1 while something moves */
static int row_step(struct row *r, int sel, int n, unsigned id, double dt)
{
	long long now = now_ms();
	int away = now - r->seen > AWAY_MS || id != r->id, moving = 0;
	float sp = (float)(dt * (double)motion_speed());

	r->seen = now;
	if (sel != r->sel) {
		r->prev = away ? -1 : r->sel;
		r->sel = sel;
		r->lift = away ? 1.0f : 0.0f;
	}
	r->id = id;
	row_follow(r, sel, n);
	if (away || motion_level() == MOTION_MAX) {
		r->pos = (float)r->off;
		memset(&r->g, 0, sizeof(r->g));
		r->lift = 1.0f;
	} else {
		moving = glide_step(&r->g, &r->pos, (float)r->off, sp,
				    EASE_SCROLL);
	}
	if (r->lift < 1.0f) {
		r->lift += sp / EASE_SMALL;
		if (r->lift > 1.0f)
			r->lift = 1.0f;
		moving = 1;
	}
	r->moving = moving;
	return moving;
}

/* the rows of the shelf band (hi screen rows) in lo rows, added to a
 * dirty box: the row glides across it */
static void row_band(const struct row *r, int *y0, int *y1)
{
	int top, bot, a, b;

	if (!r->moving)
		return;
	top = FOOT - r->h - r->vary - LIFT - 8;
	bot = FOOT + LEDGE_H + LIP_H + 10;
	a = top / 2;
	b = (bot + 1) / 2;
	if (a < *y0)
		*y0 = a;
	if (b > *y1)
		*y1 = b;
}

/* how far spine i stands out of the row, px */
static int lift_of(const struct row *r, int i)
{
	float k = ease_fosi(r->lift);

	if (i == r->sel)
		return (int)lroundf(LIFT * k);
	if (i == r->prev)
		return (int)lroundf(LIFT * (1 - k));
	return 0;
}

/* what views.c says of the page's place this frame (all 0 at rest) */
static int placed(void)
{
	return views_place.rows_dx || views_place.rows_dy ||
	       views_place.ledge_dx || views_place.ledge_dy ||
	       views_place.model_dx || views_place.model_dy;
}

/* The launch and the return (views_place.fade: 0 at rest, 1 gone): the
 * shelves run across the screen, so the text goes right by more than the
 * screen's width, k of the way; the spines' shelf and the 3D ledge go
 * down off the bottom together, the List view's ledge distance (views.c's
 * LAUNCH_LEDGE). Otherwise views.c's (a move between the pages has none
 * sideways). Screen px, the design's x; the drop is frame px. */
#define LAUNCH_DX	(SH_X1 + 40)
#define LAUNCH_DROP	130	/* frame px: the ledge's box is ~116 deep */

static int row_dx(void)
{
	/* the launch drops the spines' shelf, not the list's rows left */
	return views_place.fade > 0 ? 0 : views_place.rows_dx;
}

/* how far the launch (or its return) has taken the ledge and the spines'
 * shelf down, frame px (lo rows) */
static int launch_drop(void)
{
	return views_place.fade > 0 ?
	       (int)lroundf((float)LAUNCH_DROP * views_place.fade) : 0;
}

static int top_dx(void)
{
	if (views_place.fade > 0)
		return (int)lroundf((float)LAUNCH_DX * views_place.fade);
	return 2 * views_place.ledge_dx;
}

/* The row on its shelf: each spine (spine_of(i): its colour, name, count)
 * from the first one in view, the pick last (its outline over its
 * neighbours); the shelf under them and the row's place in the list. */
typedef void (*spine_fn)(int i, uint16_t *c, const char **name, int *count);

static void row_draw(struct row *r, int sel, int n, spine_fn spine_of)
{
	int cx0, cy0, cx1, cy1, dx = row_dx();
	int dy = views_place.rows_dy + 2 * launch_drop();
	int foot = FOOT + dy, p = pitch(r);
	int off, i, i0, i1, x0 = SH_X0 + ROW_PAD + dx;
	char buf[24];

	PF(row_draws, 1);
	/* a picture of the page as it rests on sel: back after a while, a
	 * move or the launch (drawn with no tick before it), or a pick the
	 * tick has not seen (a page put together for a slide) */
	if (now_ms() - r->seen > AWAY_MS || placed() || sel != r->sel) {
		r->seen = 0;	/* as one away: no glide, no lift */
		row_step(r, sel, n, r->id, 0);
	}
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	ledge(SH_X0 + dx, SH_X1 + dx, foot);
	off = (int)lroundf(r->pos);
	i0 = off / p - 1;
	i0 = i0 < 0 ? 0 : i0;
	i1 = (off + view_w()) / p + 1;
	i1 = i1 >= n ? n - 1 : i1;
	/* the spines stand inside the shelf's sides */
	if (clip_in(SH_X0 + dx, foot - r->h - r->vary - LIFT - 8,
		    SH_X1 - SH_X0, r->h + r->vary + LIFT + 8)) {
		int pass;

		for (pass = 0; pass < 2; pass++) {
			for (i = i0; i <= i1; i++) {
				const char *name;
				uint16_t c;
				int count, h;

				if ((i == r->sel) != (pass == 1))
					continue;
				spine_of(i, &c, &name, &count);
				h = r->h + (int)((name_hash(name) >> 8) %
						 (unsigned)(r->vary + 1));
				spine(x0 + i * p - off, foot - lift_of(r, i),
				      r->w, h, c, name, count, i == r->sel);
			}
		}
		/* a bookend after the last spine, when the row ends in view */
		if (n > 0) {
			int bx = x0 + n * p - off + 4;

			if (bx + 18 < SH_X1 + dx) {
				uint16_t be = shade(wood_front(), -0.35f);

				gfx_fill(rtl_x(bx, 5), foot - 34, 5, 34, be);
				gfx_fill(rtl_x(bx, 18), foot - 5, 18, 5, be);
			}
		}
	}
	gfx_set_clip(cx0, cy0, cx1, cy1);	/* rtl: same - the clip as it was */
	/* where the pick is, as the other views say it (the page at rest) */
	if (n > 0 && !placed() && r->sel >= 0) {
		snprintf(buf, sizeof(buf), "%d/%d", r->sel + 1, n);
		rtl_text_start(10, HINT_TOP, HINT_TEXT, C_INK, buf);
	}
#ifdef X7_HEADLESS
	{
		static int lsel[2] = { -2, -2 }, loff[2];
		int k = r == &rg;

		if (r->sel != lsel[k] || r->off != loff[k]) {
			lsel[k] = r->sel;
			loff[k] = r->off;
			fprintf(stderr, "x7fe: t=%lld ms: shelfview row %s "
				"sel=%d off=%d n=%d\n", now_ms(), r->what,
				r->sel, r->off, n);
		}
	}
#endif
}

/* the pick moves along the row: Left and Right one, Up and Down a shelf's
 * width; the ends do not wrap. The new pick, or -1 for a key the row does
 * not take */
static int row_key(const struct row *r, int k, int sel, int n)
{
	int per = view_w() / pitch(r);

	/* the screen's sides: right to left the row runs from the right */
	switch (rtl_key(k)) {
	case K_LEFT:
		sel--;
		break;
	case K_RIGHT:
		sel++;
		break;
	default:
		if (k == K_UP)
			sel -= per;
		else if (k == K_DOWN)
			sel += per;
		else
			return -1;
	}
	if (sel >= n)
		sel = n - 1;
	return sel < 0 ? 0 : sel;
}

/* ---------------------------------------------------------- the text */

/* a name in the text column at size 24, two lines at most (the second
 * cut to fit); the y under it */
static int big_name(int x, int y, const char *s, int fav)
{
	char buf[160], rest[160];
	const char *next;
	int sw = fav ? 24 : 0;
	size_t n = gfx_text_line(24, TEXT_W - sw, s, &next);

	if (n >= sizeof(buf))
		n = sizeof(buf) - 1;
	memcpy(buf, s, n);
	buf[n] = 0;
	if (fav)
		star_draw(rtl_x(x, 18), y + 5, 18, C_ACCENT);
	rtl_text_start(x + sw, y, 24, C_INK, buf);
	if (!*next)
		return y + 30;
	gfx_text_fit(rest, sizeof(rest), 24, TEXT_W, next);
	rtl_text_start(x, y + 30, 24, C_INK, rest);
	return y + 60;
}

/* ------------------------------------------------------ the display */

/* The pick stands on a ledge that runs across the screen: the List view's
 * (shelf.c), its top under the display and the text, its front face from
 * TOP_LEDGE (screen row) down to FACE_CUT, where the page takes the hint
 * row; the spines' shelf is fixed to that face. The model is posed as the
 * List view's (a console as it is, a medium leaning back), its shadows on
 * the ledge's top worked out once per model (shelf_build()), and it floats
 * over its contact shadow as the List view's does. A system without a
 * model has the ledge alone, its box art standing flat on it. */
#define SCENE_Y		(PAGE_TOP / 2)
#define FACE_CUT	221	/* frame row: screen row 442 */
#define FOLDER_KEY	G_SHOWN_MAX	/* (no shown system's place) */
/* the camera's pitch (degrees: low, so the ledge's top is a narrow band
 * under the model and the text above it), the model's share of the
 * display column's width (a tall one less: shelf_setup_room()) */
#define PITCH		10.0f
#define FILL		0.9f
#define DEPTH_FRONT	1.0f	/* the ledge before the model and behind it,
				   in shelf.c's units (shelf_depth()) */
#define DEPTH_BACK	1.0f

struct scene {
	struct shelf sh;
	struct shelf_mesh pm;	/* the model, posed */
	/* a folder: pm without the papers, and the accent its colours are */
	struct x7_mesh pm_bare;
	int pm_accent;
	int have, model, key, look;
	int bare;		/* the picture without the model's shadow (the
				   launch lifted it off) is the newest */
	int back;		/* the ledge's back edge, screen row */
};

/* what stands on the ledge: the pick's model in the current slot, the
 * next one's in the other while a spin brings it, and the pick's turn
 * (spin.h) */
struct ledge {
	int console;		/* Home's: consoles */
	struct scene s[2];	/* s[cur] is on the ledge; the other is the
				   next one's while a spin brings it */
	int cur;
	int shown;		/* the pick a tick last saw is on the ledge */
	int key;		/* the slot it stands in (ledge_key()) */
	int sys, game;		/* what stands there (its front says it) */
	int psys, pgame;	/* the pick a tick last saw */
	int fast;		/* a held button's (soon after the change
				   before) */
	long long picked_at;
	struct spin spin;
	long long seen;		/* the last tick */
	int r0, r1;		/* the model's rows last frame */
	int rx0, rx1;		/* and its lo columns */
	int ux0, uy0, ux1, uy1;	/* the dirty rectangle this frame (this
				   and last frame's) */
};

static struct ledge ls = { .console = 1, .psys = -1, .pgame = -1 };
static struct ledge lg = { .psys = -1, .pgame = -1 };

/* The ledge's back edge (screen row): where its picture stops being the
 * page, at the side away from the model. The text stays above it. */
static int ledge_back(const struct shelf *sh)
{
	const uint16_t *pic = sh->pic[sh->cur];
	int y, x = rtl_on() ? 0 : sh->w - 1;

	for (y = 0; pic && y < 240 - sh->y0; y++)
		if (pic[(size_t)y * (size_t)sh->w + (size_t)x] != sh->look.page)
			return 2 * (sh->y0 + y);
	return TOP_LEDGE;
}

static int look_code(void)
{
	return theme_is_dark() | (rtl_on() ? 2 : 0);
}

static void slot_free(struct scene *sc)
{
	shelf_free(&sc->sh);
	shelf_pose_free(&sc->pm);
	sc->have = sc->model = sc->bare = 0;
	sc->key = -1;
}

/* The ledge for key (a system's console or medium, FOLDER_KEY the folder
 * model) in the theme in use: the model in the display column, as wide as
 * the List view's in its column, the front's top at TOP_LEDGE. */
static void slot_scene(const struct ledge *l, struct scene *sc, int key)
{
	static const float box[8 * 3] = {
		-6, 0, -0.5f, 6, 0, -0.5f, -6, 9, -0.5f, 6, 9, -0.5f,
		-6, 0, 0.5f, 6, 0, 0.5f, -6, 9, 0.5f, 6, 9, 0.5f,
	};
	const struct shelf_look *look = shelf_look_theme(C_BG, 0);
	const struct x7_mesh *src = NULL, *m;
	struct x7_system *s;
	struct x7_folder *fm;
	float *pts, dy, w = (float)DISP_W / 2;
	long long mt = mv_us();
#ifdef X7_HEADLESS
	struct timespec t0, t1;

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t0);
#endif

	sc->model = sc->bare = 0;
	shelf_pose_free(&sc->pm);
	fm = key == FOLDER_KEY ? scenes_folder() : NULL;
	s = key >= 0 && key != FOLDER_KEY ? games_model(key) : NULL;
	src = fm ? &fm->mesh : s ? (l->console ? &s->console : &s->media) :
	      NULL;
	if (src && !shelf_pose(&sc->pm, src, l->console ? 0.0f : 9.0f,
			       l->console ? -30.0f : -24.0f)) {
		if (fm) {
			sc->pm_bare = sc->pm.m;
			sc->pm_bare.ntris = fm->nbare;
			sc->pm_accent = fm->color_key;
		}
		pts = shelf_points(&sc->pm);
		/* the scene is the screen's width: the model's share of it
		 * is its share of the display column */
		if (pts && shelf_setup_room(&sc->sh, pts, sc->pm.m.nverts,
					    PITCH, FILL * w / 320.0f, 0,
					    SCENE_Y, 320, look, TOP_LEDGE) >= 0)
			sc->model = 1;
		shelf_points_free(pts);
	}
	if (!sc->model) {
		shelf_pose_free(&sc->pm);
		shelf_setup(&sc->sh, box, 8, PITCH, FILL * w / 320.0f, 0,
			    SCENE_Y, 320, 0, 0, look);
	}
	/* a shallow ledge, so its top is a narrow band under the model and
	 * the text has the page above it; the model in the display column,
	 * the front's top at TOP_LEDGE (whatever the model's height: the
	 * text and the spines stay) */
	shelf_depth(&sc->sh, DEPTH_FRONT, DEPTH_BACK);
	sc->sh.ix = (float)rtl_px(DISP_X + DISP_W / 2) * 0.5f;
	dy = (float)(TOP_LEDGE - sc->sh.panel_top) * 0.5f;
	sc->sh.iy += dy;
	sc->sh.panel_top = TOP_LEDGE;
	m = &sc->pm.m;
	if (sc->model)
		sc->model = shelf_build(&sc->sh, &m, 1, NULL, NULL, 0) == 0;
	if (!sc->model)
		shelf_build(&sc->sh, NULL, 0, NULL, NULL, 0);
	sc->back = ledge_back(&sc->sh);
	sc->have = 1;
	sc->key = key;
	sc->look = look_code();
	mv_build(mt);
#ifdef X7_HEADLESS
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t1);
	fprintf(stderr, "x7fe: t=%lld ms: shelfview ledge %s key=%d model=%d "
		"%ld us\n", now_ms(), l->console ? "console" : "media", key,
		sc->model, (long)((t1.tv_sec - t0.tv_sec) * 1000000L +
				  (t1.tv_nsec - t0.tv_nsec) / 1000));
#endif
}

/* the slot for key in the theme and the direction in use is ready */
static int slot_ready(const struct scene *sc, int key)
{
	return sc->have && sc->key == key && sc->look == look_code();
}

/* what stands on the ledge becomes key / sys / game: its shelf (the other
 * slot when it is another key's, made now unless it is ready) */
static void ledge_swap(struct ledge *l, int key, int sys, int game)
{
	struct scene *now = &l->s[l->cur], *nx = &l->s[!l->cur];

	if (!slot_ready(now, key)) {
		if (!slot_ready(nx, key))
			slot_scene(l, nx, key);
		l->cur = !l->cur;
		now = nx;
	}
	l->key = key;
	l->sys = sys;
	l->game = game;
	l->shown = 1;
	if (!l->console && game >= 0 && game < cur_ngames &&
	    key != FOLDER_KEY && games_label_state(sys, game) == 0)
		games_label_load(sys, game);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: t=%lld ms: shelfview swap %s sys=%d game=%d "
		"key=%d\n", now_ms(), l->console ? "console" : "media", sys,
		game, key);
#endif
}

/* what stands there is the pick at once, at rest */
static void ledge_snap(struct ledge *l, int key, int sys, int game)
{
	ledge_swap(l, key, sys, game);
	spin_stop(&l->spin);
	slot_free(&l->s[!l->cur]);
}

/* the pick changed: a held button's is one soon after the change before */
static void ledge_pick(struct ledge *l, int sys, int game, long long now)
{
	if (sys == l->psys && game == l->pgame)
		return;
	l->fast = l->psys >= 0 && now - l->picked_at < SPIN_FAST_MS;
	l->picked_at = now;
	l->psys = sys;
	l->pgame = game;
}

/* A frame's time: the spin (spin.h). 2: it moves (frames at 60 fps), 1
 * with it: the page is drawn whole (the swap, where the model there is
 * the new pick's). */
static int ledge_tick(struct ledge *l, int key, int sys, int game, double dt)
{
	long long now = now_ms();
	int away = now - l->seen > AWAY_MS, rested, r, was;

	l->seen = now;
	ledge_pick(l, sys, game, now);
	rested = !l->fast || now - l->picked_at >= SPIN_REST_MS;
	/* back after a while, another look, the slot gone: as it rests */
	if (!l->shown || away || !slot_ready(&l->s[l->cur], l->key)) {
		ledge_snap(l, key, sys, game);
		return 1;
	}
	if (motion_level() != MOTION_OFF) {
		/* Mild and Max: no spin: the new one at once, once a
		 * held button's pick rests */
		if ((sys != l->sys || game != l->game) && rested) {
			ledge_snap(l, key, sys, game);
			return 1;
		}
		if (l->spin.on) {
			/* Reduce motion switched on while it turned: stop it
			 * where it is, on the front */
			spin_stop(&l->spin);
			slot_free(&l->s[!l->cur]);
			return 1;
		}
		if (l->s[!l->cur].have)
			slot_free(&l->s[!l->cur]);
		return 0;
	}
	if (!l->spin.on) {
		if (sys == l->sys && game == l->game) {
			if (l->s[!l->cur].have)
				slot_free(&l->s[!l->cur]);
			return 0;
		}
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: t=%lld ms: shelfview spin %s\n", now,
			l->console ? "console" : "media");
#endif
		spin_start(&l->spin, l->console ? sys - l->sys :
			   game - l->game);
		/* a single press: the next model's shelf now, so its
		 * shadows are not worked out at the turn */
		if (key != l->key && !l->fast &&
		    !slot_ready(&l->s[!l->cur], key))
			slot_scene(l, &l->s[!l->cur], key);
	} else if (!l->console && !l->spin.swapped && rested &&
		   key != FOLDER_KEY && games_label_state(sys, game) == 0) {
		/* the new pick's label now, in a frame after the press's,
		 * so that neither that one nor the swap's waits for the
		 * card too */
		games_label_load(sys, game);
	}
	r = spin_step(&l->spin, dt, rested);
	if (r & SPIN_SWAP) {
		was = l->key;
		ledge_swap(l, key, sys, game);
		/* the same ledge with another model or label on it: the
		 * page around it says the pick since the press, so only
		 * the model's own rows are new (it is still turning) */
		if (key == was && l->s[l->cur].model && l->spin.on)
			r &= ~SPIN_SWAP;
	}
	if (l->spin.swapped && !l->spin.on) {
		slot_free(&l->s[!l->cur]);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: t=%lld ms: shelfview spin end %s\n",
			now, l->console ? "console" : "media");
#endif
	}
	return r;
}

/* the model as it stands this frame (where views.c places the page, the
 * floating, the spin): 0 when there is none */
static int scene_item(struct ledge *l, struct r3d_item *it)
{
	struct scene *sc = &l->s[l->cur];
	struct r3d_item f;
	float angle;

	if (!l->shown || !sc->have || !sc->model)
		return 0;
	shelf_item(&sc->sh, it, &sc->pm.m);
	it->x += (float)(rtl_on() ? -views_place.model_dx :
			 views_place.model_dx);
	it->y += (float)views_place.model_dy;
	f = *it;
	float_item(&f);
	angle = views_place.model_dy || views_place.model_dx ? 0.0f :
		spin_angle(&l->spin);
	it->tilt[0] = f.tilt[0];
	it->tilt[1] = angle + f.tilt[1];
	it->tilt[2] = f.tilt[2];
	it->y = f.y;
	if (!l->console) {
		int g = l->game;

		if (l->key == FOLDER_KEY) {
			/* the folder in the accent's colours, its first three
			 * games in its pocket */
			const struct x7_folder *fm = scenes_folder();

			if (fm && sc->pm_accent != fm->color_key) {
				int i;

				for (i = 0; i < sc->pm.m.ntris; i++)
					sc->pm.t[i].color = fm->mesh.t[i].color;
				sc->pm_accent = fm->color_key;
			}
			it->mesh = scenes_folder_subs(it, cur_sys, g,
						      &sc->pm.pose, 3) ?
				   &sc->pm_bare : &sc->pm.m;
			return 1;
		}
		if (g >= 0 && g < cur_ngames) {
			it->tex = games_label(cur_sys, g, &it->tw, &it->th);
			views_game_look(it, cur_sys, g);
		}
		if (!it->tex)
			it->tex = r3d_default_label(&it->tw, &it->th);
	}
	return 1;
}

static void scene_clear(int y0, int y1)
{
	int y, x;

	for (y = y0; y < y1; y++) {
		PF(clear_px, 320);
		for (x = 0; x < 320; x++)
			gfx_lo[y][x] = C_BG;
		memset(&gfx_zb[y][0], 0, 320 * sizeof(float));
	}
}

/* the ledge and the model into the 3D frame, rows y0..y1: the page down to
 * FACE_CUT where views.c places it, the page under that */
static void scene_lo(struct ledge *l, int y0, int y1)
{
	struct scene *sc = &l->s[l->cur];
	struct r3d_item it;
	int n, top = y0 > SCENE_Y ? y0 : SCENE_Y, y, x, dx, dy;

	if (!sc->have) {
		scene_clear(y0, y1);	/* the page alone */
		return;
	}
	/* the launch lifts the model off: its shadow fades as it goes (the
	 * picture without it, worked out once), back with it on the return */
	if (views_place.fade > 0 && sc->model && !sc->bare) {
		if (!shelf_build(&sc->sh, NULL, 0, NULL, NULL, 0))
			sc->bare = 1;
	} else if (views_place.fade <= 0 && sc->bare) {
		sc->sh.cur = !sc->sh.cur;	/* the one with the shadow */
		sc->bare = 0;
	}
	n = scene_item(l, &it);
	/* the launch takes the ledge down (the text goes right, the model
	 * off the top), and the return brings it back up */
	dx = views_place.fade > 0 ? 0 : rtl_on() ? -views_place.ledge_dx :
	     views_place.ledge_dx;
	dy = views_place.ledge_dy + launch_drop();
	/* rows above the scene's top are the page colour (draw_lo covers
	 * every row it is given: views.h's fills_lo) */
	for (y = y0; y < top && y < y1; y++) {
		PF(clear_px, 320);
		for (x = 0; x < 320; x++)
			gfx_lo[y][x] = C_BG;
		memset(&gfx_zb[y][0], 0, 320 * sizeof(float));
	}
	shelf_draw_lo_at(&sc->sh, &it, n, dx, dy, views_place.ledge_dy,
			 top, y1 < FACE_CUT ? y1 : FACE_CUT,
			 views_place.fade > 0 ? y0 : top,
			 y1 < FACE_CUT ? y1 : FACE_CUT,
			 sc->bare ? views_place.fade : 1.0f);
	/* the hint row's page, under the front */
	for (y = y0 > FACE_CUT ? y0 : FACE_CUT; y < y1 && y < 240; y++) {
		PF(clear_px, 320);
		for (x = 0; x < 320; x++)
			gfx_lo[y][x] = C_BG;
		memset(&gfx_zb[y][0], 0, 320 * sizeof(float));
	}
}

/* The model's dirty rectangle alone, the page at rest: the shelf behind
 * it and the model, within the lo columns x0..x1 and rows y0..y1 */
static void ledge_draw_rect(struct ledge *l, int x0, int y0, int x1, int y1)
{
	struct scene *sc = &l->s[l->cur];
	struct r3d_item it;
	int n, top, y, x, cut1;

	if (!sc->have)
		return;
	n = scene_item(l, &it);
	top = y0 > SCENE_Y ? y0 : SCENE_Y;
	for (y = y0; y < top && y < y1; y++) {
		for (x = x0; x < x1; x++)
			gfx_lo[y][x] = C_BG;
		memset(&gfx_zb[y][x0], 0,
		       (size_t)(x1 - x0) * sizeof(float));
	}
	cut1 = y1 < FACE_CUT ? y1 : FACE_CUT;
	if (top < cut1)
		shelf_draw_lo_rect(&sc->sh, &it, n, 0, 0, 0, top, cut1, top,
				   cut1, 1.0f, x0, x1);
	for (y = y0 > FACE_CUT ? y0 : FACE_CUT; y < y1; y++) {
		for (x = x0; x < x1; x++)
			gfx_lo[y][x] = C_BG;
		memset(&gfx_zb[y][x0], 0,
		       (size_t)(x1 - x0) * sizeof(float));
	}
}

static void sys_draw_rect(int x0, int y0, int x1, int y1)
{
	ledge_draw_rect(&ls, x0, y0, x1, y1);
}

static void games_draw_rect(int x0, int y0, int x1, int y1)
{
	ledge_draw_rect(&lg, x0, y0, x1, y1);
}

/* the text column's foot: above the ledge, clear of its back edge */
static int text_bottom(const struct ledge *l)
{
	const struct scene *sc = &l->s[l->cur];

	return (sc->have ? sc->back : TOP_LEDGE) - 4;
}

/* the rows a floating or turning model takes this frame and took the last */
static int scene_rows(struct ledge *l, int *y0, int *y1)
{
	struct r3d_item it;
	int r0 = 240, r1 = 0, x0 = 320, x1 = 0;
	int moving = l->spin.on || float_on();

	if (moving && scene_item(l, &it)) {
		r3d_bbox(&it);
		r0 = it.bbox[1] - 1 > 0 ? it.bbox[1] - 1 : 0;
		r1 = it.bbox[3] + 1 < FACE_CUT ? it.bbox[3] + 1 : FACE_CUT;
		x0 = it.bbox[0] - 1 > 0 ? it.bbox[0] - 1 : 0;
		x1 = it.bbox[2] + 1 < 320 ? it.bbox[2] + 1 : 320;
	}
	*y0 = r0;
	*y1 = r1;
	if (l->r1 > l->r0) {
		*y0 = l->r0 < *y0 ? l->r0 : *y0;
		*y1 = l->r1 > *y1 ? l->r1 : *y1;
	}
	l->r0 = r0;
	l->r1 = r1;
	/* the same columns, for a frame that redraws just the model's
	 * rectangle (rect()) */
	l->ux0 = x0;
	l->ux1 = x1;
	if (l->rx1 > l->rx0) {
		l->ux0 = l->rx0 < l->ux0 ? l->rx0 : l->ux0;
		l->ux1 = l->rx1 > l->ux1 ? l->rx1 : l->ux1;
	}
	l->rx0 = x0;
	l->rx1 = x1;
	l->uy0 = *y1 > *y0 ? *y0 : 0;
	l->uy1 = *y1 > *y0 ? *y1 : 0;
	if (l->ux1 <= l->ux0)
		l->ux0 = l->ux1 = 0;
	return *y1 > *y0;
}

/* the model's dirty rectangle, when the page is at rest and it is the
 * only thing moving: the frame redraws just these lo columns and rows */
static int ledge_rect(const struct ledge *l, int *x0, int *y0, int *x1,
		      int *y1)
{
	if (placed() || l->uy1 <= l->uy0 || l->ux1 <= l->ux0)
		return 0;
	/* clear of the page's text, the header and the spines' band: the
	 * model alone is in here (the text column is on the model's side
	 * of the screen, right to left the other way round). Top: the
	 * breadcrumb's size 15 glyphs reach row 73 at most (Arabic's
	 * descenders), so the rectangle keeps two rows below it. */
	if (2 * l->uy0 < PAGE_TOP + 2 || 2 * l->uy1 > 274)
		return 0;
	if (rtl_on() ? 2 * l->ux0 < 640 - TEXT_X : 2 * l->ux1 > TEXT_X)
		return 0;
	*x0 = l->ux0;
	*y0 = l->uy0;
	*x1 = l->ux1;
	*y1 = l->uy1;
	return 1;
}

static int sys_rect(int *x0, int *y0, int *x1, int *y1)
{
	return ledge_rect(&ls, x0, y0, x1, y1);
}

static int games_rect(int *x0, int *y0, int *x1, int *y1)
{
	return ledge_rect(&lg, x0, y0, x1, y1);
}

/* a page drawn off its place, or before it was seen, shows its pick as it
 * rests (no spin) */
static void ledge_placed(struct ledge *l, int key, int sys, int game)
{
	if (!l->shown || l->key != key || l->sys != sys || l->game != game ||
	    l->spin.on || !slot_ready(&l->s[l->cur], key))
		ledge_snap(l, key, sys, game);
	if (l->s[!l->cur].have)
		slot_free(&l->s[!l->cur]);
	l->seen = now_ms();
}

static void ledge_free(struct ledge *l)
{
	slot_free(&l->s[0]);
	slot_free(&l->s[1]);
	l->shown = 0;
	spin_stop(&l->spin);
	l->r0 = l->r1 = 0;
	l->rx0 = l->rx1 = 0;
	l->ux0 = l->uy0 = l->ux1 = l->uy1 = 0;
}

/* ------------------------------------------------------------- Systems */

static void sys_spine(int i, uint16_t *c, const char **name, int *count)
{
	const struct gsystem *s = games_get(i);

	*c = sys_color(i);
	*name = s ? s->name : "";
	*count = -1;
}

static void sys_draw_lo(int y0, int y1)
{
	if (games_nshown() <= 0) {
		/* the empty page has the screen (emptyhome.c) */
		scene_clear(y0, y1);
		return;
	}
	if (placed() || !ls.shown)
		ledge_placed(&ls, sel_sys, sel_sys, 0);
	scene_lo(&ls, y0, y1);
}

static int sys_rows(int *y0, int *y1)
{
	int has = scene_rows(&ls, y0, y1);
	int o0 = 240, o1 = 0;

	row_band(&rs, &o0, &o1);
	if (o1 > o0) {
		if (!has || o0 < *y0)
			*y0 = o0;
		if (!has || o1 > *y1)
			*y1 = o1;
		has = 1;
	}
	return has;
}

static void sys_page(void);

static void sys_draw(void)
{
	int was[4];

	page_clip(was);
	sys_page();
	page_unclip(was);
}

static void sys_page(void)
{
	const struct gsystem *s;
	char buf[160];
	int n = games_nshown(), x = TEXT_X + top_dx(), y;
	int dy = 2 * views_place.ledge_dy, cx0, cy0, cx1, cy1;

	if (n <= 0)
		return;
	if (sel_sys < 0 || sel_sys >= n)
		sel_sys = sel_sys < 0 ? 0 : n - 1;
	/* (the upper shelf is the 3D frame's: sys_draw_lo()) */
	row_draw(&rs, sel_sys, n, sys_spine);
	s = games_get(sel_sys);
	if (!s)
		return;
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	if (clip_in(TEXT_X, DISP_TOP + dy, SH_X1 - TEXT_X,
		    text_bottom(&ls) - DISP_TOP)) {
		y = big_name(x, DISP_TOP + 22 + dy, s->name, 0);
		snprintf(buf, sizeof(buf), i18n_ntr("%d Games", s->ngames),
			 s->ngames);
		rtl_text_start(x, y + 6, 16, C_INK2, buf);
	}
	gfx_set_clip(cx0, cy0, cx1, cy1);	/* rtl: same - the clip as it was */
}

static int sys_key(int k)
{
	int n = games_nshown(), s;

	if (n <= 0)
		return 0;
	s = row_key(&rs, k, sel_sys, n);
	if (s < 0) {
		/* L2 and R2: five systems on or back */
		if (rtl_key_side(k) == K_L2)
			s = sel_sys - 5;
		else if (rtl_key_side(k) == K_R2)
			s = sel_sys + 5;
		else
			return 0;
		s = s < 0 ? 0 : s >= n ? n - 1 : s;
	}
	sel_sys = s;
	scroll = scroll_target = (float)s;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: t=%lld ms: shelfview pick sys=%d\n", now_ms(),
		s);
#endif
	return 1;
}

static int sys_tick(double dt)
{
	static int shown = -1;
	int n = games_nshown(), r = 0;

	if (n <= 0)
		return 0;
	if (sel_sys >= n)
		sel_sys = n - 1;
	if (sel_sys != shown) {
		shown = sel_sys;
		r = 1;		/* the new console's text */
	}
	/* the console on the ledge: a new one once the pick rests */
	r |= ledge_tick(&ls, sel_sys, sel_sys, 0, dt);
	/* the row glides in its own band: only its rows are dirty */
	if (row_step(&rs, sel_sys, n, (unsigned)n, dt) || rs.lift < 1.0f)
		r |= 2;
	return r;
}

static void sys_release(void)
{
	ledge_free(&ls);
}

const struct view shelfview_systems = {
	.id = "shelf",
	.name = N_("Shelf"),
	.draw_lo = sys_draw_lo,
	.draw = sys_draw,
	.key = sys_key,
	.tick = sys_tick,
	.release = sys_release,
	.mock = viewcards_mock_home_shelf,
	.draws_moves = 1,
	.rows = sys_rows,
	.fills_lo = 1,
	.rect = sys_rect,
	.draw_lo_rect = sys_draw_rect,
};

/* --------------------------------------------------------------- Games */

static void game_spine(int i, uint16_t *c, const char **name, int *count)
{
	*c = game_color(i);
	*name = cur_games[i].name;
	*count = cur_games[i].dir ? cur_games[i].nsub : -1;
}

/* an RGB565 picture scaled into a box w x h at x, y (design x; the picture
 * itself is not mirrored), nearest pixel; whole pixels when it is at least
 * twice its size */
static void picture(const uint16_t *px, int pw, int ph, int x, int y, int w,
		    int h)
{
	/* the source column of each screen column, worked out once (a
	 * division a pixel is slow on the console) */
	static uint16_t col[640];
	int cx0, cy0, cx1, cy1, sx = rtl_x(x, w), r, c, c0, c1;

	if (w <= 0 || h <= 0 || w > 640)
		return;
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	c0 = cx0 - sx > 0 ? cx0 - sx : 0;
	c1 = cx1 - sx < w ? cx1 - sx : w;
	for (c = c0; c < c1; c++)
		col[c] = (uint16_t)(c * pw / w);
	for (r = 0; r < h; r++) {
		int yy = y + r;
		const uint16_t *src;

		if (yy < cy0 || yy >= cy1)
			continue;
		src = px + (size_t)(r * ph / h) * (size_t)pw;
		for (c = c0; c < c1; c++)
			gfx_hi[yy][sx + c] = src[col[c]];
	}
}

/* the size a picture pw x ph is shown at in a box bw x bh: as large as
 * fits, in whole steps from twice its size */
static void fit(int pw, int ph, int bw, int bh, int *w, int *h)
{
	float s = (float)bw / (float)pw < (float)bh / (float)ph ?
		  (float)bw / (float)pw : (float)bh / (float)ph;

	if (s >= 2.0f)
		s = floorf(s);
	*w = (int)((float)pw * s);
	*h = (int)((float)ph * s);
}

/* a picture standing on the upper shelf, its middle at mx (design x), its
 * foot at foot: a shadow behind it and a thin frame */
static void stand(const uint16_t *px, int pw, int ph, int mx, int foot,
		  int bw, int bh)
{
	int w, h, x, y;

	if (pw <= 0 || ph <= 0)
		return;
	fit(pw, ph, bw, bh, &w, &h);
	x = mx - w / 2;
	y = foot - h;
	gfx_fill(rtl_x(x + 6, w), y + 6, w, h - 6,
		 shade(C_BG, theme_is_dark() ? -0.5f : -0.18f));
	gfx_fill(rtl_x(x - 1, w + 2), y - 1, w + 2, h + 1,
		 shade(C_BG, theme_is_dark() ? 0.25f : -0.45f));
	picture(px, pw, ph, x, y, w, h);
}

/* no box art: a box in the spine's colour with the name on it */
static void plain_box(int g, int mx, int foot)
{
	uint16_t c = game_color(g), ink = ink_on(c);
	int w = 150, h = 170, x = mx - w / 2, y = foot - h, cx0, cy0, cx1, cy1;

	gfx_fill(rtl_x(x + 6, w), y + 6, w, h - 6,
		 shade(C_BG, theme_is_dark() ? -0.5f : -0.18f));
	gfx_fill(rtl_x(x, w), y, w, h, c);
	gfx_fill(rtl_x(x, w), y, w, 10, shade(c, -0.22f));
	gfx_fill(rtl_x(x + 10, w - 20), y + 22, w - 20, 1, ink);
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	if (clip_in(x + 12, y + 30, w - 24, h - 40))
		gfx_text_para(rtl_x(x + 12, w - 24), y + 34, 20, 24, w - 24,
			      ink, cur_games[g].name);
	gfx_set_clip(cx0, cy0, cx1, cy1);	/* rtl: same - the clip as it was */
}

/* The pick on the ledge as the Game carousel shows it: its cartridge (or
 * disc, card...) in its colour with its box art on the label, a folder its
 * model with its first games in the pocket (scene_item()). A system
 * without a media model: its box art flat (games_display()). */
static int ledge_key(int g)
{
	int ms;

	if (cur_games[g].dir && games_folder())
		return FOLDER_KEY;
	/* a favourite wears its own system's cartridge */
	ms = games_game_sys(cur_sys, g);
	return ms >= 0 ? ms : cur_sys;
}

static int games_pick(void)
{
	return sel_game >= 0 && sel_game < cur_ngames ? sel_game : 0;
}

static void games_draw_lo(int y0, int y1)
{
	int g;

	if (cur_ngames <= 0) {
		scene_clear(y0, y1);	/* the page alone */
		return;
	}
	g = games_pick();
	if (placed() || !lg.shown)
		ledge_placed(&lg, ledge_key(g), cur_sys, g);
	scene_lo(&lg, y0, y1);
}

static int games_rows(int *y0, int *y1)
{
	int has = scene_rows(&lg, y0, y1);
	int o0 = 240, o1 = 0;

	row_band(&rg, &o0, &o1);
	if (o1 > o0) {
		if (!has || o0 < *y0)
			*y0 = o0;
		if (!has || o1 > *y1)
			*y1 = o1;
		has = 1;
	}
	return has;
}

/* the display without a model: the pick's box art, flat; a folder's first
 * games' pictures, the first in front */
static void games_display(int g, int dx, int dy)
{
	/* on the ledge's top, a little in from its front */
	int mx = DISP_X + DISP_W / 2 + dx, foot = TOP_LEDGE - 10 + dy, k, w, h;
	int bh = TOP_LEDGE - 10 - DISP_TOP;
	const uint16_t *px;

	if (cur_games[g].dir) {
		struct gpreview pv;
		int shown = 0;

		games_folder_preview(cur_sys, g, &pv);
		for (k = pv.n - 1; k >= 0; k--) {
			if (!pv.px[k])
				continue;
			/* the ones behind stand further in and higher up */
			stand(pv.px[k], pv.w[k], pv.h[k], mx + 34 * k - 34,
			      foot - 14 * k, DISP_W - 80, bh - 30);
			shown++;
		}
		if (!shown)
			plain_box(g, mx, foot);
		return;
	}
	px = games_label(cur_sys, g, &w, &h);
	if (px)
		stand(px, w, h, mx, foot, DISP_W, bh);
	else
		plain_box(g, mx, foot);
}

/* "1992 · Beat'em Up" */
static void meta_text(char *t, size_t n, const struct gmeta *m)
{
	size_t k = 0;

	t[0] = 0;
	if (m->year)
		k += (size_t)snprintf(t, n, "%u", m->year);
	if (m->genre[0] && k < n)
		snprintf(t + k, n - k, "%s%.*s", m->year ? DOT : "",
			 GMETA_GENRE_MAX, m->genre);
}

/* what is known of the pick, in the text column */
static void games_text(int g, int x, int y)
{
	const struct ggame *gm = &cur_games[g];
	const struct gmeta *m = &gm->meta;
	int ms = games_game_sys(cur_sys, g);
	const struct gsystem *s = games_get(ms >= 0 ? ms : cur_sys);
	const char *note = views_game_note(gm);
	char buf[160], t[96];

	if (s) {
		gfx_text_fit(buf, sizeof(buf), 15, TEXT_W, s->name);
		rtl_text_start(x, y, 15, C_ACCENT, buf);
	}
	y = big_name(x, y + 24, gm->name, gm->fav) + 6;
	if (gm->dir) {
		snprintf(t, sizeof(t), i18n_ntr("%d Games", gm->nsub), gm->nsub);
		rtl_text_start(x, y, 16, C_INK2, t);
		return;
	}
	if (note) {
		/* why it does not start, or what it needs: in place of the
		 * rest, which would invite A */
		gfx_text_para(rtl_x(x, TEXT_W), y, 15, 20, TEXT_W, C_INK2, note);
		return;
	}
	/* the stars, then the year and the genre (no players: the text
	 * stays above the ledge, and it says the least) */
	if (m->rating >= 0) {
		stars_draw(x, y + 2, 14, m->rating, C_ACCENT, C_INK3);
		y += 24;
	}
	meta_text(t, sizeof(t), m);
	if (t[0]) {
		gfx_text_fit(buf, sizeof(buf), 15, TEXT_W, t);
		rtl_text_start(x, y, 15, C_INK2, buf);
	}
}

static void games_page(void);

static void games_draw(void)
{
	int was[4];

	page_clip(was);
	games_page();
	page_unclip(was);
}

static void games_page(void)
{
	int g = sel_game >= 0 && sel_game < cur_ngames ? sel_game : 0;
	int ldx = top_dx(), ldy = 2 * views_place.ledge_dy, cx0, cy0, cx1, cy1;

	/* the folder emptied (the card was changed): only B */
	if (cur_ngames <= 0)
		return;
	/* (the ledge and the model are the 3D frame's: games_draw_lo()) */
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	/* the display goes with the model's place (the launch lifts it off
	 * the top), its text with the ledge's */
	if (lg.s[lg.cur].have && !lg.s[lg.cur].model &&
	    clip_in(SH_X0, 0, SH_X1 - SH_X0, TOP_LEDGE + ldy))
		games_display(g, 2 * views_place.model_dx,
			      2 * views_place.model_dy);
	gfx_set_clip(cx0, cy0, cx1, cy1);	/* rtl: same - the clip as it was */
	if (clip_in(TEXT_X + ldx, DISP_TOP + ldy, SH_X1 - TEXT_X,
		    text_bottom(&lg) - DISP_TOP))
		games_text(g, TEXT_X + ldx, DISP_TOP + 6 + ldy);
	gfx_set_clip(cx0, cy0, cx1, cy1);	/* rtl: same - the clip as it was */
	row_draw(&rg, g, cur_ngames, game_spine);
}

static int games_key(int k)
{
	int s;

	if (cur_ngames <= 0)
		return 0;
	s = row_key(&rg, k, sel_game, cur_ngames);
	if (s < 0) {
		if (k != K_L2 && k != K_R2)
			return 0;
		/* the jump by first letter, toward the shoulder's side */
		views_letter_jump(rtl_key_side(k) == K_R2 ? 1 : -1);
		s = sel_game;
	}
	sel_game = s;
	gscroll = gscroll_target = (float)s;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: t=%lld ms: shelfview pick game=%d\n", now_ms(),
		s);
#endif
	return 1;
}

/* the pick's label is the ledge's to read (ledge_tick(), ledge_swap()):
 * it stands with a model that is about to take the pick, and nothing else
 * of the page shows the label. Without a model the page draws the box art
 * itself (games_display()) */
static int ledge_reads(const struct ledge *l, int key, int sys, int game)
{
	return l->shown && l->s[l->cur].have && l->s[l->cur].model &&
	       l->key == key && key != FOLDER_KEY &&
	       (l->sys != sys || l->game != game);
}

static int games_tick(double dt)
{
	static int shown = -1, reading;
	int g, r = 0;

	if (cur_ngames <= 0)
		return 0;
	g = sel_game >= 0 && sel_game < cur_ngames ? sel_game : 0;
	if (g != shown) {
		shown = g;
		r = 1;		/* the display and its text: the new pick */
	}
	/* the pick's pictures, one read a frame (a held button reads none
	 * until the row has caught up) */
	if (!rg.g.live || rg.pos == (float)rg.off) {
		if (cur_games[g].dir) {
			struct gpreview pv;

			/* drawn again while pictures come in, and once after
			 * the last one read (the call that read it says no
			 * more) */
			games_folder_preview(cur_sys, g, &pv);
			if (pv.more || reading)
				r = 1;
			reading = pv.more;
		} else if (games_label_state(cur_sys, g) == 0 &&
			   !ledge_reads(&lg, ledge_key(g), cur_sys, g)) {
			games_label_load(cur_sys, g);
			r = 1;
		}
	}
	if (row_step(&rg, g, cur_ngames,
		     games_lists_gen ^ (unsigned)cur_sys << 20 ^
		     (unsigned)games_dir_depth(cur_sys) << 16, dt) ||
	    rg.lift < 1.0f)
		r |= 2;
	/* the ledge: another model (a folder's, the system's medium) turns
	 * in on a pick */
	r |= ledge_tick(&lg, ledge_key(g), cur_sys, g, dt);
	return r;
}

static void games_release(void)
{
	ledge_free(&lg);
}

const struct view shelfview_games = {
	.id = "shelf",
	.name = N_("Shelf"),
	.draw_lo = games_draw_lo,
	.draw = games_draw,
	.key = games_key,
	.tick = games_tick,
	.release = games_release,
	.mock = viewcards_mock_game_shelf,
	.draws_moves = 1,
	.rows = games_rows,
	.fills_lo = 1,
	.rect = games_rect,
	.draw_lo_rect = games_draw_rect,
};
