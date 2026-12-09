// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * r3d - the 320x240 software rasteriser and the camera, ported from
 * tools/models/render.py: per-triangle flat shading (key light + fill),
 * back faces culled, z-buffer with 1/distance, scanline spans,
 * perspective-correct depth and picture for the image triangles.
 *
 * The buffers are gfx_lo / gfx_zb (gfx.c); r3d_draw() clips its rows to
 * [sy0, sy1) so only the dirty rows are touched.
 *
 * Glow (e_ materials) is a solid triangle with k = 1. Glass (g_ materials)
 * is queued by r3d_draw() and drawn by r3d_flush_glass() after every item's
 * solids, see r3d.h and the glass section below.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "r3d.h"
#include "tint.h"

/* the largest mesh is <= 2048 verts; leave room */
#define MAXV	4096

/* A shell recolour depends only on the triangle's base colour and the
 * item's target/reference, and a model has a handful of shell colours.
 * The cache is reset per item drawn, so the per-frame cost is a few
 * comparisons instead of one tint_recolor() per shell triangle. */
#define TINT_CACHE	16
static uint16_t tcache_in[TINT_CACHE], tcache_out[TINT_CACHE];
static int tcache_n;

static uint16_t tint_cached(uint16_t orig, uint16_t ref, uint16_t target)
{
	int i;

	for (i = 0; i < tcache_n; i++)
		if (tcache_in[i] == orig)
			return tcache_out[i];
	if (tcache_n < TINT_CACHE) {
		tcache_in[tcache_n] = orig;
		tcache_out[tcache_n] = tint_recolor(orig, ref, target);
		return tcache_out[tcache_n++];
	}
	return tint_recolor(orig, ref, target);
}

#define SWAP3(x, y) do { int _t = (x); (x) = (y); (y) = _t; } while (0)

/* world (transformed, before the camera) and screen arrays, one item at
 * a time */
static float wx[MAXV], wy[MAXV], wz[MAXV];
static float sx[MAXV], sy[MAXV], sd[MAXV];

/* ------------------------------------------------------- default label */

/* malloc'd: given back before a game is launched, built again
 * the next time it is needed */
static uint16_t *label_img;
static int label_done;

static uint16_t mix565(uint16_t a, uint16_t b, float f)
{
	int ar = (a >> 11) & 0x1f, ag = (a >> 5) & 0x3f, ab = a & 0x1f;
	int br = (b >> 11) & 0x1f, bg = (b >> 5) & 0x3f, bb = b & 0x1f;
	int rr = ar + (int)((br - ar) * f + 0.5f);
	int rg = ag + (int)((bg - ag) * f + 0.5f);
	int rb = ab + (int)((bb - ab) * f + 0.5f);

	if (rr > 31)
		rr = 31;
	if (rg > 63)
		rg = 63;
	if (rb > 31)
		rb = 31;
	return (uint16_t)((rr << 11) | (rg << 5) | rb);
}

/* sky gradient, sun, two hill layers, light bar */
static void label_build(void)
{
	const int W = 128, H = 64;
	const uint16_t top = RGB(0x2B, 0x1C, 0x4E);
	const uint16_t mid = RGB(0x6E, 0x3A, 0x78);
	const uint16_t hor = RGB(0xC9, 0x70, 0x6A);
	const uint16_t sun = RGB(0xE5, 0xB5, 0x4C);
	const uint16_t hill_b = RGB(0x4B, 0x2B, 0x60);
	const uint16_t hill_f = RGB(0x23, 0x15, 0x33);
	const uint16_t bar = RGB(0xD8, 0xD4, 0xCC);
	const uint16_t edge = RGB(0x1A, 0x14, 0x24);
	float sun_x = 0.62f * W, sun_y = 0.52f * H, sun_r = 0.13f * H;
	int bx0 = (int)(0.12f * W + 0.5f), bx1 = (int)(0.88f * W - 0.5f);
	int by0 = (int)(0.10f * H + 0.5f), by1 = (int)(0.22f * H - 0.5f);
	int x, y;

	label_done = 1;		/* tried: never retry within a run */
	label_img = malloc((size_t)W * H * sizeof(*label_img));
	if (!label_img)
		return;		/* NULL: the image triangles use the fallback */
	for (y = 0; y < H; y++) {
		float t = (float)y / (H - 1);
		uint16_t sky;

		if (t < 0.62f) {
			float u = t / 0.62f;

			sky = u < 0.5f ? mix565(top, mid, u * 2.0f)
				       : mix565(mid, hor, (u - 0.5f) * 2.0f);
		} else {
			sky = hor;
		}
		for (x = 0; x < W; x++) {
			float fx = (float)x;
			float u = fx / W * 6.2831853f;
			float hb = 44.0f - 4.0f * sinf(u * 1.3f + 0.5f)
					   - 2.0f * sinf(u * 2.7f);
			float hf = 50.0f - 3.0f * sinf(u * 1.7f + 2.0f)
					   - 2.0f * sinf(u * 3.1f + 1.0f);
			float dx = fx - sun_x, dy = (float)y - sun_y;
			float ds = sqrtf(dx * dx + dy * dy);
			uint16_t c = sky;

			if (ds < sun_r)
				c = sun;
			if ((float)y >= hb)
				c = hill_b;
			if ((float)y >= hf)
				c = hill_f;
			if (y >= by0 && y <= by1 && x >= bx0 && x <= bx1)
				c = (x == bx0 || x == bx1 || y == by0 || y == by1)
				    ? edge : bar;
			label_img[y * W + x] = c;
		}
	}
}

