// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * motion - the Reduce motion level, see motion.h for what it does.
 */
#include "motion.h"
#include "sysconf.h"

static int level;

void motion_set(int l)
{
	level = l < MOTION_OFF ? MOTION_OFF : l > MOTION_MAX ? MOTION_MAX : l;
}

void motion_init(void)
{
	motion_set(sysconf_get_int(SC_REDUCE_MOTION, MOTION_OFF));
}

int motion_level(void)
{
	return level;
}

float motion_speed(void)
{
	/* 1000 x: the longest move (about 2 s) is done in the first frame,
	 * even a quick one, and an easing scroll lands on its target */
	return level == MOTION_MAX ? 1000.0f : level == MOTION_MILD ? 2.0f :
	       1.0f;
}

float motion_float(void)
{
	return level == MOTION_MAX ? 0.0f : level == MOTION_MILD ? 0.5f :
	       1.0f;
}
