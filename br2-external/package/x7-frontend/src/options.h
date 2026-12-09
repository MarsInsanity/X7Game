// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * options - the options panel and the delete confirmation (options.c):
 * the parts other modules call - opening the panel, its keys, its
 * drawing.
 */
#ifndef X7_OPTIONS_H
#define X7_OPTIONS_H

void open_opts(int home);
void panel_key(int k);
void draw_options(void);
void draw_delete(void);

/* the light colour page drawn over the Game page while it is open */
int color_page_open(void);
void draw_color_page(void);

#endif
