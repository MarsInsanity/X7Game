// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * shelf - see shelf.h. The light, the shadows and the shelf's colours
 * follow tools/mockups/ledgerender.py (shadows(), make_sampler()); the
 * legend follows tools/mockups/shelftext.py (overlay()).
 */
#include <math.h>
#ifdef X7_HEADLESS
#include <stdio.h>
#include <time.h>
#endif
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "handheld.h"
#include "perf.h"
#include "r3d.h"
#include "scene.h"
#include "shelf.h"
#include "theme.h"

#define STRETCH		1.4f	/* the legend, longer front to back */
#define TEXT_PAD	46	/* clear screen pixels each side of it */
#define BACK		3.0f	/* the shelf behind the model, in U */
#define CAST		0.70f	/* the soft shadow's strength */
#define AO_NEAR		0.55f	/* the contact shadow's */
#define AO_FAR		0.25f	/* and its wider, fainter part */
#define NDIRS		16	/* rays of the key light's disc */
#define RES		0.10f	/* a shadow texel, in U */

static long held;		/* bytes the scenes hold */

static void *take(size_t n)
{
	size_t *p = malloc(n + sizeof(size_t));

	if (!p)
		return NULL;
	*p = n;
	held += (long)n;
	return p + 1;
}

static void give(void *q)
{
	size_t *p = q;

	if (!p)
		return;
	held -= (long)p[-1];
	free(p - 1);
}

long shelf_bytes(void)
{
	return held;
}

#ifdef X7_HEADLESS
/* the test build says what a build costs (CPU time, this PC's) */
static long us_now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
	return (long)ts.tv_sec * 1000000L + ts.tv_nsec / 1000;
}
#define T_MARK(v)	long v = us_now()
#else
#define T_MARK(v)	do { } while (0)
#endif

/* ------------------------------------------------------------ vectors */

static void norm3(float v[3])
{
	float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	if (l > 0) {
		v[0] /= l;
		v[1] /= l;
		v[2] /= l;
	}
}

static void cross3(const float a[3], const float b[3], float o[3])
{
	o[0] = a[1] * b[2] - a[2] * b[1];
	o[1] = a[2] * b[0] - a[0] * b[2];
	o[2] = a[0] * b[1] - a[1] * b[0];
}

/* ------------------------------------------------------------ the camera */

/* where a point lands on the 3D frame (r3d's transform with the item at
 * ix, iy and no tilt) */
static void screen(const struct shelf *sh, float x, float y, float z,
		   float *sx, float *sy)
{
	const struct r3d_cam *c = &sh->cam;
	float px = x - c->c[0], py = y - c->c[1], pz = z - c->c[2];
	float x1 = px * c->cyw - pz * c->syw;
	float z1 = px * c->syw + pz * c->cyw;
	float y1 = py * c->cp - z1 * c->sp;
	float d;

	z1 = py * c->sp + z1 * c->cp;
	d = c->dist - z1;
	*sx = sh->ix + c->s * (c->f * x1 / d - c->pcx);
	*sy = sh->iy - c->s * (c->f * y1 / d - c->pcy);
}

/* camera space to model space (the rotation undone, no centre) */
static void unrotate(const struct r3d_cam *c, const float v[3], float o[3])
{
	float y = v[1] * c->cp + v[2] * c->sp;
	float z1 = -v[1] * c->sp + v[2] * c->cp;

	o[0] = v[0] * c->cyw + z1 * c->syw;
	o[1] = y;
	o[2] = -v[0] * c->syw + z1 * c->cyw;
}

/* the ray through frame position (sx, sy): P(d) = p0 + d * v */
static void ray(const struct shelf *sh, float sx, float sy, float p0[3],
		float v[3])
{
	const struct r3d_cam *c = &sh->cam;
	float px = (sx - sh->ix) / c->s + c->pcx;
	float py = c->pcy - (sy - sh->iy) / c->s;
	float a[3] = { 0, 0, c->dist }, b[3];

	unrotate(c, a, p0);
	p0[0] += c->c[0];
	p0[1] += c->c[1];
	p0[2] += c->c[2];
	b[0] = px / c->f;
	b[1] = py / c->f;
	b[2] = -1;
	unrotate(c, b, v);
}

/* where the ray meets the plane n . P = k, -1 when it does not (or behind) */
static float hit(const float p0[3], const float v[3], const float n[3],
		 float k)
{
	float den = n[0] * v[0] + n[1] * v[1] + n[2] * v[2];
	float d;

	if (fabsf(den) < 1e-9f)
		return -1;
	d = (k - (n[0] * p0[0] + n[1] * p0[1] + n[2] * p0[2])) / den;
	return d > 0 ? d : -1;
}

/* ------------------------------------------------- a ledge with an end */

/* The end is seen by the model's own camera, which looks straight at the
 * ledge: a square end would not show. So the end's plane leans back to
 * the left (its back edge further left than its front edge): it shows as
 * a narrow sliver left of the front, a hint of the ledge's end rather
 * than a face turned to the viewer. */
#define END_SHADE	0.76f	/* the end against the front: darker, so it
				   reads at a glance on the small screen */
#define END_SLIVER	8.5f	/* how wide the end shows at the top, frame px
				   (17 on the screen) */

/* The end's measures (ex, slant, the plane below) are kept as for an end
 * at the left. A ledge mirrored for a right-to-left page (look.end_right)
 * is that ledge reflected about the plane x = mx through the point where
 * the column's middle meets the front: the frontal camera shows the front
 * as the column reflected about its middle (the model's own centre cx is
 * a little off it, the fit centres the picture, not cx). wx() takes such a
 * design x to the world's. The model, its shadows and the light are the
 * world's and are not reflected. */
static float wx(const struct shelf *sh, float x)
{
	return sh->look.end_right ? 2 * sh->mx - x : x;
}

/* the end's plane: x - slant * z = k (inside the ledge: more), design x */
static float end_k(const struct shelf *sh)
{
	return sh->ex - sh->slant * sh->zf;
}

/* the end shows less than look.end_inset in from its side of the column:
 * its corners from the top down to the world height ycut, where the page
 * covers it (the leftmost against the column's left edge; mirrored, the
 * rightmost against its right edge) */
static int end_too_far(const struct shelf *sh, float ycut)
{
	float lo = 1e30f, hi = -1e30f, sx, sy;
	int k;

	for (k = 0; k < 4; k++) {
		float z = k & 2 ? sh->zb : sh->zf;

		screen(sh, wx(sh, sh->ex - sh->slant * (sh->zf - z)),
		       k & 1 ? ycut : sh->ytop, z, &sx, &sy);
		lo = sx < lo ? sx : lo;
		hi = sx > hi ? sx : hi;
	}
	if (sh->look.end_right)
		return hi > (float)(sh->x0 + sh->w - sh->look.end_inset);
	return lo < (float)(sh->x0 + sh->look.end_inset);
}

/* The ledge's measures: the model where a ledge has it, the frame from 4
 * rows above it or the ledge's back; the end's slant so that it shows
 * END_SLIVER wide, and its place so that its leftmost is look.end_inset
 * in from the column; the box on the front where text goes. 0 (no legend
 * canvas). */
