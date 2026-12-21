// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * The statfs family counted for the tests. The test binaries link with
 * -Wl,--wrap=statfs,--wrap=statfs64,--wrap=fstatfs,--wrap=fstatfs64,
 * --wrap=statvfs,--wrap=fstatvfs (and the 64-bit names when glibc has
 * them): every call from the program under test comes through a __wrap_
 * here and adds one to x7_test_statfs_calls.
 *
 * The File Manager's delete question calls none of them on the way from
 * Delete to the question: the file system kind and the read-only flags
 * come from the mount table (fileops.c), so the count in the trace lines
 * stays the same from start to the question. x7_test_statfs_ro(1) makes
 * the statvfs family report ST_RDONLY for the fallback test.
 */
#define _GNU_SOURCE
#include <sys/statfs.h>
#include <sys/statvfs.h>

unsigned long x7_test_statfs_calls;
static int test_ro;

void x7_test_statfs_ro(int on);

int __real_statfs(const char *path, struct statfs *buf);
int __real_statfs64(const char *path, struct statfs64 *buf);
int __real_fstatfs(int fd, struct statfs *buf);
int __real_fstatfs64(int fd, struct statfs64 *buf);
int __real_statvfs(const char *path, struct statvfs *buf);
int __real_statvfs64(const char *path, struct statvfs64 *buf);
int __real_fstatvfs(int fd, struct statvfs *buf);
int __real_fstatvfs64(int fd, struct statvfs64 *buf);

int __wrap_statfs(const char *path, struct statfs *buf);
int __wrap_statfs64(const char *path, struct statfs64 *buf);
int __wrap_fstatfs(int fd, struct statfs *buf);
int __wrap_fstatfs64(int fd, struct statfs64 *buf);
int __wrap_statvfs(const char *path, struct statvfs *buf);
int __wrap_statvfs64(const char *path, struct statvfs64 *buf);
int __wrap_fstatvfs(int fd, struct statvfs *buf);
int __wrap_fstatvfs64(int fd, struct statvfs64 *buf);

int __wrap_statfs(const char *path, struct statfs *buf)
{
	x7_test_statfs_calls++;
	return __real_statfs(path, buf);
}

int __wrap_statfs64(const char *path, struct statfs64 *buf)
{
	x7_test_statfs_calls++;
	return __real_statfs64(path, buf);
}

int __wrap_fstatfs(int fd, struct statfs *buf)
{
	x7_test_statfs_calls++;
	return __real_fstatfs(fd, buf);
}

int __wrap_fstatfs64(int fd, struct statfs64 *buf)
{
	x7_test_statfs_calls++;
	return __real_fstatfs64(fd, buf);
}

/* an int the statvfs wrappers can turn read-only for the fallback test */
void x7_test_statfs_ro(int on)
{
	test_ro = on != 0;
}

int __wrap_statvfs(const char *path, struct statvfs *buf)
{
	int r;

	x7_test_statfs_calls++;
	r = __real_statvfs(path, buf);
	if (!r && test_ro)
		buf->f_flag |= ST_RDONLY;
	return r;
}

int __wrap_statvfs64(const char *path, struct statvfs64 *buf)
{
	int r;

	x7_test_statfs_calls++;
	r = __real_statvfs64(path, buf);
	if (!r && test_ro)
		buf->f_flag |= ST_RDONLY;
	return r;
}

int __wrap_fstatvfs(int fd, struct statvfs *buf)
{
	int r;

	x7_test_statfs_calls++;
	r = __real_fstatvfs(fd, buf);
	if (!r && test_ro)
		buf->f_flag |= ST_RDONLY;
	return r;
}

int __wrap_fstatvfs64(int fd, struct statvfs64 *buf)
{
	int r;

	x7_test_statfs_calls++;
	r = __real_fstatvfs64(fd, buf);
	if (!r && test_ro)
		buf->f_flag |= ST_RDONLY;
	return r;
}
