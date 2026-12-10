// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * standby - the frontend's side of x7-hwmon's standby. While
 * /run/x7-display.state says standby=1 the screen is dark and the buttons
 * are x7-hwmon's: the frontend draws nothing, sends nothing (no active=1,
 * see display_active()) and sleeps in poll() until the state file says
 * standby=0. The first frame after that is a whole one.
 */
#ifndef X7_STANDBY_H
#define X7_STANDBY_H

/* Once per pass of the main loop, before anything is drawn:
 *   0  no standby: carry on;
 *   1  standby still on: skip this pass (the test build never blocks, so
 *      its script goes on; on the console only when a signal broke the
 *      wait);
 *   2  standby just ended: carry on, and start the frame clock afresh
 *      (the next frame is drawn whole).
 * On the console it blocks (inotify on /run, poll()) for as long as the
 * standby lasts. Cheap otherwise: a stat at most every 100 ms. */
int standby_hold(void);

#endif
