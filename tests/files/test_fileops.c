// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * Host tests for fileops.c (the File Manager's file operations): every
 * operation against a temporary tree - copy, move, delete, size, new
 * folder, rename - with names that are shell syntax, links that must not be
 * followed, folders into themselves, the answers of the hooks, a copy that
 * fails or is cancelled half way, and the resolved-path rule that decides
 * what is outside /share. Compiled by run-tests.sh with ASan and UBSan;
 * the folder to work in is argv[1] (made if missing, emptied at the end).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/sysmacros.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#include "fileops.h"

static int fails, checks, skips;
static char T[PATH_MAX];	/* the work folder */
static char OTHER[PATH_MAX];	/* a folder on another file system, or "" */
extern unsigned long x7_test_statfs_calls;	/* statwrap.c: the count */
extern void x7_test_statfs_ro(int on);	/* statwrap.c: ST_RDONLY hook */

#define CHECK(cond) do { \
	checks++; \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

#define CHECK_INT(a, b) do { \
	long long a_ = (a), b_ = (b); \
	checks++; \
	if (a_ != b_) { \
		printf("FAIL line %d: %s is %lld, wanted %lld\n", __LINE__, \
		       #a, a_, b_); \
		fails++; \
	} \
} while (0)

/* the hooks of a test: what they answer, and what they were asked */
struct hk {
	int exists_answer;	/* for every question */
	int error_answer;
	int cancel_after;	/* progress calls before it says stop; 0 never */
	int calls, exists_calls, error_calls, dir_questions;
	int last_err;
	char last_path[PATH_MAX];
	int errs[32];
	char asked[8][PATH_MAX];
	int plain_progress;	/* progress calls with no total (counting) */
	unsigned long long max_done, max_total;
};

static int h_progress(void *ctx, const char *name, unsigned long long done,
		      unsigned long long total)
{
	struct hk *k = ctx;

	(void)name;
	k->calls++;
	if (!total)
		k->plain_progress++;
	if (done > k->max_done)
		k->max_done = done;
	if (total > k->max_total)
		k->max_total = total;
	return k->cancel_after && k->calls >= k->cancel_after;
}

static int h_exists(void *ctx, const char *path, int is_dir)
{
	struct hk *k = ctx;

	if (k->exists_calls < 8)
		snprintf(k->asked[k->exists_calls], PATH_MAX, "%s", path);
	k->exists_calls++;
	if (is_dir)
		k->dir_questions++;
	return k->exists_answer;
}

/* merge a folder, skip a file that is there */
static int h_merge_skip(void *ctx, const char *path, int is_dir)
{
	(void)ctx;
	(void)path;
	return is_dir ? FO_REPLACE : FO_SKIP;
}

static int h_error(void *ctx, const char *path, int err)
{
	struct hk *k = ctx;

	if (k->error_calls < 32)
		k->errs[k->error_calls] = err;
	k->error_calls++;
	k->last_err = err;
	snprintf(k->last_path, sizeof(k->last_path), "%s", path);
	return k->error_answer;
}

static struct fo_hooks hooks_of(struct hk *k)
{
	struct fo_hooks h = { h_progress, h_exists, h_error, k };

	return h;
}

/* ------------------------------------------------------------ helpers */

static void p(char *dst, const char *a, const char *b)
{
	snprintf(dst, PATH_MAX, "%s/%s", a, b);
}

static void mkd(const char *path)
{
	if (mkdir(path, 0755) && errno != EEXIST) {
		perror(path);
		exit(2);
	}
}

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "we");

	if (!f) {
		perror(path);
		exit(2);
	}
	fputs(text, f);
	fclose(f);
}

/* the file's whole text (a static buffer), "" when it is not there */
static const char *get(const char *path)
{
	static char buf[1 << 16];
	FILE *f = fopen(path, "re");
	size_t n;

	buf[0] = 0;
	if (!f)
		return buf;
	n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = 0;
	return buf;
}

static int there(const char *path)
{
	struct stat sb;

	return !lstat(path, &sb);
}

static int is_dir(const char *path)
{
	struct stat sb;

	return !lstat(path, &sb) && S_ISDIR(sb.st_mode);
}

static int is_link(const char *path)
{
	struct stat sb;

	return !lstat(path, &sb) && S_ISLNK(sb.st_mode);
}

static const char *target(const char *path)
{
	static char buf[PATH_MAX];
	ssize_t n = readlink(path, buf, sizeof(buf) - 1);

	buf[n < 0 ? 0 : n] = 0;
	return buf;
}

/* "rm -rf" for the tests: by nftw-less recursion, links not followed */
static void wipe(const char *path)
{
	struct stat sb;
	DIR *d;
	struct dirent *e;

	if (lstat(path, &sb))
		return;
	if (S_ISDIR(sb.st_mode)) {
		chmod(path, 0700);
		d = opendir(path);
		while (d && (e = readdir(d))) {
			char c[PATH_MAX];

			if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
				continue;
			p(c, path, e->d_name);
			wipe(c);
		}
		if (d)
			closedir(d);
		rmdir(path);
	} else {
		unlink(path);
	}
}

/* a fresh folder under T */
static void fresh(char *dst, const char *name)
{
	p(dst, T, name);
	wipe(dst);
	mkd(dst);
}

static int count_entries(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	int n = 0;

	while (d && (e = readdir(d)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
			n++;
	if (d)
		closedir(d);
	return n;
}

/* a file whose name starts with the temporary prefix is a leftover */
static int leftovers(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	int n = 0;

	while (d && (e = readdir(d)))
		if (!strncmp(e->d_name, ".x7files-", 9))
			n++;
	if (d)
		closedir(d);
	return n;
}

static void big(const char *path, size_t bytes)
{
	FILE *f = fopen(path, "we");
	char blk[4096];
	size_t i;

	memset(blk, 'x', sizeof(blk));
	for (i = 0; i < bytes; i += sizeof(blk))
		fwrite(blk, 1, bytes - i < sizeof(blk) ? bytes - i :
		       sizeof(blk), f);
	fclose(f);
}

/* ------------------------------------------------------------- names */

static void test_names(void)
{
	int why;
	char longname[300];

	CHECK(fo_name_ok("a.txt", NULL));
	CHECK(fo_name_ok("with space", NULL));
	CHECK(fo_name_ok("$(touch x)", NULL));
	CHECK(fo_name_ok("..hidden", NULL));
	CHECK(fo_name_ok("Ñ‚ÐµÑÑ‚", NULL));
	CHECK(!fo_name_ok("", &why) && why == EINVAL);
	CHECK(!fo_name_ok(NULL, &why) && why == EINVAL);
	CHECK(!fo_name_ok(".", &why) && why == EINVAL);
	CHECK(!fo_name_ok("..", &why) && why == EINVAL);
	CHECK(!fo_name_ok("a/b", &why) && why == EINVAL);
	CHECK(!fo_name_ok("/", &why) && why == EINVAL);
	CHECK(!fo_name_ok("a\nb", &why) && why == EINVAL);
	CHECK(!fo_name_ok("a\tb", &why) && why == EINVAL);
	CHECK(!fo_name_ok("a\x7f", &why) && why == EINVAL);
	memset(longname, 'n', sizeof(longname));
	longname[255] = 0;
	CHECK(fo_name_ok(longname, NULL));
	longname[255] = 'n';
	longname[256] = 0;
	CHECK(!fo_name_ok(longname, &why) && why == ENAMETOOLONG);
}

/* ------------------------------------------------- the place (/share) */

static void test_within(void)
{
	char share[PATH_MAX], boot[PATH_MAX], c[PATH_MAX], real[PATH_MAX];
	char tiny[8];

	fresh(share, "wi-share");
	p(boot, T, "wi-boot");
	wipe(boot);
	mkd(boot);
	p(c, share, "sub");
	mkd(c);
	/* inside: the folder itself, a folder in it, with a trailing slash */
	CHECK_INT(fo_within(share, share, real, sizeof(real)), 1);
	CHECK(strstr(real, "wi-share") != NULL);
	CHECK_INT(fo_within(share, c, NULL, 0), 1);
	p(c, share, "sub/");
	CHECK_INT(fo_within(share, c, NULL, 0), 1);
	/* "..": /share/../boot is outside, and so is the parent */
	p(c, share, "../wi-boot");
	CHECK_INT(fo_within(share, c, real, sizeof(real)), 0);
	CHECK(strstr(real, "wi-boot") && !strstr(real, ".."));
	p(c, share, "sub/../..");
	CHECK_INT(fo_within(share, c, NULL, 0), 0);
	p(c, share, "sub/..");
	CHECK_INT(fo_within(share, c, NULL, 0), 1);
	/* a link from inside to outside: outside */
	p(c, share, "tomboot");
	CHECK(!symlink(boot, c));
	CHECK_INT(fo_within(share, c, real, sizeof(real)), 0);
	CHECK(strstr(real, "wi-boot") != NULL);
	p(c, share, "tomboot/deeper");
	mkd(boot);
	p(c, boot, "deeper");
	mkd(c);
	p(c, share, "tomboot/deeper");
	CHECK_INT(fo_within(share, c, NULL, 0), 0);
	/* a link from outside to inside: inside */
	p(c, boot, "intoshare");
	CHECK(!symlink(share, c));
	CHECK_INT(fo_within(share, c, NULL, 0), 1);
	/* the name that only starts the same */
	{
		char sib[PATH_MAX];

		p(sib, T, "wi-share2");
		wipe(sib);
		mkd(sib);
		CHECK_INT(fo_within(share, sib, NULL, 0), 0);
		wipe(sib);
	}
	/* the root of everything holds all */
	CHECK_INT(fo_within("/", share, NULL, 0), 1);
	/* not there: cannot be told */
	p(c, share, "nothing-here");
	CHECK_INT(fo_within(share, c, real, sizeof(real)), -1);
	CHECK(real[0] == 0);
	CHECK_INT(fo_within("/nonexistent-root", share, NULL, 0), -1);
	CHECK_INT(fo_within(NULL, share, NULL, 0), -1);
	CHECK_INT(fo_within(share, NULL, NULL, 0), -1);
	/* a result that does not fit */
	CHECK_INT(fo_within(share, share, tiny, sizeof(tiny)), -1);
	CHECK(tiny[0] == 0);
	/* a dangling link: not there */
	p(c, share, "dangling");
	CHECK(!symlink("/nonexistent-target-x7", c));
	CHECK_INT(fo_within(share, c, NULL, 0), -1);
	wipe(share);
	wipe(boot);
}

/* -------------------------------------------------------------- copy */

static void test_copy_file(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	struct stat sa, sb;
	struct timespec ts[2] = { { 1000000000, 0 }, { 1100000000, 123456789 } };

	fresh(s, "cf-src");
	fresh(d, "cf-dst");
	p(a, s, "a.txt");
	put(a, "hello");
	chmod(a, 0640);
	utimensat(AT_FDCWD, a, ts, 0);
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_copy(s, "a.txt", d, &h, &st), FO_DONE);
	p(b, d, "a.txt");
	CHECK(!strcmp(get(b), "hello"));
	CHECK(!stat(a, &sa) && !stat(b, &sb));
	CHECK_INT(sb.st_mode & 07777, 0640);
	CHECK_INT(sb.st_mtim.tv_sec, 1100000000);
	CHECK_INT(sb.st_mtim.tv_nsec, 123456789);
	CHECK_INT(st.files, 1);
	CHECK_INT(st.bytes, 5);
	CHECK_INT(st.errors, 0);
	CHECK_INT(leftovers(d), 0);
	CHECK(there(a));	/* a copy leaves the source */
	CHECK(k.calls > 0);
	/* with no hooks at all */
	p(a, s, "a.txt");
	put(a, "newer");
	/* (no exists hook: the name that is there is skipped) */
	{
		struct fo_hooks none = { NULL, NULL, NULL, NULL };

		CHECK_INT(fo_copy(s, "a.txt", d, &none, &st), FO_PARTLY);
		CHECK_INT(st.skipped, 1);
		p(b, d, "a.txt");
		CHECK(!strcmp(get(b), "hello"));	/* skipped: as it was */
	}
	/* an empty file, a file of exactly one chunk and one byte more */
	p(a, s, "empty");
	put(a, "");
	CHECK_INT(fo_copy(s, "empty", d, NULL, &st), FO_DONE);
	p(b, d, "empty");
	CHECK(there(b) && !stat(b, &sb) && sb.st_size == 0);
	p(a, s, "chunk");
	big(a, 256 * 1024);
	CHECK_INT(fo_copy(s, "chunk", d, NULL, &st), FO_DONE);
	p(b, d, "chunk");
	CHECK(!stat(b, &sb) && sb.st_size == 256 * 1024);
	p(a, s, "chunk1");
	big(a, 256 * 1024 + 4096);
	CHECK_INT(fo_copy(s, "chunk1", d, NULL, &st), FO_DONE);
	p(b, d, "chunk1");
	CHECK(!stat(b, &sb) && sb.st_size == 256 * 1024 + 4096);
	CHECK_INT(leftovers(d), 0);
	/* a file that is not there */
	CHECK_INT(fo_copy(s, "nothing", d, &h, &st), FO_PARTLY);
	CHECK_INT(st.errors, 1);
	CHECK_INT(k.last_err, ENOENT);
	/* a folder that is not there */
	CHECK_INT(fo_copy(s, "a.txt", "/nonexistent-x7", &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, ENOENT);
	wipe(s);
	wipe(d);
}

/* the names that are shell syntax are names: and no command ever runs */
static void test_copy_names(void)
{
	static const char *const names[] = {
		"it's \"quoted\"", "$(touch PWNED)", "`touch PWNED`",
		"a;touch PWNED;b", "a && touch PWNED", "with space",
		" leading and trailing ", "line\nbreak", "tab\there",
		"*", "?", "[abc]", "-rf", "--no-preserve-root", "~", "$HOME",
		"a|b", "a>b", "a<b", "\\", "%s%n", "Ã¼nÃ¯Â©Ã¸dÃ©", "...", "-",
	};
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX], pw[PATH_MAX];
	struct fo_stats st;
	unsigned i;

	fresh(s, "cn-src");
	fresh(d, "cn-dst");
	/* the place PWNED would be made, if a shell ever ran a name: the
	 * folder the tests run in, and the work folder */
	p(pw, T, "PWNED");
	wipe(pw);
	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		p(a, s, names[i]);
		put(a, names[i]);
	}
	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		CHECK_INT(fo_copy(s, names[i], d, NULL, &st), FO_DONE);
		p(b, d, names[i]);
		CHECK(!strcmp(get(b), names[i]));
	}
	CHECK_INT(count_entries(d), (int)(sizeof(names) / sizeof(names[0])));
	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		fresh(a, "cn-mv");
		CHECK_INT(fo_move(s, names[i], a, NULL, &st), FO_DONE);
		p(b, a, names[i]);
		CHECK(!strcmp(get(b), names[i]));
		p(b, s, names[i]);
		CHECK(!there(b));
	}
	wipe(a);
	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		CHECK_INT(fo_delete(d, names[i], NULL, &st), FO_DONE);
		p(b, d, names[i]);
		CHECK(!there(b));
	}
	CHECK_INT(count_entries(d), 0);
	/* a folder with such a name, with such names inside */
	p(a, s, "$(touch PWNED)");
	mkd(a);
	p(b, a, "`touch PWNED`;x");
	put(b, "inner");
	CHECK_INT(fo_copy(s, "$(touch PWNED)", d, NULL, &st), FO_DONE);
	p(b, d, "$(touch PWNED)/`touch PWNED`;x");
	CHECK(!strcmp(get(b), "inner"));
	CHECK_INT(fo_delete(d, "$(touch PWNED)", NULL, &st), FO_DONE);
	CHECK(!there(pw));
	CHECK(!there("PWNED"));
	CHECK(!there("/tmp/PWNED"));
	/* a bad item name is refused, not looked up */
	CHECK_INT(fo_copy(s, "../x", d, NULL, &st), FO_PARTLY);
	CHECK_INT(fo_copy(s, "a/b", d, NULL, &st), FO_PARTLY);
	CHECK_INT(fo_copy(s, "", d, NULL, &st), FO_PARTLY);
	CHECK_INT(fo_copy(s, "..", d, NULL, &st), FO_PARTLY);
	CHECK_INT(fo_delete(s, "..", NULL, &st), FO_PARTLY);
	CHECK_INT(fo_delete(s, ".", NULL, &st), FO_PARTLY);
	CHECK_INT(fo_move(s, "..", d, NULL, &st), FO_PARTLY);
	CHECK_INT(fo_size(s, "..", &st, NULL), FO_PARTLY);
	/* a 255 byte name */
	{
		char ln[300];

		memset(ln, 'n', 255);
		ln[255] = 0;
		p(a, s, ln);
		put(a, "long");
		CHECK_INT(fo_copy(s, ln, d, NULL, &st), FO_DONE);
		p(b, d, ln);
		CHECK(!strcmp(get(b), "long"));
	}
	wipe(s);
	wipe(d);
}

