// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * search - the Search / Rename page (search.c): the parts other
 * modules call - opening the page, its keys, its drawing.
 */
#ifndef X7_SEARCH_H
#define X7_SEARCH_H

/* the Rename page is up, and the typed text: draw_ui() picks the
 * hints by them */
extern int search_ren;
extern char srch_text[];

void open_search_page(int all, int sys, int home);
void open_rename(void);
void search_key(int k);
void draw_search(void);

#endif
