// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * fit_end() and fit_start() of x7files.c: the cut names. They are drawn on
 * every frame for every row and for the path above the rows, so they must
 * not be quadratic; and they must give what the plain one-character-at-a-
 * time version gave (kept here as the reference). The program itself is
 * included (its main renamed), so the real functions are the ones tested.
 */
int x7files_main(void);
#define main x7files_main
#include "x7files.c"
#undef main

#include <time.h>

/* the reference cuts on purpose (a buffer smaller than the text) */
#pragma GCC diagnostic ignored "-Wformat-truncation"

static int fails, checks;

#define CHECK(cond) do { \
	checks++; \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

/* the first version: every start in turn, a measure each (quadratic) */
static void ref_fit_end(char *dst, size_t n, int size, int px, const char *s)
{
	size_t len = strlen(s), i = 0, best = 0;

	if (len < n && x7ui_text_width(size, s) <= px) {
		memcpy(dst, s, len + 1);
		return;
	}
	while (i < len) {
		size_t k = (size_t)u8len((const unsigned char *)s + i);

		if (i + k > len)
			k = len - i;
		if (i + k + 4 > n)
			break;
		memcpy(dst, s, i + k);
		memcpy(dst + i + k, "...", 4);
		if (x7ui_text_width(size, dst) > px)
			break;
		best = i + k;
		i += k;
	}
	memcpy(dst, s, best);
	memcpy(dst + best, "...", 4);
}

static void ref_fit_start(char *dst, size_t n, int size, int px, const char *s)
{
	size_t len = strlen(s), i;

	if (x7ui_text_width(size, s) <= px && len < n) {
		memcpy(dst, s, len + 1);
		return;
	}
	for (i = 1; i < len; i++) {
		if ((((unsigned char)s[i]) & 0xC0) == 0x80)
			continue;
		if (len - i + 4 > n)
			continue;
		snprintf(dst, n, "...%s", s + i);
		if (x7ui_text_width(size, dst) <= px)
			return;
	}
	snprintf(dst, n, "...");
}

static unsigned rnd_state = 12345;
static unsigned rnd(void)
{
	rnd_state = rnd_state * 1103515245u + 12345u;
	return (rnd_state >> 8) & 0xffffff;
}

/* a random valid UTF-8 text of about cnt characters (narrow, wide,
 * accented, CJK) */
static void make_text(char *out, size_t cap, int cnt)
{
	static const char *const pieces[] = {
		"a", "b", "i", "l", "m", "W", "w", "0", " ", ".", "-", "_",
		"\xc3\xa9", "\xc3\xbc", "\xc3\x9f",		/* e', u", ss */
		"\xe6\xbc\xa2", "\xe5\xad\x97",		/* CJK */
		"\xd0\x96", "\xd1\x8f",			/* Cyrillic */
	};
	size_t o = 0;
	int i;

	for (i = 0; i < cnt; i++) {
		const char *p = pieces[rnd() % (sizeof(pieces) / sizeof(*pieces))];
		size_t l = strlen(p);

		if (o + l + 1 > cap)
			break;
		memcpy(out + o, p, l);
		o += l;
	}
	out[o] = 0;
}

