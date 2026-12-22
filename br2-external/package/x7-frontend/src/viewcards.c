// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * viewcards - the Customization pages' preview, see viewcards.h.
 *
 * The miniatures are drawn the way the Dark mode cards draw theirs: bars
 * for the words, round rects for the buttons, in the colours of the theme
 * in use, so the card looks like the page it stands for at a glance. They
 * are drawn in their own units (DW x DH, a card's inside at the size the
 * first card had) and scaled to the room there is (m_at()).
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "colors.h"
#include "ease.h"
#include "gfx.h"
#include "handheld.h"
#include "i18n.h"
#include "icons.h"
#include "input.h"
#include "mirror.h"
#include "radio.h"
#include "ripple.h"
#include "shelf.h"
#include "sysconf.h"
#include "theme.h"
#include "toast.h"
#include "viewcards.h"
#include "views.h"

/* the miniatures' own units: 4:3 or so, the console's own screen */
#define DW		152
#define DH		112
#define IN		4		/* the picture inside a card's outline */

/* the preview's room: under the rows, between the margins the Settings
 * pages keep (wlist's PAD), down to a little above the hints */
#define BOX_X		20
#define BOX_W		600
#define BOX_BOTTOM	(WL_BOTTOM - 8)
#define STRIP_H		28		/* the swatches, between rows and box */
#define BOX_GAP		12		/* rows and box, with no swatches */
#define CARD_GAP	20		/* the view cards, side by side */
#define LABEL_H		28		/* a view card's name under it */

/* the models keep their own colours whatever the theme */
#define C_CONSOLE	RGB(0xB9, 0xBC, 0xC4)
#define C_CONSOLE2	RGB(0x7D, 0x81, 0x8A)
#define C_CART		RGB(0x8C, 0x8F, 0x96)	/* a cartridge's own grey */
#define C_SKY		RGB(0x7F, 0xB3, 0xE6)	/* the plain label's sunset */
#define C_SUN		RGB(0xF2, 0xA6, 0x5A)

/* ------------------------------------------------- the miniatures' scale */

/* where the miniature's (0, 0) is on the screen, and its pixels per unit */
static float m_ox, m_oy, m_s = 1.0f;
/* Right to left a miniature pictures the mirrored page: it is drawn as
 * designed and every shape then reflected about the middle of its box,
 * m_mid (the screen x, twice: a pixel span a..a+w goes to m_mid2-a-w).
 * 0: no reflection (left to right, or no box yet). The models in it are
 * drawn symmetric, so the reflection leaves them as they are. */
static float m_mid2;

static void m_at(float x, float y, float s)
{
	m_ox = x;
	m_oy = y;
	m_s = s;
	m_mid2 = 0;
}

/* the same for a miniature w units wide, reflected right to left */
static void m_at_w(float x, float y, float s, int w)
{
	m_at(x, y, s);
	if (rtl_on())
		m_mid2 = 2 * x + (float)w * s;
}

/* a pixel span's left edge, reflected */
static int m_px(int a, int w)
{
	return m_mid2 > 0 ? (int)floorf(m_mid2 - (float)a - (float)w + 0.5f) :
	       a;
}

/* a point's x, reflected */
static float m_pf(float x)
{
	return m_mid2 > 0 ? m_mid2 - x : x;
}

/* gfx_fill() at a pixel rect of the design, reflected */
static void m_pfill(int x, int y, int w, int h, uint16_t c)
{
	/* rtl: placed - m_px() reflects the miniature */
	gfx_fill(m_px(x, w), y, w, h, c);
}

static int mx(float v)
{
	return (int)floorf(m_ox + v * m_s + 0.5f);
}

static int my(float v)
{
	return (int)floorf(m_oy + v * m_s + 0.5f);
}

/* a rect in units: its edges rounded, at least a pixel thick */
static void m_box(int x, int y, int w, int h, int *px, int *py, int *pw,
		  int *ph)
{
	*px = mx((float)x);
	*py = my((float)y);
	*pw = mx((float)(x + w)) - *px;
	*ph = my((float)(y + h)) - *py;
	if (*pw < 1)
		*pw = 1;
	if (*ph < 1)
		*ph = 1;
}

static void m_fill(int x, int y, int w, int h, uint16_t c)
{
	int a, b, cw, ch;

	m_box(x, y, w, h, &a, &b, &cw, &ch);
	m_pfill(a, b, cw, ch, c);
}

static void m_round_rect(int x, int y, int w, int h, int r, uint16_t c)
{
	int a, b, cw, ch;
	/* rtl: placed - m_px() reflects the miniature */

	m_box(x, y, w, h, &a, &b, &cw, &ch);
	gfx_round_rect(m_px(a, cw), b, cw, ch, (int)((float)r * m_s + 0.5f),
		       c);
}

static void m_circle(float cx, float cy, float r, uint16_t c)
{
	/* rtl: placed - m_px() reflects the miniature */
	gfx_circle(m_pf(m_ox + cx * m_s), m_oy + cy * m_s, r * m_s, c);
}

static void m_ring(float cx, float cy, float r, float w, uint16_t c)
{
	/* rtl: placed - m_px() reflects the miniature */
	gfx_ring(m_pf(m_ox + cx * m_s), m_oy + cy * m_s, r * m_s, w * m_s,
		 c);
}

/* ------------------------------------------------------ the miniatures */

static void hdr(int x, int y, int w)
{
	m_round_rect(x + 3, y + 3, 8, 8, 2, C_SEL);
	m_fill(x + 15, y + 6, 14, 2, C_ACCENT);	/* Games */
	m_fill(x + 32, y + 6, 9, 2, C_INK);		/* Apps */
	m_fill(x + 44, y + 6, 16, 2, C_INK);		/* Settings */
	m_round_rect(x + 63, y + 3, 8, 8, 2, C_SEL);
	m_fill(x + w - 32, y + 6, 12, 2, C_INK);	/* the clock */
	m_fill(x + w - 16, y + 4, 10, 6, C_INK3);	/* the battery */
	m_fill(x + w - 15, y + 5, 8, 4, C_BG);
	m_fill(x + w - 13, y + 6, 5, 2, C_INK);
}

