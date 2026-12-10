// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ease - Material Design's motion curves (Android 5 to 11), as tables made
 * once at start: no curve is solved while a frame is drawn.
 *
 *   FastOutSlowIn   cubic-bezier(0.4, 0, 0.2, 1)  a move on the screen
 *   LinearOutSlowIn cubic-bezier(0, 0, 0.2, 1)    something coming in
 *   FastOutLinearIn cubic-bezier(0.4, 0, 1, 1)    something going out
 *
 * A glide moves a value to a target along FastOutSlowIn in a set time,
 * starting again from where it is when the target changes (a scroll).
 */
#ifndef X7_EASE_H
#define X7_EASE_H

enum { EASE_FOSI, EASE_LOSI, EASE_FOLI, EASE_COUNT };

/* the tables, once at start-up (main()), before any frame */
void ease_init(void);
/* the curve at t (clamped to 0..1) */
float ease(int curve, float t);
#define ease_fosi(t)	ease(EASE_FOSI, (t))
#define ease_losi(t)	ease(EASE_LOSI, (t))
#define ease_foli(t)	ease(EASE_FOLI, (t))

/* durations, s */
#define EASE_PAGE	0.25f	/* a tab slide, a page opening or closing */
#define EASE_SCROLL	0.25f	/* a list, a grid, a carousel */
#define EASE_SMALL	0.15f	/* a small thing: the focus lift */

struct glide {
	float from, to, t;	/* where it started, where it heads, 0..1 */
	int live;		/* from, to and t mean something (a zeroed
				   glide has not started) */
};

/* Move *pos toward target along FastOutSlowIn in dur s (dt: the frame's
 * time; a huge dt lands at once, as Reduce motion Max wants). A new
 * target starts a new glide from where *pos is, at the speed it moves
 * with already. 1 while it moves. */
int glide_step(struct glide *g, float *pos, float target, double dt,
	       float dur);

#endif
