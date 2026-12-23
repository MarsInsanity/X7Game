// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * bootfile - writing and reading the frontend's files on the boot
 * partition, see bootfile.h.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "bootfile.h"
#include "pathof.h"

static void sync_path(const char *path, int flags)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC | flags);

	if (fd >= 0) {
		fsync(fd);
		close(fd);
	}
}

/* FAT has no atomic rename the way a Linux file system has one, but the
 * rename at least never leaves a half-written file under the real name;
 * what the reader may find after a power cut is the old file, the new one
 * or none, and both readers treat a missing file as the default */
int bootfile_write(const char *path, const char *text)
{
	char full[600], tmp[620], dir[600];
	const char *slash;
	FILE *f;
	int ok;

	path_of(full, sizeof(full), path);
	slash = strrchr(full, '/');
	if (!slash)
		return -1;
	snprintf(tmp, sizeof(tmp), "%.*s/.%s.tmp", (int)(slash - full), full,
		 slash + 1);
	f = fopen(tmp, "we");
	if (!f)
		return -1;
	ok = fputs(text, f) >= 0 && !fflush(f) && !fsync(fileno(f));
	if (fclose(f))
		ok = 0;
	if (!ok || rename(tmp, full)) {
		unlink(tmp);
		return -1;
	}
	/* the rename is a change of the directory, and on FAT the file's
	 * own entry is in it: both are synced so the new file is the one
	 * found after a power cut */
	sync_path(full, 0);
	snprintf(dir, sizeof(dir), "%.*s", (int)(slash - full), full);
	sync_path(dir, O_DIRECTORY);
	return 0;
}

int bootfile_remove(const char *path)
{
	char full[600], dir[600];
	const char *slash;

	path_of(full, sizeof(full), path);
	if (unlink(full))
		return errno == ENOENT ? 0 : -1;
	slash = strrchr(full, '/');
	if (slash) {
		snprintf(dir, sizeof(dir), "%.*s", (int)(slash - full), full);
		sync_path(dir, O_DIRECTORY);
	}
	return 0;
}

int bootfile_read(const char *path, char *buf, size_t n)
{
	char full[600];
	ssize_t got;
	size_t have = 0;
	int fd;

	if (!n)
		return -1;
	buf[0] = 0;
	path_of(full, sizeof(full), path);
	/* non-blocking: whatever is there, the start does not wait on it */
	fd = open(full, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	if (fd < 0)
		return -1;
	while (have < n - 1) {
		got = read(fd, buf + have, n - 1 - have);
		if (got <= 0)
			break;
		have += (size_t)got;
	}
	close(fd);
	buf[have] = 0;
	return (int)have;
}
