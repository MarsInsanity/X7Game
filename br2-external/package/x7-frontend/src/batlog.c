// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * batlog - the battery's files from x7-hwmon, see batlog.h.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "batlog.h"
#include "games.h"

#define STATE_FILE	"/run/x7-battery.state"
#define LOG_FILE	"/run/x7-battery.log"
#define APPS_FILE	"/run/x7-battery.apps"

/* a file's stamp: read again only when it changed */
struct stamp {
	struct timespec t;
	off_t size;
	int have;
};

/* 1 when the file is not the one last read (or is gone, or came back);
 * *sb its stat */
static int changed(const char *file, struct stamp *s, struct stat *sb,
		   int *exists)
{
	char path[600];

	path_of(path, sizeof(path), file);
	*exists = !stat(path, sb);
	if (!*exists) {
		int was = s->have;

		s->have = 0;
		return was;
	}
	if (s->have && s->size == sb->st_size &&
	    s->t.tv_sec == sb->st_mtim.tv_sec &&
	    s->t.tv_nsec == sb->st_mtim.tv_nsec)
		return 0;
	s->have = 1;
	s->size = sb->st_size;
	s->t = sb->st_mtim;
	return 1;
}

static FILE *open_file(const char *file)
{
	char path[600];

	path_of(path, sizeof(path), file);
	return fopen(path, "re");
}

/* ------------------------------------------------------------ the state */

static struct batstate st_cache = { -1, 0, 0, -1, -1, "", 0, -1 };
static struct stamp st_stamp;

int batlog_state(struct batstate *s)
{
	static int first = 1;
	struct batstate n = { -1, 0, 0, -1, -1, "", 0, -1 };
	char line[96];
	struct stat sb;
	int exists, ch;
	FILE *f;

	ch = changed(STATE_FILE, &st_stamp, &sb, &exists);
	if (ch && exists && (f = open_file(STATE_FILE))) {
		while (fgets(line, sizeof(line), f)) {
			char *v = strchr(line, '=');

			if (!v)
				continue;
			*v++ = 0;
			v[strcspn(v, "\r\n")] = 0;
			/* i18n: no */
			if (!strcmp(line, "percent"))
				n.pct = atoi(v);
			else if (!strcmp(line, "charging"))
				n.charging = atoi(v) != 0;
			else if (!strcmp(line, "charger"))
				n.charger = atoi(v) != 0;
			else if (!strcmp(line, "minutes_left"))
				n.min_left = atoi(v);
			else if (!strcmp(line, "minutes_to_full"))
				n.min_full = atoi(v);
			else if (!strcmp(line, "cycles"))
				snprintf(n.cycles, sizeof(n.cycles), "%.11s",
					 v);
			else if (!strcmp(line, "full_at"))
				n.full_at = atoll(v);
			else if (!strcmp(line, "warn_seq"))
				n.warn_seq = atol(v);
		}
		fclose(f);
		if (n.pct < 0 || n.pct > 100)
			n.pct = -1;
		st_cache = n;
	} else if (ch && !exists) {
		st_cache = n;
	}
	*s = st_cache;
	if (first) {
		first = 0;
		return 1;
	}
	return ch;
}

static long warn_seen = -2;	/* -2: learn, do not tell */

int batlog_warned(int *pct)
{
	struct batstate s;

	batlog_state(&s);
	if (warn_seen == -2 || s.warn_seq < 0 || s.warn_seq <= warn_seen) {
		/* the start, after a game, no counter, or the same (or a
		 * restarted x7-hwmon counting from 0 again): nothing to say */
		warn_seen = s.warn_seq < 0 ? -2 : s.warn_seq;
		return 0;
	}
	warn_seen = s.warn_seq;
	*pct = s.pct;
	return 1;
}

void batlog_resync(void)
{
	warn_seen = -2;
}

/* ------------------------------------------------------------ the files */

/* a whole line however long (a seg line holds up to 288 samples); NULL at
 * the end. The buffer grows and is kept. */
static char *get_line(FILE *f)
{
	static char *buf;
	static size_t cap;

	if (getline(&buf, &cap, f) < 0)
		return NULL;
	buf[strcspn(buf, "\r\n")] = 0;
	return buf;
}

/* "key=<number>": 1 and *v when line is that key */
static int key_ll(const char *line, const char *key, long long *v)
{
	size_t n = strlen(key);
	char *end;

	if (strncmp(line, key, n) || line[n] != '=')
		return 0;
	*v = strtoll(line + n + 1, &end, 10);
	return end != line + n + 1;
}

/* -------------------------------------------------------------- the log */

static struct batpoint lg[BATLOG_MAX];
static int nlg;
static struct stamp lg_stamp;

/* one sample ("87bo"); 1 when it is one */
static int sample(const char *s, struct batpoint *p)
{
	char *end;
	long pct = strtol(s, &end, 10);

	if (end == s || pct < 0 || pct > 100 || !end[0] || !end[1] || end[2])
		return 0;
	switch (end[0]) {
	case 'b': p->power = BP_BATTERY; break;
	case 'c': p->power = BP_CHARGING; break;
	case 'f': p->power = BP_FULL; break;
	default: return 0;
	}
	switch (end[1]) {
	case 'o': p->screen = BP_ON; break;
	case 'd': p->screen = BP_DIMMED; break;
	case 's': p->screen = BP_STANDBY; break;
	default: return 0;
	}
	p->pct = (short)pct;
	return 1;
}

