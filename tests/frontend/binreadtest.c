/* binreadtest - the shared binary reader (binreader.c) and the two model
 * loaders it serves, on their own:
 *
 *   - bin_u8/u16/u32/i32/f32/bytes/name: little-endian values, and a read
 *     that does not fit sets err, copies nothing and leaves the cursor
 *     where it was;
 *   - bin_whole_file: a missing file, a directory, exactly its ceiling,
 *     one byte more;
 *   - every .x7s and .x7m mkmodels.py packs loads;
 *   - every truncated length of a small file is refused, and a fixed set
 *     of lengths (plus a strided sweep) for the packed models, so a short
 *     file is never read past its end;
 *   - a header or a record field out of range is refused: magic, version,
 *     type, counts, a step, a triangle's index, each type's own block;
 *   - bytes after the model's last mesh are ignored, as they were.
 *
 *   binreadtest MODELSDIR SCRATCH
 *
 * MODELSDIR: what mkmodels.py wrote (<id>.x7s files, <id>.x7m under
 * settings/); SCRATCH: a directory for the files it makes. "ok:" /
 * "FAIL:" lines; exit 1 on a failure.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "binreader.h"
#include "scene.h"
#include "setmodel.h"

static int fails, checked;

static void ck(const char *what, int cond)
{
	printf("%s: %s\n", cond ? "ok" : "FAIL", what);
	checked++;
	if (!cond)
		fails++;
}

/* ------------------------------------------------------------- builder */

struct buf {
	unsigned char *p;
	size_t n, cap;
};

static size_t grow(struct buf *b, size_t n)
{
	if (b->n + n > b->cap) {
		size_t cap = b->cap ? b->cap : 128;

		while (cap < b->n + n)
			cap *= 2;
		b->p = realloc(b->p, cap);
		if (!b->p) {
			perror("realloc");
			exit(2);
		}
		b->cap = cap;
	}
	return b->n;
}

static void b_raw(struct buf *b, const void *s, size_t n)
{
	size_t o = grow(b, n);

	memcpy(b->p + o, s, n);
	b->n += n;
}

static void b_zeros(struct buf *b, size_t n)
{
	size_t o = grow(b, n);

	memset(b->p + o, 0, n);
	b->n += n;
}

static void b_u8(struct buf *b, unsigned v)
{
	size_t o = grow(b, 1);

	b->p[o] = (unsigned char)v;
	b->n++;
}

static void b_u16(struct buf *b, unsigned v)
{
	size_t o = grow(b, 2);

	b->p[o] = (unsigned char)(v & 0xff);
	b->p[o + 1] = (unsigned char)(v >> 8);
	b->n += 2;
}

static void b_u32(struct buf *b, unsigned long v)
{
	size_t o = grow(b, 4);

	for (int i = 0; i < 4; i++)
		b->p[o + i] = (unsigned char)(v >> (8 * i));
	b->n += 4;
}

static void b_f32(struct buf *b, float v)
{
	uint32_t u;

	memcpy(&u, &v, 4);
	b_u32(b, u);
}

static void b_free(struct buf *b)
{
	free(b->p);
	b->p = NULL;
	b->n = b->cap = 0;
}

static void put_u32(struct buf *b, size_t off, unsigned long v)
{
	for (int i = 0; i < 4; i++)
		b->p[off + i] = (unsigned char)(v >> (8 * i));
}

/* the mesh record both formats end with: a vertex at (1, 2, 3) and a
 * triangle using it; the offsets the checks patch */
struct mesh_off {
	size_t nv, nt, vert, tri;
};

static struct mesh_off b_mesh(struct buf *b, unsigned nv, unsigned nt)
{
	struct mesh_off m;

	m.nv = b->n;
	b_u32(b, nv);
	m.nt = b->n;
	b_u32(b, nt);
	b_f32(b, 0);			/* aspect */
	b_u16(b, 0);			/* fallback */
	b_u16(b, 0);			/* pad */
	m.vert = b->n;
	for (unsigned i = 0; i < nv; i++) {
		b_f32(b, 1);
		b_f32(b, 2);
		b_f32(b, 3);
		b_u8(b, 0xFF);		/* body */
		b_zeros(b, 3);
	}
	m.tri = b->n;
	for (unsigned i = 0; i < nt; i++) {
		b_u16(b, 0);		/* a */
		b_u16(b, 0);		/* b */
		b_u16(b, 0);		/* c */
		b_u16(b, 0);		/* color */
		b_u8(b, 0);		/* flags */
		b_u8(b, 0);		/* group */
		b_zeros(b, 2);
		b_zeros(b, 24);		/* uv[6] */
	}
	return m;
}

