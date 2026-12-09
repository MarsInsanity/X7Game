// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ui - the flat parts of the frame (ui.c). The toast, badge and status
 * values are shared: the full-frame rule (frame.c) watches them, and
 * main.c sets the letter badge after an L2/R2 jump.
 */
#ifndef X7_UI_H
#define X7_UI_H

extern char toast[160];
extern long long toast_until;
extern char letter_badge;	/* 0 when off */
extern long long badge_until;
extern int cap_pct;		/* the battery percent, -1 unreadable */
extern int minute;		/* the clock's current minute */

void set_toast(const char *msg);
void draw_toast_if_up(void);
void status_tick(void);
void draw_header(void);		/* the tabs, the shoulder buttons, the status */
void draw_panel_chrome(int x, int y, int w, int h);
/* the hint groups at the bottom right: n buttons (a letter in a circle,
 * a word in a pill) with their labels */
void draw_hints(const char *const *letters, const char *const *labels,
		int n);
void draw_ui(int textvis);

#endif
