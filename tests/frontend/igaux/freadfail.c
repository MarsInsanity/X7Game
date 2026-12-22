// SPDX-License-Identifier: GPL-3.0-or-later
/* freadfail - LD_PRELOAD for the test build: a file the card does not give.
 * Each names the file by the end of its path:
 *   X7T_FREAD_FAIL   fread() fails, with the stream's error flag set, after
 *                    $X7T_FREAD_GOOD bytes (0) were read
 *   X7T_FOPEN_FAIL   fopen() fails with EIO
 *   X7T_LSTAT_FAIL   lstat() fails with EIO
 *   X7T_OPEN_FAIL    open() fails with EIO
 *   X7T_UNLINK_FAIL  unlink() fails with EIO
 * Two limits, so that a test does not depend on how many times the program
 * reads the file before the moment it is about:
 *   X7T_FAIL_AFTER   a path: nothing fails until that file exists (a
 *                    snapshot the script takes: "s<name>")
 *   X7T_FAIL_TIMES   only the first N failures happen (0: all of them)
 * Every failure made is a line "x7t: <call> fails: <end>" on stderr. */
/* a fortified fcntl.h defines open() itself */
#undef _FORTIFY_SOURCE
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int ends(const char *path, size_t len, const char *end)
{
	size_t n = end ? strlen(end) : 0;

	return n && len >= n && !memcmp(path + len - n, end, n);
}

/* 1: this call fails (and is counted and said) */
static int fails(const char *call, const char *path, size_t len,
		 const char *var)
{
	static long made;
	const char *end = getenv(var), *after = getenv("X7T_FAIL_AFTER");
	const char *times = getenv("X7T_FAIL_TIMES");
	long max = times ? atol(times) : 0;

	if (!ends(path, len, end))
		return 0;
	if (after && *after && access(after, F_OK))
		return 0;
	if (max > 0 && made >= max)
		return 0;
	made++;
	fprintf(stderr, "x7t: %s fails: %s\n", call, end);
	return 1;
}

size_t fread(void *p, size_t size, size_t n, FILE *f)
{
	static size_t (*real)(void *, size_t, size_t, FILE *);
	const char *v = getenv("X7T_FREAD_GOOD");
	char link[64], path[1024];
	size_t good = v ? (size_t)atol(v) : 0, got = 0;
	ssize_t r;
	int null;

	if (!real)
		real = (size_t (*)(void *, size_t, size_t, FILE *))
			dlsym(RTLD_NEXT, "fread");
	if (!getenv("X7T_FREAD_FAIL") || size != 1)
		return real(p, size, n, f);
	snprintf(link, sizeof(link), "/proc/self/fd/%d", fileno(f));
	r = readlink(link, path, sizeof(path));
	if (r < 0 || !fails("fread", path, (size_t)r, "X7T_FREAD_FAIL"))
		return real(p, size, n, f);
	setvbuf(f, NULL, _IONBF, 0);	/* nothing read ahead of the error */
	if (good && good < n)
		got = real(p, 1, good, f);
	/* a descriptor that cannot be read: the next read() fails */
	null = open("/dev/null", O_WRONLY | O_CLOEXEC);
	if (null >= 0) {
		dup2(null, fileno(f));
		close(null);
	}
	got += real((char *)p + got, 1, n - got, f);
	return got;
}

/* what a fortified build calls instead */
size_t __fread_chk(void *p, size_t room, size_t size, size_t n, FILE *f);
size_t __fread_chk(void *p, size_t room, size_t size, size_t n, FILE *f)
{
	if (size && n > room / size)
		abort();
	return fread(p, size, n, f);
}

FILE *fopen(const char *path, const char *mode)
{
	static FILE *(*real)(const char *, const char *);

	if (!real)
		real = (FILE *(*)(const char *, const char *))
			dlsym(RTLD_NEXT, "fopen");
	if (fails("fopen", path, strlen(path), "X7T_FOPEN_FAIL")) {
		errno = EIO;
		return NULL;
	}
	return real(path, mode);
}

int lstat(const char *path, struct stat *st)
{
	static int (*real)(const char *, struct stat *);

	if (!real)
		real = (int (*)(const char *, struct stat *))
			dlsym(RTLD_NEXT, "lstat");
	if (fails("lstat", path, strlen(path), "X7T_LSTAT_FAIL")) {
		errno = EIO;
		return -1;
	}
	return real(path, st);
}

static int open_as(const char *call, const char *path, int flags, mode_t mode)
{
	int (*real)(const char *, int, ...) =
		(int (*)(const char *, int, ...))dlsym(RTLD_NEXT, call);

	if (getenv("X7T_OPEN_FAIL") &&
	    fails("open", path, strlen(path), "X7T_OPEN_FAIL")) {
		errno = EIO;
		return -1;
	}
	return real(path, flags, mode);
}

int open(const char *path, int flags, ...)
{
	va_list ap;
	mode_t mode = 0;

	if ((flags & O_CREAT) || (flags & O_TMPFILE) == O_TMPFILE) {
		va_start(ap, flags);
		mode = va_arg(ap, mode_t);
		va_end(ap);
	}
	return open_as("open", path, flags, mode);
}

int open64(const char *path, int flags, ...)
{
	va_list ap;
	mode_t mode = 0;

	if ((flags & O_CREAT) || (flags & O_TMPFILE) == O_TMPFILE) {
		va_start(ap, flags);
		mode = va_arg(ap, mode_t);
		va_end(ap);
	}
	return open_as("open64", path, flags, mode);
}

int unlink(const char *path)
{
	static int (*real)(const char *);

	if (!real)
		real = (int (*)(const char *))dlsym(RTLD_NEXT, "unlink");
	if (fails("unlink", path, strlen(path), "X7T_UNLINK_FAIL")) {
		errno = EIO;
		return -1;
	}
	return real(path);
}