/* a whole .x7s: no parts, one pose, one step, a one-vertex console and an
 * empty media mesh */
struct x7s_off {
	size_t magic, version, nparts, npath, nsteps, step, nverts, ntris,
	       vert, tri;
};

static struct x7s_off b_x7s(struct buf *b)
{
	struct x7s_off o;
	struct mesh_off m;

	b_free(b);
	o.magic = b->n;
	b_raw(b, "X7S1", 4);
	o.version = b->n;
	b_u32(b, 1);
	b_f32(b, 35);
	b_f32(b, 22);
	o.nparts = b->n;
	b_u32(b, 0);
	o.npath = b->n;
	b_u32(b, 1);
	b_zeros(b, 24);			/* pose pos[3], rot[3] */
	o.nsteps = b->n;
	b_u32(b, 1);
	o.step = b->n;
	b_f32(b, 1);			/* time */
	b_u32(b, (unsigned long)-1);	/* ma */
	b_u32(b, (unsigned long)-1);	/* mb */
	b_u32(b, 0);			/* open */
	b_u32(b, 0);			/* close */
	m = b_mesh(b, 1, 1);
	o.nverts = m.nv;
	o.ntris = m.nt;
	o.vert = m.vert;
	o.tri = m.tri;
	b_mesh(b, 0, 0);		/* the media */
	return o;
}

/* a whole .x7m of one type: its groups ("g1", and "g2" for segments), its
 * block, one mesh */
struct x7m_off {
	size_t magic, version, type, ngroups, block, nverts, ntris, vert, tri;
};

static struct x7m_off b_x7m(struct buf *b, unsigned type)
{
	struct x7m_off o;
	struct mesh_off m;

	b_free(b);
	o.magic = b->n;
	b_raw(b, "X7M1", 4);
	o.version = b->n;
	b_u32(b, 1);
	o.type = b->n;
	b_u32(b, type);
	b_f32(b, 35);
	b_f32(b, 22);
	o.ngroups = b->n;
	b_u32(b, type == 2 ? 2 : 1);
	b_raw(b, "g1", 3);
	b_zeros(b, 13);
	if (type == 2) {
		b_raw(b, "g2", 3);
		b_zeros(b, 13);
	}
	o.block = b->n;
	if (type == 0) {		/* shell: one preset, default 0 */
		b_u32(b, 1);
		b_raw(b, "p", 2);
		b_zeros(b, 30);
		b_u16(b, 0x1234);
		b_u8(b, 4);
		b_u8(b, 0);
		b_u32(b, 0);
	} else if (type == 1) {		/* level */
		b_u8(b, 1);		/* axis y */
		b_zeros(b, 3);
		b_f32(b, 0);		/* from */
		b_f32(b, 1);		/* to */
		b_u32(b, 1);		/* nfill */
		b_u32(b, 1);		/* fill group 1 */
		b_u32(b, 0);		/* ncharging */
		b_u32(b, 1);		/* ncolors */
		b_f32(b, 0.5f);
		b_u16(b, 0x00F8);
		b_u16(b, 0);
	} else {			/* segments */
		b_u8(b, 0);
		b_zeros(b, 3);
		b_f32(b, 0);		/* from */
		b_f32(b, 10);		/* to */
		b_u32(b, 1);		/* segment */
		b_u32(b, 2);		/* start cap */
		b_u32(b, 2);		/* end cap */
		b_u32(b, 0);		/* nfree */
		b_u32(b, 1);		/* ncat */
		b_raw(b, "used", 5);
		b_zeros(b, 11);
		b_raw(b, "Used", 5);
		b_zeros(b, 27);
		b_u16(b, 0x07E0);
		b_u16(b, 0);
		b_f32(b, 1);		/* preview */
	}
	m = b_mesh(b, 1, 1);
	o.nverts = m.nv;
	o.ntris = m.nt;
	o.vert = m.vert;
	o.tri = m.tri;
	return o;
}

/* ------------------------------------------------------------- loading */

static char scratch[1024];

static void write_file(const char *p, const void *data, size_t n)
{
	FILE *f = fopen(p, "wb");

	if (!f) {
		perror(p);
		exit(2);
	}
	if (n && fwrite(data, 1, n, f) != n) {
		perror(p);
		exit(2);
	}
	fclose(f);
}

