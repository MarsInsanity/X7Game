// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * foldermodel - loading the folder (folder.x7f, tools/frontend/mkmodels.py)
 * and placing a game's media in its pocket: an exact port of
 * tools/models/folder.py place(). See foldermodel.h.
 *
 * The file is read whole (binreader.c, with a ceiling on its size) and
 * parsed by the shared checked reader; the mesh record is bin_mesh(). A
 * bad file is refused.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "binreader.h"
#include "foldermodel.h"

#define X7F_MAX_VERTS	4096
#define X7F_MAX_TRIS	512
#define X7F_MAX_FILE	(256u << 10)
#define X7F_MIN_FILE	96

void x7f_free(struct x7_folder *f)
{
	free(f->mesh.v);
	free(f->mesh.t);
	memset(f, 0, sizeof(*f));
}

static int finite3(const float *p)
{
	return isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2]);
}

int x7f_load(const char *path, struct x7_folder *f)
{
	struct bin_reader r;
	size_t len;
	uint8_t *buf;
	uint32_t magic, version, na, nbare;
	int i, k;

	memset(f, 0, sizeof(*f));
	buf = bin_whole_file(path, X7F_MAX_FILE, &len);
	if (!buf)
		return -1;
	if (len < X7F_MIN_FILE)
		goto fail;
	bin_init(&r, buf, len);
	magic = bin_u32(&r);
	version = bin_u32(&r);
	if (bin_err(&r) || magic != 0x31463758 /* "X7F1" little-endian */ ||
	    version != 1)
		goto fail;
	f->view_yaw = bin_f32(&r);
	f->view_pitch = bin_f32(&r);
	f->box_w = bin_f32(&r);
	f->box_h = bin_f32(&r);
	f->depth_max = bin_f32(&r);
	f->back = bin_f32(&r);
	f->gap = bin_f32(&r);
	f->sink = bin_f32(&r);
	na = bin_u32(&r);
	if (bin_err(&r) || na == 0 || na > X7F_MAX_ACCENT ||
	    !(f->box_w > 0) || !(f->box_h > 0) || !(f->depth_max > 0) ||
	    !isfinite(f->back) || !isfinite(f->gap) || !isfinite(f->sink) ||
	    !isfinite(f->view_yaw) || !isfinite(f->view_pitch))
		goto fail;
	f->naccent = (int)na;
	for (i = 0; i < f->naccent; i++) {
		f->accent[i].l = bin_f32(&r);
		f->accent[i].s = bin_f32(&r);
		if (!(f->accent[i].l >= 0 && f->accent[i].l <= 1) ||
		    !(f->accent[i].s >= 0 && f->accent[i].s <= 8))
			goto fail;
	}
	for (i = 0; i < X7F_MAX_GAMES; i++)
		for (k = 0; k <= i; k++) {
			f->slot[i][k].x = bin_f32(&r);
			f->slot[i][k].top = bin_f32(&r);
			f->slot[i][k].roll = bin_f32(&r);
			if (!finite3(&f->slot[i][k].x))
				goto fail;
		}
	nbare = bin_u32(&r);
	if (bin_err(&r) ||
	    bin_mesh(&r, &f->mesh, X7F_MAX_VERTS, X7F_MAX_TRIS, 0) ||
	    bin_err(&r) || nbare == 0 || nbare > (uint32_t)f->mesh.ntris)
		goto fail;
	/* the papers (an "empty" group) are the last triangles, and only
	 * they; every accent index is one the file declared */
	for (i = 0; i < f->mesh.ntris; i++) {
		const struct x7_tri *t = &f->mesh.t[i];

		if ((t->group & X7F_G_ACCENT) > f->naccent ||
		    (t->group & ~(X7F_G_EMPTY | X7F_G_ACCENT)) ||
		    !!(t->group & X7F_G_EMPTY) != (i >= (int)nbare) ||
		    (t->flags & ~X7_TRI_SHELL))
			goto fail;
	}
	f->nbare = (int)nbare;
	f->color_key = -1;
	f->bare = f->mesh;
	f->bare.ntris = f->nbare;
	free(buf);
	return 0;
fail:
	free(buf);
	free(f->mesh.v);
	free(f->mesh.t);
	memset(f, 0, sizeof(*f));
	return -1;
}

