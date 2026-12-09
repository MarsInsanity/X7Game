// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * battery - the battery as x7-hwmon tells it, in /run/x7-battery.state: a
 * smoothed percent (it only goes down while discharging and only up while
 * charging, where the kernel's capacity is one noisy sample per read) and
 * whether it charges. The file is read again only when it changed.
 */
#ifndef X7_BATTERY_H
#define X7_BATTERY_H

/* 1 and *pct (0..100), *charging (it charges now) and *charger (the
 * charger is plugged in; a full battery on the charger does not charge)
 * from the state file, each 0/1 or -1 when the file does not say; 0 when
 * there is no file or it has no percent yet (the first seconds after
 * boot): the caller then reads sysfs. */
int battery_from_state(int *pct, int *charging, int *charger);

#endif