const uint16_t *r3d_default_label(int *w, int *h)
{
	if (!label_done)
		label_build();
	if (w)
		*w = 128;
	if (h)
		*h = 64;
	return label_img;
}

static void glass_free(void);	/* the glass queue, below */

void r3d_release(void)
{
	free(label_img);
	label_img = NULL;
	label_done = 0;
	glass_free();
}

/* ------------------------------------------------------------- camera */

static float norm3(float v[3])
{
	float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	if (l > 1e-12f) {
		v[0] /= l;
		v[1] /= l;
		v[2] /= l;
		return 1;
	}
	v[0] = v[1] = v[2] = 0;
	return 0;
}

/* render.py Camera._proj: subtract the centre, rotate by yaw, then pitch */
static void proj(const struct r3d_cam *cam, const float *p,
		 float *px, float *py, float *d)
{
	float x = p[0] - cam->c[0], y = p[1] - cam->c[1], z = p[2] - cam->c[2];
	float x1, z1, y1;

	x1 = x * cam->cyw - z * cam->syw;
	z1 = x * cam->syw + z * cam->cyw;
	y1 = y * cam->cp - z1 * cam->sp;
	z1 = y * cam->sp + z1 * cam->cp;
	*d = cam->dist - z1;
	*px = cam->f * x1 / *d;
	*py = cam->f * y1 / *d;
}

void r3d_fit(struct r3d_cam *cam, float yaw, float pitch,
	     const float *pts, int n, float box_w, float box_h)
{
	float lo[3] = { 1e30f, 1e30f, 1e30f };
	float hi[3] = { -1e30f, -1e30f, -1e30f };
	float ya = yaw * (float)M_PI / 180.0f, pa = pitch * (float)M_PI / 180.0f;
	float fov = 30.0f * (float)M_PI / 180.0f;
	float rad, pxmin, pxmax, pymin, pymax, sxr, syr;
	float px, py, d;
	int i, k;

	cam->cyw = cosf(ya);
	cam->syw = sinf(ya);
	cam->cp = cosf(pa);
	cam->sp = sinf(pa);
	for (i = 0; i < n; i++)
		for (k = 0; k < 3; k++) {
			float v = pts[i * 3 + k];

			if (v < lo[k])
				lo[k] = v;
			if (v > hi[k])
				hi[k] = v;
		}
	for (k = 0; k < 3; k++) {
		cam->c[k] = (lo[k] + hi[k]) * 0.5f;
		if (n == 0)
			cam->c[k] = 0;
	}
	rad = sqrtf(powf(hi[0] - lo[0], 2) + powf(hi[1] - lo[1], 2) +
		    powf(hi[2] - lo[2], 2)) * 0.5f;
	if (n == 0 || rad < 1e-3f)
		rad = 1e-3f;
	cam->dist = rad / sinf(fov / 2) * 1.05f;
	cam->f = 1.0f / tanf(fov / 2);
	/* the projected extent of every point */
	pxmin = pxmax = pymin = pymax = 0;
	for (i = 0; i < n; i++) {
		proj(cam, &pts[i * 3], &px, &py, &d);
		if (i == 0 || px < pxmin)
			pxmin = px;
		if (i == 0 || px > pxmax)
			pxmax = px;
		if (i == 0 || py < pymin)
			pymin = py;
		if (i == 0 || py > pymax)
			pymax = py;
	}
	sxr = pxmax - pxmin;
	syr = pymax - pymin;
	if (sxr < 1e-3f)
		sxr = 1e-3f;
	if (syr < 1e-3f)
		syr = 1e-3f;
	cam->s = box_w / sxr < box_h / syr ? box_w / sxr : box_h / syr;
	cam->pcx = (pxmax + pxmin) * 0.5f;
	cam->pcy = (pymax + pymin) * 0.5f;
}

/* --------------------------------------------------- vertex transform */

/* scene.py _rot: about X, then Y, then Z, degrees, right-hand rule */
static void rot3(float p[3], const float r[3])
{
	float a, c, s, t;

	a = r[0] * (float)M_PI / 180.0f;
	c = cosf(a);
	s = sinf(a);
	t = p[1];
	p[1] = t * c - p[2] * s;
	p[2] = t * s + p[2] * c;
	a = r[1] * (float)M_PI / 180.0f;
	c = cosf(a);
	s = sinf(a);
	t = p[0];
	p[0] = t * c + p[2] * s;
	p[2] = -t * s + p[2] * c;
	a = r[2] * (float)M_PI / 180.0f;
	c = cosf(a);
	s = sinf(a);
	t = p[0];
	p[0] = t * c - p[1] * s;
	p[1] = t * s + p[1] * c;
}

/* ------------------------------------------------- per-item transforms */

/* A rotation plus an offset: p' = M*p + o. Built once per item:
 * the vertex loop then does only multiply-adds, no trig per vertex. */