/* the first n bytes at the scratch path, loaded as a .x7s: 0 loaded */
static int x7s_prefix(const unsigned char *data, size_t n)
{
	struct x7_system s;
	int rc;

	write_file(scratch, data, n);
	rc = x7s_load(scratch, &s);
	if (!rc)
		x7s_free(&s);
	return rc;
}

static int x7m_prefix(const unsigned char *data, size_t n)
{
	struct x7m *m;

	write_file(scratch, data, n);
	m = x7m_load(scratch);
	if (m)
		x7m_free(m);
	return m ? 0 : -1;
}

/* every length below n is refused, every one tried (n is small) */
static void every_prefix(const char *what, const unsigned char *data,
			 size_t n, int is_x7m)
{
	size_t l;
	int bad = 0;

	for (l = 0; l < n; l++)
		if (!(is_x7m ? x7m_prefix(data, l) : x7s_prefix(data, l)))
			bad++;
	if (bad) {
		printf("FAIL: %s: %d truncated lengths of %zu loaded\n", what,
		       bad, n);
		fails++;
	} else {
		printf("ok: %s: every length below %zu bytes is refused\n",
		       what, n);
	}
	checked++;
}

/* the lengths a header ends at, and a strided sweep, for a packed model */
static void some_prefixes(const char *what, const unsigned char *data,
			  size_t n, int is_x7m)
{
	static const size_t at[] = { 0, 1, 2, 3, 7, 8, 11, 12, 15, 16, 23,
				     31, 32, 33, 63, 64, 65 };
	size_t l;
	int bad = 0;

	for (size_t i = 0; i < sizeof(at) / sizeof(at[0]); i++) {
		l = at[i];
		if (l < n && !(is_x7m ? x7m_prefix(data, l)
				      : x7s_prefix(data, l)))
			bad++;
	}
	for (l = 97; l < n; l += 997)
		if (!(is_x7m ? x7m_prefix(data, l) : x7s_prefix(data, l)))
			bad++;
	if (!(is_x7m ? x7m_prefix(data, n - 1) : x7s_prefix(data, n - 1)))
		bad++;
	if (bad) {
		printf("FAIL: %s: %d truncated lengths of %zu loaded\n", what,
		       bad, n);
		fails++;
	} else {
		printf("ok: %s: a cut at any of the lengths tried is refused "
		       "(of %zu bytes)\n", what, n);
	}
	checked++;
}

/* -------------------------------------------------------------- checks */

/* base with val written as a u32 (or a u8/u16 where the bytes after it are
 * padding or zero) at off, loaded: it must be refused */
static void x7s_expect(const char *what, const unsigned char *base, size_t n,
		       size_t off, unsigned long val)
{
	struct buf t = { NULL, 0, 0 };

	b_raw(&t, base, n);
	put_u32(&t, off, val);
	ck(what, x7s_prefix(t.p, t.n) != 0);
	b_free(&t);
}

static void x7m_expect(const char *what, const unsigned char *base, size_t n,
		       size_t off, unsigned long val)
{
	struct buf t = { NULL, 0, 0 };

	b_raw(&t, base, n);
	put_u32(&t, off, val);
	ck(what, x7m_prefix(t.p, t.n) != 0);
	b_free(&t);
}

