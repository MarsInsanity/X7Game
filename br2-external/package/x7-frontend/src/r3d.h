// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * r3d - the 320x240 software rasteriser (lo/zb in gfx.c) and the camera,
 * ported from tools/models/render.py: flat shading, back faces culled,
 * z-buffer, perspective-correct depth and picture.
 */
#ifndef X7_R3D_H
#define X7_R3D_H

#include <stdint.h>

#include "scene.h"

struct r3d_cam {			/* tools/models/render.py Camera */
	float cyw, syw, cp, sp;		/* cos/sin yaw, pitch */
	float c[3], dist, f;		/* centre, distance, focal (fov 30 deg) */
	float s, pcx, pcy;		/* fit scale, projected bbox centre */
};

/* Fit like render.py Camera(yaw, pitch, scenes, w=box_w, h=box_h) but with
 * fit 1.0 instead of 0.86. pts = n points (x,y,z). */
void r3d_fit(struct r3d_cam *cam, float yaw, float pitch,
	     const float *pts, int n, float box_w, float box_h);

struct r3d_item {
	const struct x7_mesh *mesh;
	const struct r3d_cam *cam;
	float x, y;			/* projected bbox centre lands here, lo px */
	float scale;			/* multiplies cam->s */
	float tilt[3];			/* deg about X, Y, Z, about the mesh bbox
					   centre (floating) */
	const struct x7_pose *pose;	/* media pose in console space, or NULL */
	const struct x7_part *parts;	/* console parts, or NULL */
	const float *open;
	int nparts;
	const uint16_t *tex; int tw, th;	/* label picture (RGB565), or NULL */
	uint16_t tint, tint_ref;	/* recolour the shell: tint 0 = none */
	int bbox[4];			/* out: x0, y0, x1, y1 drawn, for dirty rows */
};

/*
 * Drawing a frame with glass and glow (the settings models):
 *
 *   for each dirty row: clear lo to the page's BACKGROUND colour (not white)
 *                       and zb to 0
 *   for each item:      r3d_draw(item, dy0, dy1);   // solids; queues glass
 *   r3d_flush_glass();                              // then ALL the glass
 *
 * r3d_draw() draws the item's solid triangles (glow ones unshaded, with
 * z-write, like any solid) and QUEUES its glass triangles (flag
 * X7_TRI_GLASS, opacity N in bits 4-6) after transforming, culling nothing
 * and shading them. Only bits 0-6 of x7_tri.flags mean anything to r3d; bit
 * 7 (the settings loader's pack-time TINT mark) is ignored, and so are the
 * glass/glow bits of an image triangle's picture (an image triangle with
 * GLASS is drawn as flat glass in its colour). r3d_flush_glass()
 * sorts everything queued this frame far to near and blends it over what
 * lo holds, so glass of one item shows the solids of every item behind it.
 * A caller that never draws glass need not call r3d_flush_glass() (it is
 * harmless: an empty queue), and r3d_draw() of a mesh with no glass and
 * no shell override renders the same pixels as before. The queue is
 * emptied by r3d_flush_glass() and r3d_release(); a frame whose glass
 * is never flushed would leave it queued into the next one, so every
 * frame that calls r3d_draw() must end with r3d_flush_glass().
 *
 * What glass needs from the caller (no change to r3d for any of this):
 *  - Glass blends over the pixel that is in lo at that moment. The dirty
 *    rows are cleared before the items are drawn, so the clear colour is
 *    what shows through: it must be the page's backdrop colour, and
 *    anything the UI draws into hi after gfx_double_rows() is NOT seen
 *    through the glass.
 *  - Every row a glass triangle covers must be cleared and redrawn that
 *    frame (glass accumulates on what is already in lo: redrawing it over
 *    itself would darken/tint the picture frame after frame). r3d_bbox()
 *    covers glass too (it is the mesh box), so the usual dirty-row union
 *    of this frame's and last frame's item bboxes is enough, as long as the
 *    whole union is cleared, not just the rows of the item that has glass.
 *  - r3d_draw() is clipped to the scissor rows [sy0, sy1); the queued glass
 *    keeps the scissor of the call that queued it.
 */
void r3d_draw(struct r3d_item *it, int sy0, int sy1);	/* scissor rows */
void r3d_flush_glass(void);		/* draw and empty the glass queue */
int  r3d_glass_pending(void);		/* glass triangles queued right now */
void r3d_bbox(struct r3d_item *it);			/* only it->bbox */

/* The default label picture (128x64 RGB565), generated once.
 * It is malloc'd; r3d_release() gives it back before a game is launched
 * (it is built again the next time it is needed). */
const uint16_t *r3d_default_label(int *w, int *h);
void r3d_release(void);

#endif