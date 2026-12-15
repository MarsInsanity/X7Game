// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * dialog - Android style dialogs, see dialog.h.
 *
 * Right to left (docs/RTL-PLAN.md): the card is symmetric and mirrors
 * itself; the title, the message, the rows and the buttons are laid out
 * as in the left-to-right design and placed with rtl_x() / rtl_text_start():
 * the buttons end at the bottom left, the text starts at the right.
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "blend.h"
#include "dialog.h"
#include "gfx.h"
#include "hints.h"
#include "icons.h"
#include "i18n.h"
#include "input.h"
#include "main.h"
#include "mirror.h"
#include "motion.h"
#include "theme.h"

#define IW		(DLG_W - 2 * DLG_PAD)	/* the inside's width */
#define TITLE_SIZE	20
#define TITLE_LH	26
#define MSG_SIZE	16
#define MSG_LH		22
#define PARA_GAP	6
#define ROW_H		40
#define ROW_SUB_H	54
#define ROW_SIZE	16
#define SUB_SIZE	15
#define BTN_SIZE	15
#define BTN_H		36
#define BTN_GAP		8
#define BTN_PADX	16
#define CARD_R		16
#define MAX_H		416		/* the most of the screen the card takes */
#define MIN_VIEW	48		/* the message's least visible height */
#define SCRIM		10		/* of 32: 31 % black */
#define SHADOW		7
#define OPEN_MS		150

/* ---------------------------------------------------------- the strings */

void dlg_upper(char *dst, int n, const char *src)
{
	int o = 0;

	while (*src && o + 3 < n) {
		unsigned char c = (unsigned char)*src;

		if (c >= 'a' && c <= 'z') {
			dst[o++] = (char)(c - 32);
			src++;
		} else if (c == 0xC3 && (unsigned char)src[1] >= 0xA0 &&
			   (unsigned char)src[1] <= 0xBE &&
			   (unsigned char)src[1] != 0xB7) {
			/* Latin-1: a grave .. thorn */
			dst[o++] = (char)0xC3;
			dst[o++] = (char)((unsigned char)src[1] - 0x20);
			src += 2;
		} else if (c == 0xD0 && (unsigned char)src[1] >= 0xB0 &&
			   (unsigned char)src[1] <= 0xBF) {
			/* Cyrillic a .. p */
			dst[o++] = (char)0xD0;
			dst[o++] = (char)((unsigned char)src[1] - 0x20);
			src += 2;
		} else if (c == 0xD1 && (unsigned char)src[1] >= 0x80 &&
			   (unsigned char)src[1] <= 0x8F) {
			/* Cyrillic r .. ya */
			dst[o++] = (char)0xD0;
			dst[o++] = (char)((unsigned char)src[1] + 0x20);
			src += 2;
		} else if (c == 0xD1 && (unsigned char)src[1] == 0x91) {
			dst[o++] = (char)0xD0;		/* yo */
			dst[o++] = (char)0x81;
			src += 2;
		} else {
			dst[o++] = *src++;
		}
	}
	dst[o] = 0;
}

/* --------------------------------------------------------------- state */

void dlg_begin(struct dlg *d, const char *title, const char *msg, int flags)
{
	memset(d, 0, sizeof(*d));
	d->title = title;
	d->msg = msg;
	d->flags = flags;
	d->t0 = now_ms();
}

void dlg_button(struct dlg *d, const char *label)
{
	if (d->nbtn < DLG_BTN_MAX)
		d->btn[d->nbtn++] = label;
}

void dlg_row(struct dlg *d, const char *text, const char *sub, int off)
{
	if (d->nrows < DLG_ROW_MAX) {
		d->rows[d->nrows].text = text;
		d->rows[d->nrows].sub = sub;
		d->rows[d->nrows].off = off;
		d->rows[d->nrows].on = NULL;
		d->nrows++;
	}
}

void dlg_check(struct dlg *d, const char *text, const char *sub, int *on)
{
	if (d->nrows < DLG_ROW_MAX) {
		d->rows[d->nrows].text = text;
		d->rows[d->nrows].sub = sub;
		d->rows[d->nrows].off = 0;
		d->rows[d->nrows].on = on;
		d->nrows++;
	}
}

static int first_on(const struct dlg *d)
{
	int i;

	for (i = 0; i < d->nrows; i++)
		if (!d->rows[i].off)
			return i;
	return -1;
}

