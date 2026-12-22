// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * safestart - see safestart.h.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "games.h"
#include "i18n.h"
#include "safestart.h"
#include "toast.h"

#define COUNT_FILE	"/run/x7-fe-start.count"
#define LOG_MAX		65536	/* /run is small RAM */
#define LOG_KEEP	16384

void safestart_done(void)
{
	char path[600];

	path_of(path, sizeof(path), COUNT_FILE);
	unlink(path);
}

void safestart_again(void)
{
	char count[600], up[600];
	long long secs = -1;
	int n = 0;
	FILE *f;

	path_of(count, sizeof(count), COUNT_FILE);
	path_of(up, sizeof(up), "/proc/uptime");
	f = fopen(count, "re");
	if (!f)
		return;		/* no start is counted */
	if (fscanf(f, "%d", &n) != 1)
		n = 0;
	fclose(f);
	f = fopen(up, "re");
	if (!f)
		return;
	if (fscanf(f, "%lld", &secs) != 1)
		secs = -1;
	fclose(f);
	if (n < 1 || secs < 0 || !(f = fopen(count, "we")))
		return;
	fprintf(f, "%d %lld\n", n, secs);	/* i18n: no */
	fclose(f);
}

/* stderr is the log, opened to append: past LOG_MAX it starts over with
 * its last LOG_KEEP bytes */
static void log_cap(void)
{
	const char *log = getenv("X7FE_LOG");
	char tail[LOG_KEEP];
	struct stat st;
	ssize_t n;
	int fd;

	if (!log || fstat(2, &st) || !S_ISREG(st.st_mode) ||
	    st.st_size <= LOG_MAX)
		return;
	fd = open(log, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return;
	n = pread(fd, tail, sizeof(tail), st.st_size - LOG_KEEP);
	close(fd);
	if (!ftruncate(2, 0) && n > 0 && write(2, tail, (size_t)n) < 0)
		return;		/* nowhere left to say so */
}

void safestart_tick(int unlocked)
{
	static int said;

	if (!said && unlocked && getenv("X7FE_SAFE")) {
		said = 1;
		set_toast(T("Safe start: settings and game positions are "
			    "not saved"));
	}
	log_cap();
}
