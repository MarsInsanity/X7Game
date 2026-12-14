/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * walk_beneath() - a path inside a folder, opened one name at a time.
 *
 * x7-sandbox (the card's folders, a port's) and x7-portcfg (a port's
 * config.json, its binary and the files a set needs) both walk a path that
 * comes from the card. Both need the same guarantees of it: every name is
 * opened on its own, no name is empty or "." or "..", every name but the
 * last is a folder, and no symbolic link is ever followed -- a link planted
 * on the card must not point a bind, or a read, at /boot or at another
 * app's data. The two programs differ only in what the last name is opened
 * for and in how they name a link, so the walk is written once, here. It is
 * a header and not a third source file because each program is built from
 * one file on its own (the package's Makefile, and several test suites
 * compile x7-portcfg.c or x7-sandbox.c by itself).
 */
#ifndef X7_WALK_H
#define X7_WALK_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct walk {
	int mk;			/* make a missing folder (0755) */
	int last_flags;		/* the last name: O_PATH, or O_RDONLY to read it */
	int link_is_loop;	/* a link where a folder is: ELOOP, not ENOTDIR */
};

/*
 * Open rel below dirfd (which stays open), following no link. Returns the
 * fd of the last name, or -1 with errno: EINVAL for an empty name, "." or
 * ".."; ENOTDIR, or ELOOP with o->link_is_loop, for a link on the way or
 * something that is not a folder there; whatever openat() said for the last
 * name. The last name is opened with o->last_flags | O_NONBLOCK (a FIFO
 * there must not hold the open up; the caller asks fstat() what it is).
 */
static int walk_beneath(int dirfd, const char *rel, const struct walk *o)
{
	char buf[PATH_MAX];
	char *p, *name;
	int fd, nfd, last, e;
	struct stat st;

	if (!rel || strlen(rel) >= sizeof(buf)) {
		errno = ENAMETOOLONG;
		return -1;
	}
	fd = dup(dirfd);
	if (fd < 0)
		return -1;
	strcpy(buf, rel);
	for (p = buf; (name = strsep(&p, "/")) != NULL; ) {
		int flags;

		last = p == NULL;
		if (!*name || !strcmp(name, ".") || !strcmp(name, "..")) {
			errno = EINVAL;
			goto bad;
		}
		flags = last ? o->last_flags | O_NONBLOCK : O_PATH | O_DIRECTORY;
		flags |= O_NOFOLLOW | O_CLOEXEC;
		nfd = openat(fd, name, flags);
		if (nfd < 0 && errno == ENOENT && o->mk) {
			if (mkdirat(fd, name, 0755) && errno != EEXIST)
				goto bad;
			nfd = openat(fd, name, flags);
		}
		if (nfd < 0) {
			/* O_PATH | O_NOFOLLOW opens a link itself (and
			 * O_DIRECTORY on it says ENOTDIR): the callers that
			 * tell their user about a link want ELOOP */
			if (errno == ENOTDIR && o->link_is_loop &&
			    !fstatat(fd, name, &st, AT_SYMLINK_NOFOLLOW) &&
			    S_ISLNK(st.st_mode))
				errno = ELOOP;
			goto bad;
		}
		close(fd);
		fd = nfd;
		if (fstat(fd, &st))
			goto bad;
		if (S_ISLNK(st.st_mode)) {
			errno = ELOOP;
			goto bad;
		}
		if (!last && !S_ISDIR(st.st_mode)) {
			errno = ENOTDIR;
			goto bad;
		}
	}
	return fd;
bad:
	e = errno;
	close(fd);
	errno = e;
	return -1;
}

#endif /* X7_WALK_H */
