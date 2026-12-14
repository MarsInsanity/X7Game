// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * i18n - the translations, see i18n.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bootfile.h"
#include "cjkfont.h"
#include "gfx.h"
#include "i18n.h"
#include "sysconf.h"

/* how a language picks a plural form */
enum {
	PL_NONE,	/* one form (Chinese, Japanese, Indonesian, Vietnamese,
			   Thai) */
	PL_ONE,		/* 1, everything else */
	PL_ZERO_ONE,	/* 0 and 1, everything else (French, Brazilian) */
	PL_SLAVIC,	/* 1, 21, ...; 2-4, 22-24, ...; everything else
			   (Russian, Montenegrin, Ukrainian) */
	PL_ARABIC,	/* 0; 1; 2; 3-10, 103-110 ...; 11-99, 111-199 ...;
			   everything else (CLDR's six) */
};

/* the most forms a plural has (Arabic's six) */
#define I18N_FORMS	6

/* every key with its string (a plural key: its first form) */
struct i18n_entry {
	const char *key;
	const char *val;
};

/* a plural key with its forms; out of line, so that the few plural keys
 * alone carry the six slots (gen.py) */
struct i18n_plural {
	const char *key;
	const char *val[I18N_FORMS];
};

struct i18n_lang {
	const char *id, *name;
	int rule;
	int rtl;		/* written right to left */
	const struct i18n_entry *e;
	int n;
	const struct i18n_plural *p;
	int np;
};

#include "i18n_data.h"

#define NLANG	((int)(sizeof(i18n_langs) / sizeof(i18n_langs[0])))

static int cur;			/* the index; 0 is English */
static int mirror = -1;		/* what the boot partition's copy says */

/* the index of key in n sorted records of size sz whose first member is
 * the key, or -1 */
static int find_in(const void *tab, int n, size_t sz, const char *key)
{
	int lo = 0, hi = n - 1;

	while (lo <= hi) {
		int mid = (lo + hi) / 2;
		const char *k = *(const char *const *)(const void *)
			((const char *)tab + (size_t)mid * sz);
		int c = strcmp(key, k);

		if (!c)
			return mid;
		if (c < 0)
			hi = mid - 1;
		else
			lo = mid + 1;
	}
	return -1;
}

static const struct i18n_entry *find(const struct i18n_lang *l,
				     const char *key)
{
	int i = find_in(l->e, l->n, sizeof(*l->e), key);

	return i < 0 ? NULL : &l->e[i];
}

static const struct i18n_plural *find_pl(const struct i18n_lang *l,
					 const char *key)
{
	int i = find_in(l->p, l->np, sizeof(*l->p), key);

	return i < 0 ? NULL : &l->p[i];
}

const char *i18n_tr(const char *key)
{
	const struct i18n_entry *e;

	if (!key || !cur)
		return key;
	e = find(&i18n_langs[cur], key);
	return e ? e->val : key;
}

/* the form of rule for n: 0 .. 5 (pick() keeps it within the table) */
static int form_of(int rule, long n)
{
	/* unsigned: LONG_MIN has no positive twin */
	unsigned long a = n < 0 ? 0UL - (unsigned long)n : (unsigned long)n;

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
	case PL_ARABIC:
		if (a <= 2)
			return (int)a;		/* zero, one, two */
		if (a % 100 >= 3 && a % 100 <= 10)
			return 3;		/* few */
		if (a % 100 >= 11)
			return 4;		/* many */
		return 5;			/* other: 100, 101, 102 ... */
	}
	return 0;
}

static const char *pick(const struct i18n_plural *e, int f)
{
	/* a language with fewer forms than its rule names: the last one
	 * it has */
	if (f >= I18N_FORMS)
		f = I18N_FORMS - 1;
	if (f < 0)
		f = 0;
	while (f > 0 && !e->val[f])
		f--;
	return e->val[f];
}

const char *i18n_ntr(const char *key, long n)
{
	const struct i18n_lang *l = &i18n_langs[cur];
	const struct i18n_plural *p = find_pl(l, key);
	const struct i18n_entry *e;

	if (p)
		return pick(p, form_of(l->rule, n));
	/* a key that is no plural, translated: its one string */
	if (cur && (e = find(l, key)))
		return e->val;
	/* no translation: the English forms */
	l = &i18n_langs[0];
	p = find_pl(l, key);
	return p ? pick(p, form_of(l->rule, n)) : key;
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

#ifdef X7_HEADLESS
/* The test build's pseudo-RTL (docs/RTL-PLAN.md 4.1, Android's "Force RTL
 * layout direction"): X7FE_FORCE_RTL=1 lays any language out right to
 * left, its strings unchanged, so a mirrored page is the mirror image of
 * the same page in its own language. Never in a console build. */
static int forced_rtl(void)
{
	static int f = -1;

	if (f < 0) {
		const char *e = getenv("X7FE_FORCE_RTL");

		f = e && e[0] == '1';
	}
	return f;
}
#else
#define forced_rtl()	0
#endif

int i18n_rtl(void)
{
	return forced_rtl() || i18n_langs[cur].rtl;
}

static void use(int i)
{
	cur = i;
	/* Japanese takes the Japanese glyph shapes */
	cjk_prefer_jp(!strcmp(i18n_langs[i].id, "ja"));
	/* a line with no strong character reads the UI's way */
	gfx_text_set_rtl(i18n_rtl());
}

/* The frontend drops its toast and repaints every page when the language
 * changes (hooks.c has the real one). x7ui draws every frame whole and
 * has no toast up at that moment, so it has nothing to follow it with. */
void __attribute__((weak)) i18n_follow(void)
{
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
		i18n_follow();
	}
	/* checked even when the language stays: a write that failed
	 * earlier is tried again */
	mirror_sync();
}

void i18n_set_silent(int i)
{
	use(i < 0 || i >= NLANG ? 0 : i);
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