static void test_copy_tree(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX], ext[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	struct stat sb;

	fresh(s, "ct-src");
	fresh(d, "ct-dst");
	fresh(ext, "ct-ext");
	p(a, ext, "secret.txt");
	put(a, "secret");
	p(a, s, "top");
	mkd(a);
	p(b, a, "one.txt");
	put(b, "one");
	p(b, a, "sub");
	mkd(b);
	p(a, b, "two.txt");
	put(a, "two");
	p(b, s, "top/emptydir");
	mkd(b);
	/* a link to a folder outside, a link to a file, a dangling link, a
	 * link to the folder itself (a loop), a relative one */
	p(a, s, "top/tofolder");
	CHECK(!symlink(ext, a));
	p(a, s, "top/tofile");
	CHECK(!symlink("one.txt", a));
	p(a, s, "top/dangling");
	CHECK(!symlink("/nonexistent/x7", a));
	p(a, s, "top/loop");
	CHECK(!symlink("..", a));
	p(a, s, "top/abs");
	CHECK(!symlink(s, a));
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_copy(s, "top", d, &h, &st), FO_DONE);
	CHECK_INT(k.error_calls, 0);
	p(a, d, "top/one.txt");
	CHECK(!strcmp(get(a), "one"));
	p(a, d, "top/sub/two.txt");
	CHECK(!strcmp(get(a), "two"));
	p(a, d, "top/emptydir");
	CHECK(is_dir(a));
	/* the links are links, with the same text, and nothing behind them
	 * was copied */
	p(a, d, "top/tofolder");
	CHECK(is_link(a) && !strcmp(target(a), ext));
	p(a, d, "top/tofile");
	CHECK(is_link(a) && !strcmp(target(a), "one.txt"));
	p(a, d, "top/dangling");
	CHECK(is_link(a) && !strcmp(target(a), "/nonexistent/x7"));
	p(a, d, "top/loop");
	CHECK(is_link(a) && !strcmp(target(a), ".."));
	p(a, d, "top/abs");
	CHECK(is_link(a) && !strcmp(target(a), s));
	CHECK(!strcmp(get(ext), ""));
	p(a, ext, "secret.txt");
	CHECK(!strcmp(get(a), "secret"));
	CHECK_INT(count_entries(ext), 1);
	CHECK_INT(st.links, 5);
	CHECK_INT(st.files, 2);
	CHECK_INT(st.dirs, 3);	/* top, sub, emptydir */
	CHECK_INT(leftovers(d), 0);
	p(a, d, "top");
	CHECK_INT(leftovers(a), 0);
	/* the whole tree again: every file asks (the folder merges) */
	k.exists_answer = FO_REPLACE;
	CHECK_INT(fo_copy(s, "top", d, &h, &st), FO_DONE);
	CHECK_INT(k.dir_questions, 1);	/* "top", not "sub" or "emptydir" */
	CHECK(k.exists_calls >= 6);	/* top, 2 files, 5 links... */
	/* the same, answering skip: the destination is untouched */
	p(a, d, "top/one.txt");
	put(a, "changed");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_SKIP;
	CHECK_INT(fo_copy(s, "top", d, &h, &st), FO_PARTLY);
	CHECK(!strcmp(get(a), "changed"));
	CHECK_INT(st.skipped, 1);	/* the folder itself was skipped */
	/* merge: replace the folder, the files take their turn: replace some */
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_REPLACE;
	CHECK_INT(fo_copy(s, "top", d, &h, &st), FO_DONE);
	CHECK(!strcmp(get(a), "one"));
	/* cancel at the first question: nothing more is done */
	p(a, d, "top/one.txt");
	put(a, "changed again");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_CANCEL;
	CHECK_INT(fo_copy(s, "top", d, &h, &st), FO_CANCELLED);
	CHECK_INT(k.exists_calls, 1);
	CHECK(!strcmp(get(a), "changed again"));
	/* a read-only folder is copied read-only, with its files in it */
	p(a, s, "ro");
	mkd(a);
	p(b, a, "f");
	put(b, "inro");
	chmod(a, 0555);
	CHECK_INT(fo_copy(s, "ro", d, NULL, &st), FO_DONE);
	p(a, d, "ro");
	CHECK(!stat(a, &sb) && (sb.st_mode & 07777) == 0555);
	p(b, d, "ro/f");
	CHECK(!strcmp(get(b), "inro"));
	chmod(a, 0755);
	p(b, s, "ro");
	chmod(b, 0755);
	wipe(s);
	wipe(d);
	wipe(ext);
}

