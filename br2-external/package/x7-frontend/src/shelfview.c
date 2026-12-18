// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * shelfview - the Shelf views of the Games tab, see shelfview.h.
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "colors.h"
#include "ease.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "gmeta.h"
#include "i18n.h"
#include "input.h"
#include "listview.h"
#include "main.h"
#include "mirror.h"
#include "motion.h"
#include "r3d.h"
#include "scenes.h"
#include "shelfview.h"
#include "stars.h"
#include "theme.h"
#include "ui.h"
#include "viewcards.h"
#include "views.h"

/* The bookcase, screen px in the left-to-right design. The upper shelf's
 * top is TOP_LEDGE: the display stands on it, in its column DISP_X ..
 * DISP_X + DISP_W from DISP_TOP down; its text in the column right of it.
 * The lower shelf's top is FOOT: the spines stand on it, between SH_X0 and
 * SH_X1. Both shelves are a top face LEDGE_H deep over a front LIP_H high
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
#define DISP_TOP	88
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
/* the console set down on the upper shelf after a new pick, lo px */
#define DROP		10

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

/* a shelf from x0 to x1 (design x) whose top face starts at y */
static void ledge(int x0, int x1, int y)
{
	int w = x1 - x0;

	gfx_fill(rtl_x(x0, w), y, w, LEDGE_H, wood_top());
	gfx_fill(rtl_x(x0, w), y, w, 1, shade(wood_top(), 0.25f));
	gfx_fill(rtl_x(x0, w), y + LEDGE_H, w, LIP_H, wood_front());
	gfx_fill(rtl_x(x0, w), y + LEDGE_H + LIP_H - 1, w, 1,
		 shade(wood_front(), -0.3f));
	/* the shadow under it, fading into the page */
	gfx_fill(rtl_x(x0 + 4, w - 8), y + LEDGE_H + LIP_H, w - 8, 2,
		 shade(C_BG, theme_is_dark() ? -0.45f : -0.16f));
	gfx_fill(rtl_x(x0 + 8, w - 16), y + LEDGE_H + LIP_H + 2, w - 16,
		 SHADOW_H - 2, shade(C_BG, theme_is_dark() ? -0.25f : -0.07f));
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

	if (picked) {
		/* the outline, round the spine (and a folder's tab) with two
		 * pixels of page between */
		int up = count >= 0 ? 8 : 4;

		gfx_round_rect(rtl_x(x - 4, w + 8), y - up, w + 8, h + up, 4,
			       C_ACCENT);
		gfx_fill(rtl_x(x - 2, w + 4), y - up + 2, w + 4, h + up - 2,
			 C_BG);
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
	return moving;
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
 * list's distances are for its narrower columns; the shelves run across
 * the screen, so the row goes left and the upper shelf right by more than
 * the screen's width, k of the way. Otherwise views.c's (a move between
 * the pages has none sideways). Screen px, the design's x. */
#define LAUNCH_DX	(SH_X1 + 40)

static int row_dx(void)
{
	if (views_place.fade > 0)
		return -(int)lroundf((float)LAUNCH_DX * views_place.fade);
	return views_place.rows_dx;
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
	int dy = views_place.rows_dy, foot = FOOT + dy, p = pitch(r);
	int off, i, i0, i1, x0 = SH_X0 + ROW_PAD + dx;
	char buf[24];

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
static int big_name(int x, int y, const char *s)
{
	char buf[160], rest[160];
	const char *next;
	size_t n = gfx_text_line(24, TEXT_W, s, &next);

	if (n >= sizeof(buf))
		n = sizeof(buf) - 1;
	memcpy(buf, s, n);
	buf[n] = 0;
	rtl_text_start(x, y, 24, C_INK, buf);
	if (!*next)
		return y + 30;
	gfx_text_fit(rest, sizeof(rest), 24, TEXT_W, next);
	rtl_text_start(x, y + 30, 24, C_INK, rest);
	return y + 60;
}

/* ------------------------------------------------- the upper shelf */

/* The upper shelf is drawn into the 3D frame (lo px), under the model that
 * stands on it, so the model's foot is on its top face, not at its back
 * edge: the face UP_FACE rows deep from UP_Y, its front UP_LIP rows, the
 * model's front edge FOOT_IN rows into the face, its shadow on the wood
 * round its foot. The model stands still (no floating); a new pick is set
 * down onto the shelf from DROP rows up, its shadow growing as it comes. */
#define UP_Y		(TOP_LEDGE / 2)
#define UP_FACE		5
#define UP_LIP		4
#define FOOT_IN		3

struct setdown {
	int key;	/* what stands there (-1: nothing yet) */
	float k;	/* 0..1 of the way down */
	long long seen;	/* the last tick */
};

static struct setdown sd_sys = { -1, 1.0f, 0 }, sd_game = { -1, 1.0f, 0 };

/* how far above the shelf it is this frame, lo px (Reduce motion: none) */
static float setdown_lift(const struct setdown *d)
{
	if (motion_level() != MOTION_OFF)
		return 0.0f;
	return DROP * (1.0f - ease_fosi(d->k));
}

/* a frame's time: 1 the pick changed (drawn whole), 3 it is coming down */
static int setdown_tick(struct setdown *d, int key, double dt)
{
	long long now = now_ms();
	int r = 0, away = now - d->seen > AWAY_MS;

	d->seen = now;
	if (key != d->key) {
		/* a page shown again (a move brought it): at rest at once;
		 * a new pick on the page: set down */
		d->k = d->key < 0 || away ? 1.0f : 0.0f;
		d->key = key;
		r = 1;
	}
	if (d->k < 1.0f) {
		d->k += (float)(dt * (double)motion_speed()) / EASE_SCROLL;
		d->k = d->k > 1.0f ? 1.0f : d->k;
		r |= 3;
	}
	return r;
}

/* a rect of the 3D frame (lo px, on the screen), rows within y0..y1 and
 * under the header */
static void lo_rect(int x0, int x1, int y, int h, uint16_t c, int y0, int y1)
{
	int r, x, top = y0 > PAGE_TOP / 2 ? y0 : PAGE_TOP / 2;

	x0 = x0 < 0 ? 0 : x0;
	x1 = x1 > 320 ? 320 : x1;
	for (r = y; r < y + h; r++) {
		if (r < top || r >= y1)
			continue;
		for (x = x0; x < x1; x++)
			gfx_lo[r][x] = c;
	}
}

/* the same for a box of the design (screen px, left to right), mirrored */
static void lo_box(int x, int w, int y, int h, uint16_t c, int y0, int y1)
{
	int sx = rtl_x(x, w);

	lo_rect(sx / 2, (sx + w + 1) / 2, y, h, c, y0, y1);
}

/* the foot's row for a model standing on the shelf (or lifted off it) */
static float foot_row(const struct setdown *d)
{
	return (float)(UP_Y + FOOT_IN + views_place.model_dy) -
	       setdown_lift(d);
}

/* The shelf where views.c places it, the shadow of the model it (it: NULL,
 * none) where it stands on it, then the model: rows y0..y1. */
static void upper_lo(struct r3d_item *it, const struct setdown *d,
		     int y0, int y1)
{
	uint16_t top = wood_top(), front = wood_front();
	int x = SH_X0 + top_dx(), w = SH_X1 - SH_X0;
	int y = UP_Y + views_place.ledge_dy, sh;

	lo_box(x, w, y, UP_FACE, top, y0, y1);
	lo_box(x, w, y, 1, shade(top, -0.12f), y0, y1);	/* the back edge */
	lo_box(x, w, y + UP_FACE - 1, 1, shade(top, 0.25f), y0, y1);
	lo_box(x, w, y + UP_FACE, UP_LIP, front, y0, y1);
	lo_box(x, w, y + UP_FACE + UP_LIP - 1, 1, shade(front, -0.3f), y0,
	       y1);
	lo_box(x + 4, w - 8, y + UP_FACE + UP_LIP, 1,
	       shade(C_BG, theme_is_dark() ? -0.45f : -0.16f), y0, y1);
	lo_box(x + 8, w - 16, y + UP_FACE + UP_LIP + 1, 2,
	       shade(C_BG, theme_is_dark() ? -0.25f : -0.07f), y0, y1);
	if (!it)
		return;
	/* the shadow on the face, round the foot: under it and a little
	 * either side, softer at the ends; smaller and lighter while the
	 * model is still coming down, none once the launch lifts it */
	if (views_place.fade <= 0 &&
	    views_place.model_dy == views_place.ledge_dy) {
		float k = 1.0f - setdown_lift(d) / (float)DROP;
		int x0 = it->bbox[0], x1 = it->bbox[2], m = (x1 - x0) / 10;

		x0 += (int)((float)m * (1.0f - k) * 2) - 2;
		x1 -= (int)((float)m * (1.0f - k) * 2) - 2;
		sh = 1 + (int)lroundf(2.0f * k);
		lo_rect(x0, x1, y + FOOT_IN - sh + 1, sh + 1,
			shade(top, -0.18f * k), y0, y1);
		lo_rect(x0 + 3, x1 - 3, y + FOOT_IN - sh + 2, sh,
			shade(top, -0.36f * k), y0, y1);
	}
	r3d_draw(it, y0 > PAGE_TOP / 2 ? y0 : PAGE_TOP / 2, y1);
}

/* ------------------------------------------------------------- Systems */

static void sys_spine(int i, uint16_t *c, const char **name, int *count)
{
	const struct gsystem *s = games_get(i);

	*c = sys_color(i);
	*name = s ? s->name : "";
	*count = -1;
}

/* the picked system's console standing on the upper shelf, in the display
 * column, where views.c places the page */
static int console_item(struct r3d_item *it)
{
	float cx = (float)rtl_px(DISP_X + DISP_W / 2) * 0.5f;

	if (games_nshown() <= 0 ||
	    scenes_console_item(it, sel_sys, cx, (float)UP_Y - 40, 0.72f))
		return 0;
	it->y += foot_row(&sd_sys) - (float)it->bbox[3];
	r3d_bbox(it);
	return 1;
}

static void sys_draw_lo(int y0, int y1)
{
	struct r3d_item it;

	if (games_nshown() <= 0)
		return;	/* the empty page has the screen (emptyhome.c) */
	upper_lo(console_item(&it) ? &it : NULL, &sd_sys, y0, y1);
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
		    TOP_LEDGE - DISP_TOP)) {
		y = big_name(x, DISP_TOP + 40 + dy, s->name);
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
	int n = games_nshown(), r = 0;

	if (n <= 0)
		return 0;
	if (sel_sys >= n)
		sel_sys = n - 1;
	/* a new console is set down onto the shelf; its text at once */
	r = setdown_tick(&sd_sys, sel_sys, dt);
	if (row_step(&rs, sel_sys, n, (unsigned)n, dt) || rs.lift < 1.0f)
		r |= 3;
	return r;
}

static void sys_release(void)
{
	sd_sys.key = -1;
	sd_sys.k = 1.0f;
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

/* The pick standing on the upper shelf as the Game carousel shows it: its
 * cartridge (or disc, card...) in its colour with its box art on the label,
 * a folder its model with its first games in the pocket. In the display
 * column, standing on the shelf (upper_lo()), where views.c places the
 * page (the launch lifts it off the top). 0: no model (the box art is
 * drawn flat instead, games_display()). */
#define MEDIA_SCALE	0.85f

static int shelf_media(struct r3d_item *it)
{
	float cx = (float)rtl_px(DISP_X + DISP_W / 2) * 0.5f;
	int g;

	if (cur_ngames <= 0)
		return 0;
	g = sel_game >= 0 && sel_game < cur_ngames ? sel_game : 0;
	if (scenes_media_item(it, g, cx, (float)UP_Y - 50, MEDIA_SCALE))
		return 0;
	it->y += foot_row(&sd_game) - (float)it->bbox[3];
	it->x += (float)(rtl_on() ? -views_place.model_dx :
			 views_place.model_dx);
	r3d_bbox(it);
	return 1;
}

static void games_draw_lo(int y0, int y1)
{
	struct r3d_item it;

	if (cur_ngames <= 0)
		return;
	upper_lo(shelf_media(&it) ? &it : NULL, &sd_game, y0, y1);
}

/* the display without a model: the pick's box art standing flat on the
 * upper shelf; a folder's first games' pictures, the first in front */
static void games_display(int g, int dx, int dy)
{
	int mx = DISP_X + DISP_W / 2 + dx, foot = TOP_LEDGE + dy, k, w, h;
	int bh = TOP_LEDGE - DISP_TOP;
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
	const struct gsystem *s = games_get(cur_sys);
	const char *note = views_game_note(gm);
	char buf[160], t[96];

	if (s) {
		gfx_text_fit(buf, sizeof(buf), 15, TEXT_W, s->name);
		rtl_text_start(x, y, 15, C_ACCENT, buf);
	}
	y = big_name(x, y + 24, gm->name) + 6;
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
	if (m->rating >= 0) {
		stars_draw(x, y + 2, 14, m->rating, C_ACCENT, C_INK3);
		y += 24;
	}
	meta_text(t, sizeof(t), m);
	if (t[0]) {
		gfx_text_fit(buf, sizeof(buf), 15, TEXT_W, t);
		rtl_text_start(x, y, 15, C_INK2, buf);
		y += 22;
	}
	if (m->players[0]) {
		int lw = gfx_text_width(15, T("Players")) + 10;

		rtl_text_start(x, y, 15, C_INK2, T("Players"));
		rtl_text_start(x + lw, y, 15, C_INK, m->players);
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
	/* (the upper shelf is the 3D frame's: games_draw_lo()) */
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	/* the display goes with the model's place (the launch lifts it off
	 * the top), its text with the ledge's */
	{
		struct r3d_item it;

		if (!shelf_media(&it) &&
		    clip_in(SH_X0, 0, SH_X1 - SH_X0, TOP_LEDGE + ldy))
			games_display(g, 2 * views_place.model_dx,
				      2 * views_place.model_dy);
	}
	gfx_set_clip(cx0, cy0, cx1, cy1);	/* rtl: same - the clip as it was */
	if (clip_in(TEXT_X + ldx, DISP_TOP + ldy, SH_X1 - TEXT_X,
		    TOP_LEDGE - DISP_TOP))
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
		} else if (games_label_state(cur_sys, g) == 0) {
			games_label_load(cur_sys, g);
			r = 1;
		}
	}
	/* the new pick is set down onto the shelf */
	r |= setdown_tick(&sd_game, g, dt);
	if (row_step(&rg, g, cur_ngames,
		     games_lists_gen ^ (unsigned)cur_sys << 20 ^
		     (unsigned)games_dir_depth(cur_sys) << 16, dt) ||
	    rg.lift < 1.0f)
		r |= 3;
	return r;
}

static void games_release(void)
{
	sd_game.key = -1;
	sd_game.k = 1.0f;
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
};
