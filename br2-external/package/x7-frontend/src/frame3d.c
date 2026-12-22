// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * frame3d - the Game Switcher's picture frame, see frame3d.h.
 *
 * The file (.x7p, tools/frontend/mkmodels.py) is read whole and parsed by
 * the shared checked reader; its mesh is scene.c's record, each vertex's
 * part byte naming the corner it belongs to (which way it moves when the
 * opening widens or grows taller). Every pose is computed here into one
 * vertex array allocated at load, as world positions, and handed to
 * r3d_draw() with a camera that does no turning of its own: a frame
 * allocates nothing.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "binreader.h"
#include "frame3d.h"
#include "pathof.h"
#include "r3d.h"
#include "scene.h"

#define X7P_MAGIC	0x31503758u	/* "X7P1" little-endian */
#define X7P_MAX_VERTS	512
#define X7P_MAX_TRIS	512
#define X7P_MAX_FILE	(64u << 10)	/* 512 + 512 records are about 30 KiB */

/* the part byte: the corner a vertex belongs to */
#define Q_XPOS	1
#define Q_XNEG	2
#define Q_YPOS	4
#define Q_YNEG	8

static struct {
	int loaded;
	struct x7_mesh src;		/* as packed: the 4:3 frame */
	struct x7_vert *ov;		/* the posed vertices (src.nverts) */
	struct x7_mesh out;		/* ov with src's triangles */
	float hw, hh;			/* the built opening's half-size */
	float pz;			/* the picture plane */
	float amin, amax;		/* the aspects it takes */
} F;

void frame3d_cam_default(struct frame3d_cam *cam)
{
	cam->cx = 160.0f;
	cam->cy = 120.0f;
	/* the 4:3 frame's moulding is 16.2 cm across: 150 lo px */
	cam->ppcm = 150.0f / 16.2f;
	/* about 15 degrees across the frame: depth shows, nothing bulges */
	cam->dist = 60.0f;
}

int frame3d_loaded(void)
{
	return F.loaded;
}

void frame3d_free(void)
{
	free(F.src.v);
	free(F.src.t);
	free(F.ov);
	memset(&F, 0, sizeof(F));
}

static int finite_all(const float *v, int n)
{
	for (int i = 0; i < n; i++)
		if (!isfinite(v[i]))
			return 0;
	return 1;
}

/* exactly one x direction and one y direction, and the ones its position
 * says: a vertex at x > 0 moves right with the opening */
static int corner_ok(const struct x7_vert *v)
{
	uint8_t q = v->part;
	int xb = q & (Q_XPOS | Q_XNEG), yb = q & (Q_YPOS | Q_YNEG);

	if (q & ~(Q_XPOS | Q_XNEG | Q_YPOS | Q_YNEG))
		return 0;
	if (xb != (v->p[0] > 0 ? Q_XPOS : v->p[0] < 0 ? Q_XNEG : -1))
		return 0;
	if (yb != (v->p[1] > 0 ? Q_YPOS : v->p[1] < 0 ? Q_YNEG : -1))
		return 0;
	return 1;
}

int frame3d_load_file(const char *path)
{
	struct bin_reader r;
	size_t len;
	uint8_t *buf;
	float hdr[9];

	if (F.loaded)
		return 0;
	memset(&F, 0, sizeof(F));
	buf = bin_whole_file(path, X7P_MAX_FILE, &len);
	if (!buf)
		return -1;
	bin_init(&r, buf, len);
	if (bin_u32(&r) != X7P_MAGIC || bin_u32(&r) != 1)
		goto fail;
	for (int i = 0; i < 9; i++)	/* view, half-size, z's, aspects */
		hdr[i] = bin_f32(&r);
	if (bin_err(&r) || !finite_all(hdr, 9))
		goto fail;
	F.hw = hdr[2];
	F.hh = hdr[3];
	F.pz = hdr[4];
	F.amin = hdr[7];
	F.amax = hdr[8];
	if (!(F.hw > 0 && F.hh > 0 && F.amin > 0 && F.amin <= F.hw / F.hh &&
	      F.hw / F.hh <= F.amax && hdr[6] < F.pz && F.pz < hdr[5]))
		goto fail;
	if (bin_mesh(&r, &F.src, X7P_MAX_VERTS, X7P_MAX_TRIS, 0) ||
	    bin_err(&r) || F.src.nverts == 0 || F.src.ntris == 0)
		goto fail;
	for (int i = 0; i < F.src.nverts; i++)
		if (!finite_all(F.src.v[i].p, 3) || !corner_ok(&F.src.v[i]))
			goto fail;
	/* bin_mesh() held nverts to 1 .. X7P_MAX_VERTS: unsigned says so */
	F.ov = calloc((unsigned)F.src.nverts % (X7P_MAX_VERTS + 1),
		      sizeof(*F.ov));
	if (!F.ov)
		goto fail;
	for (int i = 0; i < F.src.nverts; i++)
		F.ov[i].part = 0xFF;	/* r3d: no moving part */
	F.out = F.src;
	F.out.v = F.ov;
	F.loaded = 1;
	free(buf);
	return 0;

fail:
	free(buf);
	frame3d_free();
	return -1;
}

