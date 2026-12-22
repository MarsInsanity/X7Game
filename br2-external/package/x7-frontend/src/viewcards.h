// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * viewcards - the preview of the Customization pages that have a few
 * rows (Games View, Cartridge Colors, Colors). The rows start where every
 * page's do; the preview fills the room under them, from margin to margin
 * (the Settings pages' 20 px) down to just above the hints, and follows
 * the focused row:
 *
 *   Games View: the focused row's views as cards side by side, in the
 *     style of the Dark mode cards (themecards.c): Home or a system's Game
 *     page in miniature in each view, the chosen one outlined in the
 *     accent with a check by its name; Left and Right move the outline.
 *   Cartridge Colors: a shelf of cartridges as long as the card, in the
 *     colours the Cartridge colors setting gives them.
 *   Colors: one large card for the focused row - the accent in both
 *     themes (a page in miniature each: the L and R pills, a picked row,
 *     a switch, a slider, a button), or the R36S in its shell in 3D with
 *     the shells Left and Right give either side of it, dimmed. Swatches
 *     between the rows and the card. Left and Right slide the card's
 *     inside to the new choice.
 *
 * When the focus moves to a row with another preview, the new one slides
 * in the way the focus went. The slides run on the page clock (EASE_PAGE):
 * as the tab slides, they play with Reduce motion Mild and are over in a
 * frame with Max.
 *
 * The page stays a list page (wlist.h): the preview is drawn under the
 * rows, and the page's buttons go through viewcards_page_key(), which
 * hands the list's events for its own rows to the page's act() as nav.c
 * would.
 */
#ifndef X7_VIEWCARDS_H
#define X7_VIEWCARDS_H

#include "page.h"

#define VIEWCARDS_LIST_TOP	70	/* the rows: where every page's start
					   (nav.c's VIEW_SUB) */

/* the rows' ids: above the page's own */
enum { VIEWCARDS_ROW_SYSTEMS = 100, VIEWCARDS_ROW_GAMES,
       VIEWCARDS_ROW_ACCENT, VIEWCARDS_ROW_HANDHELD };

/* the two choice rows, "Systems view" and "Games view" */
void viewcards_rows(struct wlist *l);
/* the two Colors rows, "Accent color" and "Handheld color" */
void viewcards_color_rows(struct wlist *l);

/* the views in miniature (struct view's mock) */
void viewcards_mock_home_carousel(int x, int y, int w, int h);
void viewcards_mock_home_list(int x, int y, int w, int h);
void viewcards_mock_game_carts(int x, int y, int w, int h);
void viewcards_mock_game_list(int x, int y, int w, int h);
void viewcards_mock_home_shelf(int x, int y, int w, int h);
void viewcards_mock_game_shelf(int x, int y, int w, int h);

/* the page_def hooks of a list page that has the preview under its rows */
void viewcards_page_draw(struct page *p);
int  viewcards_page_key(struct page *p, int k);
int  viewcards_page_anim(struct page *p, double dt);
/* what the card holds goes (the R36S's pictures and model) */
void viewcards_page_leave(struct page *p);

#endif
