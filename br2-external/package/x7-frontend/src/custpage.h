// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * custpage - the Customization settings page: a row per category, each
 * opening a page of its own (Settings > Customization > <category>):
 *  - Games View: the Systems and Games views, with the preview card
 *    (viewcards.c) showing the views in miniature;
 *  - Cartridge Colors: where the cartridges' automatic colours are on (all
 *    systems, the systems picked one by one, or none), the list of systems
 *    for the one-by-one choice and the reset of the colours picked for
 *    single games, with the card's shelf of cartridges in those colours;
 *  - Hide Games: the switches that hide what the scraper says is no game
 *    (gmeta.h);
 *  - Colors: the accent colour of the whole UI (theme.h) and the colour of
 *    the R36S's shell (handheld.h), each with its card.
 * A category is a line of cats[] in custpage.c.
 */
#ifndef X7_CUSTPAGE_H
#define X7_CUSTPAGE_H

#include "page.h"

extern const struct page_def pd_custom;

/* what hides games changed (a Hide switch, a settings reset, child
 * mode's rules or lists): the game lists and counts are made again and
 * the Games tab finds its place in them */
void custpage_hidden_changed(void);

#endif
