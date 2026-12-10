// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * shelf - a model standing on a shelf, the way tools/mockups/ledgerender.py
 * draws the Storage pages: the shelf's top, a rounded front edge and a
 * front face that reaches the bottom of the screen (the panel the page's
 * text goes on), lit like the models (tools/models/render.py's key light),
 * with a soft shadow of the model on the top and a darker contact shadow
 * where it stands.
 *
 * The camera looks straight at the shelf (no yaw), so the shelf is not a
 * mesh: every pixel of the 3D frame (gfx_lo) is traced to the plane it
 * shows. The picture of the shelf with its shadows is worked out once per
 * change (shelf_build(): a new model, a new pose) and kept; a frame copies
 * it into gfx_lo, draws the model over it with r3d and doubles the rows.
 * Two pictures can be blended while the model moves between them (the
 * Storage bar's drawer), so a move costs no shadow work per frame.
 *
 * Text lying on the shelf (the Storage page's legend) is a flat canvas laid
 * on the top in perspective and drawn at 640x480, not in the 320x240 frame,
 * so it stays sharp; it is 1.4 times longer front to back than flat text,
 * so it reads at this angle (shelftext.py's overlay()).
 */
#ifndef X7_SHELF_H
#define X7_SHELF_H

#include <stdint.h>

#include "r3d.h"
#include "scene.h"

/* the shelf's own colours: light or dark, with the page around it */
struct shelf_look {
	uint8_t top[3];		/* the top as it looks in the light */
	float edge_lift;	/* the rounded edge, this far towards white */
	float face;		/* the front face: the top's colour times this */
	uint16_t page;		/* the page around the shelf */
	float legend_gap;	/* from the model to the legend, in the
				   shelf's units (0: 0.45) */
};

/* a canvas laid on the shelf: premultiplied colour and coverage, w x h
 * canvas units (1 unit = 1 screen pixel across, where the shelf is
 * measured) */
struct shelf_canvas {
	int w, h;
	uint8_t *px;		/* w * h * 4: r, g, b (premultiplied), a */
	float front_mid;	/* the middle of the nearest row, units */
};

struct shelf {
	/* where the scene is, in 3D frame pixels (gfx_lo): x0..x0+w and
	 * from row y0 to the bottom of the frame */
	int x0, y0, w;
	struct r3d_cam cam;
	float ix, iy;		/* the model's r3d_item x and y */
	/* the shelf, in model units */
	float U, ytop, zb, zf, ch, cx, zc, wid;
	float zl;		/* where the legend's far edge lies */
	float ppc;		/* screen pixels per unit across, legend scale */
	int panel_top;		/* the first screen row of the front face */
	struct shelf_look look;

	/* the pictures of the shelf, w x (240 - y0) RGB565: the current
	 * one, and the one before it while a move blends them */
	uint16_t *pic[2];
	int cur;		/* pic[cur] is the newest */
	uint8_t rowdiff[240];	/* rows where the two pictures differ */
	float win[4];		/* the newest shadows' reach: x0, x1, z0, z1
				   (x1 < x0: none) */
	/* the legend laid on the shelf, at screen resolution: rows
	 * leg_y0..leg_y1, columns leg_x0..leg_x0 + leg_w */
	uint16_t *leg_col;
	uint8_t *leg_a;
	int leg_x0, leg_w, leg_y0, leg_y1;
};

/* The scene for a model whose vertices are pts (n x 3, standing on y = 0):
 * fill is the share of the width w the model takes, pitch the camera's
 * (degrees), legend_h / legend_mid the legend canvas's height and the
 * middle of its nearest row in canvas units (0: no legend). Returns the
 * width the legend canvas must have (0 without one), -1 on a bad model. */
int  shelf_setup(struct shelf *sh, const float *pts, int n, float pitch,
		 float fill, int x0, int y0, int w, int legend_h,
		 float legend_mid, const struct shelf_look *look);
/* Work out the shadows of the meshes (as drawn: no pose, no tilt) and the
 * picture of the shelf with them, and lay the legend (NULL: none) on it.
 * The picture before becomes the one shelf_draw() can blend from. Only
 * what the shadows can reach (now or before) is worked out again; the
 * rest is the picture before. redo: the canvas rectangles (x, y, w, h)
 * where the legend changed since the last build (NULL: all of it). 0 ok,
 * -1 out of memory (nothing changed). */
int  shelf_build(struct shelf *sh, const struct x7_mesh *const *meshes,
		 int nmeshes, const struct shelf_canvas *legend,
		 const int (*redo)[4], int nredo);
/* Draw a frame of the scene into gfx_lo: the page colour on every row
 * from y0, the shelf (the newest picture, or blended from the one before
 * by 1 - mix while mix < 1), then the items over it (their r3d_item cam,
 * x and y as shelf_item() set them); the glass is flushed and the rows
 * are doubled into gfx_hi, then the legend is laid where no model covers
 * the shelf. */
void shelf_draw(struct shelf *sh, float mix, struct r3d_item *items,
		int nitems);
/* an r3d_item for a mesh of this scene */
void shelf_item(const struct shelf *sh, struct r3d_item *it,
		const struct x7_mesh *mesh);
/* everything the scene holds goes (the pictures, the legend) */
void shelf_free(struct shelf *sh);

/* A canvas w x h drawn with the frontend's own drawing (gfx_text...):
 * draw(ctx) draws it at (0, 0) as on the screen, twice (on black and on
 * white) to find its coverage. NULL px when out of memory. */
int  shelf_canvas_make(struct shelf_canvas *cv, int w, int h,
		       void (*draw)(void *ctx), void *ctx);
void shelf_canvas_free(struct shelf_canvas *cv);

/* bytes the scenes hold right now (the test build reports it) */
long shelf_bytes(void);

#endif
