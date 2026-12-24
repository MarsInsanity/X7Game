/* position_wrap.c - linked into the tests' x7-position and into position_test
 * (which has the frontend's positions.c in it) with -Wl,--wrap for each call
 * below:
 *  - rename: a nearly full card. With X7P_NEAR_FULL set, the record cannot be
 *    put in place while a replaced state file is still held open: its space
 *    is not free yet;
 *  - time: X7P_TIME is the clock, so a record can be compared byte for byte;
 *  - open, write, fsync, rename, unlink, mkdir: with X7P_TRACE set, what is
 *    changed in system/positions is noted in that file, in order: a power cut
 *    can come between any two of them;
 *  - write, fsync: X7P_FAIL="<what> <N>" with the trace on is a card that
 *    fails the Nth write or sync noted there:
 *      write N  no space: nothing of it is written
 *      short N  half of it is written, and the next write goes well
 *      full N   half of it is written, and there is no space after that
 *      sync N   an input/output error
 *  - X7P_CUT=N with the trace on: the power goes off before the Nth of those
 *    changes (the program ends there, as it stands) */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int __real_rename(const char *from, const char *to);
int __wrap_rename(const char *from, const char *to);
time_t __real_time(time_t *t);
time_t __wrap_time(time_t *t);
int __real_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...);
ssize_t __real_write(int fd, const void *buf, size_t n);
ssize_t __wrap_write(int fd, const void *buf, size_t n);
int __real_fsync(int fd);
int __wrap_fsync(int fd);
int __real_unlink(const char *path);
int __wrap_unlink(const char *path);
int __real_mkdir(const char *path, mode_t mode);
int __wrap_mkdir(const char *path, mode_t mode);

static int old_state_held(void)
{
	char path[300], link[1024];
	DIR *d = opendir("/proc/self/fd");
	struct dirent *e;
	int held = 0;

	while (d && (e = readdir(d))) {
		ssize_t n;

		snprintf(path, sizeof(path), "/proc/self/fd/%s", e->d_name);
		n = readlink(path, link, sizeof(link) - 1);
		if (n > 0) {
			link[n] = 0;
			held |= strstr(link, ".state99 (deleted)") != NULL;
		}
	}
	if (d)
		closedir(d);
	return held;
}

time_t __wrap_time(time_t *t)
{
	const char *v = getenv("X7P_TIME");
	time_t now;

	if (!v)
		return __real_time(t);
	now = (time_t)strtoll(v, NULL, 10);
	if (t)
		*t = now;
	return now;
}

/* ------------------------------------------------------------ the trace */

/* the name inside system/positions ("." the folder itself), NULL when the
 * path is elsewhere or nothing is traced */
static const char *pos_name(const char *path)
{
	static const char dir[] = "/system/positions";
	const char *p;

	if (!getenv("X7P_TRACE"))
		return NULL;
	p = strstr(path, dir);
	if (!p)
		return NULL;
	p += sizeof(dir) - 1;
	return !*p ? "." : *p == '/' ? p + 1 : NULL;
}

static const char *fd_name(int fd, char *buf, size_t n)
{
	char link[64];
	ssize_t len;

	snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
	len = readlink(link, buf, n - 1);
	if (len < 0)
		return NULL;
	buf[len] = 0;
	return pos_name(buf);
}

static void note(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void note(const char *fmt, ...)
{
	char line[600];
	int saved = errno, fd, n;
	va_list ap;

	va_start(ap, fmt);
	n = vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	fd = __real_open(getenv("X7P_TRACE"), O_WRONLY | O_CREAT | O_APPEND,
			 0644);
	if (fd >= 0) {
		if (__real_write(fd, line, (size_t)n) != n)
			abort();
		close(fd);
	}
	errno = saved;
}

/* the writes and syncs noted so far, for X7P_FAIL; position_test, whose
 * steps are all one process, starts each from 0 */
static int writes, syncs, no_space;

void wrap_fail_reset(void);
void wrap_fail_reset(void)
{
	writes = syncs = no_space = 0;
}

static int fails(const char *what, int nth)
{
	const char *v = getenv("X7P_FAIL");
	size_t n = strlen(what);

	return v && !strncmp(v, what, n) && v[n] == ' ' && atoi(v + n) == nth;
}

/* a change of system/positions comes now: is there still power? */
static void power(const char *name)
{
	static int changes;
	const char *v = name ? getenv("X7P_CUT") : NULL;

	if (v && ++changes == atoi(v))
		_exit(99);
}

/* how a call ended: the reasons that matter here by name */
static const char *how(int failed)
{
	return !failed ? "" : errno == ENOENT ? " (was not there)" : " FAILED";
}

int __wrap_open(const char *path, int flags, ...)
{
	const char *name = pos_name(path);
	mode_t mode = 0;
	int fd;

	if (flags & O_CREAT) {
		va_list ap;

		va_start(ap, flags);
		mode = va_arg(ap, mode_t);
		va_end(ap);
	}
	power((flags & O_ACCMODE) != O_RDONLY ? name : NULL);
	fd = __real_open(path, flags, mode);
	if (name && (flags & O_ACCMODE) != O_RDONLY)
		note("make %s %04o%s%s%s\n", name, (unsigned)mode,
		     flags & O_EXCL ? " new" : "",
		     flags & O_NOFOLLOW ? " no-link" : "", how(fd < 0));
	return fd;
}

ssize_t __wrap_write(int fd, const void *buf, size_t n)
{
	char link[1024];
	const char *name = fd_name(fd, link, sizeof(link));
	ssize_t r;

	if (!name)
		return __real_write(fd, buf, n);
	power(name);
	writes++;
	if (no_space || fails("write", writes)) {
		errno = ENOSPC;
		r = -1;
	} else if (fails("short", writes) || fails("full", writes)) {
		no_space = fails("full", writes);
		r = __real_write(fd, buf, n / 2);
		note("write %s %zu, only %zd of them\n", name, n, r);
		return r;
	} else {
		r = __real_write(fd, buf, n);
	}
	note("write %s %zu%s\n", name, n, how(r != (ssize_t)n));
	return r;
}

int __wrap_fsync(int fd)
{
	char link[1024];
	const char *name = fd_name(fd, link, sizeof(link));
	int r;

	power(name);
	if (name && fails("sync", ++syncs)) {
		errno = EIO;
		r = -1;
	} else {
		r = __real_fsync(fd);
	}
	if (name)
		note("sync %s%s\n", name, how(r));
	return r;
}

int __wrap_unlink(const char *path)
{
	const char *name = pos_name(path);
	int r;

	power(name);
	r = __real_unlink(path);
	if (name)
		note("remove %s%s\n", name, how(r));
	return r;
}

int __wrap_mkdir(const char *path, mode_t mode)
{
	const char *name = pos_name(path);
	int r = __real_mkdir(path, mode);

	if (name && (!r || errno != EEXIST))
		note("folder %s %04o%s\n", name, (unsigned)mode, how(r));
	return r;
}

int __wrap_rename(const char *from, const char *to)
{
	const char *a = pos_name(from), *b = pos_name(to);
	size_t n = strlen(to);
	int r;

	if (getenv("X7P_NEAR_FULL") && n > 4 && !strcmp(to + n - 4, ".pos") &&
	    old_state_held()) {
		errno = ENOSPC;
		return -1;
	}
	power(a && b ? b : NULL);
	r = __real_rename(from, to);
	if (a && b)
		note("rename %s %s%s\n", a, b, how(r));
	return r;
}