/* n hint buttons at the foot, right */
static void hints(int x, int y, int w, int h, int n)
{
	int i, hx = x + w - 22 * n - 2;

	for (i = 0; i < n; i++, hx += 22) {
		m_circle((float)hx + 3, (float)(y + h - 7), 3.0f, C_SURFACE);
		m_fill(hx + 8, y + h - 8, 10, 2, C_INK);
	}
}

static void console(int x, int y, int w, int h)
{
	m_round_rect(x, y, w, h, h / 5 + 1, C_CONSOLE);
	m_fill(x + w / 4, y + h / 6, w / 2, h / 5 + 1, C_CONSOLE2);
	m_circle((float)(x + w / 5), (float)(y + h * 2 / 3), h / 10.0f + 1,
		 C_CONSOLE2);
	m_circle((float)(x + w * 4 / 5), (float)(y + h * 2 / 3),
		 h / 10.0f + 1, C_CONSOLE2);
}

/* a cartridge standing: its shell, a notch at the top, the label */
static void cart(int x, int y, int w, int h, uint16_t body)
{
	int lx = x + w / 6, lw = w - 2 * (w / 6), ly = y + h / 6;
	int lh = h / 2;

	m_round_rect(x, y, w, h, w / 8 + 1, body);
	m_fill(x + w / 3, y, w / 3, h / 14 + 1, C_BG);
	m_fill(lx, ly, lw, lh / 2, C_SKY);
	m_fill(lx, ly + lh / 2, lw, lh - lh / 2, C_SUN);
}

/* five stars as dots, n of them lit */
static void star_dots(int x, int y, int n)
{
	int i;

	for (i = 0; i < 5; i++)
		m_circle((float)(x + 1 + 4 * i), (float)y + 1, 1.4f,
			 i < n ? C_ACCENT : C_INK3);
}

static uint16_t scale565(uint16_t c, float f)
{
	return RGB((int)((float)((c >> 11) & 31) * 255 / 31 * f),
		   (int)((float)((c >> 5) & 63) * 255 / 63 * f),
		   (int)((float)(c & 31) * 255 / 31 * f));
}

/* The ledge the lists' models stand on (shelf.c's), in its colours: built
 * into the right wall, its front from fx0 to x1 (the right edge) and from
 * row ft down to fb, where the page covers it; its top td rows deep; its
 * end a sliver 3 px wide left of the front, leaning back to the left,
 * darker than the front; a bright line along the top's front edge. In
 * units: drawn in pixels at the miniature's scale. */
static void ledge(int ufx0, int ux1, int uft, int ufb, int utd)
{
	const struct shelf_look *l = shelf_look_theme(C_BG, 0);
	uint16_t t = RGB(l->top[0], l->top[1], l->top[2]);
	uint16_t f = scale565(t, l->face), e = scale565(t, l->face * 0.76f);
	uint16_t hl = RGB(l->top[0] + (int)((255 - l->top[0]) * l->edge_lift),
			  l->top[1] + (int)((255 - l->top[1]) * l->edge_lift),
			  l->top[2] + (int)((255 - l->top[2]) * l->edge_lift));
	int fx0 = mx((float)ufx0), x1 = mx((float)ux1), ft = my((float)uft);
	int fb = my((float)ufb), td = (int)((float)utd * m_s + 0.5f);
	int sw = (int)(3.0f * m_s + 0.5f), k, j;

	if (td < 1)
		td = 1;
	if (sw < 3)
		sw = 3;
	for (k = 0; k < td; k++) {
		int in = sw * (k + 1) / td;	/* the end leans back */

		m_pfill(fx0 - in, ft - 1 - k, x1 - fx0 + in, 1, t);
	}
	for (j = 1; j <= sw; j++) {
		int up = j * td / sw - 1;	/* the top's edge there */

		m_pfill(fx0 - j, ft - up, 1, fb - ft + up, e);
	}
	m_pfill(fx0, ft, x1 - fx0, fb - ft, f);
	m_pfill(fx0, ft, x1 - fx0, 1 + (int)(m_s / 2), hl);
}

/* the rows of a list (listkit.h's, a third the size), the second one
 * picked; stars on the games' */
static void rows(int x, int y, int stars)
{
	static const int len[5] = { 44, 56, 36, 50, 30 };
	int i;

	for (i = 0; i < 5; i++) {
		int ry = y + 19 + i * 16, picked = i == 1;

		if (picked)
			m_round_rect(x + 2, ry + 1, 70, 14, 4, C_SEL);
		m_fill(x + 7, ry + 4, len[i], 2, picked ? C_ACCENT : C_INK);
		if (stars) {
			star_dots(x + 7, ry + 9, 3 + i % 3);
			m_fill(x + 29, ry + 10, len[i] / 3, 1,
			       picked ? C_ACCENT : C_INK2);
		} else {
			m_fill(x + 7, ry + 10, len[i] / 2, 1,
			       picked ? C_ACCENT : C_INK2);
		}
	}
	m_fill(x + 75, y + 20, 1, 76, C_SURFACE);	/* the track */
	m_fill(x + 75, y + 20, 1, 22, C_INK3);
}

void viewcards_mock_home_carousel(int x, int y, int w, int h)
{
	int cx = x + w / 2, i;

	m_fill(x, y, w, h, C_BG);
	hdr(x, y, w);
	console(cx - 52 - 16, y + 44, 32, 19);
	console(cx + 52 - 16, y + 44, 32, 19);
	console(cx - 24, y + 38, 48, 29);
	m_fill(cx - 18, y + 76, 36, 3, C_INK);	/* its name */
	m_fill(cx - 11, y + 83, 22, 2, C_INK2);	/* its games */
	for (i = 0; i < 4; i++) {
		if (i == 1)
			m_circle((float)(x + 6 + 5 * i), (float)(y + h - 7),
				 1.6f, C_INK);
		else
			m_ring((float)(x + 6 + 5 * i), (float)(y + h - 7),
			       1.6f, 0.6f, C_INK);
	}
	hints(x, y, w, h, 3);
}