static void reader_checks(void)
{
	static const unsigned char data[] = {
		0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
		0x41, 0x42, 0, 0x44, 0x45, 0x46
	};
	static const unsigned char fone[] = { 0, 0, 0x80, 0x3f };
	struct bin_reader r;
	unsigned char dst[8];
	char name[8];

	bin_init(&r, data, 8);
	ck("a u8", bin_u8(&r) == 0x01);
	ck("a u16 is little-endian (0x0302)", bin_u16(&r) == 0x0302);
	ck("a u32 is little-endian (0x07060504)", bin_u32(&r) == 0x07060504);
	ck("no error after reads that fit", !bin_err(&r));

	bin_init(&r, "\xff\xff\xff\xff", 4);
	ck("an i32 of all ones is -1", bin_i32(&r) == -1 && !bin_err(&r));
	bin_init(&r, fone, 4);
	ck("an f32 of 00 00 80 3f is 1.0",
	   bin_f32(&r) == 1.0f && !bin_err(&r));
	bin_init(&r, "\x3f\x80\x00\x00", 4);
	ck("an f32 is read little-endian (3f 80 00 00 is not 1.0)",
	   bin_f32(&r) != 1.0f);

	bin_init(&r, data, 5);
	bin_u32(&r);
	ck("a u16 that does not fit: 0 and err",
	   bin_u16(&r) == 0 && bin_err(&r));
	ck("and the cursor did not move", bin_u16(&r) == 0);

	bin_init(&r, data, 8);
	bin_u8(&r);
	memset(dst, 0xAA, sizeof(dst));
	bin_bytes(&r, dst, 8);
	ck("a copy that does not fit leaves the destination as it was",
	   dst[0] == 0xAA && dst[7] == 0xAA && bin_err(&r));
	ck("and the cursor stays on the first byte not copied",
	   bin_u8(&r) == 0x02);

	bin_init(&r, data + 8, 4);
	bin_name(&r, name, 4);
	ck("a name is NUL-terminated at its size (\"AB\")",
	   !strcmp(name, "AB") && !bin_err(&r));
	{
		struct { char before, name[4]; } nm;

		nm.before = 'Z';
		bin_init(&r, data, 4);
		bin_name(&r, nm.name, 0);
		ck("a name of size 0 touches nothing before it and errs",
		   nm.before == 'Z' && bin_err(&r));
	}
	bin_init(&r, data, 8);
	bin_skip(&r, 9);
	ck("a skip past the end errs", bin_err(&r));
}

static void whole_file_checks(const char *dir)
{
	static const unsigned char two[2] = { 1, 2 };
	char p[1200];
	unsigned char *got;
	size_t n = 0;

	snprintf(p, sizeof(p), "%s/nosuchfile", dir);
	ck("a missing file is NULL", bin_whole_file(p, 8, &n) == NULL);
	ck("a directory is NULL", bin_whole_file(dir, 1 << 20, &n) == NULL);

	snprintf(p, sizeof(p), "%s/whole", dir);
	write_file(p, two, 2);
	got = bin_whole_file(p, 2, &n);
	ck("exactly its ceiling loads", got && n == 2 && got[1] == 2);
	free(got);
	ck("one byte over its ceiling is NULL",
	   bin_whole_file(p, 1, &n) == NULL);
	unlink(p);

	write_file(p, "", 0);
	got = bin_whole_file(p, 8, &n);
	ck("an empty file loads, with no bytes", got && n == 0);
	free(got);
	unlink(p);
}

static int is_suffix(const char *s, const char *end)
{
	size_t n = strlen(s), e = strlen(end);

	return n >= e && !strcmp(s + n - e, end);
}

static void x7s_checks(const char *dir, const struct x7s_off *o,
		       const unsigned char *data, size_t n)
{
	struct x7_system s;

	write_file(scratch, data, n);
	if (x7s_load(scratch, &s)) {
		ck("the built .x7s loads", 0);
	} else {
		ck("the built .x7s loads", 1);
		ck("its one vertex gives the bounds (1,2,3)",
		   s.console.nverts == 1 && s.console.bmin[0] == 1 &&
		   s.console.bmin[2] == 3 && s.console.bmax[1] == 2);
		ck("its triangle is kept", s.console.ntris == 1 &&
		   s.console.t[0].a == 0);
		ck("the empty media mesh has no extent",
		   s.media.ntris == 0 && s.media.bmin[0] == 0 &&
		   s.media.bmax[0] == 0);
		ck("and no glass", s.console.nshell == 0);
		x7s_free(&s);
	}
	every_prefix("x7s: the built file", data, n, 0);

	x7s_expect("x7s: a bad magic is refused", data, n, o->magic, 'Y');
	x7s_expect("x7s: version 2 is refused", data, n, o->version, 2);
	x7s_expect("x7s: nine parts are refused", data, n, o->nparts, 9);
	x7s_expect("x7s: nine poses are refused", data, n, o->npath, 9);
	x7s_expect("x7s: nine steps are refused", data, n, o->nsteps, 9);
	x7s_expect("x7s: a step to a pose that is not there is refused",
		   data, n, o->step + 4, 1);
	x7s_expect("x7s: a step with one pose set and one not is refused",
		   data, n, o->step + 8, 0);
	x7s_expect("x7s: a step that moves a part there is not is refused",
		   data, n, o->step + 12, 1);
	x7s_expect("x7s: more vertices than the limit is refused",
		   data, n, o->nverts, 65537);
	x7s_expect("x7s: more triangles than the limit is refused",
		   data, n, o->ntris, 131073);
	x7s_expect("x7s: a triangle index past the vertices is refused",
		   data, n, o->tri, 1);	/* a = 1, b and c then 0 */
	{
		struct buf t = { NULL, 0, 0 };

		b_raw(&t, data, n);
		b_raw(&t, "trailing bytes", 14);
		ck("x7s: bytes after the media mesh are ignored",
		   !x7s_prefix(t.p, t.n));
		b_free(&t);
	}

	/* every packed model loads, and is refused at a cut */
	{
		DIR *d = opendir(dir);
		struct dirent *e;
		int nload = 0, bad = 0;

		while (d && (e = readdir(d))) {
			unsigned char *file;
			char p[1400];
			size_t len;

			if (!is_suffix(e->d_name, ".x7s"))
				continue;
			snprintf(p, sizeof(p), "%s/%s", dir, e->d_name);
			file = bin_whole_file(p, 1u << 24, &len);
			if (!file || x7s_load(p, &s)) {
				printf("FAIL: %s does not load\n", e->d_name);
				bad++;
			} else {
				x7s_free(&s);
				nload++;
				some_prefixes(e->d_name, file, len, 0);
			}
			free(file);
		}
		if (d)
			closedir(d);
		ck("every packed .x7s loads", nload >= 20 && !bad);
		printf("     %d .x7s models loaded, %d not\n", nload, bad);
	}
}

