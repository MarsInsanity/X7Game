// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * kbd - the on-screen keyboard, shared by the Search and Rename pages:
 * the keys over the bottom of the screen, the focus that moves over
 * them, and the text that gets typed into.
 */
#ifndef X7_KBD_H
#define X7_KBD_H

#include <stddef.h>

/* the focus starts on the first key and is on the keys */
void kbd_open(void);
/* the focus on or off the keys: off draws every key plain (the focus
 * is on the results of the Search page then) */
void kbd_focus(int on);
int  kbd_focus_on(void);
/* a counter bumped by every kbd_key() the keyboard acted on (the focus
 * moved, a character was typed or deleted): a page watches it to know
 * whether it has to redraw */
int  kbd_seq(void);
/* One button press while the focus is on the keys: it moves the focus,
 * or types into text (at most limit bytes; B removes the whole last
 * code point, Y types a space; a letter is uppercase when the text is
 * empty or ends with a space, lowercase otherwise). 1 when DONE was
 * pressed (the DONE key, or START anywhere on the keys), 0 otherwise. */
int  kbd_key(int k, char *text, size_t textn, size_t limit);
/* the keys: the area x 20..620, y 312..448 */
void kbd_draw(void);

#endif