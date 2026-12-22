// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * frameclock - the clock every layer times things by. Each program defines
 * it itself (main.c; x7ui_core.c for x7ui and libx7ui). The test build's
 * is a virtual one, moved on by the main loop.
 */
#ifndef X7_FRAMECLOCK_H
#define X7_FRAMECLOCK_H

#ifdef X7_HEADLESS
extern long long vm_now;	/* the test build's virtual clock */
#endif

long long now_ms(void);

#endif
