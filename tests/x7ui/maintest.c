// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * maintest - the x7ui program's own parts (x7ui_main.c: the option parser,
 * the progress page's stdin), called directly. The program is included
 * with its main() renamed and the few libx7ui calls it makes while a
 * progress page runs replaced by spies, so that what it would draw can be
 * read. Prints "ok:" / "FAIL:" lines; exit 1 when one failed.
 */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "x7ui.h"

/* what the progress page was last told to draw */
static int spy_calls, spy_value = -99;
static char spy_text[600];

static void spy_progress(const char *title, const char *text, int value,
			 int max)
{
	(void)title;
	(void)max;
	spy_calls++;
	spy_value = value;
	snprintf(spy_text, sizeof(spy_text), "%s", text ? text : "");
}

static int spy_cancelled(void)
{
	return 0;
}

static int spy_stopped(void)
{
	return 0;
}

static int spy_pill(int *w)
{
	(void)w;
	return 0;
}

int x7ui_prog_main(int argc, char **argv);
#define x7ui_progress spy_progress
#define x7ui_progress_cancelled spy_cancelled
#define x7ui_stopped spy_stopped
#define x7ui_pill_tick spy_pill
#define main x7ui_prog_main
#include "x7ui_main.c"
#undef main

static int failed;

static void expect(int cond, const char *what)
{
	printf("%s: %s\n", cond ? "ok" : "FAIL", what);
	if (!cond)
		failed = 1;
}

/* s is whole UTF-8 (nothing cut off at its end) */
static int whole(const char *s)
{
	size_t i = 0, n = strlen(s);

	while (i < n) {
		unsigned char c = (unsigned char)s[i];
		size_t len = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 :
			     c >= 0xC0 ? 2 : 0;
		size_t j;

		if (!len || i + len > n)
			return 0;
		for (j = 1; j < len; j++)
			if (((unsigned char)s[i + j] & 0xC0) != 0x80)
				return 0;
		i += len;
	}
	return 1;
}

static void reset(void)
{
	nopts = nitems = 0;
}

/* progress's stdin from a string (a file, so that it ends) */
static void feed(const char *data)
{
	int fd = open("maintest.stdin", O_WRONLY | O_CREAT | O_TRUNC, 0600);

	if (write(fd, data, strlen(data)) < 0)
		failed = 1;
	close(fd);
	fd = open("maintest.stdin", O_RDONLY);
	dup2(fd, 0);
	close(fd);
}

int main(void)
{
	const char *marks[] = { "3-byte", "2-byte", "4-byte" };
	const char *unit[] = { "\xE2\x82\xAC", "\xC3\xA9", "\xF0\x9F\x98\x80" };
	char text[64];
	char big[2048], line[1200];
	int k, i, n;

	/* utf8_whole: every cut of a string of one kind of character */
	for (k = 0; k < 3; k++) {
		int ok = 1;
		size_t ul = strlen(unit[k]);

		big[0] = 0;
		for (i = 0; i < 4; i++)
			strcat(big, unit[k]);
		for (n = 0; n <= (int)(4 * ul); n++) {
			memcpy(text, big, (size_t)n);
			text[n] = 0;
			utf8_whole(text);
			if (!whole(text) || strlen(text) != (size_t)n / ul * ul)
				ok = 0;
		}
		expect(ok, marks[k]);
	}
	text[0] = 0;
	utf8_whole(text);
	expect(!text[0], "an empty text stays empty");
	snprintf(text, sizeof(text), "plain text");
	utf8_whole(text);
	expect(!strcmp(text, "plain text"), "plain text stays");

	/* a "#text" line longer than the line buffer, cut in the middle of
	 * a character (the read keeps 511 bytes of it) */
	strcpy(line, "#x");
	for (i = 0; i < 400; i++)
		strcat(line, "\xC3\xA9");
	line[511] = 0;			/* the cut: after the first byte of a pair */
	text[0] = 0;
	{
		char t[512] = "";
		int v = 0;

		progress_line(line, 100, &v, t, sizeof(t));
		expect(whole(t) && strlen(t) == 509, "a cut #text line ends whole");
		expect(v == 0, "text lines leave the value");
	}

	/* the final line, with no newline after it, is drawn */
	feed("40\n80");
	spy_calls = 0;
	spy_value = -99;
	expect(cmd_progress() == X7UI_OK, "progress: stdin ends, exit ok");
	expect(spy_value == 80, "progress: the last unterminated value is drawn");
	feed("40\n#last words");
	reset();
	spy_text[0] = 0;
	cmd_progress();
	expect(!strcmp(spy_text, "last words"),
	      "progress: the last unterminated #text is drawn");
	feed("");
	cmd_progress();
	expect(spy_value == 0, "progress: nothing on stdin draws 0");

	/* unknown options: named, left out, no option swallowed */
	{
		char *a1[] = { "x7ui", "menu", "--bogus", "--item", "Alpha",
			       "--item", "Beta", NULL };
		char *a2[] = { "x7ui", "msgbox", "--bogus", "1", "--title",
			       "T", NULL };
		char *a3[] = { "x7ui", "msgbox", "--title", "T", "--bogus",
			       NULL };
		char *a4[] = { "x7ui", "msgbox", "--bogus", "--", "A", NULL };

		reset();
		expect(!parse(7, a1) && nitems == 2 && !strcmp(items[0], "Alpha"),
		      "--bogus --item A: the item is kept");
		reset();
		expect(!parse(6, a2) && !strcmp(opt("title", ""), "T") &&
		      nopts == 1, "--bogus 1 --title T: the value goes with it");
		reset();
		expect(!parse(5, a3) && !strcmp(opt("title", ""), "T"),
		      "--bogus at the end of the line");
		reset();
		expect(!parse(5, a4) && nitems == 1 &&
		      !strcmp(items[0], "A"), "--bogus -- A: the -- stays");
	}
	return failed;
}
