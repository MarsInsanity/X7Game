// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * apps - the Apps tab: the programs described by
 * /usr/share/x7game/apps/<name>.app (docs/APPS.md), shown as an app drawer (a
 * title row with the sort, then a grid of tiles, four to a row), started
 * through x7-launch like a game; X on a tile opens its options (RetroArch:
 * Reset RetroArch settings).
 */
#ifndef X7_APPS_H
#define X7_APPS_H

#include <stddef.h>

/* read the .app files (at start, and after the X7DATA repair) */
void apps_init(void);
int  apps_count(void);
/* the sort (sysconf apps_sort) was changed elsewhere: the Reset */
void apps_resort(void);
/* child mode's rules or lists changed: the tab walks the visible apps
 * again (called from apps_resort(); the Security page calls it after a
 * rule change) */
void apps_vis_changed(void);
/* the tab is worth a press: at least one app the card has is visible */
int  apps_any_visible(void);
/* the app at full-list index i (0..apps_count()-1, hidden or not): its id,
 * the one string everything that names it uses (child mode's rules and the
 * tab's visibility, the Security page's rows, the launch's authorization,
 * the RetroArch reset and the Memory page's label), and its name. 0 ok,
 * -1 out of range */
int  apps_id(int i, char *dst, size_t n);
const char *apps_name(int i);

/* the tab under the header; 0 when there is no app to show (the caller
 * shows its "No apps yet") */
int  apps_draw(void);
/* a button on the tab; 1 when it was used (B is not: it goes back to
 * Games) */
int  apps_key(int k);
/* the options panel or the confirmation is up: every button is theirs */
int  apps_modal(void);
/* which of them: 0 none, 1 the options, 2 the confirmation */
int  apps_mode(void);
/* the grid's scroll moves; 1 while it still does */
int  apps_tick(double dt);

#endif
