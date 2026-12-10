// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hints - the button hints at the bottom right of every page and the
 * chrome of a panel. Shared by the frontend and x7ui (libx7ui.a), so a
 * dialog of an app looks like one of the console's. ui.h declares the
 * same two for the frontend's pages, which have always found them there.
 */
#ifndef X7_HINTS_H
#define X7_HINTS_H

/* the hint groups at the bottom right: n buttons (a letter in a circle,
 * a word in a pill, or one of the D-pad's) with their labels (English
 * keys, N_(): translated here). A line wider than the screen loses groups
 * from the left; the last one, the main action, stays. The D-pad's:
 *   HINT_DPAD_LR  the cross in a circle (Left and Right change a value)
 *   HINT_DPAD_H   "◄►" in a 34 x 20 pill (Left and Right: another view)
 *   HINT_DPAD_V   "▲▼" in a 34 x 20 pill (Up and Down: move in a list)
 * drawn as shapes, in the theme's hint-button grey and ink */
#ifndef HINT_DPAD_LR
#define HINT_DPAD_LR	"\001"
#endif
#ifndef HINT_DPAD_H
#define HINT_DPAD_H	"\002"
#endif
#ifndef HINT_DPAD_V
#define HINT_DPAD_V	"\003"
#endif
void draw_hints(const char *const *letters, const char *const *labels,
		int n);

/* a panel: a round rect (radius 10) in the border colour with the panel
 * colour inside, inset 2 px (radius 8) */
void draw_panel_chrome(int x, int y, int w, int h);

#endif
