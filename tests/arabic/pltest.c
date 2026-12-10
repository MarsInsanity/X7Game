// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * pltest - Arabic's six plural forms as i18n.c picks them (built with
 * X7_ARABIC), every count against the CLDR rule, the rest of each
 * language's tables untouched: "n form text" per line for the counts the
 * frontend's own dump does not show (100, 102, 110 ...).
 *
 *   X7FE_ROOT=<a scratch tree> pltest
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "games.h"
#include "i18n.h"

/* the frontend's (games.c): a path under X7FE_ROOT */
void path_of(char *dst, size_t n, const char *path)
{
	const char *root = getenv("X7FE_ROOT");

	snprintf(dst, n, "%s%s", root ? root : "", path);
}

/* CLDR's Arabic rule: zero one two few many other */
static int cldr(long n)
{
	long m = n % 100;

	if (n <= 2)
		return (int)n;
	if (m >= 3 && m <= 10)
		return 3;
	if (m >= 11)
		return 4;
	return 5;
}

int main(void)
{
	static const long ns[] = { 0, 1, 2, 3, 10, 11, 99, 100, 101, 102,
				   103, 110, 111, 199, 200, 1000, 1002,
				   1011 };
	/* "%d games": the six forms of ar.tsv, in CLDR's order */
	static const char *const want[6] = {
		"\xd9\x84\xd8\xa7 \xd8\xa3\xd9\x84\xd8\xb9\xd8\xa7\xd8\xa8",
		"\xd9\x84\xd8\xb9\xd8\xa8\xd8\xa9 \xd9\x88\xd8\xa7\xd8\xad\xd8"
		"\xaf\xd8\xa9",
		"\xd9\x84\xd8\xb9\xd8\xa8\xd8\xaa\xd8\xa7\xd9\x86",
		"%d \xd8\xa3\xd9\x84\xd8\xb9\xd8\xa7\xd8\xa8",
		"%d \xd9\x84\xd8\xb9\xd8\xa8\xd8\xa9",
		"%d \xd9\x84\xd8\xb9\xd8\xa8\xd8\xa9",
	};
	int ar = i18n_find("ar"), bad = 0;
	size_t i;

	if (ar < 0) {
		printf("FAIL: no Arabic table (built without X7_ARABIC?)\n");
		return 1;
	}
	i18n_set_silent(ar);
	for (i = 0; i < sizeof(ns) / sizeof(ns[0]); i++) {
		const char *got = i18n_ntr("%d games", ns[i]);
		int f = cldr(ns[i]);

		printf("   %ld: form %d: %s\n", ns[i], f, got);
		if (strcmp(got, want[f]))
			bad++;
	}
	/* a language with fewer forms keeps to its own (German: 2) */
	i18n_set_silent(i18n_find("de"));
	if (strcmp(i18n_ntr("%d games", 110), "%d Spiele") ||
	    strcmp(i18n_ntr("%d games", 1), "1 Spiel"))
		bad++;
	printf("%s: Arabic plurals for %zu counts (100, 102, 110 ...) follow "
	       "CLDR; German keeps its two forms in the six-slot table\n",
	       bad ? "FAIL" : "ok", sizeof(ns) / sizeof(ns[0]));
	return bad ? 1 : 0;
}
