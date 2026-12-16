/* Host test for fix round 3's V1 (tests/remote/, REMOTE-PLAN.md 7): a
 * frame-size change while exactly one of capture_frame()'s two
 * realloc()s fails must not double-free.  The old code freed the new
 * block and then fb_reset_buffers() freed the global whose old block
 * realloc had already freed, so under ASan this aborts; the fix adopts
 * each success before the joint test and the reset frees the adopted
 * blocks cleanly.
 *
 * run-tests.sh copies x7-remoted.c into the sed'd page-read build, so
 * this file includes the real code like test_daemon.c does - plus a
 * realloc shim (the copy's realloc calls are #defined through it) that
 * fails the resize's second realloc on purpose.  inject.c is linked in
 * as it is.  argv: <scratch root>.
 *
 * The sed'd copy comes first, libc headers after it: it defines
 * _GNU_SOURCE for them (accept4, SCHED_BATCH), and a glibc header
 * already read without it does not pick the symbols up later.  The
 * shim is only declared here; its definition follows the copy, so the
 * copy's realloc calls (macro-renamed) find it. */
#include <stddef.h>			/* size_t, before the prototype */

void *x7r_test_realloc(void *p, size_t n);
#define realloc x7r_test_realloc

#define main remoted_main
#include "x7-remoted-test.c"		/* -I points at the sed'd copy */
#undef main

/* the page-read hook the sed'd copy calls: nothing to flip here */
void x7r_test_page_read(void)
{
}

static int fails;
static char T[300];			/* the scratch root */

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		fails++;
}

static void wtext(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");

	if (!f) {
		printf("FAIL: cannot write %s\n", path);
		fails++;
		return;
	}
	fputs(text, f);
	fclose(f);
}

static void mksub(const char *sub)
{
	char p[600];

	snprintf(p, sizeof(p), "%s/%s", T, sub);
	if (mkdir(p, 0755) && errno != EEXIST)
		printf("FAIL: mkdir %s\n", p);
}

/* the shim itself: count and fail on command.  inj_mode 1 fails the
 * SECOND realloc called while armed (a resize's frame realloc succeeds,
 * the lastsent one fails); inj_mode -1 fails the FIRST (the mirror
 * case).  Either way the shim stands down once it has failed one call,
 * so the next capture is clean. */
static int inj_mode, inj_n;

void *x7r_test_realloc(void *p, size_t n)
{
#undef realloc
	/* stdlib.h's realloc declaration was macro-renamed away, so the
	 * real one needs its own here */
	extern void *realloc(void *p, size_t n);

	int fail = 0;

	/* decide first, fail without touching memory: a failing realloc
	 * must leave the caller's old block valid, as the real one does */
	if (inj_mode) {
		int first = inj_n++ == 0;

		fail = first == (inj_mode < 0);
		if (fail || !first)
			inj_mode = inj_n = 0;	/* the pair is done */
	}
	if (getenv("X7R_SHIM_DEBUG"))
		fprintf(stderr, "shim: realloc(_, %zu) %s, mode was %d, n %d\n",
			n, fail ? "fails" : "passes", inj_mode, inj_n);
	if (fail)
		return NULL;
	void *r = realloc(p, n);
#define realloc x7r_test_realloc
	return r;
}

/* --------------------------------------------------------- the fake fb */
static char fbd[400];			/* the fake fb0 sysfs directory */

#define FPW	640L
#define FPH	480L
#define FROWS	960L			/* two pages' worth */

/* the page file: bpp 16, stride 1280 a row, FROWS rows */
static void page_fill(void)
{
	char p[600];
	FILE *f;
	long y, x;

	snprintf(p, sizeof(p), "%s/fb0", fbd);
	f = fopen(p, "wb");
	if (!f) {
		printf("FAIL: cannot write the page\n");
		fails++;
		return;
	}
	for (y = 0; y < FROWS; y++)
		for (x = 0; x < 640; x++) {
			uint16_t v = (uint16_t)((y * FPW + x) * 7 + 1);

			fputc(v & 0xff, f);
			fputc(v >> 8, f);
		}
	fclose(f);
}

/* like test_daemon.c's fb_setup, 16 bpp only */
static void fb_setup(const char *scale)
{
	char p[600];

	snprintf(fbd, sizeof(fbd), "%s/fb", T);
	mksub("fb");
	snprintf(p, sizeof(p), "%s/bits_per_pixel", fbd);
	wtext(p, "16\n");
	snprintf(p, sizeof(p), "%s/stride", fbd);
	wtext(p, "1280\n");
	snprintf(p, sizeof(p), "%s/pan", fbd);
	wtext(p, "0,0\n");
	snprintf(p, sizeof(p), "%s/scale", fbd);
	if (scale)
		wtext(p, scale);
	else
		unlink(p);
	page_fill();
	fb_reset_buffers();
	P.fb_sys = fbd;
	snprintf(p, sizeof(p), "%s/fb0", fbd);
	P.fb_dev = p;
	P.scale_attr = NULL;	/* the fake dir's own scale file */
}

static void test_one_sided_realloc(void)
{
	int retries;
	char p[600];

	printf("== V1: a one-sided realloc failure on a resize ==\n");
	/* a live stream first: 640x480, the buffers exist */
	fb_setup(NULL);
	check(capture_frame(&retries, 1) == 0 && fw == FPW && fh == FPH,
	      "the first capture establishes the buffers");
	check(frame != NULL && lastsent != NULL, "the buffers are live");

	/* the game goes scaled: a resize, and the pagebuf is big enough
	 * that the failure lands on the lastsent realloc alone - the
	 * case the old code double-freed (realloc had freed the old
	 * frame, free(nf) freed the new one, the reset freed the
	 * dangling global again) */
	snprintf(p, sizeof(p), "%s/scale", fbd);
	wtext(p, "320 240 480 360 80 60\n");
	inj_mode = 1;
	inj_n = 0;
	check(capture_frame(&retries, 1) != 0, "the failed resize refuses");
	check(frame == NULL && lastsent == NULL && fw == 0 && fh == 0,
	      "the failure reset the buffers, no dangling block");
	/* the daemon goes on: the next capture reallocs from nothing */
	check(capture_frame(&retries, 1) == 0 && fw == 320 && fh == 240,
	      "the next capture works after the failure");

	/* the mirror case: the frame realloc fails, the lastsent one
	 * succeeds (the old code double-freed lastsent here).  The
	 * pagebuf's cap already covers the smaller page, so the armed
	 * pair is exactly the frame and the lastsent realloc. */
	fb_setup(NULL);
	check(capture_frame(&retries, 1) == 0 && fw == FPW && fh == FPH,
	      "the mirror case's first capture");
	snprintf(p, sizeof(p), "%s/scale", fbd);
	wtext(p, "320 240 480 360 80 60\n");
	inj_mode = -1;
	inj_n = 0;
	check(capture_frame(&retries, 1) != 0,
	      "the mirror case's failed resize refuses");
	check(frame == NULL && lastsent == NULL,
	      "the mirror case reset the buffers, no dangling block");
	check(capture_frame(&retries, 1) == 0 && fw == 320 && fh == 240,
	      "the mirror case's next capture works");
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);	/* a crash keeps its words */
	if (argc < 2) {
		printf("usage: test_fix3_fb <scratch root>\n");
		return 2;
	}
	snprintf(T, sizeof(T), "%s", argv[1]);
	test_one_sided_realloc();
	if (fails)
		printf("== %d FAILED ==\n", fails);
	else
		printf("== all passed ==\n");
	return fails ? 1 : 0;
}
