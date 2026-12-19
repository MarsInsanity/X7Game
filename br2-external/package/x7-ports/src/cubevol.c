// SPDX-License-Identifier: Zlib
/*
 * cubevol - TreeFrogUI's button daemon, on X7 Game.
 *
 * On the stock firmware /usr/bin/cubevol keeps the System V shared memory
 * word (ftok("/tmp/joy_key", 'a')) that TreeFrogUI's ports and launcher
 * scripts read their buttons from. A launcher script (roms/ports/<Name>.sh)
 * starts it itself when no cubevol is running (pidof cubevol), so on X7 Game
 * the box starts the script under it instead, and the program the script
 * starts (pico8_emu, say) finds the segment like it would there. This is that
 * daemon: the buttons are read from the pad's event devices by x7-joykey.h,
 * the code x7-tfdriver.so keeps the word with in the ports it is preloaded
 * into.
 *
 *   cubevol                    serve until SIGTERM or SIGINT, then remove the
 *                              segment
 *   cubevol -- PROGRAM [ARG..] serve, run PROGRAM, wait for it, remove the
 *                              segment, exit with its status (128 + the
 *                              signal when it was killed)
 *
 * The segment is 64 bytes (the stock daemon's; the ports attach it with 4 or
 * 8), created exclusively with mode 0600. When one exists:
 *   - a process is attached to it: another cubevol (or x7-tfdriver.so) serves
 *     it. Without a program this exits 0; with one it runs the program, which
 *     then has the buttons the other one serves.
 *   - nothing is attached: a process of this user's that died. It is taken
 *     over, or removed and made again when it is smaller than 64 bytes
 *     (a segment cannot grow).
 * One that is not this user's, or cannot be made, is not served: a program
 * is run all the same (it has no buttons), the daemon alone exits 1.
 *
 * The serving process is the one that keeps the name cubevol (it does not
 * exec the program, so pidof cubevol finds it). While it waits for the
 * program it ignores SIGTERM, SIGINT and SIGHUP: when the console ends the
 * game it signals the whole group, and the program (which gets them back at
 * their default in the child) ends, then the daemon with its status, a
 * moment after: the buttons are served until the very end.
 *
 * Built with -DX7TF_TEST (tests/ports) the segment's file and the input
 * folder come from the environment (X7TF_JOYKEY, X7TF_INPUT).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "x7-joykey.h"

#define SEG_SIZE	64

static void logmsg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logmsg(const char *fmt, ...)
{
	va_list ap;

	fputs("cubevol: ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

enum { SERVE = 1, ELSEWHERE = 0, FAILED = -1 };

static int shmid = -1;

/* the segment: made, or taken over from a dead process of this user's, or
 * somebody else's already (ELSEWHERE) */
static int claim(void)
{
	const char *path = JOYKEY_PATH;
	struct shmid_ds ds;
	key_t key;
	void *mem;
	int fd, tries;

	fd = open(path, O_RDONLY | O_CREAT | O_CLOEXEC, 0644);
	if (fd >= 0)
		close(fd);
	key = ftok(path, 'a');
	if (key == (key_t)-1) {
		logmsg("no key for %s: %s", path, strerror(errno));
		return FAILED;
	}
	for (tries = 0; tries < 2; tries++) {
		shmid = shmget(key, SEG_SIZE, IPC_CREAT | IPC_EXCL | 0600);
		if (shmid >= 0)
			break;
		if (errno != EEXIST) {
			logmsg("cannot make the segment: %s", strerror(errno));
			return FAILED;
		}
		/* (a size of 0 asks for the segment whatever its size) */
		shmid = shmget(key, 0, 0);
		if (shmid < 0 || shmctl(shmid, IPC_STAT, &ds) < 0) {
			shmid = -1;
			if (errno == ENOENT)
				continue;	/* removed since: again */
			logmsg("cannot look at the segment: %s", strerror(errno));
			return FAILED;
		}
		if (ds.shm_nattch) {
			shmid = -1;
			return ELSEWHERE;
		}
		if (ds.shm_perm.uid != geteuid()) {
			shmid = -1;
			logmsg("the segment belongs to user %u", (unsigned)ds.shm_perm.uid);
			return FAILED;
		}
		if (ds.shm_segsz >= SEG_SIZE)
			break;			/* a dead one that is big enough */
		/* a dead small one: it cannot grow, so it is made again */
		shmctl(shmid, IPC_RMID, NULL);
		shmid = -1;
	}
	if (shmid < 0) {
		logmsg("cannot make the segment");
		return FAILED;
	}
	mem = shmat(shmid, NULL, 0);
	if (mem == (void *)-1) {
		logmsg("cannot attach the segment: %s", strerror(errno));
		shmctl(shmid, IPC_RMID, NULL);
		shmid = -1;
		return FAILED;
	}
	memset(mem, 0, SEG_SIZE);
	PAD.word = mem;
	return SERVE;
}

