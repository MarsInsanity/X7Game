// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * apitest - libx7ui's C API, function by function, through x7ui.h alone
 * (the way an app uses it), in the test build. One case per run, named by
 * the first argument; what it saw is printed as "key=value" lines on
 * stdout, which run-tests.sh compares. Cases drive the buttons with
 * X7FE_SCRIPT like the other tests.
 */
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "x7ui.h"

static long long mono_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static volatile long long sig_at;

static void on_term(int sig)
{
	(void)sig;
	sig_at = mono_ms();	/* (clock_gettime is async-signal-safe) */
	x7ui_stop();
}

/* a real SIGTERM while the app waits for a button for ever: x7ui_key(-1)
 * must come back at once (the FN menu's Exit App is exactly this) */
static int c_keystop(void)
{
	long long back;
	int k;

	signal(SIGTERM, on_term);
	printf("ready\n");
	fflush(stdout);
	k = x7ui_key(-1);
	back = mono_ms();
	printf("key=%d\nstopped=%d\nlate_ms=%lld\n", k, x7ui_stopped(),
	       sig_at ? back - sig_at : -1);
	return 0;
}

struct acase {
	const char *name;
	int (*fn)(void);
	int needs_open;
};

static const struct acase cases[] = {
	{ "keystop", c_keystop, 1 },
};

int main(int argc, char **argv)
{
	unsigned i;
	int r;

	if (argc < 2)
		return 2;
	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		if (strcmp(argv[1], cases[i].name))
			continue;
		if (cases[i].needs_open && x7ui_open()) {
			fprintf(stderr, "apitest: %s\n", x7ui_error());
			return X7UI_ERROR;
		}
		r = cases[i].fn();
		if (cases[i].needs_open)
			x7ui_close();
		return r;
	}
	fprintf(stderr, "apitest: no case %s\n", argv[1]);
	return 2;
}
