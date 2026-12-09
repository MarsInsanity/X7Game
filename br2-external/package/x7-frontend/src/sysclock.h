// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * sysclock - the console's clock as the settings show and set it. There is
 * no battery-backed clock: the time is whatever the user set (or the
 * restored time of the last power-off), the local time is the system's,
 * with no time zones and no daylight saving.
 *
 * Setting the time also writes it to /boot/x7game/clock as
 * "YYYY-MM-DD HH:MM:SS", the same text `date -s` takes, so that the next
 * start can put it back. The test build stands in for both: the time is
 * X7FE_NOW (or the real one) plus the virtual clock, and setting it moves
 * an offset instead of the real clock.
 */
#ifndef X7_SYSCLOCK_H
#define X7_SYSCLOCK_H

#include <time.h>

#define SYSCLOCK_FIRST_YEAR	2025	/* an earlier year: not set */

/* the local time now */
void sysclock_now(struct tm *tm);
/* has the clock been set? (before 2025 the date is the system's default) */
int  sysclock_is_set(const struct tm *tm);
/* the clock shows 24 hours (sysconf clock_24h) rather than AM/PM */
int  sysclock_24h(void);
/* days in the month (month 1..12) */
int  sysclock_days_in(int year, int month);

/* Set the local time; 0 ok, -1 the clock could not be set, -2 it was set
 * but the file for the next start could not be written. */
int  sysclock_set(int year, int month, int day, int hour, int min, int sec);

#endif
