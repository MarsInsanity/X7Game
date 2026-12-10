// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * toast - the toast, see toast.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "ease.h"
#include "gfx.h"
#include "layer.h"
#include "main.h"
#include "motion.h"
#include "toast.h"

#define T_SIZE		16	/* the text */
#define T_TEXT_H	19	/* its ascent and descent */
#define T_LINE		21	/* from one line to the next */
#define T_PAD_X		16
#define T_PAD_Y		12
#define T_BOTTOM	434	/* a clear gap above the hints (450) */
#define T_MAX_W		512	/* 80 % of the screen */
#define T_MAX_H		(2 * T_PAD_Y + T_TEXT_H + T_LINE)
#define T_TEXT_W	(T_MAX_W - 2 * T_PAD_X)
#define T_RADIUS	14	/* the corners: a rounded box, not a pill
				   (Android 5 to 11) */
#define T_LIFE		4000	/* ms, the fade-out included */
#define T_FADE_IN	150
#define T_FADE_OUT	200

struct box {
	int x, y, w, h, r, n;
	char line[2][160];
};

char toast[160];
long long toast_until;
static long long toast_from;	/* when it came (the fade-in starts) */
static int seq;			/* bumped by every new message */

/* the box of the message up (laid out once per message), and what is on
 * the screen: the layer (layer.h) */
static struct box cur;
static int cur_seq = -1;
static uint16_t under[T_MAX_H * T_MAX_W];
static struct layer tl = LAYER_INIT(under, T_MAX_W, T_MAX_H);

/* what the layer draws: a box in two colours */
struct box_look {
	const struct box *b;
	uint16_t bg, ink;
};

/* ------------------------------------------------------------ the look */

static int fits(const char *s, size_t n)
{
	char b[160];

	if (n >= sizeof(b))
		return 0;
	memcpy(b, s, n);
	b[n] = 0;
	return gfx_text_width(T_SIZE, b) <= T_TEXT_W;
}

/* one line when it fits; else the words that fit on the first line and
 * the rest on the second, cut with "..." when that is still too long (a
 * word longer than a line is cut between two characters) */
static void layout(const char *msg, struct box *b)
{
	size_t len = strlen(msg), cut = 0, i;
	const char *rest;
	int w, w1;

	memset(b, 0, sizeof(*b));
	if (gfx_text_width(T_SIZE, msg) <= T_TEXT_W) {
		snprintf(b->line[0], sizeof(b->line[0]), "%s", msg);
		b->n = 1;
	} else {
		for (i = 1; i < len; i++) {
			if (msg[i] != ' ')
				continue;
			if (!fits(msg, i))
				break;
			cut = i;
		}
		if (!cut)
			for (i = 1; i < len; i++) {
				if (((unsigned char)msg[i] & 0xC0) == 0x80)
					continue;	/* inside a character */
				if (!fits(msg, i))
					break;
				cut = i;
			}
		snprintf(b->line[0], sizeof(b->line[0]), "%.*s", (int)cut,
			 msg);
		for (rest = msg + cut; *rest == ' '; rest++)
			;
		gfx_text_fit(b->line[1], sizeof(b->line[1]), T_SIZE, T_TEXT_W,
			     rest);
		b->n = 2;
	}
	w = gfx_text_width(T_SIZE, b->line[0]);
	w1 = b->n > 1 ? gfx_text_width(T_SIZE, b->line[1]) : 0;
	if (w1 > w)
		w = w1;
	b->h = b->n == 1 ? 2 * T_PAD_Y + T_TEXT_H : T_MAX_H;
	b->r = T_RADIUS;
	b->w = w + 2 * T_PAD_X;
	if (b->w < b->h)
		b->w = b->h;
	if (b->w > T_MAX_W)
		b->w = T_MAX_W;
	b->x = 320 - b->w / 2;
	b->y = T_BOTTOM - b->h;
}

/* the box and its text, opaque (the layer fades it) */
static void draw_box(const void *ctx)
{
	const struct box_look *k = ctx;
	const struct box *b = k->b;
	int i;

	gfx_round_rect(b->x, b->y, b->w, b->h, b->r, k->bg);
	for (i = 0; i < b->n; i++)
		gfx_text_center(320, b->y + T_PAD_Y + i * T_LINE, T_SIZE,
				k->ink, b->line[i]);
}
/* ----------------------------------------------------------- the time */

/* Reduce motion: half the fade with Mild, none with Max */
static int fade_ms(int ms)
{
	if (motion_level() == MOTION_MAX)
		return 0;
	return motion_level() == MOTION_MILD ? ms / 2 : ms;
}

