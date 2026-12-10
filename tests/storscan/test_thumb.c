/*
 * Host tests for the photo previews: thumb.c (the frontend's half: open
 * the file, start the decoder, read its answer) and x7-thumb (x7thumb.c:
 * the decoder program, locked down before it reads a byte).
 *
 *   test_thumb <fixtures> <x7-thumb built with X7_THUMB_TEST>
 *
 * The kept fixtures (fixtures/make.py: left half red, right half blue, a
 * white bar across the middle) must come out the right size and the right
 * way round, in this process (x7thumb.c's decode) and through x7-thumb
 * alike; broken, huge, bomb and unsupported files, links, FIFOs, folders,
 * a missing decoder, slow and spinning decoders must all come out as "no
 * picture", never a crash or a hang; locked down, x7-thumb can make none
 * of the forbidden calls (open, socket, kill, ptrace, execve, fork, a
 * write to stderr, executable memory) and has no room past its address
 * space limit. Built with the sanitizers (forbidden calls then fail with
 * EPERM, so reports get out) and without (the console's build: a
 * forbidden call ends x7-thumb with SIGSYS); run as root too, where it
 * must become nobody.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "thumb.h"

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_UNDEFINED__)
#define SANITIZED 1
#else
#define SANITIZED 0
#endif

static int failures;
static char dir[600];		/* the generated files */
static const char *fix;		/* the kept fixtures */
static const char *helper;	/* x7-thumb */

static void ck(const char *what, int ok)
{
	if (ok) {
		printf("ok: %s\n", what);
	} else {
		fprintf(stderr, "FAIL: %s\n", what);
		failures++;
	}
}

/* ------------------------------------------- a PNG header writer (CRC'd) */

static uint32_t crc_tab[256];

static void crc_init(void)
{
	uint32_t c, n, k;

	for (n = 0; n < 256; n++) {
		c = n;
		for (k = 0; k < 8; k++)
			c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
		crc_tab[n] = c;
	}
}

static uint32_t crc(uint32_t c, const unsigned char *p, size_t n)
{
	c = ~c;
	while (n--)
		c = crc_tab[(c ^ *p++) & 0xFF] ^ (c >> 8);
	return ~c;
}

static void be32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)(v >> 24);
	p[1] = (unsigned char)(v >> 16);
	p[2] = (unsigned char)(v >> 8);
	p[3] = (unsigned char)v;
}

static void chunk(FILE *f, const char *type, const unsigned char *data,
		  uint32_t n)
{
	unsigned char b[8];
	uint32_t c;

	be32(b, n);
	memcpy(b + 4, type, 4);
	fwrite(b, 1, 8, f);
	if (n)
		fwrite(data, 1, n, f);
	c = crc(0, (const unsigned char *)type, 4);
	c = crc(c, data, n);
	be32(b, c);
	fwrite(b, 1, 4, f);
}

/* a PNG of only a header: w x h, 8-bit RGB, no picture data at all */
static void png_header(const char *name, uint32_t w, uint32_t h)
{
	static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
	unsigned char ihdr[13];
	char path[700];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	f = fopen(path, "wb");
	if (!f)
		exit(2);
	fwrite(sig, 1, 8, f);
	be32(ihdr, w);
	be32(ihdr + 4, h);
	ihdr[8] = 8;
	ihdr[9] = 2;
	ihdr[10] = ihdr[11] = ihdr[12] = 0;
	chunk(f, "IHDR", ihdr, 13);
	chunk(f, "IEND", NULL, 0);
	fclose(f);
}

static void write_bytes(const char *name, const void *p, size_t n)
{
	char path[700];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	f = fopen(path, "wb");
	if (!f)
		exit(2);
	if (n)
		fwrite(p, 1, n, f);
	fclose(f);
}

/* a kept fixture copied: its first n bytes, or all of it with noise from
 * byte at on */
static void derive(const char *name, const char *from, long n, long at)
{
	char path[700];
	unsigned char *buf;
	long len, i;
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", fix, from);
	f = fopen(path, "rb");
	if (!f)
		exit(2);
	fseek(f, 0, SEEK_END);
	len = ftell(f);
	fseek(f, 0, SEEK_SET);
	buf = malloc((size_t)len);
	if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len)
		exit(2);
	fclose(f);
	if (at >= 0) {
		srand(7);
		for (i = at; i < len; i++)
			buf[i] = (unsigned char)rand();
		n = len;
	}
	write_bytes(name, buf, (size_t)(n < len ? n : len));
	free(buf);
}

/* ------------------------------------------------------------- the checks */

static void rgb(uint16_t p, int *r, int *g, int *b)
{
	*r = (p >> 11) << 3;
	*g = ((p >> 5) & 63) << 2;
	*b = (p & 31) << 3;
}

