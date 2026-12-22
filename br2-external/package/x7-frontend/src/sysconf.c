// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * sysconf - the system's own settings in /share/system/x7-settings.cfg,
 * "key=value" per line.
 *
 * Like settings.c the file belongs to the user as much as to the
 * frontend: a line this build does not change goes back byte for byte
 * (comments, blank lines, CRLF endings, keys of a newer build), and a file
 * that could not be read whole is never written, since writing would
 * throw the rest of it away.
 *
 * With X7DATA away (not even the folder is there) nothing is written
 * either. A change made meanwhile is kept, and put over the real file by
 * the next read that finds it: its other keys stay.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>		/* strcasecmp(): yes/no values */
#include <sys/stat.h>
#include <unistd.h>

#include "cfgwrite.h"
#include "pathof.h"
#include "sysconf.h"

#define CFG_FILE	"/share/system/x7-settings.cfg"
#define CFG_MAX		(1 << 20)	/* a settings file is a few lines;
					   above this it is not one */
#define LINES_MAX	4096		/* more lines are not kept in memory */
#define KEY_LEN		48		/* a key, with its NUL */

struct sc_line {
	char *raw;		/* the line as the file has it, ending included */
	char key[KEY_LEN];	/* "" when the line is not key=value */
	char *val;		/* the value, trimmed; NULL without a key */
	int dead;		/* marked for removal on the next write: the
				   number of the call that marked it */
};

static struct sc_line *lines;
static int nlines, lines_cap;
static int loaded;	/* the file was read to the end, or there is none */
static int away;	/* X7DATA is not there */
#define QUEUE_MAX	32	/* more keys than the frontend has */
static struct {
	char key[KEY_LEN];
	char *val;	/* NULL: the key is removed */
} queued[QUEUE_MAX];
static int nqueued;
static int dead_mark;	/* the last number a removal marked lines with */

/* the writes a burst of changes makes: the first at once, the rest once
 * they stop (see sysconf.h). The clock is the main loop's, given to
 * sysconf_tick(): without a tick nothing could write a waiting change,
 * so nothing waits (every change is written at once) */
static int pending;		/* memory holds what the file does not */
static int ticking;		/* sysconf_tick() has been called */
static long long tick_now;	/* the time it gave last */
static long long changed_at;	/* tick_now at the last change */
static int changed_once;	/* changed_at is set */
static int write_file(void);
static int key_ok(const char *k)
{
	size_t i, n = strlen(k);

	if (!n || n >= KEY_LEN)
		return 0;
	for (i = 0; i < n; i++) {
		char c = k[i];

		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		      (c >= '0' && c <= '9') || c == '_' || c == '.' ||
		      c == '-'))
			return 0;
	}
	return 1;
}

static void free_lines(void)
{
	int i;

	for (i = 0; i < nlines; i++) {
		free(lines[i].raw);
		free(lines[i].val);
	}
	nlines = 0;
}

/* room for one more line; the lines may move, so no pointer into them
 * survives this */
static int reserve_line(void)
{
	struct sc_line *nl;
	int ncap;

	if (nlines < lines_cap)
		return 0;
	if (nlines >= LINES_MAX)
		return -1;
	ncap = lines_cap ? lines_cap * 2 : 16;
	if (ncap > LINES_MAX)
		ncap = LINES_MAX;
	nl = realloc(lines, (size_t)ncap * sizeof(*nl));
	if (!nl)
		return -1;
	lines = nl;
	lines_cap = ncap;
	return 0;
}

/* split a line's text (no ending) into key and value; the key stays ""
 * for a comment or anything that is not key=value */
static void parse_line(struct sc_line *sl, const char *text)
{
	const char *eq, *p, *e;
	size_t kl;
	char *v;

	sl->key[0] = 0;
	sl->val = NULL;
	for (p = text; *p == ' ' || *p == '\t'; p++)
		;
	if (*p == '#' || *p == ';' || !*p)
		return;
	eq = strchr(p, '=');
	if (!eq)
		return;
	for (e = eq; e > p && (e[-1] == ' ' || e[-1] == '\t'); e--)
		;
	kl = (size_t)(e - p);
	if (!kl || kl >= KEY_LEN)
		return;
	memcpy(sl->key, p, kl);
	sl->key[kl] = 0;
	if (!key_ok(sl->key)) {
		sl->key[0] = 0;
		return;
	}
	for (p = eq + 1; *p == ' ' || *p == '\t'; p++)
		;
	for (e = p + strlen(p); e > p && (e[-1] == ' ' || e[-1] == '\t');
	     e--)
		;
	v = malloc((size_t)(e - p) + 1);
	if (!v) {
		sl->key[0] = 0;
		return;
	}
	memcpy(v, p, (size_t)(e - p));
	v[e - p] = 0;
	sl->val = v;
}

