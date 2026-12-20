// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * spin - the model on a ledge turning to a new pick, as the List view and
 * the Shelf view draw it: away to edge-on, the new model there, and on
 * to the front. The pick's way sets the turn.
 *
 * A pick this soon after the one before is a held button: the model
 * waits edge-on until the pick has rested, so the slow work of the new
 * one (a console's shelf and its shadows, a label from the card) is done
 * once. Reduce motion Mild and Max do not spin: the callers swap at once
 * once the pick rests.
 */
#ifndef X7_SPIN_H
#define X7_SPIN_H

#define SPIN_S		0.40f	/* a whole turn, away and back, s */
#define SPIN_FAST_MS	200	/* a pick this soon after the one before:
				   a held button */
#define SPIN_REST_MS	150	/* how long after the last pick it rests */

/* spin_step()'s answer: the new pick's model is there now (the swap at
 * edge-on), and it is turning (frames at 60 fps) */
#define SPIN_SWAP	1
#define SPIN_MOVING	2

struct spin {
	int on, swapped, dir;
	float p;		/* 0..1: away until 0.5, in after it */
};

/* stop a turn: the model at rest on the front, nothing turning */
void  spin_stop(struct spin *s);
/* the pick changed: its way toward the next (+), or back to the one
 * before (-) */
void  spin_start(struct spin *s, int dir);
/* A frame's time: advances the turn, holding edge-on until the pick has
 * rested (the callers test it with SPIN_FAST_MS and SPIN_REST_MS).
 * Returns SPIN_MOVING with SPIN_SWAP at the swap; 0 when it is not
 * turning. When the turn ends on is cleared. */
int   spin_step(struct spin *s, double dt, int rested);
/* the angle about the vertical, degrees: to edge-on along the pick's
 * way, then from the other edge back to the front; 0 at rest */
float spin_angle(const struct spin *s);

#endif