int toast_fade_in_ms(void)
{
	return fade_ms(T_FADE_IN);
}

int toast_alpha_at(long long from, long long until)
{
	long long now = now_ms();
	int fi = fade_ms(T_FADE_IN), fo = fade_ms(T_FADE_OUT), a = 32;

	if (now >= until || now < from)
		return 0;
	/* it comes in on LinearOutSlowIn and goes out on FastOutLinearIn,
	 * Material's curves for what enters and what leaves */
	if (fi > 0 && now - from < fi)
		a = (int)(32.0f * ease_losi((float)(now - from) / fi) + 0.5f);
	if (fo > 0 && until - now < fo) {
		float p = 1.0f - (float)(until - now) / fo;
		int b = (int)(32.0f * (1.0f - ease_foli(p)) + 0.5f);

		if (b < a)
			a = b;
	}
	return a < 0 ? 0 : a > 32 ? 32 : a;
}

static int alpha_raw(void)
{
	return toast[0] ? toast_alpha_at(toast_from, toast_until) : 0;
}

/* the alpha of this frame (toast_tick()): what decides the rows and what
 * is drawn must not read the clock twice, or a toast that ends between
 * the two would be drawn in rows that were not redrawn */
static int frame_a;

void toast_tick(void)
{
	frame_a = alpha_raw();
	/* gone and off the screen: no message, nothing to look at in the
	 * frames to come */
	if (toast[0] && !frame_a && now_ms() >= toast_until && !tl.on)
		toast[0] = 0;
}

static int alpha_now(void)
{
	return frame_a;
}

void set_toast(const char *msg)
{
	long long now = now_ms();
	int up = alpha_raw() > 0;

	snprintf(toast, sizeof(toast), "%s", msg);
	seq++;
	/* one that is up is replaced as Android does it: the new message at
	 * once, no fade out and in again */
	toast_from = up ? now - toast_fade_in_ms() : now;
	toast_until = now + T_LIFE;
}

/* ----------------------------------------------------- on the screen */

static void colours(uint16_t *bg, uint16_t *ink)
{
	*bg = C_SURFACE;
	*ink = C_INK;
#ifdef X7_HEADLESS
	/* the test build can show the other look the owner may pick: the
	 * classic dark-grey toast with white text */
	if (getenv("X7FE_TOAST_CLASSIC")) {
		*bg = RGB(0x32, 0x32, 0x32);
		*ink = RGB(255, 255, 255);
	}
#endif
}

static const struct box *box_now(void)
{
	if (cur_seq != seq) {
		layout(toast, &cur);
		cur_seq = seq;
	}
	return &cur;
}

void draw_toast_if_up(void)
{
	int a = alpha_now();
	struct box_look k;

	k.b = a > 0 ? box_now() : &cur;
	colours(&k.bg, &k.ink);
	layer_draw(&tl, k.b->x, k.b->y, k.b->w, k.b->h, a, seq, draw_box, &k);
}

int toast_changed(void)
{
	if (!toast[0] && !tl.alpha)
		return 0;	/* no toast, nothing to do */
	return layer_changed(&tl, alpha_now(), seq);
}

int toast_animating(void)
{
	long long now = now_ms();

	if (toast_changed())
		return 1;
	/* fading in from 0, or fading out */
	return toast[0] && now < toast_until && alpha_raw() < 32;
}

int toast_rows(int *y0, int *y1)
{
	int a = alpha_now();
	const struct box *b = a > 0 ? box_now() : &cur;

	return layer_rows(&tl, a, b->y, b->h, y0, y1);
}

int toast_can_repaint(void)
{
	return layer_can_repaint(&tl);
}

int toast_shown_rows(int *y0, int *y1)
{
	*y0 = tl.y;
	*y1 = tl.y + tl.h;
	return tl.on;
}

void toast_repaint(void)
{
	layer_restore(&tl);
	draw_toast_if_up();
}

void toast_draw_at(const char *msg, int alpha, uint16_t bg, uint16_t ink)
{
	/* the in-game menu's toast: a layer of its own (the menu is drawn
	 * whole every time) over the frontend's buffer, which holds
	 * nothing the frontend can use any more: its screen is gone while
	 * the game runs, and its first frame back is a whole one */
	struct layer l = LAYER_INIT(under, T_MAX_W, T_MAX_H);
	struct box b;
	struct box_look k;

	if (alpha <= 0 || !msg[0])
		return;
	tl.under_ok = 0;
	layout(msg, &b);
	k.b = &b;
	k.bg = bg;
	k.ink = ink;
	layer_draw(&l, b.x, b.y, b.w, b.h, alpha, 0, draw_box, &k);
}