void dlg_default_focus(struct dlg *d)
{
	int r = first_on(d);

	d->bdef = d->nbtn ? ((d->flags & DLG_DESTRUCTIVE) ? 0 : d->nbtn - 1) : 0;
	if (r >= 0)
		d->focus = r;
	else
		d->focus = d->nrows + d->bdef;
	if (d->nrows && r < 0 && !d->nbtn)
		d->focus = 0;
}

void dlg_focus(struct dlg *d, int focus)
{
	d->focus = focus;
	if (focus >= d->nrows && d->nbtn)
		d->bdef = focus - d->nrows;
}

/* ------------------------------------------------------------- layout */

struct geo {
	int x, y, w, h;		/* the card (design) */
	int title_y, title_n;
	int msg_y, msg_view, msg_total;	/* the message's box and its text */
	int rows_y;
	int btn_y;
	int scroll_max;
};

/* the paragraph at p (up to a "\n"): its length */
static size_t para_len(const char *p)
{
	const char *e = strchr(p, '\n');

	return e ? (size_t)(e - p) : strlen(p);
}

static int msg_height(const char *msg)
{
	char buf[1024];
	int h = 0, np = 0;

	while (msg && *msg) {
		size_t n = para_len(msg);

		if (n >= sizeof(buf))
			n = sizeof(buf) - 1;
		memcpy(buf, msg, n);
		buf[n] = 0;
		if (n) {
			h += gfx_text_nlines(MSG_SIZE, IW, buf) * MSG_LH;
		} else {
			h += MSG_LH / 2;	/* a blank line: half a line */
		}
		np++;
		msg += n;
		if (*msg == '\n')
			msg++;
		else
			break;
		if (*msg)
			h += PARA_GAP;
	}
	(void)np;
	return h;
}

static void layout(const struct dlg *d, struct geo *g)
{
	int h = DLG_PAD, i, rows_h = 0, fixed;

	memset(g, 0, sizeof(*g));
	g->w = DLG_W;
	g->x = (640 - DLG_W) / 2;
	if (d->title && d->title[0]) {
		g->title_n = gfx_text_nlines(TITLE_SIZE, IW, d->title);
		g->title_y = h;
		h += g->title_n * TITLE_LH;
	}
	g->msg_total = d->msg && d->msg[0] ? msg_height(d->msg) : 0;
	for (i = 0; i < d->nrows; i++)
		rows_h += d->rows[i].sub ? ROW_SUB_H : ROW_H;
	/* what is not the message */
	fixed = h + (g->msg_total ? 16 : 0) + (rows_h ? rows_h + 8 : 0) +
		(d->nbtn ? 16 + BTN_H + 12 : DLG_PAD);
	if (g->title_n && !g->msg_total && rows_h)
		fixed += 8;
	g->msg_view = g->msg_total;
	if (fixed + g->msg_view > MAX_H) {
		g->msg_view = MAX_H - fixed;
		if (g->msg_view < MIN_VIEW)
			g->msg_view = MIN_VIEW;
	}
	g->scroll_max = g->msg_total > g->msg_view ?
			g->msg_total - g->msg_view : 0;
	g->msg_y = h + (g->msg_total ? 16 : 0);
	h = g->msg_y + g->msg_view;
	if (rows_h) {
		g->rows_y = h + 8;
		h = g->rows_y + rows_h;
	}
	if (d->nbtn) {
		g->btn_y = h + 16;
		h = g->btn_y + BTN_H + 12;
	} else {
		h += DLG_PAD - (g->msg_total || rows_h ? 0 : 0);
	}
	g->h = h;
	g->y = (448 - h) / 2;
	if (g->y < 8)
		g->y = 8;
	/* the positions above are inside the card: made absolute */
	g->title_y += g->y;
	g->msg_y += g->y;
	if (rows_h)
		g->rows_y += g->y;
	if (d->nbtn)
		g->btn_y += g->y;
}

/* -------------------------------------------------------------- keys */

static int next_on(const struct dlg *d, int from, int dir)
{
	int i;

	for (i = from + dir; i >= 0 && i < d->nrows; i += dir)
		if (!d->rows[i].off)
			return i;
	return -1;
}