static void test_copy_conflicts(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;

	fresh(s, "cc-src");
	fresh(d, "cc-dst");
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	h = hooks_of(&k);
	/* a file where the destination has a folder, and the reverse */
	p(a, s, "thing");
	put(a, "file");
	p(b, d, "thing");
	mkd(b);
	p(a, b, "keep");
	put(a, "kept");
	CHECK_INT(fo_copy(s, "thing", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_KIND);
	CHECK(is_dir(b));
	CHECK(!strcmp(get(a), "kept"));
	CHECK_INT(k.exists_calls, 0);
	p(a, s, "folder");
	mkd(a);
	p(b, a, "x");
	put(b, "x");
	p(b, d, "folder");
	put(b, "I am a file");
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_copy(s, "folder", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_KIND);
	CHECK(!is_dir(b));
	CHECK(!strcmp(get(b), "I am a file"));
	/* a link where the destination has a folder */
	p(a, s, "lnk");
	CHECK(!symlink("x", a));
	p(b, d, "lnk");
	mkd(b);
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_copy(s, "lnk", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_KIND);
	CHECK(is_dir(b));
	/* a link in the destination where a file comes: the link itself is
	 * replaced, never what it points at */
	p(a, d, "victim");
	put(a, "must not change");
	p(b, d, "viaLink");
	CHECK(!symlink(a, b));
	p(a, s, "viaLink");
	put(a, "new content");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_REPLACE;
	CHECK_INT(fo_copy(s, "viaLink", d, &h, &st), FO_DONE);
	CHECK(!is_link(b));
	CHECK(!strcmp(get(b), "new content"));
	p(a, d, "victim");
	CHECK(!strcmp(get(a), "must not change"));
	/* the same file: a hard link in the destination */
	p(a, s, "hard");
	put(a, "h");
	p(b, d, "hard");
	CHECK(!link(a, b));
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_copy(s, "hard", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_SAME);
	/* into its own folder */
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_copy(s, "hard", s, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_SAME);
	/* an error answer of cancel stops the rest */
	p(a, s, "tree");
	mkd(a);
	p(b, a, "fifo");
	CHECK(!mkfifo(b, 0600));
	p(b, a, "zzafter");
	put(b, "after");
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_CANCEL;
	CHECK_INT(fo_copy(s, "tree", d, &h, &st), FO_CANCELLED);
	CHECK_INT(k.last_err, FO_E_OTHER);
	/* skip: the fifo is left, the rest comes (and nothing blocks) */
	p(b, d, "tree");
	wipe(b);
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_copy(s, "tree", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.error_calls, 1);
	CHECK_INT(k.last_err, FO_E_OTHER);
	p(b, d, "tree/zzafter");
	CHECK(!strcmp(get(b), "after"));
	p(b, d, "tree/fifo");
	CHECK(!there(b));
	wipe(s);
	wipe(d);
}

static void test_copy_into_self(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;

	fresh(s, "cs-src");
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	h = hooks_of(&k);
	p(a, s, "dir");
	mkd(a);
	p(b, a, "f");
	put(b, "f");
	p(d, a, "sub");
	mkd(d);
	p(b, d, "deeper");
	mkd(b);
	/* into its own folder (the parent already holds it), into itself, into
	 * a folder inside it, into a folder inside that */
	CHECK_INT(fo_copy(s, "dir", a, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_INTO);
	CHECK_INT(fo_copy(s, "dir", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_INTO);
	CHECK_INT(fo_copy(s, "dir", b, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_INTO);
	CHECK_INT(count_entries(b), 0);
	CHECK_INT(count_entries(d), 1);
	/* the same through a link that leads in */
	p(b, s, "backdoor");
	CHECK(!symlink(d, b));
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_copy(s, "dir", b, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_INTO);
	/* a move too */
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_move(s, "dir", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_INTO);
	CHECK(is_dir(a));
	CHECK_INT(fo_move(s, "dir", b, &h, &st), FO_PARTLY);
	CHECK(is_dir(a));
	/* a sibling is no inside: "dir" next to "dir2" */
	p(d, s, "dir2");
	mkd(d);
	memset(&k, 0, sizeof(k));
	CHECK_INT(fo_copy(s, "dir", d, &h, &st), FO_DONE);
	p(b, d, "dir/f");
	CHECK(!strcmp(get(b), "f"));
	wipe(s);
}

/* a merge must never copy into the folder being moved: roms/A/A moved to
 * roms merges into roms/A, where its sub-folder "A" is the source itself,
 * and the delete of the source would then take the only copy */
static void test_merge_into_source(void)
{
	char s[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;

	fresh(s, "mis");
	p(a, s, "A");
	mkd(a);
	p(a, s, "A/A");
	mkd(a);
	p(a, s, "A/A/A");
	mkd(a);
	p(a, s, "A/A/A/f");
	put(a, "only copy");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_REPLACE;
	k.error_answer = FO_SKIP;
	h = hooks_of(&k);
	p(a, s, "A");
	CHECK_INT(fo_move(a, "A", s, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_INTO);
	p(b, s, "A/A/A/f");
	CHECK(!strcmp(get(b), "only copy"));
	/* a copy of it does not write into itself either */
	k.last_err = 0;
	CHECK_INT(fo_copy(a, "A", s, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_INTO);
	CHECK_INT(count_entries(a), 1);
	wipe(s);
	/* two levels down: X/Y/X moved to the top */
	fresh(s, "mis");
	p(a, s, "X");
	mkd(a);
	p(a, s, "X/Y");
	mkd(a);
	p(a, s, "X/Y/X");
	mkd(a);
	p(a, s, "X/Y/X/Y");
	mkd(a);
	p(a, s, "X/Y/X/Y/X");
	mkd(a);
	p(a, s, "X/Y/X/Y/X/f");
	put(a, "deep");
	k.last_err = 0;
	p(a, s, "X/Y");
	CHECK_INT(fo_move(a, "X", s, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_INTO);
	p(b, s, "X/Y/X/Y/X/f");
	CHECK(!strcmp(get(b), "deep"));
	wipe(s);
}

/* ------------------------------------------------------------ move */

static void test_move(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	struct stat sa, sb;

	fresh(s, "mv-src");
	fresh(d, "mv-dst");
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	/* a file: renamed, the same inode */
	p(a, s, "f");
	put(a, "moved");
	CHECK(!stat(a, &sa));
	CHECK_INT(fo_move(s, "f", d, &h, &st), FO_DONE);
	p(b, d, "f");
	CHECK(!stat(b, &sb) && sa.st_ino == sb.st_ino);
	CHECK(!there(a));
	CHECK(!strcmp(get(b), "moved"));
	CHECK_INT(st.files, 1);
	/* a link: moved as a link */
	p(a, s, "l");
	CHECK(!symlink("/nonexistent/where", a));
	CHECK_INT(fo_move(s, "l", d, &h, &st), FO_DONE);
	p(b, d, "l");
	CHECK(is_link(b) && !strcmp(target(b), "/nonexistent/where"));
	CHECK(!there(a));
	/* a file onto one that is there: asks */
	p(a, s, "f");
	put(a, "second");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_SKIP;
	CHECK_INT(fo_move(s, "f", d, &h, &st), FO_PARTLY);
	CHECK(there(a));
	p(b, d, "f");
	CHECK(!strcmp(get(b), "moved"));
	k.exists_answer = FO_REPLACE;
	CHECK_INT(fo_move(s, "f", d, &h, &st), FO_DONE);
	CHECK(!there(a));
	CHECK(!strcmp(get(b), "second"));
	put(a, "third");
	k.exists_answer = FO_CANCEL;
	CHECK_INT(fo_move(s, "f", d, &h, &st), FO_CANCELLED);
	CHECK(there(a));
	CHECK(!strcmp(get(b), "second"));
	/* a folder: renamed whole, files and links in it kept as they are */
	p(a, s, "dir");
	mkd(a);
	p(b, a, "x");
	put(b, "x");
	p(b, a, "lnk");
	CHECK(!symlink(T, b));
	CHECK_INT(fo_move(s, "dir", d, &h, &st), FO_DONE);
	p(b, d, "dir/x");
	CHECK(!strcmp(get(b), "x"));
	p(b, d, "dir/lnk");
	CHECK(is_link(b) && !strcmp(target(b), T));
	CHECK(!there(a));
	/* a folder into one that has it: merged, and the source goes only
	 * when all arrived */
	p(a, s, "dir");
	mkd(a);
	p(b, a, "x");
	put(b, "new x");
	p(b, a, "y");
	put(b, "new y");
	p(b, a, "sub");
	mkd(b);
	p(b, a, "sub/z");
	put(b, "new z");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_REPLACE;
	CHECK_INT(fo_move(s, "dir", d, &h, &st), FO_DONE);
	CHECK(!there(a));
	p(b, d, "dir/x");
	CHECK(!strcmp(get(b), "new x"));
	p(b, d, "dir/y");
	CHECK(!strcmp(get(b), "new y"));
	p(b, d, "dir/sub/z");
	CHECK(!strcmp(get(b), "new z"));
	CHECK_INT(k.dir_questions, 1);
	CHECK_INT(leftovers(d), 0);
	/* the same with a skipped file: the source stays, with all of it */
	p(a, s, "dir");
	mkd(a);
	p(b, a, "x");
	put(b, "again x");
	p(b, a, "w");
	put(b, "w");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_REPLACE;
	/* merge the folder, skip a file that is there */
	{
		struct fo_hooks mix = { NULL, h_merge_skip, NULL, &k };

		CHECK_INT(fo_move(s, "dir", d, &mix, &st), FO_PARTLY);
	}
	CHECK(there(a));
	p(b, a, "x");
	CHECK(!strcmp(get(b), "again x"));
	p(b, d, "dir/w");
	CHECK(!strcmp(get(b), "w"));	/* the file with no clash did arrive */
	p(b, d, "dir/x");
	CHECK(!strcmp(get(b), "new x"));	/* the skipped one did not */
	/* a mount point is not moved: /dev/shm, if it is one */
	{
		struct stat ds, ss;

		if (!stat("/dev", &ds) && !stat("/dev/shm", &ss) &&
		    ds.st_dev != ss.st_dev) {
			memset(&k, 0, sizeof(k));
			k.error_answer = FO_SKIP;
			CHECK_INT(fo_move("/dev", "shm", d, &h, &st),
				  FO_PARTLY);
			CHECK_INT(k.last_err, FO_E_MOUNT);
			p(b, d, "shm");
			CHECK(!there(b));
		} else {
			printf("SKIP: no mount point under /dev here\n");
			skips++;
		}
	}
	wipe(s);
	wipe(d);
}

/* a move onto another file system: copy, then delete */
static void test_move_across(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX], ext[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;

	if (!OTHER[0]) {
		printf("SKIP: no second file system here (/dev/shm)\n");
		skips++;
		return;
	}
	fresh(s, "ma-src");
	p(d, OTHER, "ma-dst");
	wipe(d);
	mkd(d);
	fresh(ext, "ma-ext");
	p(a, ext, "outside.txt");
	put(a, "outside");
	p(a, s, "tree");
	mkd(a);
	p(b, a, "f.txt");
	put(b, "file");
	p(b, a, "sub");
	mkd(b);
	p(b, a, "sub/g.txt");
	put(b, "g");
	p(b, a, "lnk");
	CHECK(!symlink(ext, b));
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_move(s, "tree", d, &h, &st), FO_DONE);
	p(b, d, "tree/sub/g.txt");
	CHECK(!strcmp(get(b), "g"));
	p(b, d, "tree/lnk");
	CHECK(is_link(b) && !strcmp(target(b), ext));
	CHECK(!there(a));
	/* the link was never followed: the other folder is whole and was not
	 * copied or deleted from */
	p(a, ext, "outside.txt");
	CHECK(!strcmp(get(a), "outside"));
	CHECK_INT(count_entries(ext), 1);
	CHECK(k.calls > 0);
	CHECK(k.max_total > 0);
	CHECK(k.plain_progress >= 1);	/* the count of a folder says so */
	CHECK_INT(leftovers(d), 0);
	/* one file across: the source is kept when the copy fails */
	p(a, s, "keep.bin");
	put(a, "must stay");
	{
		struct rlimit old, lim = { 0, 0 };
		struct sigaction sa, osa;

		/* a write that fails: the file size limit is zero, and the
		 * signal it raises is ignored */
		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = SIG_IGN;
		sigaction(SIGXFSZ, &sa, &osa);
		getrlimit(RLIMIT_FSIZE, &old);
		lim.rlim_cur = 0;
		lim.rlim_max = old.rlim_max;
		setrlimit(RLIMIT_FSIZE, &lim);
		memset(&k, 0, sizeof(k));
		k.error_answer = FO_SKIP;
		CHECK_INT(fo_move(s, "keep.bin", d, &h, &st), FO_PARTLY);
		setrlimit(RLIMIT_FSIZE, &old);
		sigaction(SIGXFSZ, &osa, NULL);
		CHECK_INT(k.last_err, EFBIG);
	}
	CHECK(there(a));
	CHECK(!strcmp(get(a), "must stay"));
	p(b, d, "keep.bin");
	CHECK(!there(b));
	CHECK_INT(leftovers(d), 0);
	wipe(s);
	wipe(d);
	wipe(ext);
}

/* ----------------------------------------------------- failed copies */

static void test_copy_fails(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	struct rlimit old, lim;
	struct sigaction sa, osa;

	fresh(s, "cx-src");
	fresh(d, "cx-dst");
	p(a, s, "big.bin");
	big(a, 3 * 1024 * 1024);
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = SIG_IGN;
	sigaction(SIGXFSZ, &sa, &osa);
	getrlimit(RLIMIT_FSIZE, &old);
	lim.rlim_cur = 1024 * 1024;
	lim.rlim_max = old.rlim_max;
	/* a new file: the write fails after a megabyte: nothing is left, not
	 * the half file and not its temporary name */
	setrlimit(RLIMIT_FSIZE, &lim);
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	h = hooks_of(&k);
	CHECK_INT(fo_copy(s, "big.bin", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, EFBIG);
	setrlimit(RLIMIT_FSIZE, &old);
	CHECK_INT(count_entries(d), 0);
	/* the same over a file that is there: the old one is whole */
	p(b, d, "big.bin");
	put(b, "the old file");
	setrlimit(RLIMIT_FSIZE, &lim);
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	k.exists_answer = FO_REPLACE;
	CHECK_INT(fo_copy(s, "big.bin", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, EFBIG);
	setrlimit(RLIMIT_FSIZE, &old);
	CHECK(!strcmp(get(b), "the old file"));
	CHECK_INT(count_entries(d), 1);
	CHECK_INT(leftovers(d), 0);
	/* an error answered with cancel */
	setrlimit(RLIMIT_FSIZE, &lim);
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_CANCEL;
	k.exists_answer = FO_REPLACE;
	CHECK_INT(fo_copy(s, "big.bin", d, &h, &st), FO_CANCELLED);
	setrlimit(RLIMIT_FSIZE, &old);
	CHECK(!strcmp(get(b), "the old file"));
	CHECK_INT(leftovers(d), 0);
	sigaction(SIGXFSZ, &osa, NULL);
	/* cancelled by the user half way (progress says stop): the same */
	wipe(b);
	memset(&k, 0, sizeof(k));
	k.cancel_after = 6;	/* the count's looks, then some chunks */
	CHECK_INT(fo_copy(s, "big.bin", d, &h, &st), FO_CANCELLED);
	CHECK_INT(count_entries(d), 0);
	put(b, "the old file");
	memset(&k, 0, sizeof(k));
	k.cancel_after = 6;
	k.exists_answer = FO_REPLACE;
	CHECK_INT(fo_copy(s, "big.bin", d, &h, &st), FO_CANCELLED);
	CHECK(!strcmp(get(b), "the old file"));
	CHECK_INT(leftovers(d), 0);
	/* an unreadable source (a folder where a file is wanted ... as a
	 * file: a dangling name) */
	CHECK_INT(fo_copy(s, "big.bin", "/nonexistent-x7", &h, &st), FO_PARTLY);
	/* a destination that cannot be written (not for root) */
	if (geteuid()) {
		char ro[PATH_MAX];

		fresh(ro, "cx-ro");
		chmod(ro, 0555);
		memset(&k, 0, sizeof(k));
		k.error_answer = FO_SKIP;
		CHECK_INT(fo_copy(s, "big.bin", ro, &h, &st), FO_PARTLY);
		CHECK_INT(k.last_err, EACCES);
		chmod(ro, 0755);
		wipe(ro);
	}
	/* a count for the bar, and the progress as it goes: done never over
	 * total, and the end is the total */
	memset(&k, 0, sizeof(k));
	wipe(b);
	CHECK_INT(fo_copy(s, "big.bin", d, &h, &st), FO_DONE);
	CHECK(k.max_total >= 3 * 1024 * 1024);
	CHECK(k.max_done <= k.max_total);
	CHECK(k.max_done >= 3 * 1024 * 1024);
	wipe(s);
	wipe(d);
}

/* ------------------------------------------------------------ delete */

static void test_delete(void)
{
	char s[PATH_MAX], ext[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	int i;

	fresh(s, "dl-src");
	fresh(ext, "dl-ext");
	p(a, ext, "precious.txt");
	put(a, "precious");
	p(a, ext, "inner");
	mkd(a);
	p(b, a, "deep.txt");
	put(b, "deep");
	p(a, s, "tree");
	mkd(a);
	p(b, a, "f");
	put(b, "f");
	p(b, a, "sub");
	mkd(b);
	p(b, a, "sub/g");
	put(b, "g");
	p(b, a, "linkdir");
	CHECK(!symlink(ext, b));
	{
		char tgt[PATH_MAX];

		p(tgt, ext, "precious.txt");
		p(b, a, "linkfile");
		CHECK(!symlink(tgt, b));
	}
	/* a lot of files (more than a directory read gives at once) */
	{
		char many[PATH_MAX];

		p(many, a, "many");
		mkd(many);
		for (i = 0; i < 3000; i++) {
			char n[64], f[PATH_MAX];

			snprintf(n, sizeof(n), "file-%04d-with-a-longer-name", i);
			p(f, many, n);
			put(f, "");
		}
	}
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_delete(s, "tree", &h, &st), FO_DONE);
	CHECK(!there(a));
	CHECK_INT(k.error_calls, 0);
	CHECK_INT(st.files, 2 + 3000);	/* f, g and the many */
	CHECK_INT(st.links, 2);
	CHECK_INT(st.dirs, 3);	/* tree, sub and many */
	/* the links went, what they led to is whole */
	p(a, ext, "precious.txt");
	CHECK(!strcmp(get(a), "precious"));
	p(a, ext, "inner/deep.txt");
	CHECK(!strcmp(get(a), "deep"));
	/* a link alone */
	p(a, s, "alone");
	CHECK(!symlink(ext, a));
	CHECK_INT(fo_delete(s, "alone", NULL, &st), FO_DONE);
	CHECK(!there(a));
	CHECK(is_dir(ext));
	CHECK_INT(count_entries(ext), 2);
	/* a link to a folder given with a "/" at no end: the name is only a
	 * name */
	/* one that is not there: said */
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_delete(s, "ghost", &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, ENOENT);
	/* a folder that cannot be emptied (not for root): the error names
	 * the file, the folder stays, and the rest of what was asked goes */
	if (geteuid()) {
		p(a, s, "locked");
		mkd(a);
		p(b, a, "x");
		put(b, "x");
		p(b, a, "y");
		mkd(b);
		p(b, a, "y/z");
		put(b, "z");
		chmod(a, 0555);
		memset(&k, 0, sizeof(k));
		k.error_answer = FO_SKIP;
		CHECK_INT(fo_delete(s, "locked", &h, &st), FO_PARTLY);
		CHECK_INT(k.last_err, EACCES);
		CHECK(!strcmp(k.last_path, "locked/x") ||
		      !strcmp(k.last_path, "locked/y"));
		CHECK(is_dir(a));
		chmod(a, 0755);
		CHECK_INT(fo_delete(s, "locked", &h, &st), FO_DONE);
		CHECK(!there(a));
	}
	/* a file, an empty folder */
	p(a, s, "plain");
	put(a, "p");
	CHECK_INT(fo_delete(s, "plain", NULL, &st), FO_DONE);
	CHECK(!there(a));
	p(a, s, "empty");
	mkd(a);
	CHECK_INT(fo_delete(s, "empty", NULL, &st), FO_DONE);
	CHECK(!there(a));
	/* cancelled half way */
	p(a, s, "half");
	mkd(a);
	for (i = 0; i < 50; i++) {
		char n[64];

		snprintf(n, sizeof(n), "f%d", i);
		p(b, a, n);
		put(b, "x");
	}
	memset(&k, 0, sizeof(k));
	k.cancel_after = 10;
	CHECK_INT(fo_delete(s, "half", &h, &st), FO_CANCELLED);
	CHECK(there(a));
	CHECK(count_entries(a) > 0 && count_entries(a) < 50);
	/* a mount point is not deleted (and nothing in it is touched) */
	{
		struct stat ds, ss;

		if (!stat("/dev", &ds) && !stat("/dev/shm", &ss) &&
		    ds.st_dev != ss.st_dev) {
			memset(&k, 0, sizeof(k));
			k.error_answer = FO_SKIP;
			CHECK_INT(fo_delete("/dev", "shm", &h, &st), FO_PARTLY);
			CHECK_INT(k.last_err, FO_E_MOUNT);
			CHECK(is_dir("/dev/shm"));
		} else {
			printf("SKIP: no mount point under /dev here\n");
			skips++;
		}
	}
	wipe(s);
	wipe(ext);
}

/* a tree deeper than the limit: reported, no crash, no endless run */
static void test_deep(void)
{
	char s[PATH_MAX], d[PATH_MAX], cur[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	int i;

	fresh(s, "dp-src");
	fresh(d, "dp-dst");
	p(cur, s, "t");
	mkd(cur);
	/* 150 levels of one letter: a path of 300 bytes */
	for (i = 0; i < 150; i++) {
		size_t n = strlen(cur);

		snprintf(cur + n, sizeof(cur) - n, "/d");
		mkd(cur);
	}
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	h = hooks_of(&k);
	CHECK_INT(fo_copy(s, "t", d, &h, &st), FO_PARTLY);
	CHECK(k.error_calls >= 1 && k.errs[0] == FO_E_DEEP);
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_size(s, "t", &st, &h), FO_PARTLY);
	CHECK(k.error_calls >= 1 && k.errs[0] == FO_E_DEEP);
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_delete(s, "t", &h, &st), FO_PARTLY);
	CHECK(k.error_calls >= 1 && k.errs[0] == FO_E_DEEP);
	/* what is under the limit goes; wipe() takes the rest */
	wipe(s);
	wipe(d);
}

/* ------------------------------------------------------------- size */

static void test_size(void)
{
	char s[PATH_MAX], a[PATH_MAX], b[PATH_MAX], ext[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;

	fresh(s, "sz-src");
	fresh(ext, "sz-ext");
	p(a, ext, "outside");
	big(a, 100000);
	p(a, s, "t");
	mkd(a);
	p(b, a, "one");
	big(b, 10000);
	p(b, a, "two");
	big(b, 4097);
	p(b, a, "sub");
	mkd(b);
	p(b, a, "sub/three");
	put(b, "123");
	p(b, a, "lnk");
	CHECK(!symlink(ext, b));
	{
		char tgt[PATH_MAX];

		p(tgt, ext, "outside");
		p(b, a, "lnk2");
		CHECK(!symlink(tgt, b));
	}
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_size(s, "t", &st, &h), FO_DONE);
	CHECK_INT(st.bytes, 10000 + 4097 + 3);
	CHECK_INT(st.files, 3);
	CHECK_INT(st.dirs, 2);
	CHECK_INT(st.links, 2);
	CHECK(st.used >= st.bytes);
	CHECK(k.calls > 0);
	CHECK_INT(k.max_done, 0);	/* a count has no measure */
	/* a single file */
	CHECK_INT(fo_size(s, "t/one", &st, &h), FO_PARTLY);
	CHECK_INT(fo_size(ext, "outside", &st, NULL), FO_DONE);
	CHECK_INT(st.bytes, 100000);
	CHECK_INT(st.files, 1);
	/* cancelled */
	memset(&k, 0, sizeof(k));
	k.cancel_after = 1;
	CHECK_INT(fo_size(s, "t", &st, &h), FO_CANCELLED);
	/* the walk stays on its file system: /dev holds /dev/shm (a mount) */
	{
		struct stat ds, ss;

		if (!stat("/dev", &ds) && !stat("/dev/shm", &ss) &&
		    ds.st_dev != ss.st_dev) {
			memset(&k, 0, sizeof(k));
			CHECK_INT(fo_size("/", "dev", &st, &h), FO_DONE);
			CHECK(st.other_fs >= 1);
			/* nothing of /dev/shm is in the count: put a big file
			 * there and count again */
			{
				char shm[PATH_MAX];
				struct fo_stats st2;

				snprintf(shm, sizeof(shm), "/dev/shm/x7files-size-%d",
					 (int)getpid());
				big(shm, 50000);
				CHECK_INT(fo_size("/", "dev", &st2, NULL),
					  FO_DONE);
				CHECK_INT(st2.bytes, st.bytes);
				unlink(shm);
			}
		} else {
			printf("SKIP: no mount point under /dev here\n");
			skips++;
		}
	}
	wipe(s);
	wipe(ext);
}

/* ------------------------------------------------ new folder, rename */

static void test_mkdir_rename(void)
{
	char s[PATH_MAX], a[PATH_MAX];
	struct stat sb;

	fresh(s, "mr-src");
	CHECK_INT(fo_mkdir(s, "new"), 0);
	p(a, s, "new");
	CHECK(!stat(a, &sb) && S_ISDIR(sb.st_mode));
	CHECK_INT(sb.st_mode & 0777, 0755);
	CHECK_INT(fo_mkdir(s, "new"), EEXIST);
	CHECK_INT(fo_mkdir(s, ""), EINVAL);
	CHECK_INT(fo_mkdir(s, "."), EINVAL);
	CHECK_INT(fo_mkdir(s, ".."), EINVAL);
	CHECK_INT(fo_mkdir(s, "a/b"), EINVAL);
	CHECK_INT(fo_mkdir(s, "a\nb"), EINVAL);
	{
		char ln[300];

		memset(ln, 'x', 256);
		ln[256] = 0;
		CHECK_INT(fo_mkdir(s, ln), ENAMETOOLONG);
		ln[255] = 0;
		CHECK_INT(fo_mkdir(s, ln), 0);
	}
	CHECK_INT(fo_mkdir("/nonexistent-x7", "x"), ENOENT);
	CHECK_INT(fo_mkdir(s, "$(touch PWNED)"), 0);
	p(a, s, "$(touch PWNED)");
	CHECK(is_dir(a));
	/* rename */
	p(a, s, "old");
	put(a, "o");
	CHECK_INT(fo_rename(s, "old", "renamed"), 0);
	CHECK(!there(a));
	p(a, s, "renamed");
	CHECK(!strcmp(get(a), "o"));
	p(a, s, "other");
	put(a, "other");
	CHECK_INT(fo_rename(s, "renamed", "other"), EEXIST);
	CHECK(!strcmp(get(a), "other"));
	CHECK_INT(fo_rename(s, "renamed", "new"), EEXIST);	/* a folder */
	CHECK_INT(fo_rename(s, "renamed", ""), EINVAL);
	CHECK_INT(fo_rename(s, "renamed", "."), EINVAL);
	CHECK_INT(fo_rename(s, "renamed", ".."), EINVAL);
	CHECK_INT(fo_rename(s, "renamed", "a/b"), EINVAL);
	CHECK_INT(fo_rename(s, "renamed", "x\ny"), EINVAL);
	CHECK_INT(fo_rename(s, "ghost", "x"), ENOENT);
	CHECK_INT(fo_rename(s, "..", "x"), EINVAL);
	CHECK_INT(fo_rename(s, "a/b", "x"), EINVAL);
	CHECK_INT(fo_rename("/nonexistent-x7", "a", "b"), ENOENT);
	/* to itself: nothing to do, no error (the file manager does not ask) */
	CHECK_INT(fo_rename(s, "renamed", "renamed"), 0);
	p(a, s, "renamed");
	CHECK(!strcmp(get(a), "o"));
	/* a link is renamed as a link */
	p(a, s, "ln");
	CHECK(!symlink("/nonexistent/x7", a));
	CHECK_INT(fo_rename(s, "ln", "ln2"), 0);
	p(a, s, "ln2");
	CHECK(is_link(a));
	CHECK(!there("PWNED"));
	wipe(s);
}

/* a name that differs in case only, on a file system that does not tell
 * them apart (FAT, exFAT): the two names are one file, and the rename is
 * allowed. Made with a hard link, which is the nearest a case sensitive
 * file system has: the rule asks for one inode and names equal but for
 * case, so the test shows both halves. */
static void test_rename_case(void)
{
	char s[PATH_MAX], a[PATH_MAX], b[PATH_MAX];

	fresh(s, "rc-src");
	p(a, s, "file");
	put(a, "f");
	p(b, s, "FILE");
	CHECK(!link(a, b));
	/* one inode, names that differ in case: allowed (rename of a link
	 * to the same inode does nothing, as POSIX says, and returns 0) */
	CHECK_INT(fo_rename(s, "file", "FILE"), 0);
	/* one inode, other names: refused */
	p(b, s, "other");
	CHECK(!link(a, b));
	CHECK_INT(fo_rename(s, "file", "other"), EEXIST);
	wipe(s);
}

/* a name that cannot be a name for the system: the error is the system's */
static void test_errors_reported(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;

	fresh(s, "er-src");
	fresh(d, "er-dst");
	p(a, s, "f");
	put(a, "f");
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	h = hooks_of(&k);
	/* the message is given the name of the item (relative to what was
	 * chosen), not the whole path */
	p(a, s, "tree");
	mkd(a);
	p(a, s, "tree/bad");
	CHECK(!mkfifo(a, 0600));
	CHECK_INT(fo_copy(s, "tree", d, &h, &st), FO_PARTLY);
	CHECK(!strcmp(k.last_path, "tree/bad"));
	CHECK_INT(st.errors, 1);
	wipe(s);
	wipe(d);
}

/* fsync() is counted (the test links with -Wl,--wrap=fsync) */
int __real_fsync(int fd);
int __wrap_fsync(int fd);
static int fsyncs;
static int fsync_fail;		/* 1: files fail, 2: folders fail */

int __wrap_fsync(int fd)
{
	struct stat sb;

	fsyncs++;
	if (fsync_fail && !fstat(fd, &sb) &&
	    !S_ISDIR(sb.st_mode) == (fsync_fail == 1)) {
		errno = EIO;
		return -1;
	}
	return __real_fsync(fd);
}

/* a process number that is surely not alive */
static pid_t dead_pid(void)
{
	pid_t c = fork();

	if (c == 0)
		_exit(0);
	waitpid(c, NULL, 0);
	return c;
}

/* ------------------------- leftovers of a killed copy, fsync, set-id bits */

static void test_stale_temp(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], n[128];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	pid_t dead = dead_pid();

	fresh(s, "st-src");
	fresh(d, "st-dst");
	p(a, s, "f");
	put(a, "data");
	/* what a killed copy left, and what is not ours or is alive */
	snprintf(n, sizeof(n), ".x7files-%ld-0.tmp", (long)dead);
	p(a, d, n);
	put(a, "half");
	snprintf(n, sizeof(n), ".x7files-%ld-7.tmp", (long)dead);
	p(a, d, n);
	CHECK(!symlink("/nowhere", a));
	snprintf(n, sizeof(n), ".x7files-%ld-3.tmp", (long)dead);
	p(a, d, n);
	mkd(a);					/* a folder is never removed */
	snprintf(n, sizeof(n), ".x7files-%ld-0.tmp", (long)getppid());
	p(a, d, n);
	put(a, "alive");			/* a live process's */
	snprintf(n, sizeof(n), ".x7files-%ld-99.tmp", (long)getpid());
	p(a, d, n);
	put(a, "mine");				/* this process's: under way */
	snprintf(n, sizeof(n), ".x7files-%ld-x.tmp", (long)dead);
	p(a, d, n);
	put(a, "n1");				/* not the pattern */
	snprintf(n, sizeof(n), ".x7files-%ld-1.txt", (long)dead);
	p(a, d, n);
	put(a, "n2");
	snprintf(n, sizeof(n), "x7files-%ld-1.tmp", (long)dead);
	p(a, d, n);
	put(a, "n3");
	p(a, d, ".x7files-0-1.tmp");
	put(a, "n4");
	p(a, d, ".x7files-notes.tmp");
	put(a, "n5");
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_copy(s, "f", d, &h, &st), FO_DONE);
	snprintf(n, sizeof(n), ".x7files-%ld-0.tmp", (long)dead);
	p(a, d, n);
	CHECK(!there(a));
	snprintf(n, sizeof(n), ".x7files-%ld-7.tmp", (long)dead);
	p(a, d, n);
	CHECK(!there(a));
	snprintf(n, sizeof(n), ".x7files-%ld-3.tmp", (long)dead);
	p(a, d, n);
	CHECK(is_dir(a));
	snprintf(n, sizeof(n), ".x7files-%ld-0.tmp", (long)getppid());
	p(a, d, n);
	CHECK(there(a));
	snprintf(n, sizeof(n), ".x7files-%ld-99.tmp", (long)getpid());
	p(a, d, n);
	CHECK(there(a));
	snprintf(n, sizeof(n), ".x7files-%ld-x.tmp", (long)dead);
	p(a, d, n);
	CHECK(there(a));
	snprintf(n, sizeof(n), ".x7files-%ld-1.txt", (long)dead);
	p(a, d, n);
	CHECK(there(a));
	snprintf(n, sizeof(n), "x7files-%ld-1.tmp", (long)dead);
	p(a, d, n);
	CHECK(there(a));
	p(a, d, ".x7files-0-1.tmp");
	CHECK(there(a));
	p(a, d, ".x7files-notes.tmp");
	CHECK(there(a));
	p(a, d, "f");
	CHECK(!strcmp(get(a), "data"));

	/* a folder merged into is cleaned too */
	p(a, s, "tree");
	mkd(a);
	p(a, s, "tree/g");
	put(a, "g");
	p(a, d, "tree");
	mkd(a);
	snprintf(n, sizeof(n), "tree/.x7files-%ld-5.tmp", (long)dead);
	p(a, d, n);
	put(a, "half");
	k.exists_answer = FO_REPLACE;
	CHECK_INT(fo_copy(s, "tree", d, &h, &st), FO_DONE);
	CHECK(!there(a));
	p(a, d, "tree/g");
	CHECK(!strcmp(get(a), "g"));
	wipe(s);
	wipe(d);
}

static void test_replace_fsync(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	int before;

	fresh(s, "fs-src");
	fresh(d, "fs-dst");
	p(a, s, "f");
	put(a, "new");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_REPLACE;
	h = hooks_of(&k);
	/* a new small file: no write-out of its own */
	before = fsyncs;
	CHECK_INT(fo_copy(s, "f", d, &h, &st), FO_DONE);
	CHECK_INT(fsyncs - before, 0);
	/* the same name over the old one: written out before the rename */
	p(a, s, "f");
	put(a, "newer");
	before = fsyncs;
	CHECK_INT(fo_copy(s, "f", d, &h, &st), FO_DONE);
	CHECK(fsyncs - before >= 1);
	p(a, d, "f");
	CHECK(!strcmp(get(a), "newer"));
	wipe(s);
	wipe(d);
}

/* a move by copy takes the source away only when every file and folder of
 * the copy is known to be on the card */
static void test_move_fsync(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	int before, what;

	for (what = 0; what < 3; what++) {
		fresh(s, "mf-src");
		fresh(d, "mf-dst");
		/* a folder merged into: a copy and a delete */
		p(a, s, "dir");
		mkd(a);
		p(a, s, "dir/x");
		put(a, "x");
		p(a, s, "dir/y");
		put(a, "y");
		p(a, s, "dir/sub");
		mkd(a);
		p(a, s, "dir/sub/z");
		put(a, "z");
		p(a, d, "dir");
		mkd(a);
		memset(&k, 0, sizeof(k));
		k.exists_answer = FO_REPLACE;
		k.error_answer = FO_SKIP;
		h = hooks_of(&k);
		before = fsyncs;
		fsync_fail = what;
		if (!what) {
			CHECK_INT(fo_move(s, "dir", d, &h, &st), FO_DONE);
			/* 3 files, "sub", "dir" and the destination */
			CHECK(fsyncs - before >= 6);
			p(a, s, "dir");
			CHECK(!there(a));
		} else {
			CHECK_INT(fo_move(s, "dir", d, &h, &st), FO_PARTLY);
			CHECK_INT(k.last_err, EIO);
			p(b, s, "dir/x");
			CHECK(!strcmp(get(b), "x"));
			p(b, s, "dir/sub/z");
			CHECK(!strcmp(get(b), "z"));
		}
		fsync_fail = 0;
		CHECK_INT(leftovers(d), 0);
		wipe(s);
		wipe(d);
	}
}

static void test_setid_bits(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	struct stat sb;

	fresh(s, "sid-src");
	fresh(d, "sid-dst");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_REPLACE;
	h = hooks_of(&k);
	p(a, s, "su");
	put(a, "#!/bin/sh\n");
	CHECK(!chmod(a, 06755));
	p(a, s, "usr");
	put(a, "x");
	CHECK(!chmod(a, 04711));
	p(a, s, "grp");
	put(a, "x");
	CHECK(!chmod(a, 02750));
	p(a, s, "plain");
	put(a, "x");
	CHECK(!chmod(a, 0640));
	CHECK_INT(fo_copy(s, "su", d, &h, &st), FO_DONE);
	CHECK_INT(fo_copy(s, "usr", d, &h, &st), FO_DONE);
	CHECK_INT(fo_copy(s, "grp", d, &h, &st), FO_DONE);
	CHECK_INT(fo_copy(s, "plain", d, &h, &st), FO_DONE);
	p(a, d, "su");
	CHECK(!stat(a, &sb) && (sb.st_mode & 07777) == 0755);
	p(a, d, "usr");
	CHECK(!stat(a, &sb) && (sb.st_mode & 07777) == 0711);
	p(a, d, "grp");
	CHECK(!stat(a, &sb) && (sb.st_mode & 07777) == 0750);
	p(a, d, "plain");
	CHECK(!stat(a, &sb) && (sb.st_mode & 07777) == 0640);
	/* the original is as it was (a copy changes nothing there) */
	p(a, s, "su");
	CHECK(!stat(a, &sb) && (sb.st_mode & 07777) == 06755);
	/* a move by copy (another file system) drops them too */
	if (OTHER[0]) {
		char od[PATH_MAX];

		p(od, OTHER, "sid-move");
		wipe(od);
		mkd(od);
		CHECK_INT(fo_move(s, "usr", od, &h, &st), FO_DONE);
		p(a, od, "usr");
		CHECK(!stat(a, &sb) && (sb.st_mode & 07777) == 0711);
		wipe(od);
	}
	wipe(s);
	wipe(d);
}

/* one action over many names looks at the destination once (its dead
 * copies' leftovers), not once for every name; outside a batch every copy
 * still looks */
static void test_clean_once(void)
{
	char s[PATH_MAX], d[PATH_MAX], d2[PATH_MAX], a[PATH_MAX], n[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	pid_t dead = dead_pid();
	int i, before;

	fresh(s, "co-src");
	fresh(d, "co-dst");
	fresh(d2, "co-dst2");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_REPLACE;
	h = hooks_of(&k);
	/* a big destination folder (2000 names) and 60 files to copy */
	for (i = 0; i < 2000; i++) {
		snprintf(n, sizeof(n), "old%04d", i);
		p(a, d, n);
		put(a, "o");
	}
	for (i = 0; i < 60; i++) {
		snprintf(n, sizeof(n), "f%02d", i);
		p(a, s, n);
		put(a, "x");
	}
	snprintf(n, sizeof(n), ".x7files-%ld-4.tmp", (long)dead);
	p(a, d, n);
	put(a, "half");

	/* outside a batch: a look before every copy, as it was */
	before = fo_clean_scans();
	for (i = 0; i < 10; i++) {
		snprintf(n, sizeof(n), "f%02d", i);
		CHECK_INT(fo_copy(s, n, d, &h, &st), FO_DONE);
	}
	CHECK_INT(fo_clean_scans() - before, 10);
	CHECK(!there(a));		/* the leftover went at the first */

	/* in a batch: one look, for 50 names, and all of them copied */
	snprintf(n, sizeof(n), ".x7files-%ld-5.tmp", (long)dead);
	p(a, d, n);
	put(a, "half");
	before = fo_clean_scans();
	fo_batch(1);
	for (i = 10; i < 60; i++) {
		snprintf(n, sizeof(n), "f%02d", i);
		CHECK_INT(fo_copy(s, n, d, &h, &st), FO_DONE);
	}
	CHECK_INT(fo_clean_scans() - before, 1);
	CHECK(!there(a));		/* ... and it was cleaned all the same */
	/* the same folder again in the batch: no new look */
	snprintf(n, sizeof(n), "f%02d", 0);
	CHECK_INT(fo_copy(s, n, d, &h, &st), FO_DONE);
	CHECK_INT(fo_clean_scans() - before, 1);
	/* another destination in the same batch: one look more, once */
	for (i = 0; i < 5; i++) {
		snprintf(n, sizeof(n), "f%02d", i);
		CHECK_INT(fo_copy(s, n, d2, &h, &st), FO_DONE);
	}
	CHECK_INT(fo_clean_scans() - before, 2);
	/* the next action looks again */
	fo_batch(0);
	fo_batch(1);
	snprintf(n, sizeof(n), "f%02d", 0);
	CHECK_INT(fo_copy(s, n, d2, &h, &st), FO_DONE);
	CHECK_INT(fo_clean_scans() - before, 3);
	fo_batch(0);
	/* and out of the batch every copy looks again */
	CHECK_INT(fo_copy(s, n, d2, &h, &st), FO_DONE);
	CHECK_INT(fo_clean_scans() - before, 4);
	for (i = 0; i < 60; i++) {
		snprintf(n, sizeof(n), "f%02d", i);
		p(a, d, n);
		CHECK(there(a));
	}
	wipe(s);
	wipe(d);
	wipe(d2);
}

/* a folder on a read-only file system (the hook says it for the one folder
 * and all under it): every write is refused at once, with one error, and
 * reading from it is as before */
static char ro_dir[PATH_MAX];

static int ro_test(int fd)
{
	char self[48], here[PATH_MAX];
	ssize_t n;
	size_t l = strlen(ro_dir);

	snprintf(self, sizeof(self), "/proc/self/fd/%d", fd);
	n = readlink(self, here, sizeof(here) - 1);
	if (n < 0)
		return 0;
	here[n] = 0;
	return !strncmp(here, ro_dir, l) && (here[l] == 0 || here[l] == '/');
}

static void test_readonly(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	int i;

	fresh(s, "ro-src");
	fresh(d, "ro-dst");
	CHECK(realpath(d, ro_dir) != NULL);
	p(a, s, "f");
	put(a, "data");
	/* a tree of 40 files to delete there */
	p(a, d, "tree");
	mkd(a);
	for (i = 0; i < 40; i++) {
		char nm[32];

		snprintf(nm, sizeof(nm), "tree/n%02d", i);
		p(a, d, nm);
		put(a, "x");
	}
	p(a, d, "old");
	put(a, "old");

	CHECK_INT(fo_fs_readonly(d), 0);
	fo_fs_readonly_hook(ro_test);
	CHECK_INT(fo_fs_readonly(d), 1);
	CHECK_INT(fo_fs_readonly(s), 0);

	/* delete: one error for the tree, nothing removed (not 40 asks) */
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_delete(d, "tree", &h, &st), FO_PARTLY);
	CHECK_INT(k.error_calls, 1);
	CHECK_INT(k.last_err, FO_E_RDONLY);
	p(a, d, "tree/n00");
	CHECK(there(a));
	/* copy into it */
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_copy(s, "f", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.error_calls, 1);
	CHECK_INT(k.last_err, FO_E_RDONLY);
	p(a, d, "f");
	CHECK(!there(a));
	/* move into it, and out of it: the source stays */
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_move(s, "f", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.error_calls, 1);
	CHECK_INT(k.last_err, FO_E_RDONLY);
	p(a, s, "f");
	CHECK(there(a));
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_move(d, "old", s, &h, &st), FO_PARTLY);
	CHECK_INT(k.error_calls, 1);
	CHECK_INT(k.last_err, FO_E_RDONLY);
	p(a, d, "old");
	CHECK(there(a));
	p(a, s, "old");
	CHECK(!there(a));
	/* new folder, rename */
	CHECK_INT(fo_mkdir(d, "newdir"), FO_E_RDONLY);
	p(a, d, "newdir");
	CHECK(!there(a));
	CHECK_INT(fo_rename(d, "old", "older"), FO_E_RDONLY);
	p(a, d, "old");
	p(b, d, "older");
	CHECK(there(a) && !there(b));
	/* reading is as before: a copy out of it */
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_copy(d, "old", s, &h, &st), FO_DONE);
	p(a, s, "old");
	CHECK(there(a));
	CHECK_INT(k.error_calls, 0);

	/* the real one again: it is all as before */
	fo_fs_readonly_hook(NULL);
	CHECK_INT(fo_fs_readonly(d), 0);
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_delete(d, "tree", &h, &st), FO_DONE);
	CHECK_INT(fo_mkdir(d, "newdir"), 0);
	CHECK_INT(fo_rename(d, "old", "older"), 0);
	/* a folder nobody can open is not "read-only" (the write says) */
	CHECK_INT(fo_fs_readonly("/nonexistent-x7"), 0);
	wipe(s);
	wipe(d);
}

/* ----------------------------------------- the running system (M2) */

/* a mount table in which the device of T is one mount, "mp" of type
 * "fst" (and a decoy line of another device) */
static void mi_set(const char *mp, const char *fst)
{
	struct stat sb;
	char path[PATH_MAX], text[1024];

	if (stat(T, &sb)) {
		perror(T);
		exit(2);
	}
	snprintf(text, sizeof(text),
		 "20 1 0:%u / /decoy rw - ext4 /dev/x rw\n"
		 "36 1 %u:%u / %s rw,relatime shared:1 - %s src rw\n",
		 minor(sb.st_dev) + 1000, major(sb.st_dev), minor(sb.st_dev),
		 mp, fst);
	p(path, T, "mountinfo");
	put(path, text);
	fo_fs_mountinfo(path);
}

/* the same with the mount's own options field (rw or ro, ...) */
static void mi_opts(const char *mp, const char *fst, const char *opts)
{
	struct stat sb;
	char path[PATH_MAX], text[1024];

	if (stat(T, &sb)) {
		perror(T);
		exit(2);
	}
	snprintf(text, sizeof(text),
		 "20 1 0:%u / /decoy rw - ext4 /dev/x rw\n"
		 "36 1 %u:%u / %s %s shared:1 - %s src rw\n",
		 minor(sb.st_dev) + 1000, major(sb.st_dev), minor(sb.st_dev),
		 mp, opts, fst);
	p(path, T, "mountinfo");
	put(path, text);
	fo_fs_mountinfo(path);
}

/* The table the other tests run under: the work folder, the other file
 * system and /dev are plain mounts of stored files, whatever this host
 * calls them (a devtmpfs and a tmpfs would be the running system, and
 * the tests of "another file system" walk through both). */
static void mi_base(void)
{
	const char *devs[3] = { T, OTHER[0] ? OTHER : NULL, "/dev" };
	char path[PATH_MAX], text[2048] = "";
	struct stat sb;
	int i;

	for (i = 0; i < 3; i++) {
		char line[128];

		if (!devs[i] || stat(devs[i], &sb))
			continue;
		snprintf(line, sizeof(line), "%d 1 %u:%u / /base%d rw - ext4 x rw\n",
			 40 + i, major(sb.st_dev), minor(sb.st_dev), i);
		strncat(text, line, sizeof(text) - strlen(text) - 1);
	}
	p(path, T, "mountinfo");
	put(path, text);
	fo_fs_mountinfo(path);
}

/* a mount table with a decoy device only: the folder's device is missing */
static void mi_missing(void)
{
	struct stat sb;
	char path[PATH_MAX], text[256];

	if (stat(T, &sb)) {
		perror(T);
		exit(2);
	}
	snprintf(text, sizeof(text),
		 "20 1 0:%u / /decoy rw - ext4 /dev/x rw\n",
		 minor(sb.st_dev) + 1000);
	p(path, T, "mountinfo");
	put(path, text);
	fo_fs_mountinfo(path);
}

/* No mount table entry for the folder's device (and a table that cannot be
 * read at all): the fstatvfs fallback still tells a read-only file system,
 * so a move refuses FO_E_RDONLY before any copy or REPLACE and leaves the
 * destination as it was. */
static void test_readonly_fallback(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	int ro;

	fresh(s, "rofb-src");
	fresh(d, "rofb-dst");
	p(a, s, "f");
	put(a, "new");
	p(b, d, "f");
	put(b, "old");
	x7_test_statfs_ro(1);
	mi_missing();
	ro = 0;
	CHECK_INT(fo_fs_kind_ro(d, &ro), FO_FS_NORMAL);
	CHECK_INT(ro, 1);
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_REPLACE;
	h = hooks_of(&k);
	CHECK_INT(fo_move(s, "f", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_RDONLY);
	CHECK_INT(k.error_calls, 1);
	CHECK_INT(k.exists_calls, 0);	/* the would-be REPLACE was not asked */
	p(a, s, "f");
	CHECK(there(a));
	p(b, d, "f");
	CHECK(!strcmp(get(b), "old"));
	CHECK_INT(count_entries(d), 1);
	/* the same when the table cannot be read at all */
	fo_fs_mountinfo("/no/such/mountinfo");
	memset(&k, 0, sizeof(k));
	k.exists_answer = FO_REPLACE;
	h = hooks_of(&k);
	CHECK_INT(fo_move(s, "f", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_RDONLY);
	CHECK_INT(k.error_calls, 1);
	CHECK_INT(k.exists_calls, 0);
	p(a, s, "f");
	CHECK(there(a));
	p(b, d, "f");
	CHECK(!strcmp(get(b), "old"));
	CHECK_INT(count_entries(d), 1);
	x7_test_statfs_ro(0);
	mi_base();
	wipe(s);
	wipe(d);
}

/* the same device twice, as two mounts */
static void mi_set2(const char *mp1, const char *f1, const char *mp2,
		    const char *f2)
{
	struct stat sb;
	char path[PATH_MAX], text[1024];

	if (stat(T, &sb)) {
		perror(T);
		exit(2);
	}
	snprintf(text, sizeof(text),
		 "36 1 %u:%u / %s rw - %s src rw\n"
		 "37 1 %u:%u /sub %s rw - %s src rw\n",
		 major(sb.st_dev), minor(sb.st_dev), mp1, f1,
		 major(sb.st_dev), minor(sb.st_dev), mp2, f2);
	p(path, T, "mountinfo");
	put(path, text);
	fo_fs_mountinfo(path);
}

static void test_fs_kind(void)
{
	static const char *const live[] = { "proc", "sysfs", "devtmpfs",
		"devpts", "configfs", "debugfs", "tracefs", "securityfs",
		"cgroup", "cgroup2", NULL };
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX], b[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	struct statfs sf;
	int i, kind_tmp;
	unsigned long sc;

	/* by the mount table, whatever the folder is called */
	for (i = 0; live[i]; i++) {
		mi_set("/somewhere", live[i]);
		CHECK_INT(fo_fs_kind(T), FO_FS_SYSTEM);
	}
	mi_set("/run", "tmpfs");
	CHECK_INT(fo_fs_kind(T), FO_FS_SYSTEM);
	mi_set("/run/lock", "tmpfs");
	CHECK_INT(fo_fs_kind(T), FO_FS_SYSTEM);
	mi_set("/tmp", "tmpfs");
	CHECK_INT(fo_fs_kind(T), FO_FS_NORMAL);
	mi_set("/dev/shm", "tmpfs");
	CHECK_INT(fo_fs_kind(T), FO_FS_NORMAL);
	mi_set("/runner", "tmpfs");
	CHECK_INT(fo_fs_kind(T), FO_FS_NORMAL);
	mi_set("/boot", "vfat");
	CHECK_INT(fo_fs_kind(T), FO_FS_BOOT);
	mi_set("/\\057boot", "vfat");		/* an escaped slash */
	CHECK_INT(fo_fs_kind(T), FO_FS_NORMAL);
	mi_set("\\057boot", "vfat");
	CHECK_INT(fo_fs_kind(T), FO_FS_BOOT);
	mi_set("/boot2", "vfat");
	CHECK_INT(fo_fs_kind(T), FO_FS_NORMAL);
	mi_set("/share", "ext4");
	CHECK_INT(fo_fs_kind(T), FO_FS_NORMAL);
	/* one device mounted twice: the worse of them */
	mi_set2("/share", "ext4", "/boot", "vfat");
	CHECK_INT(fo_fs_kind(T), FO_FS_BOOT);
	mi_set2("/share", "ext4", "/run", "tmpfs");
	CHECK_INT(fo_fs_kind(T), FO_FS_SYSTEM);
	/* a folder that is not there cannot be told: closed */
	CHECK_INT(fo_fs_kind("/no/such/folder"), FO_FS_SYSTEM);
	CHECK_INT(fo_fs_kind_at(T, "a/b"), FO_FS_SYSTEM);
	CHECK_INT(fo_fs_kind_at(T, ""), FO_FS_SYSTEM);

	/* every write is refused on the running system, and nothing moves */
	fresh(s, "fk-src");
	fresh(d, "fk-dst");
	p(a, s, "f");
	put(a, "data");
	p(a, s, "tree");
	mkd(a);
	p(a, s, "tree/x");
	put(a, "x");
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	k.exists_answer = FO_REPLACE;
	h = hooks_of(&k);
	mi_set("/run", "tmpfs");
	CHECK_INT(fo_delete(s, "f", &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_SYSFS);
	p(a, s, "f");
	CHECK(there(a));
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_delete(s, "tree", &h, &st), FO_PARTLY);
	p(a, s, "tree/x");
	CHECK(there(a));
	/* a source of the running system is no source, and no destination */
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_copy(s, "f", d, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_SYSFS);
	CHECK_INT(count_entries(d), 0);
	CHECK_INT(fo_copy(s, "tree", d, &h, &st), FO_PARTLY);
	CHECK_INT(count_entries(d), 0);
	CHECK_INT(fo_move(s, "f", d, &h, &st), FO_PARTLY);
	p(a, s, "f");
	CHECK(there(a));
	CHECK_INT(count_entries(d), 0);
	CHECK_INT(fo_rename(s, "f", "g"), FO_E_SYSFS);
	p(a, s, "g");
	CHECK(!there(a));
	CHECK_INT(fo_mkdir(s, "newdir"), FO_E_SYSFS);
	p(a, s, "newdir");
	CHECK(!there(a));
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	memset(&st, 0, sizeof(st));
	CHECK_INT(fo_size(s, "tree", &st, &h), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_SYSFS);
	CHECK_INT(st.files, 0);

	/* the boot partition: allowed (the program asks before) */
	mi_set("/boot", "vfat");
	CHECK_INT(fo_mkdir(s, "newdir"), 0);
	CHECK_INT(fo_rename(s, "newdir", "g"), 0);
	memset(&k, 0, sizeof(k));
	h = hooks_of(&k);
	CHECK_INT(fo_copy(s, "f", d, &h, &st), FO_DONE);
	p(a, d, "f");
	CHECK(there(a));
	CHECK_INT(fo_delete(d, "f", &h, &st), FO_DONE);
	p(a, d, "f");
	CHECK(!there(a));
	/* stored files: all of it */
	mi_set("/share", "ext4");
	CHECK_INT(fo_move(s, "f", d, &h, &st), FO_DONE);
	p(a, d, "f");
	CHECK(there(a));

	/* the real system: by the file system's own magic, with no table
	 * or a wrong one - /proc is never files */
	fo_fs_mountinfo("/no/such/mountinfo");
	sc = x7_test_statfs_calls;
	CHECK_INT(fo_fs_kind("/proc"), FO_FS_SYSTEM);
	CHECK(x7_test_statfs_calls > sc);	/* the fallback asks fstatfs */
	CHECK_INT(fo_fs_kind_at("/", "proc"), FO_FS_SYSTEM);
	if (is_dir("/sys") && !statfs("/sys", &sf))
		CHECK_INT(fo_fs_kind("/sys"), FO_FS_SYSTEM);
	/* a folder of stored files with no table to read: stored files,
	 * unless it is a tmpfs (which cannot be told from /run then) */
	kind_tmp = !statfs(T, &sf) && ((unsigned long)sf.f_type == 0x01021994UL);
	CHECK_INT(fo_fs_kind(T), kind_tmp ? FO_FS_SYSTEM : FO_FS_NORMAL);
	fo_fs_mountinfo(NULL);
	mi_set("/share", "ext4");
	/* a copy of /proc from the root is refused whatever the table says */
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	h = hooks_of(&k);
	fresh(b, "fk-proc");
	CHECK_INT(fo_copy("/", "proc", b, &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_SYSFS);
	CHECK_INT(count_entries(b), 0);
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	memset(&st, 0, sizeof(st));
	CHECK_INT(fo_size("/", "proc", &st, &h), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_SYSFS);
	CHECK_INT(st.files + st.dirs, 0);
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_move("/", "proc", b, &h, &st), FO_PARTLY);
	CHECK_INT(count_entries(b), 0);
	/* and out of a file of /proc */
	CHECK_INT(fo_copy("/proc/self", "status", b, &h, &st), FO_PARTLY);
	CHECK_INT(count_entries(b), 0);
	CHECK_INT(fo_mkdir("/proc/self", "x"), FO_E_SYSFS);
	CHECK_INT(fo_rename("/proc/self", "status", "x"), FO_E_SYSFS);
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	CHECK_INT(fo_delete("/proc/self", "status", &h, &st), FO_PARTLY);
	CHECK_INT(k.last_err, FO_E_SYSFS);
	mi_base();
	wipe(s);
	wipe(d);
	wipe(b);
}

/* the same with the mount's own options field and the superblock options
 * (after " - ") */
static void mi_super(const char *mp, const char *fst, const char *mopts,
		     const char *sopts)
{
	struct stat sb;
	char path[PATH_MAX], text[1024];

	if (stat(T, &sb)) {
		perror(T);
		exit(2);
	}
	snprintf(text, sizeof(text),
		 "20 1 0:%u / /decoy rw - ext4 /dev/x rw\n"
		 "36 1 %u:%u / %s %s shared:1 - %s src %s\n",
		 minor(sb.st_dev) + 1000, major(sb.st_dev), minor(sb.st_dev),
		 mp, mopts, fst, sopts);
	p(path, T, "mountinfo");
	put(path, text);
	fo_fs_mountinfo(path);
}

/* the names of one folder: the folder and the mount table are looked at
 * once, not once per name, and the worst kind of all of them is told */
static void test_fs_kind_names(void)
{
	char s[PATH_MAX], a[PATH_MAX];
	char names[64][16];
	const char *list[64];
	static const char *gone[] = { "no-such-name" };
	static const char *bad[] = { "a/b" };
	static const char *none[] = { "" };
	static const char *nil[] = { NULL };
	int i, before, ro;
	unsigned long sc;

	fresh(s, "fk-names");
	for (i = 0; i < 64; i++) {
		snprintf(names[i], sizeof(names[i]), "n%02d", i);
		list[i] = names[i];
		p(a, s, names[i]);
		put(a, "x");
	}
	/* 64 files on a plain mount: one reading of the mount table, no
	 * statfs/statvfs */
	mi_set("/share", "ext4");
	before = fo_mount_scans();
	sc = x7_test_statfs_calls;
	CHECK_INT(fo_fs_kind_names(s, list, 64), FO_FS_NORMAL);
	CHECK_INT(fo_mount_scans() - before, 1);
	CHECK_INT(x7_test_statfs_calls - sc, 0);
	/* the boot partition: told as boot, the table still read once */
	mi_set("/boot", "vfat");
	before = fo_mount_scans();
	sc = x7_test_statfs_calls;
	CHECK_INT(fo_fs_kind_names(s, list, 64), FO_FS_BOOT);
	CHECK_INT(fo_mount_scans() - before, 1);
	CHECK_INT(x7_test_statfs_calls - sc, 0);
	/* the folder itself on the running system: refused, one reading */
	mi_set("/run", "tmpfs");
	before = fo_mount_scans();
	CHECK_INT(fo_fs_kind_names(s, list, 64), FO_FS_SYSTEM);
	CHECK_INT(fo_mount_scans() - before, 1);
	/* the kind and the read-only flag together: the mount's ro option
	 * in the table, no statfs/statvfs */
	mi_opts("/boot", "vfat", "rw,relatime");
	sc = x7_test_statfs_calls;
	ro = -1;
	CHECK_INT(fo_fs_kind_ro(s, &ro), FO_FS_BOOT);
	CHECK_INT(ro, 0);
	CHECK_INT(fo_fs_readonly(s), 0);
	CHECK_INT(x7_test_statfs_calls - sc, 0);
	mi_opts("/boot", "vfat", "ro,relatime");
	sc = x7_test_statfs_calls;
	ro = -1;
	CHECK_INT(fo_fs_kind_ro(s, &ro), FO_FS_BOOT);
	CHECK_INT(ro, 1);
	CHECK_INT(fo_fs_readonly(s), 1);
	CHECK_INT(x7_test_statfs_calls - sc, 0);
	/* the longest mount point above the folder is the one that counts;
	 * a mount point that is the folder itself is the folder's own */
	mi_opts(s, "ext4", "ro");
	CHECK_INT(fo_fs_kind_names(s, list, 64), FO_FS_NORMAL);
	CHECK_INT(fo_fs_readonly(s), 1);
	mi_opts("/share", "ext4", "rw");
	CHECK_INT(fo_fs_readonly(s), 0);
	/* gone names are nothing (the folder's own file system counts); a
	 * name that is not one plain name, or cannot be looked at, fails
	 * closed */
	CHECK_INT(fo_fs_kind_names(s, gone, 1), FO_FS_NORMAL);
	CHECK_INT(fo_fs_kind_names(s, bad, 1), FO_FS_SYSTEM);
	CHECK_INT(fo_fs_kind_names(s, none, 1), FO_FS_SYSTEM);
	CHECK_INT(fo_fs_kind_names(s, nil, 1), FO_FS_SYSTEM);
	CHECK_INT(fo_fs_kind_names(s, list, 0), FO_FS_NORMAL);
	CHECK_INT(fo_fs_kind_names("/no/such/folder", list, 64),
		  FO_FS_SYSTEM);
	/* the superblock's read-only option counts too (errors=remount-ro
	 * sets ro there while the mount's own field stays rw) */
	mi_super("/", "exfat", "rw,noatime", "ro,errors=remount-ro");
	CHECK_INT(fo_fs_kind_ro(s, &ro), FO_FS_NORMAL);
	CHECK_INT(ro, 1);
	CHECK_INT(fo_fs_readonly(s), 1);
	mi_super("/", "exfat", "rw,noatime", "rw,relatime");
	CHECK_INT(fo_fs_kind_ro(s, &ro), FO_FS_NORMAL);
	CHECK_INT(ro, 0);
	CHECK_INT(fo_fs_readonly(s), 0);
	mi_super("/", "exfat", "ro,noatime", "rw,relatime");
	CHECK_INT(fo_fs_readonly(s), 1);
	/* a mount-point child inside the folder: its own file system is
	 * looked at, not just the folder's */
	{
		const char *kid[1];
		struct stat rs, ds;

		kid[0] = "proc";
		CHECK_INT(fo_fs_kind_names("/", kid, 1), FO_FS_SYSTEM);
		if (is_dir("/dev") && !stat("/", &rs) &&
		    !stat("/dev", &ds) && rs.st_dev != ds.st_dev) {
			char text[1024];

			snprintf(text, sizeof(text),
				 "20 1 0:%u / /decoy rw - ext4 /dev/x rw\n"
				 "36 1 %u:%u / / rw,relatime shared:1 - ext4 src rw\n"
				 "37 1 %u:%u / /boot rw,relatime shared:2 - vfat src rw\n",
				 minor(rs.st_dev) + 1000, major(rs.st_dev),
				 minor(rs.st_dev), major(ds.st_dev),
				 minor(ds.st_dev));
			p(a, T, "mountinfo");
			put(a, text);
			fo_fs_mountinfo(a);
			kid[0] = "dev";
			CHECK_INT(fo_fs_kind_names("/", kid, 1), FO_FS_BOOT);
		}
	}
	wipe(s);
	mi_base();
}

/* one look at the mount table per folder for the operations, not two:
 * mkdir, rename, delete one; move and copy source and destination (2) */
static void test_mount_reads_once(void)
{
	char s[PATH_MAX], d[PATH_MAX], a[PATH_MAX];
	struct fo_stats st;
	struct hk k;
	struct fo_hooks h;
	int before;

	fresh(s, "mr-src");
	fresh(d, "mr-dst");
	mi_set("/share", "ext4");
	memset(&k, 0, sizeof(k));
	k.error_answer = FO_SKIP;
	k.exists_answer = FO_REPLACE;
	h = hooks_of(&k);
	p(a, s, "f");
	put(a, "x");
	before = fo_mount_scans();
	CHECK_INT(fo_mkdir(s, "sub"), 0);
	CHECK_INT(fo_mount_scans() - before, 1);
	before = fo_mount_scans();
	CHECK_INT(fo_rename(s, "sub", "sub2"), 0);
	CHECK_INT(fo_mount_scans() - before, 1);
	before = fo_mount_scans();
	CHECK_INT(fo_delete(s, "sub2", &h, &st), FO_DONE);
	CHECK_INT(fo_mount_scans() - before, 1);
	before = fo_mount_scans();
	CHECK_INT(fo_delete(s, "f", &h, &st), FO_DONE);
	CHECK_INT(fo_mount_scans() - before, 1);
	p(a, s, "g");
	put(a, "y");
	before = fo_mount_scans();
	CHECK_INT(fo_move(s, "g", d, &h, &st), FO_DONE);
	CHECK_INT(fo_mount_scans() - before, 2);
	p(a, s, "h");
	put(a, "z");
	before = fo_mount_scans();
	CHECK_INT(fo_copy(s, "h", d, &h, &st), FO_DONE);
	CHECK_INT(fo_mount_scans() - before, 2);
	wipe(s);
	wipe(d);
	mi_base();
}

int main(int argc, char **argv)
{
	struct stat ds, ss;

	if (argc < 2) {
		fprintf(stderr, "usage: test_fileops WORKDIR\n");
		return 2;
	}
	snprintf(T, sizeof(T), "%s", argv[1]);
	mkd(T);
	/* a second file system: /dev/shm, when it is another device than
	 * the work folder */
	OTHER[0] = 0;
	if (!stat(T, &ds) && !stat("/dev/shm", &ss) && ds.st_dev != ss.st_dev &&
	    !access("/dev/shm", W_OK))
		snprintf(OTHER, sizeof(OTHER), "%s", "/dev/shm");
	umask(022);
	mi_base();
	test_names();
	test_within();
	test_copy_file();
	test_copy_names();
	test_copy_tree();
	test_copy_conflicts();
	test_copy_into_self();
	test_merge_into_source();
	test_move();
	test_move_across();
	test_copy_fails();
	test_delete();
	test_deep();
	test_size();
	test_mkdir_rename();
	test_rename_case();
	test_errors_reported();
	test_fs_kind();
	mi_base();
	test_fs_kind_names();
	test_mount_reads_once();
	test_stale_temp();
	test_replace_fsync();
	test_move_fsync();
	test_setid_bits();
	test_readonly();
	test_readonly_fallback();
	test_clean_once();
	{
		char c[PATH_MAX];

		p(c, T, "mountinfo");
		unlink(c);
		fo_fs_mountinfo(NULL);
	}
	if (OTHER[0]) {
		char c[PATH_MAX];

		p(c, OTHER, "ma-dst");
		wipe(c);
	}
	printf("fileops: %d checks, %d failed, %d skipped\n", checks, fails,
	       skips);
	return fails ? 1 : 0;
}
