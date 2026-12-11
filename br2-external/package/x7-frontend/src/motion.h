// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * motion - the Reduce motion setting (sysconf reduce_motion: 0 Off, 1
 * Mild, 2 Max) and what it means for the frontend's animations:
 *
 *   Off   everything as designed.
 *   Mild  pages and consoles open at once: a Settings page that opens or
 *         closes, a system that opens (no console turning into its
 *         cartridges), the way back to Home. A list view's model switches
 *         to the next pick at once, no spin. The launch is the cartridge
 *         going in, quicker, with no CRT; the return is the cartridge
 *         coming out, quicker, with no CRT. The tab slides, the floating,
 *         the scrolls stay as designed; the toast fades in half the
 *         time.
 *   Max   no animation: moves are instant, nothing floats, the carousels
 *         snap, the launch and return stages are skipped, the toast does
 *         not fade.
 *
 * Every time-driven change in the frontend runs on the transition clock
 * (trans_t) or on a scroll that eases toward a target; Max is a speed so
 * high that a move is over within its first frame.
 */
#ifndef X7_MOTION_H
#define X7_MOTION_H

enum { MOTION_OFF, MOTION_MILD, MOTION_MAX };

void motion_init(void);		/* read the setting */
void motion_set(int level);	/* use this level now (the caller saves it) */
int  motion_level(void);
/* how many times faster the transitions and the easing scrolls run: 1,
 * and for Max a speed at which any of them ends in one frame */
float motion_speed(void);
/* the floating's amplitude: 1, or 0 with Max */
float motion_float(void);
/* the moves that open something (a Settings page, a system, the way back
 * to Home) play: Off only */
int  motion_opens(void);

#endif