int frame3d_load(void)
{
	char path[512];

	path_of(path, sizeof(path), FRAME3D_FILE);
	return frame3d_load_file(path);
}

static float clamp_aspect(float a)
{
	if (!(a > 0))			/* also NaN */
		a = F.hw / F.hh;
	if (a < F.amin)
		a = F.amin;
	if (a > F.amax)
		a = F.amax;
	return a;
}

int frame3d_opening(float aspect, float *w, float *h)
{
	float a;

	if (!F.loaded)
		return -1;
	a = clamp_aspect(aspect);
	if (a >= F.hw / F.hh) {
		*w = 2 * F.hw;
		*h = 2 * F.hw / a;
	} else {
		*w = 2 * F.hh * a;
		*h = 2 * F.hh;
	}
	return 0;
}

/* the frame's own axes in the world: pitch about x first, then yaw about y */
struct pose {
	float m[3][3];
	float t[3];
	float s;
};

static void pose_of(const struct frame3d_item *it, struct pose *p)
{
	float cy = cosf(it->yaw), sy = sinf(it->yaw);
	float cp = cosf(it->pitch), sp = sinf(it->pitch);

	/* Ry(yaw) * Rx(-pitch): a positive pitch takes the top (+y) back
	 * (-z), a positive yaw the right edge (+x) back */
	p->m[0][0] = cy;
	p->m[0][1] = -sy * sp;
	p->m[0][2] = sy * cp;
	p->m[1][0] = 0;
	p->m[1][1] = cp;
	p->m[1][2] = sp;
	p->m[2][0] = -sy;
	p->m[2][1] = -cy * sp;
	p->m[2][2] = cy * cp;
	p->t[0] = it->x;
	p->t[1] = it->y;
	p->t[2] = it->z;
	p->s = it->scale > 0 ? it->scale : 1.0f;
}

static void apply(const struct pose *p, const float in[3], float o[3])
{
	float x = in[0] * p->s, y = in[1] * p->s, z = in[2] * p->s;

	for (int k = 0; k < 3; k++)
		o[k] = p->m[k][0] * x + p->m[k][1] * y + p->m[k][2] * z +
		       p->t[k];
}

/* lo px of a world point; 0 if it is at or behind the eye */
static int project(const struct frame3d_cam *cam, const float w[3],
		   float *sx, float *sy)
{
	float d = cam->dist - w[2];

	if (!(d > 1e-3f))
		return 0;
	*sx = cam->cx + cam->ppcm * cam->dist * w[0] / d;
	*sy = cam->cy - cam->ppcm * cam->dist * w[1] / d;
	return 1;
}

