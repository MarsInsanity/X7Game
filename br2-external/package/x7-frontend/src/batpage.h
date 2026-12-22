// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * batpage - Settings > Battery: the battery in 3D with its charge, and
 * under a tab bar three views: the charge over the last 24 hours (Graph),
 * the estimated use per app (Apps) and the battery's options (Options).
 * The numbers come from x7-hwmon (batlog.h, display.h).
 */
#ifndef X7_BATPAGE_H
#define X7_BATPAGE_H

#include "page.h"

/* the frontend's own setting, in x7-settings.cfg: the header shows the
 * battery's percent (default on) */
#define SC_BATTERY_PCT	"battery_pct"

extern const struct page_def pd_batpage;

/* the low-battery warning (x7-hwmon's warn_seq): a toast in the menus.
 * Once a second from status_tick(). */
void batpage_warn_tick(void);

/* the battery floats (a bob, as on Home) and its fill grows as the page
 * opens: once a frame from draw_frame(), 1 when it reached another pixel
 * or another percent this frame while the page is up, with
 * the screen rows of its box (y0..y1); batpage_float_repaint() then
 * paints that box alone over the kept page, to be presented */
int  batpage_float_take(int *y0, int *y1);
void batpage_float_repaint(void);

/* give back what the page holds (the battery's picture and model): before
 * a game, and when the page goes */
void batpage_release(void);

#endif
