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
#include <errno.h>
#include <fcntl.h>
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
 * before a game is launched); keyed by the system's own index, so a
 * delete that shifts the shown list leaves them in place */
static struct x7_system model_store[G_MAX_SYSTEMS];
static int model_loaded[G_MAX_SYSTEMS];
static int model_failed[G_MAX_SYSTEMS];	/* bad file or no memory */

/* the game lists, built when a system is first opened and kept; keyed
 * by the system's own index, as the models are */
static struct ggame *lists[G_MAX_SYSTEMS];
static int listn[G_MAX_SYSTEMS];

/* the cartridge labels (roms/<folder>/media/x7/<key>.x7l, small RGB565
 * pictures the scraper app writes next to the gamelist.xml, converted
 * by tools/frontend/mklabel.py). Loading one costs SD-card I/O, so
 * main.c loads at most one per frame; the cache holds LABELS of them,
 * the least recently used going first out. A slot is keyed by the
 * system's own index (games_sys_index(), not its place in the shown
 * list, which a delete can shift) and the game's place in its list;
 * the lists are kept, so the keys stay valid (games_lists_free()
 * empties the slots of a list it frees). */
#define LABELS		8

struct label_slot {
	int live;			/* the slot holds a label */
	int sys, game;		/* the system (own index) and the game */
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

static int save_like(const char *name);

/* x7-browser's hidden() */
static int hidden(const char *name)
{
	static const char *const skip[] = {
		"txt", "nfo", "xml", "json", "jpg", "jpeg", "png", "gif", "bmp",
		"pdf", "md", "htm", "html", "srm", "sav", "state", "cfg", "ini",
		"db", "lpl", "mcr", "mcd", "mc", "eep", "fla", "rtc", "auto",
		"sta", "state0", "state1", "state2", "state3", "state4",
		"state5", "state6", "state7", "state8", "state9", NULL,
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
	/* every save state slot, .state10 and up too: a save is never a
	 * game, and Delete keeps exactly what is hidden this way */
	return save_like(name);
}

/* the extensions that hold a save or a memory-card image: they are
 * never listed as a game and never removed with one */
static int save_like(const char *name)
{
	static const char *const sv[] = {
		"srm", "sav", "mcr", "mcd", "mc", "eep", "fla", "rtc",
		"auto", "sta", NULL,
	};
	const char *dot = strrchr(name, '.');
	int i;

	if (!dot)
		return 0;
	for (i = 0; sv[i]; i++)
		if (!strcasecmp(dot + 1, sv[i]))
			return 1;
	/* .state (the first save state slot), .state1, .state12 ... */
	return !strncasecmp(dot + 1, "state", 5) &&
	       !dot[6 + strspn(dot + 6, "0123456789")];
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
		/* the label pictures live in media/: never a game */
		if (dir && !strcmp(de->d_name, "media"))
			continue;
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
	buf[n] = 0;
	*bufp = buf;
	*lenp = n;
	return 0;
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
 * 1 yes, 0 no, -1 out of memory */
static int gl_path_is(const char *ps, const char *pe, const char *entry)
{
	char *p = gl_path_str(ps, pe);
	size_t el = strlen(entry);
	int eq;

	if (!p)
		return -1;
	eq = !strcmp(p, entry) ||
	     (!strncmp(p, entry, el) && p[el] == '/');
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

/* the <name> element within [p, end): *s the '<' that opens it, *e the
 * character past the '>' that closes it, *ts and *te the raw text
 * range;
 * 1 when the element is there and whole, 0 when there is none or it is
 * malformed (a game may well have no name element) */
static int gl_name_elem(char *p, char *end, char **s, char **e,
			char **ts, char **te)
{
	for (; p < end; p++) {
		char *o, *gt, *c;

		if (*p != '<')
			continue;
		if ((size_t)(end - p) >= 9 && !memcmp(p, "<![CDATA[", 9)) {
			p = cdata_end(p, end) - 1;
			continue;
		}
		if (!tag_is(p + 1, end, "name"))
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
		for (*te = o; *te < end; ) {
			if (**te != '<') {
				(*te)++;
				continue;
			}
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
		/* the closing tag: the next </name at or after the text */
		for (c = *te; c < end; ) {
			if (*c == '<' && c + 1 < end && c[1] == '/' &&
			    c + 2 <= end && tag_is(c + 2, end, "name")) {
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
		e.has_name = gl_name_elem(o + 1, e.lim, &e.ms, &e.me,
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
		     gl_name_elem(c, el[i].lim, &s, &e, &ts, &te); c = e) {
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
 * -4 the file has more elements than this build writes */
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
	if (rc == -1 || (rc == 0 && len == 0)) {
		/* no gamelist yet: write one with this game. An empty
		 * name has no element to remove and no file to make:
		 * there is nothing to do */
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
		rc = gl_write(path, file, (size_t)n);
		return rc ? -3 : 0;
	}
	if (rc)
		return rc == -3 ? -2 : -1;
	scan = gl_blank_copy(buf, len, &end);
	if (!scan) {
		free(buf);
		return -2;
	}
	/* a file without the closing tag is not a gamelist this build
	 * writes: leave it alone and say so */
	if (!memmem(scan, (size_t)(end - scan), "</gameList>", 11)) {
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
		char *q = memmem(scan, (size_t)(end - scan),
				 "</gameList>", 11);
		char ins[6 * 288 + 6 * 128 + 64];
		int n = snprintf(ins, sizeof(ins),
				 "\t<game>\n\t\t<path>./%s</path>\n",
				 ent_esc);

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
			       (size_t)(q - scan), ins);
	} else if (hit->has_name) {
		/* the new name replaces the text of the element */
		rc = gl_splice(&buf, &len, (size_t)(hit->ns - scan),
			       (size_t)(hit->ne - scan), nm_esc);
	} else {
		/* no <name> yet: one goes after </path> */
		char *c = hit->pe;
		char *gt;
		char ins[6 * 128 + 32];

		if (c >= end || *c != '<' || c + 1 >= end || c[1] != '/' ||
		    c + 2 > end || !tag_is(c + 2, end, "path")) {
			rc = -1;	/* malformed: left alone */
			goto out;
		}
		gt = (char *)tag_end(c + 2, end);
		if (!gt) {
			rc = -1;
			goto out;
		}
		snprintf(ins, sizeof(ins), "\n\t\t<name>%s</name>", nm_esc);
		rc = gl_splice(&buf, &len, (size_t)(gt + 1 - scan),
			       (size_t)(gt + 1 - scan), ins);
	}
	if (rc) {
		rc = -2;
		goto out;
	}
write:
	rc = gl_write(path, buf, len);
	if (rc)
		rc = -3;	/* the card refused: the old file stays */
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
int gamelist_remove_entry(const char *folder, const char *entry)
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
	if (!memmem(scan, (size_t)(end - scan), "</gameList>", 11)) {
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
		m = gl_path_is(el[i].ps, el[i].pe, entry);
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

/* the system's own index behind the i-th shown system: the caches
 * (models, lists, label slots) are keyed by it, so a delete that
 * shifts the shown list leaves them in place. -1 no such system */
int games_sys_index(int i)
{
	if (i < 0 || i >= nshown)
		return -1;
	return shown[i];
}

const struct ggame *games_list(int i, int *n)
{
	char path[300], full[600];
	int si;

	*n = 0;
	if (i < 0 || i >= nshown)
		return NULL;
	si = shown[i];
	if (!lists[si]) {
		const struct gsystem *s = games_get(i);
		struct ggame *g = NULL;
		int ng;

		snprintf(path, sizeof(path), "%s/%s", ROMS, s->folder);
		path_of(full, sizeof(full), path);
		ng = scan_games(full, &g);
		if (!g)
			return NULL;		/* out of memory: nothing shown */
		lists[si] = g;
		listn[si] = ng;
	}
	*n = listn[si];
	return lists[si];
}

/* the entry key of the game <g> of the i-th shown system: the rom file
 * name, or the sub-folder's name for a sub-folder game. 0 ok, -1 no
 * such game */
int games_entry(int i, int g, char *dst, size_t n)
{
	char tmp[600], base[600];
	const struct gsystem *s;
	const struct ggame *gg;
	const char *rel, *slash;
	int si;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si])
		return -1;
	s = games_get(i);
	gg = &lists[si][g];
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	if (strncmp(gg->file, base, strlen(base)) ||
	    gg->file[strlen(base)] != '/')
		return -1;
	rel = gg->file + strlen(base) + 1;
	slash = strchr(rel, '/');
	if (slash)
		snprintf(dst, n, "%.*s", (int)(slash - rel), rel);
	else
		snprintf(dst, n, "%s", rel);
	return 0;
}

int games_loaded(int i)
{
	return i >= 0 && i < nshown && lists[shown[i]] != NULL;
}

/* forget the list of the i-th system (it changed on the card): the
 * next games_list() builds it again. A pointer into the list is not
 * valid afterwards */
void games_reload(int i)
{
	int j, si;

	if (i < 0 || i >= nshown)
		return;
	si = shown[i];
	if (!lists[si])
		return;
	free(lists[si]);
	lists[si] = NULL;
	listn[si] = 0;
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si) {
			free(lslot[j].px);
			lslot[j].live = 0;
		}
}

/* remove the entries of the open folder <d>: every file and folder
 * goes, except a save or a memory-card image (it sets *kept and
 * stays, so the folder is kept for it). A link is never followed (it
 * is unlinked, its target is not touched); an entry on another device
 * (a mount point) is refused, never crossed. 0 done, -1 an entry
 * could not be removed (earlier ones may already be gone) */
static int rm_dir(DIR *d, dev_t root_dev, int *kept)
{
	struct dirent *de;
	int err = 0;

	while ((de = readdir(d))) {
		char name[512];
		struct stat st;
		int dfd;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (save_like(de->d_name)) {
			*kept = 1;
			continue;
		}
		if (snprintf(name, sizeof(name), "%s", de->d_name) >=
		    (int)sizeof(name)) {
			err = -1;
			continue;
		}
		if (fstatat(dirfd(d), name, &st, AT_SYMLINK_NOFOLLOW))
			continue;	/* gone or cannot be said: skip */
		if (st.st_dev != root_dev) {
			err = -1;	/* a mount point: never cross */
			continue;
		}
		if (S_ISLNK(st.st_mode) || S_ISREG(st.st_mode)) {
			if (unlinkat(dirfd(d), name, 0))
				err = -1;
		} else if (S_ISDIR(st.st_mode)) {
			DIR *sd;

			dfd = openat(dirfd(d), name,
				     O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
			if (dfd < 0) {
				err = -1;
				continue;
			}
			sd = fdopendir(dfd);
			if (!sd) {
				close(dfd);
				err = -1;
				continue;
			}
			int sub_kept = 0;

			if (rm_dir(sd, root_dev, &sub_kept))
				err = -1;
			closedir(sd);
			/* a folder that holds a save stays, and so do
			 * the ones above it: that is not a failure */
			if (sub_kept)
				*kept = 1;
			else if (unlinkat(dirfd(d), name, AT_REMOVEDIR))
				err = -1;
		} else {
			err = -1;	/* a device node or the like */
		}
	}
	return err;
}

/* remove the folder <path> and everything in it, or a single file;
 * root_dev is the device the game lives on (see rm_dir()). A save or
 * a memory-card image inside is kept and the folder stays for it.
 * 0 done, -1 nothing was removed, -2 only partly (some entries may
 * already be gone) */
static int rm_tree(const char *path, dev_t root_dev)
{
	struct stat st;
	DIR *d;
	int dfd, kept = 0, err;

	if (fstatat(AT_FDCWD, path, &st, AT_SYMLINK_NOFOLLOW))
		return -1;
	if (S_ISLNK(st.st_mode) || S_ISREG(st.st_mode))
		return unlinkat(AT_FDCWD, path, 0) ? -1 : 0;
	if (!S_ISDIR(st.st_mode))
		return -1;
	if (st.st_dev != root_dev)
		return -1;	/* a mount point: not ours to empty */
	dfd = openat(AT_FDCWD, path,
		     O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (dfd < 0)
		return -1;
	d = fdopendir(dfd);
	if (!d) {
		close(dfd);
		return -1;
	}
	err = rm_dir(d, root_dev, &kept);
	closedir(d);
	if (err)
		return -2;	/* partly: some entries may be gone */
	if (kept)
		return 0;	/* the folder stays for the saves */
	if (rmdir(path))
		return -2;	/* it is not empty after all */
	return 0;
}

/* the track files named by CD image sheets */
struct tracks {
	char (*v)[256];
	size_t n, cap;
};

/* add a name a sheet gives, when it is one a delete may remove: a bare
 * file name of a kind the scan hides as a track. Anything else (a
 * path, a save, the gamelist, another game) is left out, so a sheet
 * can never take it away. 0 ok, -1 out of memory */
static int track_add(struct tracks *t, const char *name)
{
	size_t l = strlen(name);

	if (!l || l >= sizeof(t->v[0]) || strchr(name, '/') ||
	    strchr(name, '\\') || strstr(name, ".."))
		return 0;
	if (name[0] == '.' || !ext_is_track(name) || save_like(name))
		return 0;
	if (t->n == t->cap) {
		size_t ncap = t->cap ? t->cap * 2 : 16;
		void *nv = realloc(t->v, ncap * sizeof(t->v[0]));

		if (!nv)
			return -1;
		t->v = nv;
		t->cap = ncap;
	}
	memcpy(t->v[t->n++], name, l + 1);
	return 0;
}

/* the next field of a sheet line at *pp, in quotes (it may then hold
 * spaces) or bare, cut in place; NULL at the end of the line */
static char *sheet_field(char **pp)
{
	char *p = *pp, *start;
	char stop;

	while (*p == ' ' || *p == '\t')
		p++;
	if (!*p)
		return NULL;
	stop = *p == '"' ? '"' : 0;
	if (stop)
		p++;
	start = p;
	while (*p && (stop ? *p != stop : *p != ' ' && *p != '\t'))
		p++;
	if (*p)
		*p++ = 0;
	*pp = p;
	return start;
}

/* add the track files of the sheet <sheet> of <base> to *t: the FILE
 * lines of a .cue, the fifth field of the lines of a .gdi (after its
 * first line, the track count), the same-stem .img and .sub of a
 * .ccd. A sheet that cannot be read names nothing. 0 ok, -1 out of
 * memory */
static int sheet_tracks(const char *base, const char *sheet,
			struct tracks *t)
{
	char path[1400], line[1200], name[300];
	int cue = ext_is(sheet, "cue"), first = 1, rc = 0;
	FILE *f;

	if (ext_is(sheet, "ccd")) {
		const char *dot = strrchr(sheet, '.');
		int stem = (int)(dot - sheet);

		snprintf(name, sizeof(name), "%.*s.img", stem, sheet);
		if (track_add(t, name))
			return -1;
		snprintf(name, sizeof(name), "%.*s.sub", stem, sheet);
		return track_add(t, name);
	}
	snprintf(path, sizeof(path), "%s/%s", base, sheet);
	f = fopen(path, "re");
	if (!f)
		return 0;
	while (!rc && fgets(line, sizeof(line), f)) {
		char *p = line, *w;
		int i;

		line[strcspn(line, "\r\n")] = 0;
		/* the mark some PC editors put in front of a file */
		if (!strncmp(p, "\xef\xbb\xbf", 3))
			p += 3;
		w = sheet_field(&p);
		if (!w)
			continue;
		if (cue) {
			if (strcasecmp(w, "FILE"))
				continue;
			w = sheet_field(&p);
		} else if (first) {
			first = 0;
			continue;
		} else {
			for (i = 1; i < 5 && w; i++)
				w = sheet_field(&p);
		}
		if (w)
			rc = track_add(t, w);
	}
	fclose(f);
	return rc;
}

/* remove the track files of the CD image sheet <entry> of <base>,
 * keeping those another sheet in the folder still names. A .m3u takes
 * nothing with it: the discs it lists are games of their own. The
 * sheet itself is not removed here. *removed: the files that went.
 * 0 ok, -1 a track could not be removed */
static int rm_cd_refs(const char *base, const char *entry, int *removed)
{
	struct tracks mine = { 0 }, others = { 0 };
	char path[1400];
	struct dirent *de;
	struct stat st;
	size_t i, j;
	DIR *d;
	int rc = 0;

	*removed = 0;
	if (ext_is(entry, "m3u"))
		return 0;
	if (sheet_tracks(base, entry, &mine)) {
		rc = -1;
		goto out;
	}
	if (!mine.n)
		goto out;
	d = opendir(base);
	if (!d) {
		rc = -1;
		goto out;
	}
	while (!rc && (de = readdir(d))) {
		if (de->d_name[0] == '.' || !ext_is_image(de->d_name) ||
		    ext_is(de->d_name, "m3u") ||
		    !strcasecmp(de->d_name, entry))
			continue;
		rc = sheet_tracks(base, de->d_name, &others);
	}
	closedir(d);
	if (rc)
		goto out;
	for (i = 0; i < mine.n; i++) {
		/* the card does not tell upper from lower case */
		for (j = 0; j < others.n; j++)
			if (!strcasecmp(mine.v[i], others.v[j]))
				break;
		if (j < others.n)
			continue;
		snprintf(path, sizeof(path), "%s/%s", base, mine.v[i]);
		/* not there, or not a plain file: nothing of ours */
		if (lstat(path, &st) || !S_ISREG(st.st_mode))
			continue;
		if (unlink(path))
			rc = -1;
		else
			(*removed)++;
	}
out:
	free(mine.v);
	free(others.v);
	return rc;
}

/* rename the game <g> of the system <i>: the gamelist of the system
 * folder gets the new name first (NULL or an empty name removes the
 * gamelist's one and the file name shows), then the in-memory list
 * follows and is sorted again. The name is squeezed and trimmed the
 * way the reader reads it, so what shows and what is saved agree, and
 * a name of nothing but spaces counts as empty. Returns the game's
 * new place in its list, -1 when the arguments are bad or memory ran
 * out (nothing changed), -2 when the gamelist is damaged or not
 * readable (the rename was not saved), -3 when the card refused the
 * write (nothing changed), -4 when the gamelist is too big to edit
 * (not saved). */
int games_rename(int i, int g, const char *name)
{
	char entry[G_ENTRY_MAX], nm[256], file[512], tmp[600], base[600];
	const struct gsystem *s;
	struct ggame *list;
	const char *saved;
	int ng, j, ni = -1, grc, si;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si])
		return -1;
	s = games_get(i);
	if (games_entry(i, g, entry, sizeof(entry)))
		return -1;
	snprintf(file, sizeof(file), "%s", lists[si][g].file);
	saved = name;
	if (name) {
		snprintf(nm, sizeof(nm), "%s", name);
		saved = gl_squeeze(gl_trim(nm));
		if (!saved[0])
			saved = "";	/* spaces alone: the name goes */
	}
	/* games_entry() has checked that the file is under the system
	 * folder */
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	grc = gamelist_set_name(s->folder, entry, file + strlen(base) + 1,
				saved);
	if (grc)
		return grc == -1 ? -2 : grc == -2 ? -1 : grc;
	list = lists[si];
	ng = listn[si];
	if (saved && saved[0])
		set_name(&list[g], saved);
	else {
		display_name(nm, sizeof(nm), entry);
		set_name(&list[g], nm);
	}
	if (ng > 1)
		qsort(list, (size_t)ng, sizeof(*list), by_game);
	/* the list moved: the cached labels are keyed by the game's
	 * place in it, so they would show the wrong picture - the
	 * slots of this system go (keyed by the system, not by its
	 * shown place, which a later delete may change) */
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si) {
			free(lslot[j].px);
			lslot[j].live = 0;
		}
	for (j = 0; j < ng; j++)
		if (!strcmp(list[j].file, file)) {
			ni = j;
			break;
		}
	return ni;
}

/* the files of the i-th shown system changed: forget its list, count
 * it again and rebuild the shown systems */
static void games_recount(int i, const char *base)
{
	int si = shown[i], j;

	games_reload(i);
	sys[si].ngames = scan_games(base, NULL);
	nshown = 0;
	for (j = 0; j < nsys; j++)
		if (sys[j].ngames > 0)
			shown[nshown++] = j;
}

/* remove the game <g> of the system <i> for good: its file (or its
 * sub-folder with its contents), its label picture, its gamelist
 * entries. The saves and memory-card images are not touched (they
 * are not under the game's folder, and the ones inside it are kept,
 * with the folder). A CD image sheet takes its track files with it.
 * The system is recounted and the shown list rebuilt: a display
 * index from before is not valid when the system ran out of games,
 * and the list of the system is forgotten (the next games_list()
 * builds it again).
 * 0 done, -1 the gamelist was damaged or would not write (the files
 * are gone either way), -2 the game itself could not be removed
 * (nothing was removed), -3 only partly (some of its files are gone,
 * the label and the gamelist are left alone) */
int games_delete(int i, int g)
{
	char tmp[600], base[600], full[1400], rel[500], entry[G_ENTRY_MAX];
	const struct gsystem *s;
	struct stat st, bst;
	int sidx, rc = 0, tracks = 0;

	if (i < 0 || i >= nshown)
		return -2;
	sidx = shown[i];
	if (g < 0 || g >= listn[sidx] || !lists[sidx])
		return -2;
	s = games_get(i);
	if (games_entry(i, g, entry, sizeof(entry)))
		return -2;
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	snprintf(full, sizeof(full), "%s/%s", base, entry);
	if (stat(base, &bst))
		return -2;
	/* the game itself: a plain file goes, a sub-folder with its
	 * contents; a link or anything else is refused. A CD image
	 * sheet is read BEFORE it goes: the sheet names the track
	 * files, and once it is gone they cannot be found */
	if (lstat(full, &st))
		return -2;
	if (S_ISDIR(st.st_mode))
		rc = rm_tree(full, bst.st_dev);
	else if (S_ISREG(st.st_mode)) {
		if (ext_is_image(entry) &&
		    rm_cd_refs(base, entry, &tracks))
			rc = -1;	/* tracks stay: keep the game */
		else if (unlink(full))
			rc = -1;
		if (rc && tracks)
			rc = -2;	/* some tracks are gone already */
	} else
		rc = -1;
	if (rc == -1)
		return -2;
	if (rc) {
		/* what is left must show as it now is on the card */
		sync();
		games_recount(i, base);
		return -3;
	}
	/* the label picture (a missing one is fine) */
	snprintf(rel, sizeof(rel), "%s/%s/media/x7/%s.x7l", ROMS,
		 s->folder, entry);
	path_of(full, sizeof(full), rel);
	unlink(full);
	/* the gamelist entries: a damaged gamelist is left alone and the
	 * delete still counts (its entries name files that are gone) */
	if (gamelist_remove_entry(s->folder, entry) != 0)
		rc = -1;
	sync();
	/* the list and the counts follow the card */
	games_recount(i, base);
	return rc ? -1 : 0;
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
	int si;

	if (i < 0 || i >= nshown)
		return NULL;
	si = shown[i];
	s = games_get(i);
	if (!s->has_model)
		return NULL;
	if (model_loaded[si])
		return &model_store[si];
	if (model_failed[si])
		return NULL;	/* not again every frame */
	snprintf(base, sizeof(base), "%s/%s.x7s", MODELS_DIR,
		 !strcmp(s->folder, "fbneo") ? "arcade" : s->folder);
	path_of(path, sizeof(path), base);
	if (x7s_load(path, &model_store[si])) {
		model_failed[si] = 1;
		return NULL;
	}
	model_loaded[si] = 1;
	return &model_store[si];
}

void games_models_free(int keep)
{
	int i, k = keep >= 0 && keep < nshown ? shown[keep] : -1;

	for (i = 0; i < nsys; i++) {
		if (i != k && model_loaded[i]) {
			x7s_free(&model_store[i]);
			model_loaded[i] = 0;
		}
		model_failed[i] = 0;	/* memory is back: may load now */
	}
}

void games_lists_free(int keep)
{
	int i, j, k = keep >= 0 && keep < nshown ? shown[keep] : -1;

	for (i = 0; i < nsys; i++)
		if (i != k && lists[i]) {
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
	int j, si;

	if (i < 0 || i >= nshown)
		return 2;	/* no such system: nothing to load */
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si])
		return 2;	/* no such game: nothing to load */
	if (lists[si][g].label_missing)
		return 2;	/* missing or bad: not tried again */
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si &&
		    lslot[j].game == g)
			return 1;
	return 0;
}

const uint16_t *games_label(int i, int g, int *w, int *h)
{
	int j, si;

	if (games_label_state(i, g) != 1)
		return NULL;
	si = shown[i];
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si &&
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
	int w, h, j, k, st, si;
	long size;
	FILE *f;

	st = games_label_state(i, g);
	if (st == 1) {		/* cached: just newer */
		games_label(i, g, NULL, NULL);
		return 1;
	}
	if (st == 2)
		return 0;
	si = shown[i];
	s = games_get(i);
	gg = &lists[si][g];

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
	lslot[j].sys = si;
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
	int g, si;

	if (i < 0 || i >= nshown)
		return;
	si = shown[i];
	if (!lists[si])
		return;
	for (g = 0; g < listn[si]; g++)
		lists[si][g].label_missing = 0;
}