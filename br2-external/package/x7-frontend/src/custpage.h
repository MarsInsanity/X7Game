// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * custpage - the Customization settings page: where the cartridges' automatic
 * colours are on (all systems, the systems picked one by one, or none), the
 * list of systems for the one-by-one choice, the reset of the colours
 * picked for single games, and the switches that hide what the scraper
 * says is no game (gmeta.h).
 */
#ifndef X7_CUSTPAGE_H
#define X7_CUSTPAGE_H

#include "nav.h"

extern const struct page_def pd_custom;

/* what hides games changed (a Hide switch, a settings reset, child
 * mode's rules or lists): the game lists and counts are made again and
 * the Games tab finds its place in them */
void custpage_hidden_changed(void);

#endif
