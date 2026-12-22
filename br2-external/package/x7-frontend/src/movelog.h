// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * movelog - where a slow frame of a Games page went, one line in the log a
 * bug report carries (fe_log()). A development build only (X7_VERSION
 * "dev..."): in a release nothing is timed.
 */
#ifndef X7_MOVELOG_H
#define X7_MOVELOG_H

#include <time.h>

/* the frame's waits on the card and the screen, added up where they
 * happen. on: 0 until movelog_begin() finds a development build */
struct x7mv {
	int on;
	int reads, builds;	/* pictures read, ledges built */
	long read_us, build_us;
	long vsync_us;
};
/* weak, as perf.h's: the builds with one of the sources alone (the unit
 * tests, libx7ui's fb.c) have it */
__attribute__((weak)) struct x7mv x7mv;

/* microseconds now, 0 when nothing is timed */
static inline long long mv_us(void)
{
	struct timespec t;

	if (!x7mv.on)
		return 0;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static inline void mv_read(long long t0)
{
	if (x7mv.on) {
		x7mv.reads++;
		x7mv.read_us += (long)(mv_us() - t0);
	}
}

static inline void mv_build(long long t0)
{
	if (x7mv.on) {
		x7mv.builds++;
		x7mv.build_us += (long)(mv_us() - t0);
	}
}

/* a frame (frame.c): its start, the end of its parts in this order, its
 * end with the lo rows it drew */
enum { MV_TICK, MV_LO, MV_UI, MV_N };

void movelog_begin(void);
void movelog_mark(int part);
void movelog_end(int dy0, int dy1);

#endif
