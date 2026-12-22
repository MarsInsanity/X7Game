// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * syspage - the System settings page and the pages under it: Time & date
 * and the Developer options. The pickers and the reset confirmation are
 * clockpick.c's and reset.c's.
 */
#ifndef X7_SYSPAGE_H
#define X7_SYSPAGE_H

#include "page.h"

extern const struct page_def pd_system;
extern const struct page_def pd_time;
extern const struct page_def pd_dev;

/* a Developer options run is still stepping (report or cache delete) */
int syspage_busy(void);

#endif
