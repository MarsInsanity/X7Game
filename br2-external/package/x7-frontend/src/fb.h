// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * fb - the screen: /dev/fb0 (RGB565, page flipping like the x7fb driver in
 * the retroarch package) or, in a headless build (X7_HEADLESS), two pages
 * in RAM and snapshots to PPM files.
 */
#ifndef X7_FB_H
#define X7_FB_H

#include <stdint.h>

int  fb_open(void);                    /* 0 ok, -1: no usable screen */
void fb_close(void);                   /* back to the console's mode */
void fb_release(void);                 /* hand the screen to a game: keep
					  KD_GRAPHICS, the mode and the last
					  frame, drop only the fds */
void fb_present(const uint16_t *hi, int y0, int y1);   /* rows, then flip */
void fb_snapshot(const char *name);    /* headless: hi -> $X7FE_OUT/<name>.ppm */

#endif