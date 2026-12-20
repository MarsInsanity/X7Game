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
extern int rom_cache_pending;	/* say that the first start of a big Neo
				   Geo game takes about this many seconds */
extern int black_done;		/* the black frame is up: launch now */
#ifdef X7_HEADLESS
extern int frame_redraws;	/* frames that redrew any row, counted for the
				   once-a-second report (a static page must
				   not redraw without a change) */
extern int frame_fulls;		/* of them, the ones that redrew every row */
#endif

void draw_frame(double dt);
/* The remote control's corner dot (frame.c reads /run/x7-remote.state):
 * the header draws it next to the frame time's readout. */
void remote_dot_draw(void);
/* The Games page in state gstate (ST_HOME or ST_GAME) drawn whole into
 * gfx_hi, header included, for a slide: never with the toast or the letter
 * badge. The arriving page is drawn at rest (leaving = 0, nothing
 * floating); the leaving page as it is on screen (leaving = 1, the
 * floating kept). The state itself is not changed. */
void frame_render_games(int gstate, int leaving);

#endif
