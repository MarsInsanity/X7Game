// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * frame - drawing one frame (frame.c), and what the rest of the
 * program tells it or learns from it.
 */
#ifndef X7_FRAME_H
#define X7_FRAME_H

/* the rows the last frame presented, and a request for the next one
 * to be full: set by whatever draws on the screen outside
 * draw_frame() */
extern int prev_hy0, prev_hy1;
extern int force_next_full;
extern int full_dirty;		/* test builds: every frame full */
extern int crt_begun;		/* gfx_crt_begin() ran */
extern int ram_pending;		/* say that memory is being prepared */
extern int black_done;		/* the black frame is up: launch now */

void draw_frame(double dt);

#endif