static int end_setup(struct shelf *sh, const float *pts, int n)
{
	float top = 1e30f, sx, sy, sx2, lo, hi, p0[3], v[3], d, ycut, fx[2];
	int i, pass;

	for (i = 0; i < n; i++) {
		screen(sh, pts[3 * i], pts[3 * i + 1], pts[3 * i + 2], &sx, &sy);
		top = sy < top ? sy : top;
	}
	screen(sh, sh->cx, sh->ytop, sh->zb, &sx, &sy);
	top = sy < top ? sy : top;
	sh->iy = (float)sh->y0 + 4 - top;
	/* the height the page covers the front from */
	ray(sh, (float)sh->x0 + (float)sh->w / 2, (float)sh->look.end_cut, p0,
	    v);
	d = hit(p0, v, (const float[3]){ 0, 0, 1 }, sh->zf);
	ycut = d > 0 ? p0[1] + d * v[1] : sh->ytop - 10 * sh->U;
	sh->ybot = ycut;
	sh->mx = d > 0 ? p0[0] + d * v[0] : sh->cx;
	sh->ex = sh->cx - sh->wid;
	sh->slant = 0;
	for (pass = 0; pass < 2; pass++) {
		/* the slant: the back top corner END_SLIVER beside the
		 * front top corner (left of it; mirrored, right of it) */
		lo = 0;
		hi = 4;
		screen(sh, wx(sh, sh->ex), sh->ytop, sh->zf, &sx, &sy);
		for (i = 0; i < 40; i++) {
			float s = (lo + hi) / 2;

			screen(sh, wx(sh, sh->ex - s * (sh->zf - sh->zb)),
			       sh->ytop, sh->zb, &sx2, &sy);
			if ((sh->look.end_right ? sx2 - sx : sx - sx2) >
			    END_SLIVER)
				hi = s;
			else
				lo = s;
		}
		sh->slant = lo;
		/* the place: its outermost the asked inset in from its side
		 * of the column (a larger design ex moves it inwards either
		 * way) */
		lo = sh->cx - 20 * sh->wid;
		hi = sh->cx;
		for (i = 0; i < 40; i++) {
			sh->ex = (lo + hi) / 2;
			if (end_too_far(sh, ycut))
				lo = sh->ex;
			else
				hi = sh->ex;
		}
		sh->ex = hi;
	}
	/* the front's box: beside its edge with the end (which leans a
	 * little with the pitch), under its top edge, to the column's other
	 * side (right of the end; mirrored, left of it) */
	screen(sh, wx(sh, sh->ex), sh->ytop - sh->ch, sh->zf, &fx[0], &sy);
	sh->panel_top = (int)ceilf(2 * sy);
	screen(sh, wx(sh, sh->ex), ycut, sh->zf, &fx[1], &sy);
	if (sh->look.end_right) {
		sh->face_x0 = 2 * sh->x0;
		sh->face_x1 = (int)floorf(2 * fminf(fx[0], fx[1]));
	} else {
		sh->face_x0 = (int)ceilf(2 * fmaxf(fx[0], fx[1]));
		sh->face_x1 = 2 * (sh->x0 + sh->w);
	}
	sh->face_y1 = 2 * sh->look.end_cut;
	return 0;
}

int shelf_setup(struct shelf *sh, const float *pts, int n, float pitch,
		float fill, int x0, int y0, int w, int legend_h,
		float legend_mid, const struct shelf_look *look)
{
	float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f,
							  -1e30f };
	float top = 1e30f, sx, sy, a, b, zm, front;
	int i, k, cw = 0;

	if (n <= 0)
		return -1;
	shelf_free(sh);
	memset(sh, 0, sizeof(*sh));
	sh->x0 = x0;
	sh->y0 = y0;
	sh->w = w;
	sh->look = *look;
	for (i = 0; i < n; i++)
		for (k = 0; k < 3; k++) {
			if (pts[3 * i + k] < lo[k])
				lo[k] = pts[3 * i + k];
			if (pts[3 * i + k] > hi[k])
				hi[k] = pts[3 * i + k];
		}
	sh->wid = hi[0] - lo[0];
	if (!(sh->wid > 1e-4f))
		return -1;
	/* the shelf's measures go with the model (ledgerender.py) */
	sh->U = sh->wid / 12.0f;
	sh->ytop = lo[1] - 0.004f * sh->U;	/* a hair under its base */
	sh->zb = lo[2] - BACK * sh->U;
	sh->ch = 0.22f * sh->U;
	sh->cx = (lo[0] + hi[0]) / 2;
	sh->zc = (lo[2] + hi[2]) / 2;
	/* as wide as fill of the scene, centred in it */
	r3d_fit(&sh->cam, 0, pitch, pts, n, fill * (float)w, 1e6f);
	sh->ix = (float)x0 + (float)w / 2;
	sh->iy = 0;
	if (look->end) {
		sh->zf = hi[2] + 2.2f * sh->U;
		return end_setup(sh, pts, n);
	}
	if (legend_h > 0) {
		/* the shelf comes forward far enough to carry the legend in
		 * front of the model, as wide as it can be with TEXT_PAD
		 * clear at each side of its nearest row */
		sh->zl = hi[2] + (look->legend_gap > 0 ? look->legend_gap :
				  0.45f) * sh->U;
		zm = sh->zl + 1.5f * sh->U;
		screen(sh, sh->cx + 1, sh->ytop, zm, &a, &sy);
		screen(sh, sh->cx - 1, sh->ytop, zm, &b, &sy);
		sh->ppc = a - b;		/* frame px per 2 units = */
		if (!(sh->ppc > 0))		/* screen px per unit */
			return -1;
		screen(sh, sh->cx + 1, sh->ytop,
		       sh->zl + legend_mid * STRETCH / sh->ppc, &a, &sy);
		screen(sh, sh->cx - 1, sh->ytop,
		       sh->zl + legend_mid * STRETCH / sh->ppc, &b, &sy);
		front = a - b;
		cw = (int)((2.0f * (float)w - 2 * TEXT_PAD) * sh->ppc / front);
		sh->zf = sh->zl + (float)legend_h * STRETCH / sh->ppc +
			 0.45f * sh->U + sh->ch;
	} else {
		sh->zf = hi[2] + 2.2f * sh->U;
	}
	/* the frame starts 4 rows above the model or the shelf's back */
	for (i = 0; i < n; i++) {
		screen(sh, pts[3 * i], pts[3 * i + 1], pts[3 * i + 2], &sx,
		       &sy);
		if (sy < top)
			top = sy;
	}
	screen(sh, sh->cx, sh->ytop, sh->zb, &sx, &sy);
	if (sy < top)
		top = sy;
	sh->iy = (float)y0 + 4 - top;
	screen(sh, sh->cx, sh->ytop - sh->ch, sh->zf, &sx, &sy);
	sh->panel_top = (int)ceilf(2 * sy);
	return cw;
}

void shelf_depth(struct shelf *sh, float front, float back)
{
	float sx, sy;

	if (sh->look.end || sh->zl != 0)
		return;
	sh->zf += (front - 2.2f) * sh->U;	/* from hi + 2.2 U */
	sh->zb += (BACK - back) * sh->U;	/* from lo - BACK U */
	screen(sh, sh->cx, sh->ytop - sh->ch, sh->zf, &sx, &sy);
	sh->panel_top = (int)ceilf(2 * sy);
}

void shelf_item(const struct shelf *sh, struct r3d_item *it,
		const struct x7_mesh *mesh)
{
	memset(it, 0, sizeof(*it));
	it->mesh = mesh;
	it->cam = &sh->cam;
	it->x = sh->ix;
	it->y = sh->iy;
	it->scale = 1;
}

const struct shelf_look *shelf_look_theme(uint16_t page, float legend_gap)
{
	static struct shelf_look l;

	if (theme_is_dark()) {
		l.top[0] = 0x3A;
		l.top[1] = 0x3D;
		l.top[2] = 0x48;
		l.edge_lift = 0.25f;
		/* the front darker than in the light, so the hint buttons
		 * (C_SURFACE) stand out on it as on a dark page */
		l.face = 0.45f;
	} else {
		l.top[0] = 0xF0;
		l.top[1] = 0xF2;
		l.top[2] = 0xF6;
		l.edge_lift = 0.45f;
		l.face = 0.84f;
	}
	l.page = page;
	l.legend_gap = legend_gap;
	l.end = 0;
	l.end_inset = 0;
	l.end_cut = 0;
	return &l;
}

const struct shelf_look *shelf_look_end_side(uint16_t page, int inset,
					     int cut, int right)
{
	static struct shelf_look l;

	l = *shelf_look_theme(page, 0);
	l.end = 1;
	l.end_inset = inset;
	l.end_cut = cut;
	l.end_right = right != 0;
	return &l;
}

const struct shelf_look *shelf_look_end(uint16_t page, int inset, int cut)
{
	return shelf_look_end_side(page, inset, cut, 0);
}

/* ------------------------------------------------------ a posed model */

void shelf_pose_free(struct shelf_mesh *pm)
{
	give(pm->v);
	give(pm->t);
	memset(pm, 0, sizeof(*pm));
}

