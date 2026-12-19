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
 * exec the program, so pidof cubevol finds it). The console ends a game by
 * sending SIGTERM (and, as the box passes them on, SIGINT, SIGHUP, SIGQUIT,
 * SIGUSR1 and SIGUSR2) to every process of the box at once, and the box
 * ends when this one does. So while it waits for the program, these signals
 * are only recorded here (the program has them at their default, in the
 * child), and it is a subreaper: what the script started and left behind
 * when its shell ended (the port itself, saving its state at the SIGTERM)
 * becomes its child (and is reaped as it ends, as process 1 of the box
 * would: a zombie counts against the box's process limit). Only a signal the
 * console sent counts (from outside the box, from process 1, or from what
 * started this), not one a script sends to cubevol. After the program ends,
 * if one came (also one held back until the program was started: the program
 * is told then), it
 * waits for all of them to end too (the console's SIGKILL, a few seconds
 * later, is the limit); without one it ends at once, so that what a script
 * left running in the background cannot hold the box up. It ends as the
 * program did: with its exit status, and when the program died of a signal
 * by dying of the same signal (so that the console sees "asked to leave",
 * not an error), 128 + the signal only where that does not end it.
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
#include <sys/prctl.h>
#include <sys/resource.h>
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

/* the signals the box passes on to every process, with a program running */
static const int fwd_sigs[] = { SIGTERM, SIGINT, SIGHUP, SIGQUIT, SIGUSR1, SIGUSR2 };
#define NFWD	(sizeof(fwd_sigs) / sizeof(fwd_sigs[0]))

static volatile sig_atomic_t stop_req, stop_sig;

/*
 * A stop request is one the console made: from outside the box (the sender
 * is not in its PID namespace: si_pid 0), or process 1 passing it on (1), or
 * whatever started this (its parent: x7-sandbox, or a test). One from the
 * script or a program it started (a "kill 0" at its end, a killall cubevol)
 * is no request of the console's and ends nothing early. Only a kill()
 * (SI_USER): rt_sigqueueinfo() lets a process of the same user write any
 * si_pid with a negative si_code, which the kernel never lets it forge as
 * SI_USER.
 */
static void on_stop(int sig, siginfo_t *si, void *ctx)
{
	(void)ctx;
	if (si->si_code == SI_USER &&
	    (si->si_pid == 0 || si->si_pid == 1 || si->si_pid == getppid())) {
		stop_sig = sig;
		stop_req = 1;
	}
}

/* end as the program did: the same signal, if it died of one */
static void __attribute__((noreturn)) mirror(int st)
{
	if (WIFSIGNALED(st)) {
		int sig = WTERMSIG(st);
		struct rlimit nocore = { 0, 0 };
		sigset_t none;

		setrlimit(RLIMIT_CORE, &nocore);
		signal(sig, SIG_DFL);
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		raise(sig);
		_exit(128 + sig);	/* (it did not end us) */
	}
	_exit(WIFEXITED(st) ? WEXITSTATUS(st) : 0);
}

/* the program: its own signals, no segment, then exec */
static void run_child(char **argv, const sigset_t *old)
{
	size_t k;
	int e;

	if (PAD.word)
		shmdt((const void *)PAD.word);
	for (k = 0; k < NFWD; k++)
		signal(fwd_sigs[k], SIG_DFL);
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
	size_t k;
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

	/* the signals are ours to take; with a program they are only noted
	 * (blocked until the program is started, and in the button thread) */
	sigemptyset(&block);
	if (prog) {
		for (k = 0; k < NFWD; k++)
			sigaddset(&block, fwd_sigs[k]);
	} else {
		sigaddset(&block, SIGTERM);
		sigaddset(&block, SIGINT);
		sigaddset(&block, SIGHUP);
	}
	sigprocmask(SIG_BLOCK, &block, &old);
	memset(&sa, 0, sizeof(sa));
	if (prog) {
		sa.sa_sigaction = on_stop;
		sa.sa_flags = SA_SIGINFO;
	} else {
		sa.sa_handler = on_signal;
	}
	sigemptyset(&sa.sa_mask);
	if (prog) {
		for (k = 0; k < NFWD; k++)
			sigaction(fwd_sigs[k], &sa, NULL);
		/* what the script leaves behind comes to us, not to process 1
		 * (a kernel without it: as before, the box ends at once) */
		prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0);
	} else {
		sigaction(SIGTERM, &sa, NULL);
		sigaction(SIGINT, &sa, NULL);
		sigaction(SIGHUP, &sa, NULL);
	}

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
	/* a signal held since before the program existed (the box signalled
	 * everyone then) arrives now: the program is told too */
	sigprocmask(SIG_SETMASK, &old, NULL);
	if (stop_req)
		kill(pid, stop_sig);
	/*
	 * Every child is waited for, not only the program: what it left behind
	 * is ours (subreaper) and would stay a zombie for the whole session,
	 * each one counting against the box's process limit, where process 1
	 * of the box reaped them as they ended.
	 */
	for (;;) {
		int st;
		pid_t w = waitpid(-1, &st, 0);

		if (w == pid) {
			status = st;
			break;
		}
		if (w < 0 && errno != EINTR)
			break;		/* (no child left: cannot be) */
	}
	if (stop_req) {
		int other;

		/* asked to leave: what the script started may still be saving,
		 * and is ours now (until none is left, or the console's SIGKILL) */
		while (waitpid(-1, &other, 0) >= 0 || errno == EINTR)
			;
	}
	release(th);
	mirror(status);

run_unserved:
	prctl(PR_SET_CHILD_SUBREAPER, 0, 0, 0, 0);	/* (kept over exec) */
	sigprocmask(SIG_SETMASK, &old, NULL);
	for (k = 0; k < NFWD; k++)
		signal(fwd_sigs[k], SIG_DFL);
	execvp(prog[0], prog);
	logmsg("cannot run %s: %s", prog[0], strerror(errno));
	return errno == ENOENT ? 127 : 126;
}
