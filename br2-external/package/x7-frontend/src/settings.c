// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * settings - the frontend's own choices in /share/system/frontend-games.cfg:
 * one line per setting, tab-separated
 * "<system folder>\t<entry key or *>\t<setting>\t<value>".
 *
 * The file belongs to the user as much as to the frontend: comments and
 * lines this build does not know are kept byte for byte when it is
 * rewritten, so a newer frontend's settings survive an older one. Only
 * the lines this build changes are regenerated.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "games.h"
#include "settings.h"

#define CFG_FILE	"/share/system/frontend-games.cfg"
#define CFG_MAX		(1 << 20)	/* a settings file is a few lines;
					   above this it is not one */
#define SET_MAX		4096		/* more lines than this are not kept
					   in memory: a real file has a line
					   per changed game, and a damaged one
					   must not hold megabytes while games
					   run */
#define SYS_MAX		32		/* gsystem.folder + 1 */
#define ENTRY_MAX	288		/* one file or folder name + 1 */
#define KEY_MAX		32
#define VAL_MAX		64

/* the settings this build knows; the rest of the file is kept as it is */
static const char *const known_keys[] = { "emulator", "color",
					  "auto_colors", NULL };

struct set_line {
	char *raw;			/* the line as the file has it,
					   the line ending included */
	char sys[SYS_MAX];
	char entry[ENTRY_MAX];
	char key[KEY_MAX];
	char val[VAL_MAX];
	int fits;			/* every field fit the buffers */
	int mfit;			/* sys, entry and key fit: the line
					   can be matched and replaced */
	int known;			/* the key is one this build knows */
	int dead;			/* marked for removal on the next write */
	int markgen;			/* the drop_entry call that marked
					   it, for the rollback */
};

static struct set_line *lines;		/* grows as it is needed */
static int nlines, lines_cap;
static int loaded;		/* the file was read to the end, or there
				   is none: only then may it be written */
static int drop_gen;		/* counts the drop_entry calls */
static int holding, held;	/* settings_hold(): changes wait for
				   settings_release() to be written */

/* room for one more line; 0 ok, -1 at the limit or out of memory.
 * The lines may move: no pointer into them survives this */
static int reserve_line(void)
{
	struct set_line *nl;
	int ncap;

	if (nlines < lines_cap)
		return 0;
	if (nlines >= SET_MAX)
		return -1;
	ncap = lines_cap ? lines_cap * 2 : 32;
	if (ncap > SET_MAX)
		ncap = SET_MAX;
	nl = realloc(lines, (size_t)ncap * sizeof(*nl));
	if (!nl)
		return -1;
	lines = nl;
	lines_cap = ncap;
	return 0;
}

/* copy at most n-1 bytes and NUL-terminate; 1 when everything fit */
static int fit_str(char *dst, size_t n, const char *s, size_t len)
{
	size_t m = len < n - 1 ? len : n - 1;

	memcpy(dst, s, m);
	dst[m] = 0;
	return m == len;
}

/* one line of the file: split it at the tabs. A line that is not four
 * tab-separated fields (a comment, junk) is kept as it is and never
 * matched. mfit says the sys, entry and key fit: such a line can be
 * matched and replaced even when its value is too long to read. */
static void parse_line(struct set_line *sl, const char *text)
{
	const char *t1, *t2, *t3, *val;
	size_t l1, l2, l3;
	int i, s_ok, e_ok, k_ok, v_ok;

	sl->raw = NULL;
	sl->fits = sl->mfit = sl->known = 0;
	sl->dead = 0;
	sl->markgen = 0;
	sl->sys[0] = sl->entry[0] = sl->key[0] = sl->val[0] = 0;
	t1 = strchr(text, '\t');
	if (!t1)
		return;
	t2 = strchr(t1 + 1, '\t');
	if (!t2)
		return;
	t3 = strchr(t2 + 1, '\t');
	if (!t3)
		return;
	if (strchr(t3 + 1, '\t'))
		return;		/* five fields: not a setting line */
	val = t3 + 1;
	l1 = (size_t)(t1 - text);
	l2 = (size_t)(t2 - t1) - 1;
	l3 = (size_t)(t3 - t2) - 1;
	/* every field is copied on its own: a value too long for its
	 * buffer must not stop the match fields from being read, or
	 * the line could never be found and replaced again */
	s_ok = fit_str(sl->sys, sizeof(sl->sys), text, l1);
	e_ok = fit_str(sl->entry, sizeof(sl->entry), t1 + 1, l2);
	k_ok = fit_str(sl->key, sizeof(sl->key), t2 + 1, l3);
	v_ok = fit_str(sl->val, sizeof(sl->val), val, strlen(val));
	sl->mfit = s_ok && e_ok && k_ok;
	sl->fits = sl->mfit && v_ok;
	if (!sl->mfit)
		return;
	for (i = 0; known_keys[i]; i++)
		if (!strcmp(sl->key, known_keys[i])) {
			sl->known = 1;
			break;
		}
}