int dlg_key(struct dlg *d, int k)
{
	struct geo g;
	int sk = rtl_key(k), onrow = d->focus < d->nrows, r;

	switch (k) {
	case K_B:
		return DLG_CANCEL;
	case K_A:
		if (onrow) {
			if (d->focus < 0 || d->rows[d->focus].off)
				return DLG_NONE;
			d->pick = d->focus;
			if (d->rows[d->focus].on) {
				*d->rows[d->focus].on =
					!*d->rows[d->focus].on;
				return DLG_CHECK;
			}
			return DLG_SELECT;
		}
		if (!d->nbtn)
			return DLG_NONE;
		d->pick = d->focus - d->nrows;
		return DLG_PRESS;
	case K_UP:
	case K_DOWN: {
		int dir = k == K_DOWN ? 1 : -1;

		if (onrow) {
			r = next_on(d, d->focus, dir);
			if (r >= 0) {
				d->focus = r;
				return DLG_MOVED;
			}
			if (dir > 0 && d->nbtn) {
				d->focus = d->nrows + d->bdef;
				return DLG_MOVED;
			}
			return DLG_NONE;
		}
		/* on the buttons: up goes back to the rows; with no rows the
		 * keys scroll a long message */
		if (d->nrows && dir < 0) {
			r = next_on(d, d->nrows, -1);
			if (r >= 0) {
				d->focus = r;
				return DLG_MOVED;
			}
			return DLG_NONE;
		}
		layout(d, &g);
		if (g.scroll_max) {
			int s = d->scroll + dir * MSG_LH;

			if (s < 0)
				s = 0;
			if (s > g.scroll_max)
				s = g.scroll_max;
			if (s != d->scroll) {
				d->scroll = s;
				return DLG_MOVED;
			}
		}
		return DLG_NONE;
	}
	case K_LEFT:
	case K_RIGHT:
		if (onrow || !d->nbtn)
			return DLG_NONE;
		/* the screen's directions: mirrored, the button on the
		 * right is the first */
		r = d->focus - d->nrows + (sk == K_RIGHT ? 1 : -1);
		if (r < 0 || r >= d->nbtn)
			return DLG_NONE;
		d->focus = d->nrows + r;
		d->bdef = r;
		return DLG_MOVED;
	case K_L2:
	case K_R2:
		layout(d, &g);
		if (!g.scroll_max)
			return DLG_NONE;
		r = d->scroll + (k == K_R2 ? 1 : -1) * (g.msg_view - MSG_LH);
		if (r < 0)
			r = 0;
		if (r > g.scroll_max)
			r = g.scroll_max;
		if (r == d->scroll)
			return DLG_NONE;
		d->scroll = r;
		return DLG_MOVED;
	}
	return DLG_NONE;
}

int dlg_hints(const struct dlg *d, const char *const **letters,
	      const char *const **labels)
{
	static const char *const l2[] = { "B", "A" };
	static const char *const n2[] = { N_("CANCEL"), N_("SELECT") };
	static const char *const l3[] = { HINT_DPAD_V, "B", "A" };
	static const char *const n3[] = { N_("MOVE"), N_("CANCEL"),
					  N_("SELECT") };
	struct geo g;

	layout(d, &g);
	if (g.scroll_max && !d->nrows) {
		*letters = l3;
		*labels = n3;
		return 3;
	}
	*letters = l2;
	*labels = n2;
	return 2;
}

/* ------------------------------------------------------------ drawing */

static long long anim_until;

int dialog_animating(void)
{
	return anim_until && now_ms() < anim_until;
}

/* the opening, 0..1 (1: up) */
static float progress(const struct dlg *d)
{
	long long dur = OPEN_MS, el;
	float t;

	if ((d->flags & DLG_NOANIM) || motion_level() == MOTION_MAX)
		return 1.0f;
	if (motion_level() == MOTION_MILD)
		dur /= 2;
	el = now_ms() - d->t0;
	if (el >= dur)
		return 1.0f;
	if (el < 0)
		el = 0;
	t = (float)el / (float)dur;
	/* decelerate */
	return 1.0f - (1.0f - t) * (1.0f - t);
}

/* the rounded rectangle's span on row y: [*l, *r) */
static int span(int x, int y0, int w, int h, int r, int y, int *l, int *rr)
{
	float dy, inset = 0;

	if (y < y0 || y >= y0 + h)
		return 0;
	if (y < y0 + r)
		dy = (float)(y0 + r - y) - 0.5f;
	else if (y >= y0 + h - r)
		dy = (float)(y - (y0 + h - r)) + 0.5f;
	else
		dy = 0;
	if (dy > 0) {
		float q = (float)r * (float)r - dy * dy;

		inset = (float)r - (q > 0 ? sqrtf(q) : 0.0f);
	}
	*l = x + (int)(inset + 0.5f);
	*rr = x + w - (int)(inset + 0.5f);
	return *rr > *l;
}

