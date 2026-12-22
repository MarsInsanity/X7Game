// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * movelog - see movelog.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "games.h"
#include "launch.h"
#include "movelog.h"
#include "sysinfo.h"
#include "views.h"

#define SLOW_MS		50
#define LINES_MAX	60	/* a run's: the log is on the card */

static long min_ms = SLOW_MS;
static int lines;
static long long t0, cpu0, at[MV_N];

static long long cpu_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
	return (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void decide(void)
{
#ifdef X7_HEADLESS
	/* the test build: only when asked, from this many ms */
	const char *e = getenv("X7FE_MOVELOG");

	if (e) {
		min_ms = atol(e);
		x7mv.on = 1;
	}
#else
	char v[64];

	sysinfo_version(v, sizeof(v));
	x7mv.on = !strncmp(v, "dev", 3);
#endif
}

void movelog_begin(void)
{
	static int decided;

	if (!decided) {
		decided = 1;
		decide();
	}
	if (!x7mv.on)
		return;
	memset(&x7mv, 0, sizeof(x7mv));
	x7mv.on = 1;
	memset(at, 0, sizeof(at));
	cpu0 = cpu_us();
	t0 = mv_us();
}

void movelog_mark(int part)
{
	if (x7mv.on)
		at[part] = mv_us();
}

void movelog_end(int dy0, int dy1)
{
	const struct gsystem *s;
	long long now, last, part[MV_N];
	int i, page, home = state == ST_HOME;

	if (!x7mv.on || lines >= LINES_MAX)
		return;
	now = mv_us();
	page = views_page_up();
	if (now - t0 < (long long)min_ms * 1000 || page < 0 ||
	    (!home && state != ST_GAME))
		return;
	for (i = 0, last = t0; i < MV_N; i++) {
		part[i] = at[i] ? at[i] - last : 0;
		last = at[i] ? at[i] : last;
	}
	s = games_get(home ? sel_sys : cur_sys);
	lines++;
	(void)fe_log("slow frame %lld ms (cpu %lld): tick %lld, 3D %lld, "
		     "page %lld, present %lld (vsync %ld); %d pictures read "
		     "%ld ms, %d ledges built %ld ms; rows %d-%d; %s %s %s "
		     "#%d", (now - t0) / 1000, (cpu_us() - cpu0) / 1000,
		     part[MV_TICK] / 1000, part[MV_LO] / 1000,
		     part[MV_UI] / 1000, (now - last) / 1000,
		     x7mv.vsync_us / 1000, x7mv.reads, x7mv.read_us / 1000,
		     x7mv.builds, x7mv.build_us / 1000,
		     dy0 < dy1 ? 2 * dy0 : 0, dy0 < dy1 ? 2 * dy1 : 0,
		     view_of(page)->id, home ? "home" : "games",
		     s ? s->folder : "-", (home ? sel_sys : sel_game) + 1);
}