void viewcards_mock_home_list(int x, int y, int w, int h)
{
	int sx = x + 80;

	m_fill(x, y, w, h, C_BG);
	hdr(x, y, w);
	rows(x, y, 0);
	/* the ledge goes with the model: a console stands taller than a
	 * cartridge, its ledge lower */
	ledge(sx + 4, x + w, y + 68, y + h - 13, 6);
	console(sx + 4 + (x + w - sx - 4) / 2 - 18, y + 40, 36, 24);
	m_fill(sx + 8, y + 74, 30, 3, C_INK);
	m_fill(sx + 8, y + 81, 20, 2, C_INK2);
	hints(x, y, w, h, 3);
}

void viewcards_mock_game_carts(int x, int y, int w, int h)
{
	int cx = x + w / 2;

	m_fill(x, y, w, h, C_BG);
	hdr(x, y, w);
	cart(cx - 46 - 12, y + 34, 24, 28, C_CART);
	cart(cx + 46 - 12, y + 34, 24, 28, C_CART);
	cart(cx - 17, y + 26, 34, 40, C_CART);
	m_fill(cx - 20, y + 74, 40, 3, C_INK);	/* its name */
	star_dots(cx - 18, y + 81, 4);
	m_fill(cx + 4, y + 81, 14, 2, C_INK2);	/* its year, genre */
	m_fill(x + 4, y + h - 8, 10, 2, C_INK);	/* 2/12 */
	hints(x, y, w, h, 4);
}

void viewcards_mock_game_list(int x, int y, int w, int h)
{
	int sx = x + 80, i;

	m_fill(x, y, w, h, C_BG);
	hdr(x, y, w);
	rows(x, y, 1);
	ledge(sx + 4, x + w, y + 62, y + h - 13, 6);
	cart(sx + 4 + (x + w - sx - 4) / 2 - 11, y + 32, 22, 27, C_CART);
	m_fill(sx + 8, y + 67, 30, 3, C_INK);
	for (i = 0; i < 3; i++) {
		m_fill(sx + 8, y + 74 + 6 * i, 12, 1, C_INK2);
		m_fill(x + w - 14, y + 74 + 6 * i, 10, 1, C_INK);
	}
	hints(x, y, w, h, 4);
}

/* The Shelf views (shelfview.c): the pick's model standing on a ledge
 * across the card with its text beside it, the spines on a wooden shelf
 * fixed to the ledge's face with the pick lifted and outlined. In units. */
static void ledge_across(int x0, int x1, int ft, int fb, int td)
{
	const struct shelf_look *l = shelf_look_theme(C_BG, 0);
	uint16_t t = RGB(l->top[0], l->top[1], l->top[2]);

	m_fill(x0, ft - td, x1 - x0, td, t);
	m_fill(x0, ft, x1 - x0, fb - ft, scale565(t, l->face));
	m_fill(x0, ft, x1 - x0, 1, RGB(l->top[0] + (int)((255 - l->top[0]) *
							l->edge_lift),
				       l->top[1] + (int)((255 - l->top[1]) *
							l->edge_lift),
				       l->top[2] + (int)((255 - l->top[2]) *
							l->edge_lift)));
}

static void wood(int x0, int x1, int y)
{
	int dark = theme_is_dark();

	m_fill(x0, y, x1 - x0, 2, dark ? RGB(0x6E, 0x4E, 0x34) :
					 RGB(0xC9, 0xA2, 0x76));
	m_fill(x0, y + 2, x1 - x0, 2, dark ? RGB(0x4E, 0x36, 0x24) :
					     RGB(0x9A, 0x70, 0x4C));
}

static void spines(int x, int y, int w, int sw, int sh)
{
	static const uint16_t c[] = {
		RGB(0x4E, 0x6A, 0x7A), RGB(0xC2, 0x9A, 0x3A),
		RGB(0x3F, 0x7F, 0x78), RGB(0xA0, 0x52, 0x3F),
		RGB(0x7A, 0x4E, 0x73), RGB(0x8F, 0xA0, 0x7E),
		RGB(0x34, 0x46, 0x6E), RGB(0x7A, 0x7F, 0x3A),
	};
	int i, sx;

	for (i = 0, sx = x + 6; sx + sw < x + w - 10; i++, sx += sw + 1) {
		int h = sh + (i * 5) % 7, lift = i == 3 ? 4 : 0;

		if (lift)
			m_round_rect(sx - 1, y - h - lift - 1, sw + 2,
				     h + 1, 1, C_ACCENT);
		m_fill(sx, y - h - lift, sw, h, c[i % 8]);
		m_fill(sx + sw / 2, y - h - lift + 3, 1, h - 7,
		       RGB(0xFA, 0xFA, 0xF7));
	}
	m_fill(sx + 2, y - 8, 2, 8, C_INK2);	/* the bookend */
	m_fill(sx + 2, y - 2, 6, 2, C_INK2);
}

void viewcards_mock_home_shelf(int x, int y, int w, int h)
{
	m_fill(x, y, w, h, C_BG);
	hdr(x, y, w);
	ledge_across(x, x + w, y + 62, y + h - 13, 8);
	console(x + 14, y + 36, 40, 24);
	m_fill(x + 70, y + 38, 44, 4, C_INK);	/* its name */
	m_fill(x + 70, y + 46, 24, 2, C_INK2);	/* its games */
	spines(x + 4, y + h - 16, w - 8, 8, 24);
	wood(x + 4, x + w - 4, y + h - 16);
	hints(x, y, w, h, 3);
}