int shelf_pose(struct shelf_mesh *pm, const struct x7_mesh *src, float lean,
	       float turn)
{
	float a = lean * (float)M_PI / 180.0f, b = turn * (float)M_PI / 180.0f;
	float ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b);
	float lo = 1e30f;
	int i, k;

	shelf_pose_free(pm);
	if (!src || src->nverts <= 0 || src->ntris <= 0)
		return -1;
	pm->v = take((size_t)src->nverts * sizeof(*pm->v));
	pm->t = take((size_t)src->ntris * sizeof(*pm->t));
	if (!pm->v || !pm->t) {
		shelf_pose_free(pm);
		return -1;
	}
	memcpy(pm->t, src->t, (size_t)src->ntris * sizeof(*pm->t));
	for (i = 0; i < src->nverts; i++) {
		float x = src->v[i].p[0], y = src->v[i].p[1];
		float z = src->v[i].p[2];
		float y1 = y * ca + z * sa, z1 = z * ca - y * sa;

		pm->v[i].p[0] = x * cb + z1 * sb;
		pm->v[i].p[1] = y1;
		pm->v[i].p[2] = -x * sb + z1 * cb;
		pm->v[i].part = 0xFF;
		if (y1 < lo)
			lo = y1;
	}
	pm->m = *src;
	pm->m.v = pm->v;
	pm->m.t = pm->t;
	/* a console whose shell is glass (the Ports R36S) in the Handheld
	 * color set now; its shadow follows (shelf_shade(): solid or by the
	 * glass's opacity). The colour changes only in Settings, and the
	 * list views are released while another tab is up (views.c): a
	 * change is posed anew when the page is back */
	if (pm->m.nshell) {
		int h = handheld_current();

		x7s_shell(&pm->m, handheld_color(h), handheld_opacity8(h));
	}
	for (k = 0; k < 3; k++) {
		pm->m.bmin[k] = 1e30f;
		pm->m.bmax[k] = -1e30f;
	}
	for (i = 0; i < src->nverts; i++) {
		pm->v[i].p[1] -= lo;
		for (k = 0; k < 3; k++) {
			pm->m.bmin[k] = fminf(pm->m.bmin[k], pm->v[i].p[k]);
			pm->m.bmax[k] = fmaxf(pm->m.bmax[k], pm->v[i].p[k]);
		}
	}
	/* the loop above as a matrix: the lean about x, the turn about y,
	 * then down by lo */
	memset(&pm->pose, 0, sizeof(pm->pose));
	pm->pose.m[0][0] = cb;
	pm->pose.m[0][1] = -sb * sa;
	pm->pose.m[0][2] = sb * ca;
	pm->pose.m[1][1] = ca;
	pm->pose.m[1][2] = sa;
	pm->pose.m[2][0] = -sb;
	pm->pose.m[2][1] = -cb * sa;
	pm->pose.m[2][2] = cb * ca;
	pm->pose.o[1] = -lo;
	return 0;
}

float *shelf_points(const struct shelf_mesh *pm)
{
	float *pts;
	int i;

	if (!pm->v || pm->m.nverts <= 0)
		return NULL;
	pts = take((size_t)pm->m.nverts * 3 * sizeof(float));
	if (!pts)
		return NULL;
	for (i = 0; i < pm->m.nverts; i++) {
		pts[3 * i] = pm->v[i].p[0];
		pts[3 * i + 1] = pm->v[i].p[1];
		pts[3 * i + 2] = pm->v[i].p[2];
	}
	return pts;
}

void shelf_points_free(float *pts)
{
	give(pts);
}

/* ------------------------------------------------------------ the grids */

/* values over the shelf top, texel centres at x0 + (i + .5) * res */
struct grid {
	float x0, z0, res;
	int w, h;
	float *v;
	int bx0, bz0, bx1, bz1;	/* the texels filled since grid_clear() */
};

/* nothing filled yet */
static void grid_unmark(struct grid *g)
{
	g->bx0 = g->bz0 = 1 << 30;
	g->bx1 = g->bz1 = -1;
}

static int grid_new(struct grid *g, float x0, float z0, float x1, float z1,
		    float res)
{
	g->x0 = x0;
	g->z0 = z0;
	g->res = res;
	g->w = (int)ceilf((x1 - x0) / res);
	g->h = (int)ceilf((z1 - z0) / res);
	if (g->w < 2)
		g->w = 2;
	if (g->h < 2)
		g->h = 2;
	g->v = take((size_t)g->w * (size_t)g->h * sizeof(float));
	if (!g->v)
		return -1;
	memset(g->v, 0, (size_t)g->w * (size_t)g->h * sizeof(float));
	grid_unmark(g);
	return 0;
}

/* max-combine val into the texels whose centres are in the triangle */
static void grid_fill(struct grid *g, const float x[3], const float z[3],
		      float val)
{
	float px[3], pz[3], t;
	int i, j, k, m;

	for (k = 0; k < 3; k++) {
		px[k] = (x[k] - g->x0) / g->res - 0.5f;
		pz[k] = (z[k] - g->z0) / g->res - 0.5f;
	}
	/* sorted by z */
	for (k = 0; k < 2; k++)
		for (m = k + 1; m < 3; m++)
			if (pz[m] < pz[k]) {
				t = pz[m]; pz[m] = pz[k]; pz[k] = t;
				t = px[m]; px[m] = px[k]; px[k] = t;
			}
	if (pz[2] - pz[0] < 1e-9f)
		return;
	j = (int)ceilf(pz[0]);
	if (j < 0)
		j = 0;
	for (; j <= (int)floorf(pz[2]) && j < g->h; j++) {
		float fj = (float)j, xl, xr;
		float *row = g->v + (size_t)j * (size_t)g->w;

		xl = px[0] + (px[2] - px[0]) * (fj - pz[0]) / (pz[2] - pz[0]);
		if (fj < pz[1])
			xr = pz[1] - pz[0] > 1e-12f ?
			     px[0] + (px[1] - px[0]) * (fj - pz[0]) /
			     (pz[1] - pz[0]) : px[1];
		else
			xr = pz[2] - pz[1] > 1e-12f ?
			     px[1] + (px[2] - px[1]) * (fj - pz[1]) /
			     (pz[2] - pz[1]) : px[1];
		if (xl > xr) {
			t = xl; xl = xr; xr = t;
		}
		i = (int)ceilf(xl);
		if (i < 0)
			i = 0;
		if (i < g->bx0)
			g->bx0 = i;
		if (j < g->bz0)
			g->bz0 = j;
		if (j > g->bz1)
			g->bz1 = j;
		for (; i <= (int)floorf(xr) && i < g->w; i++) {
			if (row[i] < val)
				row[i] = val;
			if (i > g->bx1)
				g->bx1 = i;
		}
	}
}

static float grid_at(const struct grid *g, float x, float z)
{
	float gx = (x - g->x0) / g->res - 0.5f, gz = (z - g->z0) / g->res -
						      0.5f, fx, fz;
	const float *v;
	int i, j;

	if (!g->v || gx < 0 || gz < 0 || gx >= (float)(g->w - 1) ||
	    gz >= (float)(g->h - 1))
		return 0;
	i = (int)gx;
	j = (int)gz;
	fx = gx - (float)i;
	fz = gz - (float)j;
	v = g->v + (size_t)j * (size_t)g->w + i;
	return (v[0] * (1 - fx) + v[1] * fx) * (1 - fz) +
	       (v[g->w] * (1 - fx) + v[g->w + 1] * fx) * fz;
}

/* one box pass of radius r along rows (step 1) or columns (step w) */
static void box1(const float *in, float *out, int n, int stride, int r)
{
	float s, k = 1.0f / (float)(2 * r + 1);
	int i;

	s = in[0] * (float)(r + 1);
	for (i = 1; i <= r; i++)
		s += in[(size_t)(i < n ? i : n - 1) * (size_t)stride];
	for (i = 0; i < n; i++) {
		int add = i + r + 1 < n ? i + r + 1 : n - 1;
		int sub = i - r > 0 ? i - r : 0;

		out[(size_t)i * (size_t)stride] = s * k;
		s += in[(size_t)add * (size_t)stride] -
		     in[(size_t)sub * (size_t)stride];
	}
}

/* blurred by three box passes (close to a gaussian of sigma r texels) */
static int grid_blur(struct grid *g, int r)
{
	float *tmp;
	int pass, i;

	if (r < 1)
		return 0;
	tmp = take((size_t)g->w * (size_t)g->h * sizeof(float));
	if (!tmp)
		return -1;
	for (pass = 0; pass < 3; pass++) {
		for (i = 0; i < g->h; i++)
			box1(g->v + (size_t)i * (size_t)g->w,
			     tmp + (size_t)i * (size_t)g->w, g->w, 1, r);
		for (i = 0; i < g->w; i++)
			box1(tmp + i, g->v + i, g->h, g->w, r);
	}
	give(tmp);
	return 0;
}

