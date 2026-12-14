// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * scene - loading a .x7s system file and the animation state, an exact
 * port of tools/models/scene.py (System.state, _smooth, _lerp_pose).
 *
 * The file is read whole (binreader.c, with a ceiling on its size) and
 * parsed by the shared checked reader; the mesh record is bin_mesh().
 * Counts and indices are validated; a bad file is rejected.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "binreader.h"
#include "scene.h"

#define X7S_MAX_VERTS	65536
#define X7S_MAX_TRIS	131072
/* the largest valid file: two meshes of those limits, plus the parts,
 * the path and the steps (about 11 MiB) */
#define X7S_MAX_FILE	(16u << 20)
#define X7S_MIN_FILE	64	/* smaller than any header and one mesh */

static int mesh_load(struct bin_reader *r, struct x7_mesh *m)
{
	return bin_mesh(r, m, X7S_MAX_VERTS, X7S_MAX_TRIS, 1);
}

void x7s_shell(struct x7_mesh *m, uint16_t c, int opacity8)
{
	int n = opacity8 < 1 ? 1 : opacity8 > 8 ? 8 : opacity8;
	uint32_t key = 0x80000000u | (uint32_t)c << 8 | (uint32_t)n;

	if (!m || !m->nshell || m->shell_key == key)
		return;
	for (int i = 0; i < m->ntris; i++) {
		struct x7_tri *t = &m->t[i];

		if (!t->glass0)
			continue;
		t->color = c;
		t->flags &= (uint8_t)~(X7_TRI_GLASS | X7_TRI_ALPHA_MASK);
		if (n < 8)
			t->flags |= (uint8_t)(X7_TRI_GLASS |
					      n << X7_TRI_ALPHA_SHIFT);
	}
	m->shell_key = key;
}

int x7s_load(const char *path, struct x7_system *s)
{
	struct bin_reader r;
	size_t len;
	uint8_t *buf;
	uint32_t magic, version, nparts, npath, nsteps, i;

	memset(s, 0, sizeof(*s));
	buf = bin_whole_file(path, X7S_MAX_FILE, &len);
	if (!buf)
		return -1;
	if (len < X7S_MIN_FILE) {
		free(buf);
		return -1;
	}
	bin_init(&r, buf, len);

	magic = bin_u32(&r);
	version = bin_u32(&r);
	if (bin_err(&r) || magic != 0x31533758 /* "X7S1" little-endian */ ||
	    version != 1) {
		free(buf);
		return -1;
	}
	s->view_yaw = bin_f32(&r);
	s->view_pitch = bin_f32(&r);
	nparts = bin_u32(&r);
	if (bin_err(&r) || nparts > 8) {
		free(buf);
		return -1;
	}
	s->nparts = nparts;
	for (i = 0; i < nparts; i++) {
		struct x7_part *p = &s->part[i];
		uint32_t kind;

		bin_bytes(&r, p->name, 16);
		p->name[15] = 0;
		kind = bin_u32(&r);

		if (bin_err(&r) || kind > X7_PART_KIND_SLIDE) {
			free(buf);
			return -1;
		}
		p->kind = kind;
		for (int k = 0; k < 3; k++)
			p->pivot[k] = bin_f32(&r);
		for (int k = 0; k < 3; k++)
			p->axis[k] = bin_f32(&r);
		p->angle = bin_f32(&r);
		for (int k = 0; k < 3; k++)
			p->slide[k] = bin_f32(&r);
	}
	npath = bin_u32(&r);
	if (bin_err(&r) || npath > 8) {
		free(buf);
		return -1;
	}
	s->npath = npath;
	for (i = 0; i < npath; i++) {
		struct x7_pose *po = &s->path[i];

		for (int k = 0; k < 3; k++)
			po->pos[k] = bin_f32(&r);
		for (int k = 0; k < 3; k++)
			po->rot[k] = bin_f32(&r);
	}
	nsteps = bin_u32(&r);
	if (bin_err(&r) || nsteps > 8) {
		free(buf);
		return -1;
	}
	s->nsteps = nsteps;
	s->total = 0;
	for (i = 0; i < nsteps; i++) {
		struct x7_step *st = &s->step[i];

		st->time = bin_f32(&r);
		st->ma = bin_i32(&r);
		st->mb = bin_i32(&r);
		st->open = bin_u32(&r);
		st->close = bin_u32(&r);
		if (bin_err(&r)) {
			free(buf);
			return -1;
		}
		if (st->ma >= (int)npath || st->mb >= (int)npath) {
			free(buf);
			return -1;
		}
		if ((st->ma >= 0) != (st->mb >= 0)) {
			free(buf);
			return -1;
		}
		if (st->open & ~((1u << nparts) - 1) || st->close & ~((1u << nparts) - 1)) {
			free(buf);
			return -1;
		}
		s->total += st->time;
	}
	if (s->total <= 0)
		s->total = 1.0f;
	if (npath == 0) {
		free(buf);
		return -1;
	}
	if (mesh_load(&r, &s->console) || mesh_load(&r, &s->media) ||
	    bin_err(&r)) {
		x7s_free(s);
		free(buf);
		return -1;
	}
	free(buf);
	return 0;
}

void x7s_free(struct x7_system *s)
{
	free(s->console.v);
	free(s->console.t);
	free(s->media.v);
	free(s->media.t);
	memset(s, 0, sizeof(*s));
}

/* ------------------------------------------------------------ animation */

static float smooth(float f)
{
	f = f < 0 ? 0 : (f > 1 ? 1 : f);
	return f * f * (3 - 2 * f);
}

static void lerp_pose(const struct x7_pose *a, const struct x7_pose *b,
		      float f, struct x7_pose *out)
{
	for (int k = 0; k < 3; k++) {
		out->pos[k] = a->pos[k] + (b->pos[k] - a->pos[k]) * f;
		out->rot[k] = a->rot[k] + (b->rot[k] - a->rot[k]) * f;
	}
}

void x7s_state(const struct x7_system *s, float t,
	       struct x7_pose *pose, float open[8])
{
	float T = t * s->total;
	float acc = 0;

	for (int i = 0; i < 8; i++)
		open[i] = 0;
	if (s->npath)
		*pose = s->path[0];
	for (int i = 0; i < s->nsteps; i++) {
		const struct x7_step *st = &s->step[i];
		float dur = st->time, f;

		if (T <= acc)
			break;
		f = dur > 0 ? smooth((T - acc) / dur) : 1.0f;
		for (int k = 0; k < s->nparts; k++) {
			if (st->open & (1u << k))
				open[k] = f;
			if (st->close & (1u << k))
				open[k] = 1.0f - f;
		}
		if (st->ma >= 0) {
			if (st->ma == st->mb) {
				*pose = s->path[st->ma];
			} else {
				int dir = st->mb > st->ma ? 1 : -1;
				int count = abs(st->mb - st->ma);
				float x = f * count;
				int k = (int)x;

				if (k > count - 1)
					k = count - 1;
				lerp_pose(&s->path[st->ma + k * dir],
					  &s->path[st->ma + (k + 1) * dir],
					  x - k, pose);
			}
		}
		acc += dur;
	}
}