void viewcards_mock_game_shelf(int x, int y, int w, int h)
{
	m_fill(x, y, w, h, C_BG);
	hdr(x, y, w);
	ledge_across(x, x + w, y + 62, y + h - 13, 8);
	cart(x + 24, y + 24, 26, 32, C_CART);	/* the pick's cartridge */
	m_fill(x + 70, y + 26, 22, 2, C_ACCENT);	/* the system */
	m_fill(x + 70, y + 33, 50, 4, C_INK);	/* its name */
	star_dots(x + 70, y + 43, 4);
	m_fill(x + 70, y + 50, 30, 2, C_INK2);	/* its year, genre */
	spines(x + 4, y + h - 16, w - 8, 5, 20);
	wood(x + 4, x + w - 4, y + h - 16);
	hints(x, y, w, h, 4);
}

/* The Cartridge Colors page: a shelf of cartridges as long as the room, in
 * the colours the Cartridge colors setting gives the games that have no
 * choice of their own: all coloured, some (per system), or none. In units,
 * SHELF_H high (the cartridges and the ledge's front, a little room above)
 * and as wide as w. */
#define SHELF_H		86

static void mock_colours(int x, int y, int w, int h)
{
	/* tint.c's presets, the colours a label picture gives often first:
	 * red, blue, yellow, green, purple, orange, teal, pink */
	static const int tint_of[8] = { 2, 7, 4, 5, 8, 3, 6, 9 };
	int mode = colors_auto_mode(), i, cw = 20, gap = 4, n, x0;
	int top = y + h - 34;	/* the ledge's top: its front 34 units */

	n = (w - 30) / (cw + gap);
	if (n > 16)
		n = 16;
	if (n < 1)
		n = 1;
	x0 = x + 14 + (w - 14 - n * cw - (n - 1) * gap) / 2;
	m_fill(x, y, w, h, C_BG);
	ledge(x + 14, x + w, top, y + h, 6);
	for (i = 0; i < n; i++) {
		int on = mode == COLORS_AUTO_ALL ||
			 (mode == COLORS_AUTO_SYSTEMS && !(i & 1));
		int ch = 34 + (i & 1) * 4;

		cart(x0 + i * (cw + gap), top - 3 - ch, cw, ch,
		     on ? colors_preset_tint(tint_of[i % 8]) : C_CART);
	}
}

/* ------------------------------------------------------------ the kinds */

/* what a row's preview shows: a page's views (VIEW_SYSTEMS, VIEW_GAMES),
 * the accent, the handheld, or (any other row) the cartridges' shelf */
enum { K_SHELF = -1, K_ACCENT = VIEW_NPAGES, K_HANDHELD };

/* the slide to a new choice (the accent, the shell): from the one before,
 * dir +1 the new one comes from the right */
static struct {
	int page, from, dir;
	float t;		/* 0..1; 1 at rest */
} sl = { .t = 1 };

/* the slide from one row's preview to another's when the focus moves
 * (dir +1: down, the new one comes from below) */
static struct {
	int from, dir;
	float t;
} vs = { .t = 1 };

static int row_page(int id)
{
	switch (id) {
	case VIEWCARDS_ROW_SYSTEMS:
		return VIEW_SYSTEMS;
	case VIEWCARDS_ROW_GAMES:
		return VIEW_GAMES;
	case VIEWCARDS_ROW_ACCENT:
		return K_ACCENT;
	case VIEWCARDS_ROW_HANDHELD:
		return K_HANDHELD;
	}
	return K_SHELF;
}

static int is_colour(int k)
{
	return k == K_ACCENT || k == K_HANDHELD;
}

/* a kind's choices: how many, the one chosen */
static int kind_count(int k)
{
	return k == K_ACCENT ? THEME_NACCENTS : k == K_HANDHELD ? HANDHELD_N :
	       view_count(k);
}

static int kind_pos(int k)
{
	return k == K_ACCENT ? theme_accent() :
	       k == K_HANDHELD ? handheld_current() : view_pos(k);
}

/* ------------------------------------------------------------ the room */

struct room {
	int x, y, w, h;		/* the preview's box */
	int strip_y;		/* the swatches' middle, 0: none */
};

/* the rows' bottom: they start where every page's do and are few, so they
 * never scroll here (wlist.c's heights: a row or choice, with a subtitle
 * or without) */
static int rows_bottom(const struct wlist *l)
{
	int i, y = l->view_top;

	for (i = 0; i < l->n; i++)
		y += l->rows[i].sub[0] ? 68 : 52;
	return y;
}

static void room_of(const struct wlist *l, int strip, struct room *r)
{
	int rb = rows_bottom(l);

	r->x = BOX_X;
	r->w = BOX_W;
	r->strip_y = strip ? rb + STRIP_H / 2 : 0;
	r->y = rb + (strip ? STRIP_H : BOX_GAP);
	r->h = BOX_BOTTOM - r->y;
}

/* the clip set to the intersection of the one in use and x0..x1, y0..y1;
 * the one in use goes into was[4] */
static void clip_in(int x0, int y0, int x1, int y1, int *was)
{
	/* rtl: placed - the box is the caller's */
	gfx_get_clip(&was[0], &was[1], &was[2], &was[3]);
	gfx_set_clip(x0 > was[0] ? x0 : was[0], y0 > was[1] ? y0 : was[1],
		     x1 < was[2] ? x1 : was[2], y1 < was[3] ? y1 : was[3]);
}

static void clip_back(const int *was)
{
	/* rtl: placed - the clip as it was */
	gfx_set_clip(was[0], was[1], was[2], was[3]);
}

/* a card's frame: the outline (the accent and thicker when it stands for
 * the setting being changed), the page's colour inside it, as far as the
 * picture (the inside's box, out): only the bands round the picture are
 * drawn - the picture covers the rest, and a large card drawn whole three
 * times over (outline, inside, picture) costs a slide its frames */
