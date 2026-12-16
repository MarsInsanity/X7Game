// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * binreader - see binreader.h. One copy of the bounds checks and the
 * little-endian decoding the .x7s and .x7m loaders would otherwise each
 * carry, and one mesh-record decoder, so the two formats cannot drift on
 * what a truncated or damaged file does.
 */
#define _GNU_SOURCE
#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "binreader.h"

void bin_init(struct bin_reader *r, const void *buf, size_t len)
{
	r->p = buf;
	r->end = r->p + len;
	r->err = 0;
}

int bin_err(const struct bin_reader *r)
{
	return r->err;
}

/* every read below checks the cursor first and leaves it where it is on
 * failure, so the reads after a short one still see the buffer's end
 * rather than wandering past it */
static int have(struct bin_reader *r, size_t n)
{
	/* the cursor never moves past the end, so the difference is never
	 * negative */
	if ((size_t)(r->end - r->p) < n) {
		r->err = 1;
		return 0;
	}
	return 1;
}

uint8_t bin_u8(struct bin_reader *r)
{
	if (!have(r, 1))
		return 0;
	return *r->p++;
}

uint16_t bin_u16(struct bin_reader *r)
{
	uint16_t v;

	if (!have(r, 2))
		return 0;
	v = (uint16_t)((uint16_t)r->p[0] | (uint16_t)r->p[1] << 8);
	r->p += 2;
	return v;
}

uint32_t bin_u32(struct bin_reader *r)
{
	uint32_t v;

	if (!have(r, 4))
		return 0;
	v = (uint32_t)r->p[0] | (uint32_t)r->p[1] << 8 |
	    (uint32_t)r->p[2] << 16 | (uint32_t)r->p[3] << 24;
	r->p += 4;
	return v;
}

int32_t bin_i32(struct bin_reader *r)
{
	uint32_t v = bin_u32(r);
	int32_t s;

	memcpy(&s, &v, 4);
	return s;
}

float bin_f32(struct bin_reader *r)
{
	uint32_t v = bin_u32(r);
	float f;

	memcpy(&f, &v, 4);
	return f;
}

void bin_bytes(struct bin_reader *r, void *dst, size_t n)
{
	if (!have(r, n))
		return;
	memcpy(dst, r->p, n);
	r->p += n;
}

void bin_skip(struct bin_reader *r, size_t n)
{
	if (!have(r, n))
		return;
	r->p += n;
}

void bin_name(struct bin_reader *r, char *dst, size_t n)
{
	/* n == 0 has no NUL to write: dst[n - 1] would be out of the
	 * caller's buffer */
	if (!n) {
		r->err = 1;
		return;
	}
	if (!have(r, n))
		return;
	memcpy(dst, r->p, n);
	dst[n - 1] = 0;
	r->p += n;
}

void *bin_whole_file(const char *path, size_t max, size_t *len)
{
	FILE *f;
	struct stat st;
	void *buf;
	size_t n;

	f = fopen(path, "rb");
	if (!f)
		return NULL;
	if (fstat(fileno(f), &st) || !S_ISREG(st.st_mode) || st.st_size < 0 ||
	    (unsigned long long)st.st_size > (unsigned long long)max) {
		fclose(f);
		return NULL;
	}
	n = (size_t)st.st_size;
	buf = malloc(n ? n : 1);
	if (!buf) {
		fclose(f);
		return NULL;
	}
	if (fread(buf, 1, n, f) != n) {
		free(buf);
		fclose(f);
		return NULL;
	}
	fclose(f);
	*len = n;
	return buf;
}

int bin_mesh(struct bin_reader *r, struct x7_mesh *m, unsigned max_verts,
	     unsigned max_tris, int glass)
{
	uint32_t nverts = bin_u32(r), ntris = bin_u32(r);
	int i;

	m->aspect = bin_f32(r);
	m->fallback = bin_u16(r);
	(void)bin_u16(r);		/* pad */
	if (bin_err(r) || nverts > max_verts || ntris > max_tris)
		return -1;
	m->nverts = (int)nverts;
	m->ntris = (int)ntris;
	if (nverts) {
		m->v = calloc(nverts, sizeof(*m->v));
		if (!m->v)
			return -1;
		for (i = 0; i < (int)nverts; i++) {
			m->v[i].p[0] = bin_f32(r);
			m->v[i].p[1] = bin_f32(r);
			m->v[i].p[2] = bin_f32(r);
			m->v[i].part = bin_u8(r);
			bin_skip(r, 3);
		}
	}
	if (ntris) {
		m->t = calloc(ntris, sizeof(*m->t));
		if (!m->t)
			return -1;
		for (i = 0; i < (int)ntris; i++) {
			struct x7_tri *t = &m->t[i];
			uint8_t flags;

			t->a = bin_u16(r);
			t->b = bin_u16(r);
			t->c = bin_u16(r);
			t->color = bin_u16(r);
			flags = bin_u8(r);
			/* the byte after the flags: the settings models'
			 * group (0 in every .x7s, whose padding is zero) */
			t->group = bin_u8(r);
			bin_skip(r, 2);
			t->flags = flags;
			if (glass) {
				t->glass0 = (flags & X7_TRI_GLASS) != 0;
				m->nshell += t->glass0;
			}
			for (int k = 0; k < 6; k++)
				t->uv[k] = bin_f32(r);
		}
	}
	if (bin_err(r))
		return -1;
	for (i = 0; i < m->ntris; i++)
		if ((uint32_t)m->t[i].a >= nverts ||
		    (uint32_t)m->t[i].b >= nverts ||
		    (uint32_t)m->t[i].c >= nverts)
			return -1;
	/* the bounding box, computed here for both formats. FLT_MAX is the
	 * sentinel, so any finite coordinate wins; a mesh with no vertices
	 * has no extent */
	for (int k = 0; k < 3; k++) {
		m->bmin[k] = FLT_MAX;
		m->bmax[k] = -FLT_MAX;
	}
	for (i = 0; i < m->nverts; i++)
		for (int k = 0; k < 3; k++) {
			if (m->v[i].p[k] < m->bmin[k])
				m->bmin[k] = m->v[i].p[k];
			if (m->v[i].p[k] > m->bmax[k])
				m->bmax[k] = m->v[i].p[k];
		}
	if (m->nverts == 0)
		for (int k = 0; k < 3; k++)
			m->bmin[k] = m->bmax[k] = 0;
	return 0;
}
