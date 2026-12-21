// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * shelf - a model standing on a shelf, the way tools/mockups/ledgerender.py
 * draws the Storage pages: the shelf's top, a rounded front edge and a
 * front face that reaches the bottom of the screen (the panel the page's
 * text goes on), lit like the models (tools/models/render.py's key light),
 * with a soft shadow of the model on the top and a darker contact shadow
 * where it stands.
 *
 * The shelf is not a mesh: every pixel of the 3D frame (gfx_lo) is traced
 * to the plane it shows. A ledge runs across its column and the camera
 * looks straight at it; a ledge with an end (shelf_look_end(), the lists
 * and Storage > Games) is built into the right wall: it starts a little in
 * from the column's left edge, where a sliver of its end shows (the end
 * leans back to the left, so the same straight-on camera sees it). The picture of the shelf with its shadows is worked out once per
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
	/* a ledge with an end (shelf_look_end()): built into the right wall,
	 * it runs off the right of its column and down past the bottom, and
	 * starts a little in from the column's left edge, where a narrow
	 * sliver of its end shows */
	int end;
	int end_inset;		/* frame px from the column's left edge (its
				   right edge with end_right) */
	int end_cut;		/* the frame row the page covers it from */
	/* the ledge mirrored for a right-to-left page (docs/RTL-PLAN.md
	 * D2): built into the left wall, its end at the column's right,
	 * leaning back to the right. The geometry is mirrored, not the
	 * picture: the model and the light stay as they are */
	int end_right;
	/* the model's shadows on the shelf (the soft one and the contact
	 * one), times this; 0: their own strength (1). The Storage page's
	 * light look softens them, its bar being long and low */
	float shadow;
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
	/* a ledge with an end: where the end meets the front, how far it
	 * leans back to the left (x per z), how far down the page leaves the
	 * front showing (model units), and the front's screen box where text
	 * fits (columns face_x0..face_x1, rows panel_top..face_y1) */
	float ex, slant, ybot;
	int face_x0, face_x1, face_y1;
	/* mirrored (look.end_right): the plane x = mx the ledge is reflected
	 * about, where the column's middle meets the front */
	float mx;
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
/* A ledge across its column (no end, no legend) only so deep: its front
 * front units (U: a twelfth of the model's width) before the model, its
 * back back units behind it (shelf_setup()'s: 2.2 and 3); panel_top goes
 * with the front. Before shelf_build(). */
void shelf_depth(struct shelf *sh, float front, float back);
/* an r3d_item for a mesh of this scene */
void shelf_item(const struct shelf *sh, struct r3d_item *it,
		const struct x7_mesh *mesh);
/* The scene into gfx_lo alone, for a page whose frame doubles the rows
 * itself: the shelf's columns (x0..x0+w) from y0 down, their depth
 * cleared, the items over them. The rest of each row is left as it is,
 * nothing is doubled and no legend is laid. */
void shelf_draw_lo(struct shelf *sh, struct r3d_item *items, int nitems);
/* The same, the shelf moved dx, dy frame px off its place, frame rows
 * y0..y1 only: the page where the moved shelf does not reach (its column
 * and where it moved to), a ledge with an end cut by the page cut_dy rows
 * below where it always is (a page moving takes the cut along; a ledge
 * that only changes height does not), and moved up its front going on
 * below where its picture stops. The items (placed by the caller) are
 * drawn within rows iy0..iy1. mix as in shelf_draw(): under 1 the picture
 * before shows by 1 - mix. */
void shelf_draw_lo_at(struct shelf *sh, struct r3d_item *items, int nitems,
		      int dx, int dy, int cut_dy, int y0, int y1, int iy0,
		      int iy1, float mix);
/* The same within the lo columns x0..x1 only (a model's dirty
 * rectangle: the rest of the rows is left as it is) */
void shelf_draw_lo_rect(struct shelf *sh, struct r3d_item *items, int nitems,
			int dx, int dy, int cut_dy, int y0, int y1, int iy0,
			int iy1, float mix, int x0, int x1);
/* shelf_setup() with no legend, the model as wide as fill of the scene
 * unless it is so tall that the front's top (panel_top, screen rows)
 * would come below panel_max: then smaller, so the text on the front
 * keeps its room. The return of shelf_setup(). */
int  shelf_setup_room(struct shelf *sh, const float *pts, int n, float pitch,
		      float fill, int x0, int y0, int w,
		      const struct shelf_look *look, int panel_max);

/* The shelf's colours on a page of colour page in the theme in use;
 * legend_gap as in struct shelf_look (0: the shelf's own). The answer is
 * one static copy, overwritten by the next call. */
const struct shelf_look *shelf_look_theme(uint16_t page, float legend_gap);
/* the same colours for a ledge with an end (see struct shelf_look): the
 * end inset frame px from the column's left edge, the page covering the
 * ledge from frame row cut down */
const struct shelf_look *shelf_look_end(uint16_t page, int inset, int cut);
/* the same with the end on the column's left (right 0, as
 * shelf_look_end()) or right side (right 1: a right-to-left page, the
 * inset from the column's right edge; the front's text box face_x0 ..
 * face_x1 is then left of the end) */
const struct shelf_look *shelf_look_end_side(uint16_t page, int inset,
					     int cut, int right);

/* A model posed to stand on a shelf: a copy of its mesh leaning back lean
 * degrees (about x), then turned turn degrees (about y), its lowest
 * point on y = 0, the parts flattened (a console stands closed). */
struct shelf_mesh {
	struct x7_mesh m;	/* the copy; m.v and m.t are the ones below */
	struct x7_vert *v;
	struct x7_tri *t;
	struct r3d_pre pose;	/* the pose as a transform of the source's
				   points (what else is drawn with the model
				   goes through it too) */
};
/* 0 ok; -1 no usable mesh or no memory (pm is then empty) */
int  shelf_pose(struct shelf_mesh *pm, const struct x7_mesh *src, float lean,
		float turn);
void shelf_pose_free(struct shelf_mesh *pm);
/* the posed mesh's points as shelf_setup() takes them (n x 3 floats,
 * freed with shelf_points_free()); NULL out of memory */
float *shelf_points(const struct shelf_mesh *pm);
void shelf_points_free(float *pts);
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