static void frame(int x, int y, int w, int h, int b, uint16_t line, int *ix,
		  int *iy, int *iw, int *ih)
{
	const int band[4][4] = {
		{ x, y, x + w, y + IN },
		{ x, y + h - IN, x + w, y + h },
		{ x, y + IN, x + IN, y + h - IN },
		{ x + w - IN, y + IN, x + w, y + h - IN },
	};
	int was[4], i;

	/* rtl: placed - the card's x is the caller's (view_cards()) */
	for (i = 0; i < 4; i++) {
		clip_in(band[i][0], band[i][1], band[i][2], band[i][3], was);
		gfx_round_rect(x, y, w, h, 10, line);
		gfx_round_rect(x + b, y + b, w - 2 * b, h - 2 * b, 10 - b,
			       C_BG);
		clip_back(was);
	}
	*ix = x + IN;
	*iy = y + IN;
	*iw = w - 2 * IN;
	*ih = h - 2 * IN;
}

/* the miniature's scale and place to fit w x h units centred in the box;
 * the box round it in the page's colour (the miniature fills its own) */
static void fit(int x, int y, int bw, int bh, int w, int h)
{
	float s = (float)bw / (float)w, t = (float)bh / (float)h;
	int x0, y0, x1, y1;

	/* rtl: placed - the box is the caller's; its bands symmetric */
	if (t < s)
		s = t;
	m_at_w((float)x + ((float)bw - (float)w * s) / 2.0f,
	       (float)y + ((float)bh - (float)h * s) / 2.0f, s, w);
	x0 = mx(0);
	y0 = my(0);
	x1 = mx((float)w);
	y1 = my((float)h);
	gfx_fill(x, y, bw, y0 - y, C_BG);
	gfx_fill(x, y1, bw, y + bh - y1, C_BG);
	gfx_fill(x, y0, x0 - x, y1 - y0, C_BG);
	gfx_fill(x1, y0, x + bw - x1, y1 - y0, C_BG);
}

/* ------------------------------------------------- the views' cards */

/* Games View: the focused row's views side by side, a card each, the
 * chosen one outlined in the accent with a check by its name (as the Dark
 * mode cards on Display), the cards as large as the room lets them be */
static void view_cards(int k, const struct room *r, int dy)
{
	int n = kind_count(k), cur = kind_pos(k), i;
	int cw, ch = r->h - LABEL_H, iw16 = icon_width(ICON_CHECK, 16);

	if (n < 1)
		return;
	cw = (r->w - (n - 1) * CARD_GAP) / n;
	for (i = 0; i < n; i++) {
		const struct view *v = view_nth(k, i);
		int x = r->x + i * (cw + CARD_GAP), y = r->y + dy;
		int chosen = i == cur, ix, iy, iw, ih, was[4], lw, tx;
		char name[64];

		if (i == n - 1)		/* the last one ends at the margin */
			x = r->x + r->w - cw;
		x = rtl_x_in(x, cw, r->x, r->x + r->w);	/* the first at the start */
		frame(x, y, cw, ch, chosen ? 3 : 1, chosen ? C_ACCENT : C_INK3,
		      &ix, &iy, &iw, &ih);
		clip_in(ix, iy, ix + iw, iy + ih, was);
		fit(ix, iy, iw, ih, DW, DH);
		if (v && v->mock)
			v->mock(0, 0, DW, DH);
		m_at(0, 0, 1);
		clip_back(was);
		/* its name under it, shortened to the card's width */
		gfx_text_fit(name, sizeof(name), 16,
			     cw - (chosen ? iw16 + 6 : 0),
			     T(view_names(k)[i]));
		lw = gfx_text_width(16, name);
		/* the check before the name: centred together, mirrored
		 * within the card (the check is no arrow: not turned) */
		tx = x + cw / 2 - (chosen ? (lw + iw16 + 6) / 2 : lw / 2);
		if (chosen) {
			icon_draw(ICON_CHECK, rtl_x_in(tx, iw16, x, x + cw),
				  y + ch + 7, 16, C_ACCENT);
			tx += iw16 + 6;
		}
		gfx_text(rtl_x_in(tx, lw, x, x + cw), y + ch + 6, 16,
			 chosen ? C_ACCENT : C_INK, name);
	}
}

/* ------------------------------------------------------- the accent card */

/* one theme's page in miniature in the accent, in units (DW x DH): the
 * header's L and R pills in the tint, the tab in the accent, a picked row
 * (the tint, its words and its choice in the accent), a switch that is on,
 * a slider, a filled button, the hints */
