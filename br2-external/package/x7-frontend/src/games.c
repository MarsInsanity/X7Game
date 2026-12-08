// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * games - the data: the systems of /usr/share/x7game/systems.txt (ported
 * from x7-browser.c), their display names and models, and the games of a
 * system in /share/roms/<folder>.
 *
 * A system's display name is the name column of systems.txt;
 * the model id is the folder, except fbneo -> arcade.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "games.h"

#define ROMS		"/share/roms"
#define SYSTEMS_FILE	"/usr/share/x7game/systems.txt"
#define MODELS_DIR	"/usr/share/x7game/frontend/models"
#define SHARE_LOW	(8ULL << 20)

static struct gsystem sys[G_MAX_SYSTEMS];
static int nsys;				/* every system with an emulator */
static int shown[G_MAX_SYSTEMS];	/* the ones with at least 1 game */
static int nshown;

/* the models, loaded lazily and kept (all but the current one are freed
 * before a game is launched) */
static struct x7_system model_store[G_MAX_SYSTEMS];
static int model_loaded[G_MAX_SYSTEMS];
static int model_failed[G_MAX_SYSTEMS];	/* bad file or no memory */

/* the game lists, built when a system is first opened and kept */
static struct ggame *lists[G_MAX_SYSTEMS];
static int listn[G_MAX_SYSTEMS];

/* the cartridge labels (roms/<folder>/media/x7/<key>.x7l, small RGB565
 * pictures the scraper app writes next to the gamelist.xml, converted
 * by tools/frontend/mklabel.py). Loading one costs SD-card I/O, so
 * main.c loads at most one per frame; the cache holds LABELS of them,
 * the least recently used going first out. A slot is keyed by the
 * shown system's index and the game's place in its list; the lists are
 * kept, so the keys stay valid (games_lists_free() empties the slots of
 * a list it frees). */
#define LABELS		8

struct label_slot {
	int live;			/* the slot holds a label */
	int sys, game;		/* the shown system and the game */
	uint16_t *px;		/* w * h RGB565, row by row from the top */
	int w, h;
	/* the load order, for the LRU: 64-bit, so the clock cannot
	   wrap on the 32-bit console */
	unsigned long long used;
};
static struct label_slot lslot[LABELS];
static unsigned long long lclock;

/* prefix every absolute path with $X7FE_ROOT in a headless build */
void path_of(char *dst, size_t n, const char *path)
{
#ifdef X7_HEADLESS
	const char *root = getenv("X7FE_ROOT");

	if (root && root[0]) {
		snprintf(dst, n, "%s%s", root, path);
		return;
	}
#endif
	snprintf(dst, n, "%s", path);
}

static int emu_installed(const char *emu)
{
#ifdef X7_HEADLESS
	(void)emu;
	return 1;
#else
	char path[256];

	if (!strcmp(emu, "pcsx4all"))
		return access("/usr/bin/pcsx4all", X_OK) == 0;
	snprintf(path, sizeof(path), "/usr/lib/libretro/%s_libretro.so", emu);
	return access(path, R_OK) == 0;
#endif
}

/* x7-browser's hidden() */
static int hidden(const char *name)
{
	static const char *const skip[] = {
		"txt", "nfo", "xml", "json", "jpg", "jpeg", "png", "gif", "bmp",
		"pdf", "md", "htm", "html", "srm", "sav", "state", "cfg", "ini",
		"db", "lpl", NULL,
	};
	const char *dot = strrchr(name, '.');
	int i;

	if (name[0] == '.')
		return 1;
	if (!dot)
		return 0;
	for (i = 0; skip[i]; i++)
		if (!strcasecmp(dot + 1, skip[i]))
			return 1;
	return 0;
}

static int ext_is(const char *name, const char *ext)
{
	const char *dot = strrchr(name, '.');

	return dot && !strcasecmp(dot + 1, ext);
}

/* a CD image of some kind in the folder: the .bin & friends are tracks */
static int ext_is_image(const char *name)
{
	return ext_is(name, "cue") || ext_is(name, "m3u") ||
	       ext_is(name, "gdi") || ext_is(name, "ccd");
}

