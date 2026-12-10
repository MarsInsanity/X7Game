// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * viewcards - the Customization page's preview card, see viewcards.h.
 *
 * The miniatures are drawn the way the Dark mode cards draw theirs: bars
 * for the words, round rects for the buttons, in the colours of the theme
 * in use, so the card looks like the page it stands for at a glance.
 */
#include <stdio.h>

#include "app.h"
#include "colors.h"
#include "ease.h"
#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "radio.h"
#include "ripple.h"
#include "shelf.h"
#include "theme.h"
#include "ui.h"
#include "viewcards.h"
#include "views.h"

/* 4:3, the console's own screen, a quarter of it */
#define CARD_W		160
#define CARD_H		120
#define CARD_Y		78
#define CARD_X		(320 - CARD_W / 2)
#define IN		4		/* the picture inside the outline */
#define DOTS_Y		(CARD_Y + CARD_H + 11)
#define DOT_GAP		12

/* the models keep their own colours whatever the theme */
#define C_CONSOLE	RGB(0xB9, 0xBC, 0xC4)
#define C_CONSOLE2	RGB(0x7D, 0x81, 0x8A)
#define C_CART		RGB(0x8C, 0x8F, 0x96)	/* a cartridge's own grey */
#define C_SKY		RGB(0x7F, 0xB3, 0xE6)	/* the plain label's sunset */
#define C_SUN		RGB(0xF2, 0xA6, 0x5A)

/* ------------------------------------------------------ the miniatures */

static void hdr(int x, int y, int w)
{
	gfx_round_rect(x + 3, y + 3, 8, 8, 2, C_SEL);
	gfx_fill(x + 15, y + 6, 14, 2, C_ACCENT);	/* Games */
	gfx_fill(x + 32, y + 6, 9, 2, C_INK);		/* Apps */
	gfx_fill(x + 44, y + 6, 16, 2, C_INK);		/* Settings */
	gfx_round_rect(x + 63, y + 3, 8, 8, 2, C_SEL);
	gfx_fill(x + w - 32, y + 6, 12, 2, C_INK);	/* the clock */
	gfx_fill(x + w - 16, y + 4, 10, 6, C_INK3);	/* the battery */
	gfx_fill(x + w - 15, y + 5, 8, 4, C_BG);
	gfx_fill(x + w - 13, y + 6, 5, 2, C_INK);
}

/* n hint buttons at the foot, right */
static void hints(int x, int y, int w, int h, int n)
{
	int i, hx = x + w - 22 * n - 2;

	for (i = 0; i < n; i++, hx += 22) {
		gfx_circle((float)hx + 3, (float)(y + h - 7), 3.0f, C_SURFACE);
		gfx_fill(hx + 8, y + h - 8, 10, 2, C_INK);
	}
}

static void console(int x, int y, int w, int h)
{
	gfx_round_rect(x, y, w, h, h / 5 + 1, C_CONSOLE);
	gfx_fill(x + w / 4, y + h / 6, w / 2, h / 5 + 1, C_CONSOLE2);
	gfx_circle((float)(x + w / 5), (float)(y + h * 2 / 3), h / 10.0f + 1,
		   C_CONSOLE2);
	gfx_circle((float)(x + w * 4 / 5), (float)(y + h * 2 / 3),
		   h / 10.0f + 1, C_CONSOLE2);
}

/* a cartridge standing: its shell, a notch at the top, the label */
static void cart(int x, int y, int w, int h, uint16_t body)
{
	int lx = x + w / 6, lw = w - 2 * (w / 6), ly = y + h / 6;
	int lh = h / 2;

	gfx_round_rect(x, y, w, h, w / 8 + 1, body);
	gfx_fill(x + w / 3, y, w / 3, h / 14 + 1, C_BG);
	gfx_fill(lx, ly, lw, lh / 2, C_SKY);
	gfx_fill(lx, ly + lh / 2, lw, lh - lh / 2, C_SUN);
}