static void mock_accent_one(int x, int y, int w, int h)
{
	int sx = x + 8, sw = w - 16;

	m_fill(x, y, w, h, C_BG);
	m_round_rect(x + 4, y + 4, 10, 10, 3, C_SEL);
	m_fill(x + 18, y + 8, 16, 3, C_ACCENT);
	m_fill(x + 38, y + 8, 11, 3, C_INK);
	m_fill(x + 53, y + 8, 20, 3, C_INK);
	m_round_rect(x + 77, y + 4, 10, 10, 3, C_SEL);
	m_fill(x + w - 34, y + 8, 12, 3, C_INK);	/* the clock */
	m_fill(x + w - 17, y + 6, 11, 7, C_INK3);	/* the battery */
	m_fill(x + w - 16, y + 7, 9, 5, C_BG);
	m_fill(x + w - 15, y + 8, 6, 3, C_INK);
	/* the picked row: the tint; its words and its choice in the accent */
	m_fill(x, y + 20, w, 24, C_SEL);
	m_fill(sx, y + 26, 46, 3, C_ACCENT);
	m_fill(sx, y + 34, 30, 2, C_ACCENT);
	m_fill(x + w - 40, y + 29, 2, 6, C_ACCENT);
	m_fill(x + w - 35, y + 31, 22, 3, C_ACCENT);
	m_fill(x + w - 10, y + 29, 2, 6, C_ACCENT);
	/* a row with a switch that is on */
	m_fill(sx, y + 51, 42, 3, C_INK);
	m_fill(sx, y + 58, 28, 2, C_INK2);
	m_round_rect(x + w - 28, y + 50, 20, 11, 5, C_FILL);
	m_circle((float)(x + w - 13) + 0.5f, (float)y + 55.5f, 3.6f, C_KNOB);
	/* a slider, three fifths along */
	m_fill(sx, y + 68, 34, 3, C_INK);
	m_fill(sx, y + 77, sw, 3, C_SURFACE);
	m_fill(sx, y + 77, sw * 3 / 5, 3, C_FILL);
	m_circle((float)(sx + sw * 3 / 5), (float)y + 78.5f, 4.0f, C_FILL);
	/* a filled button, the hints at the foot */
	m_round_rect(sx, y + 88, 48, 13, 5, C_FILL);
	m_fill(sx + 12, y + 93, 24, 3, C_ONACC);
	m_circle((float)(x + w - 34), (float)(y + h - 7), 3.0f, C_SURFACE);
	m_fill(x + w - 29, y + h - 8, 8, 2, C_INK);
	m_circle((float)(x + w - 16), (float)(y + h - 7), 3.0f, C_SURFACE);
	m_fill(x + w - 11, y + h - 8, 6, 2, C_INK);
}

/* the accent i in the light theme (left) and the dark one (right), each a
 * page in miniature as large as its half */
static void mock_accent(int i, int x, int y, int w, int h)
{
	const struct palette *was = pal;
	int half = w / 2, d;

	for (d = 0; d < 2; d++) {
		int hx = d ? x + half : x, hw = d ? w - half : half;

		/* the light one at the start side */
		hx = rtl_x_in(hx, hw, x, x + w);
		pal = theme_preview(d, i);
		fit(hx, y, hw, h, DW, DH);
		mock_accent_one(0, 0, DW, DH);
	}
	m_at(0, 0, 1);
	pal = was;
}

/* ------------------------------------------------------ the R36S's card */

/* The R36S in the chosen shell in the middle, the ones Left and Right give
 * either side of it, dimmed: each drawn in 3D once per shell (and palette:
 * the glass shows the card's colour through) and kept, four at most (the
 * three shown and the one a slide brings in). One 3D drawing a frame at
 * most: the others come in the frames after. */
#define HAND_KEEP	4

static struct {
	int shell, key, w, h, bad;
	unsigned used;
	uint16_t *px;
} hand[HAND_KEEP];
static unsigned hand_clock;
static int hand_budget = 1;	/* 3D drawings left this frame */
static int hand_waiting;	/* a picture was not there yet */

static void hand_init(void)
{
	static int done;
	int i;

	if (done)
		return;
	done = 1;
	for (i = 0; i < HAND_KEEP; i++)
		hand[i].shell = -1;
}

static const uint16_t *hand_pic(int shell, int w, int h)
{
	int i, k = theme_key(), old = 0;

	hand_init();
	for (i = 0; i < HAND_KEEP; i++)
		if (hand[i].shell == shell && hand[i].key == k &&
		    hand[i].w == w && hand[i].h == h) {
			hand[i].used = ++hand_clock;
			return hand[i].bad ? NULL : hand[i].px;
		}
	if (hand_budget <= 0) {
		hand_waiting = 1;
		return NULL;
	}
	/* the one not used for the longest goes */
	for (i = 1; i < HAND_KEEP; i++)
		if (hand[i].used < hand[old].used)
			old = i;
	i = old;
	if (hand[i].px && (hand[i].w != w || hand[i].h != h)) {
		free(hand[i].px);
		hand[i].px = NULL;
	}
	if (!hand[i].px)
		hand[i].px = malloc((size_t)w * (size_t)h * sizeof(uint16_t));
	hand_budget--;
	hand[i].shell = shell;
	hand[i].key = k;
	hand[i].w = w;
	hand[i].h = h;
	hand[i].used = ++hand_clock;
	/* a picture that cannot be made is not tried again every frame */
	hand[i].bad = !hand[i].px ||
		      handheld_render(shell, hand[i].px, w, h, C_BG) != 0;
	return hand[i].bad ? NULL : hand[i].px;
}

/* the picture at x, y within the clip; dimmed: halfway to the page */
static void blit(const uint16_t *px, int x, int y, int w, int h, int dim)
{
	int c0, r0, c1, r1, a, b, r;
	uint16_t pg = C_BG, bg = (uint16_t)((pg & 0xF7DE) >> 1);

	gfx_get_clip(&c0, &r0, &c1, &r1);
	a = x > c0 ? x : c0;
	b = x + w < c1 ? x + w : c1;
	for (r = 0; r < h && b > a; r++) {
		const uint16_t *s = &px[r * w + (a - x)];
		uint16_t *d;
		int c;

		if (y + r < r0 || y + r >= r1)
			continue;
		d = &gfx_hi[y + r][a];
		if (!dim) {
			memcpy(d, s, (size_t)(b - a) * sizeof(*d));
			continue;
		}
		/* the page around the R36S stays the page's own colour (the
		 * halving would lose its low bits) */
		for (c = 0; c < b - a; c++)
			d[c] = s[c] == pg ? pg :
			       (uint16_t)(((s[c] & 0xF7DE) >> 1) + bg);
	}
}

/* the shells around the chosen one n, the strip moved by off px (a slide):
 * three slots side by side fill the card (the few columns left over, and
 * a slot whose picture is not made yet, in the page's colour) */