/* one line of the file, ending included, appended and parsed */
static int add_line(const char *raw, size_t with_end)
{
	size_t len = with_end;
	char *text;
	struct sc_line *sl;

	if (reserve_line())
		return -1;
	sl = &lines[nlines];
	sl->raw = malloc(with_end + 1);
	if (!sl->raw)
		return -1;
	memcpy(sl->raw, raw, with_end);
	sl->raw[with_end] = 0;
	sl->dead = 0;
	if (len && raw[len - 1] == '\n')
		len--;
	if (len && raw[len - 1] == '\r')
		len--;	/* an editor on a PC */
	text = malloc(len + 1);
	if (!text) {
		free(sl->raw);
		return -1;
	}
	memcpy(text, raw, len);
	text[len] = 0;
	parse_line(sl, text);
	free(text);
	nlines++;
	return 0;
}

/* keep a change for the real file, the key's latest one only */
static int queue_change(const char *key, const char *value)
{
	char *val = value ? strdup(value) : NULL;
	int i;

	for (i = 0; i < nqueued && strcmp(queued[i].key, key); i++)
		;
	if ((value && !val) || i == QUEUE_MAX) {
		free(val);
		return -1;
	}
	if (i == nqueued)
		snprintf(queued[nqueued++].key, KEY_LEN, "%s", key);
	else
		free(queued[i].val);
	queued[i].val = val;
	return 0;
}

/* the kept changes made again over what was just read (with X7DATA still
 * away: in memory, and kept once more) */
static void replay(void)
{
	int i, n = nqueued;

	nqueued = 0;	/* sysconf_set() refills only slots already read */
	for (i = 0; i < n; i++) {
		char key[KEY_LEN], *val = queued[i].val;

		memcpy(key, queued[i].key, KEY_LEN);
		queued[i].val = NULL;
		sysconf_set(key, val);
		free(val);
	}
	sysconf_flush();
}

static void read_file(void);

void sysconf_init(void)
{
	sysconf_flush();	/* a change still waiting is not lost */
	free_lines();
	loaded = 0;
	away = 0;
	pending = 0;
	if (getenv("X7FE_SAFE"))
		return;		/* a safe start: the defaults, no writes */
	read_file();
	if (loaded || away)
		replay();
}

static void read_file(void)
{
	char path[600];
	FILE *f;
	char *buf, *p;
	struct stat st;
	size_t n;
	int whole = 1;

	path_of(path, sizeof(path), CFG_FILE);
	f = fopen(path, "re");
	if (!f) {
		/* no file at all is an empty store, safe to write; any other
		 * failure means the file is there but could not be read */
		if (errno == ENOENT) {
			loaded = cfgwrite_folder(path);
			away = !loaded;
		}
		return;
	}
	if (fstat(fileno(f), &st) || !S_ISREG(st.st_mode) ||
	    st.st_size < 0 || (unsigned long long)st.st_size > CFG_MAX) {
		fclose(f);
		return;
	}
	buf = malloc((size_t)st.st_size + 1);
	if (!buf) {
		fclose(f);
		return;
	}
	n = fread(buf, 1, (size_t)st.st_size, f);
	fclose(f);
	if (n != (size_t)st.st_size) {
		free(buf);	/* a short read: the file is not whole */
		return;
	}
	buf[n] = 0;
	/* everything after a NUL byte would be lost on the next write */
	if (memchr(buf, 0, n))
		whole = 0;
	for (p = buf; whole && *p; ) {
		char *e = strchr(p, '\n');
		size_t with_end = e ? (size_t)(e - p) + 1 : strlen(p);

		if (add_line(p, with_end)) {
			whole = 0;	/* too many lines, or no memory */
			break;
		}
		if (!e)
			break;
		p = e + 1;
	}
	free(buf);
	loaded = whole;
}

