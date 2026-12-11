// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * frametime - the frame time readout, see frametime.h. Right to left it
 * follows the status bar to the left.
 */
/* rtl: mirrored */
#include <stdio.h>
#include <time.h>

#include "app.h"
#include "frametime.h"
#include "gfx.h"
#include "main.h"
#include "mirror.h"
#include "sysconf.h"

static int on;
static struct timespec t0;
static double worst_ms;		/* the slowest frame since the last second */
static double shown_ms;		/* what the readout says */
static long long next_at;	/* when it is updated */
static int changed;		/* the readout has a new number to show */

void frametime_reload(void)
{
	int was = on;

	on = sysconf_get_bool(SC_DEV_OPTIONS, 0) &&
	     sysconf_get_bool(SC_DEV_FRAMETIME, 0);
	if (on != was) {
		worst_ms = shown_ms = 0;
		next_at = 0;
		ui_seq++;
	}
}

int frametime_on(void)
{
	return on;
}

void frametime_begin(void)
{
	if (on)
		clock_gettime(CLOCK_MONOTONIC, &t0);
}

void frametime_end(void)
{
	struct timespec t1;
	double ms;

	if (!on)
		return;
	clock_gettime(CLOCK_MONOTONIC, &t1);
	ms = (double)(t1.tv_sec - t0.tv_sec) * 1000.0 +
	     (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
	if (ms > worst_ms)
		worst_ms = ms;
}

void frametime_tick(void)
{
	long long now;

	if (!on)
		return;
	now = now_ms();
	if (now < next_at)
		return;
	next_at = now + 1000;
	shown_ms = worst_ms;
	worst_ms = 0;
	/* only the readout's rows are drawn again (frame.c asks): a whole
	 * frame here would be the slowest one of every second, the very
	 * thing being measured */
	changed = 1;
}

int frametime_take_change(void)
{
	int c = changed;

	changed = 0;
	return c && on;
}

void frametime_draw(void)
{
	char buf[24];

	if (!on)
		return;
	snprintf(buf, sizeof(buf), "%.1f ms", shown_ms);
	rtl_text_end(634, 36, 12, C_INK2, buf);
}
