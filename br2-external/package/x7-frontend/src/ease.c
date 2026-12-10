// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ease - the motion curves, see ease.h.
 */
#include <math.h>

#include "ease.h"

#define STEPS	256	/* the table's points; between them, a line */
#define REJOIN_MAX	(STEPS * 9 / 10)	/* a retargeted glide keeps
						   at least a tenth of its
						   time to slow down in */

static const float ctrl[EASE_COUNT][4] = {
	{ 0.4f, 0.0f, 0.2f, 1.0f },	/* FastOutSlowIn */
	{ 0.0f, 0.0f, 0.2f, 1.0f },	/* LinearOutSlowIn */
	{ 0.4f, 0.0f, 1.0f, 1.0f },	/* FastOutLinearIn */
};

static float table[EASE_COUNT][STEPS + 1];

/* one coordinate of the cubic from 0 to 1 with control values a, b */
static float bez(float a, float b, float s)
{
	float u = 1.0f - s;

	return 3.0f * u * u * s * a + 3.0f * u * s * s * b + s * s * s;
}

/* y at x: the curve's parameter for x by bisection (x grows with it),
 * done once per table point */
static float solve(const float *c, float x)
{
	float lo = 0.0f, hi = 1.0f, s = x;
	int i;

	for (i = 0; i < 40; i++) {
		s = (lo + hi) * 0.5f;
		if (bez(c[0], c[2], s) < x)
			lo = s;
		else
			hi = s;
	}
	return bez(c[1], c[3], s);
}

void ease_init(void)
{
	int k, i;

	for (k = 0; k < EASE_COUNT; k++) {
		for (i = 0; i <= STEPS; i++)
			table[k][i] = solve(ctrl[k], (float)i / STEPS);
		table[k][0] = 0.0f;
		table[k][STEPS] = 1.0f;
	}
}

float ease(int curve, float t)
{
	float f;
	int i;

	if (t <= 0.0f)
		return 0.0f;
	if (t >= 1.0f)
		return 1.0f;
	f = t * STEPS;
	i = (int)f;
	f -= (float)i;
	return table[curve][i] + (table[curve][i + 1] - table[curve][i]) * f;
}

/* FastOutSlowIn's slope at t, from the table */
static float fosi_slope(float t)
{
	const float h = 1.0f / STEPS;

	return (ease_fosi(t + h) - ease_fosi(t - h)) / (2.0f * h);
}

/* Where a glide over the distance left joins FastOutSlowIn so as to move
 * at the speed v it has now (both per unit of the glide's time, v > 0
 * toward the target): from s on, the curve's speed for that distance is
 * left / (1 - e(s)) * e'(s). The first table point that reaches v; the
 * curve only slows down after it, so it does not overshoot. */
static float rejoin(float v, float left)
{
	const float *c = table[EASE_FOSI];
	int i;

	for (i = 1; i < REJOIN_MAX; i++) {
		float slope = (c[i + 1] - c[i - 1]) * (STEPS / 2.0f);

		if (slope * left >= v * (1.0f - c[i]))
			break;
	}
	return (float)i / STEPS;
}

int glide_step(struct glide *g, float *pos, float target, double dt,
	       float dur)
{
	if (*pos == target) {
		/* at rest (a target moved along with the value, as the
		 * endless carousel does, is no new glide) */
		g->to = target;
		g->t = 1.0f;
		g->live = 1;
		return 0;
	}
	if (!g->live || g->to != target || g->t >= 1.0f) {
		float s = 0.0f, e;

		/* a new target while it moves the same way (a button held
		 * down, or pressed near the end): it goes on at the speed
		 * it has instead of starting again from rest; from is set
		 * so that it is where it is now */
		if (g->live && g->t < 1.0f) {
			float v = (g->to - g->from) * fosi_slope(g->t);
			float left = target - *pos;

			if (v * left > 0.0f)
				s = rejoin(fabsf(v), fabsf(left));
		}
		e = ease_fosi(s);
		g->from = (*pos - target * e) / (1.0f - e);
		g->to = target;
		g->t = s;
		g->live = 1;
	}
	g->t += (float)(dt / dur);
	if (g->t >= 1.0f) {
		*pos = target;
		return 1;	/* one last frame where it lands */
	}
	*pos = g->from + (g->to - g->from) * ease_fosi(g->t);
	return 1;
}