struct r3d_xf {
	float m[3][3];
	float o[3];
};

static void xf_identity(struct r3d_xf *x)
{
	int i, j;

	for (i = 0; i < 3; i++)
		for (j = 0; j < 3; j++)
			x->m[i][j] = i == j;
	x->o[0] = x->o[1] = x->o[2] = 0;
}

static void xf_apply(const struct r3d_xf *x, const float *p, float *o)
{
	float t[3];
	int i;

	for (i = 0; i < 3; i++)
		t[i] = x->m[i][0] * p[0] + x->m[i][1] * p[1] +
		       x->m[i][2] * p[2] + x->o[i];
	o[0] = t[0];
	o[1] = t[1];
	o[2] = t[2];
}

/* a(p) = c(b(p)): b first, then c. Alias-safe (a may be b or c). */
static void xf_comp(const struct r3d_xf *b, const struct r3d_xf *c,
		    struct r3d_xf *a)
{
	struct r3d_xf t;
	float sum;
	int i, j, k;

	for (i = 0; i < 3; i++) {
		for (j = 0; j < 3; j++) {
			sum = 0;
			for (k = 0; k < 3; k++)
				sum += c->m[i][k] * b->m[k][j];
			t.m[i][j] = sum;
		}
		sum = c->o[i];
		for (k = 0; k < 3; k++)
			sum += c->m[i][k] * b->o[k];
		t.o[i] = sum;
	}
	*a = t;
}

/* the rotation of rot3() as a matrix: its columns are the images of the
 * unit vectors (rot3 itself, three times) */
static void rot_matrix(float m[3][3], const float r[3])
{
	float e[3], t[3];
	int k;

	for (k = 0; k < 3; k++) {
		e[0] = k == 0;
		e[1] = k == 1;
		e[2] = k == 2;
		t[0] = e[0];
		t[1] = e[1];
		t[2] = e[2];
		rot3(t, r);
		m[0][k] = t[0];
		m[1][k] = t[1];
		m[2][k] = t[2];
	}
}

/* scene.py _axis_rot as a matrix: rotation about the axis through the
 * pivot by deg, plus the offset pivot - R*pivot (once per part,
 * not per vertex) */
static void hinge_xf(struct r3d_xf *x, const float pivot[3],
		     const float axis[3], float deg)
{
	float a = deg * (float)M_PI / 180.0f;
	float c = cosf(a), s = sinf(a), ik = 1.0f - c;
	float kx = axis[0], ky = axis[1], kz = axis[2];
	float rp[3], v[3];
	int i;

	x->m[0][0] = c + kx * kx * ik;
	x->m[0][1] = kx * ky * ik - kz * s;
	x->m[0][2] = kx * kz * ik + ky * s;
	x->m[1][0] = ky * kx * ik + kz * s;
	x->m[1][1] = c + ky * ky * ik;
	x->m[1][2] = ky * kz * ik - kx * s;
	x->m[2][0] = kz * kx * ik - ky * s;
	x->m[2][1] = kz * ky * ik + kx * s;
	x->m[2][2] = c + kz * kz * ik;
	for (i = 0; i < 3; i++) {
		v[i] = x->m[i][0] * pivot[0] + x->m[i][1] * pivot[1] +
		       x->m[i][2] * pivot[2];
		rp[i] = pivot[i] - v[i];
	}
	x->o[0] = rp[0];
	x->o[1] = rp[1];
	x->o[2] = rp[2];
}

/* the item's pose + tilt as one transform (the parts are separate) */
static void item_xf(struct r3d_item *it, struct r3d_xf *all)
{
	const struct x7_mesh *m = it->mesh;
	float bcx = (m->bmin[0] + m->bmax[0]) * 0.5f;
	float bcy = m->bmin[1];		/* the bottom: it rocks like a boat */
	float bcz = (m->bmin[2] + m->bmax[2]) * 0.5f;
	struct r3d_xf pose_xf, tilt_xf;
	float c0[3], mc[3];
	int i, k;

	xf_identity(all);
	if (it->pose) {
		rot_matrix(pose_xf.m, it->pose->rot);
		for (k = 0; k < 3; k++)
			pose_xf.o[k] = it->pose->pos[k];
		xf_comp(&pose_xf, all, all);
	}
	if (it->tilt[0] != 0 || it->tilt[1] != 0 || it->tilt[2] != 0) {
		c0[0] = bcx;
		c0[1] = bcy;
		c0[2] = bcz;
		rot_matrix(tilt_xf.m, it->tilt);
		for (i = 0; i < 3; i++) {
			mc[i] = tilt_xf.m[i][0] * c0[0] +
				tilt_xf.m[i][1] * c0[1] +
				tilt_xf.m[i][2] * c0[2];
			tilt_xf.o[i] = c0[i] - mc[i];
		}
		xf_comp(all, &tilt_xf, all);
	}
}

/* Transform every vertex of the item: part transform, media pose, tilt,
 * then the camera into sx/sy/sd (lo pixels, distance). */
