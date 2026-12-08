// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * input - the pad: the "X7 Game Gamepad" virtual pad (x7-padd) or raw
 * button devices, plus the poll interval switch (pad_poll). Copied from
 * x7-browser.c, but non-blocking: input_poll() waits at most a timeout.
 */
#ifndef X7_INPUT_H
#define X7_INPUT_H

enum {
	K_UP, K_DOWN, K_LEFT, K_RIGHT, K_A, K_B, K_X, K_Y, K_L1, K_R1,
	K_L2, K_R2, K_START, K_SELECT, K_COUNT,
};

void input_open(int wait_ms);	/* virtual pad within wait_ms, else raw */
void input_close(void);
int  input_poll(int timeout_ms);	/* next key press, or -1 */
void pad_poll(int ms);		/* the pad's sampling interval */

#ifdef X7_HEADLESS
/* The test script (X7FE_SCRIPT) drives the program instead of the pad:
 * input.c parses it, runs it from input_poll() and calls script_snapshot()
 * (main.c) for s<name> tokens. The virtual clock in main.c advances 16 ms
 * per loop iteration; w<ms> tokens wait that long in 16 ms steps. */
void script_snapshot(const char *name);	/* s<name>: hi -> PPM */
int  script_done(void);			/* 1 when the script says quit */
#endif

#endif