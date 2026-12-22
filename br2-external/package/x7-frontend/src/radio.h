// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * radio - the page a choice row opens: the options as a list, the chosen
 * one ticked. A chooses and goes back; B goes back without choosing.
 */
#ifndef X7_RADIO_H
#define X7_RADIO_H

#include "page.h"

/* Open the list (title: its breadcrumb word) with option cur ticked and
 * focused. done(i, ctx) is called with the option A chose. The strings
 * must stay valid while the page is up. 0 ok, -1 no page could open. */
int radio_open(const char *title, const char *const *opts, int nopts,
	       int cur, void (*done)(int idx, void *ctx), void *ctx);

#endif
