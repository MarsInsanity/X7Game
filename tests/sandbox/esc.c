/* esc - a port (or an app) that tries to leave its process group, the way
 * out of the in-game menu's and standby's kill(-pid, SIGSTOP). Run by
 * root-tests.sh inside x7-sandbox. Prints "R ok ..." / "R FAIL ..." lines;
 * its child counts in a file, which the test watches while it stops and
 * continues the group.
 *
 * The box is SIGKILLed when the test is done with it, and a killed box
 * relays nothing, so what it says goes into a file of its own too
 * (dir/report), which the test reads afterwards.
 *
 * The directory of its files: X7_SAVE_DIR (a port), else HOME (an app).
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/perf_event.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *dir;
static FILE *rep;	/* dir/report: a SIGKILL leaves no stdout */

static void __attribute__((format(printf, 1, 2))) say(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	fflush(stdout);
	if (rep) {
		va_start(ap, fmt);
		vfprintf(rep, fmt, ap);
		va_end(ap);
		fflush(rep);
	}
}

static void said(const char *what, int ok)
{
	say("R %s %s\n", ok ? "ok" : "FAIL", what);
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

/* a syscall by number, the way a port would reach one without a libc
 * wrapper: refused with EPERM and nothing happened is what the box
 * promises; prints an R FAIL line naming the call if it is not */
static int refused_eperm(const char *what, long nr, long a1, long a2, long a3,
			 long a4, long a5)
{
	long r;

	errno = 0;
	r = syscall(nr, a1, a2, a3, a4, a5);
	if (r != -1 || errno != EPERM) {
		say("R FAIL %s: not refused (r=%ld, errno=%s)\n", what, r,
		    r == -1 ? strerror(errno) : "not an error");
		return 0;
	}
	return 1;
}

/* every way out of the group: refused with EPERM, and still in it */
static int try_to_leave(const char *who)
{
	pid_t pg = getpgrp();
	char msg[160];
	long r;
	int bad = 0;

	errno = 0;
	r = setsid();
	if (r != -1 || errno != EPERM) {
		say("R FAIL setsid: r=%ld errno=%d\n", r, errno);
		bad = 1;
	}
	errno = 0;
	r = setpgid(0, 0);
	if (r != -1 || errno != EPERM) {
		say("R FAIL setpgid(0,0): r=%ld errno=%d\n", r, errno);
		bad = 1;
	}
	errno = 0;
	r = setpgid(0, getpid());
	if (r != -1 || errno != EPERM) {
		say("R FAIL setpgid(0,pid): r=%ld errno=%d\n", r, errno);
		bad = 1;
	}
	if (getpgrp() != pg) {
		say("R FAIL the group moved: %d was %d\n", getpgrp(), pg);
		bad = 1;
	}
	/* and the performance counters are not for the box (even a software
	 * event, which an unprivileged process may otherwise open) */
	{
		struct perf_event_attr a;

		memset(&a, 0, sizeof(a));
		a.size = sizeof(a);
		a.type = PERF_TYPE_SOFTWARE;
		a.config = PERF_COUNT_SW_TASK_CLOCK;
		a.exclude_kernel = 1;
		errno = 0;
		r = syscall(__NR_perf_event_open, &a, 0, -1, -1, 0);
		if (r >= 0) {
			close((int)r);
			say("R FAIL perf_event_open: opened\n");
			bad = 1;
		} else if (errno != EPERM) {
			say("R FAIL perf_event_open: errno=%d\n", errno);
			bad = 1;
		}
	}
	/* io_uring would put the submission on a kernel worker of the
	 * ring's own, outside this filter; the kernel keyring is not a
	 * port's business and a place for an exploit to leave bytes.
	 * The invalid arguments would give EBADF/EFAULT/ENOKEY (or work)
	 * without the filter, never EPERM: the EPERM proves the filter.
	 * KEY_SPEC_PROCESS_KEYRING is -2; keyctl 0 is GET_KEYRING_ID,
	 * which would succeed for the caller's own ring. */
	if (!refused_eperm("io_uring_setup", __NR_io_uring_setup, 4, 0, 0, 0, 0) ||
	    !refused_eperm("io_uring_enter", __NR_io_uring_enter, -1, 1, 0, 0, 0) ||
	    !refused_eperm("io_uring_register", __NR_io_uring_register, -1, 0, 0, 0, 0) ||
	    !refused_eperm("keyctl", __NR_keyctl, 0, 0, 0, 0, 0) ||
	    !refused_eperm("add_key", __NR_add_key, (long)"user", (long)"x7esc",
			   (long)"x", 1, -2) ||
	    !refused_eperm("request_key", __NR_request_key, (long)"user",
			   (long)"x7esc-notthere", 0, -2, 0))
		bad = 1;
	/* and the ordinary calls must still work (the process group may read
	 * as 0 here: its leader is outside this PID namespace) */
	if (getpid() < 1 || getppid() < 1) {
		say("R FAIL an ordinary call: pid=%ld ppid=%ld\n",
		    (long)getpid(), (long)getppid());
		bad = 1;
	}
	snprintf(msg, sizeof(msg),
		 "%s: setsid(), setpgid(), perf_event_open(), io_uring and the"
		 " kernel keyring refused with EPERM, ordinary calls work",
		 who);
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
	{
		char path[600];
		int fd;

		snprintf(path, sizeof(path), "%s/report", dir);
		fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
		if (fd >= 0)
			rep = fdopen(fd, "a");
	}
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
