/* SIGTERM and SIGINT (RetroArch 0010): the patched handler and x7fb's
 * alive (quit.h, taken from the patched sources by run-tests.sh), driven by
 * real signals. One or several of them must leave the process running its
 * own shutdown - upstream's handler exit(1)s on the second without saving -
 * with x7fb reporting itself closed and the SIGALRM backstop set once. The
 * backstop's handler lets the first expiry pass (standby: the alarm counts
 * while RetroArch is stopped) and ends the process at the second. */
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t unix_sighandler_quit;

static int frontend_driver_get_signal_handler_state(void)
{
	return (int)unix_sighandler_quit;
}

typedef struct { bool quitting; } x7fb_video_t;

#include "quit.h"

static int fails;

static void check(bool ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		fails++;
}

int main(void)
{
	x7fb_video_t vid = { false };
	struct sigaction sa;
	unsigned left;

	sa.sa_handler = frontend_unix_sighandler;
	sa.sa_flags = SA_RESTART;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);

	check(x7fb_gfx_alive(&vid), "x7fb is alive before a signal");
	raise(SIGTERM);
	check(!x7fb_gfx_alive(&vid), "after a SIGTERM x7fb is closed: RetroArch quits");
	left = alarm(0);
	check(left > 0 && left <= 10, "the SIGALRM backstop is set");
	alarm(5);
	raise(SIGTERM);
	raise(SIGINT);
	raise(SIGTERM);
	check(true, "more SIGTERMs and SIGINTs do not end the shutdown");
	left = alarm(0);
	check(left > 0 && left <= 5, "and do not push the backstop further out");
	check(!x7fb_gfx_alive(&vid), "x7fb stays closed");

	sa.sa_handler = frontend_unix_quit_alarm;
	sigaction(SIGALRM, &sa, NULL);
	raise(SIGALRM);
	left = alarm(0);
	check(left > 0 && left <= 10, "the first expiry arms it once more");
	fflush(stdout);
	{
		pid_t pid = fork();
		int st = 0;

		if (pid == 0) {
			raise(SIGALRM);
			_exit(0);
		}
		waitpid(pid, &st, 0);
		check(WIFSIGNALED(st) && WTERMSIG(st) == SIGALRM,
			"the second ends the process");
	}
	return fails != 0;
}