static void transform(struct r3d_item *it)
{
	const struct x7_mesh *m = it->mesh;
	const struct r3d_cam *cam = it->cam;
	struct r3d_xf all, parts[8];
	float s = cam->s * it->scale;
	float px, py, d;
	int i;

	item_xf(it, &all);
	for (i = 0; i < it->nparts; i++) {
		const struct x7_part *pt = &it->parts[i];
		float o = it->open ? it->open[i] : 0;

		if (pt->kind == X7_PART_KIND_HINGE && o != 0)
			hinge_xf(&parts[i], pt->pivot, pt->axis,
				 pt->angle * o);
	}
	for (i = 0; i < m->nverts; i++) {
		const struct x7_vert *v = &m->v[i];
		float p[3];

		p[0] = v->p[0];
		p[1] = v->p[1];
		p[2] = v->p[2];
		if (it->parts && v->part != 0xFF && v->part < it->nparts) {
			const struct x7_part *pt = &it->parts[v->part];
			float o = it->open ? it->open[v->part] : 0;

			if (pt->kind == X7_PART_KIND_HINGE) {
				if (o != 0)
					xf_apply(&parts[v->part], p, p);
			} else if (o != 0) {
				p[0] += pt->slide[0] * o;
				p[1] += pt->slide[1] * o;
				p[2] += pt->slide[2] * o;
			}
		}
		xf_apply(&all, p, p);
		wx[i] = p[0];
		wy[i] = p[1];
		wz[i] = p[2];
		proj(cam, p, &px, &py, &d);
		sx[i] = it->x + s * (px - cam->pcx);
		sy[i] = it->y - s * (py - cam->pcy);
		sd[i] = d;
	}
}

/* ---------------------------------------------------------- rasterise */

/* the texture crop for the mesh's image aspect: centre-crop the
 * picture to the mesh's aspect. The cache keys on the texture size
 * too: the same mesh is drawn with different pictures (a game's label
 * and the built-in sunset have different sizes), and the crop of a
 * mesh depends on the aspect of the picture it shows */
static float crop_aspect = -1;
static int crop_tw, crop_th;
static float cu0, cu1, cv0, cv1;

static void crop_update(const struct x7_mesh *m, int tw, int th)
{
	float ta, keep;

	if (crop_aspect == m->aspect && crop_tw == tw && crop_th == th)
		return;
	crop_aspect = m->aspect;
	crop_tw = tw;
	crop_th = th;
	ta = (float)tw / (float)th;
	if (m->aspect > ta) {		/* the picture area is wider: crop u */
		keep = ta / m->aspect;
		cu0 = (1.0f - keep) * 0.5f;
		cu1 = cu0 + keep;
		cv0 = 0;
		cv1 = 1;
	} else {
		keep = m->aspect / ta;
		cv0 = (1.0f - keep) * 0.5f;
		cv1 = cv0 + keep;
		cu0 = 0;
		cu1 = 1;
	}
}

static void unpack565(uint16_t c, int *r, int *g, int *b)
{
	int r5 = (c >> 11) & 0x1f, g6 = (c >> 5) & 0x3f, b5 = c & 0x1f;

	*r = (r5 << 3) | (r5 >> 2);
	*g = (g6 << 2) | (g6 >> 4);
	*b = (b5 << 3) | (b5 >> 2);
}

/* the shaded 8-bit colour back to RGB565, rounded to nearest like
 * render.py's rgb565() (truncating would make every colour up to half a
 * step darker than the previews) */
/* x / 255 for 0 <= x < 65535 without a divide (the 74Kc has no integer
 * divide instruction, and this runs for every label pixel) */
#define DIV255(x)	(((x) + 1 + ((x) >> 8)) >> 8)

static uint16_t pack565(int r, int g, int b)
{
	int r5 = DIV255(r * 31 + 127);
	int g6 = DIV255(g * 63 + 127);
	int b5 = DIV255(b * 31 + 127);

	return (uint16_t)((r5 << 11) | (g6 << 5) | b5);
}

void r3d_bbox(struct r3d_item *it)
{
	const struct x7_mesh *m = it->mesh;
	const struct r3d_cam *cam = it->cam;
	struct r3d_xf all;
	float s = cam->s * it->scale;
	float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
	int i;

	it->bbox[0] = it->bbox[1] = it->bbox[2] = it->bbox[3] = 0;
	if (!m || m->nverts == 0 || m->nverts > MAXV)
		return;
	/* The 8 corners of the mesh box, as body vertices, through the same
	 * pose/tilt/camera transform as transform(). This must not touch the
	 * shared sx/sy arrays: every item's bbox is needed before any item is
	 * drawn, and they hold one item's vertices at a time. Under
	 * the perspective camera the projection of the box lies inside the
	 * convex hull of the projected corners, so this is conservative.
	 * Moving parts (an open lid can leave the body box) and a media pose
	 * are covered by widening by 10% of the height on each side. */
	item_xf(it, &all);
	for (i = 0; i < 8; i++) {
		float p[3], px, py, d;

		p[0] = (i & 1) ? m->bmax[0] : m->bmin[0];
		p[1] = (i & 2) ? m->bmax[1] : m->bmin[1];
		p[2] = (i & 4) ? m->bmax[2] : m->bmin[2];
		xf_apply(&all, p, p);
		proj(cam, p, &px, &py, &d);
		px = it->x + s * (px - cam->pcx);
		py = it->y - s * (py - cam->pcy);
		if (px < x0)
			x0 = px;
		if (px > x1)
			x1 = px;
		if (py < y0)
			y0 = py;
		if (py > y1)
			y1 = py;
	}
	if (x1 < x0)
		return;
	if (it->parts || it->pose) {
		float w = (y1 - y0) * 0.1f;

		x0 -= w;
		x1 += w;
		y0 -= w;
		y1 += w;
	}
	it->bbox[0] = (int)floorf(x0);
	it->bbox[1] = (int)floorf(y0);
	it->bbox[2] = (int)ceilf(x1);
	it->bbox[3] = (int)ceilf(y1);
	if (it->bbox[0] < 0)
		it->bbox[0] = 0;
	if (it->bbox[1] < 0)
		it->bbox[1] = 0;
	if (it->bbox[2] > 320)
		it->bbox[2] = 320;
	if (it->bbox[3] > 240)
		it->bbox[3] = 240;
}

