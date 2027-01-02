// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * input - the pad: the "X7 Game Gamepad" virtual pad (x7-padd) or raw
 * button devices, plus the poll interval switch (pad_poll). Copied from
 * x7-browser.c, but non-blocking: input_poll() waits at most a timeout.
 */
#ifndef X7_INPUT_H
#define X7_INPUT_H

#include <poll.h>

enum {
	K_UP, K_DOWN, K_LEFT, K_RIGHT, K_A, K_B, K_X, K_Y, K_L1, K_R1,
	K_L2, K_R2, K_START, K_SELECT, K_COUNT,
};

void input_open(int wait_ms);	/* virtual pad within wait_ms, else raw */
void input_open_raw(void);	/* the raw button devices only (x7ui) */
int  input_ndev(void);		/* button devices open now */
int  input_held(int k);	/* 1 while button k is down */
void input_close(void);
int  input_poll(int timeout_ms);	/* next key press, or -1 */
void pad_poll(int ms);		/* the pad's sampling interval */
/* forget every button held, its auto-repeat and the presses not taken yet:
 * after x7-hwmon's standby, whose grab took the releases (a key held into
 * the standby would repeat by itself after it) */
void input_release_all(void);

/* 1 while FN (BTN_MODE) is held. FN is no K_* key: the Game Switcher's
 * hold on Home watches it (docs/GAME-SWITCHER.md), and the gamepad tester
 * takes its transition edges, so x7ui's button count stays what it was. */
int  input_fn_held(void);

/* Button transitions since the last take, for a page that samples held
 * state less often than input_poll() runs. Each take returns the pending
 * count (saturated at 255) and clears it; input_edges_clear() drops all and
 * any queued native press. */
void input_edges_clear(void);
int  input_take_release(int k);
int  input_take_fn_press(void);
int  input_take_fn_release(void);
/* A release peek does not consume the edge. Press serials are monotonic and
 * stay across input_edges_clear(); k=-1 asks for FN, not an ordinary key. */
int  input_peek_release(int k);
unsigned long long input_press_seq(int k);

/*
 * While a game runs: every input device is read beside the emulator, which
 * loses nothing, to see a tap of FN; while the in-game menu is up the pad is
 * grabbed, so that its presses reach only the menu. Not to be used while
 * the reader above is open.
 */
#define WATCH_MAX	16
void watch_open(void);
void watch_close(void);			/* also gives the pad back */
int  watch_fds(struct pollfd *fds, int max);	/* what to wait on */
int  watch_read(void);			/* take in what is there; 1: FN
					   was tapped */
/* the menu has grabbed the raw button devices (there is no virtual pad):
 * x7-hwmon cannot see the presses then. The test build says so when
 * X7FE_RAWPAD is set. */
/* What the events say about FN right now (launch_fnhold.c's FN hold, and its
 * log): FN is down, something else was pressed since it went down (and the
 * first such key code - 0x10000 + the axis for a hat - and the name of the
 * device it came from), and when FN went down by the events' own clock. */
void watch_fn_info(int *down, int *other, long long *since_ms, int *code,
		   const char **dev);
/* the Game Switcher's hold time: a tap of FN is shorter than the hold */
void watch_set_tap_ms(int hold_ms);
int  watch_raw_grab(void);
void watch_menu(int on);		/* grab the pad and collect its
					   presses, or give it back */
int  watch_key(void);			/* the next one (with auto-repeat),
					   or -1 */
int  watch_wait_ms(void);		/* until the next repeat, or -1 */

#ifdef X7_HEADLESS
/* The test script (X7FE_SCRIPT) drives the program instead of the pad:
 * input.c parses it, runs it from input_poll() and calls script_snapshot()
 * (main.c) for s<name> tokens. The virtual clock in main.c advances 16 ms
 * per loop iteration; w<ms> tokens wait that long in 16 ms steps. */
void script_snapshot(const char *name);	/* s<name>: hi -> PPM */
int  script_done(void);			/* 1 when the script says quit */
/* a step of the script that takes no button (its waits, snapshots): what a
 * toast does that reads none */
void input_script_tick(void);
/* While a (fake) game runs, watch_read() runs the script: FN is a tap, and
 * the s<name> and !<what> tokens go to launch_play.c, which knows the game. */
void script_game(const char *token);
#endif

#endif