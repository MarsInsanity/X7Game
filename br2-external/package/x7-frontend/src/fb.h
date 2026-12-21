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
/*
 * Put the screen's write-combining switch back to the system setting
 * (/run/x7game.conf's fb_writecombine, which S32x7display applies at boot):
 * a launcher script's box turns it off while the script runs (TreeFrogUI's
 * framebuffer is uncached), and a box killed outright cannot put it back.
 * Called after every game, port or app and at start-up; a missing config or
 * switch (or an older kernel) does nothing. A test build's paths go through
 * path_of(), so the tree under X7FE_ROOT is used.
 */
void fb_wc_restore(void);
void fb_close(void);                   /* back to the console's mode */
void fb_release(void);                 /* hand the screen to a game: keep
					  KD_GRAPHICS, the mode and the last
					  frame, drop only the fds */
void fb_present(const uint16_t *hi, int y0, int y1);   /* rows, then flip */
void fb_snapshot(const char *name);    /* headless: hi -> $X7FE_OUT/<name>.ppm */

/*
 * Over a game that is stopped: its screen as it is (the mode, KD mode and
 * pan offset stay the emulator's), the page on it 640x480 RGB565, and the
 * hardware scaler's setting.
 */
struct fb_scale {
	int on;
	int src_w, src_h;		/* the top left of the page ... */
	int out_w, out_h, out_x, out_y;	/* ... stretched to this window */
	int sharp;
};

int  fb_overlay_open(void);		/* 0 ok; keeps the page as it was.
					   -1 also when the scaler is on in a
					   way that cannot be read back */
const uint16_t *fb_overlay_page(void);	/* those pixels */
const struct fb_scale *fb_overlay_scale(void);
void fb_overlay_show(const uint16_t *hi);	/* a whole frame, unscaled */
/* pixels: put the page back; scale: switch the scaler back on if it was */
void fb_overlay_close(int pixels, int scale);
/* for a crash handler (async-signal-safe): the scaler as it was, if the
 * overlay switched it off */
void fb_overlay_scale_back(void);
#ifdef X7_HEADLESS
void fb_overlay_snapshot(const char *name);	/* the stand-in screen */
/* the test build: fb_present() calls and page flips since the last report
 * (main.c says them once a second) */
extern int fb_presents, fb_flips;
#endif

#endif