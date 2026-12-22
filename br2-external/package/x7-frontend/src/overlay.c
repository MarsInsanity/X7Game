// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * overlay - the volume / brightness pill, see overlay.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "ease.h"
#include "pathof.h"
#include "gfx.h"
#include "icons.h"
#include "layer.h"
#include "frameclock.h"
#include "motion.h"
#include "overlay.h"
#include "theme.h"

#define OV_FILE		"/run/x7-overlay.state"
#define OV_W		44
#define OV_H		180
#define OV_R		22
#define OV_X		(640 - 16 - OV_W)
#define OV_Y		((480 - OV_H) / 2)
#define OV_ICON		24
#define OV_ICON_BOT	12	/* the icon's foot above the pill's */
#define OV_KEEP		1500	/* ms after the last change */
#define OV_FADE_IN	100
#define OV_FADE_OUT	200
#define POLL_MS		100

enum { K_VOLUME, K_BRIGHTNESS };

/* the file */
static long long next_poll;
static struct timespec stamp;
static off_t stamp_size = -1;
static int have_seq;		/* the first read only learns the seq */
static long seen_seq;

/* the pill */
static int kind, pct, cseq;
static long long from, until;

static uint16_t under[OV_W * OV_H];
static int frame_a;		/* the frame's alpha (overlay_tick()): read
				   once, as the toast's */
static int alpha_raw(void);
static struct layer ol = LAYER_INIT(under, OV_W, OV_H);

/* ---------------------------------------------------------- the file */

static void show(int k, int p)
{
	long long now = now_ms();
	int up = now < until && now >= from;

	kind = k;
	pct = p < 0 ? 0 : p > 100 ? 100 : p;
	cseq++;
	/* a step while it is up: the new level at once, no fade in again */
	from = up ? now - OV_FADE_IN : now;
	until = now + OV_KEEP + OV_FADE_OUT;
}

void overlay_tick(void)
{
	char path[600], buf[160], *line;
	long long now = now_ms();
	struct stat sb;
	long seq = -1;
	int k = -1, p = -1;
	FILE *f;
	size_t n;

	frame_a = alpha_raw();
	if (now < next_poll)
		return;
	next_poll = now + POLL_MS;
	path_of(path, sizeof(path), OV_FILE);
	if (stat(path, &sb)) {
		/* none (yet): nothing to show, and the first one to come is
		 * a step to show */
		if (!have_seq) {
			have_seq = 1;
			seen_seq = -1;
		}
		return;
	}
	if (sb.st_size == stamp_size && sb.st_mtim.tv_sec == stamp.tv_sec &&
	    sb.st_mtim.tv_nsec == stamp.tv_nsec)
		return;
	f = fopen(path, "re");
	if (!f)
		return;		/* tried again at the next look */
	n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = 0;
	for (line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
		if (!strncmp(line, "seq=", 4))
			seq = strtol(line + 4, NULL, 10);
		else if (!strcmp(line, "kind=volume"))
			k = K_VOLUME;
		else if (!strcmp(line, "kind=brightness"))
			k = K_BRIGHTNESS;
		else if (!strncmp(line, "percent=", 8))
			p = atoi(line + 8);
	}
	if (seq < 0 || k < 0 || p < 0)
		return;		/* half a file: not recorded, read again */
	stamp = sb.st_mtim;
	stamp_size = sb.st_size;
	/* what is there when the frontend starts is an old step */
	if (!have_seq) {
		have_seq = 1;
		seen_seq = seq;
		return;
	}
	if (seq != seen_seq) {
		seen_seq = seq;
		show(k, p);
		frame_a = alpha_raw();
	}
}

void overlay_resync(void)
{
	/* a game or an app ran: its steps were shown in it; the file's
	 * seq is learnt again, not shown, and any pill from before goes */
	have_seq = 0;
	stamp_size = -1;
	from = until = 0;
	frame_a = 0;
	next_poll = 0;
}

/* ----------------------------------------------------------- the pill */

/* Reduce motion: half the fades with Mild, none with Max */
static int fade_ms(int ms)
{
	if (motion_level() == MOTION_MAX)
		return 0;
	return motion_level() == MOTION_MILD ? ms / 2 : ms;
}

