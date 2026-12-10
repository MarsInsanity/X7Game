// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * overlay - the volume / brightness pill: a vertical pill at the right edge
 * (44 x 180, radius 22, 16 px in from the edge, centred), the level filled
 * from the bottom, a speaker (by level, crossed out at 0 %) or a sun near
 * its foot. The same look as the emulators'; here the pill's surface
 * follows the theme.
 *
 * x7-hwmon writes /run/x7-overlay.state (seq=, kind=volume|brightness,
 * percent=) on every VOL or FN+VOL step; the pill shows when seq changes:
 * it fades in (100 ms), stays 1.5 s after the last change, fades out
 * (200 ms); Reduce motion halves the fades (Mild) or drops them (Max).
 * It is a layer (layer.h): it costs its own rows, never a whole 3D frame,
 * and nothing at all while it is not up.
 */
#ifndef X7_OVERLAY_H
#define X7_OVERLAY_H

/* once a frame, first: the pill's alpha for the whole frame; the state
 * file is looked at ten times a second (a stat; it is read only when it
 * changed) */
void overlay_tick(void);
/* after a game or an app: what the file holds then is not a step */
void overlay_resync(void);
/* the pill as it is now, over what the frame holds (any clip) */
void overlay_draw_if_up(void);
/* the file is looked at in the next frame, not up to 0.1 s later (the
 * test build, after it wrote the file) */
void overlay_poll_now(void);

/* Over the in-game menu (ingame.c), which is drawn whole each time: the
 * same steps and timing, in the emulators' dark look. open: when the menu
 * comes up (the steps made in the game are not shown again); tick: every
 * pass of its loop, before drawing: 1 when the pill looks different (the
 * menu is to be drawn), and *wait_ms lowered to when it next will (or
 * the file's next look); draw: last, over the menu; close: as it goes */
void overlay_menu_open(void);
int  overlay_menu_tick(int *wait_ms);
void overlay_menu_draw(void);
void overlay_menu_close(void);


/* as toast.h's */
int  overlay_changed(void);
int  overlay_animating(void);
int  overlay_rows(int *y0, int *y1);
int  overlay_can_repaint(void);
void overlay_repaint(void);
/* the rows it is drawn in now (0: none) */
int  overlay_shown_rows(int *y0, int *y1);


#endif