/* ------------------------------------------------------------ the light */

/* render.py's key light and the disc of rays around it that soften the
 * shadow (ledgerender.py light_dirs(7, 16)) */
static void light_dirs(float d[NDIRS][3])
{
	static const float z[3] = { 0, 0, 1 };
	float L[3] = { -0.45f, 0.80f, 0.55f }, t1[3], t2[3];
	float rr = tanf(7.0f * (float)M_PI / 180.0f);
	int k, i;

	norm3(L);
	cross3(L, z, t1);
	norm3(t1);
	cross3(L, t1, t2);
	for (k = 0; k < NDIRS; k++) {
		float r = rr * sqrtf(((float)k + 0.5f) / NDIRS);
		float th = (float)k * 2.399963f;

		for (i = 0; i < 3; i++)
			d[k][i] = L[i] + t1[i] * r * cosf(th) +
				  t2[i] * r * sinf(th);
		norm3(d[k]);
	}
}

/* how dark a triangle's shadow is: solid 1, glass by its opacity (a
 * little darker than it looks), glow none */
static float caster(const struct x7_tri *t)
{
	if (t->flags & X7_TRI_GLOW)
		return 0;
	if (t->flags & X7_TRI_GLASS) {
		float op = (float)X7_TRI_ALPHA(t->flags) / 8.0f * 1.8f;

		return op < 1 ? op : 1;
	}
	return 1;
}

/* every caster projected along d onto the shelf top, into g */
static void project_all(struct grid *g, const struct x7_mesh *const *ms,
			int nm, const float d[3], float ytop)
{
	int m, i, k;

	for (m = 0; m < nm; m++)
		for (i = 0; i < ms[m]->ntris; i++) {
			const struct x7_tri *t = &ms[m]->t[i];
			uint16_t idx[3] = { t->a, t->b, t->c };
			float op = caster(t), x[3], z[3], e1[3], e2[3], nrm[3];
			const float *pa = ms[m]->v[idx[0]].p;
			const float *pb = ms[m]->v[idx[1]].p;
			const float *pc = ms[m]->v[idx[2]].p;

			if (op <= 0)
				continue;
			/* a closed model's shadow is the shadow of its faces
			 * turned to the light (or of those turned away, the
			 * same outline): half the triangles */
			for (k = 0; k < 3; k++) {
				e1[k] = pb[k] - pa[k];
				e2[k] = pc[k] - pa[k];
			}
			cross3(e1, e2, nrm);
			if (nrm[0] * d[0] + nrm[1] * d[1] + nrm[2] * d[2] <= 0)
				continue;
			for (k = 0; k < 3; k++) {
				const float *p = ms[m]->v[idx[k]].p;

				x[k] = p[0] - d[0] * (p[1] - ytop) / d[1];
				z[k] = p[2] - d[2] * (p[1] - ytop) / d[1];
			}
			grid_fill(g, x, z, op);
		}
}

/* the soft shadow and the contact shadow (near and far) of the meshes */
struct shadows {
	struct grid cast, near, far;
	float k;		/* their strength (struct shelf_look's shadow) */
};

static void shadows_free(struct shadows *s)
{
	give(s->cast.v);
	give(s->near.v);
	give(s->far.v);
	memset(s, 0, sizeof(*s));
}

static int shadows_make(const struct shelf *sh, const struct x7_mesh *const *ms,
			int nm, struct shadows *s)
{
	float d[NDIRS][3], lo[3] = { 1e30f, 1e30f, 1e30f },
	      hi[3] = { -1e30f, -1e30f, -1e30f };
	float U = sh->U, x0, x1, z0, z1;
	struct grid one;
	size_t n;
	int m, i, k;

	memset(s, 0, sizeof(*s));
	s->k = sh->look.shadow > 0 ? sh->look.shadow : 1;
	for (m = 0; m < nm; m++)
		for (i = 0; i < ms[m]->nverts; i++)
			for (k = 0; k < 3; k++) {
				float v = ms[m]->v[i].p[k];

				if (v < lo[k])
					lo[k] = v;
				if (v > hi[k])
					hi[k] = v;
			}
	if (lo[0] > hi[0])
		return 0;	/* nothing stands on the shelf */
	/* the shadows fall right and back; the blur reaches 2 U further */
	x0 = lo[0] - 3 * U;
	x1 = hi[0] + 0.6f * (hi[1] - sh->ytop) + 4 * U;
	z0 = lo[2] - 0.75f * (hi[1] - sh->ytop) - 3 * U;
	z1 = hi[2] + 3 * U;
	if (z0 < sh->zb)
		z0 = sh->zb;
	if (z1 > sh->zf)
		z1 = sh->zf;
	if (grid_new(&s->cast, x0, z0, x1, z1, RES * U) ||
	    grid_new(&s->near, x0, z0, x1, z1, RES * U) ||
	    grid_new(&one, x0, z0, x1, z1, RES * U)) {
		shadows_free(s);
		give(one.v);
		return -1;
	}
	n = (size_t)one.w * (size_t)one.h;
	light_dirs(d);
	for (k = 0; k < NDIRS; k++) {
		int r, c;

		/* only the texels this ray's shadow covers: added, then
		 * cleared for the next */
		project_all(&one, ms, nm, d[k], sh->ytop);
		for (r = one.bz0; r <= one.bz1; r++) {
			float *src = one.v + (size_t)r * (size_t)one.w;
			float *dst = s->cast.v + (size_t)r * (size_t)one.w;

			for (c = one.bx0; c <= one.bx1; c++) {
				dst[c] += src[c] * (1.0f / NDIRS);
				src[c] = 0;
			}
		}
		grid_unmark(&one);
	}
	give(one.v);
	/* straight down: the footprint */
	{
		static const float down[3] = { 0, 1, 0 };

		project_all(&s->near, ms, nm, down, sh->ytop);
	}
	s->far = s->near;
	s->far.v = take(n * sizeof(float));
	if (!s->far.v) {
		shadows_free(s);
		return -1;
	}
	memcpy(s->far.v, s->near.v, n * sizeof(float));
	/* ledgerender.py: the cast blurred by 0.09 U, the footprint by
	 * 0.3 U (near) and 1.4 U (far) */
	if (grid_blur(&s->cast, 1) ||
	    grid_blur(&s->near, (int)lroundf(0.30f / RES)) ||
	    grid_blur(&s->far, (int)lroundf(1.4f / RES))) {
		shadows_free(s);
		return -1;
	}
	return 0;
}

/* ------------------------------------------------------------ the picture */