static void x7m_checks(const char *dir, const struct x7m_off *sh,
		       const unsigned char *shell, size_t shell_n)
{
	struct x7m *m;

	/* the built shell, whole */
	write_file(scratch, shell, shell_n);
	m = x7m_load(scratch);
	ck("the built .x7m shell loads", m != NULL);
	if (m) {
		ck("its type, preset and default",
		   m->type == X7M_SHELL && m->cfg.shell.npresets == 1 &&
		   m->cfg.shell.def == 0 && m->cfg.shell.preset[0].opacity8 == 4);
		ck("its mesh", m->mesh.nverts == 1 && m->mesh.ntris == 1 &&
		   m->mesh.bmin[1] == 2);
		ck("the settings mesh has no glass count",
		   m->mesh.nshell == 0 && m->mesh.t[0].glass0 == 0);
		x7m_free(m);
	}
	every_prefix("x7m: the built shell", shell, shell_n, 1);

	x7m_expect("x7m: a bad magic is refused", shell, shell_n, sh->magic,
		   'Y');
	x7m_expect("x7m: version 2 is refused", shell, shell_n, sh->version, 2);
	x7m_expect("x7m: a type past segments is refused", shell, shell_n,
		   sh->type, 3);
	x7m_expect("x7m: 17 groups are refused", shell, shell_n, sh->ngroups,
		   17);
	x7m_expect("x7m: 17 presets are refused", shell, shell_n, sh->block,
		   17);
	x7m_expect("x7m: a default preset that is not there is refused",
		   shell, shell_n, sh->block + 40, 1);
	x7m_expect("x7m: a triangle index past the vertices is refused",
		   shell, shell_n, sh->tri, 1);
	{
		struct buf t = { NULL, 0, 0 };

		b_raw(&t, shell, shell_n);
		b_raw(&t, "trailing bytes", 14);
		ck("x7m: bytes after the mesh are ignored",
		   !x7m_prefix(t.p, t.n));
		b_free(&t);
	}

	/* the level: axis, range, fill group, colour count */
	{
		struct buf l = { NULL, 0, 0 };
		struct x7m_off lo = b_x7m(&l, 1);
		unsigned char *base = malloc(l.n);

		memcpy(base, l.p, l.n);
		ck("the built .x7m level loads", x7m_prefix(base, l.n) == 0);
		every_prefix("x7m: the built level", base, l.n, 1);
		x7m_expect("x7m level: an axis past z is refused", base, l.n,
			   lo.block, 3);
		/* from = 1, to = 0: the two floats after the axis and pad */
		{
			struct buf t = { NULL, 0, 0 };

			b_raw(&t, base, l.n);
			put_u32(&t, lo.block + 4, 0x3F800000);
			put_u32(&t, lo.block + 8, 0);
			ck("x7m level: from not below to is refused",
			   x7m_prefix(t.p, t.n) != 0);
			b_free(&t);
		}
		x7m_expect("x7m level: group 0 as a fill is refused", base,
			   l.n, lo.block + 16, 0);
		x7m_expect("x7m level: a fill group past the groups is refused",
			   base, l.n, lo.block + 16, 2);
		x7m_expect("x7m level: nine colours are refused", base, l.n,
			   lo.block + 24, 9);
		free(base);
		b_free(&l);
	}

	/* the segments: its groups, a free list, a category */
	{
		struct buf g = { NULL, 0, 0 };
		struct x7m_off go = b_x7m(&g, 2);
		unsigned char *base = malloc(g.n);

		memcpy(base, g.p, g.n);
		ck("the built .x7m segments loads", x7m_prefix(base, g.n) == 0);
		every_prefix("x7m: the built segments", base, g.n, 1);
		x7m_expect("x7m segments: group 0 as the segment is refused",
			   base, g.n, go.block + 12, 0);
		x7m_expect("x7m segments: a cap group past the groups is "
			   "refused", base, g.n, go.block + 16, 3);
		x7m_expect("x7m segments: 17 categories are refused", base, g.n,
			   go.block + 28, 17);
		{
			/* one free group, out of range: the block ends there,
			 * so the category block is dropped */
			struct buf t = { NULL, 0, 0 };

			b_raw(&t, base, go.block + 32);
			put_u32(&t, go.block + 24, 1);	/* nfree */
			put_u32(&t, go.block + 28, 9);	/* its group */
			ck("x7m segments: a free group past the groups is "
			   "refused", x7m_prefix(t.p, t.n) != 0);
			b_free(&t);
		}
		free(base);
		b_free(&g);
	}

	/* every packed settings model loads, and is refused at a cut */
	{
		DIR *d;
		struct dirent *e;
		char sdir[1100];
		int nload = 0, bad = 0;

		snprintf(sdir, sizeof(sdir), "%s/settings", dir);
		d = opendir(sdir);
		while (d && (e = readdir(d))) {
			unsigned char *data;
			char p[1400];
			size_t len;

			if (!is_suffix(e->d_name, ".x7m"))
				continue;
			snprintf(p, sizeof(p), "%s/%s", sdir, e->d_name);
			data = bin_whole_file(p, 1u << 24, &len);
			if (!data || !(m = x7m_load(p))) {
				printf("FAIL: %s does not load\n", e->d_name);
				bad++;
			} else {
				x7m_free(m);
				nload++;
				some_prefixes(e->d_name, data, len, 1);
			}
			free(data);
		}
		if (d)
			closedir(d);
		ck("every packed .x7m loads", nload >= 3 && !bad);
		printf("     %d .x7m models loaded, %d not\n", nload, bad);
	}
}

