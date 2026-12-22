// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ui - the flat parts of the frame (ui.c). The badge and status values are
 * shared: the full-frame rule (frame.c) watches them, and
 * main.c sets the letter badge after an L2/R2 jump.
 */
#ifndef X7_UI_H
#define X7_UI_H

#include "hints.h"	/* draw_hints(), draw_panel_chrome() */
#include "toast.h"	/* set_toast() and the toast's state */

extern char letter_badge;	/* 0 when off */
extern long long badge_until;
extern int cap_pct;		/* the battery percent, -1 unreadable */
extern int minute;		/* the clock's current minute; -1 while the
				   status bar shows no time */

/* the time is in the status bar (sysconf clock_show, off by default) */
int ui_clock_shown(void);
void status_tick(void);
void draw_header(void);		/* the tabs, the shoulder buttons, the status */
/* the X7DATA repair dialog's keys: 1 repair, 2 not now, 0 neither */
int repair_key(int k);
void draw_ui(int textvis);

#endif