/* ------------------------------------------------------------- glass */

/* Glass triangles are not drawn by r3d_draw(): they are shaded and put
 * in a queue (screen space, so the per-item arrays can be reused), and
 * r3d_flush_glass() draws the queue of the whole frame after every item's
 * solids, far to near. The queue is malloc'd, grown by doubling up to
 * GLASS_MAX (the three settings models have 90 + 46 + 94 glass triangles)
 * and given back by r3d_release(). */
#define GLASS_START	512
#define GLASS_MAX	4096

struct gtri {
	float x[3], y[3], d[3];	/* screen position and distance of the corners */
	uint16_t col;		/* the shaded glass colour (RGB565) */
	uint8_t n;		/* opacity in eighths, 1..7 */
	int16_t sy0, sy1;	/* the scissor rows of the call that queued it */
};

struct gkey {			/* the sort key: far (large) first */
	int key;		/* sum of the corners' distances, in 1/64 */
	int idx;
};

static struct gtri *gq;
static struct gkey *gk;
static int gn, gcap;

static struct gtri *glass_push(void)
{
	if (gn == gcap) {
		int ncap = gcap ? gcap * 2 : GLASS_START;
		struct gtri *nq;
		struct gkey *nk;

		if (ncap > GLASS_MAX)
			return NULL;	/* full: the rest of the glass is dropped */
		nq = realloc(gq, (size_t)ncap * sizeof(*gq));
		if (!nq)
			return NULL;
		gq = nq;
		nk = realloc(gk, (size_t)ncap * sizeof(*gk));
		if (!nk)
			return NULL;	/* gq grew, gcap stays: harmless */
		gk = nk;
		gcap = ncap;
	}
	return &gq[gn++];
}

static void glass_free(void)
{
	free(gq);
	free(gk);
	gq = NULL;
	gk = NULL;
	gn = gcap = 0;
}

int r3d_glass_pending(void)
{
	return gn;
}

/* One channel of the blend, exactly as tools/models/render.py does it:
 * the glass and the pixel behind are expanded to 8 bits, blended
 * (g*N + b*(8-N))/8 and rounded to the nearest of the max+1 levels (ties
 * to even, like Python's round). x = 8 * 255 * level / max, so
 * level = x * max / 2040. */
static int blend_ch(int g8, int b8, int n, int max)
{
	int num = (g8 * n + b8 * (8 - n)) * max;
	int q = num / 2040, rem = num - q * 2040;

	if (2 * rem > 2040 || (2 * rem == 2040 && (q & 1)))
		q++;
	return q;
}

/* For one glass colour and N the result depends only on the pixel behind,
 * one channel at a time: three small tables (32 + 64 + 32 entries, already
 * shifted into place) make the per-pixel blend three loads and two ORs, no
 * multiply, and exactly render.py's result. They are rebuilt only when the
 * (colour, N) changes; a model has one glass colour, so that is once per
 * model, and a few sets are kept for the frame with several. */
struct blut {
	uint16_t col;
	uint8_t n;		/* 0 = empty */
	uint16_t r[32], g[64], b[32];
};

#define NBLUT	4
static struct blut blut[NBLUT];
static int blut_next;

static const struct blut *glass_lut(uint16_t col, uint8_t n)
{
	struct blut *l;
	int gr = (col >> 11) & 0x1f, gg = (col >> 5) & 0x3f, gb = col & 0x1f;
	int gr8 = (gr << 3) | (gr >> 2), gg8 = (gg << 2) | (gg >> 4);
	int gb8 = (gb << 3) | (gb >> 2);
	int i;

	for (i = 0; i < NBLUT; i++)
		if (blut[i].n == n && blut[i].col == col)
			return &blut[i];
	l = &blut[blut_next];
	blut_next = (blut_next + 1) % NBLUT;
	for (i = 0; i < 32; i++) {
		int e = (i << 3) | (i >> 2);

		l->r[i] = (uint16_t)(blend_ch(gr8, e, n, 31) << 11);
		l->b[i] = (uint16_t)blend_ch(gb8, e, n, 31);
	}
	for (i = 0; i < 64; i++) {
		int e = (i << 2) | (i >> 4);

		l->g[i] = (uint16_t)(blend_ch(gg8, e, n, 63) << 5);
	}
	l->col = col;
	l->n = n;
	return l;
}