int sysconf_loaded(void)
{
	return loaded;
}

/* the last live line with the key */
static struct sc_line *find_line(const char *key)
{
	struct sc_line *hit = NULL;
	int i;

	for (i = 0; i < nlines; i++)
		if (!lines[i].dead && lines[i].val &&
		    !strcmp(lines[i].key, key))
			hit = &lines[i];
	return hit;
}

const char *sysconf_get(const char *key, const char *def)
{
	const struct sc_line *sl = find_line(key);

	return sl ? sl->val : def;
}

int sysconf_get_int(const char *key, int def)
{
	const char *v = sysconf_get(key, NULL);
	char *end;
	long x;

	if (!v || !*v)
		return def;
	errno = 0;
	x = strtol(v, &end, 10);
	if (errno || *end || x < -2147483647L || x > 2147483647L)
		return def;
	return (int)x;
}

int sysconf_get_bool(const char *key, int def)
{
	const char *v = sysconf_get(key, NULL);

	if (!v)
		return def;
	if (!strcmp(v, "1") || !strcasecmp(v, "true") ||
	    !strcasecmp(v, "yes") || !strcasecmp(v, "on"))
		return 1;
	if (!strcmp(v, "0") || !strcasecmp(v, "false") ||
	    !strcasecmp(v, "no") || !strcasecmp(v, "off"))
		return 0;
	return def;
}

/* drop the dead lines: they are gone from the file, so from memory too */
static void compact(void)
{
	int i, j;

	for (i = j = 0; i < nlines; i++) {
		if (lines[i].dead) {
			free(lines[i].raw);
			free(lines[i].val);
		} else {
			lines[j++] = lines[i];
		}
	}
	nlines = j;
}

/* Write every live line with the shared writer (cfgwrite.c: a hidden
 * temp file next to the real one, fsync, rename, sync; the old file
 * stays until the rename). The dead lines are out of the file, and only
 * then out of memory. A failed write returns -1 with the file, and the
 * memory, as they were. */
static int write_file(void)
{
	const char **live = NULL;
	char path[600];
	int i, n = 0, rc;

	if (nlines) {
		live = malloc((size_t)nlines * sizeof(*live));
		if (!live)
			return -1;
	}
	for (i = 0; i < nlines; i++)
		if (!lines[i].dead)
			live[n++] = lines[i].raw;
	path_of(path, sizeof(path), CFG_FILE);
	rc = cfgwrite_file(path, live, n);
	free(live);
	if (rc)
		return -1;
	compact();
	pending = 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: sysconf written\n");
#endif
	return 0;
}

/* a change made in memory: written now, or - when it comes close after
 * the one before - once the changes stop. 0 written or waiting, -1 the
 * card said no (the caller puts the old value back) */
static int commit(void)
{
	int soon = ticking && changed_once &&
		   tick_now - changed_at < SC_SETTLE_MS;

	if (away)
		return 0;	/* queue_change() has it */
	changed_at = tick_now;
	changed_once = 1;
	if (soon) {
		pending = 1;
		return 0;
	}
	return write_file();
}

void sysconf_tick(long long now)
{
	ticking = 1;
	tick_now = now;
	if (pending && now - changed_at >= SC_SETTLE_MS)
		sysconf_flush();
}

int sysconf_flush(void)
{
	int i;

	if (!pending)
		return 0;
	if (write_file()) {
		/* the first change of the burst was written, so the card
		 * took it then: this one is given up (memory keeps it, the
		 * next change writes the file whole again) */
		fprintf(stderr, "x7-frontend: %s could not be written\n",
			CFG_FILE);
		pending = 0;
		for (i = 0; i < nlines; i++)
			if (lines[i].dead)
				break;
		if (i < nlines)
			compact();	/* the removed lines stay removed */
		return -1;
	}
	return 0;
}

/* the new text of a line for key=value, with the ending the old line had
 * (a file a PC editor left with CRLF keeps it) */
