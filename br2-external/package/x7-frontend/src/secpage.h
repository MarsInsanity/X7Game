// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * secpage - Settings > Security (docs/SECURITY.md 4.2 and 4.3): the device
 * lock and its PIN, child mode with its rule and its three lists (systems,
 * apps, and the review list of what a child can use), the play time
 * allowance and the line that says how a forgotten PIN is recovered.
 *
 * The pages under it, each one deeper:
 *  - Systems, Apps: a switch per system or app the card has, on meaning
 *    "usable in child mode" in either rule;
 *  - Games, the review list: the apps child mode leaves visible, the
 *    systems it shows and hides, and the entries the lists still hold for
 *    what the card no longer has (greyed, X removes them);
 *  - a system's games: every game of its folder with its own switch, as a
 *    list of its own (a folder can hold thousands of games, more than a
 *    settings list has rows);
 *  - the confirmation before X removes anything.
 *
 * Nothing is stored here: security.c keeps the PIN, the rule and the
 * lists, and every row is built again from what it answers.
 */
#ifndef X7_SECPAGE_H
#define X7_SECPAGE_H

#include "page.h"

/* the page setpages.c's Security entry opens */
extern const struct page_def pd_security;
/* its Apps list, opened by the Settings > Apps page's child-mode link */
extern const struct page_def pd_sec_apps;
/* 1 when p is the Security page or one of its own pages: its rows name
 * what the card holds, so a card read again closes it back to Settings */
int secpage_on_page(const struct page *p);

#endif