/* left red, right blue, a white bar in the middle; grey: only the bar */
static int looks_right(const struct thumb *t, int grey)
{
	int r, g, b, ok = 1;

	rgb(t->px[(t->h / 4) * t->w + t->w / 4], &r, &g, &b);
	if (!grey)
		ok &= r > 160 && b < 90;
	rgb(t->px[(t->h / 4) * t->w + 3 * t->w / 4], &r, &g, &b);
	if (!grey)
		ok &= b > 160 && r < 90;
	rgb(t->px[(t->h / 2) * t->w + t->w / 2], &r, &g, &b);
	ok &= r > 200 && g > 200 && b > 200;
	return ok;
}

/* in this process (the test's own: under the sanitizers, or not) */
static int decode_here(const char *base, const char *name, struct thumb *t)
{
	char path[700];
	int fd, r;

	snprintf(path, sizeof(path), "%s/%s", base, name);
	fd = open(path, O_RDONLY);
	if (fd < 0)
		return -1;
	r = thumb_decode_fd(fd, t);
	close(fd);
	return r;
}

/* through x7-thumb, as the page does it: the answer (-2: not even
 * started), the time */
static int via_helper(const char *base, const char *rel, struct thumb *t,
		      long *ms)
{
	struct timespec a, b;
	int r = THUMB_WAIT, guard = 0;

	clock_gettime(CLOCK_MONOTONIC, &a);
	if (thumb_start(helper, base, rel))
		r = -2;
	while (r == THUMB_WAIT && guard++ < 20000) {
		usleep(2000);
		r = thumb_poll(t);
	}
	clock_gettime(CLOCK_MONOTONIC, &b);
	*ms = (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000;
	return r;
}

/* every decoder reaped (they were killed: a short wait), none left */
static int settled(void)
{
	int st;

	thumb_reap(1);
	return !thumb_busy() && waitpid(-1, &st, WNOHANG) == -1 &&
	       errno == ECHILD;
}

/* the decoder answered "no picture" and ended by itself (or by the kill
 * that follows any answer, if it was not quite gone): no crash, no
 * filter, no limit */
static int no_crash(void)
{
	int st = thumb_last_status();

	if (WIFEXITED(st))
		return WEXITSTATUS(st) == 0;
	return WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL;
}

/* the user x7-thumb decoded as: nobody when this runs as root */
static int right_uid(void)
{
	return geteuid() == 0 ? thumb_last_uid() == THUMB_UID :
				thumb_last_uid() == (int)getuid();
}

static void test_valid(void)
{
	static const struct {
		const char *name;
		int w, h, grey;
	} v[] = {
		{ "shot.png", 192, 144, 0 },
		{ "wide.png", 192, 64, 0 },
		{ "tall.png", 72, 144, 1 },
		{ "photo.jpg", 192, 144, 0 },
		{ "prog.jpg", 192, 144, 0 },
	};
	static struct thumb a, b;
	char what[200];
	size_t i;
	long ms;

	for (i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
		memset(&a, 0, sizeof(a));
		if (decode_here(fix, v[i].name, &a)) {
			snprintf(what, sizeof(what), "%s: decoded", v[i].name);
			ck(what, 0);
			continue;
		}
		snprintf(what, sizeof(what), "%s: decoded %dx%d (want %dx%d), "
			 "the right way round", v[i].name, a.w, a.h, v[i].w,
			 v[i].h);
		ck(what, a.w == v[i].w && a.h == v[i].h &&
		   looks_right(&a, v[i].grey));
		memset(&b, 0, sizeof(b));
		{
			int r = via_helper(fix, v[i].name, &b, &ms);

			snprintf(what, sizeof(what), "%s: the same through "
				 "x7-thumb, decoded as uid %d", v[i].name,
				 thumb_last_uid());
			ck(what, r == THUMB_DONE && b.w == a.w &&
			   b.h == a.h && !memcmp(a.px, b.px, (size_t)a.w *
						 (size_t)a.h * 2) &&
			   right_uid() && settled() && no_crash());
		}
		printf("   %s: %ld ms through x7-thumb (uid %d)\n", v[i].name,
		       ms, thumb_last_uid());
	}
}

static void test_refused(void)
{
	static const unsigned char gif[] = "GIF89a\x10\0\x10\0\x80\0\0";
	static const unsigned char bmp[] = "BM\x36\0\0\0\0\0\0\0\x36\0\0\0";
	static const char text[] = "this is not a picture\n";
	static const struct {
		int kept;		/* a kept fixture, or made here */
		const char *name, *why;
	} v[] = {
		{ 0, "trunc.png", "a PNG cut in half" },
		{ 0, "trunc.jpg", "a JPEG cut short" },
		{ 0, "noise.png", "a PNG header and noise (corrupt)" },
		{ 0, "noise.jpg", "a JPEG header and noise (corrupt)" },
		{ 0, "pic.gif", "a GIF (not read here)" },
		{ 0, "pic.bmp", "a BMP (not read here)" },
		{ 0, "notes.txt", "text" },
		{ 0, "giant.png", "a 20000 x 20000 header" },
		{ 0, "overcap.png", "a 3000 x 2000 header (past the bound)" },
		{ 1, "bomb.png", "a 16 KB bomb inflating to 2000 x 2000 RGBA" },
		{ 1, "bomb8k.png", "a bomb whose header says 8000 x 8000" },
	};
	static struct thumb t;
	char what[240];
	size_t i;
	long ms;

	derive("trunc.png", "shot.png", 400, -1);
	derive("trunc.jpg", "photo.jpg", 9000, -1);
	derive("noise.png", "shot.png", 0, 40);
	derive("noise.jpg", "photo.jpg", 0, 700);
	write_bytes("pic.gif", gif, sizeof(gif) - 1);
	write_bytes("pic.bmp", bmp, sizeof(bmp) - 1);
	write_bytes("notes.txt", text, sizeof(text) - 1);
	png_header("giant.png", 20000, 20000);
	png_header("overcap.png", 3000, 2000);
	for (i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
		int r = via_helper(v[i].kept ? fix : dir, v[i].name, &t, &ms);

		snprintf(what, sizeof(what), "%s: no picture, no crash (%s, "
			 "%ld ms)", v[i].name, v[i].why, ms);
		ck(what, r == THUMB_FAIL && settled() && no_crash());
	}
	/* the bounds hold in this process too (the sanitizers watch): a
	 * header past them is refused before anything is inflated, and the
	 * bomb within them is stopped by the capped heap */
	ck("giant.png: refused in-process too",
	   decode_here(dir, "giant.png", &t) == -1);
	ck("bomb8k.png: refused from its header in-process too",
	   decode_here(fix, "bomb8k.png", &t) == -1);
	ck("bomb.png: the capped heap stops it in-process too",
	   decode_here(fix, "bomb.png", &t) == -1);
}

static void test_paths(void)
{
	static struct thumb t;
	char path[700], target[700];
	long ms;

	snprintf(path, sizeof(path), "%s/adir.png", dir);
	mkdir(path, 0755);
	ck("a folder: not started",
	   via_helper(dir, "adir.png", &t, &ms) == -2);
	snprintf(path, sizeof(path), "%s/fifo.png", dir);
	mkfifo(path, 0644);
	ck("a FIFO: not started, and no hang (opened without waiting)",
	   via_helper(dir, "fifo.png", &t, &ms) == -2 && ms < 1000);
	snprintf(target, sizeof(target), "%s/shot.png", fix);
	snprintf(path, sizeof(path), "%s/link.png", dir);
	if (symlink(target, path))
		perror("symlink");
	ck("a link to a picture: not followed",
	   via_helper(dir, "link.png", &t, &ms) == -2);
	snprintf(path, sizeof(path), "%s/ldir", dir);
	if (symlink(fix, path))
		perror("symlink");
	ck("a picture through a linked folder: not followed",
	   via_helper(dir, "ldir/shot.png", &t, &ms) == -2);
	write_bytes("empty.png", "", 0);
	ck("an empty file: not started",
	   via_helper(dir, "empty.png", &t, &ms) == -2);
	ck("a path that climbs out: not started",
	   via_helper(dir, "../x7thumb-none/shot.png", &t, &ms) == -2);
	ck("an absolute path under the root: not started",
	   via_helper(dir, "/etc/hostname", &t, &ms) == -2);
	ck("a relative root: not started",
	   thumb_start(helper, "fixtures", "shot.png") == -1);
	ck("no decoder installed: not started, never decoded here",
	   thumb_start("/nonexistent/x7-thumb", fix, "shot.png") == -1);
	ck("nothing running after all of it", settled());
}

static void test_slow(void)
{
	static struct thumb t;
	char what[200];
	long ms;
	int r;

	/* a decoder that does not answer: the frontend stops waiting */
	thumb_test_sleep_s = 5;
	thumb_timeout_ms = 400;
	r = via_helper(fix, "shot.png", &t, &ms);
	snprintf(what, sizeof(what), "a decoder that never answers: no picture "
		 "after the timeout (%ld ms), killed and reaped", ms);
	ck(what, r == THUMB_FAIL && ms >= 350 && ms < 3000 && settled() &&
	   WIFSIGNALED(thumb_last_status()) &&
	   WTERMSIG(thumb_last_status()) == SIGKILL);
	thumb_test_sleep_s = 0;
	thumb_timeout_ms = THUMB_TIMEOUT_MS;

	/* a decoder that spins once locked down: its CPU limit ends it */
	thumb_test_spin = 1;
	r = via_helper(fix, "shot.png", &t, &ms);
	snprintf(what, sizeof(what), "a decoder that spins: ended by its %d s "
		 "CPU limit (%ld ms)", THUMB_CPU_S, ms);
	ck(what, r == THUMB_FAIL && ms >= (THUMB_CPU_S - 1) * 1000 &&
	   ms < (THUMB_CPU_S + 4) * 1000 && settled() &&
	   WIFSIGNALED(thumb_last_status()) &&
	   (WTERMSIG(thumb_last_status()) == SIGXCPU ||
	    WTERMSIG(thumb_last_status()) == SIGKILL));
	thumb_test_spin = 0;
}

static void test_escape(void)
{
	static const char *const what_[] = {
		"", "open a file", "make a socket", "signal the frontend",
		"trace the frontend", "run a program", "fork",
		"write to stderr", "map executable memory",
		"make memory executable", "do any of them",
	};
	static struct thumb t;
	char what[200];
	long ms;
	int k, r;

	/* each forbidden call alone: the console's build ends x7-thumb with
	 * SIGSYS at the first; the test build refuses it (EPERM) and goes
	 * on, its answer saying whether one went through */
	for (k = 1; k <= 10; k++) {
		if (SANITIZED && k == 7)
			continue;	/* (its reports go to stderr) */
		thumb_test_escape = k;
		r = via_helper(fix, "shot.png", &t, &ms);
		thumb_test_escape = 0;
		settled();
		snprintf(what, sizeof(what), "locked down, it cannot %s",
			 what_[k]);
		if (SANITIZED)
			ck(what, r == THUMB_DONE && t.w == 192);
		else
			ck(what, r == THUMB_FAIL &&
			   WIFSIGNALED(thumb_last_status()) &&
			   WTERMSIG(thumb_last_status()) == SIGSYS);
	}
	if (!SANITIZED) {
		/* the address space: 40 MB more than the decoder's heap
		 * does not fit in THUMB_AS (the sanitizers' build has no
		 * such limit: their shadow memory alone is far bigger) */
		thumb_test_escape = 11;
		r = via_helper(fix, "shot.png", &t, &ms);
		thumb_test_escape = 0;
		ck("its whole address space is bounded: 40 MB more is refused",
		   r == THUMB_DONE && t.w == 192 && settled());
		/* the control: the hook really allocates (a compiler that
		 * dropped the allocation would pass the check above for
		 * nothing) */
		thumb_test_escape = 12;
		r = via_helper(fix, "shot.png", &t, &ms);
		thumb_test_escape = 0;
		ck("and 8 MB, within the bound, is allocated and said so",
		   r == THUMB_DONE && t.w == 7 && settled());
	}
}

static void test_cancel(void)
{
	static struct thumb t;
	struct timespec a, b;
	long ms;

	thumb_test_sleep_s = 5;
	ck("a start", thumb_start(helper, fix, "photo.jpg") == 0 &&
	   thumb_busy());
	clock_gettime(CLOCK_MONOTONIC, &a);
	thumb_cancel();
	clock_gettime(CLOCK_MONOTONIC, &b);
	thumb_test_sleep_s = 0;
	ms = (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000;
	{
		char what[200];

		snprintf(what, sizeof(what), "a cancel does not wait for the "
			 "decoder (%ld ms)", ms);
		ck(what, ms < 100 && !thumb_busy());
	}
	ck("and the decoder is killed and reaped soon after", settled());
	thumb_start(helper, fix, "photo.jpg");
	ck("a new start drops the one before",
	   via_helper(fix, "shot.png", &t, &ms) == THUMB_DONE && t.w == 192 &&
	   settled());
}

static const char *tmp_base(void)
{
	const char *e = getenv("X7TEST_TMP");

	return e && *e ? e : "/tmp";
}

int main(int argc, char **argv)
{
	char cmd[700];

	if (argc < 3) {
		fprintf(stderr, "usage: test_thumb <fixtures> <x7-thumb>\n");
		return 2;
	}
	fix = argv[1];
	helper = argv[2];
	printf("   %s build, %s\n", SANITIZED ? "sanitized" : "plain",
	       geteuid() == 0 ? "as root" : "not root");
	crc_init();
	snprintf(dir, sizeof(dir), "%s/x7thumb-%d", tmp_base(), (int)getpid());
	mkdir(dir, 0755);
	test_valid();
	test_refused();
	test_paths();
	test_slow();
	test_escape();
	test_cancel();
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", dir);
	if (system(cmd))
		fprintf(stderr, "could not remove %s\n", dir);
	printf("%s\n", failures ? "FAILURES" : "all thumbnail tests passed");
	return failures ? 1 : 0;
}
