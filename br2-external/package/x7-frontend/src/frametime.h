// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * frametime - the developer option "Show frame time": a small readout in
 * the header's corner, on every page, of the slowest frame of the last
 * second (how long draw_frame() took, in ms). It shows when the Developer
 * options are on and dev_frametime is set.
 */
#ifndef X7_FRAMETIME_H
#define X7_FRAMETIME_H

void frametime_reload(void);	/* read the two settings */
int  frametime_on(void);
void frametime_begin(void);	/* around one draw_frame() */
void frametime_end(void);
/* once a frame: the readout takes the slowest frame once a second */
void frametime_tick(void);
/* 1 once after the readout changed: the frame redraws the readout's rows
 * (FRAMETIME_Y0..FRAMETIME_Y1 of the screen, from FRAMETIME_X0 to the
 * right edge; mirrored to the left edge right to left), not the whole
 * screen */
int  frametime_take_change(void);
#define FRAMETIME_X0	520
/* the text's rows; the page below starts at 50 */
#define FRAMETIME_Y0	36
#define FRAMETIME_Y1	50
/* the readout (the header draws it) */
void frametime_draw(void);

#endif