static const uint8_t bayer[4][4] = {
	{ 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
};

/* exp(-t) for t in 0..16, the light pool's falloff by table */
#define EXP_N	512
static float exp_tab[EXP_N + 1];

static float expneg(float t)
{
	float f;
	int i;

	if (!exp_tab[0]) {
		for (i = 0; i <= EXP_N; i++)
			exp_tab[i] = expf(-16.0f * (float)i / EXP_N);
	}
	if (t >= 16)
		return 0;
	f = t * (EXP_N / 16.0f);
	i = (int)f;
	return exp_tab[i] + (exp_tab[i + 1] - exp_tab[i]) * (f - (float)i);
}

/* the light that pools under the model: exp(-dx^2) exp(-dz^2) */
static float pool_x(const struct shelf *sh, float x)
{
	float dx = (x - sh->cx) / (1.4f * sh->wid);

	return expneg(dx * dx);
}

static float pool_z(const struct shelf *sh, float z)
{
	float dz = (z - sh->zc) / (0.8f * sh->wid);

	return expneg(dz * dz);
}

/* the grids reach this z: outside them the shelf is in full light */
static int in_shadow_rows(const struct shadows *s, float z)
{
	const struct grid *g = &s->far;

	return g->v && z >= g->z0 && z <= g->z0 + g->res * (float)g->h;
}

static float shade(const struct shadows *s, float x, float z)
{
	float v;

	if (!s->far.v || x < s->far.x0 ||
	    x > s->far.x0 + s->far.res * (float)s->far.w)
		return 1;
	v = 1 - s->k * (CAST * grid_at(&s->cast, x, z) +
			AO_NEAR * grid_at(&s->near, x, z) +
			AO_FAR * grid_at(&s->far, x, z));
	return v > 0.16f ? v : 0.16f;
}

/* a colour (0..255 each) dithered on frame pixel (x, y) into RGB565 */
static uint16_t dith(const float c[3], int x, int y)
{
	static const float step[3] = { 255.0f / 31, 255.0f / 63, 255.0f / 31 };
	static const int top[3] = { 31, 63, 31 };
	float t = ((float)bayer[y & 3][x & 3] + 0.5f) / 16 - 0.5f;
	int q[3], k;

	for (k = 0; k < 3; k++) {
		q[k] = (int)((c[k] + t * step[k]) / step[k] + 0.5f);
		q[k] = q[k] < 0 ? 0 : q[k] > top[k] ? top[k] : q[k];
	}
	return (uint16_t)(q[0] << 11 | q[1] << 5 | q[2]);
}

/* What a frame row shows of the shelf. The camera has no yaw, so a row
 * meets each of the shelf's planes at one depth: the top at one z, the
 * edge and the front at one y; along the row only x changes, linearly:
 * x = x0 + dx * sx (sx in frame pixels) */
struct row_hit {
	int what;		/* 0 none, 1 top, 2 edge, 3 front */
	float y, z;		/* where it is met */
	float x0, dx;
};

static void row_hit(const struct shelf *sh, float sy, struct row_hit *r)
{
	float p0[3], v0[3], v1[3], d, best = 1e30f, vy, vz;

	ray(sh, 0, sy, p0, v0);
	ray(sh, 1, sy, p0, v1);
	vy = v0[1];
	vz = v0[2];
	r->what = 0;
	/* the top: y = ytop */
	if (fabsf(vy) > 1e-9f) {
		d = (sh->ytop - p0[1]) / vy;
		if (d > 0) {
			float z = p0[2] + d * vz;

			if (z >= sh->zb && z <= sh->zf - sh->ch) {
				best = d;
				r->what = 1;
			}
		}
	}
	/* the rounded edge: y + z = ytop + zf - ch */
	if (fabsf(vy + vz) > 1e-9f) {
		d = (sh->ytop + sh->zf - sh->ch - p0[1] - p0[2]) / (vy + vz);
		if (d > 0 && d < best) {
			float yy = p0[1] + d * vy;

			if (yy >= sh->ytop - sh->ch && yy <= sh->ytop) {
				best = d;
				r->what = 2;
			}
		}
	}
	/* the front: z = zf */
	if (fabsf(vz) > 1e-9f) {
		d = (sh->zf - p0[2]) / vz;
		if (d > 0 && d < best && p0[1] + d * vy <= sh->ytop - sh->ch) {
			best = d;
			r->what = 3;
		}
	}
	if (!r->what)
		return;
	r->y = p0[1] + best * vy;
	r->z = p0[2] + best * vz;
	r->x0 = p0[0] + best * v0[0];
	r->dx = best * (v1[0] - v0[0]);
}

/* one row of the shelf's picture (frame row y); the page colour where
 * the shelf is not */
static void picture_row(const struct shelf *sh, const struct shadows *s,
			int y, float ybot, uint16_t *out, const uint16_t *prev,
			const float win[4])
{
	const uint8_t *col = sh->look.top;
	struct row_hit r;
	float base[3], f0, pz, back, t;
	int i, k, lit;

	row_hit(sh, (float)y + 0.5f, &r);
	if (!r.what) {
		for (i = 0; i < sh->w; i++)
			out[i] = sh->look.page;
		return;
	}
	/* a row the shadows did not reach and do not reach is as it was:
	 * the front, and the top and edge away from the model */
	if (prev && (r.what == 3 ||
		     (r.what == 1 ? r.z : sh->zf - sh->ch) < win[2] ||
		     (r.what == 1 ? r.z : sh->zf - sh->ch) > win[3])) {
		memcpy(out, prev, (size_t)sh->w * sizeof(*out));
		return;
	}
	if (r.what == 1) {
		back = (sh->zf - r.z) / (sh->zf - sh->zb);
		back = back < 0 ? 0 : back > 1 ? 1 : back;
		f0 = 1 - 0.10f * back;
		pz = pool_z(sh, r.z);
		lit = in_shadow_rows(s, r.z);
		for (k = 0; k < 3; k++)
			base[k] = col[k];
	} else if (r.what == 2) {
		f0 = 1;
		pz = pool_z(sh, sh->zf);
		r.z = sh->zf - sh->ch;	/* its shadow is the top's front's */
		lit = in_shadow_rows(s, r.z);
		for (k = 0; k < 3; k++)
			base[k] = col[k] + (255 - col[k]) * sh->look.edge_lift;
	} else {
		/* the front: a little darker lower down */
		t = (sh->ytop - sh->ch - r.y) / (sh->ytop - sh->ch - ybot);
		t = t < 0 ? 0 : t > 1 ? 1 : t;
		f0 = 1 - 0.12f * t;
		pz = pool_z(sh, sh->zf);
		lit = 0;
		for (k = 0; k < 3; k++)
			base[k] = col[k] * sh->look.face;
	}
	for (i = 0; i < sh->w; i++) {
		float x = r.x0 + r.dx * ((float)(sh->x0 + i) + 0.5f);
		float p, f, c[3];

		if (prev && (x < win[0] || x > win[1])) {
			out[i] = prev[i];
			continue;
		}
		p = pool_x(sh, x) * pz;

		if (r.what == 1)
			f = (0.90f + 0.10f * p) * f0;
		else if (r.what == 2)
			f = 0.88f + 0.12f * p;
		else
			f = (0.92f + 0.08f * p) * f0;
		if (lit)
			f *= shade(s, x, r.z);
		for (k = 0; k < 3; k++)
			c[k] = base[k] * f;
		out[i] = dith(c, sh->x0 + i, y);
	}
}

/* light and shadow on the top, for ink printed on it */
static float top_light(const struct shelf *sh, const struct shadows *s,
		       float x, float z)
{
	float back = (sh->zf - z) / (sh->zf - sh->zb);

	back = back < 0 ? 0 : back > 1 ? 1 : back;
	return (0.90f + 0.10f * pool_x(sh, x) * pool_z(sh, z)) *
	       (1 - 0.10f * back) * shade(s, x, z);
}

/* ------------------------------------------------------------ the legend */

/* the canvas at (tx, ty), bilinear, premultiplied, added into out */
static void canvas_add(const struct shelf_canvas *cv, float tx, float ty,
		       float out[4])
{
	float gx = tx - 0.5f, gy = ty - 0.5f, fx, fy;
	int i = (int)floorf(gx), j = (int)floorf(gy), a, b, k;

	fx = gx - (float)i;
	fy = gy - (float)j;
	for (b = 0; b < 2; b++) {
		if (j + b < 0 || j + b >= cv->h)
			continue;
		for (a = 0; a < 2; a++) {
			float wt = (a ? fx : 1 - fx) * (b ? fy : 1 - fy);
			const uint8_t *p;

			if (wt <= 0 || i + a < 0 || i + a >= cv->w)
				continue;
			p = cv->px + ((size_t)(j + b) * (size_t)cv->w +
				      (size_t)(i + a)) * 4;
			if (!p[3])
				continue;
			for (k = 0; k < 4; k++)
				out[k] += (float)p[k] * wt;
		}
	}
}

/* the legend's screen bounds and its layer (kept while the canvas keeps
 * its size); 0 ok */
static int legend_alloc(struct shelf *sh, const struct shelf_canvas *cv)
{
	float hw = (float)cv->w / 2 / sh->ppc;
	float zn = sh->zl + (float)cv->h * STRETCH / sh->ppc;
	float xs[4], ys[4], mnx = 1e30f, mxx = -1e30f, mny = 1e30f,
	      mxy = -1e30f;
	int k;

	screen(sh, sh->cx - hw, sh->ytop, sh->zl, &xs[0], &ys[0]);
	screen(sh, sh->cx + hw, sh->ytop, sh->zl, &xs[1], &ys[1]);
	screen(sh, sh->cx - hw, sh->ytop, zn, &xs[2], &ys[2]);
	screen(sh, sh->cx + hw, sh->ytop, zn, &xs[3], &ys[3]);
	for (k = 0; k < 4; k++) {
		mnx = fminf(mnx, xs[k] * 2);
		mxx = fmaxf(mxx, xs[k] * 2);
		mny = fminf(mny, ys[k] * 2);
		mxy = fmaxf(mxy, ys[k] * 2);
	}
	sh->leg_x0 = (int)mnx - 1;
	if (sh->leg_x0 < 2 * sh->x0)
		sh->leg_x0 = 2 * sh->x0;
	sh->leg_w = (int)mxx + 2 - sh->leg_x0;
	if (sh->leg_x0 + sh->leg_w > 2 * (sh->x0 + sh->w))
		sh->leg_w = 2 * (sh->x0 + sh->w) - sh->leg_x0;
	sh->leg_y0 = (int)mny - 1;
	if (sh->leg_y0 < 2 * sh->y0)
		sh->leg_y0 = 2 * sh->y0;
	sh->leg_y1 = (int)mxy + 2;
	if (sh->leg_y1 > 480)
		sh->leg_y1 = 480;
	if (sh->leg_w <= 0 || sh->leg_y1 <= sh->leg_y0)
		return -1;
	if (sh->leg_col)
		return 0;
	sh->leg_col = take((size_t)sh->leg_w *
			   (size_t)(sh->leg_y1 - sh->leg_y0) * 2);
	sh->leg_a = take((size_t)sh->leg_w * (size_t)(sh->leg_y1 - sh->leg_y0));
	if (!sh->leg_col || !sh->leg_a) {
		give(sh->leg_col);
		give(sh->leg_a);
		sh->leg_col = NULL;
		sh->leg_a = NULL;
		return -1;
	}
	return 0;
}

/* the screen rectangle (inside the layer) a canvas rectangle lies on */
static void legend_rect(const struct shelf *sh, const struct shelf_canvas *cv,
			const int r[4], int out[4])
{
	float xs, ys, mnx = 1e30f, mxx = -1e30f, mny = 1e30f, mxy = -1e30f;
	int k;

	for (k = 0; k < 4; k++) {
		float u = (float)(r[0] + (k & 1) * r[2]);
		float v = (float)(r[1] + (k >> 1) * r[3]);

		screen(sh, sh->cx + (u - (float)cv->w / 2) / sh->ppc, sh->ytop,
		       sh->zl + v * STRETCH / sh->ppc, &xs, &ys);
		mnx = fminf(mnx, xs * 2);
		mxx = fmaxf(mxx, xs * 2);
		mny = fminf(mny, ys * 2);
		mxy = fmaxf(mxy, ys * 2);
	}
	out[0] = (int)mnx - 2;
	out[1] = (int)mny - 2;
	out[2] = (int)mxx + 3;
	out[3] = (int)mxy + 3;
	if (out[0] < sh->leg_x0)
		out[0] = sh->leg_x0;
	if (out[2] > sh->leg_x0 + sh->leg_w)
		out[2] = sh->leg_x0 + sh->leg_w;
	if (out[1] < sh->leg_y0)
		out[1] = sh->leg_y0;
	if (out[3] > sh->leg_y1)
		out[3] = sh->leg_y1;
}

/* the legend's screen pixels X0..X1, Y0..Y1 laid again */
static void legend_lay(struct shelf *sh, const struct shadows *s,
		       const struct shelf_canvas *cv, int X0, int Y0, int X1,
		       int Y1)
{
	int k, X, Y;

	for (Y = Y0; Y < Y1; Y++)
		memset(sh->leg_a + (size_t)(Y - sh->leg_y0) * (size_t)sh->leg_w +
		       (size_t)(X0 - sh->leg_x0), 0, (size_t)(X1 - X0));
	for (Y = Y0; Y < Y1; Y++) {
		struct row_hit r[2], rc;
		float v[2], uc0[2], ud[2];
		int j, any = 0;

		/* 2 x 2 samples a screen pixel: two sub-rows, each at one
		 * canvas row, the canvas column linear along them */
		for (j = 0; j < 2; j++) {
			row_hit(sh, ((float)Y + ((float)j + 0.5f) / 2) / 2,
				&r[j]);
			v[j] = (r[j].z - sh->zl) * sh->ppc / STRETCH;
			if (r[j].what != 1 || v[j] < -1 ||
			    v[j] > (float)cv->h + 1) {
				r[j].what = 0;
				continue;
			}
			uc0[j] = (r[j].x0 - sh->cx) * sh->ppc +
				 (float)cv->w / 2;
			ud[j] = r[j].dx * sh->ppc;
			any = 1;
		}
		if (!any)
			continue;
		row_hit(sh, ((float)Y + 0.5f) / 2, &rc);
		for (X = X0; X < X1; X++) {
			size_t o = (size_t)(Y - sh->leg_y0) *
				   (size_t)sh->leg_w + (size_t)(X - sh->leg_x0);
			float acc[4] = { 0, 0, 0, 0 }, a, f;
			int i;

			for (j = 0; j < 2; j++) {
				if (!r[j].what)
					continue;
				for (i = 0; i < 2; i++) {
					float sx = ((float)X + ((float)i + 0.5f) /
						    2) / 2;

					canvas_add(cv, uc0[j] + ud[j] * sx, v[j],
						   acc);
				}
			}
			a = acc[3] / 4;
			if (a < 0.5f)
				continue;
			f = rc.what == 1 ? top_light(sh, s, rc.x0 + rc.dx *
						     ((float)X + 0.5f) / 2,
						     rc.z) : 1;
			/* the ink, unpremultiplied, in the shelf's light */
			for (k = 0; k < 3; k++) {
				acc[k] = acc[k] / 4 * 255 / a * f;
				if (acc[k] > 255)
					acc[k] = 255;
			}
			sh->leg_a[o] = (uint8_t)(a + 0.5f);
			sh->leg_col[o] = RGB((int)acc[0], (int)acc[1],
					     (int)acc[2]);
		}
	}
}

/* ---------------------------------------------- a ledge with an end */

/* the face of a ledge with an end a frame pixel shows: 0 none, 1 the
 * top, 2 the bevel along the top's front edge (its highlight), 3 the
 * front, 4 the end; *x, *y, *z where */
static int end_hit(const struct shelf *sh, float sx, float sy, float *x,
		   float *y, float *z)
{
	float p0[3], v[3], best = 1e30f, d, X, Y, Z, k = end_k(sh), den;
	int what = 0;

	ray(sh, sx, sy, p0, v);
	/* a mirrored ledge: the ray reflected into the design (the end at
	 * the left); the point it meets is the world's again below */
	if (sh->look.end_right) {
		p0[0] = 2 * sh->mx - p0[0];
		v[0] = -v[0];
	}
#define AT(dd)	(X = p0[0] + (dd) * v[0], Y = p0[1] + (dd) * v[1], \
		 Z = p0[2] + (dd) * v[2])
#define IN()	(X - sh->slant * Z >= k)
	if (v[1] < -1e-9f) {
		d = (sh->ytop - p0[1]) / v[1];
		AT(d);
		if (d > 0 && IN() && Z >= sh->zb && Z <= sh->zf - sh->ch) {
			best = d;
			what = 1;
		}
	}
	if (fabsf(v[1] + v[2]) > 1e-9f) {
		d = (sh->ytop + sh->zf - sh->ch - p0[1] - p0[2]) / (v[1] + v[2]);
		AT(d);
		if (d > 0 && d < best && IN() && Y >= sh->ytop - sh->ch &&
		    Y <= sh->ytop) {
			best = d;
			what = 2;
		}
	}
	if (fabsf(v[2]) > 1e-9f) {
		d = (sh->zf - p0[2]) / v[2];
		AT(d);
		if (d > 0 && d < best && IN() && Y <= sh->ytop - sh->ch) {
			best = d;
			what = 3;
		}
	}
	/* the end, its outline following the bevel at the top front corner */
	den = v[0] - sh->slant * v[2];
	if (p0[0] - sh->slant * p0[2] < k && fabsf(den) > 1e-9f) {
		d = (k - p0[0] + sh->slant * p0[2]) / den;
		AT(d);
		if (d > 0 && d < best && Y <= sh->ytop && Z >= sh->zb &&
		    Z <= sh->zf && Y + Z <= sh->ytop + sh->zf - sh->ch + 1e-4f) {
			best = d;
			what = 4;
		}
	}
#undef IN
#undef AT
	if (what) {
		*x = wx(sh, p0[0] + best * v[0]);
		*y = p0[1] + best * v[1];
		*z = p0[2] + best * v[2];
	}
	return what;
}

