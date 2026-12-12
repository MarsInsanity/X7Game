/* esc - a port (or an app) that tries to leave its process group, the way
 * out of the in-game menu's and standby's kill(-pid, SIGSTOP). Run by
 * root-tests.sh inside x7-sandbox. Prints "R ok ..." / "R FAIL ..." lines;
 * its child counts in a file, which the test watches while it stops and
 * continues the group.
 *
 * The directory of its files: X7_SAVE_DIR (a port), else HOME (an app).
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/perf_event.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *dir;

static void said(const char *what, int ok)
{
	printf("R %s %s\n", ok ? "ok" : "FAIL", what);
	fflush(stdout);
}

static void touch(const char *name, const char *text)
{
	char path[600];
	int fd;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd >= 0) {
		if (write(fd, text, strlen(text)) < 0)
			perror("write");
		close(fd);
	}
}

/* every way out of the group: refused with EPERM, and still in it */
static int try_to_leave(const char *who)
{
	pid_t pg = getpgrp();
	char msg[96];
	int bad = 0;

	errno = 0;
	if (setsid() != -1 || errno != EPERM)
		bad = 1;
	errno = 0;
	if (setpgid(0, 0) != -1 || errno != EPERM)
		bad = 1;
	errno = 0;
	if (setpgid(0, getpid()) != -1 || errno != EPERM)
		bad = 1;
	if (getpgrp() != pg)
		bad = 1;
	/* and the performance counters are not for the box (even a software
	 * event, which an unprivileged process may otherwise open) */
	{
		struct perf_event_attr a;
		long fd;

		memset(&a, 0, sizeof(a));
		a.size = sizeof(a);
		a.type = PERF_TYPE_SOFTWARE;
		a.config = PERF_COUNT_SW_TASK_CLOCK;
		a.exclude_kernel = 1;
		errno = 0;
		fd = syscall(__NR_perf_event_open, &a, 0, -1, -1, 0);
		if (fd >= 0) {
			close((int)fd);
			bad = 1;
		} else if (errno != EPERM) {
			bad = 1;
		}
	}
	snprintf(msg, sizeof(msg), "%s: setsid(), setpgid(), perf_event_open() refused, still in the group", who);
	said(msg, !bad);
	return bad;
}

int main(void)
{
	pid_t kid;
	int n = 0;

	dir = getenv("X7_SAVE_DIR");
	if (!dir)
		dir = getenv("HOME");
	if (!dir)
		return 2;
	try_to_leave("the program");
	kid = fork();
	if (kid == 0) {
		char text[16];

		try_to_leave("its child");
		touch("child-done", "1\n");
		for (;;) {
			snprintf(text, sizeof(text), "%d\n", ++n);
			touch("count", text);
			usleep(50000);
		}
	}
	touch("ready", "1\n");
	waitpid(kid, NULL, 0);
	return 0;
}
