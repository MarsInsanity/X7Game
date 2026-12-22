// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * sysclock - reading and setting the time, see sysclock.h.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bootfile.h"
#include "i18n.h"
#include "sysclock.h"
#include "sysconf.h"
#ifdef X7_HEADLESS
#include "frameclock.h"
#endif

#define CLOCK_FILE	"/boot/x7game/clock"

#ifdef X7_HEADLESS
static long long offset_s;	/* what setting the time added */

/* the test build's time: X7FE_NOW ("YYYY-MM-DD HH:MM:SS") when it is set,
 * else the real time, plus the virtual clock and the offset */
static time_t fake_now(void)
{
	const char *e = getenv("X7FE_NOW");
	struct tm tm;
	time_t base;

	memset(&tm, 0, sizeof(tm));
	if (e && strptime(e, "%Y-%m-%d %H:%M:%S", &tm)) {
		tm.tm_isdst = -1;
		base = mktime(&tm);
		return base + (time_t)(now_ms() / 1000) + (time_t)offset_s;
	}
	return time(NULL) + (time_t)offset_s;
}
#endif

void sysclock_now(struct tm *tm)
{
#ifdef X7_HEADLESS
	time_t t = fake_now();

	localtime_r(&t, tm);
#else
	struct timespec ts;

	clock_gettime(CLOCK_REALTIME, &ts);
	localtime_r(&ts.tv_sec, tm);
#endif
}

int sysclock_is_set(const struct tm *tm)
{
	return tm->tm_year + 1900 >= SYSCLOCK_FIRST_YEAR;
}

int sysclock_24h(void)
{
	/* the user's choice when there is one (the 24-hour switch writes
	 * it; Reset all settings removes it), else the language's habit:
	 * 12 hours in English, 24 in the others. Arabic too for now:
	 * whether its default is 12-hour is the native review's call
	 * (docs/RTL-PLAN.md 5) */
	return sysconf_get_bool(SC_CLOCK_24H,
				strcmp(i18n_id(i18n_current()), "en") != 0);
}

int sysclock_days_in(int year, int month)
{
	static const int d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30,
				   31 };
	int leap = !(year % 4) && ((year % 100) || !(year % 400));

	if (month < 1 || month > 12)
		return 31;
	return d[month - 1] + (month == 2 && leap);
}

int sysclock_set(int year, int month, int day, int hour, int min, int sec)
{
	struct tm tm;
	char text[32];
	time_t t;

	memset(&tm, 0, sizeof(tm));
	tm.tm_year = year - 1900;
	tm.tm_mon = month - 1;
	tm.tm_mday = day;
	tm.tm_hour = hour;
	tm.tm_min = min;
	tm.tm_sec = sec;
	tm.tm_isdst = -1;
	t = mktime(&tm);
	if (t == (time_t)-1)
		return -1;
#ifdef X7_HEADLESS
	offset_s += (long long)t - (long long)fake_now();
#else
	{
		struct timespec ts;

		ts.tv_sec = t;
		ts.tv_nsec = 0;
		if (clock_settime(CLOCK_REALTIME, &ts))
			return -1;
	}
#endif
	snprintf(text, sizeof(text), "%04d-%02d-%02d %02d:%02d:%02d", year,
		 month, day, hour, min, sec);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: clock set %s\n", text);
#endif
	/* the clock for the next start (the console has no clock battery) */
	strcat(text, "\n");
	return bootfile_write(CLOCK_FILE, text) ? -2 : 0;
}
