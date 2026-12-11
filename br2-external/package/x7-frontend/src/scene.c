// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * scene - loading a .x7s system file and the animation state, an exact
 * port of tools/models/scene.py (System.state, _smooth, _lerp_pose).
 *
 * The file is read whole into memory and parsed with memcpy (MIPS: no
 * unaligned loads). Counts and indices are validated; a bad file is
 * rejected.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "scene.h"

#define X7S_MAX_VERTS	65536
#define X7S_MAX_TRIS	131072

struct reader {
	const uint8_t *p;
	const uint8_t *end;
	int err;
};

static void r_init(struct reader *r, const void *buf, size_t len)
{
	r->p = buf;
	r->end = (const uint8_t *)buf + len;
	r->err = 0;
}

static uint32_t r_u32(struct reader *r)
{
	uint32_t v;

	if (r->p + 4 > r->end) {
		r->err = 1;
		return 0;
	}
	memcpy(&v, r->p, 4);
	r->p += 4;
	return v;
}

static int r_i32(struct reader *r)
{
	uint32_t v = r_u32(r);
	int32_t s;

	memcpy(&s, &v, 4);
	return s;
}

static float r_f32(struct reader *r)
{
	uint32_t v = r_u32(r);
	float f;

	memcpy(&f, &v, 4);
	return f;
}

static uint16_t r_u16(struct reader *r)
{
	uint16_t v;

	if (r->p + 2 > r->end) {
		r->err = 1;
		return 0;
	}
	memcpy(&v, r->p, 2);
	r->p += 2;
	return v;
}

static void r_bytes(struct reader *r, void *dst, size_t n)
{
	if (r->p + n > r->end) {
		r->err = 1;
		return;
	}
	memcpy(dst, r->p, n);
	r->p += n;
}

static int mesh_load(struct reader *r, struct x7_mesh *m)
{
	uint32_t nverts = r_u32(r), ntris = r_u32(r);

	m->aspect = r_f32(r);
	m->fallback = r_u16(r);
	(void)r_u16(r);		/* pad */
	if (r->err || nverts > X7S_MAX_VERTS || ntris > X7S_MAX_TRIS)
		return -1;
	m->nverts = nverts;
	m->ntris = ntris;
	if (nverts) {
		m->v = calloc(nverts, sizeof(*m->v));
		if (!m->v)
			return -1;
		for (int i = 0; i < (int)nverts; i++) {
			m->v[i].p[0] = r_f32(r);
			m->v[i].p[1] = r_f32(r);
			m->v[i].p[2] = r_f32(r);
			uint8_t part = 0, pad[3];

			r_bytes(r, &part, 1);
			r_bytes(r, pad, 3);
			m->v[i].part = part;
		}
	}
	if (ntris) {
		m->t = calloc(ntris, sizeof(*m->t));
		if (!m->t)
			return -1;
		for (int i = 0; i < (int)ntris; i++) {
			m->t[i].a = r_u16(r);
			m->t[i].b = r_u16(r);
			m->t[i].c = r_u16(r);
			m->t[i].color = r_u16(r);
			uint8_t flags = 0, pad[3] = { 0, 0, 0 };

			/* kept whole: the X7_TRI_* bits (scene.h). The first
			 * byte after them is the triangle's group (settings
			 * models; 0 in every other file, whose padding is
			 * zero) */
			r_bytes(r, &flags, 1);
			r_bytes(r, pad, 3);
			m->t[i].flags = flags;
			m->t[i].group = pad[0];
			/* the glass shell, recoloured by x7s_shell() */
			m->t[i].glass0 = (flags & X7_TRI_GLASS) != 0;
			m->nshell += m->t[i].glass0;
			for (int k = 0; k < 6; k++)
				m->t[i].uv[k] = r_f32(r);
		}
	}
	if (r->err)
		return -1;
	for (int i = 0; i < (int)ntris; i++)
		if (m->t[i].a >= (uint16_t)nverts || m->t[i].b >= (uint16_t)nverts ||
		    m->t[i].c >= (uint16_t)nverts)
			return -1;
	/* bounding box */
	m->bmin[0] = m->bmin[1] = m->bmin[2] = 1e30f;
	m->bmax[0] = m->bmax[1] = m->bmax[2] = -1e30f;
	for (int i = 0; i < m->nverts; i++)
		for (int k = 0; k < 3; k++) {
			if (m->v[i].p[k] < m->bmin[k])
				m->bmin[k] = m->v[i].p[k];
			if (m->v[i].p[k] > m->bmax[k])
				m->bmax[k] = m->v[i].p[k];
		}
	if (m->nverts == 0) {
		m->bmin[0] = m->bmin[1] = m->bmin[2] = 0;
		m->bmax[0] = m->bmax[1] = m->bmax[2] = 0;
	}
	return 0;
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
	struct reader r;
	FILE *f;
	long len;
	uint8_t *buf;
	uint32_t magic, version, nparts, npath, nsteps, i;

	memset(s, 0, sizeof(*s));
	f = fopen(path, "rb");
	if (!f)
		return -1;
	fseek(f, 0, SEEK_END);
	len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len < 64) {
		fclose(f);
		return -1;
	}
	buf = malloc(len);
	if (!buf) {
		fclose(f);
		return -1;
	}
	if (fread(buf, 1, (size_t)len, f) != (size_t)len) {
		free(buf);
		fclose(f);
		return -1;
	}
	fclose(f);
	r_init(&r, buf, len);

	magic = r_u32(&r);
	version = r_u32(&r);
	if (r.err || magic != 0x31533758 /* "X7S1" little-endian */ || version != 1) {
		free(buf);
		return -1;
	}
	s->view_yaw = r_f32(&r);
	s->view_pitch = r_f32(&r);
	nparts = r_u32(&r);
	if (r.err || nparts > 8) {
		free(buf);
		return -1;
	}
	s->nparts = nparts;
	for (i = 0; i < nparts; i++) {
		struct x7_part *p = &s->part[i];

		r_bytes(&r, p->name, 16);
		p->name[15] = 0;
		uint32_t kind = r_u32(&r);

		if (r.err || kind > X7_PART_KIND_SLIDE) {
			free(buf);
			return -1;
		}
		p->kind = kind;
		for (int k = 0; k < 3; k++)
			p->pivot[k] = r_f32(&r);
		for (int k = 0; k < 3; k++)
			p->axis[k] = r_f32(&r);
		p->angle = r_f32(&r);
		for (int k = 0; k < 3; k++)
			p->slide[k] = r_f32(&r);
	}
	npath = r_u32(&r);
	if (r.err || npath > 8) {
		free(buf);
		return -1;
	}
	s->npath = npath;
	for (i = 0; i < npath; i++) {
		struct x7_pose *po = &s->path[i];

		for (int k = 0; k < 3; k++)
			po->pos[k] = r_f32(&r);
		for (int k = 0; k < 3; k++)
			po->rot[k] = r_f32(&r);
	}
	nsteps = r_u32(&r);
	if (r.err || nsteps > 8) {
		free(buf);
		return -1;
	}
	s->nsteps = nsteps;
	s->total = 0;
	for (i = 0; i < nsteps; i++) {
		struct x7_step *st = &s->step[i];

		st->time = r_f32(&r);
		st->ma = r_i32(&r);
		st->mb = r_i32(&r);
		st->open = r_u32(&r);
		st->close = r_u32(&r);
		if (r.err) {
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
	if (mesh_load(&r, &s->console) || mesh_load(&r, &s->media) || r.err) {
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