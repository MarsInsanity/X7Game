// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * i18n - the translations, see i18n.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "bootfile.h"
#include "cjkfont.h"
#include "frame.h"
#include "i18n.h"
#include "sysconf.h"
#include "toast.h"

/* how a language picks a plural form */
enum {
	PL_NONE,	/* one form (Chinese, Japanese) */
	PL_ONE,		/* 1, everything else */
	PL_ZERO_ONE,	/* 0 and 1, everything else (French, Brazilian) */
	PL_SLAVIC,	/* 1, 21, ...; 2-4, 22-24, ...; everything else */
};

struct i18n_entry {
	const char *key;
	const char *val[3];	/* the string, or a plural's forms */
};

struct i18n_lang {
	const char *id, *name;
	int rule;
	const struct i18n_entry *e;
	int n;
};

#include "i18n_data.h"

#define NLANG	((int)(sizeof(i18n_langs) / sizeof(i18n_langs[0])))

static int cur;			/* the index; 0 is English */
static int mirror = -1;		/* what the boot partition's copy says */

static const struct i18n_entry *find(const struct i18n_lang *l,
				     const char *key)
{
	int lo = 0, hi = l->n - 1;

	while (lo <= hi) {
		int mid = (lo + hi) / 2;
		int c = strcmp(key, l->e[mid].key);

		if (!c)
			return &l->e[mid];
		if (c < 0)
			hi = mid - 1;
		else
			lo = mid + 1;
	}
	return NULL;
}

const char *i18n_tr(const char *key)
{
	const struct i18n_entry *e;

	if (!key || !cur)
		return key;
	e = find(&i18n_langs[cur], key);
	return e ? e->val[0] : key;
}

/* the form of rule for n: 0, 1 or 2 */
static int form_of(int rule, long n)
{
	long a = n < 0 ? -n : n;

	switch (rule) {
	case PL_ONE:
		return a == 1 ? 0 : 1;
	case PL_ZERO_ONE:
		return a <= 1 ? 0 : 1;
	case PL_SLAVIC:
		if (a % 10 == 1 && a % 100 != 11)
			return 0;
		if (a % 10 >= 2 && a % 10 <= 4 &&
		    (a % 100 < 12 || a % 100 > 14))
			return 1;
		return 2;
	}
	return 0;
}

static const char *pick(const struct i18n_entry *e, int f)
{
	/* a language with fewer forms than its rule names: the last one
	 * it has */
	while (f > 0 && !e->val[f])
		f--;
	return e->val[f];
}

const char *i18n_ntr(const char *key, long n)
{
	const struct i18n_lang *l = &i18n_langs[cur];
	const struct i18n_entry *e = find(l, key);

	if (!e) {
		/* no translation: the English forms */
		l = &i18n_langs[0];
		e = find(l, key);
		if (!e)
			return key;
	}
	return pick(e, form_of(l->rule, n));
}

int i18n_count(void)
{
	return NLANG;
}

int i18n_current(void)
{
	return cur;
}

const char *i18n_id(int i)
{
	return i >= 0 && i < NLANG ? i18n_langs[i].id : "en";
}

const char *i18n_name(int i)
{
	return i >= 0 && i < NLANG ? i18n_langs[i].name : "";
}

int i18n_find(const char *id)
{
	int i;

	for (i = 0; i < NLANG; i++)
		if (!strcmp(id, i18n_langs[i].id))
			return i;
	return -1;
}

static void use(int i)
{
	cur = i;
	/* Japanese takes the Japanese glyph shapes */
	cjk_prefer_jp(!strcmp(i18n_langs[i].id, "ja"));
}

static void mirror_sync(void)
{
	char line[16];

	if (cur == mirror)
		return;
	snprintf(line, sizeof(line), "%s\n", i18n_langs[cur].id);
	if (!bootfile_write(LANG_MIRROR, line))
		mirror = cur;
}

void i18n_boot(void)
{
	char buf[16];
	int n = bootfile_read(LANG_MIRROR, buf, sizeof(buf)), i;

	/* anything but one of the ids (missing, empty, garbage) is
	 * English */
	while (n > 0 && strchr(" \t\r\n", buf[n - 1]))
		buf[--n] = 0;
	i = n > 0 ? i18n_find(buf) : -1;
	mirror = i < 0 ? 0 : i;
	use(mirror);
}

void i18n_set(int i)
{
	if (i < 0 || i >= NLANG)
		i = 0;
	if (i != cur) {
		use(i);
		/* every text on every page changes; a toast up says its
		 * words in the old language: it goes */
		toast_drop();
		force_next_full = 1;
		ui_seq++;
	}
	/* checked even when the language stays: a write that failed
	 * earlier is tried again */
	mirror_sync();
}

void i18n_init(void)
{
	int i;

	/* settings that could not be read say nothing: the language
	 * stays the one the copy gave */
	if (!sysconf_loaded())
		return;
	i = i18n_find(sysconf_get(SC_LANGUAGE, "en"));
	i18n_set(i < 0 ? 0 : i);
}