void x7f_colors(struct x7_folder *f, const uint16_t col[X7F_MAX_ACCENT],
		int key)
{
	int i;

	f->color_key = key;
	for (i = 0; i < f->mesh.ntris; i++) {
		int a = f->mesh.t[i].group & X7F_G_ACCENT;

		if (a)
			f->mesh.t[i].color = col[a - 1];
	}
}

const struct x7_mesh *x7f_mesh(const struct x7_folder *f, int n)
{
	return n > 0 ? &f->bare : &f->mesh;
}

/* one media mesh: stood up and fitted as folder.py place() does, its
 * placement for the slot at depth zback as a transform of the mesh's own
 * points; *front gets the z of its front */
static int place_one(const struct x7_folder *f, const struct x7_mesh *m,
		     int n, int i, float zback, struct r3d_pre *pre,
		     float *front)
{
	const float *lo = m->bmin, *hi = m->bmax;
	float dx = hi[0] - lo[0], dy = hi[1] - lo[1], dz = hi[2] - lo[2];
	int up = dz > dy;		/* deeper than tall: lying flat */
	float w = dx, h = up ? dz : dy, d = up ? dy : dz;
	float s, sz, bottom, cx, ang, c, sn, top, roll;

	if (m->nverts == 0 || !(w > 0) || !(h > 0) || !(d >= 0))
		return -1;
	s = f->box_w / w < f->box_h / h ? f->box_w / w : f->box_h / h;
	sz = s;
	if (d > 0 && f->depth_max / d < s)
		sz = f->depth_max / d;
	top = f->slot[n - 1][i].top;
	bottom = top - h * s;
	if (bottom > f->sink)
		bottom = f->sink;
	roll = f->slot[n - 1][i].roll;
	ang = roll * (float)M_PI / 180.0f;
	c = cosf(ang);
	sn = sinf(ang);
	cx = (hi[0] + lo[0]) * 0.5f;
	memset(pre, 0, sizeof(*pre));
	if (!up) {
		/* (x, y, z) -> the slot: x' = x, y' = y, z' = z */
		pre->m[0][0] = c * s;
		pre->m[0][1] = -sn * s;
		pre->m[1][0] = sn * s;
		pre->m[1][1] = c * s;
		pre->m[2][2] = sz;
		pre->o[0] = f->slot[n - 1][i].x - c * s * cx + sn * s * lo[1];
		pre->o[1] = bottom - sn * s * cx - c * s * lo[1];
		pre->o[2] = zback - sz * lo[2];
	} else {
		/* stood on its far end: (x, y, z) -> (-x, z, y) first */
		pre->m[0][0] = -c * s;
		pre->m[0][2] = -sn * s;
		pre->m[1][0] = -sn * s;
		pre->m[1][2] = c * s;
		pre->m[2][1] = sz;
		pre->o[0] = f->slot[n - 1][i].x + c * s * cx + sn * s * lo[2];
		pre->o[1] = bottom + sn * s * cx - c * s * lo[2];
		pre->o[2] = zback - sz * lo[1];
	}
	*front = zback + d * sz;
	return 0;
}

void x7f_compose(const struct r3d_pre *a, const struct r3d_pre *b,
		 struct r3d_pre *out)
{
	struct r3d_pre t;
	int i, j, k;

	for (i = 0; i < 3; i++) {
		for (j = 0; j < 3; j++) {
			float sum = 0;

			for (k = 0; k < 3; k++)
				sum += a->m[i][k] * b->m[k][j];
			t.m[i][j] = sum;
		}
		t.o[i] = a->o[i];
		for (k = 0; k < 3; k++)
			t.o[i] += a->m[i][k] * b->o[k];
	}
	*out = t;
}

int x7f_place(const struct x7_folder *f, const struct x7_mesh *const *media,
	      int n, struct r3d_pre *pre)
{
	float zback = f->back, front;
	int i;

	if (n < 1 || n > X7F_MAX_GAMES || !media)
		return -1;
	/* from the back: the last slot's item has its back at `back`, each
	 * one before it stands `gap` in front of the one after it */
	for (i = n - 1; i >= 0; i--) {
		if (!media[i] || place_one(f, media[i], n, i, zback, &pre[i],
					   &front))
			return -1;
		zback = front + f->gap;
	}
	return 0;
}
