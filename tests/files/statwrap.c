// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * The statfs family counted for the tests. The test binaries link with
 * -Wl,--wrap=statfs,--wrap=statfs64,--wrap=fstatfs,--wrap=fstatfs64,
 * --wrap=statvfs,--wrap=fstatvfs (and the 64-bit names when glibc has
 * them): every call from the program under test comes through a __wrap_
 * here and adds one to x7_test_statfs_calls.
 *
 * The File Manager must make no such call on the way to a delete
 * question: on exFAT (fs/exfat/super.c exfat_statfs) the first statfs
 * after mount counts the free clusters by reading the whole allocation
 * bitmap from the card, which on a big slow card takes seconds, with
 * nothing on the screen meanwhile.
 */
#define _GNU_SOURCE
#include <sys/statfs.h>
#include <sys/statvfs.h>

unsigned long x7_test_statfs_calls;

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

int __wrap_statvfs(const char *path, struct statvfs *buf)
{
	x7_test_statfs_calls++;
	return __real_statvfs(path, buf);
}

int __wrap_statvfs64(const char *path, struct statvfs64 *buf)
{
	x7_test_statfs_calls++;
	return __real_statvfs64(path, buf);
}

int __wrap_fstatvfs(int fd, struct statvfs *buf)
{
	x7_test_statfs_calls++;
	return __real_fstatvfs(fd, buf);
}

int __wrap_fstatvfs64(int fd, struct statvfs64 *buf)
{
	x7_test_statfs_calls++;
	return __real_fstatvfs64(fd, buf);
}
