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
#include <stdint.h>

/* the built-in .app files and /share/apps/<id>/app.conf, together; the
 * Security page's app rows must fit the wlist's row ids as well */
#define APPS_MAX 64

/* struct app's flags, read through apps_flags() */
#define APPF_ROOT_ASK	1u	/* the manifest asks Root=ask */
#define APPF_TOO_NEW	2u	/* MinVersion is newer than this X7 Game */
#define APPF_BADICON	4u	/* no readable icon: draw the first letter */
#define APPF_COLOUR	8u	/* the icon is a full-colour .x7c */

/* read the .app files (at start, on a tab entry, and after a language
 * change: a card app's Name.<lang> follows it) */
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
/* what the Settings pages need without reaching into apps[]: a card app's
 * index is only good until the next scan or sort */
int  apps_user(int i);
unsigned apps_flags(int i);
const char *apps_ver(int i);
const char *apps_author(int i);
/* an app's icon in a size x size box, 0 when there is none (then draw the
 * first letter); x and y are the caller's, already mirrored, position */
int  apps_icon_draw(int i, int x, int y, int size, uint16_t c);
/* one key of a card app's app.conf, by id or by a full (absolute) path;
 * modelled on batpage.c's manifest_name(); 0 when it is not there */
int  ua_conf_get(const char *id_or_path, const char *key, char *dst, size_t n);

/* the tab under the header; 0 when there is no app to show (the caller
 * shows its "No apps yet") */
int  apps_draw(void);
/* a button on the tab; 1 when it was used (B is not: it goes back to
 * Games) */
int  apps_key(int k);
/* the options panel or the confirmation is up: every button is theirs */
int  apps_modal(void);
void apps_panel_close(void);	/* the options panel goes (child mode) */
/* which of them: 0 none, 1 the options, 2 the confirmation */
int  apps_mode(void);
/* the grid's scroll moves; 1 while it still does */
int  apps_tick(double dt);

#endif