static void shade(int y, int x0, int x1, int a, int cx0, int cx1)
{
	int x;

	if (x0 < cx0)
		x0 = cx0;
	if (x1 > cx1)
		x1 = cx1;
	for (x = x0; x < x1; x++)
		gfx_hi[y][x] = mix565(gfx_hi[y][x], 0, (uint32_t)a);
}

/* the scrim over the clip, then the card's soft shadow: rings of black
 * from the card out, fainter with the distance */
static void scrim_and_shadow(int cx, int cy, int w, int h, int scrim)
{
	int c0, r0, c1, r1, x, y, k;

	gfx_get_clip(&c0, &r0, &c1, &r1);
	if (scrim > 0)
		for (y = r0; y < r1; y++)
			for (x = c0; x < c1; x++)
				gfx_hi[y][x] = mix565(gfx_hi[y][x], 0,
						      (uint32_t)scrim);
	if (scrim <= 0)
		return;
	/* ring k lies between the card grown k - 1 and k px, a little
	 * lower (the light is above) */
	for (k = SHADOW; k >= 1; k--) {
		int a = (SHADOW + 1 - k) * scrim / SHADOW / 2;
		int oy = 3;

		if (a < 1)
			continue;
		for (y = cy - k + oy; y < cy + h + k + oy; y++) {
			int ol, orr, il, ir;
			int has_o, has_i;

			if (y < r0 || y >= r1)
				continue;
			has_o = span(cx - k, cy - k + oy, w + 2 * k, h + 2 * k,
				     CARD_R + k, y, &ol, &orr);
			has_i = span(cx - k + 1, cy - k + 1 + oy, w + 2 * k - 2,
				     h + 2 * k - 2, CARD_R + k - 1, y, &il,
				     &ir);
			if (!has_o)
				continue;
			if (!has_i) {
				shade(y, ol, orr, a, c0, c1);
			} else {
				shade(y, ol, il, a, c0, c1);
				shade(y, ir, orr, a, c0, c1);
			}
		}
	}
}

/* text drawn heavier by one pixel: the medium weight the font does not
 * have */
static void para_medium(int x, int y, int size, int lh, int w, uint16_t c,
			const char *s)
{
	/* the second copy a pixel on, toward the end of the line: mirrored,
	 * toward the left */
	gfx_text_para(rtl_x(x, w), y, size, lh, w, c, s);
	gfx_text_para(rtl_x(x, w) + (rtl_on() ? -1 : 1), y, size, lh, w, c, s);
}

static void draw_message(const struct dlg *d, const struct geo *g)
{
	char buf[1024];
	int y = g->msg_y - d->scroll, c0, r0, c1, r1;
	const char *m = d->msg;

	gfx_get_clip(&c0, &r0, &c1, &r1);
	/* the message's rows only: the columns stay as they are */
	gfx_set_clip(c0, g->msg_y > r0 ? g->msg_y : r0, c1, /* rtl: same - rows */
		     g->msg_y + g->msg_view < r1 ? g->msg_y + g->msg_view : r1);
	while (m && *m) {
		size_t n = para_len(m);

		if (n >= sizeof(buf))
			n = sizeof(buf) - 1;
		memcpy(buf, m, n);
		buf[n] = 0;
		if (n) {
			y = gfx_text_para(rtl_x(g->x + DLG_PAD, IW), y,
					  MSG_SIZE, MSG_LH, IW, C_INK2, buf);
		} else {
			y += MSG_LH / 2;
		}
		m += n;
		if (*m == '\n')
			m++;
		else
			break;
		if (*m)
			y += PARA_GAP;
	}
	gfx_set_clip(c0, r0, c1, r1); /* rtl: same - the clip as it was */
	/* the scroll bar, inside the card's end */
	if (g->scroll_max) {
		int th = g->msg_view * g->msg_view / g->msg_total, ty;

		if (th < 20)
			th = 20;
		ty = g->msg_y + (g->msg_view - th) * d->scroll / g->scroll_max;
		gfx_round_rect(rtl_x(g->x + DLG_W - 10, 3), ty, 3, th, 1,
			       C_INK3);
	}
}

