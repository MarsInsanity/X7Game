// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * gamelist - the gamelist.xml reader and writer: the scraper app
 * writes display names into a per-system gamelist.xml, the reader
 * turns them into the game lists, and rename/delete edit the file in
 * place, keeping everything else byte for byte.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "games.h"
#include "gamelist.h"

/* ------------------------------------------------------- gamelist.xml */

/* The scraper app (a PC app, coming) writes, per system folder, a
 * RecalBox/EmulationStation gamelist.xml with the display names, and the
 * label pictures the frontend draws in media/x7/. The names and the
 * small extra fields (rating, year, genre, players, developer,
 * publisher) are read here; the description is read only when a page
 * asks for it (gmeta.c), never kept in the list.
 *
 * The parser is small on purpose (no XML library on the console). It
 * runs in two passes: the whole file is scanned as raw text first (the
 * <game>/<folder> elements and the ranges of their field texts are
 * recorded), and only afterwards the entities and CDATA sections of the
 * recorded ranges are decoded in place. Decoding only ever makes
 * the text shorter, so the recorded offsets stay valid, and scanning
 * raw text means a '<' that decoding produced (from "&lt;" for
 * example) can never be mistaken for markup. Anything malformed is
 * ignored instead of failing. */

#define GAMELIST_MAX	(16u << 20)	/* a bigger file: ignore it */
#define GAMELIST_ENTRIES \
	(1u << 16)			/* more entries: keep the first ones */

struct gl_entry {
	const char *path, *name;	/* decoded, into the file buffer */
	char *ps, *pe, *ns, *ne;	/* the raw text ranges, pass 1; ns
					   NULL: it has no name */
	char *rating, *rating_e;	/* the extra elements' raw ranges */
	char *date, *date_e;
	char *genre, *genre_e;
	char *players, *players_e;
	char *developer, *developer_e;
	char *publisher, *publisher_e;
	char *desc, *desc_e;		/* raw, never decoded here: its place
					   in the file is what is kept */
	char *hidden, *hidden_e;	/* EmulationStation's <hidden> */
	char *favorite, *favorite_e;	/* EmulationStation's <favorite> */
	int seq;			/* its place in the file, for ties */
};

/* the '>' that ends the tag at p; NULL when another '<' or the end comes
 * first (malformed). Attributes may hold quoted '>'s. */
static const char *tag_end(const char *p, const char *end)
{
	int quote = 0;

	for (; p < end; p++) {
		if (quote) {
			if (*p == quote)
				quote = 0;
		} else if (*p == '"' || *p == '\'') {
			quote = *p;
		} else if (*p == '>') {
			return p;
		} else if (*p == '<') {
			return NULL;
		}
	}
	return NULL;
}

/* the next '<' at or after p, end when there is none. All markup starts with
 * one, and most of a gamelist is description text: memchr() takes that in
 * words, not in bytes */
static char *next_lt(const char *p, const char *end)
{
	const char *q = p < end ? memchr(p, '<', (size_t)(end - p)) : NULL;

	return (char *)(q ? q : end);
}

/* does the tag at p start with <name, and is the name complete (the
 * character after it ends the tag name)? */
static int tag_is(const char *p, const char *end, const char *name)
{
	size_t l;

	if (p >= end || *p != *name)
		return 0;	/* most of them: a file has ten tags a game */
	l = strlen(name);
	return (size_t)(end - p) > l && !memcmp(p, name, l) &&
	       (p[l] == '>' || p[l] == '/' || p[l] == ' ' || p[l] == '\t' ||
		p[l] == '\r' || p[l] == '\n');
}

/* cp as UTF-8 into w; the number of bytes written */
static int gl_utf8(unsigned long cp, char *w)
{
	if (cp < 0x80) {
		*w++ = (char)cp;
	} else if (cp < 0x800) {
		*w++ = (char)(0xC0 | (cp >> 6));
		*w++ = (char)(0x80 | (cp & 0x3F));
	} else if (cp < 0x10000) {
		*w++ = (char)(0xE0 | (cp >> 12));
		*w++ = (char)(0x80 | ((cp >> 6) & 0x3F));
		*w++ = (char)(0x80 | (cp & 0x3F));
	} else {
		*w++ = (char)(0xF0 | (cp >> 18));
		*w++ = (char)(0x80 | ((cp >> 12) & 0x3F));
		*w++ = (char)(0x80 | ((cp >> 6) & 0x3F));
		*w++ = (char)(0x80 | (cp & 0x3F));
	}
	return cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
}

/* decode the text [s, end) in place: the XML entities (the numeric ones
 * as UTF-8), CDATA sections unwrapped (their content is raw), and a
 * '<' that does not open a complete CDATA section ends the text
 * (malformed). The result is NUL-terminated; the new end is returned. */
static char *gl_decode(char *s, const char *end)
{
	char *w = s;
	const char *r = s;

	while (r < end) {
		if (*r == '<' && (size_t)(end - r) >= 9 &&
		    !memcmp(r, "<![CDATA[", 9)) {
			const char *c = r + 9, *q;

			while (c + 2 < end &&
			       !(c[0] == ']' && c[1] == ']' && c[2] == '>'))
				c++;
			if (c + 2 >= end)
				break;	/* unclosed: the text ends */
			for (q = r + 9; q < c; )
				*w++ = *q++;
			r = c + 3;	/* the "]]>" */
			continue;
		}
		if (*r == '&') {
			const char *semi = memchr(r, ';', (size_t)(end - r));
			static const struct {
				const char *name;
				char c;
			} named[] = {
				{ "&amp;", '&' }, { "&lt;", '<' },
				{ "&gt;", '>' }, { "&quot;", '"' },
				{ "&apos;", '\'' },
			};
			size_t i;
			int hit = 0;

			if (semi && (size_t)(semi - r) <= 12) {
				for (i = 0;
				     i < sizeof(named) / sizeof(named[0]);
				     i++) {
					size_t l = strlen(named[i].name);

					if ((size_t)(semi - r + 1) == l &&
					    !memcmp(r, named[i].name, l)) {
						*w++ = named[i].c;
						r = semi + 1;
						hit = 1;
						break;
					}
				}
			}
			if (hit)
				continue;
			if (semi && semi > r + 2 && r[1] == '#') {
				const char *q = r + 2;
				unsigned long cp = 0, base = 10;
				int digits = 0, bad = 0;

				if (*q == 'x' || *q == 'X') {
					q++;
					base = 16;
				}
				for (; q < semi; q++) {
					int v;

					if (*q >= '0' && *q <= '9')
						v = *q - '0';
					else if (base == 16 &&
					    ((*q >= 'a' && *q <= 'f') ||
					     (*q >= 'A' && *q <= 'F')))
						v = (*q | 0x20) - 'a' + 10;
					else {
						bad = 1;
						break;
					}
					if (cp > (0x10FFFFUL - base) / base) {
						bad = 1;
						break;
					}
					cp = cp * base + v;
					digits++;
				}
				if (!bad && digits && cp && cp <= 0x10FFFFUL &&
				    (cp < 0xD800UL || cp > 0xDFFFUL)) {
					w += gl_utf8(cp, w);
					r = semi + 1;
					continue;
				}
			}
			/* not an entity: keep the '&' as it is */
			*w++ = *r++;
			continue;
		}
		if (*r == '<')
			break;		/* a stray '<': the text ends here */
		*w++ = *r++;
	}
	*w = 0;
	return (char *)r;
}

/* trim the surrounding whitespace of the decoded text in place */
char *gl_trim(char *s)
{
	char *e;

	e = s + strlen(s);
	while (s < e && (*s == ' ' || *s == '\t' || *s == '\r' ||
			 *s == '\n'))
		s++;
	while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' ||
			 e[-1] == '\n'))
		e--;
	*e = 0;
	return s;
}

/* squeeze the whitespace of a name: every run of characters at or below
 * a space becomes a single space and the ends are trimmed (a formatted
 * gamelist spreads its tags over lines; the name must not inherit that) */
char *gl_squeeze(char *s)
{
	char *w = s;
	const char *r = s;
	int pend;	/* a blank was seen: a space is pending */

	pend = 0;
	for (; *r; r++) {
		if ((unsigned char)*r <= 0x20) {
			pend = 1;
			continue;
		}
		if (pend && w > s)	/* a space between two words */
			*w++ = ' ';
		pend = 0;
		*w++ = *r;
	}
	*w = 0;		/* a pending space at the end is dropped */
	return s;
}

/* the end of the CDATA section at p (p points at its '<'): past the
 * ]]>, or the end of the text when the section is never closed. The
 * content of a CDATA section is data, so the scanners jump over a
 * section whole instead of reading markup into it */
static char *cdata_end(char *p, char *end)
{
	char *c = p + 9;	/* past "<![CDATA[" */

	while (c + 2 < end && !(c[0] == ']' && c[1] == ']' && c[2] == '>'))
		c++;
	return c + 2 < end ? c + 3 : end;
}

/* the RAW text range of the element whose tag is at p (after its '<'):
 * *ts is the first text character, *te the end - the next '<' that does
 * not open a complete CDATA section (an unclosed one ends the text at
 * its '<', like gl_decode()), or end. 0 when the tag is malformed. The
 * text is NOT decoded: pass 1 must see raw markup only */
static int text_at(char *p, char *end, char **ts, char **te)
{
	char *o = (char *)tag_end(p, end);	/* the '>' of the tag */

	if (!o)
		return 0;
	o++;
	*ts = o;
	for (*te = o; (*te = next_lt(*te, end)) < end; ) {
		if ((size_t)(end - *te) >= 9 &&
		    !memcmp(*te, "<![CDATA[", 9)) {
			char *c = *te + 9;

			while (c + 2 < end &&
			       !(c[0] == ']' && c[1] == ']' && c[2] == '>'))
				c++;
			if (c + 2 >= end)
				break;	/* unclosed: text ends */
			*te = c + 3;
			continue;
		}
		break;		/* a stray '<': the text ends */
	}
	return 1;
}

/* the text (text_at()) of the first <tag> element at or after p (up to
 * end). 1 when it is there, 0 when there is no such element or its tag is
 * malformed */
static int tag_text(char *p, char *end, const char *tag, char **ts,
		    char **te)
{
	for (; (p = next_lt(p, end)) < end; p++) {
		if ((size_t)(end - p) >= 9 && !memcmp(p, "<![CDATA[", 9)) {
			p = cdata_end(p, end) - 1;
			continue;
		}
		if (tag_is(p + 1, end, tag))
			return text_at(p + 1, end, ts, te);
	}
	return 0;
}

