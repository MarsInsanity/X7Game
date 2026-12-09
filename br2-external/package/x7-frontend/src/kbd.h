// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * kbd - the on-screen keyboard, shared by the Search and Rename pages:
 * the keys over the bottom of the screen, the focus that moves over
 * them, the Shift state and the text that gets typed into.
 */
#ifndef X7_KBD_H
#define X7_KBD_H

#include <stddef.h>

/* the focus starts on the first key and is on the keys; Shift is off.
 * auto_caps says the page wants names in capitals (Rename): Shift then
 * turns itself on, for one letter, whenever text is empty or ends with
 * a space; text is what the keyboard starts with */
void kbd_open(int auto_caps, const char *text);
/* the focus on or off the keys: off draws every key plain (the focus
 * is on the results of the Search page then) */
void kbd_focus(int on);
int  kbd_focus_on(void);
/* a counter bumped by every kbd_key() the keyboard acted on (the focus
 * moved, Shift changed, a character was typed or deleted): a page
 * watches it to know whether it has to redraw */
int  kbd_seq(void);
/* One button press while the focus is on the keys: it moves the focus,
 * or types into text (at most limit bytes). A presses the focused key,
 * B removes the whole last code point, Y types a space, X is the Shift
 * key. 1 when DONE was pressed (the Done key, or START anywhere on the
 * keys), 0 otherwise. */
int  kbd_key(int k, char *text, size_t textn, size_t limit);
/* the keys: a panel over x 20..620, y 298..442 */
void kbd_draw(void);

#endif