/* an Android checkbox: a 18 px square at the row's start, a tick in it
 * when on, the text after it. rtl: placed - the square's box is mirrored,
 * the tick is a placed icon that keeps its own order. */
#define CHECK_SZ	18

static void draw_rows(const struct dlg *d, const struct geo *g)
{
	int i, y = g->rows_y;
	char fit[200];

	for (i = 0; i < d->nrows; i++) {
		const struct dlg_row *r = &d->rows[i];
		int rh = r->sub ? ROW_SUB_H : ROW_H, on = d->focus == i;
		uint16_t ink = r->off ? C_INK3 : on ? C_ACCENT : C_INK;
		int tx = g->x + DLG_PAD;

		if (on)
			gfx_round_rect(rtl_x(g->x + 8, DLG_W - 16), y,
				       DLG_W - 16, rh - 2, 12, C_SEL);
		if (r->on) {
			int bx = rtl_x(tx, CHECK_SZ), by = y + (rh - CHECK_SZ) / 2;

			gfx_round_rect(bx, by, CHECK_SZ, CHECK_SZ, 3,
				       *r->on ? C_ACCENT : C_INK3);
			/* rtl: same - inset inside the already mirrored box */
			gfx_round_rect(bx + 2, by + 2, CHECK_SZ - 4,
				       CHECK_SZ - 4, 2, C_PANEL);
			if (*r->on) {
				int iw = icon_width(ICON_CHECK, 16);

				rtl_icon(ICON_CHECK,
					 bx + (CHECK_SZ - iw) / 2,
					 y + rh / 2 - 8, 16, C_ONACC, 0);
			}
			tx += CHECK_SZ + 12;
		}
		gfx_text_fit(fit, sizeof(fit), ROW_SIZE, g->x + DLG_W -
			     DLG_PAD - tx, r->text);
		rtl_text_start(tx, y + (r->sub ? 8 : 11), ROW_SIZE,
			       ink, fit);
		if (r->sub) {
			gfx_text_fit(fit, sizeof(fit), SUB_SIZE, IW, r->sub);
			rtl_text_start(tx, y + 30, SUB_SIZE,
				       r->off ? C_INK3 : C_INK2, fit);
		}
		y += rh;
	}
}

static void draw_buttons(const struct dlg *d, const struct geo *g)
{
	int w[DLG_BTN_MAX], total = 0, i, x;
	char up[DLG_BTN_MAX][160];
	int maxw = (IW + 16 - BTN_GAP * (d->nbtn - 1)) / (d->nbtn ? d->nbtn : 1);

	for (i = 0; i < d->nbtn; i++) {
		char tmp[160];

		dlg_upper(tmp, sizeof(tmp), d->btn[i]);
		gfx_text_fit(up[i], sizeof(up[i]), BTN_SIZE,
			     maxw - 2 * BTN_PADX, tmp);
		w[i] = gfx_text_width(BTN_SIZE, up[i]) + 2 * BTN_PADX;
		total += w[i] + (i ? BTN_GAP : 0);
	}
	/* the end of the row, 8 px in from the card's edge ("NEGATIVE
	 * POSITIVE" at the right; mirrored, at the left) */
	x = g->x + DLG_W - 8 - total;
	for (i = 0; i < d->nbtn; i++) {
		int on = d->focus == d->nrows + i;

		if (on)
			gfx_round_rect(rtl_x(x, w[i]), g->btn_y, w[i], BTN_H,
				       BTN_H / 2, C_FILL);
		gfx_text_center(rtl_px(x + w[i] / 2), g->btn_y + 9, BTN_SIZE,
				on ? C_ONACC : C_ACCENT, up[i]);
		x += w[i] + BTN_GAP;
	}
}

static void draw_card(const struct dlg *d, const struct geo *g)
{
	gfx_round_rect(rtl_x(g->x, g->w), g->y, g->w, g->h, CARD_R, C_PANEL);
	if (g->title_n)
		para_medium(g->x + DLG_PAD, g->title_y, TITLE_SIZE, TITLE_LH,
			    IW, C_INK, d->title);
	if (g->msg_total)
		draw_message(d, g);
	if (d->nrows)
		draw_rows(d, g);
	if (d->nbtn)
		draw_buttons(d, g);
}