static int valid_utf8(const char *s)
{
	const unsigned char *p = (const unsigned char *)s;

	while (*p) {
		int k = u8len(p);

		if (k == 1 && *p >= 0x80)
			return 0;
		p += k;
	}
	return 1;
}

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(void)
{
	static char text[8192], a[8192], b[8192];
	int sizes[] = { 12, 15, 20 };
	int i;

	/* the fonts are there once the library is open (the test build has a
	 * fake screen) */
	setenv("X7_LANG", "en", 1);
	setenv("X7_THEME", "light", 1);
	if (x7ui_open()) {
		printf("FAIL: x7ui_open: %s\n", x7ui_error());
		return 1;
	}
	CHECK(x7ui_text_width(15, "WWWW") > x7ui_text_width(15, "iiii"));

	/* the same answer as the one-at-a-time version, on many texts, boxes
	 * and buffers */
	for (i = 0; i < 3000; i++) {
		int cnt = 1 + (int)(rnd() % 120);
		size_t n = 8 + rnd() % 250;
		int px = 20 + (int)(rnd() % 500);
		int size = sizes[rnd() % 3];

		make_text(text, sizeof(text), cnt);
		fit_end(a, n, size, px, text);
		ref_fit_end(b, n, size, px, text);
		if (strcmp(a, b)) {
			printf("fit_end differs (n %zu px %d size %d): [%s] [%s]\n",
			       n, px, size, a, b);
			fails++;
		}
		checks++;
		fit_start(a, n, size, px, text);
		ref_fit_start(b, n, size, px, text);
		if (strcmp(a, b)) {
			printf("fit_start differs (n %zu px %d size %d): [%s] [%s]\n",
			       n, px, size, a, b);
			fails++;
		}
		checks++;
		/* what it promises */
		fit_end(a, n, size, px, text);
		CHECK(strlen(a) < n);
		CHECK(valid_utf8(a));
		/* whole, or cut with the dots */
		CHECK(!strcmp(a, text) ||
		      (strlen(a) >= 3 && !strcmp(a + strlen(a) - 3, "...")));
		fit_start(a, n, size, px, text);
		CHECK(strlen(a) < n);
		CHECK(valid_utf8(a));
	}
	/* bad bytes in the name: it still fits the buffer and the box, whole
	 * characters or not, and nothing reads past the end (ASan) */
	for (i = 0; i < 500; i++) {
		size_t j, len = 1 + rnd() % 200;

		for (j = 0; j < len; j++)
			text[j] = (char)(1 + rnd() % 255);
		text[len] = 0;
		fit_end(a, 64, 15, 200, text);
		CHECK(strlen(a) < 64);
		CHECK(x7ui_text_width(15, a) <= 200 ||
		      !strcmp(a, "..."));
		fit_start(a, 64, 15, 200, text);
		CHECK(strlen(a) < 64);
	}
	/* the empty name, the box too small for the dots, a buffer of 4 */
	fit_end(a, 64, 15, 100, "");
	CHECK(!strcmp(a, ""));
	fit_start(a, 64, 15, 100, "");
	CHECK(!strcmp(a, ""));
	fit_end(a, 64, 15, 1, "long name here");
	CHECK(!strcmp(a, "..."));
	fit_start(a, 64, 15, 1, "long name here");
	CHECK(!strcmp(a, "..."));
	fit_end(a, 4, 15, 500, "abcdef");
	CHECK(!strcmp(a, "..."));
	fit_start(a, 4, 15, 500, "abcdef");
	CHECK(!strcmp(a, "..."));
	fit_start(a, 64, 15, 500, "x");
	CHECK(!strcmp(a, "x"));

	/* a path of thousands of bytes costs a few measures, not thousands
	 * of long ones (the panel's header draws it on every frame) */
	{
		double t0, t1;
		size_t j = 0;

		while (j + 12 < sizeof(text) - 1 && j < 4000) {
			memcpy(text + j, "/folder-name", 12);
			j += 12;
		}
		text[j] = 0;
		t0 = now();
		for (i = 0; i < 50; i++) {
			fit_start(a, sizeof(a), 12, 300, text);
			fit_end(b, sizeof(b), 12, 300, text);
		}
		t1 = now();
		CHECK(x7ui_text_width(12, a) <= 300);
		CHECK(x7ui_text_width(12, b) <= 300);
		/* the old way measured 4000 starts of up to 4000 characters
		 * each, per call: tens of seconds for these 100 calls */
		CHECK(t1 - t0 < 5.0);
	}
	printf("fit: %d checks, %d failed\n", checks, fails);
	return fails ? 1 : 0;
}
