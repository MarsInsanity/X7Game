// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * viewcards - the preview card at the top of the Customization page, in
 * the style of the Dark mode cards (themecards.c): one small 4:3 screen
 * that follows the focused row. On "Systems view" it shows Home in the
 * chosen view, on "Games view" a system's Game page; Left and Right there
 * change the view and the card slides to it, with dots under it for the
 * views there are. On the other rows it shows a little shelf of
 * cartridges in the colours the Cartridge colors setting gives them.
 *
 * The page stays a list page (wlist.h): the card is drawn above the rows,
 * and the page's buttons go through viewcards_page_key(), which hands the
 * list's events for its own rows to the page's act() as nav.c would.
 */
#ifndef X7_VIEWCARDS_H
#define X7_VIEWCARDS_H

#include "nav.h"

#define VIEWCARDS_LIST_TOP	222	/* the rows start under the card */

/* the rows' ids: above the page's own */
enum { VIEWCARDS_ROW_SYSTEMS = 100, VIEWCARDS_ROW_GAMES };

/* the two choice rows, "Systems view" and "Games view" */
void viewcards_rows(struct wlist *l);

/* the views in miniature (struct view's mock) */
void viewcards_mock_home_carousel(int x, int y, int w, int h);
void viewcards_mock_home_list(int x, int y, int w, int h);
void viewcards_mock_game_carts(int x, int y, int w, int h);
void viewcards_mock_game_list(int x, int y, int w, int h);

/* the page_def hooks of a list page that has the card on top */
void viewcards_page_draw(struct page *p);
int  viewcards_page_key(struct page *p, int k);
int  viewcards_page_anim(struct page *p, double dt);

#endif
