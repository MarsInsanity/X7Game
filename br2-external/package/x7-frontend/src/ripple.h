// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ripple - Material's press feedback (Android 5 to 11): on A, a circle of
 * ink at low opacity (12 % on the light theme, 16 % on the dark one)
 * grows from the middle of the pressed row, key or button (FastOutSlowIn,
 * 250 ms), clipped to its shape, then fades (FastOutLinearIn, 150 ms).
 * Reduce motion: Mild halves both, Max has none (the highlight alone).
 *
 * On A, the code that owns the focused thing presses it with its box as
 * it is on the screen (ripple_press()). The action never waits: when
 * the screen it was on goes (a page or a panel opens, a dialog closes) the
 * ripple goes with it. A page that slides away carries it in its picture
 * (ripple_pressed()).
 *
 * It is a layer (layer.h) drawn over the page, under the toast and the
 * pill: a frame redraws only its rows, and on the Apps and Settings pages
 * (drawn whole or not at all) it is laid again over the pixels kept
 * under it.
 */
#ifndef X7_RIPPLE_H
#define X7_RIPPLE_H

#include <stdint.h>

/* A on the box x, y, w, h (corner radius r) of the focused thing, as it
 * is on the screen now: ink is the ripple's colour (C_INK; the light ink
 * on a filled key), cy0..cy1 the screen rows it may show in (a list's
 * area) */
void ripple_press(int x, int y, int w, int h, int r, uint16_t ink, int cy0,
		  int cy1);
/* the pressed thing is now at x, y, w, h (its page was filled again): if
 * it moved, the ripple ends rather than show where it is not */
void ripple_follow(int x, int y, int w, int h);
void ripple_cancel(void);
/* once a frame, first: this frame's size and alpha; a screen that went
 * stops it */
void ripple_tick(void);
/* drawn over the page (frame.c), with the clip of the frame */
void ripple_draw(void);
/* into the outgoing picture of a move, the press as it shows at its
 * fullest; then it ends (its page is gone) */
void ripple_pressed(void);

/* as toast.h's */
int  ripple_changed(void);
int  ripple_animating(void);
int  ripple_rows(int *y0, int *y1);
int  ripple_can_repaint(void);
void ripple_repaint(void);

/* what is on the screen: the page, its depth, the panel or dialog that is
 * up (a number that changes with them). A ripple belongs to one of these,
 * and a lift starts risen on a screen that has just come */
long screen_id(void);

/* the shape alone, for the in-game menu (drawn whole each time): grow
 * 0..1 of its radius, a256 its alpha out of 256 */
void ripple_paint(int x, int y, int w, int h, int r, float grow, int a256,
		  uint16_t ink, int cy0, int cy1);
/* the ripple at t ms from the press: grow 0..1 and alpha of 256; 0 once
 * it is over (and always with Reduce motion Max) */
int  ripple_at(long long t, float *grow, int *a256);
/* the timeline in ms for the current Reduce motion: grow, fade */
void ripple_times(int *grow, int *fade);

#endif