/* The whole picture of a ledge with an end: its top lit as the ledge's
 * (with the model's shadows), the bright bevel along the top's front
 * edge, the front a little darker lower down, the end a little darker
 * than the front; the page elsewhere. Every pixel is traced to the face
 * it shows: done once, when the scene is built. */
static void end_picture(const struct shelf *sh, const struct shadows *s,
			uint16_t *pic)
{
	const uint8_t *col = sh->look.top;
	int rows = 240 - sh->y0, w = sh->w, i, j, k;
	float fh = sh->ytop - sh->ch - sh->ybot;

	for (j = 0; j < rows; j++) {
		int fy = sh->y0 + j;

		for (i = 0; i < w; i++) {
			float x, y, z, c[3], base[3], f, t, p;
			int fx = sh->x0 + i;
			int what = end_hit(sh, (float)fx + 0.5f, (float)fy + 0.5f,
					   &x, &y, &z);

			if (!what) {
				pic[(size_t)j * w + i] = sh->look.page;
				continue;
			}
			p = pool_x(sh, x);
			t = fh > 0 ? (sh->ytop - sh->ch - y) / fh : 0;
			t = t < 0 ? 0 : t > 1 ? 1 : t;
			for (k = 0; k < 3; k++)
				base[k] = col[k];
			switch (what) {
			case 1: {
				float back = (sh->zf - z) / (sh->zf - sh->zb);

				back = back < 0 ? 0 : back > 1 ? 1 : back;
				f = (0.90f + 0.10f * p * pool_z(sh, z)) *
				    (1 - 0.10f * back) * shade(s, x, z);
				break;
			}
			case 2:
				for (k = 0; k < 3; k++)
					base[k] = col[k] + (255 - col[k]) *
						  sh->look.edge_lift;
				f = 0.94f + 0.06f * p;
				break;
			case 3:
				for (k = 0; k < 3; k++)
					base[k] = col[k] * sh->look.face;
				f = (0.92f + 0.08f * p) * (1 - 0.12f * t);
				break;
			default:
				for (k = 0; k < 3; k++)
					base[k] = col[k] * sh->look.face *
						  END_SHADE;
				/* a little darker further back */
				f = (1 - 0.06f * (sh->zf - z) /
					 (sh->zf - sh->zb)) * (1 - 0.12f * t);
				break;
			}
			for (k = 0; k < 3; k++)
				c[k] = base[k] * f;
			pic[(size_t)j * w + i] = dith(c, fx, fy);
		}
	}
}

