// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * clockpick - the page that sets the date or the time: the fields side by
 * side, Left/Right pick a field, Up/Down change it (and wrap), A sets, B
 * cancels.
 */
#ifndef X7_CLOCKPICK_H
#define X7_CLOCKPICK_H

enum { PICK_DATE, PICK_TIME };

/* open the picker for the date or the time, with what the clock says now.
 * The time picker has an AM/PM field with the 12-hour clock. While the
 * clock was never set, the time picker starts with the date: a time on
 * 1970-01-01 would be no use. */
void pick_open(int what);

#endif
