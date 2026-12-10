// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * lift - Material's elevation for the focused tile, card or key (Android
 * 5 to 11): it rises 2 px over a soft shadow, over 150 ms (FastOutSlowIn)
 * when the focus comes to it; Reduce motion Mild halves the time, Max
 * shows it risen at once. Scaling a 64 px tile at this resolution would
 * blur its icon and text, so it rises, it does not grow.
 *
 * Only one thing is lifted at a time. Whatever draws a focused thing that
 * can be lifted asks how far it has risen (lift_amount() with a key naming
 * it); a page whose focus is on something else says so (LIFT_NONE), so
 * that the focus coming back rises again.
 */
#ifndef X7_LIFT_H
#define X7_LIFT_H

#define LIFT_PX		2	/* how far it rises */
#define LIFT_NONE	(-1)	/* the focus is on something not lifted */

/* the keys of the things that rise */
#define LIFT_CARD(i)	(1000 + (i))	/* a theme card */
#define LIFT_KEY(i)	(2000 + (i))	/* a keyboard key */
#define LIFT_APP(h)	(0x100000 + (int)((h) & 0xFFFFF))	/* an
						   Apps tile, by its app */

/* how far (0..1) the thing called key has risen; a new key starts from 0
 * (risen at once on a screen that has just come) */
float lift_amount(int key);
/* it is rising: frames at the higher rate */
int   lift_animating(void);
/* the px it is drawn higher at amount a */
int   lift_dy(float a);
/* once a frame: 1 while it rises (the page is drawn again). Nothing that
 * rises was drawn in the last frame (the page went): it ends risen */
int   lift_tick(double dt);

/* the shadow under the box x, y, w, h (corner radius r) at amount 0..1;
 * drawn before the box, which is drawn lift_dy() higher */
void  lift_shadow(int x, int y, int w, int h, int r, float amount);

#endif