static int ext_is_track(const char *name)
{
	static const char *const tr[] = {
		"bin", "img", "sub", "sbi", "wav", "mp3", "ogg", "raw", NULL,
	};
	int i;

	for (i = 0; tr[i]; i++)
		if (ext_is(name, tr[i]))
			return 1;
	return 0;
}

struct ent {
	char name[256];
	int dir;
};

static int by_ent(const void *a, const void *b)
{
	return strcasecmp(((const struct ent *)a)->name,
			  ((const struct ent *)b)->name);
}

/* the game sort: the names that do not start with an ASCII letter
 * (digits, symbols, non-ASCII) form the '#' group and come first, so
 * the letter groups are contiguous (game_letter() in main.c jumps by
 * the same groups); within a group the comparison is case-insensitive,
 * and names that compare equal fall back to the file name, so the
 * order is stable */
static int by_game(const void *a, const void *b)
{
	const struct ggame *ga = a, *gb = b;
	unsigned char ca = (unsigned char)ga->name[0];
	unsigned char cb = (unsigned char)gb->name[0];
	int la = (ca >= 'A' && ca <= 'Z') || (ca >= 'a' && ca <= 'z');
	int lb = (cb >= 'A' && cb <= 'Z') || (cb >= 'a' && cb <= 'z');
	int r;

	if (la != lb)
		return la ? 1 : -1;
	r = strcasecmp(ga->name, gb->name);
	if (r)
		return r;
	return strcmp(ga->file, gb->file);
}

/* read a rom folder (or a game's sub-folder): the entries x7-browser
 * would show, sorted by name; *cd: an image extension is present.
 * *out: a malloc'd, growable array (the caller frees) - no fixed cap,
 * a full NES or GBA set holds thousands of games. NULL when the folder
 * cannot be read or memory runs out. */
static int read_dir(const char *path, struct ent **out, int *cd)
{
	char full[1280];
	DIR *d = opendir(path);
	struct dirent *de;
	struct ent *e = NULL;
	size_t n = 0, cap = 0;

	*cd = 0;
	*out = NULL;
	if (!d)
		return 0;
	while ((de = readdir(d))) {
		int dir;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (hidden(de->d_name))
			continue;
		/* exFAT and FAT give the type with the name; stat() only
		 * when it is unknown, or to follow a link */
		if (de->d_type == DT_DIR || de->d_type == DT_REG) {
			dir = de->d_type == DT_DIR;
		} else if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
			struct stat st;

			snprintf(full, sizeof(full), "%s/%s", path, de->d_name);
			if (stat(full, &st))
				continue;
			if (S_ISDIR(st.st_mode))
				dir = 1;
			else if (S_ISREG(st.st_mode))
				dir = 0;
			else
				continue;
		} else {
			continue;
		}
		/* a name that would not fit would start the wrong path */
		if (strlen(de->d_name) >= sizeof(e[0].name))
			continue;
		if (n == cap) {
			size_t ncap = cap ? cap * 2 : 32;
			struct ent *ne = realloc(e, ncap * sizeof(*ne));

			if (!ne) {
				free(e);
				closedir(d);
				return 0;
			}
			e = ne;
			cap = ncap;
		}
		snprintf(e[n].name, sizeof(e[n].name), "%s", de->d_name);
		e[n].dir = dir;
		n++;
		if (!dir && ext_is_image(de->d_name))
			*cd = 1;
	}
	closedir(d);
	if (n > 1)
		qsort(e, n, sizeof(*e), by_ent);
	*out = e;
	return (int)n;
}

/* the display name: the file name without its extension, then without
 * trailing (...) / [...] groups and spaces */
