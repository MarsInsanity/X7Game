// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * motion - the Reduce motion setting (sysconf reduce_motion: 0 Off, 1
 * Mild, 2 Max) and what it means for the frontend's animations:
 *
 *   Off   everything as designed.
 *   Mild  every animation runs at half its length and the floating at half
 *         its amplitude.
 *   Max   no animation: moves are instant, nothing floats, the carousels
 *         snap, the launch and return stages are skipped.
 *
 * Every time-driven change in the frontend runs on the transition clock
 * (trans_t) or on a scroll that eases toward a target, so one number, the
 * speed, makes all of them shorter; Max is a speed so high that a move is
 * over within its first frame.
 */
#ifndef X7_MOTION_H
#define X7_MOTION_H

enum { MOTION_OFF, MOTION_MILD, MOTION_MAX };

void motion_init(void);		/* read the setting */
void motion_set(int level);	/* use this level now (the caller saves it) */
int  motion_level(void);
/* how many times faster the transitions and the easing scrolls run: 1, 2,
 * and for Max a speed at which any of them ends in one frame */
float motion_speed(void);
/* the floating's amplitude: 1, 0.5, 0 */
float motion_float(void);

#endif