static void mock_handheld(int n, int x, int y, int w, int h, int off)
{
	int pw = w / 3 < 320 ? w / 3 : 320, ph = h < 240 ? h : 240;
	int lead = (w - 3 * pw) / 2, mid = x + lead + pw, rel;
	int py = y + (h - ph) / 2;

	/* rtl: placed - the page's colour round the strip, the slots' order
	 * mirrored below */
	gfx_fill(x, y, w, py - y, C_BG);
	gfx_fill(x, py + ph, w, y + h - py - ph, C_BG);
	gfx_fill(x, py, lead, ph, C_BG);
	gfx_fill(mid + 2 * pw, py, x + w - mid - 2 * pw, ph, C_BG);
	/* the middle first: it is the one drawn first when none is kept */
	for (rel = 0; rel <= 4; rel++) {
		int d = rel == 0 ? 0 : (rel & 1 ? (rel + 1) / 2 : -rel / 2);
		/* the next shell at the end side (right to left: Left
		 * brings it, from the left) */
		int px = mid + (rtl_on() ? -d : d) * pw + off, s;
		const uint16_t *pic;

		if (px + pw <= x + lead || px >= x + lead + 3 * pw)
			continue;
		s = ((n + d) % HANDHELD_N + HANDHELD_N) % HANDHELD_N;
		pic = hand_pic(s, pw, ph);
		if (pic)
			blit(pic, px, py, pw, ph, abs(px - mid) > pw / 2);
		else
			gfx_fill(px, py, pw, ph, C_BG);
	}
}

void viewcards_page_leave(struct page *p)
{
	int i;

	(void)p;
	/* a slide cut short by leaving would go on over the next page's
	 * preview (sl and vs are shared by all three viewcards pages):
	 * rest both at their end, as a page opened fresh has them */
	sl.t = 1;
	vs.t = 1;
	for (i = 0; i < HAND_KEEP; i++) {
		free(hand[i].px);
		hand[i].px = NULL;
		hand[i].shell = -1;
		hand[i].bad = 0;
	}
	handheld_release();
}

/* ------------------------------------------------------------ the card */

/* the card filling the room: the accent, the shells or the shelf; a slide
 * to a new choice moves its inside sideways */
static void big_card(int k, const struct room *r, int dy)
{
	int ix, iy, iw, ih, was[4];

	frame(r->x, r->y + dy, r->w, r->h, k >= 0 ? 2 : 1,
	      k >= 0 ? C_ACCENT : C_INK3, &ix, &iy, &iw, &ih);
	clip_in(ix, iy, ix + iw, iy + ih, was);
	if (k == K_SHELF) {
		/* the shelf: as high as the card, as long as it */
		float s = (float)ih / (float)SHELF_H;

		/* reflected about the card's middle (the ledge's end at
		 * the right) */
		m_at_w((float)ix, (float)iy, s, (int)((float)iw / s));
		mock_colours(0, 0, (int)((float)iw / s) + 1, SHELF_H);
		m_at(0, 0, 1);
	} else if (sl.page == k && sl.t < 1) {
		float e = 1.0f - ease_fosi(sl.t);
		int span = k == K_HANDHELD ? iw / 3 : iw;
		int off = (int)((float)(sl.dir * span) * e + 0.5f);

		if (k == K_HANDHELD) {
			mock_handheld(kind_pos(k), ix, iy, iw, ih, off);
		} else {
			mock_accent(sl.from, ix + off - sl.dir * iw, iy, iw, ih);
			mock_accent(kind_pos(k), ix + off, iy, iw, ih);
		}
	} else if (k == K_HANDHELD) {
		mock_handheld(kind_pos(k), ix, iy, iw, ih, 0);
	} else {
		mock_accent(kind_pos(k), ix, iy, iw, ih);
	}
	clip_back(was);
}

static void preview(int k, const struct room *r, int dy)
{
	if (k == VIEW_SYSTEMS || k == VIEW_GAMES)
		view_cards(k, r, dy);
	else
		big_card(k, r, dy);
}

/* the swatches under the rows: a colour each, the chosen one ringed */
static void swatches(int k, int y)
{
	int n = kind_count(k), cur = kind_pos(k), i;

	for (i = 0; i < n; i++) {
		float cx = (float)rtl_px(320 + (2 * i - (n - 1)) * 8);

		gfx_circle(cx, (float)y, 5.0f, k == K_ACCENT ?
			   theme_accent_swatch(i) : handheld_color(i));
		if (i == cur)
			gfx_ring(cx, (float)y, 8.0f, 1.5f, C_ACCENT);
	}
}

void viewcards_page_draw(struct page *p)
{
	const struct wrow *f = wl_focused(&p->wl);
	int k = f ? row_page(f->id) : K_SHELF;
	struct room r;

	room_of(&p->wl, is_colour(k), &r);
#ifdef X7_HEADLESS
	{
		static int last[5] = { -1 };
		int now[5] = { rows_bottom(&p->wl), r.x, r.y, r.w, r.h };

		if (memcmp(now, last, sizeof(now))) {
			memcpy(last, now, sizeof(now));
			fprintf(stderr, "x7fe: viewcards room rows_end=%d "
				"x=%d y=%d w=%d h=%d bottom=%d strip=%d\n",
				now[0], r.x, r.y, r.w, r.h, WL_BOTTOM,
				r.strip_y);
		}
	}
#endif
	if (vs.t < 1 && vs.from != k) {
		/* the room's height: the move goes a card's height and the
		 * gap, the one before leaving the other way */
		int span = r.h + BOX_GAP, was[4];
		int off = (int)((float)span * (1.0f - ease_fosi(vs.t)) + 0.5f);

		clip_in(0, r.y, 640, r.y + r.h, was);
		preview(vs.from, &r, -vs.dir * (span - off));
		preview(k, &r, vs.dir * off);
		clip_back(was);
	} else {
		preview(k, &r, 0);
	}
	if (r.strip_y)
		swatches(k, r.strip_y);
	wl_draw(&p->wl);
}

/* ------------------------------------------------------------ the rows */

static const int row_pages[VIEW_NPAGES + 2] = { VIEW_SYSTEMS, VIEW_GAMES,
						K_ACCENT, K_HANDHELD };

