// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * layer - something drawn over the page that fades: the toast, the
 * volume/brightness pill. A layer remembers where it was drawn, at what
 * alpha and for which content, and the pixels that were under it, so that:
 *
 *  - it can be blended (alpha 0..32) over what the frame holds;
 *  - frame.c can tell when it looks different (layer_changed()) and redraw
 *    only its rows (layer_rows()), never the whole 3D frame;
 *  - on a page that is drawn whole or not at all (Apps, Settings, Game
 *    info) the pixels under it go back (layer_restore()) and it is drawn
 *    again, without the page.
 */
#ifndef X7_LAYER_H
#define X7_LAYER_H

#include <stdint.h>

struct layer {
	uint16_t *under;	/* cap_w x cap_h pixels, row by row */
	int cap_w, cap_h;
	int on, x, y, w, h;	/* drawn (alpha > 0) at this box */
	int alpha, seq;		/* drawn at this alpha, of this content */
	int under_ok;		/* under holds the whole box's pixels */
};

#define LAYER_INIT(buf, w, h)	{ (buf), (w), (h), 0, 0, 0, 0, 0, 0, -1, 0 }

/* Draw the box (x, y, w, h; at most cap_w x cap_h) at alpha a (0: nothing,
 * 32: opaque) over what the frame holds, inside the clip: the pixels
 * under it are kept, draw(ctx) draws it opaque, then it is laid over the
 * kept pixels. seq names the content (a new message, a new level). */
void layer_draw(struct layer *l, int x, int y, int w, int h, int a, int seq,
		void (*draw)(const void *ctx), const void *ctx);
/* it would look different drawn at a with seq */
int  layer_changed(const struct layer *l, int a, int seq);
/* the rows that change: where it was drawn, and (a > 0) the box y..y+h it
 * goes to; 0 when there are none */
int  layer_rows(const struct layer *l, int a, int y, int h, int *y0,
		int *y1);
/* the pixels under what is drawn were kept whole (or nothing is drawn) */
int  layer_can_repaint(const struct layer *l);
/* put them back (the clip becomes the whole screen) */
void layer_restore(struct layer *l);


#endif