static void display_name(char *dst, size_t n, const char *file)
{
	char buf[256];
	char *dot, *open;
	size_t len;
	int changed = 1;

	snprintf(buf, sizeof(buf), "%s", file);
	if ((dot = strrchr(buf, '.')) && dot != buf)
		*dot = 0;
	len = strlen(buf);
	while (changed) {
		changed = 0;
		while (len && buf[len - 1] == ' ') {
			buf[--len] = 0;
			changed = 1;
		}
		if (len && buf[len - 1] == ')') {
			int depth = 0;

			open = NULL;
			for (size_t i = len; i-- > 0; ) {
				if (buf[i] == ')')
					depth++;
				else if (buf[i] == '(' && --depth == 0) {
					open = buf + i;
					break;
				}
			}
			if (open) {
				len = open - buf;
				changed = 1;
			}
		} else if (len && buf[len - 1] == ']') {
			open = NULL;
			for (size_t i = len; i-- > 0; )
				if (buf[i] == '[') {
					open = buf + i;
					break;
				}
			if (open) {
				len = open - buf;
				changed = 1;
			}
		}
	}
	snprintf(dst, n, "%s", buf);
}

/* ------------------------------------------------------- gamelist.xml */

/* The scraper app (a PC app, coming) writes, per system folder, a
 * RecalBox/EmulationStation gamelist.xml with the display names, and the
 * label pictures the frontend draws in media/x7/. The names are read
 * here; the rest of the file is ignored.
 *
 * The parser is small on purpose (no XML library on the console). It
 * runs in two passes: the whole file is scanned as raw text first (the
 * <game>/<folder> elements and the ranges of their <path>/<name> text
 * are recorded), and only afterwards the entities and CDATA sections
 * of the recorded ranges are decoded in place. Decoding only ever makes
 * the text shorter, so the recorded offsets stay valid, and scanning
 * raw text means a '<' that decoding produced (from "&lt;" for
 * example) can never be mistaken for markup. Anything malformed is
 * ignored instead of failing. */

#define GAMELIST_MAX	(16u << 20)	/* a bigger file: ignore it */
#define GAMELIST_ENTRIES \
	(1u << 16)			/* more entries: keep the first ones */

