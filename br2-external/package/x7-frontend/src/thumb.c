// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * thumb - see thumb.h: the frontend's half. It opens the picture and
 * starts the decoder program (x7thumb.c) on it; it never decodes.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "thumb.h"

#ifdef X7_THUMB_TEST
int thumb_test_sleep_s, thumb_test_spin, thumb_test_escape;
int thumb_timeout_ms = THUMB_TIMEOUT_MS;
#define TIMEOUT_MS	thumb_timeout_ms
#else
#define TIMEOUT_MS	THUMB_TIMEOUT_MS
#endif

static struct {
	pid_t pid;
	int fd;
	struct thumb_reply *buf;
	size_t got;
	struct timespec t0;
} J = { .pid = -1, .fd = -1 };
static unsigned job_no;		/* bumped by every decoder started */

/* decoders killed but not reaped yet: a kill is not waited for (the frame
 * loop never blocks); they are reaped at the next call */
#define ZOMBIES	8
static pid_t zombies[ZOMBIES];
static int nzombies;
static int last_status = -1, last_uid = -1;

static long long ms_since(const struct timespec *t0)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long long)(t.tv_sec - t0->tv_sec) * 1000 +
	       (t.tv_nsec - t0->tv_nsec) / 1000000;
}

/* why a decoder gave no picture, said once per cause: on a console where
 * every picture shows none, the log says why */
static void tell(int st)
{
	static int told[6];
	const char *why = NULL;
	int k = -1;

	last_status = st;
	if (WIFEXITED(st)) {
		if (WEXITSTATUS(st) == THUMB_EXIT_EXEC) {
			k = 0;
			why = "the picture decoder could not be started";
		} else if (WEXITSTATUS(st) == THUMB_EXIT_LOCK) {
			k = 1;
			why = "the picture decoder could not lock itself down "
			      "(no seccomp, or no user to become)";
		}
	} else if (WIFSIGNALED(st)) {
		switch (WTERMSIG(st)) {
		case SIGKILL:
			break;		/* ours: a cancel or a timeout */
		case SIGSYS:
			k = 2;
			why = "the picture decoder was stopped by its system "
			      "call filter (a call it lacks, or a build for "
			      "another kernel's architecture)";
			break;
		case SIGXCPU:
		case SIGALRM:
			k = 3;
			why = "the picture decoder ran out of time";
			break;
		default:
			k = 4;
			why = "the picture decoder crashed";
			break;
		}
	}
	if (k >= 0 && !told[k]) {
		told[k] = 1;
		fprintf(stderr, "x7fe: thumb: %s (status %#x)\n", why, st);
	}
}

void thumb_reap(int wait)
{
	int i = 0, st;

	while (i < nzombies) {
		pid_t r = waitpid(zombies[i], &st, wait ? 0 : WNOHANG);

		if (r == 0) {
			i++;
			continue;
		}
		if (r < 0 && errno == EINTR)
			continue;
		if (r == zombies[i])
			tell(st);
		/* reaped (or not ours any more: ECHILD): off the list */
		zombies[i] = zombies[--nzombies];
	}
}

/* the decoder ends: killed (a no-op on one that ended), reaped at once if
 * it is gone already, else later */
static void drop(void)
{
	int st;

	if (J.pid > 0) {
		/* gone already (its answer came): its own status; else
		 * killed */
		if (waitpid(J.pid, &st, WNOHANG) == J.pid) {
			tell(st);
		} else if (kill(J.pid, SIGKILL),
			   waitpid(J.pid, &st, WNOHANG) == J.pid) {
			tell(st);
		} else {
			if (nzombies == ZOMBIES)
				thumb_reap(1);	/* all killed: quick */
			if (nzombies < ZOMBIES)
				zombies[nzombies++] = J.pid;
		}
	}
	if (J.fd >= 0)
		close(J.fd);
	free(J.buf);
	J.pid = -1;
	J.fd = -1;
	J.buf = NULL;
	J.got = 0;
}

void thumb_cancel(void)
{
	drop();
	thumb_reap(0);
}

int thumb_busy(void)
{
	return J.pid > 0;
}

#ifdef X7_THUMB_TEST
int thumb_last_status(void)
{
	return last_status;
}

int thumb_last_uid(void)
{
	return last_uid;
}
#endif

/* root/rel, a part at a time from root, never through a link: a folder
 * an app replaced with a link to somewhere else is refused, not followed.
 * Opened non-blocking (a FIFO would block the open), and only a regular
 * file of a sane size is kept. -1 or the file. */
static int open_under(const char *root, const char *rel)
{
	char buf[4096], *part, *next;
	struct stat st;
	int dfd, fd;
	size_t l = strlen(rel);

	if (!l || l >= sizeof(buf) || rel[0] == '/' || strchr(rel, '\\'))
		return -1;
	memcpy(buf, rel, l + 1);
	dfd = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dfd < 0)
		return -1;
	for (part = buf; ; part = next) {
		char *slash = strchr(part, '/');

		if (slash)
			*slash = 0;
		next = slash ? slash + 1 : NULL;
		if (!part[0] || !strcmp(part, ".") || !strcmp(part, "..")) {
			close(dfd);
			return -1;
		}
		if (!next)
			break;
		fd = openat(dfd, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW |
			    O_CLOEXEC);
		close(dfd);
		if (fd < 0)
			return -1;
		dfd = fd;
	}
	fd = openat(dfd, part, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY |
		    O_CLOEXEC);
	close(dfd);
	if (fd < 0)
		return -1;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
	    (uint64_t)st.st_size > THUMB_FILE_MAX ||
	    fcntl(fd, F_SETFL, 0) < 0) {
		close(fd);
		return -1;
	}
	return fd;
}