void settings_init(void)
{
	char path[600];
	FILE *f;
	char *buf, *p;
	struct stat st;
	size_t n;
	int i, whole = 1;

	for (i = 0; i < nlines; i++)
		free(lines[i].raw);
	nlines = 0;
	loaded = 0;
	path_of(path, sizeof(path), CFG_FILE);
	f = fopen(path, "re");
	if (!f) {
		/* no file at all is an empty settings, safe to write;
		 * any other failure means the file is there but could
		 * not be read, and writing would throw it away */
		loaded = errno == ENOENT;
		return;
	}
	if (fstat(fileno(f), &st) || !S_ISREG(st.st_mode) ||
	    st.st_size < 0 || (unsigned long long)st.st_size > CFG_MAX) {
		fclose(f);
		return;		/* loaded stays 0 */
	}
	buf = malloc((size_t)st.st_size + 1);
	if (!buf) {
		fclose(f);
		return;		/* loaded stays 0 */
	}
	n = fread(buf, 1, (size_t)st.st_size, f);

	fclose(f);
	if (n != (size_t)st.st_size) {
		free(buf);	/* short read: the file is not whole */
		return;
	}
	buf[n] = 0;
	/* everything after a NUL byte would be lost on the next write */
	if (memchr(buf, 0, n))
		whole = 0;
	for (p = buf; *p; ) {
		char *e = strchr(p, '\n');
		size_t with_end = e ? (size_t)(e - p) + 1 : strlen(p);
		size_t len = with_end;

		if (reserve_line()) {
			/* more lines than there is room for: the file
			 * is not loaded whole and writing would lose
			 * the rest, so it must not be written */
			whole = 0;
			break;
		}
		/* the line text without its ending, for the fields */
		if (len && p[len - 1] == '\n')
			len--;
		if (len && p[len - 1] == '\r')
			len--;	/* a line ending of an editor on a PC */
		{
			char save = p[len];

			p[len] = 0;
			parse_line(&lines[nlines], p);
			p[len] = save;
		}
		/* the raw keeps every byte of the line, its ending
		 * included, so a line this build does not change goes
		 * back byte for byte (CRLF and blank lines too) */
		lines[nlines].raw = malloc(with_end + 1);
		if (!lines[nlines].raw) {
			whole = 0;
			break;
		}
		memcpy(lines[nlines].raw, p, with_end);
		lines[nlines].raw[with_end] = 0;
		nlines++;
		if (!e)
			break;
		p = e + 1;
	}
	free(buf);
	loaded = whole;
}

const char *settings_get(const char *sys, const char *entry,
			 const char *key)
{
	const struct set_line *hit = NULL;
	int i;

	for (i = 0; i < nlines; i++) {
		const struct set_line *sl = &lines[i];

		if (sl->dead || !sl->known || !sl->fits ||
		    strcmp(sl->key, key) || strcmp(sl->sys, sys))
			continue;
		if (!strcmp(sl->entry, entry))
			hit = sl;	/* the game's own line: the last wins */
		else if (!strcmp(sl->entry, "*") && !hit)
			hit = sl;	/* the system default */
	}
	return hit ? hit->val : NULL;
}

const char *settings_get_own(const char *sys, const char *entry,
			     const char *key)
{
	const struct set_line *hit = NULL;
	int i;

	/* settings_get() falls back to the system default's "*": the
	 * options panel must tell a game's own line from it */
	for (i = 0; i < nlines; i++) {
		const struct set_line *sl = &lines[i];

		if (sl->dead || !sl->known || !sl->fits ||
		    strcmp(sl->key, key) || strcmp(sl->sys, sys) ||
		    strcmp(sl->entry, entry))
			continue;
		hit = sl;	/* the last matching line wins */
	}
	return hit ? hit->val : NULL;
}