struct gl_entry {
	const char *path, *name;	/* decoded, into the file buffer */
	char *ps, *pe, *ns, *ne;	/* the raw text ranges, pass 1 */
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

/* does the tag at p start with <name, and is the name complete (the
 * character after it ends the tag name)? */
static int tag_is(const char *p, const char *end, const char *name)
{
	size_t l = strlen(name);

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
static char *gl_trim(char *s)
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
static char *gl_squeeze(char *s)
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

/* the RAW text range of the <tag> element at or after p (up to end):
 * *ts is the first text character, *te the end - the next '<' that does
 * not open a complete CDATA section (an unclosed one ends the text at
 * its '<', like gl_decode()), or end. 1 when the element is there, 0
 * when there is no such element or its tag is malformed. The text is
 * NOT decoded: pass 1 must see raw markup only */
static int tag_text(char *p, char *end, const char *tag, char **ts,
		    char **te)
{
	char *o;

	for (; p < end; p++) {
		if (*p != '<')
			continue;
		if ((size_t)(end - p) >= 9 && !memcmp(p, "<![CDATA[", 9)) {
			p = cdata_end(p, end) - 1;
			continue;
		}
		if (!tag_is(p + 1, end, tag))
			continue;
		o = (char *)tag_end(p + 1, end);	/* the '>' of the tag */
		if (!o)
			return 0;
		o++;
		*ts = o;
		for (*te = o; *te < end; ) {
			if (**te != '<') {
				(*te)++;
				continue;
			}
			if ((size_t)(end - *te) >= 9 &&
			    !memcmp(*te, "<![CDATA[", 9)) {
				char *c = *te + 9;

				while (c + 2 < end &&
				       !(c[0] == ']' && c[1] == ']' &&
					 c[2] == '>'))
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
	return 0;
}

/* the next <game or <folder opening tag at or after p, or NULL: the
 * tags inside a CDATA section are data, not elements */
static char *find_elem(char *p, char *end)
{
	for (; p < end; p++) {
		if (*p != '<' || p + 1 >= end)
			continue;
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
static void set_name(struct ggame *g, const char *name)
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

/* The gamelist.xml of the system folder <base>: its <name>s replace the
 * file-name-derived display names of the games of g[]. Matching is on
 * the <path> (relative to the folder, a leading "./" stripped), best
 * match winning: the file the scan chose, then the folder entry itself,
 * then any path inside the folder (the gamelist of a sub-folder game
 * may name another disc than the one the scan picked). Matching can
 * change the names, so the caller sorts the games afterwards. A
 * missing, big or malformed file is ignored. */
static void apply_gamelist(const char *base, struct ggame *g, int ng)
{
	struct stat st;
	char path[700], fold[512];
	char *buf, *end, *p;
	struct gl_entry *ent = NULL;
	size_t nent = 0, ecap = 0, bl = strlen(base);
	int i, j, parsing = 1;
	FILE *f;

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
	/* pass 1: the elements and their RAW text ranges (the scanning
	 * must not see decoded text: a "&lt;name&gt;" inside a name must
	 * not be taken for markup) */
	p = buf;
	while (parsing && (p = find_elem(p, end)) != NULL) {
		char *o = (char *)tag_end(p + 1, end);	/* the '>' */
		char *lim, *ps, *pe, *ns, *ne;

		if (!o) {
			p++;		/* malformed tag: skip it */
			continue;
		}
		/* the element's text ends at the next element or at the
		 * end (the elements do not nest) */
		lim = find_elem(o + 1, end);
		if (!lim)
			lim = end;
		if (tag_text(o + 1, lim, "path", &ps, &pe) &&
		    tag_text(o + 1, lim, "name", &ns, &ne) &&
		    ps < pe && ns < ne) {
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
				ent[nent].ps = ps;
				ent[nent].pe = pe;
				ent[nent].ns = ns;
				ent[nent].ne = ne;
				ent[nent].seq = (int)nent;	/* file order */
				nent++;
			}
		}
		p = o + 1;
	}

	/* pass 2: decode the recorded text ranges now that the whole file
	 * has been scanned; decoding only shrinks, so the recorded
	 * offsets and the pointers stay valid. The paths keep their
	 * trimmed whitespace (they are the match keys), the names are
	 * squeezed */
	for (j = 0; j < (int)nent; j++) {
		gl_decode(ent[j].ps, ent[j].pe);
		ent[j].path = gl_trim(ent[j].ps);
		gl_decode(ent[j].ns, ent[j].ne);
		ent[j].name = gl_squeeze(ent[j].ns);
	}
	if (nent > 1)
		qsort(ent, nent, sizeof(*ent), by_path);

	for (i = 0; i < ng; i++) {
		const char *rel, *slash;
		const struct gl_entry *hit;
		size_t fl, k;

		/* the game's file is under the folder's path: the part
		 * below it is what the gamelist <path> speaks of */
		if (strncmp(g[i].file, base, bl) || g[i].file[bl] != '/')
			continue;
		rel = g[i].file + bl + 1;
		slash = strchr(rel, '/');
		if (!rel[0])
			continue;
		/* the file the scan chose; a hit whose name squeezed to
		 * nothing counts as a miss, so the tiers below still
		 * run */
		hit = find_path(ent, nent, rel);
		if (hit && !hit->name[0])
			hit = NULL;
		if (!hit && slash) {
			/* the folder entry itself, then any path inside
			 * the folder: the gamelist may name another disc
			 * than the one the scan picked */
			fl = (size_t)(slash - rel);
			if (fl + 1 >= sizeof(fold))
				continue;
			memcpy(fold, rel, fl);
			fold[fl] = 0;
			hit = find_path(ent, nent, fold);
			if (hit && !hit->name[0])
				hit = NULL;
			if (!hit) {
				fold[fl] = '/';
				fold[fl + 1] = 0;
				k = path_lower(ent, nent, fold);
				if (k < nent &&
				    !strncmp(gl_path(&ent[k]), fold, fl + 1))
					hit = &ent[k];
			}
		}
		if (hit && hit->name[0])
			set_name(&g[i], hit->name);
	}

	free(ent);
	free(buf);
}

/* the games of the folder <base>: the entries of read_dir() turned into
 * games. A sub-folder is one game when it holds a startable file (the
 * first sorted .m3u, else .cue, .chd, .pbp, .iso, else the first file not
 * hidden by the rules above; one level deep), otherwise it is left out.
 * When a CD image is in the folder, the tracks are skipped. Sorted by
 * display name. Returns the count; *out: malloc'd (the caller frees), or
 * NULL to only count. */
static int scan_games(const char *base, struct ggame **out)
{
	struct ent *e = NULL;
	struct ggame *g;
	int cd, n, ng = 0, i;

	n = read_dir(base, &e, &cd);
	g = calloc(n ? (size_t)n : 1, sizeof(*g));
	if (!g) {
		free(e);
		return 0;
	}
	for (i = 0; i < n; i++) {
		if (e[i].dir) {
			char path[1280];
			struct ent *in = NULL;
			int icd, m, j, k;
			const char *start = NULL;
			static const char *const pri[] = {
				"m3u", "cue", "chd", "pbp", "iso", NULL,
			};

			snprintf(path, sizeof(path), "%s/%s", base, e[i].name);
			m = read_dir(path, &in, &icd);
			for (j = 0; pri[j] && !start; j++)
				for (k = 0; k < m; k++)
					if (!in[k].dir && ext_is(in[k].name, pri[j])) {
						start = in[k].name;
						break;
					}
			if (!start)
				for (k = 0; k < m && !start; k++)
					if (!in[k].dir &&
					    !(icd && ext_is_track(in[k].name)))
						start = in[k].name;
			/* start points into in[]: build the path BEFORE
			 * free(in) (use-after-free). Build into path[]
			 * (big enough for the worst case) and copy only
			 * when it fits ggame.file. */
			if (start) {
				int l = snprintf(path, sizeof(path),
						"%s/%s/%s", base, e[i].name,
						start);
				if (l > 0 && (size_t)l < sizeof(g[ng].file)) {
					display_name(g[ng].name,
						     sizeof(g[ng].name),
						     e[i].name);
					memcpy(g[ng].file, path,
					       (size_t)l + 1);
					ng++;
				}
			}
			free(in);
			continue;
		}
		if (cd && ext_is_track(e[i].name))
			continue;		/* a track of the CD game */
		display_name(g[ng].name, sizeof(g[ng].name), e[i].name);
		snprintf(g[ng].file, sizeof(g[ng].file), "%s/%s",
			 base, e[i].name);
		ng++;
	}
	/* the gamelist names replace the file-name ones (the count at
	 * start does not need the gamelist), then the sort follows the
	 * new display names */
	if (out && ng)
		apply_gamelist(base, g, ng);
	free(e);
	if (ng > 1)
		qsort(g, ng, sizeof(g[0]), by_game);
	if (out)
		*out = g;
	else
		free(g);
	return ng;
}

int games_init(void)
{
	char full[600];
	FILE *f;
	char line[256];
	int i;

	nsys = nshown = 0;
	path_of(full, sizeof(full), SYSTEMS_FILE);
	f = fopen(full, "re");
	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f) && nsys < G_MAX_SYSTEMS) {
		char folder[32], emus[160], *name, *tok, *save;
		struct gsystem *s = &sys[nsys];
		int used;

		if (line[0] == '#' || sscanf(line, "%31s %159s %n", folder, emus, &used) < 2)
			continue;
		name = line + used;
		name[strcspn(name, "\r\n")] = 0;
		memset(s, 0, sizeof(*s));
		snprintf(s->folder, sizeof(s->folder), "%s", folder);
		/* the name column of systems.txt is the display name */
		snprintf(s->name, sizeof(s->name), "%s", *name ? name : folder);
		for (tok = strtok_r(emus, ",", &save); tok && s->nemu < G_MAX_EMU;
		     tok = strtok_r(NULL, ",", &save))
			if (emu_installed(tok))
				snprintf(s->emu[s->nemu++], sizeof(s->emu[0]), "%s", tok);
		if (!s->nemu)
			continue;
		/* the model id: the folder, except fbneo -> arcade */
		{
			char path[300];
			const char *id = !strcmp(folder, "fbneo") ? "arcade" : folder;

			snprintf(path, sizeof(path), "%s/%s.x7s", MODELS_DIR, id);
			path_of(full, sizeof(full), path);
			s->has_model = access(full, R_OK) == 0;
		}
		{
			char path[300];

			snprintf(path, sizeof(path), "%s/%s", ROMS, folder);
			path_of(full, sizeof(full), path);
			s->ngames = scan_games(full, NULL);
		}
		nsys++;
	}
	fclose(f);
	for (i = 0; i < nsys; i++)
		if (sys[i].ngames > 0)
			shown[nshown++] = i;
	return 0;
}

int games_nshown(void)
{
	return nshown;
}

const struct gsystem *games_get(int i)
{
	if (i < 0 || i >= nshown)
		return NULL;
	return &sys[shown[i]];
}

const struct ggame *games_list(int i, int *n)
{
	char path[300], full[600];

	*n = 0;
	if (i < 0 || i >= nshown)
		return NULL;
	if (!lists[i]) {
		const struct gsystem *s = games_get(i);
		struct ggame *g = NULL;
		int ng;

		snprintf(path, sizeof(path), "%s/%s", ROMS, s->folder);
		path_of(full, sizeof(full), path);
		ng = scan_games(full, &g);
		if (!g)
			return NULL;		/* out of memory: nothing shown */
		lists[i] = g;
		listn[i] = ng;
	}
	*n = listn[i];
	return lists[i];
}

int games_share_ready(void)
{
	char path[300];
	struct stat st;

	path_of(path, sizeof(path), ROMS);
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* x7-browser's share_problem(), with the paths through path_of() */
const char *games_share_problem(void)
{
	char sh[300], root[300];
	struct stat a, b;
	struct statvfs v;

	path_of(sh, sizeof(sh), "/share");
	path_of(root, sizeof(root), "/");
	if (stat(sh, &a) || stat(root, &b) || a.st_dev == b.st_dev)
		return NULL;
	if (statvfs(sh, &v))
		return NULL;
	if (v.f_flag & ST_RDONLY)
		return "X7DATA is read-only: games will not save. Check the card on a PC.";
	if ((unsigned long long)v.f_bavail * v.f_frsize < SHARE_LOW)
		return "X7DATA is almost full: games may not save.";
	return NULL;
}

struct x7_system *games_model(int i)
{
	char base[300], path[600];
	const struct gsystem *s;

	if (i < 0 || i >= nshown)
		return NULL;
	s = games_get(i);
	if (!s->has_model)
		return NULL;
	if (model_loaded[i])
		return &model_store[i];
	if (model_failed[i])
		return NULL;	/* not again every frame */
	snprintf(base, sizeof(base), "%s/%s.x7s", MODELS_DIR,
		 !strcmp(s->folder, "fbneo") ? "arcade" : s->folder);
	path_of(path, sizeof(path), base);
	if (x7s_load(path, &model_store[i])) {
		model_failed[i] = 1;
		return NULL;
	}
	model_loaded[i] = 1;
	return &model_store[i];
}

void games_models_free(int keep)
{
	int i;

	for (i = 0; i < nshown; i++) {
		if (i != keep && model_loaded[i]) {
			x7s_free(&model_store[i]);
			model_loaded[i] = 0;
		}
		model_failed[i] = 0;	/* memory is back: may load now */
	}
}

void games_lists_free(int keep)
{
	int i, j;

	for (i = 0; i < nshown; i++)
		if (i != keep && lists[i]) {
			free(lists[i]);
			lists[i] = NULL;
			listn[i] = 0;
			/* the cached labels are keyed by the game's
			 * place in its list: with the list gone they
			 * would show the wrong picture */
			for (j = 0; j < LABELS; j++)
				if (lslot[j].live && lslot[j].sys == i) {
					free(lslot[j].px);
					lslot[j].live = 0;
				}
		}
}

/* ---------------------------------------------------------- the labels */

int games_label_state(int i, int g)
{
	int j;

	if (i < 0 || i >= nshown || g < 0 || g >= listn[i] || !lists[i])
		return 2;	/* no such game: nothing to load */
	if (lists[i][g].label_missing)
		return 2;	/* missing or bad: not tried again */
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == i &&
		    lslot[j].game == g)
			return 1;
	return 0;
}

const uint16_t *games_label(int i, int g, int *w, int *h)
{
	int j;

	if (games_label_state(i, g) != 1)
		return NULL;
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == i &&
		    lslot[j].game == g) {
			lslot[j].used = ++lclock;
			if (w)
				*w = lslot[j].w;
			if (h)
				*h = lslot[j].h;
			return lslot[j].px;
		}
	return NULL;
}

int games_label_load(int i, int g)
{
	char base[600], key[512], path[1200], full[1200];
	const struct gsystem *s;
	struct ggame *gg;
	uint8_t head[8];
	uint16_t *px;
	int w, h, j, k, st;
	long size;
	FILE *f;

	st = games_label_state(i, g);
	if (st == 1) {		/* cached: just newer */
		games_label(i, g, NULL, NULL);
		return 1;
	}
	if (st == 2)
		return 0;
	s = games_get(i);
	gg = &lists[i][g];

	/* the key is the game's entry name in the system folder: the rom
	 * file name with its extension, or the sub-folder's name */
	{
		char tmp[600];

		snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
		path_of(base, sizeof(base), tmp);
	}
	if (strncmp(gg->file, base, strlen(base)) ||
	    gg->file[strlen(base)] != '/') {
		gg->label_missing = 1;
		return 0;
	}
	{
		const char *rel = gg->file + strlen(base) + 1;
		const char *slash = strchr(rel, '/');

		if (slash)
			snprintf(key, sizeof(key), "%.*s",
				 (int)(slash - rel), rel);
		else
			snprintf(key, sizeof(key), "%s", rel);
	}
	snprintf(path, sizeof(path), "%s/%s/media/x7/%s.x7l", ROMS,
		 s->folder, key);
	path_of(full, sizeof(full), path);

	f = fopen(full, "re");
	if (!f)
		goto missing;
	/* the header: "X7L1", the width and the height (u16 LE, 1..256),
	 * then the pixels; the file must hold exactly header + pixels */
	if (fread(head, 1, sizeof(head), f) != sizeof(head) ||
	    memcmp(head, "X7L1", 4)) {
		fclose(f);
		goto missing;
	}
	w = head[4] | head[5] << 8;
	h = head[6] | head[7] << 8;
	if (w < 1 || w > 256 || h < 1 || h > 256 ||
	    fseek(f, 0, SEEK_END) || (size = ftell(f)) !=
	    (long)sizeof(head) + (long)w * h * 2) {
		fclose(f);
		goto missing;
	}
	px = malloc((size_t)w * h * 2);
	if (!px) {
		fclose(f);
		return 0;	/* no memory: try again later */
	}
	if (fseek(f, (long)sizeof(head), SEEK_SET) ||
	    fread(px, 2, (size_t)w * h, f) != (size_t)w * h) {
		free(px);
		fclose(f);
		goto missing;
	}
	fclose(f);

	/* room for it: a free slot when there is one, else the least
	 * recently used slot out. A free slot must never lose to a
	 * cached one, so step to k when k is free, or (only while j
	 * holds a label) when k is less recently used than j. */
	j = 0;
	for (k = 1; k < LABELS; k++)
		if (!lslot[k].live ||
		    (lslot[j].live && lslot[k].used < lslot[j].used))
			j = k;
	if (lslot[j].live)
		free(lslot[j].px);
	lslot[j].live = 1;
	lslot[j].sys = i;
	lslot[j].game = g;
	lslot[j].px = px;
	lslot[j].w = w;
	lslot[j].h = h;
	lslot[j].used = ++lclock;
	return 1;

missing:
	gg->label_missing = 1;	/* not tried again until opened again */
	return 0;
}

void games_label_free(void)
{
	int j;

	for (j = 0; j < LABELS; j++)
		if (lslot[j].live) {
			free(lslot[j].px);
			lslot[j].live = 0;
		}
}

void games_label_forget(int i)
{
	int g;

	if (i < 0 || i >= nshown || !lists[i])
		return;
	for (g = 0; g < listn[i]; g++)
		lists[i][g].label_missing = 0;
}