/* ------------------------------------------------------------ building */

int shelf_build(struct shelf *sh, const struct x7_mesh *const *meshes,
		int nmeshes, const struct shelf_canvas *legend,
		const int (*redo)[4], int nredo)
{
	int rows = 240 - sh->y0, y, i, next = sh->pic[0] ? !sh->cur : 0;
	const uint16_t *prev = sh->pic[0] ? sh->pic[sh->cur] : NULL;
	struct shadows s;
	float ybot, p0[3], v[3], win[4], now[4] = { 1, 0, 0, 0 };
	static const float fwd[3] = { 0, 0, 1 };
	uint16_t *pic;

	if (rows <= 0)
		return -1;
	PF(shelf_builds, 1);
	if (!sh->pic[next]) {
		sh->pic[next] = take((size_t)sh->w * (size_t)rows * 2);
		if (!sh->pic[next])
			return -1;
	}
	T_MARK(t0);
	if (shadows_make(sh, meshes, nmeshes, &s))
		return -1;
	T_MARK(t1);
	/* where the shadows reach now, and with what they reached before
	 * where the picture changes */
	if (s.far.v) {
		now[0] = s.far.x0;
		now[1] = s.far.x0 + s.far.res * (float)s.far.w;
		now[2] = s.far.z0;
		now[3] = s.far.z0 + s.far.res * (float)s.far.h;
	}
	memcpy(win, now, sizeof(win));
	if (prev && sh->win[1] >= sh->win[0]) {
		if (win[1] < win[0]) {
			memcpy(win, sh->win, sizeof(win));
		} else {
			win[0] = fminf(win[0], sh->win[0]);
			win[1] = fmaxf(win[1], sh->win[1]);
			win[2] = fminf(win[2], sh->win[2]);
			win[3] = fmaxf(win[3], sh->win[3]);
		}
	}
	/* how far down the front face the frame reaches */
	ray(sh, (float)sh->x0 + (float)sh->w / 2, 239.5f, p0, v);
	ybot = hit(p0, v, fwd, sh->zf);
	ybot = ybot > 0 ? p0[1] + ybot * v[1] : sh->ytop - 10 * sh->U;
	pic = sh->pic[next];
	if (sh->look.end)
		end_picture(sh, &s, pic);
	for (y = 0; y < rows; y++) {
		uint16_t *row = pic + (size_t)y * (size_t)sh->w;

		if (!sh->look.end)
			picture_row(sh, &s, sh->y0 + y, ybot, row,
				    prev ? prev + (size_t)y * (size_t)sh->w :
				    NULL, win);
		sh->rowdiff[sh->y0 + y] = !prev ||
			memcmp(row, prev + (size_t)y * (size_t)sh->w,
			       (size_t)sh->w * sizeof(*row)) != 0;
	}
	T_MARK(t2);
	if (!legend || !legend->px || sh->ppc <= 0) {
		give(sh->leg_col);
		give(sh->leg_a);
		sh->leg_col = NULL;
		sh->leg_a = NULL;
	} else if (!redo || !sh->leg_col) {
		if (!legend_alloc(sh, legend))
			legend_lay(sh, &s, legend, sh->leg_x0, sh->leg_y0,
				   sh->leg_x0 + sh->leg_w, sh->leg_y1);
	} else {
		/* only where the legend changed (a pick moves its pill) */
		for (i = 0; i < nredo; i++) {
			int r[4];

			legend_rect(sh, legend, redo[i], r);
			if (r[2] > r[0] && r[3] > r[1])
				legend_lay(sh, &s, legend, r[0], r[1], r[2],
					   r[3]);
		}
	}
	memcpy(sh->win, now, sizeof(now));
	shadows_free(&s);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: shelf build shadows=%ld picture=%ld legend=%ld "
		"us\n", t1 - t0, t2 - t1, us_now() - t2);
#endif
	sh->cur = next;
	return 0;
}

/* ------------------------------------------------------------ drawing */

static uint16_t mix565(uint16_t a, uint16_t b, int t)	/* t of 256: b */
{
	int r = (((a >> 11) & 31) * (256 - t) + ((b >> 11) & 31) * t) >> 8;
	int g = (((a >> 5) & 63) * (256 - t) + ((b >> 5) & 63) * t) >> 8;
	int bl = ((a & 31) * (256 - t) + (b & 31) * t) >> 8;

	return (uint16_t)(r << 11 | g << 5 | bl);
}

void shelf_draw(struct shelf *sh, float mix, struct r3d_item *items,
		int nitems)
{
	const uint16_t *now = sh->pic[sh->cur], *was = sh->pic[!sh->cur];
	int t = (int)(mix * 256), x, y, i;

	if (t >= 256 || !was)
		was = NULL;
	if (t < 0)
		t = 0;
	for (y = sh->y0; y < 240; y++) {
		uint16_t *row = gfx_lo[y];
		size_t o = (size_t)(y - sh->y0) * (size_t)sh->w;

		for (x = 0; x < 320; x++) {
			if (x < sh->x0 || x >= sh->x0 + sh->w || !now)
				row[x] = sh->look.page;
			else if (was && sh->rowdiff[y])
				row[x] = mix565(was[o + (size_t)(x - sh->x0)],
						now[o + (size_t)(x - sh->x0)],
						t);
			else
				row[x] = now[o + (size_t)(x - sh->x0)];
		}
		memset(gfx_zb[y], 0, 320 * sizeof(float));
	}
	for (i = 0; i < nitems; i++)
		r3d_draw(&items[i], sh->y0, 240);
	r3d_flush_glass();
	if (r3d_glow_pending())
		r3d_glow_halo(0);	/* no glow on a shelf model */
	gfx_double_rows(sh->y0, 240);
	if (!sh->leg_col)
		return;
	for (y = sh->leg_y0; y < sh->leg_y1; y++) {
		uint16_t *row = gfx_hi[y];
		const float *zrow = gfx_zb[y >> 1];
		size_t o = (size_t)(y - sh->leg_y0) * (size_t)sh->leg_w;

		for (x = 0; x < sh->leg_w; x++) {
			int a = sh->leg_a[o + (size_t)x], X = sh->leg_x0 + x;

			/* a model in front of the shelf hides the ink */
			if (!a || zrow[X >> 1] != 0)
				continue;
			row[X] = mix565(row[X], sh->leg_col[o + (size_t)x],
					a + (a >> 7));
		}
	}
}

