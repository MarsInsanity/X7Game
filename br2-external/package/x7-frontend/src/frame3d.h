// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * frame3d - the Game Switcher's 3D picture frame (assets/models/switcher/
 * frame.json, packed by tools/frontend/mkmodels.py into frame.x7p): one
 * small mesh, loaded once, drawn stretched to each picture's width:height
 * (1:2 to 2:1) and posed in the switcher's world, with the picture in it.
 *
 * The world is in centimetres, Y up, +Z towards the viewer. The model is a
 * frame of a 12 x 9 cm opening (a 4:3 picture fills it), centred on its
 * origin, the picture plane at z = 0 and the front of the moulding at
 * z = 1.65 (the picture is set back that far). A picture of another shape
 * gets an opening of its shape fitted inside 12 x 9 (the larger side
 * reaches it): each corner of the frame moves out or in as a whole, so the
 * mitred corners keep their shape and the rails lengthen.
 *
 * The camera (struct frame3d_cam) looks down -Z from (0, 0, dist): a point
 * at depth 0 lands ppcm lo pixels per cm from (cx, cy); nearer points are
 * bigger by dist / (dist - z). Everything is in lo pixels (the 320x240
 * picture r3d draws into, doubled to 640x480 later).
 *
 *   frame3d_load();                      at the switcher's open
 *   per frame: for each dirty row band, clear lo and zb as r3d.h says,
 *              frame3d_draw(&cam, &item, sy0, sy1) for each frame, back
 *              to front or in any order (the z-buffer sorts them; nothing
 *              in the model is glass)
 *   frame3d_free();                      at its close
 *
 * The picture is drawn by r3d itself, into the opening, perspective-
 * correct, z-buffered (the frame's lip covers its edge when it turns), and
 * unshaded: its own colours, as the game showed them. item.corners gives
 * the opening's four corners on the screen as well, for anything drawn over
 * the picture (a highlight, a badge).
 */
#ifndef X7_FRAME3D_H
#define X7_FRAME3D_H

#include <stdint.h>

#define FRAME3D_FILE	"/usr/share/x7game/frontend/models/switcher/frame.x7p"

struct frame3d_cam {
	float cx, cy;		/* lo px: where the world's (0, 0, 0) lands */
	float ppcm;		/* lo px per cm at depth 0 */
	float dist;		/* the eye's distance from depth 0, cm (> 0) */
};

struct frame3d_item {
	/* in */
	float x, y, z;		/* the opening's centre in the world, cm */
	float yaw;		/* radians, about the frame's vertical axis: > 0
				   turns it to face right (its right edge goes
				   back) */
	float pitch;		/* radians, about its own horizontal axis
				   (applied first, then the yaw): > 0 leans
				   its top back (it faces up) */
	float scale;		/* 1: the model's size (the opening 12 x 9 cm) */
	float aspect;		/* the picture's width / height; clamped to
				   the model's range (1:2 .. 2:1), and a
				   picture outside it is cropped, centred.
				   <= 0 or NaN: 4:3 */
	const uint16_t *pic;	/* RGB565, row 0 at the top, pw x ph; or NULL:
				   the picture area in its plain colour */
	int pw, ph;
	/* 1: stretch the whole picture into the opening instead of cropping it
	 * to the opening's aspect (as r3d_item.stretch_picture) */
	int stretch_picture;
	int grey;		/* 1: in greys, lifted (as r3d_item.grey) */
	/* out (frame3d_draw, frame3d_place) */
	float corners[4][2];	/* lo px: the opening's bottom left, bottom
				   right, top right, top left on the picture
				   plane, as the picture is drawn there */
	int bbox[4];		/* lo px x0, y0, x1, y1 the frame covers,
				   clipped to 320 x 240 (x1, y1 exclusive) */
};

/* A camera for the switcher: the screen's centre, a 4:3 frame face-on at
 * depth 0 about 150 lo px (300 on the screen) across its moulding, and a
 * gentle perspective. */
void frame3d_cam_default(struct frame3d_cam *cam);

/* Load the frame (path_of(FRAME3D_FILE)) once; again is a no-op. 0 ok, -1
 * on a missing or bad file: draw nothing, fall back to flat frames. */
int  frame3d_load(void);
int  frame3d_load_file(const char *path);	/* the same, from this file */
void frame3d_free(void);
int  frame3d_loaded(void);

/* Pose and stretch the frame for item and fill item->corners and ->bbox
 * without drawing (the dirty rows of a frame before drawing it). -1 when
 * nothing is loaded (corners and bbox are then zeros). */
int  frame3d_place(const struct frame3d_cam *cam, struct frame3d_item *item);

/* The same, then draw it and its picture into gfx_lo/gfx_zb within the
 * rows [sy0, sy1) (r3d_draw). Allocates nothing. -1 when nothing is
 * loaded. */
int  frame3d_draw(const struct frame3d_cam *cam, struct frame3d_item *item,
		  int sy0, int sy1);
/* Only the drawing: the frame as the last frame3d_place() of this item
 * left it (one mesh: no other frame placed in between), for a caller
 * that placed it to look at its box first. -1 when nothing is loaded. */
int  frame3d_draw_placed(const struct frame3d_cam *cam,
			 const struct frame3d_item *item, int sy0, int sy1);

/* The opening a picture of this aspect gets, in cm at scale 1 (the
 * clamped aspect fitted inside 12 x 9). 0 ok, -1 when nothing is loaded. */
int  frame3d_opening(float aspect, float *w, float *h);

#endif
