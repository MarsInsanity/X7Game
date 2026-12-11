// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * setmodel - loading a settings-page model (.x7m) and building the mesh
 * for a live value. See setmodel.h and tools/frontend/README.md.
 *
 * The file is read whole and parsed with memcpy (MIPS: no unaligned
 * loads). Every count and index is checked; a bad file is refused. A state
 * build fills buffers allocated once at load, so drawing a value every
 * frame allocates nothing.
 */
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "setmodel.h"

#define X7M_MAX_VERTS	8192
#define X7M_MAX_TRIS	4096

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

static uint8_t r_u8(struct reader *r)
{
	if (r->p + 1 > r->end) {
		r->err = 1;
		return 0;
	}
	return *r->p++;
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

static float r_f32(struct reader *r)
{
	uint32_t v = r_u32(r);
	float f;

	memcpy(&f, &v, 4);
	return f;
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

/* a NUL-padded fixed-size name; n counts the NUL */
static void r_name(struct reader *r, char *dst, size_t n)
{
	if (r->p + n > r->end) {
		r->err = 1;
		return;
	}
	memcpy(dst, r->p, n);
	dst[n - 1] = 0;
	r->p += n;
}

static void skip(struct reader *r, size_t n)
{
	if (r->p + n > r->end) {
		r->err = 1;
		return;
	}
	r->p += n;
}

/* scene.c's mesh record */
static int mesh_load(struct reader *r, struct x7_mesh *m)
{
	uint32_t nverts = r_u32(r), ntris = r_u32(r);

	m->aspect = r_f32(r);
	m->fallback = r_u16(r);
	(void)r_u16(r);		/* pad */
	if (r->err || nverts > X7M_MAX_VERTS || ntris > X7M_MAX_TRIS)
		return -1;
	m->nverts = (int)nverts;
	m->ntris = (int)ntris;
	if (nverts) {
		m->v = calloc(nverts, sizeof(*m->v));
		if (!m->v)
			return -1;
		for (uint32_t i = 0; i < nverts; i++) {
			uint8_t part = 0, pad[3] = { 0, 0, 0 };

			m->v[i].p[0] = r_f32(r);
			m->v[i].p[1] = r_f32(r);
			m->v[i].p[2] = r_f32(r);
			r_bytes(r, &part, 1);
			r_bytes(r, pad, 3);
			m->v[i].part = part;
		}
	}
	if (ntris) {
		m->t = calloc(ntris, sizeof(*m->t));
		if (!m->t)
			return -1;
		for (uint32_t i = 0; i < ntris; i++) {
			uint8_t flags = 0, group = 0, pad[2] = { 0, 0 };

			m->t[i].a = r_u16(r);
			m->t[i].b = r_u16(r);
			m->t[i].c = r_u16(r);
			m->t[i].color = r_u16(r);
			r_bytes(r, &flags, 1);
			r_bytes(r, &group, 1);
			r_bytes(r, pad, 2);
			m->t[i].flags = flags;
			m->t[i].group = group;
			for (int k = 0; k < 6; k++)
				m->t[i].uv[k] = r_f32(r);
		}
	}
	if (r->err)
		return -1;
	for (int i = 0; i < m->ntris; i++)
		if ((uint32_t)m->t[i].a >= nverts ||
		    (uint32_t)m->t[i].b >= nverts ||
		    (uint32_t)m->t[i].c >= nverts)
			return -1;
	if (m->nverts == 0) {
		for (int k = 0; k < 3; k++) {
			m->bmin[k] = 0;
			m->bmax[k] = 0;
		}
		return 0;
	}
	for (int k = 0; k < 3; k++) {
		m->bmin[k] = FLT_MAX;
		m->bmax[k] = -FLT_MAX;
	}
	for (int i = 0; i < m->nverts; i++)
		for (int k = 0; k < 3; k++) {
			if (m->v[i].p[k] < m->bmin[k])
				m->bmin[k] = m->v[i].p[k];
			if (m->v[i].p[k] > m->bmax[k])
				m->bmax[k] = m->v[i].p[k];
		}
	return 0;
}

static int group_ok(uint32_t g, int ngroups)
{
	return g <= (uint32_t)ngroups;
}

/* room for the worst state's triangles: every segment copy plus the rest */
static int make_output(struct x7m *m)
{
	size_t maxtris = (size_t)m->mesh.ntris;

	if (m->type == X7M_SEGMENTS) {
		int nseg = 0;

		for (int i = 0; i < m->mesh.ntris; i++)
			if (m->mesh.t[i].group == m->cfg.seg.segment)
				nseg++;
		if (m->cfg.seg.ncat > 1)
			maxtris += (size_t)(m->cfg.seg.ncat - 1) * nseg;
	}
	if (maxtris > X7M_MAX_OUT_TRIS)
		return -1;
	m->ot_cap = (int)maxtris;
	m->ov_cap = m->ot_cap * 3;
	if (m->ot_cap) {
		m->ot = calloc((size_t)m->ot_cap, sizeof(*m->ot));
		m->ov = calloc((size_t)m->ov_cap, sizeof(*m->ov));
		if (!m->ot || !m->ov)
			return -1;
	}
	m->out.aspect = m->mesh.aspect;
	m->out.fallback = m->mesh.fallback;
	return 0;
}

struct x7m *x7m_load(const char *path)
{
	struct x7m *m;
	struct reader r;
	FILE *f;
	long len;
	uint8_t *buf = NULL;
	uint32_t magic, version, type;

	m = calloc(1, sizeof(*m));
	if (!m)
		return NULL;
	f = fopen(path, "rb");
	if (!f)
		goto fail;
	fseek(f, 0, SEEK_END);
	len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len < 32) {
		fclose(f);
		goto fail;
	}
	buf = malloc((size_t)len);
	if (!buf) {
		fclose(f);
		goto fail;
	}
	if (fread(buf, 1, (size_t)len, f) != (size_t)len) {
		fclose(f);
		goto fail;
	}
	fclose(f);
	r_init(&r, buf, (size_t)len);

	magic = r_u32(&r);
	version = r_u32(&r);
	type = r_u32(&r);
	if (r.err || magic != 0x314D3758 /* "X7M1" little-endian */ ||
	    version != 1 || type > X7M_SEGMENTS)
		goto fail;
	m->type = (enum x7m_type)type;
	m->view_yaw = r_f32(&r);
	m->view_pitch = r_f32(&r);
	m->ngroups = (int)r_u32(&r);
	if (r.err || m->ngroups < 0 || m->ngroups > X7M_MAX_GROUPS)
		goto fail;
	for (int i = 0; i < m->ngroups; i++)
		r_name(&r, m->group[i], sizeof(m->group[i]));
	if (r.err)
		goto fail;

	if (m->type == X7M_SHELL) {
		uint32_t n = r_u32(&r);

		if (r.err || n == 0 || n > X7M_MAX_PRESETS)
			goto fail;
		m->cfg.shell.npresets = (int)n;
		for (uint32_t i = 0; i < n; i++) {
			r_name(&r, m->cfg.shell.preset[i].name,
			       sizeof(m->cfg.shell.preset[i].name));
			m->cfg.shell.preset[i].color = r_u16(&r);
			m->cfg.shell.preset[i].opacity8 = r_u8(&r);
			(void)r_u8(&r);		/* pad */
		}
		m->cfg.shell.def = (int)r_u32(&r);
		if (r.err || m->cfg.shell.def < 0 ||
		    m->cfg.shell.def >= m->cfg.shell.npresets)
			goto fail;
	} else if (m->type == X7M_LEVEL) {
		uint32_t n;

		m->cfg.level.axis = r_u8(&r);
		skip(&r, 3);
		m->cfg.level.from = r_f32(&r);
		m->cfg.level.to = r_f32(&r);
		if (r.err || m->cfg.level.axis > 2 ||
		    !(m->cfg.level.from < m->cfg.level.to))
			goto fail;
		n = r_u32(&r);
		if (r.err || n == 0 || n > X7M_MAX_GROUPS)
			goto fail;
		m->cfg.level.nfill = (int)n;
		for (uint32_t i = 0; i < n; i++) {
			uint32_t g = r_u32(&r);

			if (!group_ok(g, m->ngroups) || g == 0)
				goto fail;
			m->cfg.level.fill[i] = (int)g;
		}
		n = r_u32(&r);
		if (r.err || n > X7M_MAX_GROUPS)
			goto fail;
		m->cfg.level.ncharging = (int)n;
		for (uint32_t i = 0; i < n; i++) {
			uint32_t g = r_u32(&r);

			if (!group_ok(g, m->ngroups) || g == 0)
				goto fail;
			m->cfg.level.charging[i] = (int)g;
		}
		n = r_u32(&r);
		if (r.err || n > X7M_MAX_COLORS)
			goto fail;
		m->cfg.level.ncolors = (int)n;
		for (uint32_t i = 0; i < n; i++) {
			m->cfg.level.color[i].upto = r_f32(&r);
			m->cfg.level.color[i].color = r_u16(&r);
			(void)r_u16(&r);	/* pad */
		}
		if (r.err)
			goto fail;
	} else {
		uint32_t n;

		m->cfg.seg.axis = r_u8(&r);
		skip(&r, 3);
		m->cfg.seg.from = r_f32(&r);
		m->cfg.seg.to = r_f32(&r);
		if (r.err || m->cfg.seg.axis > 2 ||
		    !(m->cfg.seg.from < m->cfg.seg.to))
			goto fail;
		m->cfg.seg.segment = (int)r_u32(&r);
		m->cfg.seg.start_cap = (int)r_u32(&r);
		m->cfg.seg.end_cap = (int)r_u32(&r);
		if (r.err || m->cfg.seg.segment == 0 || m->cfg.seg.start_cap == 0 ||
		    m->cfg.seg.end_cap == 0 ||
		    !group_ok((uint32_t)m->cfg.seg.segment, m->ngroups) ||
		    !group_ok((uint32_t)m->cfg.seg.start_cap, m->ngroups) ||
		    !group_ok((uint32_t)m->cfg.seg.end_cap, m->ngroups))
			goto fail;
		n = r_u32(&r);
		if (r.err || n > X7M_MAX_FREE)
			goto fail;
		m->cfg.seg.nfree = (int)n;
		for (uint32_t i = 0; i < n; i++) {
			uint32_t g = r_u32(&r);

			if (!group_ok(g, m->ngroups) || g == 0)
				goto fail;
			m->cfg.seg.free_group[i] = (int)g;
		}
		n = r_u32(&r);
		if (r.err || n > X7M_MAX_CATEGORIES)
			goto fail;
		m->cfg.seg.ncat = (int)n;
		for (uint32_t i = 0; i < n; i++) {
			r_name(&r, m->cfg.seg.cat[i].id,
			       sizeof(m->cfg.seg.cat[i].id));
			r_name(&r, m->cfg.seg.cat[i].name,
			       sizeof(m->cfg.seg.cat[i].name));
			m->cfg.seg.cat[i].color = r_u16(&r);
			(void)r_u16(&r);	/* pad */
			m->cfg.seg.cat[i].preview = r_f32(&r);
		}
		if (r.err)
			goto fail;
	}

	if (mesh_load(&r, &m->mesh))
		goto fail;
	if (make_output(m))
		goto fail;
	free(buf);
	return m;

fail:
	free(buf);
	x7m_free(m);
	return NULL;
}

void x7m_free(struct x7m *m)
{
	if (!m)
		return;
	free(m->mesh.v);
	free(m->mesh.t);
	free(m->ov);
	free(m->ot);
	free(m);
}

const char *x7m_group(const struct x7m *m, int index)
{
	if (!m || index < 1 || index > m->ngroups)
		return NULL;
	return m->group[index - 1];
}

int x7m_default_preset(const struct x7m *m)
{
	if (!m || m->type != X7M_SHELL)
		return -1;
	return m->cfg.shell.def;
}

/* ------------------------------------------------------------ building */

static void begin(struct x7m *m)
{
	m->out.nverts = 0;
	m->out.ntris = 0;
	m->out.v = m->ov;
	m->out.t = m->ot;
	m->out.aspect = m->mesh.aspect;
	m->out.fallback = m->mesh.fallback;
}

static void finish(struct x7m *m)
{
	if (m->out.nverts == 0) {
		for (int k = 0; k < 3; k++) {
			m->out.bmin[k] = 0;
			m->out.bmax[k] = 0;
		}
		return;
	}
	for (int k = 0; k < 3; k++) {
		m->out.bmin[k] = FLT_MAX;
		m->out.bmax[k] = -FLT_MAX;
	}
	for (int i = 0; i < m->out.nverts; i++)
		for (int k = 0; k < 3; k++) {
			if (m->ov[i].p[k] < m->out.bmin[k])
				m->out.bmin[k] = m->ov[i].p[k];
			if (m->ov[i].p[k] > m->out.bmax[k])
				m->out.bmax[k] = m->ov[i].p[k];
		}
}

static int add_tri(struct x7m *m, const struct x7_tri *src,
		   const float p[3][3], uint16_t color, uint8_t flags)
{
	struct x7_tri *t;
	int nv = m->out.nverts;

	if (m->out.ntris >= m->ot_cap || nv + 3 > m->ov_cap)
		return -1;
	for (int k = 0; k < 3; k++) {
		m->ov[nv + k].p[0] = p[k][0];
		m->ov[nv + k].p[1] = p[k][1];
		m->ov[nv + k].p[2] = p[k][2];
		m->ov[nv + k].part = 0xFF;
	}
	t = &m->ot[m->out.ntris++];
	t->a = (uint16_t)nv;
	t->b = (uint16_t)(nv + 1);
	t->c = (uint16_t)(nv + 2);
	t->color = color;
	/* the live value has already been applied: the renderer must not
	 * recolour it again with a cartridge tint. group is only compared,
	 * never used as an index into the name table. */
	t->flags = flags & (uint8_t)~(X7_TRI_SHELL | X7_TRI_TINT);
	t->group = src->group;
	for (int k = 0; k < 6; k++)
		t->uv[k] = src->uv[k];
	m->out.nverts = nv + 3;
	return 0;
}

static void src_pos(const struct x7_mesh *m, const struct x7_tri *t,
		    float p[3][3])
{
	p[0][0] = m->v[t->a].p[0];
	p[0][1] = m->v[t->a].p[1];
	p[0][2] = m->v[t->a].p[2];
	p[1][0] = m->v[t->b].p[0];
	p[1][1] = m->v[t->b].p[1];
	p[1][2] = m->v[t->b].p[2];
	p[2][0] = m->v[t->c].p[0];
	p[2][1] = m->v[t->c].p[1];
	p[2][2] = m->v[t->c].p[2];
}

static void map_axis(const struct x7_mesh *m, const struct x7_tri *t,
		     int axis, float a, float b, float p, float q,
		     float out[3][3])
{
	float s = (q - p) / (b - a);

	src_pos(m, t, out);
	for (int k = 0; k < 3; k++)
		out[k][axis] = p + (out[k][axis] - a) * s;
}

static int in_list(const int *list, int n, int group)
{
	for (int i = 0; i < n; i++)
		if (list[i] == group)
			return 1;
	return 0;
}

static int round_eighths(float opacity)
{
	float v;
	int f;

	if (opacity < 0)
		opacity = 0;
	if (!(opacity <= 1))		/* also catches NaN */
		opacity = 1;
	v = opacity * 8.0f;
	f = (int)floorf(v);
	if (v - f > 0.5f)
		return f + 1;
	if (v - f < 0.5f)
		return f;
	return (f & 1) ? f + 1 : f;	/* ties to even, as Python's round */
}

int x7m_shell(struct x7m *m, int preset, uint16_t color, float opacity,
	      struct x7_mesh *out)
{
	int eighths;
	int solid;
	uint16_t chosen;

	if (!m || !out || m->type != X7M_SHELL)
		return -1;
	if (preset >= 0) {
		if (preset >= m->cfg.shell.npresets)
			return -1;
		chosen = m->cfg.shell.preset[preset].color;
		eighths = m->cfg.shell.preset[preset].opacity8;
	} else {
		chosen = color;
		eighths = round_eighths(opacity);
	}
	solid = eighths >= 8;
	if (!solid) {
		if (eighths < 1)
			eighths = 1;
		if (eighths > 7)
			eighths = 7;
	}
	begin(m);
	for (int i = 0; i < m->mesh.ntris; i++) {
		const struct x7_tri *t = &m->mesh.t[i];
		float p[3][3];
		uint16_t c = t->color;
		uint8_t f = t->flags;

		src_pos(&m->mesh, t, p);
		if (f & X7_TRI_SHELL) {
			c = chosen;
			f &= (uint8_t)~(X7_TRI_GLASS | X7_TRI_ALPHA_MASK);
			if (!solid)
				f |= X7_TRI_GLASS |
				     (uint8_t)(eighths << X7_TRI_ALPHA_SHIFT);
		}
		if (add_tri(m, t, p, c, f))
			return -1;
	}
	finish(m);
	*out = m->out;
	return 0;
}

/* a charge as settings.py takes it: 0..1, NaN full */
static float charge01(float f)
{
	if (isnan(f))			/* settings.py's min/max gives 1.0 */
		return 1.0f;
	return f < 0 ? 0 : f > 1 ? 1 : f;
}

int x7m_level(struct x7m *m, float charge, int charging, struct x7_mesh *out)
{
	return x7m_level_as(m, charge, charge, charging, out);
}

int x7m_level_as(struct x7m *m, float charge, float colour_of, int charging,
		 struct x7_mesh *out)
{
	float f = charge01(charge), cf = charge01(colour_of);
	int axis;
	uint16_t recolor = 0;
	int have_recolor = 0;

	if (!m || !out || m->type != X7M_LEVEL)
		return -1;
	axis = m->cfg.level.axis;
	for (int i = 0; i < m->cfg.level.ncolors; i++)
		if (cf <= m->cfg.level.color[i].upto) {
			recolor = m->cfg.level.color[i].color;
			have_recolor = 1;
			break;
		}
	begin(m);
	for (int i = 0; i < m->mesh.ntris; i++) {
		const struct x7_tri *t = &m->mesh.t[i];
		float p[3][3];
		uint16_t c = t->color;
		uint8_t fl = t->flags;

		if (in_list(m->cfg.level.charging, m->cfg.level.ncharging,
			    t->group) && !charging)
			continue;
		if (in_list(m->cfg.level.fill, m->cfg.level.nfill, t->group)) {
			if (f < 0.01f)
				continue;
			map_axis(&m->mesh, t, axis, m->cfg.level.from,
				 m->cfg.level.to, m->cfg.level.from,
				 m->cfg.level.from +
				 (m->cfg.level.to - m->cfg.level.from) * f, p);
			if (have_recolor && (fl & X7_TRI_TINT))
				c = recolor;
		} else {
			src_pos(&m->mesh, t, p);
		}
		if (add_tri(m, t, p, c, fl))
			return -1;
	}
	finish(m);
	*out = m->out;
	return 0;
}

int x7m_segments(struct x7m *m, const struct x7m_share *shares, int nshares,
		 struct x7_mesh *out)
{
	float share[X7M_MAX_CATEGORIES];
	float span[X7M_MAX_CATEGORIES];
	float total = 0;
	float a, b, end;
	int axis;
	int have_first = 0, have_last = 0;
	uint16_t first = 0, last = 0;

	if (!m || !out || m->type != X7M_SEGMENTS)
		return -1;
	a = m->cfg.seg.from;
	b = m->cfg.seg.to;
	axis = m->cfg.seg.axis;
	for (int i = 0; i < m->cfg.seg.ncat; i++)
		share[i] = m->cfg.seg.cat[i].preview;
	if (shares) {
		for (int i = 0; i < m->cfg.seg.ncat; i++)
			share[i] = 0;
		for (int i = 0; i < nshares; i++) {
			if (shares[i].category < 0 ||
			    shares[i].category >= m->cfg.seg.ncat)
				return -1;
			if (isfinite(shares[i].share))
				share[shares[i].category] = shares[i].share;
		}
	}
	for (int i = 0; i < m->cfg.seg.ncat; i++)
		if (!isfinite(share[i]))
			share[i] = 0;
	/* every drawn stretch is at least X7M_MIN_STRETCH_CM wide; if that
	 * overfills the bar, all stretches shrink together so it fits */
	for (int i = 0; i < m->cfg.seg.ncat; i++) {
		float w;

		if (!(share[i] > 0)) {
			span[i] = 0;
			continue;
		}
		w = (b - a) * share[i];
		if (w < X7M_MIN_STRETCH_CM)
			w = X7M_MIN_STRETCH_CM;
		span[i] = w;
		total += w;
	}
	if (total > b - a && total > 0) {
		float k = (b - a) / total;

		for (int i = 0; i < m->cfg.seg.ncat; i++)
			span[i] *= k;
	}
	begin(m);
	end = a;
	for (int i = 0; i < m->cfg.seg.ncat; i++) {
		float p, q;
		uint16_t rgb;

		if (!(share[i] > 0))
			continue;
		p = end;
		q = end + span[i];
		if (q > b)
			q = b;
		rgb = m->cfg.seg.cat[i].color;
		for (int j = 0; j < m->mesh.ntris; j++) {
			const struct x7_tri *t = &m->mesh.t[j];
			float pos[3][3];
			uint16_t c;

			if (t->group != m->cfg.seg.segment)
				continue;
			map_axis(&m->mesh, t, axis, a, b, p, q, pos);
			c = (t->flags & X7_TRI_TINT) ? rgb : t->color;
			if (add_tri(m, t, pos, c, t->flags))
				return -1;
		}
		if (!have_first) {
			first = rgb;
			have_first = 1;
		}
		last = rgb;
		have_last = 1;
		end = q;
	}
	for (int j = 0; j < m->mesh.ntris; j++) {
		const struct x7_tri *t = &m->mesh.t[j];
		float pos[3][3];

		if (t->group == m->cfg.seg.segment)
			continue;
		if (t->group == m->cfg.seg.start_cap) {
			if (!have_first)
				continue;
			src_pos(&m->mesh, t, pos);
			if (add_tri(m, t, pos, first, t->flags))
				return -1;
		} else if (t->group == m->cfg.seg.end_cap) {
			if (!have_last)
				continue;
			map_axis(&m->mesh, t, axis, a, b, a + (end - b), end,
				 pos);
			if (add_tri(m, t, pos, last, t->flags))
				return -1;
		} else if (in_list(m->cfg.seg.free_group, m->cfg.seg.nfree,
				   t->group)) {
			float mn = FLT_MAX;

			src_pos(&m->mesh, t, pos);
			for (int k = 0; k < 3; k++)
				if (pos[k][axis] < mn)
					mn = pos[k][axis];
			if (mn > b - 1e-6f) {
				/* the cap at the far end stays */
			} else if (end < b - 1e-6f) {
				map_axis(&m->mesh, t, axis, a, b, end, b, pos);
			} else {
				continue;	/* the free space collapsed */
			}
			if (add_tri(m, t, pos, t->color, t->flags))
				return -1;
		} else {
			src_pos(&m->mesh, t, pos);
			if (add_tri(m, t, pos, t->color, t->flags))
				return -1;
		}
	}
	finish(m);
	*out = m->out;
	return 0;
}
