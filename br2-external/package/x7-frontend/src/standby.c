// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * standby - waiting out x7-hwmon's standby, see standby.h.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <unistd.h>

#include "app.h"
#include "display.h"
#include "frame.h"
#include "games.h"
#include "i18n.h"
#include "input.h"
#include "main.h"
#include "security.h"
#include "standby.h"
#include "toast.h"

#define RUN_DIR		"/run"
#define CHECK_MS	100	/* how often the state file is looked at */
#define WAIT_MS		5000	/* the longest one poll() sleeps: the file is
				   read again then, even with no event */

static long long checked_at = -1000000;
static int was_on;

#ifndef X7_HEADLESS
/* the console: sleep until a file in /run is written or renamed into
 * place, or WAIT_MS passed; -1 a signal broke the wait */
static int wait_change(void)
{
	char path[600], buf[4096];
	struct pollfd pfd;
	static int fd = -1;
	int r;

	if (fd < 0) {
		fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
		if (fd >= 0) {
			path_of(path, sizeof(path), RUN_DIR);
			if (inotify_add_watch(fd, path, IN_CLOSE_WRITE |
					      IN_MOVED_TO) < 0) {
				close(fd);
				fd = -1;
			}
		}
	}
	if (fd < 0) {
		/* no inotify: a plain sleep of a few hundred ms */
		r = poll(NULL, 0, 500);
		return r < 0 && errno == EINTR ? -1 : 0;
	}
	pfd.fd = fd;
	pfd.events = POLLIN;
	r = poll(&pfd, 1, WAIT_MS);
	if (r < 0)
		return errno == EINTR ? -1 : 0;
	/* the events themselves do not matter: the file is read again */
	while (read(fd, buf, sizeof(buf)) > 0)
		;
	return 0;
}
#endif

/* the standby ended: the next frame is drawn whole */
static int woke(void)
{
	was_on = 0;
	/* a key held into the standby was let go in x7-hwmon's grab: the
	 * frontend never saw it, so it would repeat by itself now */
	input_release_all();
	force_next_full = 1;
	ui_seq++;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: standby woke t=%lld\n", now_ms());
#endif
	return 2;
}

int standby_hold(void)
{
	long long now = now_ms();

	if (!was_on && now - checked_at < CHECK_MS)
		return 0;
	checked_at = now;
	display_refresh();
	/* idle, and the dim could not be seen: say what comes (once a dim) */
	{
		static int told;

		if (display_dim_unseen() && display_off_s() > 0) {
			if (!told)
				set_toast(display_use_standby() ?
					  T("No button pressed: standby comes soon.") :
					  T("No button pressed: the console switches off soon."));
			told = 1;
		} else {
			told = 0;
		}
	}
	if (!display_in_standby())
		return was_on ? woke() : 0;
	if (!was_on) {
		was_on = 1;
		/* the play-time rest counted so far, on the card before the
		 * console sleeps: it may never wake (the battery runs out) */
		sec_play_flush();
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: standby hold t=%lld\n", now);
#endif
	}
	/* standby is console ON time: it counts toward the play-time rest
	 * (docs/SECURITY.md 5.2), in steps far below the rest's cap on one
	 * gap, so a long standby counts whole. The lock itself lifts when
	 * the frames come back (main.c) */
	sec_rest_tick(now);
#ifdef X7_HEADLESS
	/* the test build: the pass is skipped, the script goes on */
	return 1;
#else
	for (;;) {
		if (wait_change() < 0)
			return 1;	/* a signal: the loop looks at it */
		sec_rest_tick(now_ms());
		display_refresh();
		if (!display_in_standby())
			return woke();
	}
#endif
}
