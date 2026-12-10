// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * themecards - the two preview cards of the Dark mode setting: two small
 * 4:3 screens side by side (the console's own landscape shape), each a
 * tiny mock of the frontend in one theme's own colours, the chosen one
 * outlined in the accent colour with a tick, and "Light mode" / "Dark
 * mode" under them.
 */
#ifndef X7_THEMECARDS_H
#define X7_THEMECARDS_H

#define THEMECARDS_H	232	/* the height of the row */

/* draw the cards of a row whose top is y; chosen is 0 (light) or 1
 * (dark); in the focused row the chosen card is lifted (lift.h). The
 * row's own background is the caller's. */
void themecards_draw(int y, int chosen, int focused);

#endif
