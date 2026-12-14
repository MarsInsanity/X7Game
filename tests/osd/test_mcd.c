/* sioEmergencyFlushMcds(): writes the card whose FILE is still open from
 * memory, but leaves a card alone whose sector copy was interrupted (the
 * signal comes mid-memcpy, so data[] would be half old, half new).
 *
 * run-tests.sh takes the function out of the patched sio.c into
 * mcd_flush.h, with the Memcard struct and the arrays it uses. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mcd_flush.h"

static int fails;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

static void fill_file(const char *path, char c)
{
	char buf[8192];
	FILE *f = fopen(path, "wb");
	size_t i;

	memset(buf, c, sizeof(buf));
	if (!f)
		return;
	for (i = 0; i < MCD_SIZE / sizeof(buf); i++)
		fwrite(buf, 1, sizeof(buf), f);
	fclose(f);
}

static int file_is(const char *path, char c)
{
	char buf[8192];
	size_t n, i;
	int ok = 1;
	FILE *f = fopen(path, "rb");

	if (!f)
		return 0;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
		for (i = 0; i < n; i++)
			if (buf[i] != c)
				ok = 0;
	fclose(f);
	return ok;
}

int main(int argc, char **argv)
{
	char p0[512], p1[512];

	if (argc < 2) {
		fprintf(stderr, "usage: %s <temp dir>\n", argv[0]);
		return 2;
	}
	snprintf(p0, sizeof(p0), "%s/mcd1", argv[1]);
	snprintf(p1, sizeof(p1), "%s/mcd2", argv[1]);
	fill_file(p0, 'B');
	fill_file(p1, 'B');

	/* both cards have an open file; card 1's copy is in progress */
	memcards[0].filename = p0;
	memcards[0].file = (FILE *)1;	/* only "still open for writing" */
	memset(memcards[0].data, 'A', MCD_SIZE);
	memcards[1].filename = p1;
	memcards[1].file = (FILE *)1;
	memset(memcards[1].data, 'C', MCD_SIZE);
	mcd_syncing[0] = 1;
	mcd_syncing[1] = 0;

	sioEmergencyFlushMcds();
	CHECK(file_is(p0, 'B'));	/* skipped: half a sector in data[] */
	CHECK(file_is(p1, 'C'));	/* the consistent card was written */

	/* the copy finished: the next flush writes it */
	mcd_syncing[0] = 0;
	sioEmergencyFlushMcds();
	CHECK(file_is(p0, 'A'));

	/* a card with no file open is not touched */
	fill_file(p0, 'B');
	memcards[0].file = NULL;
	memset(memcards[0].data, 'A', MCD_SIZE);
	sioEmergencyFlushMcds();
	CHECK(file_is(p0, 'B'));

	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}