static void release(pthread_t th)
{
	int i;

	PAD.stop = 1;
	pthread_join(th, NULL);
	for (i = PAD.ndev - 1; i >= 0; i--)
		drop_device(i);
	if (PAD.word) {
		shmdt((const void *)PAD.word);
		PAD.word = NULL;
	}
	if (shmid >= 0) {
		shmctl(shmid, IPC_RMID, NULL);
		shmid = -1;
	}
}

static volatile sig_atomic_t done;

static void on_signal(int sig)
{
	(void)sig;
	done = 1;
}

/* the program: its own signals, no segment, then exec */
static void run_child(char **argv, const sigset_t *old)
{
	int e;

	if (PAD.word)
		shmdt((const void *)PAD.word);
	signal(SIGTERM, SIG_DFL);
	signal(SIGINT, SIG_DFL);
	signal(SIGHUP, SIG_DFL);
	sigprocmask(SIG_SETMASK, old, NULL);
	execvp(argv[0], argv);
	e = errno;
	logmsg("cannot run %s: %s", argv[0], strerror(e));
	_exit(e == ENOENT ? 127 : 126);
}

int main(int argc, char **argv)
{
	sigset_t block, old;
	struct sigaction sa;
	pthread_t th;
	char **prog = NULL;
	int status = 0, r;
	pid_t pid;

	if (argc == 1) {
		/* the daemon alone */
	} else if (argc >= 3 && strcmp(argv[1], "--") == 0) {
		prog = argv + 2;
	} else {
		fprintf(stderr, "usage: cubevol [-- PROGRAM [ARGUMENT]...]\n");
		return 2;
	}

	r = claim();
	if (r != SERVE) {
		if (prog) {
			execvp(prog[0], prog);
			logmsg("cannot run %s: %s", prog[0], strerror(errno));
			return errno == ENOENT ? 127 : 126;
		}
		return r == ELSEWHERE ? 0 : 1;
	}

	/* the signals are ours to take (and, with a program, to leave to it) */
	sigemptyset(&block);
	sigaddset(&block, SIGTERM);
	sigaddset(&block, SIGINT);
	sigaddset(&block, SIGHUP);
	sigprocmask(SIG_BLOCK, &block, &old);
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = prog ? SIG_IGN : on_signal;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);

	if (pthread_create(&th, NULL, pump, NULL) != 0) {
		logmsg("cannot start the button thread");
		PAD.word = NULL;
		shmctl(shmid, IPC_RMID, NULL);
		if (prog)
			goto run_unserved;
		return 1;
	}

	if (!prog) {
		/* (blocked until sigsuspend: a signal cannot slip in between
		 * the test and the wait) */
		while (!done)
			sigsuspend(&old);
		release(th);
		return 0;
	}

	pid = fork();
	if (pid < 0) {
		logmsg("cannot start %s: %s", prog[0], strerror(errno));
		release(th);
		return 126;
	}
	if (pid == 0)
		run_child(prog, &old);
	sigprocmask(SIG_SETMASK, &old, NULL);
	while (waitpid(pid, &status, 0) < 0) {
		if (errno != EINTR) {
			status = 0;
			break;
		}
	}
	release(th);
	if (WIFSIGNALED(status))
		return 128 + WTERMSIG(status);
	return WIFEXITED(status) ? WEXITSTATUS(status) : 0;

run_unserved:
	sigprocmask(SIG_SETMASK, &old, NULL);
	signal(SIGTERM, SIG_DFL);
	signal(SIGINT, SIG_DFL);
	signal(SIGHUP, SIG_DFL);
	execvp(prog[0], prog);
	logmsg("cannot run %s: %s", prog[0], strerror(errno));
	return errno == ENOENT ? 127 : 126;
}