/* the last live line with the system, entry and key (known or not: a
 * line whose value did not fit is still the line to replace, so the
 * match looks at the sys, entry and key only - mfit - and not at the
 * value) */
static struct set_line *find_line(const char *sys, const char *entry,
				  const char *key)
{
	struct set_line *hit = NULL;
	int i;

	for (i = 0; i < nlines; i++) {
		struct set_line *sl = &lines[i];

		if (sl->dead || !sl->mfit || strcmp(sl->sys, sys) ||
		    strcmp(sl->entry, entry) || strcmp(sl->key, key))
			continue;
		hit = sl;
	}
	return hit;
}

/* drop the dead lines: they are gone from the file, so they are gone
 * from memory too and the room they took is free for new lines. The
 * order of the live lines does not change, so what the reads see does
 * not change */
static void compact(void)
{
	int i, j;

	for (i = j = 0; i < nlines; i++) {
		if (lines[i].dead) {
			free(lines[i].raw);
			lines[i].raw = NULL;
		} else if (i != j) {
			lines[j] = lines[i];
			j++;
		} else {
			j++;
		}
	}
	nlines = j;
}

static int write_file(void);

/* a change is written now, or once when the hold ends */
static int commit(void)
{
	if (holding) {
		held = 1;
		return 0;
	}
	return write_file();
}

/* write every live line to the file: temp file, fsync, rename, sync;
 * the old file stays until the rename, and a failed write leaves it
 * alone. Each raw already carries its line ending, so it goes as it
 * is; a line that has none and is not the last one would run into the
 * next, so it gets its ending here (the last one keeps what it has) */
static int write_file(void)
{
	char path[600], tmp[620];
	const char *b;
	size_t total = 0;
	char *buf, *p;
	FILE *f;
	int i, ok, err, last = -1;

	for (i = 0; i < nlines; i++)
		if (!lines[i].dead)
			last = i;
	for (i = 0; i < nlines; i++)
		if (!lines[i].dead) {
			size_t l = strlen(lines[i].raw);

			total += l;
			if (i != last && (l == 0 ||
					  lines[i].raw[l - 1] != '\n'))
				total += 1;
		}
	buf = malloc(total ? total : 1);
	if (!buf)
		return -1;
	p = buf;
	for (i = 0; i < nlines; i++)
		if (!lines[i].dead) {
			size_t l = strlen(lines[i].raw);

			memcpy(p, lines[i].raw, l);
			p += l;
			if (i != last && (l == 0 ||
					  lines[i].raw[l - 1] != '\n'))
				*p++ = '\n';
		}
	path_of(path, sizeof(path), CFG_FILE);
	b = strrchr(path, '/');
	/* the temp file starts with a dot so a half-written one never
	 * shows in a listing */
	snprintf(tmp, sizeof(tmp), "%.*s/.%s.tmp",
		 (int)(b - path), path, b + 1);
	f = fopen(tmp, "we");
	if (!f) {
		free(buf);
		return -1;
	}
	ok = fwrite(buf, 1, total, f) == total && !fflush(f) &&
	     !fsync(fileno(f));
	if (fclose(f))
		ok = 0;
	free(buf);
	if (!ok) {
		unlink(tmp);
		return -1;
	}
	err = rename(tmp, path);
	if (err) {
		unlink(tmp);
		return -1;
	}
	compact();	/* the dead lines are out of the file: out of
			   memory too, and the room they took is free
			   for new lines */
	sync();	/* the swap must land on the card without a clean
		   shutdown */
	return 0;
}

