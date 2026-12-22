// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * safestart - the frontend's side of x7-fe-start (/usr/libexec), init's
 * wrapper that falls back after crashes. In a safe start (X7FE_SAFE set)
 * the settings and the state file are neither read nor written: sysconf.c,
 * settings.c and launch.c look at the variable themselves.
 */
#ifndef X7_SAFESTART_H
#define X7_SAFESTART_H

/* the frontend is leaving on purpose: this start is no crash */
void safestart_done(void);

/* once a turn: the safe start's toast, once <unlocked>; and the error log
 * (X7FE_LOG, in RAM) cut to its tail when it has grown */
void safestart_tick(int unlocked);

#endif
