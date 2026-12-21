// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * bugrep - Create bug report (Developer options): runs /usr/sbin/x7-bugreport
 * and says where the report went. Also the wait with a time limit that the
 * frontend's other helpers it waits for in a frame use (apps.c's RetroArch
 * reset).
 */
#ifndef X7_BUGREP_H
#define X7_BUGREP_H

#include <stddef.h>
#include <sys/types.h>

/* Run x7-bugreport (no arguments) and wait for it, two minutes at most.
 * Its exit status (0 written, 1/2 not), -1 when it could not be run or
 * took too long (it is stopped then); with 0, where holds the report's
 * path as the user finds it on the card ("x7game/logs/bugreport-....txt":
 * the /boot/ of the console left out). */
int bugrep_run(char *where, size_t n);

/* A child the frontend waits for in a frame, started with setpgid(0, 0)
 * in the child (its own process group): its exit status, or -1 when it
 * did not end within timeout_ms (the group is sent SIGTERM, a second
 * later SIGKILL, and the child reaped) or ended by a signal. A test build
 * takes the limit from X7FE_CHILD_TIMEOUT_MS. */
int child_wait(pid_t pid, int timeout_ms);

/* the same, calling tick() on every look while the child runs */
int child_wait_tick(pid_t pid, int timeout_ms, void (*tick)(void));

#endif