/* One glass triangle: the same spans as the solid pass (x half-open,
 * pixel centres) but the rows are half-open too, [ceil(ymin - 0.5),
 * ceil(ymax - 0.5)), so a horizontal edge shared by two glass triangles is
 * drawn once (the solid pass's closed rows would blend that row twice).
 * Depth is tested, not written; the pixel is blended once. */
static void glass_raster(const struct gtri *g, const struct blut *lt)
{
	const float *x = g->x, *y = g->y;
	float q[3], ymin, ymax;
	int i0 = 0, i1 = 1, i2 = 2, row, yy;

	if (y[i1] < y[i0])
		SWAP3(i0, i1);
	if (y[i2] < y[i1])
		SWAP3(i1, i2);
	if (y[i1] < y[i0])
		SWAP3(i0, i1);
	q[0] = 1.0f / g->d[0];
	q[1] = 1.0f / g->d[1];
	q[2] = 1.0f / g->d[2];

	ymin = y[i0];
	ymax = y[i2];
	if (ymax - ymin < 1e-5f)
		return;
	yy = (int)ceilf(ymin - 0.5f);
	if (yy < g->sy0)
		yy = g->sy0;
	row = (int)ceilf(ymax - 0.5f);
	if (row > g->sy1)
		row = g->sy1;

	for (; yy < row; yy++) {
		float py = yy + 0.5f;
		float tl = (py - ymin) / (ymax - ymin);
		float xl = x[i0] + (x[i2] - x[i0]) * tl;
		float ql = q[i0] + (q[i2] - q[i0]) * tl;
		float xh, qh, te, xa, xb, qa, qb, dq, qq, invw;
		uint16_t *dst;
		float *zdst;
		int xs, xe;

		if (y[i1] > y[i0] && py < y[i1]) {
			te = (py - y[i0]) / (y[i1] - y[i0]);
			xh = x[i0] + (x[i1] - x[i0]) * te;
			qh = q[i0] + (q[i1] - q[i0]) * te;
		} else if (y[i2] > y[i1]) {
			te = (py - y[i1]) / (y[i2] - y[i1]);
			xh = x[i1] + (x[i2] - x[i1]) * te;
			qh = q[i1] + (q[i2] - q[i1]) * te;
		} else {
			xh = x[i1];
			qh = q[i1];
		}
		if (xl <= xh) {
			xa = xl;
			xb = xh;
			qa = ql;
			qb = qh;
		} else {
			xa = xh;
			xb = xl;
			qa = qh;
			qb = ql;
		}
		if (!(xb > xa))
			continue;
		xs = (int)ceilf(xa - 0.5f);
		xe = (int)ceilf(xb - 0.5f) - 1;
		if (xs < 0)
			xs = 0;
		if (xe > 319)
			xe = 319;
		if (xs > xe)
			continue;
		invw = 1.0f / (xb - xa);
		dq = (qb - qa) * invw;
		qq = qa + (qb - qa) * (((float)xs + 0.5f - xa) * invw);
		dst = gfx_lo[yy];
		zdst = gfx_zb[yy];
		for (; xs <= xe; xs++) {
			if (qq > zdst[xs]) {
				unsigned int b = dst[xs];

				dst[xs] = (uint16_t)(lt->r[b >> 11] |
						     lt->g[(b >> 5) & 63] |
						     lt->b[b & 31]);
			}
			qq += dq;
		}
	}
}

static int gkey_cmp(const void *pa, const void *pb)
{
	const struct gkey *a = pa, *b = pb;

	if (a->key != b->key)
		return a->key > b->key ? -1 : 1;
	return a->idx - b->idx;	/* equal: keep the queue order */
}

/* The key is the sum of the three distances (render.py sorts on it, far
 * first, and keeps the model's order on ties). It is rounded down to 1/64
 * so that triangles at the same depth to within float noise, as the faces of
 * a box seen from one corner often are, tie like they do in the reference
 * instead of being ordered by the noise. */
static int gkey_of(const struct gtri *g)
{
	float s = (g->d[0] + g->d[1] + g->d[2]) * 64.0f;

	return s < 2.0e9f ? (int)s : 2000000000;
}

void r3d_flush_glass(void)
{
	int i;

	if (gn == 0)
		return;
	for (i = 0; i < gn; i++) {
		gk[i].key = gkey_of(&gq[i]);
		gk[i].idx = i;
	}
	qsort(gk, (size_t)gn, sizeof(*gk), gkey_cmp);
	for (i = 0; i < gn; i++) {
		const struct gtri *g = &gq[gk[i].idx];

		glass_raster(g, glass_lut(g->col, g->n));
	}
	gn = 0;
}

