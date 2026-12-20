// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * spin - the model's turn on a new pick, see spin.h.
 */
#include "ease.h"
#include "motion.h"
#include "spin.h"

void spin_stop(struct spin *s)
{
	s->on = 0;
	s->swapped = 0;
	s->dir = 0;
	s->p = 0.0f;
}

void spin_start(struct spin *s, int dir)
{
	s->on = 1;
	s->swapped = 0;
	s->dir = dir >= 0 ? 1 : -1;
	s->p = 0.0f;
}

int spin_step(struct spin *s, double dt, int rested)
{
	int r = SPIN_MOVING;

	if (!s->on)
		return 0;
	s->p += (float)(dt * (double)motion_speed()) / SPIN_S;
	if (!s->swapped && s->p >= 0.5f) {
		if (!rested)
			s->p = 0.5f;	/* edge-on until the pick rests */
		else {
			s->swapped = 1;
			r |= SPIN_SWAP;
		}
	}
	if (s->swapped && s->p >= 1.0f)
		s->on = 0;
	return r;
}

float spin_angle(const struct spin *s)
{
	if (!s->on)
		return 0.0f;
	if (!s->swapped)
		return (float)s->dir * 90.0f * ease_foli(s->p / 0.5f);
	return -(float)s->dir * 90.0f *
	       (1.0f - ease_losi((s->p - 0.5f) / 0.5f));
}