static char *make_raw(const char *key, const char *value, const char *old)
{
	size_t kl = strlen(key), vl = strlen(value), ol = old ? strlen(old) : 0;
	char *raw = malloc(kl + vl + 4);
	int crlf = 0;

	if (!raw)
		return NULL;
	if (old) {
		if (ol >= 2 && old[ol - 1] == '\n' && old[ol - 2] == '\r')
			crlf = 1;
	} else {
		/* a new key has no old line to copy the ending from: take
		 * the file's from the last live line that has one, so a
		 * CRLF file does not get one bare-LF line */
		for (int i = nlines - 1; i >= 0; i--) {
			const char *r = lines[i].raw;
			size_t rl;

			if (!r || lines[i].dead)
				continue;
			rl = strlen(r);
			if (rl && r[rl - 1] == '\n') {
				crlf = rl >= 2 && r[rl - 2] == '\r';
				break;
			}
		}
	}
	memcpy(raw, key, kl);
	raw[kl] = '=';
	memcpy(raw + kl + 1, value, vl);
	kl += vl + 1;
	if (!old || (ol >= 1 && old[ol - 1] == '\n')) {
		if (crlf)
			raw[kl++] = '\r';
		raw[kl++] = '\n';
	}
	raw[kl] = 0;
	return raw;
}

int sysconf_set(const char *key, const char *value)
{
	struct sc_line *sl;
	char *raw, *val, *old_raw, *old_val, *tv;
	size_t vl;
	int rc;

	if ((!loaded && !away) || !key_ok(key) ||
	    (value && strpbrk(value, "\r\n")))
		return -1;
	if (away && queue_change(key, value))
		return -1;
	sl = find_line(key);
	if (!value) {
		int i, n = 0, mark = ++dead_mark;

		/* every line with the key goes, not just the one that counts:
		 * an older duplicate would otherwise come back as the value */
		for (i = 0; i < nlines; i++)
			if (!lines[i].dead && lines[i].val &&
			    !strcmp(lines[i].key, key)) {
				lines[i].dead = mark;
				n++;
			}
		if (!n)
			return 0;	/* nothing to remove */
		rc = commit();
		if (rc)		/* the card said no: these are back */
			for (i = 0; i < nlines; i++)
				if (lines[i].dead == mark)
					lines[i].dead = 0;
		return rc;
	}
	/* the blanks round a value are not part of it (reading trims them
	 * too, so they would be lost anyway) */
	while (*value == ' ' || *value == '\t')
		value++;
	vl = strlen(value);
	while (vl && (value[vl - 1] == ' ' || value[vl - 1] == '\t'))
		vl--;
	tv = strndup(value, vl);
	if (!tv)
		return -1;
	value = tv;
	raw = make_raw(key, value, sl ? sl->raw : NULL);
	val = strdup(value);
	free(tv);
	if (!raw || !val) {
		free(raw);
		free(val);
		return -1;
	}
	if (sl) {
		old_raw = sl->raw;
		old_val = sl->val;
		sl->raw = raw;
		sl->val = val;
		rc = commit();
		if (rc) {	/* the card refused: back to the old line */
			sl->raw = old_raw;
			sl->val = old_val;
			free(raw);
			free(val);
			return rc;
		}
		free(old_raw);
		free(old_val);
		return 0;
	}
	if (reserve_line()) {
		free(raw);
		free(val);
		return -1;
	}
	sl = &lines[nlines];
	memset(sl, 0, sizeof(*sl));
	sl->raw = raw;
	sl->val = val;
	snprintf(sl->key, sizeof(sl->key), "%s", key);
	nlines++;
	rc = commit();
	if (rc) {
		nlines--;
		free(raw);
		free(val);
	}
	return rc;
}

int sysconf_clear(void)
{
	int i, n = 0, rc, mark = ++dead_mark;

	if (!loaded)
		return -1;
	for (i = 0; i < nlines; i++)
		if (!lines[i].dead && lines[i].val) {
			lines[i].dead = mark;
			n++;
		}
	if (!n && !pending)
		return 0;
	/* at once, whatever came just before: a reset is no burst */
	rc = write_file();
	if (rc)		/* the card said no: they are all back */
		for (i = 0; i < nlines; i++)
			if (lines[i].dead == mark)
				lines[i].dead = 0;
	return rc;
}

const char *sysconf_device_name(void)
{
	const char *v = sysconf_get(SC_DEVICE_NAME, SC_DEVICE_DEFAULT);

	return v[0] ? v : SC_DEVICE_DEFAULT;
}

int sysconf_set_int(const char *key, int value)
{
	char v[16];

	snprintf(v, sizeof(v), "%d", value);
	return sysconf_set(key, v);
}