void shelf_draw_lo(struct shelf *sh, struct r3d_item *items, int nitems)
{
	const uint16_t *now = sh->pic[sh->cur];
	int y, i;

	for (y = sh->y0; y < 240; y++) {
		uint16_t *row = gfx_lo[y] + sh->x0;
		int x;

		if (now) {
			memcpy(row, now + (size_t)(y - sh->y0) * (size_t)sh->w,
			       (size_t)sh->w * sizeof(*row));
		} else {
			for (x = 0; x < sh->w; x++)
				row[x] = sh->look.page;
		}
		memset(gfx_zb[y] + sh->x0, 0, (size_t)sh->w * sizeof(float));
	}
	for (i = 0; i < nitems; i++)
		r3d_draw(&items[i], sh->y0, 240);
	r3d_flush_glass();
	if (r3d_glow_pending())
		r3d_glow_halo(0);	/* no glow on a shelf model */
}

void shelf_draw_lo_rect(struct shelf *sh, struct r3d_item *items, int nitems,
			int dx, int dy, int cut_dy, int y0, int y1, int iy0,
			int iy1, float mix, int x0, int x1)
{
	const uint16_t *now = sh->pic[sh->cur], *was = sh->pic[!sh->cur];
	int t = (int)(mix * 256);
	int cut = sh->look.end ? sh->look.end_cut : 240, page_cut;
	int y, i;

	x0 = x0 < 0 ? 0 : x0;
	x1 = x1 > 320 ? 320 : x1;
	y0 = y0 < 0 ? 0 : y0;
	y1 = y1 > 240 ? 240 : y1;
	if (t >= 256 || !was)
		was = NULL;
	t = t < 0 ? 0 : t;
	/* where the page covers the ledge this frame: a page moving up takes
	 * it along, a ledge that only changes its height does not; never
	 * lower than always (a page going down leaves through it, as its
	 * rows leave through the list's bottom) */
	page_cut = cut + (cut_dy < 0 ? cut_dy : 0);
	for (y = y0; y < y1 && x0 < x1; y++) {
		uint16_t *row = gfx_lo[y];
		const uint16_t *src = NULL, *old = NULL;
		int ys = y - dy, x;

		PF(shelf_px, x1 - x0);
		/* the page covers the ledge from the cut down; above its
		 * picture is the page; a ledge moved up has its front go on
		 * below where the picture's front stops (rows of the same
		 * dither phase) */
		if (now && y < page_cut && ys >= sh->y0) {
			if (ys >= cut)
				ys = cut - 4 + ((ys - cut) & 3);
			if (ys >= sh->y0) {
				size_t o = (size_t)(ys - sh->y0) * (size_t)sh->w;

				src = now + o;
				/* the picture before, blended in where the
				 * two differ */
				if (was && sh->rowdiff[ys])
					old = was + o;
			}
		}
		for (x = x0; x < x1; x++) {
			int sx = x - sh->x0 - dx;

			if (!src || sx < 0 || sx >= sh->w)
				row[x] = sh->look.page;
			else if (old)
				row[x] = mix565(old[sx], src[sx], t);
			else
				row[x] = src[sx];
		}
		memset(gfx_zb[y] + x0, 0, (size_t)(x1 - x0) * sizeof(float));
	}
	for (i = 0; i < nitems; i++)
		r3d_draw(&items[i], iy0, iy1);
	r3d_flush_glass();
	if (r3d_glow_pending())
		r3d_glow_halo(0);	/* no glow on a shelf model */
}

void shelf_draw_lo_at(struct shelf *sh, struct r3d_item *items, int nitems,
		      int dx, int dy, int cut_dy, int y0, int y1, int iy0,
		      int iy1, float mix)
{
	int c0 = sh->x0 + (dx < 0 ? dx : 0), c1 = sh->x0 + sh->w +
						 (dx > 0 ? dx : 0);

	c0 = c0 < 0 ? 0 : c0;
	c1 = c1 > 320 ? 320 : c1;
	shelf_draw_lo_rect(sh, items, nitems, dx, dy, cut_dy, y0, y1, iy0,
			   iy1, mix, c0, c1);
}

int shelf_setup_room(struct shelf *sh, const float *pts, int n, float pitch,
		     float fill, int x0, int y0, int w,
		     const struct shelf_look *look, int panel_max)
{
	int k, rc = -1;

	/* the front's top moves down with the model's height on the screen,
	 * which goes with fill: a model too tall is made as much smaller as
	 * the front is too low (twice: the camera's fit is not linear) */
	for (k = 0; k < 3; k++) {
		int over, span;

		rc = shelf_setup(sh, pts, n, pitch, fill, x0, y0, w, 0, 0, look);
		if (rc < 0)
			return rc;
		over = sh->panel_top - panel_max;
		span = sh->panel_top - 2 * (y0 + 4);
		if (over <= 0 || span <= over)
			break;
		fill *= (float)(span - over) / (float)span;
	}
	return rc;
}

void shelf_free(struct shelf *sh)
{
	give(sh->pic[0]);
	give(sh->pic[1]);
	give(sh->leg_col);
	give(sh->leg_a);
	sh->pic[0] = sh->pic[1] = NULL;
	sh->leg_col = NULL;
	sh->leg_a = NULL;
}

/* ------------------------------------------------------------ canvases */

int shelf_canvas_make(struct shelf_canvas *cv, int w, int h,
		      void (*draw)(void *ctx), void *ctx)
{
	uint16_t (*save_hi)[640] = gfx_hi, *pass[2];
	int c[4], k, x, y;

	cv->w = w;
	cv->h = h;
	cv->px = NULL;
	if (w <= 0 || w > 640 || h <= 0 || h > 480)
		return -1;
	pass[0] = take((size_t)640 * (size_t)h * 2);
	pass[1] = take((size_t)640 * (size_t)h * 2);
	cv->px = take((size_t)w * (size_t)h * 4);
	if (!pass[0] || !pass[1] || !cv->px) {
		give(pass[0]);
		give(pass[1]);
		give(cv->px);
		cv->px = NULL;
		return -1;
	}
	gfx_get_clip(&c[0], &c[1], &c[2], &c[3]);
	/* drawn on black, then on white: what differs is the coverage */
	for (k = 0; k < 2; k++) {
		memset(pass[k], k ? 0xff : 0, (size_t)640 * (size_t)h * 2);
		gfx_hi = (uint16_t (*)[640])pass[k];
		gfx_set_clip(0, 0, 640, h);
		draw(ctx);
	}
	gfx_hi = save_hi;
	gfx_set_clip(c[0], c[1], c[2], c[3]);
	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++) {
			uint16_t b = pass[0][(size_t)y * 640 + (size_t)x];
			uint16_t wh = pass[1][(size_t)y * 640 + (size_t)x];
			int bc[3] = { (b >> 11) * 255 / 31,
				      ((b >> 5) & 63) * 255 / 63,
				      (b & 31) * 255 / 31 };
			int wc[3] = { (wh >> 11) * 255 / 31,
				      ((wh >> 5) & 63) * 255 / 63,
				      (wh & 31) * 255 / 31 };
			int a = 255 - ((wc[0] - bc[0]) + (wc[1] - bc[1]) +
				       (wc[2] - bc[2])) / 3;
			uint8_t *p = cv->px + ((size_t)y * (size_t)w +
					       (size_t)x) * 4;

			if (a < 5)
				a = 0;
			a = a > 255 ? 255 : a;
			/* on black the colour is already premultiplied */
			p[0] = (uint8_t)(bc[0] < a ? bc[0] : a);
			p[1] = (uint8_t)(bc[1] < a ? bc[1] : a);
			p[2] = (uint8_t)(bc[2] < a ? bc[2] : a);
			p[3] = (uint8_t)a;
			if (!a)
				p[0] = p[1] = p[2] = 0;
		}
	give(pass[0]);
	give(pass[1]);
	return 0;
}

void shelf_canvas_free(struct shelf_canvas *cv)
{
	give(cv->px);
	cv->px = NULL;
}