#ifdef X7_HEADLESS
static void say(const struct dlg *d, const struct geo *g, float p)
{
	static char last[400];
	char line[400], b[DLG_BTN_MAX][160];
	int i, o;

	o = snprintf(line, sizeof(line), "title=[%s] rows=%d buttons=",
		     d->title ? d->title : "", d->nrows);
	for (i = 0; i < d->nbtn; i++) {
		dlg_upper(b[i], sizeof(b[i]), d->btn[i]);
		o += snprintf(line + o, sizeof(line) - (size_t)o, "[%s]",
			      b[i]);
	}
	o += snprintf(line + o, sizeof(line) - (size_t)o,
		      " focus=%d card=%d,%d,%d,%d scroll=%d/%d", d->focus,
		      g->x, g->y, g->w, g->h, d->scroll, g->scroll_max);
	if (o >= (int)sizeof(line))
		o = (int)sizeof(line) - 1;
	/* a checkbox's value is part of what the dialog says: the harness
	 * can tell a ticked row from an unticked one without reading pixels */
	{
		int ck = -1;

		for (i = 0; i < d->nrows; i++)
			if (d->rows[i].on) {
				ck = *d->rows[i].on;
				break;
			}
		if (ck >= 0)
			snprintf(line + o, sizeof(line) - (size_t)o,
				 " check=%d", ck);
	}
	if (strcmp(line, last) && p >= 1.0f) {
		snprintf(last, sizeof(last), "%s", line);
		fprintf(stderr, "x7fe: dialog %s\n", line);
	}
}
#endif

void dlg_draw(struct dlg *d)
{
	struct geo g;
	float p = progress(d);
	int c0, r0, c1, r1, scrim = (int)((float)SCRIM * p + 0.5f);
	int rx, ry, rw, rh;

	layout(d, &g);
	if (d->scroll > g.scroll_max)
		d->scroll = g.scroll_max;
	if (p < 1.0f)
		anim_until = now_ms() + 48;
	else if (anim_until && now_ms() >= anim_until)
		anim_until = 0;
	scrim_and_shadow(g.x, g.y, g.w, g.h, scrim);
	if (p >= 1.0f) {
		draw_card(d, &g);
#ifdef X7_HEADLESS
		say(d, &g, p);
#endif
		return;
	}
	/* opening: the card scaled up from 85 % and faded in over what is
	 * under it (the page with its scrim) */
	gfx_get_clip(&c0, &r0, &c1, &r1);
	rx = g.x - 12;
	ry = g.y - 12;
	rw = g.w + 24;
	rh = g.h + 28;
	if (rx < 0)
		rx = 0;
	if (ry < 0)
		ry = 0;
	if (rx + rw > 640)
		rw = 640 - rx;
	if (ry + rh > 480)
		rh = 480 - ry;
	{
		uint16_t *bg = malloc((size_t)rw * rh * sizeof(uint16_t));
		uint16_t *dr = malloc((size_t)rw * rh * sizeof(uint16_t));
		int y, x;

		if (!bg || !dr) {
			free(bg);
			free(dr);
			draw_card(d, &g);
			return;
		}
		for (y = 0; y < rh; y++)
			memcpy(bg + (size_t)y * rw, &gfx_hi[ry + y][rx],
			       (size_t)rw * sizeof(uint16_t));
		draw_card(d, &g);
		for (y = 0; y < rh; y++)
			memcpy(dr + (size_t)y * rw, &gfx_hi[ry + y][rx],
			       (size_t)rw * sizeof(uint16_t));
		{
			float s = 0.85f + 0.15f * p;
			int a = (int)(32.0f * p + 0.5f);
			float cxf = (float)(g.x + g.w / 2) - (float)rx;
			float cyf = (float)(g.y + g.h / 2) - (float)ry;

			for (y = 0; y < rh; y++) {
				int ay = ry + y;

				if (ay < r0 || ay >= r1)
					continue;
				for (x = 0; x < rw; x++) {
					int ax = rx + x, sx, sy;

					if (ax < c0 || ax >= c1)
						continue;
					sx = (int)(cxf + ((float)x - cxf) / s);
					sy = (int)(cyf + ((float)y - cyf) / s);
					if (sx < 0 || sy < 0 || sx >= rw ||
					    sy >= rh) {
						gfx_hi[ay][ax] = bg[(size_t)y * rw + x];
						continue;
					}
					gfx_hi[ay][ax] = mix565(
						bg[(size_t)y * rw + x],
						dr[(size_t)sy * rw + sx],
						(uint32_t)a);
				}
			}
		}
		free(bg);
		free(dr);
	}
}
