// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * search - the Search / Rename page (search.c): the parts other
 * modules call - opening the page, its keys, its drawing.
 */
#ifndef X7_SEARCH_H
#define X7_SEARCH_H

/* the hint groups for the keyboard focus (letters, labels; how many
 * fit), 0 when the results have the focus: draw_ui() draws them */
int search_hints(const char *const **letters, const char *const **labels);

/* clear the Search page's working set without leaving it (share_back()
 * dropped the lists it points into; the page then goes to Home) */
void search_forget(void);

void open_search_page(int all, int sys, int home);
void open_rename(void);
void search_key(int k);
void draw_search(void);

#endif