/* five stars as dots, n of them lit */
static void star_dots(int x, int y, int n)
{
	int i;

	for (i = 0; i < 5; i++)
		gfx_circle((float)(x + 1 + 4 * i), (float)y + 1, 1.4f,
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
 * darker than the front; a bright line along the top's front edge. */
static void ledge(int fx0, int x1, int ft, int fb, int td)
{
	const struct shelf_look *l = shelf_look_theme(C_BG, 0);
	uint16_t t = RGB(l->top[0], l->top[1], l->top[2]);
	uint16_t f = scale565(t, l->face), e = scale565(t, l->face * 0.76f);
	uint16_t hl = RGB(l->top[0] + (int)((255 - l->top[0]) * l->edge_lift),
			  l->top[1] + (int)((255 - l->top[1]) * l->edge_lift),
			  l->top[2] + (int)((255 - l->top[2]) * l->edge_lift));
	int k, j;

	for (k = 0; k < td; k++) {
		int in = 3 * (k + 1) / td;	/* 0..3: the end leans back */

		gfx_fill(fx0 - in, ft - 1 - k, x1 - fx0 + in, 1, t);
	}
	for (j = 1; j <= 3; j++) {
		int up = j * td / 3 - 1;	/* the top's edge there */

		gfx_fill(fx0 - j, ft - up, 1, fb - ft + up, e);
	}
	gfx_fill(fx0, ft, x1 - fx0, fb - ft, f);
	gfx_fill(fx0, ft, x1 - fx0, 1, hl);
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
			gfx_round_rect(x + 2, ry + 1, 70, 14, 4, C_SEL);
		gfx_fill(x + 7, ry + 4, len[i], 2, picked ? C_ACCENT : C_INK);
		if (stars) {
			star_dots(x + 7, ry + 9, 3 + i % 3);
			gfx_fill(x + 29, ry + 10, len[i] / 3, 1,
				 picked ? C_ACCENT : C_INK2);
		} else {
			gfx_fill(x + 7, ry + 10, len[i] / 2, 1,
				 picked ? C_ACCENT : C_INK2);
		}
	}
	gfx_fill(x + 75, y + 20, 1, 76, C_SURFACE);	/* the track */
	gfx_fill(x + 75, y + 20, 1, 22, C_INK3);
}

void viewcards_mock_home_carousel(int x, int y, int w, int h)
{
	int cx = x + w / 2, i;

	gfx_fill(x, y, w, h, C_BG);
	hdr(x, y, w);
	console(cx - 52 - 16, y + 44, 32, 19);
	console(cx + 52 - 16, y + 44, 32, 19);
	console(cx - 24, y + 38, 48, 29);
	gfx_fill(cx - 18, y + 76, 36, 3, C_INK);	/* its name */
	gfx_fill(cx - 11, y + 83, 22, 2, C_INK2);	/* its games */
	for (i = 0; i < 4; i++) {
		if (i == 1)
			gfx_circle((float)(x + 6 + 5 * i), (float)(y + h - 7),
				   1.6f, C_INK);
		else
			gfx_ring((float)(x + 6 + 5 * i), (float)(y + h - 7),
				 1.6f, 0.6f, C_INK);
	}
	hints(x, y, w, h, 3);
}

void viewcards_mock_home_list(int x, int y, int w, int h)
{
	int sx = x + 80;

	gfx_fill(x, y, w, h, C_BG);
	hdr(x, y, w);
	rows(x, y, 0);
	/* the ledge goes with the model: a console stands taller than a
	 * cartridge, its ledge lower */
	ledge(sx + 4, x + w, y + 68, y + h - 13, 6);
	console(sx + 4 + (x + w - sx - 4) / 2 - 18, y + 40, 36, 24);
	gfx_fill(sx + 8, y + 74, 30, 3, C_INK);
	gfx_fill(sx + 8, y + 81, 20, 2, C_INK2);
	hints(x, y, w, h, 3);
}

void viewcards_mock_game_carts(int x, int y, int w, int h)
{
	int cx = x + w / 2;

	gfx_fill(x, y, w, h, C_BG);
	hdr(x, y, w);
	cart(cx - 46 - 12, y + 34, 24, 28, C_CART);
	cart(cx + 46 - 12, y + 34, 24, 28, C_CART);
	cart(cx - 17, y + 26, 34, 40, C_CART);
	gfx_fill(cx - 20, y + 74, 40, 3, C_INK);	/* its name */
	star_dots(cx - 18, y + 81, 4);
	gfx_fill(cx + 4, y + 81, 14, 2, C_INK2);	/* its year, genre */
	gfx_fill(x + 4, y + h - 8, 10, 2, C_INK);	/* 2/12 */
	hints(x, y, w, h, 4);
}

void viewcards_mock_game_list(int x, int y, int w, int h)
{
	int sx = x + 80, i;

	gfx_fill(x, y, w, h, C_BG);
	hdr(x, y, w);
	rows(x, y, 1);
	ledge(sx + 4, x + w, y + 62, y + h - 13, 6);
	cart(sx + 4 + (x + w - sx - 4) / 2 - 11, y + 32, 22, 27, C_CART);
	gfx_fill(sx + 8, y + 67, 30, 3, C_INK);
	for (i = 0; i < 3; i++) {
		gfx_fill(sx + 8, y + 74 + 6 * i, 12, 1, C_INK2);
		gfx_fill(x + w - 14, y + 74 + 6 * i, 10, 1, C_INK);
	}
	hints(x, y, w, h, 4);
}

/* The other rows: a few cartridges on a shelf in the colours the
 * Cartridge colors setting gives the games that have no choice of their
 * own: all coloured, some (per system), or none. */
static void mock_colours(int x, int y, int w, int h)
{
	/* red, blue, yellow, green, purple in tint.c's presets: colours a
	 * label picture gives often */
	static const int tint_of[5] = { 2, 7, 4, 5, 8 };
	int mode = colors_auto_mode(), i, cw = 20, gap = 4;
	int x0 = x + 18 + (w - 18 - 5 * cw - 4 * gap) / 2;

	gfx_fill(x, y, w, h, C_BG);
	ledge(x + 14, x + w, y + 78, y + h, 6);
	for (i = 0; i < 5; i++) {
		int on = mode == COLORS_AUTO_ALL ||
			 (mode == COLORS_AUTO_SYSTEMS && !(i & 1));
		int ch = 34 + (i & 1) * 4;

		cart(x0 + i * (cw + gap), y + 75 - ch, cw, ch,
		     on ? colors_preset_tint(tint_of[i]) : C_CART);
	}
}

/* ------------------------------------------------------------ the card */

/* the slide to a new view: from the one before, dir +1 the new one comes
 * from the right */
static struct {
	int page, from, dir;
	float t;		/* 0..1; 1 at rest */
} sl = { .t = 1 };

static int row_page(int id)
{
	if (id == VIEWCARDS_ROW_SYSTEMS)
		return VIEW_SYSTEMS;
	if (id == VIEWCARDS_ROW_GAMES)
		return VIEW_GAMES;
	return -1;
}

static void mock_of(const struct view *v, int x, int y, int w, int h)
{
	if (v->mock)
		v->mock(x, y, w, h);
	else
		gfx_fill(x, y, w, h, C_BG);
}

static void card(int page)
{
	int b = page >= 0 ? 2 : 1;
	int ix = CARD_X + IN, iy = CARD_Y + IN, iw = CARD_W - 2 * IN;
	int ih = CARD_H - 2 * IN, cx0, cy0, cx1, cy1;

	/* the card stands for the setting being changed: outlined in the
	 * accent colour on its rows, as the chosen theme card is */
	gfx_round_rect(CARD_X, CARD_Y, CARD_W, CARD_H, 10,
		       page >= 0 ? C_ACCENT : C_INK3);
	gfx_round_rect(CARD_X + b, CARD_Y + b, CARD_W - 2 * b, CARD_H - 2 * b,
		       10 - b, C_BG);
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	gfx_set_clip(ix > cx0 ? ix : cx0, iy > cy0 ? iy : cy0,
		     ix + iw < cx1 ? ix + iw : cx1,
		     iy + ih < cy1 ? iy + ih : cy1);
	if (page < 0) {
		mock_colours(ix, iy, iw, ih);
	} else if (sl.page == page && sl.t < 1) {
		int off = (int)((float)(sl.dir * iw) *
				(1.0f - ease_fosi(sl.t)) + 0.5f);

		mock_of(view_nth(page, sl.from), ix + off - sl.dir * iw, iy,
			iw, ih);
		mock_of(view_of(page), ix + off, iy, iw, ih);
	} else {
		mock_of(view_of(page), ix, iy, iw, ih);
	}
	gfx_set_clip(cx0, cy0, cx1, cy1);
}

/* the dots under the card: one per view, the chosen one filled */
static void dots(int page)
{
	int n = view_count(page), cur = view_pos(page), i;

	for (i = 0; i < n; i++) {
		float cx = 320.0f + ((float)i - (float)(n - 1) / 2.0f) *
			   DOT_GAP;

		if (i == cur)
			gfx_circle(cx, DOTS_Y, 3.5f, C_ACCENT);
		else
			gfx_ring(cx, DOTS_Y, 3.5f, 1.0f, C_INK3);
	}
}

void viewcards_page_draw(struct page *p)
{
	const struct wrow *r = wl_focused(&p->wl);
	int page = r ? row_page(r->id) : -1;

	card(page);
	if (page >= 0)
		dots(page);
	wl_draw(&p->wl);
}

/* ------------------------------------------------------------ the rows */

static const int row_pages[VIEW_NPAGES] = { VIEW_SYSTEMS, VIEW_GAMES };

void viewcards_rows(struct wlist *l)
{
	wl_choice(l, VIEWCARDS_ROW_SYSTEMS, T("Systems view"),
		  view_names(VIEW_SYSTEMS), view_count(VIEW_SYSTEMS),
		  view_pos(VIEW_SYSTEMS));
	wl_choice(l, VIEWCARDS_ROW_GAMES, T("Games view"),
		  view_names(VIEW_GAMES), view_count(VIEW_GAMES),
		  view_pos(VIEW_GAMES));
}

/* a view chosen; dir: where the new one comes from on the card (0: no
 * slide, a choice from the list) */
static void choose(int page, int n, int dir)
{
	int was = view_pos(page);

	if (n == was)
		return;
	if (view_set(page, n))
		set_toast(T("Could not save the setting"));
	if (dir) {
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

	if (ev == WL_ACTIVATE)
		radio_open(page == VIEW_GAMES ? "Games view" : "Systems view",
			   view_names(page), view_count(page), view_pos(page),
			   picked, (void *)&row_pages[page]);
	else
		choose(page, r->pos, k == K_LEFT ? -1 : 1);
}

/* nav.c's page_key() does this for list pages; a page that draws itself
 * (the card) gets no list events from it, so the same steps are here */
int viewcards_page_key(struct page *p, int k)
{
	int ev = wl_key(&p->wl, k), id = p->wl.ev_id, depth;

	if (ev == WL_NONE)
		return 0;	/* B closes the page, as on every list */
	if (ev == WL_MOVED)
		return 1;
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

	if (sl.t < 1) {
		sl.t += (float)(dt / EASE_PAGE);
		if (sl.t > 1)
			sl.t = 1;
		moving = 1;
	}
	return moving;
}
