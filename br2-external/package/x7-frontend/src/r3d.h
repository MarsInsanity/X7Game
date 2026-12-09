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

void r3d_draw(struct r3d_item *it, int sy0, int sy1);	/* scissor rows */
void r3d_bbox(struct r3d_item *it);			/* only it->bbox */

/* The default label picture (128x64 RGB565), generated once.
 * It is malloc'd; r3d_release() gives it back before a game is launched
 * (it is built again the next time it is needed). */
const uint16_t *r3d_default_label(int *w, int *h);
void r3d_release(void);

#endif