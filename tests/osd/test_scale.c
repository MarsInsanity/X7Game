/* x7fb's sysfs scale writer, taken out of the patched RetroArch driver by
 * run-tests.sh. The GMA powers up in its polyphase filter mode and the
 * frontend's FN menu writes "off" and restores the line it read: the
 * configured mode must be written every time, never deduplicated away. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

/* glibc only gained strlcpy in 2.38, and musl has none: provide the one the
 * driver uses when the C library does not have it. */
#if !defined(NO_LIBC_STRLCPY) && defined(__GLIBC__) && defined(__GLIBC_PREREQ)
#if __GLIBC_PREREQ(2, 38)
#define HAVE_LIBC_STRLCPY 1
#endif
#endif
#ifndef HAVE_LIBC_STRLCPY
static size_t strlcpy(char *dst, const char *src, size_t n)
{
	size_t l = strlen(src);

	if (n)
		memcpy(dst, src, l >= n ? n - 1 : l),
		dst[l >= n ? n - 1 : l] = '\0';
	return l;
}
#endif

typedef struct x7fb_video {
	int scale_fd;			/* -1 = not used */
	bool hw;			/* GMA does the scaling */
	char scale_now[48];		/* last line actually written */
} x7fb_video_t;

static char written[64];
static int writes, fail_write, short_write;

#define RARCH_WARN(...) ((void)0)
static bool string_is_equal(const char *a, const char *b)
{
	return !strcmp(a, b);
}
ssize_t pwrite(int fd, const void *buf, size_t n, off_t off)
{
	(void)fd; (void)off;
	if (fail_write)
		return -1;
	if (short_write)
		return (ssize_t)n - 1;
	writes++;
	snprintf(written, sizeof(written), "%.*s", (int)n, (const char*)buf);
	return (ssize_t)n;
}
void close(int fd)
{
	(void)fd;
}

#include "ra_scale.h"

static int fails;
#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s (written %d: '%s')\n", \
			__LINE__, #cond, writes, written); \
		fails++; \
	} \
} while (0)

int main(void)
{
	x7fb_video_t vid;

	memset(&vid, 0, sizeof(vid));
	vid.scale_fd = 3;
	vid.hw       = true;

	/* first write, as at driver init: the mode goes down with the size */
	x7fb_scale_write(&vid, "256 224 512 448 sharp");
	CHECK(writes == 1);
	CHECK(!strcmp(written, "256 224 512 448 sharp"));
	CHECK(!strcmp(vid.scale_now, "256 224 512 448 sharp"));

	/* same line again: the FN menu may have put the scaler back, or a
	 * same-size reconfiguration (pause, save-state load, core change)
	 * must not leave the GMA in its power-on filter mode */
	x7fb_scale_write(&vid, "256 224 512 448 sharp");
	CHECK(writes == 2);
	CHECK(!strcmp(written, "256 224 512 448 sharp"));

	/* a mode change with identical geometry reaches the hardware too */
	x7fb_scale_write(&vid, "256 224 512 448 smooth");
	CHECK(writes == 3);
	CHECK(!strcmp(written, "256 224 512 448 smooth"));

	/* "off" (menu, or an ineligible size) is written as well */
	x7fb_scale_write(&vid, "off");
	CHECK(writes == 4);
	CHECK(!strcmp(written, "off"));

	/* a refused write drops hardware scaling for the session */
	x7fb_scale_write(&vid, "256 224 512 448 sharp");
	CHECK(writes == 5);
	fail_write = 1;
	x7fb_scale_write(&vid, "256 224 512 448 sharp");
	CHECK(writes == 5);		/* nothing else reached sysfs */
	CHECK(vid.scale_fd == -1);
	CHECK(!vid.hw);
	CHECK(!vid.scale_now[0]);

	/* once closed, writes are ignored */
	x7fb_scale_write(&vid, "off");
	CHECK(writes == 5);

	/* a short write must be treated like a refused one: a truncated line
	 * could leave the GMA in filter mode with the size already applied */
	memset(&vid, 0, sizeof(vid));
	vid.scale_fd = 3;
	vid.hw       = true;
	short_write = 1;
	x7fb_scale_write(&vid, "256 224 512 448 sharp");
	CHECK(writes == 5);
	CHECK(vid.scale_fd == -1);
	CHECK(!vid.hw);
	CHECK(!vid.scale_now[0]);

	if (fails)
		printf("test_scale: %d failure(s)\n", fails);
	else
		printf("ok: the scale mode is written on every call, including identical lines\n");
	return fails != 0;
}
