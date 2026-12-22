// SPDX-License-Identifier: GPL-3.0-or-later
/* freadfail - LD_PRELOAD for the test build: fread() of a file whose path
 * ends in $X7T_FREAD_FAIL fails as on a card that errors, with the stream's
 * error flag set. $X7T_FREAD_GOOD bytes are read first (0), and the first
 * $X7T_FREAD_SKIP such reads of the run go through whole (0). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static long num(const char *name)
{
	const char *v = getenv(name);

	return v ? atol(v) : 0;
}

size_t fread(void *p, size_t size, size_t n, FILE *f)
{
	static size_t (*real)(void *, size_t, size_t, FILE *);
	static long seen;
	const char *end = getenv("X7T_FREAD_FAIL");
	char link[64], path[1024];
	size_t good, got = 0, len;
	ssize_t r;
	int null;

	if (!real)
		real = (size_t (*)(void *, size_t, size_t, FILE *))
			dlsym(RTLD_NEXT, "fread");
	if (!end || !*end || size != 1)
		return real(p, size, n, f);
	snprintf(link, sizeof(link), "/proc/self/fd/%d", fileno(f));
	r = readlink(link, path, sizeof(path));
	len = strlen(end);
	if (r < (ssize_t)len || memcmp(path + r - len, end, len) ||
	    seen++ < num("X7T_FREAD_SKIP"))
		return real(p, size, n, f);
	fprintf(stderr, "x7t: fread fails: %s\n", end);
	good = (size_t)num("X7T_FREAD_GOOD");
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
