/* position_wrap.c - linked into the tests' x7-position (-Wl,--wrap=rename): a
 * nearly full card. With X7P_NEAR_FULL set, the record cannot be put in place
 * while a replaced state file is still held open: its space is not free yet. */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int __real_rename(const char *from, const char *to);
int __wrap_rename(const char *from, const char *to);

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

int __wrap_rename(const char *from, const char *to)
{
	size_t n = strlen(to);

	if (getenv("X7P_NEAR_FULL") && n > 4 && !strcmp(to + n - 4, ".pos") &&
	    old_state_held()) {
		errno = ENOSPC;
		return -1;
	}
	return __real_rename(from, to);
}