void r3d_draw(struct r3d_item *it, int sy0, int sy1)
{
	const struct x7_mesh *m = it->mesh;
	/* render.py's lights, normalised once */
	const float L[3] = { -0.45f, 0.80f, 0.55f };
	const float F[3] = { 0.6f, 0.2f, -0.4f };
	float ln[3] = { L[0], L[1], L[2] }, fn[3] = { F[0], F[1], F[2] };
	int textured = it->tex != NULL;
	int t;

	if (!m || m->nverts == 0 || m->nverts > MAXV || sy1 <= sy0)
		return;
	transform(it);
	norm3(ln);
	norm3(fn);
	if (textured)
		crop_update(m, it->tw, it->th);
	tcache_n = 0;

	for (t = 0; t < m->ntris; t++) {
		const struct x7_tri *tr = &m->t[t];
		int ia = tr->a, ib = tr->b, ic = tr->c;
		uint16_t base = tr->color;
		float area = (sx[ib] - sx[ia]) * (sy[ic] - sy[ia]) -
			     (sy[ib] - sy[ia]) * (sx[ic] - sx[ia]);
		float n[3], e1[3], e2[3], d1, d2, k;
		int i0, i1, i2, k0, k1, k2, y, xs, xe, row;
		int r, g, b, col;
		float ymin, ymax;
		float iq0, iq1, iq2;	/* 1/distance per vertex */
		float aq0, aq1, aq2;	/* u * 1/d */
		float av0, av1, av2;	/* v * 1/d */
		int glass = (tr->flags & X7_TRI_GLASS) != 0;
		int galpha = glass ? X7_TRI_ALPHA(tr->flags) : 0;

		/* glass is drawn later, both sides; everything else is a
		 * solid triangle (flags bit 7 and above bit 6: ignored) */
		if (area == 0)			/* degenerate */
			continue;
		if (area >= 0 && !glass)	/* back face */
			continue;
		if (glass && galpha == 0)	/* opacity 0: nothing to see */
			continue;
		if (sd[ia] <= 0 || sd[ib] <= 0 || sd[ic] <= 0)
			continue;
		/* the normal from the world vertices, before the camera */
		e1[0] = wx[ib] - wx[ia];
		e1[1] = wy[ib] - wy[ia];
		e1[2] = wz[ib] - wz[ia];
		e2[0] = wx[ic] - wx[ia];
		e2[1] = wy[ic] - wy[ia];
		e2[2] = wz[ic] - wz[ia];
		n[0] = e1[1] * e2[2] - e1[2] * e2[1];
		n[1] = e1[2] * e2[0] - e1[0] * e2[2];
		n[2] = e1[0] * e2[1] - e1[1] * e2[0];
		if (!norm3(n))
			continue;
		if (glass && area > 0) {	/* the side we see is the lit one */
			n[0] = -n[0];
			n[1] = -n[1];
			n[2] = -n[2];
		}
		d1 = n[0] * ln[0] + n[1] * ln[1] + n[2] * ln[2];
		d2 = n[0] * fn[0] + n[1] * fn[1] + n[2] * fn[2];
		if (d1 < 0)
			d1 = 0;
		if (d2 < 0)
			d2 = 0;
		k = 0.42f + 0.58f * d1 + 0.18f * d2;
		if (tr->flags & X7_TRI_GLOW)	/* lit from within: no shading */
			k = 1.0f;

		/* the flat colour, packed once per triangle (8-bit work) */
		if ((tr->flags & X7_TRI_SHELL) && it->tint)
			base = tint_cached(tr->color, it->tint_ref, it->tint);
		unpack565(base, &r, &g, &b);
		r = (int)(r * k + 0.5f);
		g = (int)(g * k + 0.5f);
		b = (int)(b * k + 0.5f);
		if (r > 255)
			r = 255;
		if (g > 255)
			g = 255;
		if (b > 255)
			b = 255;
		col = pack565(r, g, b);

		if (glass) {
			/* queued for r3d_flush_glass(); a triangle clear of
			 * the scissor rows is not worth a slot */
			float lo = sy[ia], hi = sy[ia];
			struct gtri *q;

			if (sy[ib] < lo)
				lo = sy[ib];
			if (sy[ic] < lo)
				lo = sy[ic];
			if (sy[ib] > hi)
				hi = sy[ib];
			if (sy[ic] > hi)
				hi = sy[ic];
			if (hi < (float)sy0 || lo > (float)sy1)
				continue;
			q = glass_push();
			if (!q)
				continue;
			q->x[0] = sx[ia];
			q->x[1] = sx[ib];
			q->x[2] = sx[ic];
			q->y[0] = sy[ia];
			q->y[1] = sy[ib];
			q->y[2] = sy[ic];
			q->d[0] = sd[ia];
			q->d[1] = sd[ib];
			q->d[2] = sd[ic];
			q->col = (uint16_t)col;
			q->n = (uint8_t)galpha;
			q->sy0 = (int16_t)(sy0 < 0 ? 0 : sy0);
			q->sy1 = (int16_t)(sy1 > 240 ? 240 : sy1);
			continue;
		}

		/* sort the three vertices by y; k0..k2 follow them, so each
		 * keeps its own corner of the uv[] (u at 2k, v at 2k+1) */
		i0 = ia;
		i1 = ib;
		i2 = ic;
		k0 = 0;
		k1 = 1;
		k2 = 2;
		if (sy[i1] < sy[i0]) {
			SWAP3(i0, i1);
			SWAP3(k0, k1);
		}
		if (sy[i2] < sy[i1]) {
			SWAP3(i1, i2);
			SWAP3(k1, k2);
		}
		if (sy[i1] < sy[i0]) {
			SWAP3(i0, i1);
			SWAP3(k0, k1);
		}

		iq0 = 1.0f / sd[i0];
		iq1 = 1.0f / sd[i1];
		iq2 = 1.0f / sd[i2];
		if (tr->flags & 1) {
			aq0 = tr->uv[2 * k0] * iq0;
			aq1 = tr->uv[2 * k1] * iq1;
			aq2 = tr->uv[2 * k2] * iq2;
			av0 = tr->uv[2 * k0 + 1] * iq0;
			av1 = tr->uv[2 * k1 + 1] * iq1;
			av2 = tr->uv[2 * k2 + 1] * iq2;
		} else {
			aq0 = aq1 = aq2 = av0 = av1 = av2 = 0;
		}

		/* rows whose pixel centre is inside [ymin, ymax] */
		ymin = sy[i0];
		ymax = sy[i2];
		if (ymax - ymin < 1e-5f)	/* degenerate: no pixel centre in it */
			continue;
		y = (int)ceilf(ymin - 0.5f);
		if (y < sy0)
			y = sy0;
		row = (int)floorf(ymax - 0.5f) + 1;
		if (row > sy1)
			row = sy1;

		for (; y < row; y++) {
			float py = y + 0.5f;
			float tl = (py - ymin) / (ymax - ymin);
			float xl = sx[i0] + (sx[i2] - sx[i0]) * tl;
			float ql = iq0 + (iq2 - iq0) * tl;
			float al = aq0 + (aq2 - aq0) * tl;
			float vl = av0 + (av2 - av0) * tl;
			float xh, qh, ah, vh, te;
			float xa, xb, qa, qb, ua, ub, va, vb;
			float dq, du, dv, q, u, v;

			/* the short edge: i0->i1 below i1's y, else i1->i2 */
			if (sy[i1] > sy[i0] && py < sy[i1]) {
				te = (py - sy[i0]) / (sy[i1] - sy[i0]);
				xh = sx[i0] + (sx[i1] - sx[i0]) * te;
				qh = iq0 + (iq1 - iq0) * te;
				ah = aq0 + (aq1 - aq0) * te;
				vh = av0 + (av1 - av0) * te;
			} else if (sy[i2] > sy[i1]) {
				te = (py - sy[i1]) / (sy[i2] - sy[i1]);
				xh = sx[i1] + (sx[i2] - sx[i1]) * te;
				qh = iq1 + (iq2 - iq1) * te;
				ah = aq1 + (aq2 - aq1) * te;
				vh = av1 + (av2 - av1) * te;
			} else {
				xh = sx[i1];
				qh = iq1;
				ah = aq1;
				vh = av1;
			}
			if (xl <= xh) {
				xa = xl;
				xb = xh;
				qa = ql;
				qb = qh;
				ua = al;
				ub = ah;
				va = vl;
				vb = vh;
			} else {
				xa = xh;
				xb = xl;
				qa = qh;
				qb = ql;
				ua = ah;
				ub = al;
				va = vh;
				vb = vl;
			}
			if (!(xb > xa))
				continue;
			xs = (int)ceilf(xa - 0.5f);
			xe = (int)ceilf(xb - 0.5f) - 1;
			if (xs < 0)
				xs = 0;
			if (xe > 319)
				xe = 319;
			if (xs > xe)
				continue;
			{
				float invw = 1.0f / (xb - xa);
				float t0 = ((float)xs + 0.5f - xa) * invw;

				dq = (qb - qa) * invw;
				du = (ub - ua) * invw;
				dv = (vb - va) * invw;
				q = qa + (qb - qa) * t0;
				u = ua + (ub - ua) * t0;
				v = va + (vb - va) * t0;
			}
			for (; xs <= xe; xs++) {
				uint16_t *dst = &gfx_lo[y][xs];
				float *zdst = &gfx_zb[y][xs];
				uint16_t pix = col;

				if (q > *zdst) {
					if (tr->flags & 1) {
						if (textured) {
							float uu = u / q;
							float vv = v / q;
							int txp, typ;

							uu = cu0 + uu * (cu1 - cu0);
							vv = cv0 + vv * (cv1 - cv0);
							txp = (int)(uu * it->tw);
							typ = (int)((1.0f - vv) * it->th);
							if (txp < 0)
								txp = 0;
							if (txp >= it->tw)
								txp = it->tw - 1;
							if (typ < 0)
								typ = 0;
							if (typ >= it->th)
								typ = it->th - 1;
							pix = it->tex[typ * it->tw + txp];
						} else {
							pix = m->fallback;
						}
						/* shade the sample by k */
						unpack565(pix, &r, &g, &b);
						r = (int)(r * k + 0.5f);
						g = (int)(g * k + 0.5f);
						b = (int)(b * k + 0.5f);
						if (r > 255)
							r = 255;
						if (g > 255)
							g = 255;
						if (b > 255)
							b = 255;
						pix = pack565(r, g, b);
					}
					*zdst = q;
					*dst = pix;
				}
				q += dq;
				u += du;
				v += dv;
			}
		}
	}
}