/* the seg lines are kept as their ON times and samples until "end" (which
 * may come after them) is known */
struct rawseg {
	long long on;
	int first, n;		/* in lg[], ages not set yet */
};

static int read_log(void)
{
	static struct rawseg rs[64];
	long long interval = 300, span = BATLOG_SPAN, end = -1, v;
	struct stat sb;
	int exists, nseg = 0, n = 0, i, j, k;
	char *line, *tok, *save;
	FILE *f;

	if (!changed(LOG_FILE, &lg_stamp, &sb, &exists))
		return 0;
	nlg = 0;
	if (!exists || !(f = open_file(LOG_FILE)))
		return 1;
	while ((line = get_line(f))) {
		/* i18n: no */
		if (key_ll(line, "interval", &v)) {
			if (v > 0)
				interval = v;
		} else if (key_ll(line, "span", &v)) {
			if (v > 0)
				span = v;
		} else if (key_ll(line, "end", &v)) {
			end = v;
		} else if (!strncmp(line, "seg=", 4) && nseg < 64) {
			struct rawseg *s = &rs[nseg];

			tok = strtok_r(line + 4, " \t", &save);
			if (!tok)
				continue;
			s->on = strtoll(tok, NULL, 10);
			s->first = n;
			s->n = 0;
			/* the wall clock: not used (the axis is ON time) */
			if (!strtok_r(NULL, " \t", &save))
				continue;
			while (n < BATLOG_MAX &&
			       (tok = strtok_r(NULL, " \t", &save)))
				if (sample(tok, &lg[n])) {
					lg[n].seg = nseg;
					n++;
					s->n++;
				}
			nseg++;
		}
	}
	fclose(f);
	if (end < 0)
		return 1;	/* no end: nothing can be placed */
	if (span > BATLOG_SPAN)
		span = BATLOG_SPAN;
	/* the ages; what is older than the span, or after the end, goes */
	for (i = k = 0; i < nseg; i++)
		for (j = 0; j < rs[i].n; j++) {
			long long age = end - (rs[i].on + j * interval);

			if (age < 0 || age > span)
				continue;
			lg[k] = lg[rs[i].first + j];
			lg[k++].age = (int)age;
		}
	nlg = k;
	return 1;
}

int batlog_points(struct batpoint *p, int max)
{
	int n = nlg < max ? nlg : max;

	memcpy(p, lg, (size_t)n * sizeof(*p));
	return n;
}

/* ------------------------------------------------------------- the apps */

static struct batapp ap[BATAPP_MAX];
static int nap;
static struct stamp ap_stamp;

static int apps_line(const char *line, struct batapp *a)
{
	char kind[16], name[32];
	long act, drop, ago;
	int share;

	if (sscanf(line, "%15s %31s %ld %ld %d %ld", kind, name, &act, &drop,
		   &share, &ago) != 6)
		return 0;
	memset(a, 0, sizeof(*a));
	/* i18n: no */
	if (!strcmp(kind, "menu"))
		a->kind = BA_MENU;
	else if (!strcmp(kind, "emu"))
		a->kind = BA_EMU;
	else if (!strcmp(kind, "app"))
		a->kind = BA_APP;
	else if (!strcmp(kind, "standby"))
		a->kind = BA_STANDBY;
	else
		return 0;
	snprintf(a->name, sizeof(a->name), "%s", name);
	a->active_s = act < 0 ? 0 : act > 0x7FFFFFFF ? 0x7FFFFFFF : (int)act;
	a->drop_m = drop < 0 ? 0 : drop > 0x7FFFFFFF ? 0x7FFFFFFF : (int)drop;
	a->share10 = share < 0 ? 0 : share > 1000 ? 1000 : share;
	a->ago_s = ago < 0 ? -1 : ago > 0x7FFFFFFF ? 0x7FFFFFFF : (int)ago;
	return 1;
}

static int by_share(const void *a, const void *b)
{
	const struct batapp *x = a, *y = b;

	if (x->share10 != y->share10)
		return y->share10 - x->share10;
	return strcmp(x->name, y->name);
}

static int read_apps(void)
{
	struct stat sb;
	int exists;
	char *line;
	FILE *f;

	if (!changed(APPS_FILE, &ap_stamp, &sb, &exists))
		return 0;
	nap = 0;
	if (!exists || !(f = open_file(APPS_FILE)))
		return 1;
	while (nap < BATAPP_MAX && (line = get_line(f)))
		if (!strchr(line, '=') && apps_line(line, &ap[nap]))
			nap++;
	fclose(f);
	/* written biggest first; sorted again all the same */
	qsort(ap, (size_t)nap, sizeof(*ap), by_share);
	return 1;
}

int batlog_apps(struct batapp *a, int max)
{
	int n = nap < max ? nap : max;

	memcpy(a, ap, (size_t)n * sizeof(*a));
	return n;
}

int batlog_refresh(void)
{
	int ch = read_log();

	return read_apps() | ch;
}