int main(int argc, char **argv)
{
	struct x7s_off so;
	struct x7m_off mo;
	struct buf b = { NULL, 0, 0 };
	unsigned char *file;
	size_t n;
	char over[1100];
	FILE *f;

	if (argc != 3) {
		fprintf(stderr, "usage: binreadtest MODELSDIR SCRATCH\n");
		return 2;
	}
	snprintf(scratch, sizeof(scratch), "%s/probe", argv[2]);

	reader_checks();
	whole_file_checks(argv[2]);

	so = b_x7s(&b);
	file = malloc(b.n);
	memcpy(file, b.p, b.n);
	n = b.n;
	x7s_checks(argv[1], &so, file, n);
	free(file);
	b_free(&b);

	mo = b_x7m(&b, 0);
	file = malloc(b.n);
	memcpy(file, b.p, b.n);
	n = b.n;
	x7m_checks(argv[1], &mo, file, n);
	free(file);
	b_free(&b);

	/* a file over each loader's ceiling is refused before it is read */
	snprintf(over, sizeof(over), "%s/over.x7s", argv[2]);
	f = fopen(over, "wb");
	if (!f || ftruncate(fileno(f), 16 * 1024 * 1024 + 1)) {
		perror(over);
		return 2;
	}
	fclose(f);
	{
		struct x7_system s;

		ck("x7s: a file over 16 MiB is refused",
		   x7s_load(over, &s) == -1);
	}
	unlink(over);
	snprintf(over, sizeof(over), "%s/over.x7m", argv[2]);
	f = fopen(over, "wb");
	if (!f || ftruncate(fileno(f), 1024 * 1024 + 1)) {
		perror(over);
		return 2;
	}
	fclose(f);
	ck("x7m: a file over 1 MiB is refused", x7m_load(over) == NULL);
	unlink(over);

	unlink(scratch);
	printf("binreadtest: %d checks, %s\n", checked, fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
}
