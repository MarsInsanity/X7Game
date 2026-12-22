// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * cjkfont - the CJK glyph tables, see cjkfont.h. The file format is
 * described in tools/i18n/mkfont_cjk.py; every number in it is read byte
 * by byte (little-endian), so neither the target's byte order nor its
 * alignment matters.
 */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cjkfont.h"
#include "pathof.h"

#define MAX_SIZES	8
#define REC		12	/* bytes per glyph record */

struct size_tab {
	int size, count;
	const uint8_t *cps, *glyphs, *alpha;
	uint32_t alpha_len;
};

struct table {
	const uint8_t *map;
	size_t len;
	int nsizes;
	struct size_tab s[MAX_SIZES];
};

enum { SC, JP, AR, TH, NTAB };

static struct table tab[NTAB];
static const char *const tab_file[NTAB] = {
	"NotoSansSC.x7f", "NotoSansJP.x7f", "NotoSansArabic.x7f",
	"NotoSansThai.x7f",
};
static int prefer_jp;

static uint32_t rd32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
	       (uint32_t)p[3] << 24;
}

static unsigned rd16(const uint8_t *p)
{
	return (unsigned)p[0] | (unsigned)p[1] << 8;
}

/* the header and the directory: every size's arrays inside the file; 0
 * when they hold together (the records are walked later, verify()) */
static int check(struct table *t)
{
	const uint8_t *m = t->map;
	int i;

	if (t->len < 8 || memcmp(m, "X7F1", 4))
		return -1;
	t->nsizes = (int)rd16(m + 4);
	if (t->nsizes < 1 || t->nsizes > MAX_SIZES ||
	    8 + 24 * (size_t)t->nsizes > t->len)
		return -1;
	for (i = 0; i < t->nsizes; i++) {
		const uint8_t *e = m + 8 + 24 * i;
		struct size_tab *s = &t->s[i];
		uint32_t n = rd32(e + 4), co = rd32(e + 8), go = rd32(e + 12);
		uint32_t ao = rd32(e + 16), al = rd32(e + 20);

		if (n > 100000 || co > t->len || t->len - co < 4 * (size_t)n ||
		    go > t->len || t->len - go < REC * (size_t)n ||
		    ao > t->len || t->len - ao < al)
			return -1;
		s->size = e[0];
		s->count = (int)n;
		s->cps = m + co;
		s->glyphs = m + go;
		s->alpha = m + ao;
		s->alpha_len = al;
	}
	return 0;
}

/* a record's coverage bytes inside its size's alpha */
static int rec_ok(const struct size_tab *s, const uint8_t *g)
{
	uint32_t off = rd32(g);

	return off <= s->alpha_len &&
	       (uint32_t)g[4] * g[5] <= s->alpha_len - off;
}

/* every record of t: the code points sorted, the bytes inside; 0 when
 * the table holds together */
static int walk(const struct table *t)
{
	int i, j;

	for (i = 0; i < t->nsizes; i++) {
		const struct size_tab *s = &t->s[i];
		uint32_t prev = 0;

		for (j = 0; j < s->count; j++) {
			uint32_t cp = rd32(s->cps + 4 * j);

			if ((j && cp <= prev) || !rec_ok(s, s->glyphs + REC * j))
				return -1;
			prev = cp;
		}
	}
	return 0;
}

static void drop_table(struct table *t, const char *why)
{
	fprintf(stderr, "x7-frontend: the glyph table %s %s: left out\n",
		tab_file[t - tab], why);
	munmap((void *)t->map, t->len);
	memset(t, 0, sizeof(*t));
}

static void open_one(struct table *t, const char *file)
{
	char path[600], rel[200];
	struct stat st;
	void *m;
	int fd;

	snprintf(rel, sizeof(rel), "%s/%s", CJK_DIR, file);
	path_of(path, sizeof(path), rel);
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return;
	if (fstat(fd, &st) || st.st_size <= 0) {
		close(fd);
		return;
	}
	m = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (m == MAP_FAILED)
		return;
	t->map = m;
	t->len = (size_t)st.st_size;
	/* a glyph is looked up here and there: no read-ahead of the whole
	 * file */
	madvise(m, t->len, MADV_RANDOM);
	if (check(t))
		drop_table(t, "does not hold together");
}

void cjk_verify(void)
{
	int i;

	/* after the first frame: the walk reads every record's page, and
	 * until it has run every record found is checked on its own */
	for (i = 0; i < NTAB; i++)
		if (tab[i].map && walk(&tab[i]))
			drop_table(&tab[i], "has a broken record");
}

void cjk_open(void)
{
	int i;

	for (i = 0; i < NTAB; i++)
		if (!tab[i].map)
			open_one(&tab[i], tab_file[i]);
}

void cjk_prefer_jp(int on)
{
	prefer_jp = on;
}

int cjk_loaded(void)
{
	return (tab[SC].map ? 1 : 0) | (tab[JP].map ? 2 : 0) |
	       (tab[AR].map ? 4 : 0) | (tab[TH].map ? 8 : 0);
}

static int find(const struct table *t, int size, int cp,
		struct cjk_glyph *g)
{
	int i;

