// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * bugrep - Create bug report (Developer options): runs /usr/sbin/x7-bugreport
 * and says where the report went.
 */
#ifndef X7_BUGREP_H
#define X7_BUGREP_H

#include <stddef.h>

/* Run x7-bugreport (no arguments) and wait for it. Its exit status (0
 * written, 1/2 not), -1 when it could not be run; with 0, where holds
 * the report's path as the user finds it on the card ("x7game/logs/
 * bugreport-....txt": the /boot/ of the console left out). */
int bugrep_run(char *where, size_t n);

#endif
