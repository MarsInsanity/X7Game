// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * statusbar - the status bar's values that pages read or set. ui.c, which
 * draws the bar, defines them.
 */
#ifndef X7_STATUSBAR_H
#define X7_STATUSBAR_H

extern char letter_badge;	/* 0 when off */
extern long long badge_until;
extern int cap_pct;		/* the battery percent, -1 unreadable */

/* the time is in the status bar (sysconf clock_show, off by default) */
int ui_clock_shown(void);

#endif
