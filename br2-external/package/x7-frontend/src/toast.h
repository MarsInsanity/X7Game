// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * toast - the short message at the bottom of the screen, the way Android 5
 * to 11 shows one: a box with rounded corners (14 px), the text in it with
 * room around it, centred above the hint bar, at most two lines. It
 * fades in, stays, and fades out within its 4 s; a new message while one
 * is up takes its place at once, without fading.
 *
 * The fade is drawn over whatever is under the box: the box and its text
 * are drawn, then laid over the pixels that were there. frame.c redraws
 * only the box's rows while it fades (toast_changed(), toast_rows()), and
 * on the Apps and Settings pages, which are drawn whole or not at all, it
 * puts the box back over the kept pixels instead (toast_repaint()).
 */
#ifndef X7_TOAST_H
#define X7_TOAST_H

#include <stdint.h>

extern char toast[160];		/* the message, "" when none (it is
				   cleared once it has gone) */
extern long long toast_until;	/* when it is gone (now_ms() time) */

void set_toast(const char *msg);
/* the toast goes at once (the language changed under its text; the
 * frame drawn next is a whole one) */
void toast_drop(void);
/* once a frame, first: the toast's alpha for the whole frame */
void toast_tick(void);
/* the toast as it is now (any clip; frame.c and the slides call it) */
void draw_toast_if_up(void);

/* the toast looks different from the last time it was drawn: it faded a
 * step, came, went or got a new message */
int  toast_changed(void);
/* it fades (in or out) or changed: frames at the higher rate */
int  toast_animating(void);
/* the screen rows that change: where it was drawn and where it is now;
 * 0 when there are none */
int  toast_rows(int *y0, int *y1);
/* On a page that is not redrawn (Apps, Settings): toast_can_repaint() is 1
 * when the pixels under the toast were kept whole, then toast_repaint()
 * puts them back where it was and draws it as it is now, with the clip at
 * the whole screen; 0 means the page has to be drawn again. */
int  toast_can_repaint(void);
void toast_repaint(void);
/* the rows it is drawn in now (0: none) */
int  toast_shown_rows(int *y0, int *y1);


/* the in-game menu's own toasts, the same look: how much of it shows at
 * now (0..32) for a toast that came at from and goes at until, and the
 * toast drawn at that alpha over what the frame holds */
int  toast_alpha_at(long long from, long long until);
void toast_draw_at(const char *msg, int alpha, uint16_t bg, uint16_t ink);
/* the fade-in time (Reduce motion makes it shorter, or none) */
int  toast_fade_in_ms(void);

#endif