/* the fields of a game that the list takes from the file */
enum {
	F_PATH, F_NAME, F_RATING, F_DATE, F_GENRE, F_PLAYERS, F_DEVELOPER,
	F_PUBLISHER, F_DESC, F_HIDDEN, F_FAVORITE, F_N
};

struct gl_text {
	char *s, *e;		/* the raw text's range; NULL: not there */
};

/* tag_text() for all of them at once: one way through the element, not one
 * for each field. Most of an element is its description, and it was read
 * eleven times: a second and more for a list of thousands of games */
static void all_texts(char *p, char *end, struct gl_text r[F_N])
{
	static const char *const tag[F_N] = {
		/* i18n: no */	/* the file's own words */
		"path", "name", "rating", "releasedate", "genre", "players",
		/* i18n: no */
		"developer", "publisher", "desc", "hidden", "favorite",
	};
	unsigned left = (1u << F_N) - 1;	/* not met yet */
	int i;

	memset(r, 0, F_N * sizeof(r[0]));
	for (; left && (p = next_lt(p, end)) < end; p++) {
		if ((size_t)(end - p) >= 9 && !memcmp(p, "<![CDATA[", 9)) {
			p = cdata_end(p, end) - 1;
			continue;
		}
		if (p[1] == '/')
			continue;	/* the end of an element */
		for (i = 0; i < F_N; i++)
			if ((left & (1u << i)) && tag_is(p + 1, end, tag[i])) {
				/* the first one counts, also a damaged one */
				left &= ~(1u << i);
				if (!text_at(p + 1, end, &r[i].s, &r[i].e))
					r[i].s = r[i].e = NULL;
				break;
			}
	}
}

/* decode and trim an optional range in place */
static void opt_decode(char **s, char *e)
{
	if (*s) {
		gl_decode(*s, e);
		*s = gl_trim(*s);
	}
}

/* the next <game or <folder opening tag at or after p, or NULL: the
 * tags inside a CDATA section are data, not elements */
static char *find_elem(char *p, char *end)
{
	for (; (p = next_lt(p, end)) + 1 < end; p++) {
		if ((size_t)(end - p) >= 9 && !memcmp(p, "<![CDATA[", 9)) {
			p = cdata_end(p, end) - 1;
			continue;
		}
		if (tag_is(p + 1, end, "game") ||
		    tag_is(p + 1, end, "folder"))
			return p;
	}
	return NULL;
}

/* the entry's path for matching: the scraper usually writes it relative
 * to the folder with a leading "./", which is not part of the path */
static const char *gl_path(const struct gl_entry *e)
{
	return !strncmp(e->path, "./", 2) ? e->path + 2 : e->path;
}

/* copy a gamelist name into g->name; a name that does not fit is cut
 * before the character that would not fit whole (UTF-8), and a broken
 * sequence counts as its lead byte alone (the continuation bytes are
 * checked, so a truncated name at the end of the buffer is never read
 * past its NUL) */
void set_name(struct ggame *g, const char *name)
{
	size_t n;

	for (n = 0; name[n]; ) {
		unsigned char c = (unsigned char)name[n];
		size_t k = c < 0x80 ? 1 : c >= 0xF0 ? 4 :
			   c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
		size_t i;

		if (n + k > sizeof(g->name) - 1)
			break;
		/* the continuation bytes must be of the right form; a
		 * NUL fails the test, so nothing is read past it */
		for (i = 1; i < k; i++)
			if (((unsigned char)name[n + i] & 0xC0) != 0x80)
				break;
		if (i < k) {
			n++;	/* broken: the lead byte alone */
			continue;
		}
		n += k;
	}
	memcpy(g->name, name, n);
	g->name[n] = 0;
}

/* the parsed entries, sorted by path, and by their place in the file
 * when the paths are equal: the matcher takes the first entry of a
 * path, so two entries for one path must not swap places */
static int by_path(const void *a, const void *b)
{
	const struct gl_entry *x = a, *y = b;
	int c = strcmp(gl_path(x), gl_path(y));

	return c ? c : x->seq - y->seq;
}

/* the first entry whose path is at or after p: the exact-match lookup
 * and the "inside the folder" tier both need the start of the range */
