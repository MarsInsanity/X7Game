// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * appspage - Settings > Apps (docs/APPS.md): the list of the built-in and
 * card apps, and the page of one app (Open, Force stop, Permissions,
 * Storage & cache, Uninstall, the link to child mode's app list).
 *
 * The rows are the wlist's, with two exceptions: the list's row draws
 * itself (a 32 px icon on a tinted square, the name and the "Version ·
 * Author" line, a size at the end) through wlist.h's per-row draw hook,
 * and the app page's header is a wl_hero() the page draws. The sizes are
 * a placeholder here; phase D computes them with appsize_step().
 */
#ifndef X7_APPSPAGE_H
#define X7_APPSPAGE_H

#include "page.h"

/* setpages.c's Apps entry opens the list; A on a row opens the app page */
extern const struct page_def pd_apps;
extern const struct page_def pd_app;

/* the app with this id among the current apps, selected for the app page
 * the way the list's A selects it (no nav_push()): returns its display
 * name for the breadcrumb, NULL when no app has that id */
const char *appspage_select(const char *id);

#endif
