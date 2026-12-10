// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * bugrep - running x7-bugreport, see bugrep.h.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "bugrep.h"

#define BUGREPORT	"/usr/sbin/x7-bugreport"

/* the report's path as printed (one line), as the card shows it on a PC:
 * the boot partition is the card's first one, its root is /boot here */
static void shorten(char *where, size_t n, char *out)
{
	const char *p = out;

	out[strcspn(out, "\r\n")] = 0;
	/* i18n: no */
	if (!strncmp(p, "/boot/", 6))
		p += 6;
	snprintf(where, n, "%s", p);
}

int bugrep_run(char *where, size_t n)
{
	const char *prog = BUGREPORT;
	char out[512];
	size_t have = 0;
	int fd[2], status = 0;
	ssize_t got;
	pid_t pid;

	if (n)
		where[0] = 0;
#ifdef X7_HEADLESS
	/* the test build runs a stand-in that prints a path */
	prog = getenv("X7FE_FAKE_BUGREPORT");
	if (!prog)
		return -1;
#endif
	if (pipe2(fd, O_CLOEXEC))
		return -1;
	pid = fork();
	if (pid == 0) {
		/* its own signals back, its stdout into the pipe */
		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		if (dup2(fd[1], 1) < 0)
			_exit(127);
		execl(prog, prog, (char *)NULL);
		_exit(127);
	}
	close(fd[1]);
	if (pid < 0) {
		close(fd[0]);
		return -1;
	}
	/* the path is a line; more than fits is read and dropped */
	for (;;) {
		char drop[256];

		if (have < sizeof(out) - 1)
			got = read(fd[0], out + have, sizeof(out) - 1 - have);
		else
			got = read(fd[0], drop, sizeof(drop));
		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			break;
		if (have < sizeof(out) - 1)
			have += (size_t)got;
	}
	close(fd[0]);
	out[have] = 0;
	while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
	status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: bugreport rc=%d out=%.*s\n", status,
		(int)strcspn(out, "\r\n"), out);
#endif
	if (status == 0) {
		shorten(where, n, out);
		if (!where[0])
			return -1;	/* written, but where? */
	}
	return status;
}