int frame3d_place(const struct frame3d_cam *cam, struct frame3d_item *it)
{
	struct pose p;
	float w, h, dx, dy;
	float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
	int behind = 0;

	memset(it->corners, 0, sizeof(it->corners));
	memset(it->bbox, 0, sizeof(it->bbox));
	if (!F.loaded || !cam || !(cam->dist > 0))
		return -1;
	frame3d_opening(it->aspect, &w, &h);
	dx = w * 0.5f - F.hw;
	dy = h * 0.5f - F.hh;
	pose_of(it, &p);
	for (int k = 0; k < 3; k++) {
		F.out.bmin[k] = 1e30f;
		F.out.bmax[k] = -1e30f;
	}
	for (int i = 0; i < F.src.nverts; i++) {
		const struct x7_vert *v = &F.src.v[i];
		float l[3], o[3], sx, sy;

		l[0] = v->p[0] + ((v->part & Q_XPOS) ? dx : -dx);
		l[1] = v->p[1] + ((v->part & Q_YPOS) ? dy : -dy);
		l[2] = v->p[2];
		apply(&p, l, o);
		memcpy(F.ov[i].p, o, sizeof(o));
		for (int k = 0; k < 3; k++) {
			if (o[k] < F.out.bmin[k])
				F.out.bmin[k] = o[k];
			if (o[k] > F.out.bmax[k])
				F.out.bmax[k] = o[k];
		}
		if (!project(cam, o, &sx, &sy)) {
			behind = 1;
			continue;
		}
		if (sx < x0)
			x0 = sx;
		if (sx > x1)
			x1 = sx;
		if (sy < y0)
			y0 = sy;
		if (sy > y1)
			y1 = sy;
	}
	for (int c = 0; c < 4; c++) {
		/* bottom left, bottom right, top right, top left */
		float l[3], o[3];

		l[0] = (c == 1 || c == 2) ? w * 0.5f : -w * 0.5f;
		l[1] = (c >= 2) ? h * 0.5f : -h * 0.5f;
		l[2] = F.pz;
		apply(&p, l, o);
		if (!project(cam, o, &it->corners[c][0], &it->corners[c][1]))
			behind = 1;
	}
	F.out.aspect = w / h;
	if (behind) {
		/* part of it reaches the eye: r3d draws only what is in
		 * front, and the box is the whole screen */
		it->bbox[2] = 320;
		it->bbox[3] = 240;
		return 0;
	}
	if (x1 < x0)
		return 0;
	it->bbox[0] = x0 < 0 ? 0 : (int)floorf(x0);
	it->bbox[1] = y0 < 0 ? 0 : (int)floorf(y0);
	it->bbox[2] = x1 > 320 ? 320 : (int)ceilf(x1);
	it->bbox[3] = y1 > 240 ? 240 : (int)ceilf(y1);
	if (it->bbox[0] > 320)
		it->bbox[0] = 320;
	if (it->bbox[1] > 240)
		it->bbox[1] = 240;
	if (it->bbox[2] < it->bbox[0])
		it->bbox[2] = it->bbox[0];
	if (it->bbox[3] < it->bbox[1])
		it->bbox[3] = it->bbox[1];
	return 0;
}

int frame3d_draw(const struct frame3d_cam *cam, struct frame3d_item *it,
		 int sy0, int sy1)
{
	if (frame3d_place(cam, it))
		return -1;
	return frame3d_draw_placed(cam, it, sy0, sy1);
}

int frame3d_draw_placed(const struct frame3d_cam *cam,
			const struct frame3d_item *it, int sy0, int sy1)
{
	struct r3d_cam rc;
	struct r3d_item ri;

	if (!F.loaded || !cam || !(cam->dist > 0))
		return -1;
	/* the vertices are already in the world: a camera that only
	 * projects, straight down -Z from (0, 0, dist), lo px = (cx, cy) +
	 * ppcm * dist * (x, -y) / (dist - z) */
	memset(&rc, 0, sizeof(rc));
	rc.cyw = 1;
	rc.cp = 1;
	rc.dist = cam->dist;
	rc.f = 1;
	rc.s = cam->ppcm * cam->dist;
	memset(&ri, 0, sizeof(ri));
	ri.mesh = &F.out;
	ri.cam = &rc;
	ri.x = cam->cx;
	ri.y = cam->cy;
	ri.scale = 1;
	if (it->pic && it->pw > 0 && it->ph > 0) {
		ri.tex = it->pic;
		ri.tw = it->pw;
		ri.th = it->ph;
	}
	ri.grey = it->grey;
	ri.stretch_picture = it->stretch_picture;
	r3d_draw(&ri, sy0, sy1);
	return 0;
}
