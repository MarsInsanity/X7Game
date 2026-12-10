// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * themecards - the preview cards, see themecards.h. A card is drawn in
 * the palette of the theme it stands for, whatever theme is in use, so
 * that the choice can be seen before it is made.
 */
#include "app.h"
#include "gfx.h"
#include "i18n.h"
#include "icons.h"
#include "lift.h"
#include "theme.h"
#include "themecards.h"

/* 4:3, the console's own screen; the two side by side with their labels
 * keep to the row's height (THEMECARDS_H) */
#define CARD_W		208
#define CARD_H		156
#define CARD_GAP	40
#define CARD_TOP	20

/* a switch: on (filled, knob right) or off (the surface, knob left) */
static void mock_switch(int x, int y, int on, const struct palette *p)
{
	gfx_round_rect(x, y, 22, 11, 5, on ? p->accent_fill : p->surface);
	gfx_circle((float)(on ? x + 16 : x + 6), (float)y + 5.5f, 3.8f,
		   p->knob);
}

/* the mock of the frontend inside a card, as on the console's screen at
 * about a third of its size: the header (the L and R buttons, the three
 * tabs, the clock and the battery), the selected row, two rows with a
 * switch each, the hint buttons at the foot; all in the palette p.
 * x, y: the inner top left. */
static void mock(int x, int y, int w, int h, const struct palette *p)
{
	int i, hx;

	gfx_fill(x, y, w, h, p->bg);
	/* the header */
	gfx_round_rect(x + 4, y + 4, 10, 10, 3, p->sel);
	gfx_fill(x + 19, y + 8, 18, 3, p->accent);	/* Games */
	gfx_fill(x + 41, y + 8, 12, 3, p->ink);		/* Apps */
	gfx_fill(x + 57, y + 8, 22, 3, p->ink);		/* Settings */
	gfx_round_rect(x + 84, y + 4, 10, 10, 3, p->sel);
	gfx_fill(x + w - 42, y + 8, 16, 3, p->ink);	/* the clock */
	gfx_fill(x + w - 20, y + 6, 12, 7, p->ink3);	/* the battery */
	gfx_fill(x + w - 19, y + 7, 10, 5, p->bg);
	gfx_fill(x + w - 17, y + 8, 7, 3, p->ink);
	gfx_fill(x + w - 22, y + 8, 2, 3, p->ink3);
	/* the selected row */
	gfx_fill(x, y + 22, w, 34, p->sel);
	gfx_fill(x + 10, y + 30, 74, 4, p->accent);
	gfx_fill(x + 10, y + 40, 50, 3, p->accent);
	/* two rows, a switch on each: on, then off */
	for (i = 0; i < 2; i++) {
		int ry = y + 60 + i * 32;

		gfx_fill(x + 10, ry + 7, 62 - i * 8, 4, p->ink);
		gfx_fill(x + 10, ry + 17, 44 - i * 6, 3, p->ink2);
		mock_switch(x + w - 32, ry + 8, !i, p);
		gfx_fill(x + 6, ry + 30, w - 12, 1, p->surface);
	}
	/* the hint buttons at the foot: a round button and its word, twice */
	hx = x + w - 62;
	for (i = 0; i < 2; i++, hx += 30) {
		gfx_circle((float)hx + 4, (float)(y + h - 10), 4.0f, p->surface);
		gfx_fill(hx + 10, y + h - 11, 14, 3, p->ink);
	}
}

/* the card at x, y; its label under ly, where the card is at rest */
static void card(int x, int y, const struct palette *p, int chosen,
		 const char *label, int ly)
{
	int b = chosen ? 3 : 1;
	int lw = gfx_text_width(16, label);
	int iw = icon_width(ICON_CHECK, 16);
	int tx = x + CARD_W / 2 - (chosen ? (lw + iw + 6) / 2 : lw / 2);

	gfx_round_rect(x, y, CARD_W, CARD_H, 10, chosen ? C_ACCENT : C_INK3);
	/* the picture inside the outline: a round rect clip would be dearer
	 * than rounding only the card and filling the inside square-cornered
	 * a little in from the edge */
	gfx_round_rect(x + b, y + b, CARD_W - 2 * b, CARD_H - 2 * b, 10 - b,
		       p->bg);
	mock(x + b + 2, y + b + 2, CARD_W - 2 * b - 4, CARD_H - 2 * b - 4, p);
	if (chosen) {
		icon_draw(ICON_CHECK, tx, ly + CARD_H + 11, 16, C_ACCENT);
		tx += iw + 6;
	}
	gfx_text(tx, ly + CARD_H + 10, 16, chosen ? C_ACCENT : C_INK, label);
}

void themecards_draw(int y, int chosen, int focused)
{
	int x0 = 320 - CARD_GAP / 2 - CARD_W, i;

	for (i = 0; i < 2; i++) {
		int x = x0 + i * (CARD_W + CARD_GAP), top = y + CARD_TOP;

		/* the chosen card of the focused row stands up from the
		 * page (its label stays where it is) */
		if (focused && i == chosen) {
			float a = lift_amount(LIFT_CARD(i));

			lift_shadow(x, top, CARD_W, CARD_H, 10, a);
			top -= lift_dy(a);
		}
		/* each theme in the accent in use */
		card(x, top, theme_preview(i, theme_accent()), i == chosen,
		     i ? T("Dark mode") : T("Light mode"), y + CARD_TOP);
	}
}
