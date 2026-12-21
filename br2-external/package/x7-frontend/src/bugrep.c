// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * bugrep - running x7-bugreport, see bugrep.h.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "bugrep.h"

#define BUGREPORT	"/usr/sbin/x7-bugreport"
#define BUGREPORT_MS	120000	/* it copies logs: slow on a slow card */

/* the real clock: the test build's now_ms() stands still while the frame
 * waits here */
static long long mono_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

static int limit_ms(int ms)
{
#ifdef X7_HEADLESS
	const char *e = getenv("X7FE_CHILD_TIMEOUT_MS");

	if (e && atoi(e) > 0)
		return atoi(e);
#endif
	return ms;
}

/* the group stopped: SIGTERM, a second, SIGKILL; the child reaped */
static void stop_group(pid_t pid)
{
	long long end;
	int st;

	kill(-pid, SIGTERM);
	kill(pid, SIGTERM);
	end = mono_ms() + 1000;
	while (mono_ms() < end) {
		if (waitpid(pid, &st, WNOHANG) == pid)
			return;
		poll(NULL, 0, 20);
	}
	kill(-pid, SIGKILL);
	kill(pid, SIGKILL);
	while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
		;
}

/* the child's status, or -1 when it was still there at end (then
 * stopped); tick, when given, runs on every look while it lasts */
static int wait_until(pid_t pid, long long end, void (*tick)(void))
{
	int st = 0;

	for (;;) {
		pid_t r = waitpid(pid, &st, WNOHANG);

		if (r == pid)
			return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
		if (r < 0 && errno != EINTR)
			return -1;
		if (tick)
			tick();
		if (mono_ms() >= end)
			break;
		poll(NULL, 0, 20);
	}
	fprintf(stderr, "x7-frontend: a helper (pid %d) took too long: "
		"stopped\n", (int)pid);
	stop_group(pid);
	return -1;
}

int child_wait(pid_t pid, int timeout_ms)
{
	return wait_until(pid, mono_ms() + limit_ms(timeout_ms), NULL);
}

int child_wait_tick(pid_t pid, int timeout_ms, void (*tick)(void))
{
	return wait_until(pid, mono_ms() + limit_ms(timeout_ms), tick);
}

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
	long long end;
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
		/* its own signals back, its stdout into the pipe, a group of
		 * its own (stopped whole if it hangs) */
		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		setpgid(0, 0);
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
	setpgid(pid, pid);	/* also here: no race with the child's */
	end = mono_ms() + limit_ms(BUGREPORT_MS);
	/* the path is a line; more than fits is read and dropped; a helper
	 * that keeps its output open past the limit is not waited for */
	for (;;) {
		char drop[256];
		struct pollfd pfd = { fd[0], POLLIN, 0 };
		long long left = end - mono_ms();
		int pr;

		if (left <= 0)
			break;
		pr = poll(&pfd, 1, (int)(left > 1000 ? 1000 : left));
		if (pr < 0 && errno == EINTR)
			continue;
		if (pr < 0)
			break;
		if (!pr)
			continue;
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
	status = wait_until(pid, end, NULL);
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