	for (i = 0; i < t->nsizes; i++) {
		const struct size_tab *s = &t->s[i];
		int lo = 0, hi = s->count - 1;

		if (s->size != size)
			continue;
		while (lo <= hi) {
			int mid = (lo + hi) / 2;
			uint32_t c = rd32(s->cps + 4 * mid);

			if (c < (uint32_t)cp) {
				lo = mid + 1;
			} else if (c > (uint32_t)cp) {
				hi = mid - 1;
			} else {
				const uint8_t *r = s->glyphs + REC * mid;

				if (!rec_ok(s, r))
					return 0;
				g->off = rd32(r);
				g->w = r[4];
				g->h = r[5];
				g->xoff = (int8_t)r[6];
				g->yoff = (int8_t)r[7];
				g->adv = (int)rd16(r + 8);
				g->alpha = s->alpha;
				return 1;
			}
		}
		return 0;
	}
	return 0;
}

/* the Arabic block, its supplements and its presentation forms: the
 * Arabic table has them (and nothing else) */
static int arabic_cp(int cp)
{
	return (cp >= 0x0600 && cp <= 0x08FF) ||
	       (cp >= 0xFB50 && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF);
}

/* the Thai block: the Thai table has it (and nothing else) */
static int thai_cp(int cp)
{
	return cp >= 0x0E00 && cp <= 0x0E7F;
}

int cjk_thai_upper(int cp)
{
	return cp == 0x0E31 || (cp >= 0x0E34 && cp <= 0x0E37) ||
	       cp == 0x0E47;
}

int cjk_thai_raised(int cp)
{
	/* the four tone marks, and THANTHAT U+0E4C: it sits after an upper
	 * vowel in สิทธิ์ (App permissions), overprinting U+0E34 without
	 * its raised copy */
	return (cp >= 0x0E48 && cp <= 0x0E4B) || cp == 0x0E4C;
}

/* the Thai table's glyph of cp, at the size asked for or at the nearest
 * size it was baked at (the raised copies are only there) */
static int find_thai(int size, int cp, struct cjk_glyph *g)
{
	int i, best = -1, bestd = 0;

	if (find(&tab[TH], size, cp, g))
		return 1;
	for (i = 0; i < tab[TH].nsizes; i++) {
		int s = tab[TH].s[i].size;
		int d = s > size ? s - size : size - s;

		if (best < 0 || d < bestd || (d == bestd && s > best)) {
			best = s;
			bestd = d;
		}
	}
	return best >= 0 && find(&tab[TH], best, cp, g);
}

int cjk_glyph_raised(int size, int cp, struct cjk_glyph *g)
{
	if (!cjk_thai_raised(cp))
		return 0;
	return find_thai(size, cp + CJK_RAISED, g);
}

/* the glyph of cp as the text draws it (exact 0), or only at the size
 * asked for (exact 1: gfx_text_has() asks whether a size has the glyphs;
 * the nearest-size fallback would answer for the nearest size that does
 * -- clockpick's 48 px AM/PM then draws the 24 px glyph 10 px low) */
static int glyph_at(int size, int cp, struct cjk_glyph *g, int exact)
{
	int first = prefer_jp ? JP : SC;
	int own = arabic_cp(cp) ? AR : thai_cp(cp) ? TH : -1;
	int sizes[NTAB * MAX_SIZES], n = 0, i, j, k;

	if (own >= 0) {
		/* a script table of its own: the CJK tables' order does not
		 * concern it */
		if (find(&tab[own], size, cp, g))
			return 1;
	} else if (find(&tab[first], size, cp, g) ||
		   find(&tab[!first], size, cp, g)) {
		return 1;
	}
	if (exact)
		return 0;
	/* not baked at this size (the common characters of game names are
	 * at 16 and 20 only): the nearest size that has it, the larger one
	 * when two are as near */
	for (k = 0; k < NTAB; k++)
		for (i = 0; i < tab[k].nsizes; i++) {
			int s = tab[k].s[i].size;

			for (j = 0; j < n && sizes[j] != s; j++)
				;
			if (j == n && s != size)
				sizes[n++] = s;
		}
	for (i = 1; i < n; i++)
		for (j = i; j > 0; j--) {
			int a = sizes[j - 1], b = sizes[j];
			int da = a > size ? a - size : size - a;
			int db = b > size ? b - size : size - b;

			if (db < da || (db == da && b > a)) {
				sizes[j - 1] = b;
				sizes[j] = a;
			}
		}
	for (i = 0; i < n; i++) {
		if (own >= 0) {
			if (find(&tab[own], sizes[i], cp, g))
				return 1;
		} else if (find(&tab[first], sizes[i], cp, g) ||
			   find(&tab[!first], sizes[i], cp, g)) {
			return 1;
		}
	}
	return 0;
}

int cjk_glyph(int size, int cp, struct cjk_glyph *g)
{
	return glyph_at(size, cp, g, 0);
}

int cjk_glyph_exact(int size, int cp, struct cjk_glyph *g)
{
	return glyph_at(size, cp, g, 1);
}