static size_t path_lower(const struct gl_entry *ent, size_t n, const char *p)
{
	size_t lo = 0, hi = n;

	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;

		if (strcmp(gl_path(&ent[mid]), p) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

/* the entry whose path is exactly p, or NULL: the entries are sorted
 * by path and, within one path, by their place in the file, so the
 * first entry of the range is the one that wins when a path occurs
 * twice in the file */
static const struct gl_entry *find_path(const struct gl_entry *ent, size_t n,
					const char *p)
{
	size_t k = path_lower(ent, n, p);

	if (k < n && strcmp(gl_path(&ent[k]), p) == 0)
		return &ent[k];
	return NULL;
}

/* the entry that names the game whose startable file, relative to the
 * system folder, is <rel>: the file the scan chose, then the sub-folder
 * entry, then the lowest path inside that folder (the gamelist may name
 * another disc than the one the scan picked). An entry whose name
 * squeezed to nothing is skipped for the first two tiers, exactly as the
 * reader skips it. Shared by the names/metadata pass and the on-demand
 * description reader, so both land on the same element. */
static const struct gl_entry *gl_hit_for(const struct gl_entry *ent, size_t n,
					 const char *rel, size_t klen)
{
	const struct gl_entry *hit;
	/* the game's folder is the first klen bytes of the path (its entry
	 * key); a game that is its own file has none */
	const char *slash = klen && klen < strlen(rel) ? rel + klen :
			    klen ? NULL : strchr(rel, '/');
	char fold[512];
	size_t fl, k;

	hit = find_path(ent, n, rel);
	if (hit && !hit->name[0])
		hit = NULL;
	if (!hit && slash) {
		fl = (size_t)(slash - rel);
		if (fl + 1 >= sizeof(fold))
			return NULL;
		memcpy(fold, rel, fl);
		fold[fl] = 0;
		hit = find_path(ent, n, fold);
		if (hit && !hit->name[0])
			hit = NULL;
		if (!hit) {
			fold[fl] = '/';
			fold[fl + 1] = 0;
			k = path_lower(ent, n, fold);
			if (k < n && !strncmp(gl_path(&ent[k]), fold, fl + 1))
				hit = &ent[k];
		}
	}
	return hit;
}

/* The entry of the folder a game used to be (ggame.lklen: the folder was
 * one game, the gamelist knew it by the folder's name and the started
 * file's path): the folder's own element, none below it. */
static const struct gl_entry *gl_hit_legacy(const struct gl_entry *ent,
					    size_t n, const char *rel,
					    size_t lklen)
{
	char fold[512];
	const struct gl_entry *hit;

	if (lklen + 1 >= sizeof(fold))
		return NULL;
	memcpy(fold, rel, lklen);
	fold[lklen] = 0;
	hit = find_path(ent, n, fold);
	return hit && hit->name[0] ? hit : NULL;
}

static int by_str(const void *a, const void *b)
{
	return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* is the path of the first l bytes of p, or with inside one below it, in
 * the sorted list m? */
static int mark_at(const char *const *m, size_t n, const char *p, size_t l,
		   int inside)
{
	char key[514];
	size_t lo = 0, hi = n;

	if (l + 2 > sizeof(key))
		return 0;
	memcpy(key, p, l);
	if (inside)
		key[l++] = '/';
	key[l] = 0;
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;

		if (strcmp(m[mid], key) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo < n && !(inside ? strncmp(m[lo], key, l) :
				    strcmp(m[lo], key));
}

/* Is the game a favourite? m has the paths of the marked elements. The mark
 * counts in each element that stands for the game, whichever its name comes
 * from and with no name in it, too (a Rename to nothing takes them away):
 * its file's, its folder's or one inside that (klen as in gl_hit_for()),
 * the one its folder had as one game (lklen). gamelist_set_favorite() takes
 * it out of all of these */
static int gl_marked(const char *const *m, size_t n, const char *rel,
		     size_t klen, size_t lklen)
{
	size_t rl = strlen(rel), fl = klen ? klen : strcspn(rel, "/");

	return n && (mark_at(m, n, rel, rl, 0) ||
		     (fl < rl && (mark_at(m, n, rel, fl, 0) ||
				  mark_at(m, n, rel, fl, 1))) ||
		     (lklen && mark_at(m, n, rel, lklen, 0)));
}

/* The gamelist.xml of the system folder <base>: its <name>s replace the
 * file-name-derived display names of the games of g[]. Matching is on
 * the <path> (relative to the folder, a leading "./" stripped), best
 * match winning: the file the scan chose, then the folder entry itself,
 * then any path inside the folder (the gamelist of a sub-folder game
 * may name another disc than the one the scan picked). Matching can
 * change the names, so the caller sorts the games afterwards. A
 * missing, big or malformed file is ignored. */
void apply_gamelist(const char *base, struct ggame *g, int ng)
{
	struct stat st;
	char path[700];
	char *buf, *end, *p;
	struct gl_entry *ent = NULL;
	const char **mark = NULL;	/* the paths of the marked ones */
	size_t nent = 0, ecap = 0, nmark = 0, bl = strlen(base), k;
	int i, j, parsing = 1;
	FILE *f;

	/* an entry the gamelist does not know keeps empty fields; rating
	 * -1 is "none", which calloc's zeroes would say is a zero-star
	 * rating */
	for (i = 0; i < ng; i++) {
		gmeta_clear(&g[i].meta);
		g[i].fav = 0;
	}
	snprintf(path, sizeof(path), "%s/gamelist.xml", base);
	f = fopen(path, "re");
	if (!f)
		return;
	/* the buffer is the size of the file (a gamelist is a few kB;
	 * reserving the cap for every system folder would waste the
	 * little memory the console has); a file above the cap is
	 * ignored, as before; anything that is not a regular file
	 * (a folder, a device node) is not a gamelist either */
	if (fstat(fileno(f), &st) || !S_ISREG(st.st_mode) ||
	    st.st_size < 0 ||
	    (unsigned long long)st.st_size > GAMELIST_MAX) {
		fclose(f);
		return;
	}
	buf = malloc((size_t)st.st_size + 1);
	if (!buf) {
		fclose(f);
		return;
	}
	{
		size_t n = fread(buf, 1, (size_t)st.st_size, f);

		fclose(f);
		if (n != (size_t)st.st_size) {
			free(buf);	/* short read: ignore the file */
			return;
		}
		buf[n] = 0;
		end = buf + n;
	}
	if (!*buf) {
		free(buf);
		return;
	}

	/* comments out: their text is not data (spaces keep the offsets);
	 * an unclosed comment ends the file - what follows it cannot be
	 * told apart from data. The CDATA sections are jumped over whole:
	 * a comment marker inside one is data */
	p = buf;
	for (;;) {
		char *c = NULL, *q, *z;

		while ((p = next_lt(p, end)) < end) {
			if ((size_t)(end - p) >= 9 &&
			    !memcmp(p, "<![CDATA[", 9)) {
				p = cdata_end(p, end);
				continue;
			}
			if ((size_t)(end - p) >= 4 && !memcmp(p, "<!--", 4)) {
				c = p;
				break;
			}
			p++;
		}
		if (!c)
			break;
		q = memmem(c + 4, end - c - 4, "-->", 3);
		if (!q) {
			end = c;
			break;
		}
		for (z = c; z < q + 3; z++)
			*z = ' ';
		p = q + 3;
	}
	/* pass 1: the elements and their RAW text ranges (the scanning
	 * must not see decoded text: a "&lt;name&gt;" inside a name must
	 * not be taken for markup) */
	p = buf;
	while (parsing && (p = find_elem(p, end)) != NULL) {
		char *o = (char *)tag_end(p + 1, end);	/* the '>' */
		struct gl_text r[F_N];
		char *lim;

		if (!o) {
			p++;		/* malformed tag: skip it */
			continue;
		}
		/* the element's text ends at the next element or at the
		 * end (the elements do not nest) */
		lim = find_elem(o + 1, end);
		if (!lim)
			lim = end;
		all_texts(o + 1, lim, r);
		/* (without a name it is no entry, only its mark counts) */
		if (r[F_PATH].s < r[F_PATH].e &&
		    (r[F_NAME].s < r[F_NAME].e || r[F_FAVORITE].s)) {
			if (nent == GAMELIST_ENTRIES) {
				parsing = 0;	/* keep the first ones */
			} else if (nent == ecap) {
				size_t ncap = ecap ? ecap * 2 : 16;
				struct gl_entry *nx = realloc(ent,
						      ncap * sizeof(*ent));

				if (!nx) {
					parsing = 0;	/* keep what we have */
				} else {
					ent = nx;
					ecap = ncap;
				}
			}
			if (parsing) {
				struct gl_entry *e = &ent[nent];

				e->ps = r[F_PATH].s;
				e->pe = r[F_PATH].e;
				e->ns = r[F_NAME].s < r[F_NAME].e ?
					r[F_NAME].s : NULL;
				e->ne = r[F_NAME].e;
				e->rating = r[F_RATING].s;
				e->rating_e = r[F_RATING].e;
				e->date = r[F_DATE].s;
				e->date_e = r[F_DATE].e;
				e->genre = r[F_GENRE].s;
				e->genre_e = r[F_GENRE].e;
				e->players = r[F_PLAYERS].s;
				e->players_e = r[F_PLAYERS].e;
				e->developer = r[F_DEVELOPER].s;
				e->developer_e = r[F_DEVELOPER].e;
				e->publisher = r[F_PUBLISHER].s;
				e->publisher_e = r[F_PUBLISHER].e;
				e->desc = r[F_DESC].s;
				e->desc_e = r[F_DESC].e;
				e->hidden = r[F_HIDDEN].s;
				e->hidden_e = r[F_HIDDEN].e;
				e->favorite = r[F_FAVORITE].s;
				e->favorite_e = r[F_FAVORITE].e;
				e->seq = (int)nent;	/* file order */
				nent++;
			}
		}
		p = lim;		/* the next element, found already */
	}

	/* pass 2: decode the recorded text ranges now that the whole file
	 * has been scanned; decoding only shrinks, so the recorded
	 * offsets and the pointers stay valid. The paths keep their
	 * trimmed whitespace (they are the match keys), the names are
	 * squeezed */
	for (j = 0; j < (int)nent; j++) {
		gl_decode(ent[j].ps, ent[j].pe);
		ent[j].path = gl_trim(ent[j].ps);
		if (ent[j].ns) {
			gl_decode(ent[j].ns, ent[j].ne);
			ent[j].name = gl_squeeze(ent[j].ns);
		}
		opt_decode(&ent[j].rating, ent[j].rating_e);
		opt_decode(&ent[j].date, ent[j].date_e);
		opt_decode(&ent[j].genre, ent[j].genre_e);
		opt_decode(&ent[j].players, ent[j].players_e);
		opt_decode(&ent[j].developer, ent[j].developer_e);
		opt_decode(&ent[j].publisher, ent[j].publisher_e);
		opt_decode(&ent[j].hidden, ent[j].hidden_e);
		opt_decode(&ent[j].favorite, ent[j].favorite_e);
		nmark += gmeta_true(ent[j].favorite) != 0;
	}
	if (nmark)
		mark = malloc(nmark * sizeof(*mark));
	nmark = 0;
	for (k = 0, j = 0; j < (int)nent; j++) {
		if (mark && gmeta_true(ent[j].favorite))
			mark[nmark++] = gl_path(&ent[j]);
		if (ent[j].ns)
			ent[k++] = ent[j];
	}
	nent = k;
	if (nmark > 1)
		qsort(mark, nmark, sizeof(*mark), by_str);
	if (nent > 1)
		qsort(ent, nent, sizeof(*ent), by_path);

	for (i = 0; i < ng; i++) {
		const char *rel;
		const struct gl_entry *hit;

		/* a folder the scraper went through: a file it has no
		 * entry for is one it did not find (Customization can hide
		 * those) */
		if (nent)
			g[i].meta.flags |= GMETA_SCRAPED;
		/* the game's file is under the folder's path: the part
		 * below it is what the gamelist <path> speaks of */
		if (strncmp(g[i].file, base, bl) || g[i].file[bl] != '/')
			continue;
		rel = g[i].file + bl + 1;
		if (!rel[0])
			continue;
		g[i].fav = (unsigned char)gl_marked(mark, nmark, rel,
						    g[i].klen, g[i].lklen);
		hit = gl_hit_for(ent, nent, rel, g[i].klen);
		if (!hit && g[i].lklen)
			hit = gl_hit_legacy(ent, nent, rel, g[i].lklen);
		if (!hit)
			continue;
		if (hit->name[0])
			set_name(&g[i], hit->name);
		gmeta_fill(&g[i].meta, hit->rating, hit->date, hit->genre,
			   hit->players, hit->developer, hit->publisher);
		g[i].meta.flags = GMETA_SCRAPED | GMETA_LISTED |
			(gmeta_notgame_name(hit->name) ? GMETA_NOTGAME : 0) |
			(gmeta_true(hit->hidden) ? GMETA_HIDDEN : 0);
		/* where its description is in the file (comments were
		 * blanked to spaces of the same length, so the offsets
		 * are the file's): Game info reads just that */
		if (hit->desc && hit->desc_e > hit->desc) {
			g[i].meta.desc_off = (uint32_t)(hit->desc - buf);
			g[i].meta.desc_len = (uint32_t)(hit->desc_e -
							hit->desc);
		}
		g[i].meta.gl_size = (uint32_t)st.st_size;
	}

	free(mark);
	free(ent);
	free(buf);
}

/* ------------------------------------------------- writing gamelist.xml */

/* The rename and the delete write the gamelist back: the elements that
 * change are found on a copy of the file with its comments blanked to
 * spaces (the same length as before), and the edits go to the original
 * buffer at the same offsets, so comments and everything else the
 * frontend does not know survive byte for byte. A file that is not a
 * gamelist this build can write (no </gameList>, more elements than
 * GL_WRITE_MAX, malformed where an edit must go) is left alone. */

#define GL_WRITE_MAX	65536		/* more elements: too big to edit */

struct gl_welem {
	char *open;		/* the '<' that opens the element */
	char *cclose;		/* the '<' that opens its closing tag, or NULL */
	char *close;		/* past the '>' that closes it, or NULL */
	char *body;		/* past the opening tag */
	char *lim;		/* the next element, or the scan end */
	int has_path;
	char *ps, *pe;		/* the raw <path> text range */
	int has_name;
	char *ms, *me;		/* the whole <name> element */
	char *ns, *ne;		/* its raw text range */
	int listed;		/* the reader takes this element: it has
				   a path and some name text */
	char *rs, *re;		/* the name text the reader reads */
};

struct gl_rm {
	size_t from, to;	/* a range of the file to remove */
};

/* the text as XML element text: & < > " ' as entities; the result is
 * NUL-terminated in dst, which keeps at most n-1 bytes of it */
static void gl_escape(char *dst, size_t n, const char *s)
{
	size_t m = 0;

	for (; *s; s++) {
		static const struct {
			char c;
			const char *e;
		} map[] = {
			{ '&', "&amp;" }, { '<', "&lt;" }, { '>', "&gt;" },
			{ '"', "&quot;" }, { '\'', "&apos;" },
		};
		const char *rep = NULL;
		size_t i;

		for (i = 0; i < sizeof(map) / sizeof(map[0]); i++)
			if (map[i].c == *s) {
				rep = map[i].e;
				break;
			}
		if (!rep) {
			if (m + 1 >= n)
				break;
			dst[m++] = *s;
			continue;
		}
		/* the whole entity or nothing: a half written entity
		 * would be malformed XML */
		{
			size_t rl = strlen(rep);

			if (m + rl >= n)
				break;
			memcpy(dst + m, rep, rl);
			m += rl;
		}
	}
	dst[m] = 0;
}

/* replace the bytes [from, to) of *bufp (its length in *lenp) with
 * text (NULL removes them): the buffer is grown or shrunk and stays
 * NUL-terminated; 0 ok, -1 out of memory */
static int gl_splice(char **bufp, size_t *lenp, size_t from, size_t to,
		     const char *text)
{
	size_t nl = text ? strlen(text) : 0;
	size_t total = from + nl + (*lenp - to);
	char *nb = malloc(total + 1);

	if (!nb)
		return -1;
	memcpy(nb, *bufp, from);
	if (nl)
		memcpy(nb + from, text, nl);
	memcpy(nb + from + nl, *bufp + to, *lenp - to);
	nb[total] = 0;
	free(*bufp);
	*bufp = nb;
	*lenp = total;
	return 0;
}

/* read the gamelist of <base> into a malloc'd NUL-terminated buffer
 * (*lenp: its size). 0 ok, -1 there is no file, -2 damaged (not a
 * regular file, above the cap, a short read, or the file could not be
 * opened for any other reason), -3 out of memory */
static int gl_read(const char *base, char **bufp, size_t *lenp)
{
	char path[700];
	struct stat st;
	FILE *f;
	char *buf;
	size_t n;

	snprintf(path, sizeof(path), "%s/gamelist.xml", base);
	f = fopen(path, "re");
	if (!f)
		/* no file is a fine nothing to do; any other failure
		 * (no permission, a folder in the way) means the file
		 * is there but cannot be read: damaged */
		return errno == ENOENT ? -1 : -2;
	if (fstat(fileno(f), &st) || !S_ISREG(st.st_mode) ||
	    st.st_size < 0 ||
	    (unsigned long long)st.st_size > GAMELIST_MAX) {
		fclose(f);
		return -2;
	}
	buf = malloc((size_t)st.st_size + 1);
	if (!buf) {
		fclose(f);
		return -3;
	}
	n = fread(buf, 1, (size_t)st.st_size, f);
	fclose(f);
	if (n != (size_t)st.st_size) {
		free(buf);	/* short read: not a gamelist */
		return -2;
	}
	if (memchr(buf, 0, n)) {
		free(buf);	/* NUL byte: not XML text */
		return -2;
	}
	buf[n] = 0;
	*bufp = buf;
	*lenp = n;
	return 0;
}

/* copy the text src into dst (capacity n, NUL included) without cutting
 * a UTF-8 character in half; a broken sequence counts as its lead byte
 * alone. Returns the bytes written. */
static size_t copy_utf8(char *dst, size_t n, const char *src)
{
	size_t m = 0;

	for (; src[m]; ) {
		unsigned char c = (unsigned char)src[m];
		size_t k = c < 0x80 ? 1 : c >= 0xF0 ? 4 :
			   c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
		size_t i;

		if (m + k > n - 1)
			break;
		for (i = 1; i < k; i++)
			if (((unsigned char)src[m + i] & 0xC0) != 0x80)
				break;
		if (i < k) {
			dst[m] = src[m];	/* the lead byte alone */
			m++;
			continue;
		}
		memcpy(dst + m, src + m, k);
		m += k;
	}
	dst[m] = 0;
	return m;
}

/* the typographic marks the font does not have (it is Latin-1) as their
 * plain forms: quotes, the ellipsis, the dashes, the bullet. In place:
 * none is longer than its UTF-8 sequence */
static void ascii_marks(char *s)
{
	static const struct {
		const char *u, *a;
	} map[] = {
		{ "\xE2\x80\x98", "'" }, { "\xE2\x80\x99", "'" },
		{ "\xE2\x80\x9A", "'" }, { "\xE2\x80\x9B", "'" },
		{ "\xE2\x80\x9C", "\"" }, { "\xE2\x80\x9D", "\"" },
		{ "\xE2\x80\x9E", "\"" }, { "\xE2\x80\xA6", "..." },
		{ "\xE2\x80\x93", "-" }, { "\xE2\x80\x94", "-" },
		{ "\xE2\x80\x92", "-" }, { "\xE2\x80\x95", "-" },
		{ "\xE2\x80\xA2", "*" }, { "\xE2\x80\xB2", "'" },
		{ "\xE2\x80\xB3", "\"" },
	};
	char *r = s, *w = s;
	size_t i;

	while (*r) {
		if ((unsigned char)*r == 0xE2) {
			for (i = 0; i < sizeof(map) / sizeof(map[0]); i++)
				if (!strncmp(r, map[i].u, 3))
					break;
			if (i < sizeof(map) / sizeof(map[0])) {
				size_t l = strlen(map[i].a);

				memcpy(w, map[i].a, l);
				w += l;
				r += 3;
				continue;
			}
		}
		*w++ = *r++;
	}
	*w = 0;
}

/* the raw description text [p, end) out to buf: decoded, trimmed, CRLF
 * (and an old lone CR) as LF so a page can draw the paragraphs without
 * a '\r', the marks the font lacks made plain */
static int desc_out(char *p, char *end, char *buf, size_t n)
{
	char *r, *w;

	gl_decode(p, end);
	p = gl_trim(p);
	for (r = w = p; *r; ) {
		if (*r == '\r') {
			*w++ = '\n';
			r++;
			if (*r == '\n')
				r++;
			continue;
		}
		*w++ = *r++;
	}
	*w = 0;
	ascii_marks(p);
	return (int)copy_utf8(buf, n, p);
}

/* a raw range decoded into a small copy: the file buffer must stay raw
 * while it is scanned (a "&lt;game&gt;" decoded in place would be read
 * as an element) */
static void decoded_copy(char *dst, size_t n, const char *s, const char *e)
{
	size_t l = (size_t)(e - s);

	if (l > n - 1)
		l = n - 1;
	memcpy(dst, s, l);
	dst[l] = 0;
	gl_decode(dst, dst + l);
}

/* The <desc> of the element that names the game whose startable file is
 * <file> (an absolute path under <base>): the same element
 * apply_gamelist() matched (gl_hit_for()'s tiers over the elements it
 * records: a path and some name text), decoded as desc_out() says. The
 * description is not kept in the game list: it is read here only when a
 * page asks for it. */
int gamelist_desc(const char *base, const char *file, size_t klen, char *buf,
		  size_t n)
{
	char *src = NULL, *end, *p;
	char *hit_s[2] = { NULL, NULL }, *hit_e[2] = { NULL, NULL };
	char *in_s = NULL, *in_e = NULL;
	char fold[512], in_path[1024];
	const char *rel;
	size_t len = 0, bl = strlen(base), fl = 0;
	int seen[2] = { 0, 0 }, vis[2] = { 0, 0 }, in_seen = 0, rc, sub;

	if (!buf || !n)
		return -1;
	buf[0] = 0;
	if (strncmp(file, base, bl) || file[bl] != '/')
		return -1;
	rel = file + bl + 1;
	if (!rel[0])
		return -1;
	/* the game's folder is the first klen bytes (its entry key); no
	 * klen: the first path component, as before */
	sub = klen ? klen < strlen(rel) : strchr(rel, '/') != NULL;
	if (sub) {
		fl = klen ? klen : (size_t)(strchr(rel, '/') - rel);
		if (fl + 1 >= sizeof(fold))
			return -1;
		memcpy(fold, rel, fl);
		fold[fl] = 0;
	}
	rc = gl_read(base, &src, &len);
	if (rc)
		return -1;
	if (!*src) {
		free(src);
		return -1;
	}
	end = src + len;
	/* the comments out, exactly as the reader does */
	p = src;
	for (;;) {
		char *c = NULL, *q, *z;

		while (p < end) {
			if ((size_t)(end - p) >= 9 &&
			    !memcmp(p, "<![CDATA[", 9)) {
				p = cdata_end(p, end);
				continue;
			}
			if ((size_t)(end - p) >= 4 && !memcmp(p, "<!--", 4)) {
				c = p;
				break;
			}
			p++;
		}
		if (!c)
			break;
		q = memmem(c + 4, end - c - 4, "-->", 3);
		if (!q) {
			end = c;
			break;
		}
		for (z = c; z < q + 3; z++)
			*z = ' ';
		p = q + 3;
	}
	p = src;
	while ((p = find_elem(p, end)) != NULL) {
		char *o = (char *)tag_end(p + 1, end);
		char *lim, *ps, *pe, *ds, *de, *ns, *ne;
		char pathc[1024], namec[512];
		const char *path;
		int tier;

		if (!o) {
			p++;
			continue;
		}
		/* the next element, found before anything is decoded: the
		 * scan goes on from there */
		lim = find_elem(o + 1, end);
		if (!lim)
			lim = end;
		/* only the elements apply_gamelist() records */
		if (!tag_text(o + 1, lim, "path", &ps, &pe) || ps >= pe ||
		    !tag_text(o + 1, lim, "name", &ns, &ne) || ns >= ne) {
			p = lim;
			continue;
		}
		decoded_copy(pathc, sizeof(pathc), ps, pe);
		path = gl_trim(pathc);
		if (!strncmp(path, "./", 2))
			path += 2;
		if (!strcmp(path, rel))
			tier = 0;
		else if (sub && !strcmp(path, fold))
			tier = 1;
		else if (sub && !strncmp(path, fold, fl) && path[fl] == '/')
			tier = 2;
		else
			tier = -1;
		if (tier < 0) {
			p = lim;
			continue;
		}
		if (!tag_text(o + 1, lim, "desc", &ds, &de))
			ds = de = NULL;
		if (tier < 2) {
			/* the first of the path wins, and an empty name
			 * makes the tier miss (as gl_hit_for() does) */
			if (!seen[tier]) {
				seen[tier] = 1;
				decoded_copy(namec, sizeof(namec), ns, ne);
				vis[tier] = gl_squeeze(namec)[0] != 0;
				if (vis[tier]) {
					hit_s[tier] = ds;
					hit_e[tier] = de;
				}
			}
		} else if (!in_seen || strcmp(path, in_path) < 0) {
			/* the lowest path inside the folder; the first of
			 * equal paths */
			in_seen = 1;
			snprintf(in_path, sizeof(in_path), "%s", path);
			in_s = ds;
			in_e = de;
		}
		p = lim;
	}
	if (vis[0]) {
		p = hit_s[0];
		end = hit_e[0];
	} else if (vis[1]) {
		p = hit_s[1];
		end = hit_e[1];
	} else {
		p = in_s;
		end = in_e;
	}
	if (!p) {
		free(src);
		return -1;
	}
	rc = desc_out(p, end, buf, n);
	free(src);
	return rc;
}

int gamelist_desc_at(const char *base, uint32_t size, uint32_t off,
		     uint32_t len, char *buf, size_t n)
{
	char path[700], *s;
	struct stat st;
	FILE *f;
	int rc = -2;

	if (!buf || !n || !len || !off || len > GAMELIST_MAX)
		return -2;
	buf[0] = 0;
	snprintf(path, sizeof(path), "%s/gamelist.xml", base);
	f = fopen(path, "re");
	if (!f)
		return -2;
	/* the file the offsets came from: the same size, and the text
	 * between a '>' and "</desc" */
	if (fstat(fileno(f), &st) || (unsigned long long)st.st_size != size ||
	    fseek(f, (long)off - 1, SEEK_SET)) {
		fclose(f);
		return -2;
	}
	s = malloc((size_t)len + 8);
	if (!s) {
		fclose(f);
		return -2;
	}
	if (fread(s, 1, (size_t)len + 7, f) == (size_t)len + 7 &&
	    s[0] == '>' && !memcmp(s + 1 + len, "</desc", 6)) {
		s[1 + len] = 0;
		rc = desc_out(s + 1, s + 1 + len, buf, n);
	}
	free(s);
	fclose(f);
	return rc;
}
/* write len bytes of buf to the gamelist <path>: temp file, fsync,
 * rename, sync; the old file stays until the rename. The temp file
 * starts with a dot so a half-written one never shows in a listing,
 * and the sync() after the rename is what makes the swap land on the
 * card without a clean shutdown. 0 ok, -1 the card refused (the old
 * file is left alone) */
static int gl_write(const char *path, const char *buf, size_t len)
{
	char tmp[720];
	const char *b = strrchr(path, '/');
	FILE *f;
	int ok, err;

	snprintf(tmp, sizeof(tmp), "%.*s/.%s.tmp",
		 (int)(b - path), path, b + 1);
	f = fopen(tmp, "we");
	if (!f)
		return -1;
	ok = fwrite(buf, 1, len, f) == len && !fflush(f) &&
	     !fsync(fileno(f));
	if (fclose(f))
		ok = 0;
	if (!ok) {
		unlink(tmp);
		return -1;
	}
	err = rename(tmp, path);
	if (err) {
		unlink(tmp);
		return -1;
	}
	sync();
	return 0;
}

/* the edited file onto the card: 0 ok, -3 the card refused it, -4 it has
 * grown past what the reader takes (it would ignore the whole file). The
 * old file stays then */
static int gl_save(const char *path, const char *buf, size_t len)
{
	if (len > GAMELIST_MAX)
		return -4;
	return gl_write(path, buf, len) ? -3 : 0;
}

/* a copy of the file with its comments blanked to spaces, as the
 * reader does (the same length, so the offsets of the copy are the
 * offsets of the original); *endp: the scan end - an unclosed comment
 * ends the scan, as in the reader. NULL when there is no memory */
static char *gl_blank_copy(char *buf, size_t len, char **endp)
{
	char *scan = malloc(len + 1);
	char *p = scan, *end = scan + len;

	if (!scan)
		return NULL;
	memcpy(scan, buf, len + 1);
	for (;;) {
		char *c = NULL, *q, *z;

		while (p < end) {
			if ((size_t)(end - p) >= 9 &&
			    !memcmp(p, "<![CDATA[", 9)) {
				p = cdata_end(p, end);
				continue;
			}
			if ((size_t)(end - p) >= 4 && !memcmp(p, "<!--", 4)) {
				c = p;
				break;
			}
			p++;
		}
		if (!c)
			break;
		q = memmem(c + 4, (size_t)(end - c - 4), "-->", 3);
		if (!q) {
			end = c;
			break;
		}
		for (z = c; z < q + 3; z++)
			*z = ' ';
		p = q + 3;
	}
	*endp = end;
	return scan;
}

/* the list's </gameList> in that copy: not one that a CDATA text holds.
 * NULL: there is none, the file is damaged */
static char *gl_root_end(char *p, char *end)
{
	for (; (p = next_lt(p, end)) < end; p++) {
		if ((size_t)(end - p) >= 9 && !memcmp(p, "<![CDATA[", 9)) {
			p = cdata_end(p, end) - 1;
			continue;
		}
		if (p + 1 < end && p[1] == '/' &&
		    tag_is(p + 2, end, "gameList") && tag_end(p + 2, end))
			return p;
	}
	return NULL;
}

/* 0 bytes, or only spaces and line ends: no list yet */
static int gl_blank(const char *buf, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++)
		if (buf[i] != ' ' && buf[i] != '\t' &&
		    buf[i] != '\r' && buf[i] != '\n')
			return 0;
	return 1;
}

/* <gameList/> or <gameList .../> is a good empty list: open the root in
 * the buffer before the scan (its attributes stay). scan is the
 * comment-blanked copy, so its offsets are the original file's. 0 ok, -1 no
 * such root or no memory */
static int gl_open_root(char **bufp, size_t *lenp, const char *scan,
			const char *end)
{
	const char *p;

	for (p = scan; p < end; p++) {
		const char *gt;

		if (*p != '<' || !tag_is(p + 1, end, "gameList"))
			continue;
		gt = tag_end(p + 1, end);
		if (!gt || gt[-1] != '/')
			return -1;
		return gl_splice(bufp, lenp, (size_t)(gt - 1 - scan),
				 (size_t)(gt + 1 - scan),
				 ">\n</gameList>") ? -1 : 0;
	}
	return -1;
}

/* the raw <path> text as the reader's match key: decoded (into a
 * buffer of its own: the copy must not change), trimmed, and a
 * leading "./" is not part of the path. malloc'd, NULL when there
 * was no memory */
static char *gl_path_str(const char *ps, const char *pe)
{
	size_t l = (size_t)(pe - ps);
	char *tmp = malloc(l + 1);
	const char *p;

	if (!tmp)
		return NULL;
	memcpy(tmp, ps, l);
	tmp[l] = 0;
	gl_decode(tmp, tmp + l);
	p = gl_trim(tmp);
	/* the leading "./" is not part of the path: step over it, then
	 * the rest moves to the front when the trim left it somewhere
	 * else in the buffer */
	if (!strncmp(p, "./", 2))
		p += 2;
	if (p != tmp)
		memmove(tmp, p, strlen(p) + 1);
	return tmp;
}

/* is the raw <path> text the game <entry> (or one inside its folder)?
 * A sub-folder game is named by its folder in the gamelist, but the
 * gamelist may also name one disc inside it
 * ("<path>./folder/disc.bin</path>"), so a path below the entry counts
 * too (the reader accepts those as well).
 * (inside 0: the entry itself only.)
 * 1 yes, 0 no, -1 out of memory */
static int gl_path_is(const char *ps, const char *pe, const char *entry,
		      int inside)
{
	char *p = gl_path_str(ps, pe);
	size_t el = strlen(entry);
	int eq;

	if (!p)
		return -1;
	eq = !strcmp(p, entry) ||
	     (inside && !strncmp(p, entry, el) && p[el] == '/');
	free(p);
	return eq;
}

/* does the reader show a name from this element: is there still
 * something in the text once it is decoded and squeezed?
 * 1 yes, 0 no, -1 out of memory */
static int gl_name_shown(const struct gl_welem *e)
{
	size_t l;
	char *tmp;
	int vis;

	if (!e->listed)
		return 0;
	l = (size_t)(e->re - e->rs);
	tmp = malloc(l + 1);
	if (!tmp)
		return -1;
	memcpy(tmp, e->rs, l);
	tmp[l] = 0;
	gl_decode(tmp, tmp + l);
	gl_squeeze(tmp);
	vis = tmp[0] != 0;
	free(tmp);
	return vis;
}

/* the <tag> element within [p, end): *s the '<' that opens it, *e the
 * character past the '>' that closes it, *ts and *te the raw text
 * range;
 * 1 when the element is there and whole, 0 when there is none or it is
 * malformed (a game may well have no name element) */
static int gl_tag_elem(char *p, char *end, const char *tag, char **s,
		       char **e, char **ts, char **te)
{
	for (; p < end; p++) {
		char *o, *gt, *c;

		if (*p != '<')
			continue;
		if ((size_t)(end - p) >= 9 && !memcmp(p, "<![CDATA[", 9)) {
			p = cdata_end(p, end) - 1;
			continue;
		}
		if (!tag_is(p + 1, end, tag))
			continue;
		o = (char *)tag_end(p + 1, end);
		if (!o)
			continue;	/* malformed opening tag */
		/* <name/> holds nothing, and looking for its closing
		 * tag would run into whatever comes after it */
		if (o[-1] == '/')
			continue;
		o++;
		*ts = o;
		for (*te = o; (*te = next_lt(*te, end)) < end; ) {
			if ((size_t)(end - *te) >= 9 &&
			    !memcmp(*te, "<![CDATA[", 9)) {
				char *z = *te + 9;

				while (z + 2 < end &&
				       !(z[0] == ']' && z[1] == ']' &&
					 z[2] == '>'))
					z++;
				if (z + 2 >= end)
					break;	/* unclosed: text ends */
				*te = z + 3;
				continue;
			}
			break;		/* a stray '<': the text ends */
		}
		/* the closing tag: the next </tag at or after the text */
		for (c = *te; c < end; ) {
			if (*c == '<' && c + 1 < end && c[1] == '/' &&
			    c + 2 <= end && tag_is(c + 2, end, tag)) {
				gt = (char *)tag_end(c + 2, end);
				if (!gt)
					return 0;
				*s = p;
				*e = gt + 1;
				return 1;
			}
			if (*c == '<' && (size_t)(end - c) >= 9 &&
			    !memcmp(c, "<![CDATA[", 9)) {
				c = cdata_end(c, end);
				continue;
			}
			c++;
		}
		return 0;	/* the text never closes: malformed */
	}
	return 0;
}

/* every <game>/<folder> element of the scanned file, in file order.
 * NULL when there is no element, when there are more than GL_WRITE_MAX
 * of them (*toolong says so: the file is too big to edit) or when
 * *oom says there was no memory */
static struct gl_welem *gl_welem_scan(char *p, char *end, size_t *nout,
				      int *oom, int *toolong)
{
	struct gl_welem *el = NULL;
	size_t n = 0, cap = 0;

	*nout = 0;
	*oom = 0;
	*toolong = 0;
	while ((p = find_elem(p, end)) != NULL) {
		char *o = (char *)tag_end(p + 1, end);
		struct gl_welem e;

		if (!o) {
			p++;		/* malformed tag: skip it */
			continue;
		}
		if (n == GL_WRITE_MAX) {
			free(el);
			*toolong = 1;
			return NULL;
		}
		e.open = p;
		e.body = o + 1;
		e.lim = find_elem(o + 1, end);
		if (!e.lim)
			e.lim = end;
		e.has_path = tag_text(o + 1, e.lim, "path", &e.ps, &e.pe);
		e.ms = e.me = NULL;
		e.ns = e.ne = NULL;	/* no name element: nothing to read */
		e.has_name = gl_tag_elem(o + 1, e.lim, "name", &e.ms, &e.me,
					 &e.ns, &e.ne);
		e.rs = e.re = NULL;
		e.listed = e.has_path && e.ps < e.pe &&
			   tag_text(o + 1, e.lim, "name", &e.rs, &e.re) &&
			   e.rs < e.re;
		/* the element's closing tag: the first </game or </folder
		 * matching its opening tag, inside its text; NULL when
		 * there is none (the element then ends at the next one) */
		e.close = NULL;
		{
			const char *name = tag_is(p + 1, end, "game") ?
				"game" : "folder";
			char *c = o + 1;

			while (c < e.lim) {
				if (*c == '<' && c + 1 < e.lim &&
				    c[1] == '/' && c + 2 <= e.lim &&
				    tag_is(c + 2, e.lim, name)) {
					char *gt =
					    (char *)tag_end(c + 2, e.lim);

					if (gt) {
						e.cclose = c;
						e.close = gt + 1;
						break;
					}
				}
				if (*c == '<' && (size_t)(e.lim - c) >= 9 &&
				    !memcmp(c, "<![CDATA[", 9)) {
					c = cdata_end(c, e.lim);
					continue;
				}
				c++;
			}
		}
		if (n == cap) {
			size_t ncap = cap ? cap * 2 : 16;
			struct gl_welem *ne =
				realloc(el, ncap * sizeof(*ne));

			if (!ne) {
				free(el);
				*oom = 1;
				return NULL;
			}
			el = ne;
			cap = ncap;
		}
		el[n] = e;
		n++;
		p = o + 1;
	}
	*nout = n;
	return el;
}

/* where the removal of the element at <at> starts: when it is on a
 * line of its own, the line break and the indent go with it. buf is
 * the original file, not the copy: the copy has a comment's text
 * blanked to spaces, and that must not be eaten */
static size_t gl_line_start(const char *buf, size_t at)
{
	size_t w = at;

	while (w > 0 && (buf[w - 1] == ' ' || buf[w - 1] == '\t'))
		w--;
	if (!w || buf[w - 1] != '\n')
		return at;
	w--;
	if (w > 0 && buf[w - 1] == '\r')
		w--;
	return w;
}

/* the places a game's name can come from, in the order the reader
 * tries them */
enum {
	GL_FILE,		/* the file the scan chose */
	GL_FOLDER,		/* the sub-folder game's folder */
	GL_INSIDE,		/* the lowest path inside that folder */
	GL_TIERS,
};

struct gl_cand {
	int i;			/* the element, or -1 */
	char *path;		/* its path (malloc'd) */
};

/* keep the element for a tier: the lowest path wins, and the first of
 * a path in the file; 0 ok, -1 out of memory */
static int gl_cand_take(struct gl_cand *c, int i, const char *path)
{
	char *np;

	if (c->i >= 0 && strcmp(path, c->path) >= 0)
		return 0;
	np = strdup(path);
	if (!np)
		return -1;
	free(c->path);
	c->path = np;
	c->i = i;
	return 0;
}

/* which tier the path <p> is for the game, or -1: <rel> is the file
 * the scan chose, <entry> the file or folder name (the two are the
 * same for a game that is not in a sub-folder) */
static int gl_tier(const char *p, const char *entry, const char *rel)
{
	size_t el = strlen(entry);

	/* when entry is a folder's own key (entry == rel), nothing is
	 * "inside" it: those elements are other games */
	if (!strcmp(entry, rel))
		return !strcmp(p, rel) ? GL_FILE : -1;
	if (!strcmp(p, rel))
		return GL_FILE;
	if (!strchr(rel, '/'))
		return -1;
	if (!strcmp(p, entry))
		return GL_FOLDER;
	if (!strncmp(p, entry, el) && p[el] == '/')
		return GL_INSIDE;
	return -1;
}

/* the element to write the new name into: the one the reader shows
 * now; when no element shows a name, the one the reader would look at
 * first once it has one. *hit: its index, or -1 when the gamelist does
 * not know the game. 0 ok, -1 out of memory */
static int gl_find_shown(const struct gl_welem *el, size_t nel,
			 const char *entry, const char *rel, int *hit)
{
	struct gl_cand listed[GL_TIERS], any[GL_TIERS];
	size_t i;
	int t, v, rc = 0;

	*hit = -1;
	for (t = 0; t < GL_TIERS; t++) {
		listed[t].i = any[t].i = -1;
		listed[t].path = any[t].path = NULL;
	}
	for (i = 0; i < nel && !rc; i++) {
		char *p;

		if (!el[i].has_path)
			continue;
		p = gl_path_str(el[i].ps, el[i].pe);
		if (!p) {
			rc = -1;
			break;
		}
		t = gl_tier(p, entry, rel);
		if (t >= 0) {
			rc = gl_cand_take(&any[t], (int)i, p);
			if (!rc && el[i].listed)
				rc = gl_cand_take(&listed[t], (int)i, p);
		}
		free(p);
	}
	for (t = 0; t < GL_TIERS && !rc && *hit < 0; t++) {
		if (listed[t].i < 0)
			continue;
		v = gl_name_shown(&el[listed[t].i]);
		if (v < 0)
			rc = -1;
		else if (v)
			*hit = listed[t].i;
	}
	for (t = 0; t < GL_TIERS && !rc && *hit < 0; t++)
		*hit = any[t].i;
	for (t = 0; t < GL_TIERS; t++) {
		free(listed[t].path);
		free(any[t].path);
	}
	return rc;
}

/* take every <name> out of every element of the game: one left behind
 * would keep showing. The last goes first, so the earlier offsets stay
 * valid. *changed: there was one. 0 ok, -1 out of memory */
static int gl_clear_names(char **bufp, size_t *lenp, char *scan,
			  const struct gl_welem *el, size_t nel,
			  const char *entry, const char *rel, int *changed)
{
	struct gl_rm *rm = NULL;
	size_t n = 0, cap = 0, i;
	int rc = 0;

	*changed = 0;
	for (i = 0; i < nel && !rc; i++) {
		char *p, *c, *s, *e, *ts, *te;
		int t;

		if (!el[i].has_path)
			continue;
		p = gl_path_str(el[i].ps, el[i].pe);
		if (!p) {
			rc = -1;
			break;
		}
		t = gl_tier(p, entry, rel);
		free(p);
		if (t < 0)
			continue;
		for (c = el[i].body;
		     gl_tag_elem(c, el[i].lim, "name", &s, &e, &ts, &te);
		     c = e) {
			if (n == cap) {
				size_t ncap = cap ? cap * 2 : 8;
				struct gl_rm *nr =
					realloc(rm, ncap * sizeof(*nr));

				if (!nr) {
					rc = -1;
					break;
				}
				rm = nr;
				cap = ncap;
			}
			rm[n].from = (size_t)(s - scan);
			rm[n].to = (size_t)(e - scan);
			n++;
		}
	}
	*changed = n > 0;
	for (i = n; i-- > 0 && !rc; )
		rc = gl_splice(bufp, lenp,
			       gl_line_start(*bufp, rm[i].from), rm[i].to,
			       NULL);
	free(rm);
	return rc;
}

/* the text [ts, te) of an element becomes <text> (escaped). A comment in
 * there is blank in the copy: it goes behind the new text, for the file
 * keeps its comments. 0 ok, -1 out of memory */
static int gl_text_put(char **bufp, size_t *lenp, const char *scan,
		       const char *ts, const char *te, const char *text)
{
	size_t i = (size_t)(ts - scan), to = (size_t)(te - scan);
	size_t n = strlen(text), e;
	char *all = malloc(n + (to - i) + 1);
	int rc;

	if (!all)
		return -1;
	memcpy(all, text, n);
	for (; i < to; i++) {
		if ((*bufp)[i] == scan[i])
			continue;
		for (e = i + 4; memcmp(*bufp + e, "-->", 3); )
			e++;
		e += 3;
		memcpy(all + n, *bufp + i, e - i);
		n += e - i;
		i = e - 1;
	}
	all[n] = 0;
	rc = gl_splice(bufp, lenp, (size_t)(ts - scan), to, all);
	free(all);
	return rc;
}

/* the element e gets the name nm (escaped): in place of the text of its
 * <name>; in its empty <name/>, when that is the one the reader stops at (a
 * name behind it would never be read); after </path> when it has none.
 * 0 ok, -1 malformed (left alone), -2 out of memory */
static int gl_name_put(char **bufp, size_t *lenp, const char *scan,
		       const char *end, const struct gl_welem *e,
		       const char *nm)
{
	const char *c = e->pe;
	char ins[6 * 160 + 32];

	if (e->rs && e->rs[-2] == '/') {
		/* i18n: no */
		snprintf(ins, sizeof(ins), ">%s</name>", nm);
		return gl_splice(bufp, lenp, (size_t)(e->rs - 2 - scan),
				 (size_t)(e->rs - scan), ins) ? -2 : 0;
	}
	if (e->has_name)
		return gl_text_put(bufp, lenp, scan, e->ns, e->ne, nm) ?
		       -2 : 0;
	if (c + 1 >= end || c[0] != '<' || c[1] != '/' ||
	    !tag_is(c + 2, end, "path"))
		return -1;
	c = tag_end(c + 2, end);
	if (!c)
		return -1;
	c++;
	snprintf(ins, sizeof(ins), "\n\t\t<name>%s</name>", nm);
	return gl_splice(bufp, lenp, (size_t)(c - scan), (size_t)(c - scan),
			 ins) ? -2 : 0;
}

/* write a display name for a game of the system <folder> into its
 * gamelist.xml. <entry> is the game's file or sub-folder name, <rel>
 * the path of the file the scan starts, relative to the system folder.
 * The <name> of the element the reader shows is replaced, a missing
 * one is added after </path>, and a game the gamelist does not know
 * gets a new element; an empty name removes the <name> of every
 * element of the game. Comments and unknown lines survive byte for
 * byte; the file is written through a temp file + rename.
 * 0 ok, -1 the file is damaged (it is left alone), -2 out of
 * memory, -3 the card refused the write (the file is left alone),
 * -4 the file has more elements than this build writes, or would grow
 * past what it reads */
int gamelist_set_name(const char *folder, const char *entry,
		      const char *rel, const char *name)
{
	char tmp[600], base[600], path[700];
	char ent_esc[6 * 288 + 1], nm_esc[6 * 128 + 1];
	char *buf = NULL, *scan = NULL, *end;
	struct gl_welem *el = NULL;
	const struct gl_welem *hit = NULL;
	size_t len = 0, nel = 0;
	int rc = -1, oom = 0, toolong = 0, found;

	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, folder);
	path_of(base, sizeof(base), tmp);
	snprintf(path, sizeof(path), "%s/gamelist.xml", base);
	gl_escape(ent_esc, sizeof(ent_esc), entry);
	gl_escape(nm_esc, sizeof(nm_esc), name ? name : "");

	rc = gl_read(base, &buf, &len);
	if (rc == -1 || (rc == 0 && gl_blank(buf, len))) {
		/* no gamelist yet (or nothing in it): write one with this
		 * game. An empty name has no element to remove and no file
		 * to make: there is nothing to do */
		if (!name || !name[0]) {
			free(buf);
			return 0;
		}
		char file[4096];
		int n = snprintf(file, sizeof(file),
				 "<?xml version=\"1.0\"?>\n<gameList>\n"
				 "\t<game>\n\t\t<path>./%s</path>\n",
				 ent_esc);

		if (n > 0 && (size_t)n < sizeof(file))
			n += snprintf(file + n, sizeof(file) - n,
				      "\t\t<name>%s</name>\n", nm_esc);
		if (n > 0 && (size_t)n < sizeof(file))
			n += snprintf(file + n, sizeof(file) - n,
				      "\t</game>\n</gameList>\n");
		free(buf);
		/* the name does not fit the file: that is not the
		 * card refusing a write, it is a file left alone */
		if (n <= 0 || (size_t)n >= sizeof(file))
			return -1;
		return gl_save(path, file, (size_t)n);
	}
	if (rc)
		return rc == -3 ? -2 : -1;
	scan = gl_blank_copy(buf, len, &end);
	if (!scan) {
		free(buf);
		return -2;
	}
	/* a file without the closing tag is not a gamelist this build
	 * writes: leave it alone and say so, unless it is an empty
	 * self-closing <gameList/> */
	if (!gl_root_end(scan, end)) {
		if (gl_open_root(&buf, &len, scan, end)) {
			rc = -1;
			goto out;
		}
		free(scan);
		scan = gl_blank_copy(buf, len, &end);
		if (!scan) {
			rc = -2;
			goto out;
		}
	}
	el = gl_welem_scan(scan, end, &nel, &oom, &toolong);
	if (toolong) {
		rc = -4;
		goto out;
	}
	if (oom) {
		rc = -2;
		goto out;
	}
	if (!name || !name[0]) {
		int changed;

		if (gl_clear_names(&buf, &len, scan, el, nel, entry, rel,
				   &changed)) {
			rc = -2;
			goto out;
		}
		rc = 0;
		if (!changed)
			goto out;	/* no name to remove */
		goto write;
	}
	if (gl_find_shown(el, nel, entry, rel, &found)) {
		rc = -2;
		goto out;
	}
	if (found >= 0)
		hit = &el[found];
	if (!hit) {
		/* the gamelist does not know the game: a new element
		 * before </gameList> */
		char *q = gl_root_end(scan, end);
		char ins[6 * 288 + 6 * 128 + 64];
		int n = snprintf(ins, sizeof(ins),
				 "\t<game>\n\t\t<path>./%s</path>\n",
				 ent_esc);

		if (nel >= GL_WRITE_MAX) {
			rc = -4;	/* one more could not be edited */
			goto out;
		}
		if (!q || n <= 0 || (size_t)n >= sizeof(ins)) {
			rc = -1;	/* not a gamelist this build writes */
			goto out;
		}
		n += snprintf(ins + n, sizeof(ins) - n,
			      "\t\t<name>%s</name>\n", nm_esc);
		if (n <= 0 || (size_t)n >= sizeof(ins)) {
			rc = -1;
			goto out;
		}
		n += snprintf(ins + n, sizeof(ins) - n, "\t</game>\n");
		if (n <= 0 || (size_t)n >= sizeof(ins)) {
			rc = -1;
			goto out;
		}
		rc = gl_splice(&buf, &len, (size_t)(q - scan),
			       (size_t)(q - scan), ins) ? -2 : 0;
	} else {
		rc = gl_name_put(&buf, &len, scan, end, hit, nm_esc);
	}
	if (rc)
		goto out;
write:
	rc = gl_save(path, buf, len);
out:
	free(el);
	free(scan);
	free(buf);
	return rc;
}

/* remove every element of the gamelist of <folder> whose path is the
 * game <entry> or one inside its folder (a sub-folder game and its
 * contents): by then the files are gone, so the entries would be dead
 * weight. A missing gamelist is fine; a damaged one or a refused write
 * leaves the file alone (the entries name files that are gone, so they
 * show nothing). 0 ok, -1 damaged, not readable or refused, -2 out of
 * memory, -4 too big to edit */
static int gl_remove(const char *folder, const char *entry, int inside)
{
	char tmp[600], base[600], path[700];
	char *buf = NULL, *scan = NULL, *end;
	struct gl_welem *el = NULL;
	struct gl_rm *rm = NULL;
	size_t len = 0, nel = 0, nrm = 0, rcap = 0, i;
	int rc = 0, oom = 0, toolong = 0;

	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, folder);
	path_of(base, sizeof(base), tmp);
	snprintf(path, sizeof(path), "%s/gamelist.xml", base);
	rc = gl_read(base, &buf, &len);
	if (rc == -1)
		return 0;	/* no gamelist: nothing to remove */
	if (rc)
		return rc == -3 ? -2 : -1;
	scan = gl_blank_copy(buf, len, &end);
	if (!scan) {
		free(buf);
		return -2;
	}
	/* a file without the closing tag is not a gamelist this build
	 * writes: leave it alone and say so */
	if (!gl_root_end(scan, end)) {
		rc = -1;
		goto out;
	}
	el = gl_welem_scan(scan, end, &nel, &oom, &toolong);
	if (toolong) {
		rc = -4;
		goto out;
	}
	if (oom) {
		rc = -2;
		goto out;
	}
	for (i = 0; i < nel; i++) {
		char *a, *b;
		int m;

		if (!el[i].has_path)
			continue;
		m = gl_path_is(el[i].ps, el[i].pe, entry, inside);
		if (m < 0) {
			rc = -2;
			goto out;
		}
		if (!m)
			continue;
		a = el[i].open;
		b = el[i].close ? el[i].close : el[i].lim;
		/* the whitespace after the element goes with it, but a
		 * comment that starts there stays: the original has its
		 * '<' where the copy has the blanked spaces */
		while (b < end && (buf[b - scan] == ' ' ||
				  buf[b - scan] == '\t' ||
				  buf[b - scan] == '\r' ||
				  buf[b - scan] == '\n'))
			b++;
		if (nrm == rcap) {
			size_t ncap = rcap ? rcap * 2 : 8;
			struct gl_rm *nr =
				realloc(rm, ncap * sizeof(*nr));

			if (!nr) {
				rc = -2;
				goto out;
			}
			rm = nr;
			rcap = ncap;
		}
		rm[nrm].from = (size_t)(a - scan);
		rm[nrm].to = (size_t)(b - scan);
		nrm++;
	}
	if (!nrm)
		goto out;	/* nothing of this game in the gamelist */
	/* the ranges are apart (the elements are); the last goes first,
	 * so the earlier offsets stay valid while they are used */
	for (i = nrm; i-- > 0; ) {
		rc = gl_splice(&buf, &len, rm[i].from, rm[i].to, NULL);
		if (rc) {
			rc = -2;
			goto out;
		}
	}
	rc = gl_write(path, buf, len);
	if (rc)
		rc = -1;
out:
	free(rm);
	free(el);
	free(scan);
	free(buf);
	return rc;
}

int gamelist_remove_entry(const char *folder, const char *entry)
{
	return gl_remove(folder, entry, 1);
}

/* the element of exactly this path, none inside it (the entry a folder had
 * when it was one game, its name kept under the folder's own key) */
int gamelist_remove_exact(const char *folder, const char *entry)
{
	return gl_remove(folder, entry, 0);
}

/* the next <favorite> element in [p, end): *s its '<', *e past the '>' that
 * ends it, *ts and *te its raw text (NULL when it is <favorite/>), selfc 1
 * for <favorite/>. 1 found, 0 none left. Reads the comment-blanked copy, so
 * a comment's text is no element, and jumps over CDATA sections. */
static int gl_fav_elem(char *p, char *end, char **s, char **e, char **ts,
		       char **te, int *selfc)
{
	while (p < end) {
		char *o, *c, *gt;

		if (*p != '<') {
			p++;
			continue;
		}
		if ((size_t)(end - p) >= 9 && !memcmp(p, "<![CDATA[", 9)) {
			p = cdata_end(p, end);
			continue;
		}
		if (!tag_is(p + 1, end, "favorite")) {
			p++;
			continue;
		}
		o = (char *)tag_end(p + 1, end);
		if (!o) {
			p++;
			continue;	/* malformed opening tag */
		}
		if (o[-1] == '/') {
			*s = p;
			*e = o + 1;
			*ts = *te = NULL;
			*selfc = 1;
			return 1;
		}
		o++;
		for (c = o; c < end; ) {
			if (*c != '<') {
				c++;
				continue;
			}
			if ((size_t)(end - c) >= 9 &&
			    !memcmp(c, "<![CDATA[", 9)) {
				c = cdata_end(c, end);
				continue;
			}
			break;		/* the text ends at a tag */
		}
		for (gt = c; gt < end; ) {
			if (*gt == '<' && gt + 1 < end && gt[1] == '/' &&
			    tag_is(gt + 2, end, "favorite")) {
				char *z = (char *)tag_end(gt + 2, end);

				if (!z)
					break;
				*s = p;
				*e = z + 1;
				*ts = o;
				*te = c;
				*selfc = 0;
				return 1;
			}
			if (*gt == '<' && (size_t)(end - gt) >= 9 &&
			    !memcmp(gt, "<![CDATA[", 9)) {
				gt = cdata_end(gt, end);
				continue;
			}
			gt++;
		}
		p = o;			/* malformed: look on after it */
	}
	return 0;
}

/* the file's line end: "\r\n" when it has one, else "\n" */
static void gl_nl(const char *buf, size_t len, char nl[3])
{
	size_t i;

	for (i = 0; i < len; i++)
		if (buf[i] == '\n') {
			if (i && buf[i - 1] == '\r')
				snprintf(nl, 3, "\r\n");
			return;		/* nl already "\n" */
		}
}

/* put <favorite>true</favorite> as the last child of the opening element
 * e, before its closing tag, on a line of its own with its neighbours'
 * indentation (or inline when the closing tag is not on a line of its
 * own). 0 ok, -1 out of memory or no room */
static int gl_fav_add_elem(char **bufp, size_t *lenp, const char *scan,
			   const struct gl_welem *e)
{
	char nl[3] = "\n", ind[72], ins[200];
	size_t cs = (size_t)(e->cclose - scan);
	size_t ls = cs, pe, ps, pi, cl, pl;
	int own, has_open, n;

	gl_nl(*bufp, *lenp, nl);
	while (ls > 0 && ((*bufp)[ls - 1] == ' ' || (*bufp)[ls - 1] == '\t'))
		ls--;
	own = ls == 0 || (*bufp)[ls - 1] == '\n';
	if (!own)
		return gl_splice(bufp, lenp, cs, cs,
				 "<favorite>true</favorite>");
	/* the closing tag's line: its indent; the previous line's */
	cl = cs - ls;
	pe = ls;
	if (pe > 0 && (*bufp)[pe - 1] == '\n') {
		pe--;
		if (pe > 0 && (*bufp)[pe - 1] == '\r')
			pe--;
	}
	ps = pe;
	while (ps > 0 && (*bufp)[ps - 1] != '\n')
		ps--;
	pi = ps;
	while (pi < pe && ((*bufp)[pi] == ' ' || (*bufp)[pi] == '\t'))
		pi++;
	has_open = (size_t)(e->open - scan) >= ps &&
		   (size_t)(e->open - scan) < pe;
	if (has_open || pi >= pe) {
		if (cl > 64)
			cl = 64;
		memcpy(ind, *bufp + ls, cl);
		ind[cl] = '\t';
		ind[cl + 1] = 0;
	} else {
		pl = pi - ps;
		if (pl > 64)
			pl = 64;
		memcpy(ind, *bufp + ps, pl);
		ind[pl] = 0;
	}
	/* i18n: no */
	n = snprintf(ins, sizeof(ins), "%s<favorite>true</favorite>%s",
		     ind, nl);
	if (n <= 0 || (size_t)n >= sizeof(ins))
		return -1;
	return gl_splice(bufp, lenp, ls, ls, ins);
}

/* a new <game> element before </gameList>, with its path, name and
 * favorite; 0 ok, -1 the file has no room or out of memory */
static int gl_fav_new_elem(char **bufp, size_t *lenp, char *scan,
			   char *end, const struct gl_welem *el, size_t nel,
			   const char *rel_esc, const char *nm_esc)
{
	char *q = gl_root_end(scan, end);
	char nl[3] = "\n";
	char ind[80] = "\t";
	char *ins;
	size_t qs, qlen;
	int n, own;

	if (!q)
		return -1;
	gl_nl(*bufp, *lenp, nl);
	if (nel > 0) {
		size_t o = (size_t)(el[0].open - scan), ls = o, l;

		while (ls > 0 && ((*bufp)[ls - 1] == ' ' ||
				  (*bufp)[ls - 1] == '\t'))
			ls--;
		if ((ls == 0 || (*bufp)[ls - 1] == '\n') && o - ls < 64) {
			l = o - ls;
			memcpy(ind, *bufp + ls, l);
			ind[l] = 0;
		}
	}
	qs = (size_t)(q - scan);
	while (qs > 0 && ((*bufp)[qs - 1] == ' ' || (*bufp)[qs - 1] == '\t'))
		qs--;
	own = qs == 0 || (*bufp)[qs - 1] == '\n';
	if (!own)
		qs = (size_t)(q - scan);
	qlen = strlen(rel_esc) + strlen(nm_esc) + 8 * strlen(ind) + 256;
	ins = malloc(qlen);
	if (!ins)
		return -1;
	/* i18n: no */
	if (own) {
		n = snprintf(ins, qlen,
			     "%s<game>%s%s\t<path>./%s</path>%s"
			     "%s\t<name>%s</name>%s"
			     "%s\t<favorite>true</favorite>%s"
			     "%s</game>%s",
			     ind, nl, ind, rel_esc, nl, ind, nm_esc, nl,
			     ind, nl, ind, nl);
	} else {
		n = snprintf(ins, qlen,
			     /* i18n: no */
			     "<game><path>./%s</path><name>%s</name>"
			     "<favorite>true</favorite></game>",
			     rel_esc, nm_esc);
	}
	if (n <= 0 || (size_t)n >= qlen)
		n = -1;
	else
		n = gl_splice(bufp, lenp, qs, qs, ins);
	free(ins);
	return n;
}

/* Add or remove the game's favourite mark in the gamelist.xml of <folder>,
 * as EmulationStation keeps it (<favorite>true</favorite>). <entry> is the
 * game's file or sub-folder name, <rel> the path of the file the scan
 * starts, relative to the system folder, <name> the shown name for a new
 * element. On: the element the reader shows gets its text changed or a
 * <favorite> line added as its last child; a game the gamelist does not
 * know gets a new element; no gamelist at all gets a new one. Off: every
 * <favorite> of the game goes, and the one of the folder's own element, the
 * path <old> (the key the game had when its folder was one game; NULL:
 * none), each with its line when it stands alone (also from an element that
 * is never closed: it ends at the next one, as the reader has it). A damaged
 * gamelist is left alone; an empty one is no list yet. Comments and every
 * other byte survive byte for byte; the file is written once, through a temp
 * file and rename. 0 ok, -1 the file is damaged (left alone), -2 out of
 * memory, -3 the card refused the write (left alone), -4 the file has more
 * elements than this build writes, or would grow past what it reads. */
int gamelist_set_favorite(const char *folder, const char *entry,
			  const char *rel, const char *name, int on,
			  const char *old)
{
	char tmp[600], base[600], path[700];
	char ent_esc[6 * 600 + 1], nm_esc[6 * 160 + 1];
	const char *nm, *rp;
	char *buf = NULL, *scan = NULL, *end;
	struct gl_welem *el = NULL;
	size_t len = 0, nel = 0, i;
	int rc, oom = 0, toolong = 0, found;

	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, folder);
	path_of(base, sizeof(base), tmp);
	snprintf(path, sizeof(path), "%s/gamelist.xml", base);
	nm = name && name[0] ? name : entry;
	rp = rel && rel[0] ? rel : entry;
	gl_escape(ent_esc, sizeof(ent_esc), rp);
	gl_escape(nm_esc, sizeof(nm_esc), nm);

	rc = gl_read(base, &buf, &len);
	if (rc == -1 || (rc == 0 && gl_blank(buf, len))) {
		/* no gamelist yet (or nothing in it): write one with this
		 * game */
		char file[6 * 600 + 6 * 160 + 160];
		int n;

		if (!on) {
			free(buf);
			return 0;
		}
		n = snprintf(file, sizeof(file),
			     "<?xml version=\"1.0\"?>\n<gameList>\n"
			     "\t<game>\n\t\t<path>./%s</path>\n"
			     "\t\t<name>%s</name>\n"
			     "\t\t<favorite>true</favorite>\n"
			     "\t</game>\n</gameList>\n",
			     ent_esc, nm_esc);
		free(buf);
		if (n <= 0 || (size_t)n >= sizeof(file))
			return -1;
		return gl_save(path, file, (size_t)n);
	}
	if (rc)
		return rc == -3 ? -2 : -1;
	scan = gl_blank_copy(buf, len, &end);
	if (!scan) {
		free(buf);
		return -2;
	}
	if (!gl_root_end(scan, end)) {
		/* <gameList/> is an empty, good list */
		if (gl_open_root(&buf, &len, scan, end)) {
			rc = -1;
			goto out;
		}
		free(scan);
		scan = gl_blank_copy(buf, len, &end);
		if (!scan) {
			rc = -2;
			goto out;
		}
	}
	el = gl_welem_scan(scan, end, &nel, &oom, &toolong);
	if (toolong || oom) {
		rc = toolong ? -4 : -2;
		goto out;
	}
	if (on) {
		const struct gl_welem *hit;
		char *s, *e, *ts, *te;
		int selfc;

		/* the element the reader shows gets the mark */
		if (gl_find_shown(el, nel, entry, rel, &found)) {
			rc = -2;
			goto out;
		}
		if (found < 0) {
			/* (one more than it takes could not be edited) */
			rc = nel >= GL_WRITE_MAX ? -4 :
			     gl_fav_new_elem(&buf, &len, scan, end, el, nel,
					     ent_esc, nm_esc) ? -2 : 0;
			if (rc)
				goto out;
			goto write;
		}
		hit = &el[found];
		if (!hit->close || !hit->cclose) {
			rc = -1;	/* malformed: alone */
			goto out;
		}
		if (!gl_fav_elem(hit->body, hit->cclose, &s, &e, &ts, &te,
				 &selfc))
			rc = gl_fav_add_elem(&buf, &len, scan, hit);
		else if (selfc)
			rc = gl_splice(&buf, &len, (size_t)(s - scan),
				       (size_t)(e - scan),
				       "<favorite>true</favorite>");
		else
			rc = gl_text_put(&buf, &len, scan, ts, te, "true");
		if (rc) {
			rc = -2;
			goto out;
		}
	} else {
		/* every <favorite> of every element of the game */
		struct gl_rm *rm = NULL;
		size_t nrm = 0, cap = 0;

		for (i = 0; i < nel && !rc; i++) {
			char *p, *s, *e, *ts, *te;
			int its, selfc;

			if (!el[i].has_path)
				continue;
			p = gl_path_str(el[i].ps, el[i].pe);
			if (!p) {
				rc = -2;
				break;
			}
			its = gl_tier(p, entry, rel) >= 0 ||
			      (old && !strcmp(p, old));
			free(p);
			for (p = el[i].body;
			     its && gl_fav_elem(p, el[i].lim, &s, &e, &ts, &te,
						&selfc); p = e) {
				if (nrm == cap) {
					struct gl_rm *nr;

					cap = cap ? cap * 2 : 8;
					nr = realloc(rm, cap * sizeof(*nr));
					if (!nr) {
						rc = -2;
						break;
					}
					rm = nr;
				}
				rm[nrm].from = (size_t)(s - scan);
				rm[nrm++].to = (size_t)(e - scan);
			}
		}
		/* the last goes first: the offsets before it stay valid */
		for (i = nrm; i-- > 0 && !rc; )
			if (gl_splice(&buf, &len,
				      gl_line_start(buf, rm[i].from),
				      rm[i].to, NULL))
				rc = -2;
		free(rm);
		if (rc || !nrm)
			goto out;	/* none: nothing to write */
	}
write:
	rc = gl_save(path, buf, len);
out:
	free(el);
	free(scan);
	free(buf);
	return rc;
}