int settings_set(const char *sys, const char *entry, const char *key,
		 const char *value)
{
	struct set_line *sl = find_line(sys, entry, key);
	char text[SYS_MAX + ENTRY_MAX + KEY_MAX + VAL_MAX + 4];
	char old_val[VAL_MAX];
	const char *old_raw;
	int old_known, rc;

	if (!loaded)
		return -1;	/* the file could not be read whole:
				   writing would throw it away */
	if (!value) {
		if (!sl)
			return 0;	/* nothing to remove */
		sl->dead = 1;
		rc = commit();
		if (rc)
			sl->dead = 0;
		return rc;
	}
	snprintf(text, sizeof(text), "%s\t%s\t%s\t%s", sys, entry, key,
		 value);
	if (sl) {
		size_t tl = strlen(text), ol = strlen(sl->raw);
		char *new_raw;

		old_raw = sl->raw;
		old_known = sl->known;
		snprintf(old_val, sizeof(old_val), "%s", sl->val);
		/* the new line takes the ending the old one had, so
		 * a file a PC editor left with CRLF keeps it. The
		 * new line is built whole before the old one is
		 * touched, so a failed allocation leaves the old
		 * line as it is. */
		new_raw = malloc(tl + 3);
		if (!new_raw)
			return -1;
		memcpy(new_raw, text, tl);
		if (ol >= 2 && sl->raw[ol - 2] == '\r' &&
		    sl->raw[ol - 1] == '\n') {
			new_raw[tl] = '\r';
			new_raw[tl + 1] = '\n';
			new_raw[tl + 2] = 0;
		} else if (ol >= 1 && sl->raw[ol - 1] == '\n') {
			new_raw[tl] = '\n';
			new_raw[tl + 1] = 0;
		} else {
			new_raw[tl] = 0;	/* no ending: write_file
					   adds one where needed */
		}
		sl->raw = new_raw;
		snprintf(sl->val, sizeof(sl->val), "%s", value);
		sl->known = 1;
		rc = commit();
		if (rc) {	/* the card refused: back to the old
				   line; old_raw stays alive until
				   here so the rollback is sound */
			free(sl->raw);
			sl->raw = (char *)old_raw;
			sl->known = old_known;
			snprintf(sl->val, sizeof(sl->val), "%s",
				 old_val);
			return rc;
		}
		free((char *)old_raw);
		return 0;
	}
	if (reserve_line())
		return -1;
	sl = &lines[nlines];
	/* parse_line() empties the slot first (it starts from raw =
	 * NULL), so the copy of the line comes after it */
	parse_line(sl, text);	/* the fields of the line we just made */
	sl->raw = strdup(text);
	if (!sl->raw)
		return -1;	/* the slot stays past nlines: unused */
	nlines++;
	rc = commit();
	if (rc) {
		free(sl->raw);
		sl->raw = NULL;
		nlines--;
	}
	return rc;
}

int settings_reset_all(void)
{
	int i, n = 0;

	if (!loaded)
		return -1;
	for (i = 0; i < nlines; i++)
		if (!lines[i].dead && lines[i].known) {
			lines[i].dead = 1;
			lines[i].markgen = -1;
			n++;
		}
	if (!n)
		return 0;
	if (write_file()) {
		/* the card refused: only what this call marked comes back */
		for (i = 0; i < nlines; i++)
			if (lines[i].markgen == -1) {
				lines[i].dead = 0;
				lines[i].markgen = 0;
			}
		return -1;
	}
	return 0;
}

int settings_drop_entry(const char *sys, const char *entry)
{
	int i, n = 0, gen;

	if (!loaded)
		return -1;	/* the file could not be read whole:
				   the lines of this game could not be
				   found, let alone removed */
	gen = ++drop_gen;
	for (i = 0; i < nlines; i++)
		if (!lines[i].dead && lines[i].mfit &&
		    !strcmp(lines[i].sys, sys) &&
		    !strcmp(lines[i].entry, entry)) {
			lines[i].dead = 1;
			lines[i].markgen = gen;
			n++;
		}
	if (!n)
		return 0;
	if (write_file()) {
		/* the card refused: only the lines this call marked
		 * come back; a line an earlier call marked and left
		 * dead must not be revived here */
		for (i = 0; i < nlines; i++)
			if (lines[i].markgen == gen)
				lines[i].dead = 0;
		return -1;
	}
	return 0;
}

int settings_drop_key(const char *key)
{
	int i, n = 0;

	if (!loaded)
		return -1;
	for (i = 0; i < nlines; i++)
		if (!lines[i].dead && lines[i].known &&
		    !strcmp(lines[i].key, key)) {
			lines[i].dead = 1;
			lines[i].markgen = -2;
			n++;
		}
	if (!n)
		return 0;
	if (write_file()) {
		/* the card refused: only what this call marked comes back */
		for (i = 0; i < nlines; i++)
			if (lines[i].markgen == -2) {
				lines[i].dead = 0;
				lines[i].markgen = 0;
			}
		return -1;
	}
	return 0;
}

void settings_hold(void)
{
	holding = 1;
	held = 0;
}

int settings_release(void)
{
	int rc;

	holding = 0;
	if (!held)
		return 0;
	held = 0;
	rc = write_file();
	/* the card refused: what is in memory is not what the file says
	 * any more; the file is the truth */
	if (rc)
		settings_init();
	return rc;
}