void viewcards_rows(struct wlist *l)
{
	wl_choice(l, VIEWCARDS_ROW_SYSTEMS, T("Systems view"),
		  view_names(VIEW_SYSTEMS), view_count(VIEW_SYSTEMS),
		  view_pos(VIEW_SYSTEMS));
	wl_choice(l, VIEWCARDS_ROW_GAMES, T("Games view"),
		  view_names(VIEW_GAMES), view_count(VIEW_GAMES),
		  view_pos(VIEW_GAMES));
}

/* the Colors rows: their options are the presets' names (the accents in
 * theme.c's order) */
static const char *const accent_opts[THEME_NACCENTS] = {
	N_("SNES purple"), N_("Blue"), N_("Teal"), N_("Green"),
	N_("Orange"), N_("Red"), N_("Pink"), N_("Graphite"),
};
static const char *hand_opts[HANDHELD_N];

void viewcards_color_rows(struct wlist *l)
{
	int i;

	for (i = 0; i < HANDHELD_N; i++)
		hand_opts[i] = handheld_name(i);
	wl_choice(l, VIEWCARDS_ROW_ACCENT, T("Accent color"), accent_opts,
		  THEME_NACCENTS, theme_accent());
	wl_choice(l, VIEWCARDS_ROW_HANDHELD, T("Handheld color"), hand_opts,
		  HANDHELD_N, handheld_current());
}

/* a choice made: saved and used at once (the accent everywhere) */
static int kind_set(int page, int n)
{
	if (page == K_ACCENT) {
		theme_set_accent(n);
		return sysconf_set(SC_ACCENT, theme_accent_id(n));
	}
	if (page == K_HANDHELD)
		return handheld_set(n);
	return view_set(page, n);
}

/* a choice made; dir: where the new one comes from on the card (0: no
 * slide, a choice from the list). The views' cards show every choice:
 * the outline moves to the new one, nothing slides. */
static void choose(int page, int n, int dir)
{
	int was = kind_pos(page);

	if (n == was)
		return;
	if (kind_set(page, n))
		set_toast(T("Could not save the setting"));
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: viewcards choose kind=%d %d -> %d\n", page, was,
		n);
#endif
	if (dir && is_colour(page)) {
		sl.page = page;
		sl.from = was;
		sl.dir = dir;
		sl.t = 0;
	}
}

static void picked(int idx, void *ctx)
{
	choose(*(const int *)ctx, idx, 0);
}

static void row_act(struct page *p, int ev, int id, int k)
{
	int page = row_page(id);
	const struct wrow *r = &p->wl.rows[p->wl.focus];

	if (ev == WL_ACTIVATE && page == K_ACCENT)
		radio_open("Accent color", accent_opts, THEME_NACCENTS,
			   theme_accent(), picked, (void *)&row_pages[page]);
	else if (ev == WL_ACTIVATE && page == K_HANDHELD)
		radio_open("Handheld color", hand_opts, HANDHELD_N,
			   handheld_current(), picked,
			   (void *)&row_pages[page]);
	else if (ev == WL_ACTIVATE)
		radio_open(page == VIEW_GAMES ? "Games view" : "Systems view",
			   view_names(page), view_count(page), view_pos(page),
			   picked, (void *)&row_pages[page]);
	else	/* rtl: screen - the slide comes from the side pressed
		 * (the choice itself: wlist.c, rtl_key()) */
		choose(page, r->pos, k == K_LEFT ? -1 : 1);
}

/* nav.c's page_key() does this for list pages; a page that draws itself
 * (the card) gets no list events from it, so the same steps are here */
int viewcards_page_key(struct page *p, int k)
{
	const struct wrow *f = wl_focused(&p->wl);
	int before = f ? row_page(f->id) : K_SHELF, at = p->wl.focus;
	int ev = wl_key(&p->wl, k), id = p->wl.ev_id, depth;

	if (ev == WL_NONE)
		return 0;	/* B closes the page, as on every list */
	if (ev == WL_MOVED) {
		/* another row's preview: it slides in the way the focus
		 * went (on Cartridge Colors every row has the shelf) */
		f = wl_focused(&p->wl);
		if (f && row_page(f->id) != before && before >= 0 &&
		    row_page(f->id) >= 0) {
			vs.from = before;
			vs.dir = p->wl.focus > at ? 1 : -1;
			vs.t = 0;
			sl.t = 1;
		}
		return 1;
	}
	/* A on a row: the press shows on it (a change with Left/Right is
	 * no press) */
	if (k == K_A) {
		int x, y, w, h, c0, c1;

		if (wl_focus_box(&p->wl, &x, &y, &w, &h, &c0, &c1))
			ripple_press(x, y, w, h, 0, C_INK, c0, c1);
	}
	depth = nav_depth();
	if (row_page(id) >= 0)
		row_act(p, ev, id, k);
	else if (p->def->act)
		p->def->act(p, ev, id);
	/* what changed shows - only while this page is still the one up: a
	 * page that opened over it (with or without its slide) or closed it
	 * is left alone; this one is built again when it is back */
	if (state == ST_PAGE && nav_depth() == depth && p->def->build)
		p->def->build(p);
	return 1;
}

int viewcards_page_anim(struct page *p, double dt)
{
	int moving = wl_tick(&p->wl, dt);

	/* a new frame: one more 3D drawing may be made; a picture still
	 * missing asks for the frame */
	hand_budget = 1;
	if (hand_waiting) {
		hand_waiting = 0;
		moving = 1;
	}
	if (sl.t < 1) {
		sl.t += (float)(dt / EASE_PAGE);
		if (sl.t > 1)
			sl.t = 1;
		moving = 1;
	}
	if (vs.t < 1) {
		vs.t += (float)(dt / EASE_PAGE);
		if (vs.t > 1)
			vs.t = 1;
		moving = 1;
	}
	return moving;
}
