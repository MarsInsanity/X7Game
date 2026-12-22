// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ui - the flat parts of the frame (ui.c). The badge and status values are
 * shared: the full-frame rule (frame.c) watches them, and
 * main.c sets the letter badge after an L2/R2 jump.
 */
#ifndef X7_UI_H
#define X7_UI_H

#include "hints.h"	/* draw_hints(), draw_panel_chrome() */
#include "statusbar.h"	/* the values pages read or set */
#include "toast.h"	/* set_toast() and the toast's state */

extern int minute;		/* the clock's current minute; -1 while the
				   status bar shows no time */

void status_tick(void);
void draw_header(void);		/* the tabs, the shoulder buttons, the status */
/* the X7DATA repair dialog's keys: 1 repair, 2 not now, 0 neither */
int repair_key(int k);
void draw_ui(int textvis);

#endif
