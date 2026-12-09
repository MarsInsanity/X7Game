// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * themecards - the preview cards, see themecards.h. A card is drawn in
 * the palette of the theme it stands for, whatever theme is in use, so
 * that the choice can be seen before it is made.
 */
#include "app.h"
#include "gfx.h"
#include "icons.h"
#include "theme.h"
#include "themecards.h"

#define CARD_W		118
#define CARD_H		176
#define CARD_GAP	44
#define CARD_TOP	14

/* the mock of the frontend inside a card: the header (the L and R buttons
 * and the tabs as small bars), a selected row and two more, the hint
 * buttons at the foot, all in the palette p. x, y: the inner top left. */
static void mock(int x, int y, int w, int h, const struct palette *p)
{
	int i;

	gfx_fill(x, y, w, h, p->bg);
	/* the header */
	gfx_round_rect(x + 7, y + 7, 10, 10, 3, p->sel);
	gfx_round_rect(x + w - 17, y + 7, 10, 10, 3, p->sel);
	gfx_fill(x + 24, y + 11, 16, 3, p->accent);
	gfx_fill(x + 45, y + 11, 12, 3, p->ink);
	gfx_fill(x + 62, y + 11, 20, 3, p->ink);
	/* the selected row, then two rows */
	gfx_fill(x, y + 28, w, 30, p->sel);
	gfx_fill(x + 10, y + 36, 52, 4, p->accent);
	gfx_fill(x + 10, y + 46, 36, 3, p->accent);
	for (i = 0; i < 2; i++) {
		gfx_fill(x + 10, y + 68 + i * 30, 56, 4, p->ink);
		gfx_fill(x + 10, y + 78 + i * 30, 38, 3, p->ink2);
	}
	/* a switch, and the hint buttons */
	gfx_round_rect(x + w - 34, y + 70, 24, 12, 6, p->accent_fill);
	gfx_circle((float)(x + w - 16), (float)(y + 76), 4.5f, p->knob);
	gfx_round_rect(x + w - 62, y + h - 18, 24, 8, 4, p->surface);
	gfx_round_rect(x + w - 34, y + h - 18, 24, 8, 4, p->surface);
}

static void card(int x, int y, const struct palette *p, int chosen,
		 const char *label)
{
	int b = chosen ? 3 : 1;
	int lw = gfx_text_width(16, label);
	int iw = icon_width(ICON_CHECK, 16);
	int tx = x + CARD_W / 2 - (chosen ? (lw + iw + 6) / 2 : lw / 2);

	gfx_round_rect(x, y, CARD_W, CARD_H, 12, chosen ? C_ACCENT : C_INK3);
	/* the picture inside the outline: a round rect clip would be dearer
	 * than rounding only the card and filling the inside square-cornered
	 * a little in from the edge */
	gfx_round_rect(x + b, y + b, CARD_W - 2 * b, CARD_H - 2 * b, 10 - b,
		       p->bg);
	mock(x + b + 2, y + b + 3, CARD_W - 2 * b - 4, CARD_H - 2 * b - 6, p);
	if (chosen) {
		icon_draw(ICON_CHECK, tx, y + CARD_H + 11, 16, C_ACCENT);
		tx += iw + 6;
	}
	gfx_text(tx, y + CARD_H + 10, 16, chosen ? C_ACCENT : C_INK, label);
}

void themecards_draw(int y, int chosen)
{
	int x0 = 320 - CARD_GAP / 2 - CARD_W;

	card(x0, y + CARD_TOP, &pal_light, chosen == 0, "Light mode");
	card(x0 + CARD_W + CARD_GAP, y + CARD_TOP, &pal_dark, chosen == 1,
	     "Dark mode");
}