static int alpha_raw(void)
{
	long long now = now_ms();
	int fi = fade_ms(OV_FADE_IN), fo = fade_ms(OV_FADE_OUT), a = 32;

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

static int alpha_now(void)
{
	return frame_a;
}

static int icon_of(void)
{
	if (kind == K_BRIGHTNESS)
		return ICON_SUN;
	if (pct == 0)
		return ICON_MUTE;
	return pct <= 25 ? ICON_VOL0 : pct <= 50 ? ICON_VOL1 :
	       pct <= 75 ? ICON_VOL2 : ICON_VOL3;
}

/* the clip narrowed to rows y0..y1 */
static void clip_rows(int c[4], int y0, int y1)
{
	gfx_set_clip(c[0], y0 > c[1] ? y0 : c[1], c[2], y1 < c[3] ? y1 : c[3]);
}

/* the pill's colours: the theme's in the frontend, the emulators' own
 * dark ones over the in-game menu */
struct pill_look {
	uint16_t surface, fill, on_fill, ink;
};

static void draw_pill(const void *ctx)
{
	const struct pill_look *k = ctx;
	int c[4], fh = OV_H * pct / 100, ftop = OV_Y + OV_H - fh;
	int id = icon_of(), iw = icon_width(id, OV_ICON);
	int ix = OV_X + (OV_W - iw) / 2, iy = OV_Y + OV_H - OV_ICON_BOT -
					     OV_ICON;

	gfx_get_clip(&c[0], &c[1], &c[2], &c[3]);
	gfx_round_rect(OV_X, OV_Y, OV_W, OV_H, OV_R, k->surface);
	/* the level: the same pill in the fill colour, cut at its top */
	if (fh > 0) {
		clip_rows(c, ftop, 480);
		gfx_round_rect(OV_X, OV_Y, OV_W, OV_H, OV_R, k->fill);
	}
	/* the icon: the ink on the fill where the level covers it, the
	 * page's ink above it, so it reads on both in either theme */
	clip_rows(c, ftop, 480);
	icon_draw(id, ix, iy, OV_ICON, k->on_fill);
	clip_rows(c, 0, ftop);
	icon_draw(id, ix, iy, OV_ICON, k->ink);
	gfx_set_clip(c[0], c[1], c[2], c[3]);
}

void overlay_draw_if_up(void)
{
	struct pill_look k = { C_SURFACE, C_FILL, C_ONACC, C_INK };

	layer_draw(&ol, OV_X, OV_Y, OV_W, OV_H, alpha_now(), cseq, draw_pill,
		   &k);
}

/* ------------------------------------------------- over the in-game menu */

void overlay_menu_open(void)
{
	/* the steps made in the game were the emulator's to show: what the
	 * file holds now is learnt, not shown */
	overlay_resync();
}

int overlay_menu_tick(int *wait_ms)
{
	long long now;

	overlay_tick();
	now = now_ms();
	if (now >= from && now < until) {
		/* fading: every frame; staying: nothing to draw until the
		 * fade-out starts */
		long long out = until - fade_ms(OV_FADE_OUT);
		int w = frame_a < 32 || now >= out ? 16 : (int)(out - now);

		if (w < *wait_ms)
			*wait_ms = w;
	}
	/* the file is looked at as often as the frontend does */
	if (*wait_ms > POLL_MS)
		*wait_ms = POLL_MS;
	return layer_changed(&ol, frame_a, cseq);
}

void overlay_menu_draw(void)
{
	/* in game the pill is always the dark one (the emulators draw the
	 * same colours); the menu under it is drawn whole every time */
	static const struct pill_look k = {
		RGB(0x2C, 0x2C, 0x33), RGB(0x6A, 0x5E, 0xE0),
		RGB(0xF0, 0xF0, 0xF4), RGB(0xF0, 0xF0, 0xF4),
	};

	gfx_set_clip(0, 0, 640, 480);
	layer_draw(&ol, OV_X, OV_Y, OV_W, OV_H, alpha_now(), cseq, draw_pill,
		   &k);
}

void overlay_menu_close(void)
{
	/* the pixels kept were the menu's: the frontend's screen comes
	 * back whole, and the pill is learnt again from the file */
	ol.on = 0;
	ol.under_ok = 0;
	overlay_resync();
}

void overlay_poll_now(void)
{
	next_poll = 0;
}


int overlay_changed(void)
{
	if (!cseq)
		return 0;	/* it never showed */
	return layer_changed(&ol, alpha_now(), cseq);
}

int overlay_animating(void)
{
	long long now = now_ms();

	if (overlay_changed())
		return 1;
	return now < until && alpha_raw() < 32;
}

int overlay_rows(int *y0, int *y1)
{
	return layer_rows(&ol, alpha_now(), OV_Y, OV_H, y0, y1);
}

int overlay_can_repaint(void)
{
	return layer_can_repaint(&ol);
}

int overlay_shown_rows(int *y0, int *y1)
{
	*y0 = ol.y;
	*y1 = ol.y + ol.h;
	return ol.on;
}

void overlay_repaint(void)
{
	layer_restore(&ol);
	overlay_draw_if_up();
}