/* in the child, between fork and exec: only async-signal-safe calls (the
 * frontend may have other threads) */
static void child(const char *helper, char *const argv[], char *const envp[],
		  int in, int out)
{
	int a = fcntl(in, F_DUPFD, 10), b = fcntl(out, F_DUPFD, 10);

	/* stdin the picture, stdout the answer's pipe (dup2 also drops
	 * their close-on-exec), nothing else of the frontend's but stderr */
	if (a < 0 || b < 0 || dup2(a, 0) < 0 || dup2(b, 1) < 0)
		_exit(THUMB_EXIT_EXEC);
#ifdef SYS_close_range
	if (syscall(SYS_close_range, 3u, ~0u, 0u) != 0)
#endif
	{
		int fd;

		for (fd = 3; fd < 1024; fd++)
			close(fd);
	}
	execve(helper, argv, envp);
	_exit(THUMB_EXIT_EXEC);
}

int thumb_start(const char *helper, const char *root, const char *rel)
{
	return thumb_start_bg(helper, root, rel, -1);
}

int thumb_start_bg(const char *helper, const char *root, const char *rel,
		   int bg)
{
	static char abg[16];
#ifdef X7_THUMB_TEST
	static char a1[32], a2[32];
	char *argv[6] = { (char *)"x7-thumb", NULL, NULL, NULL, NULL, NULL };
	int n = 1;
	extern char **environ;
	/* the test build's decoder is sanitized: its options pass on */
	char **envp = environ;
#elif defined(X7_HEADLESS)
	char *argv[3] = { (char *)"x7-thumb", NULL, NULL };
	int n = 1;
	extern char **environ;
	char **envp = environ;
#else
	char *argv[3] = { (char *)"x7-thumb", NULL, NULL };
	int n = 1;
	char *envp[1] = { NULL };
#endif
	int p[2], in;

	thumb_cancel();
	if (!helper || helper[0] != '/' || !root || root[0] != '/' || !rel)
		return -1;
	/* no decoder: no picture, never a decode here */
	if (access(helper, X_OK)) {
		tell(THUMB_EXIT_EXEC << 8);
		return -1;
	}
	if (bg >= 0) {
		snprintf(abg, sizeof(abg), "--bg=%06X", bg & 0xFFFFFF);
		argv[n++] = abg;
	}
#ifdef X7_THUMB_TEST
	if (thumb_test_sleep_s) {
		snprintf(a1, sizeof(a1), "--sleep=%d", thumb_test_sleep_s);
		argv[n++] = a1;
	}
	if (thumb_test_spin)
		argv[n++] = (char *)"--spin";
	if (thumb_test_escape) {
		snprintf(a2, sizeof(a2), "--escape=%d", thumb_test_escape);
		argv[n++] = a2;
	}
#endif
	in = open_under(root, rel);
	if (in < 0)
		return -1;
	J.buf = malloc(sizeof(*J.buf));
	if (!J.buf || pipe2(p, O_CLOEXEC)) {
		close(in);
		drop();
		return -1;
	}
	J.pid = fork();
	if (J.pid == 0)
		child(helper, argv, envp, in, p[1]);
	close(in);
	close(p[1]);
	if (J.pid < 0) {
		close(p[0]);
		drop();
		return -1;
	}
	J.fd = p[0];
	fcntl(J.fd, F_SETFL, fcntl(J.fd, F_GETFL) | O_NONBLOCK);
	clock_gettime(CLOCK_MONOTONIC, &J.t0);
	if (!++job_no)
		job_no = 1;	/* 0 stays "none" */
	return 0;
}

unsigned thumb_job(void)
{
	return J.pid > 0 ? job_no : 0;
}

int thumb_poll(struct thumb *out)
{
	const size_t cap = sizeof(*J.buf);
	unsigned char *b;

	thumb_reap(0);
	if (J.pid <= 0)
		return THUMB_FAIL;
	b = (unsigned char *)J.buf;
	for (;;) {
		unsigned char extra;
		ssize_t k;

		/* the answer is exactly cap bytes and then the end */
		if (J.got < cap)
			k = read(J.fd, b + J.got, cap - J.got);
		else
			k = read(J.fd, &extra, 1);
		if (k > 0 && J.got >= cap) {
			drop();		/* more than any answer: not ours */
			return THUMB_FAIL;
		}
		if (k > 0) {
			J.got += (size_t)k;
			continue;
		}
		if (k < 0 && errno == EINTR)
			continue;
		if (k < 0 && errno == EAGAIN) {
			if (ms_since(&J.t0) > TIMEOUT_MS) {
				static int told;

				if (!told) {
					told = 1;
					fprintf(stderr, "x7fe: thumb: no answer "
						"from the picture decoder in "
						"%d ms\n", TIMEOUT_MS);
				}
				drop();
				return THUMB_FAIL;
			}
			return THUMB_WAIT;
		}
		break;		/* the end: the decoder is done (or gone) */
	}
	if (J.got != cap || J.buf->magic != THUMB_MAGIC || J.buf->ok != 1 ||
	    J.buf->w < 1 || J.buf->w > THUMB_W || J.buf->h < 1 ||
	    J.buf->h > THUMB_H) {
		last_uid = J.got == cap ? J.buf->uid : -1;
		drop();
		return THUMB_FAIL;
	}
	last_uid = J.buf->uid;
	out->w = J.buf->w;
	out->h = J.buf->h;
	memcpy(out->px, J.buf->px, (size_t)out->w * (size_t)out->h * 2);
	drop();
	return THUMB_DONE;
}
