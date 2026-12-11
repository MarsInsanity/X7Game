// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * pinpick - the PIN wheel: one page for entering the PIN, whether it is
 * the start-up lock, the play-time lock, a change in Settings or a
 * confirmation before something the PIN guards (docs/SECURITY.md 3.4).
 *
 * The wheel is the console's own picker shape: a row of digit slots,
 * Left/Right which slot, Up/Down that digit 0-9 (wrapping at the ends),
 * A the next slot (on the last: enter), START enter, B back one slot
 * (cancel on the first). Digits are shown, not masked: the screen is only
 * readable from in front.
 *
 * Two ways up:
 *  - over a Settings page (nav.c): pinpick_open() opens the wheel as a
 *    page of its own, with a done() callback when it is over;
 *  - the whole screen (main.c's ST_LOCK): pinpick_lock_start(), fed by
 *    pinpick_lock_key() and drawn by pinpick_lock_draw().
 *
 * Nothing here stores anything: security.c does; the wheel asks it and
 * acts on what it returns.
 */
#ifndef X7_PINPICK_H
#define X7_PINPICK_H

/* what the wheel asks for, over a Settings page */
enum pp_flow {
	PP_VERIFY,	/* the current PIN: remove it, confirm something */
	PP_SET,		/* a new PIN: its length (4, 5 or 6), then the
			   digits twice */
	PP_CHANGE,	/* the current PIN, then a new one (the length is
			   asked again) */
};

/* the whole-screen lock (main.c's ST_LOCK) */
enum pp_lock {
	PP_LOCK_BOOT,	/* "Lock at start-up" is on (a PIN) and child mode
			   is off (or the security file cannot be read):
			   the wheel before anything else. Child mode
			   starts without it */
	PP_LOCK_PLAY,	/* the play time is over: the lock screen */
	PP_LOCK_CHILD,	/* leaving child mode: the PIN, then it is off */
};

/* the wheel is over: ok 1 the PIN matched (or the new PIN was stored),
 * 0 the user backed out (B on the first slot). ctx is what the opener
 * passed. */
typedef void (*pp_done)(int ok, void *ctx);

/* Over the Settings page that is up: the wheel opens as a page of its
 * own (breadcrumb "PIN"). When the wheel is over it closes first, then
 * done() runs - done() may open a page of its own. */
void pinpick_open(int flow, pp_done done, void *ctx);
/* PP_SET with the start-up lock the new PIN comes with (boot_lock 1: on,
 * as PP_SET's; 0: off, a PIN made to turn child mode on - docs/SECURITY.md
 * 4.2). A PIN already there is changed, its lock kept. */
void pinpick_open_new(int boot_lock, pp_done done, void *ctx);

/* Confirm the PIN before something it guards (the "USB debug shell" row
 * while a PIN is set): the same wheel over the page that is up, with the
 * opener's own breadcrumb title. */
void sec_confirm_pin(const char *title, pp_done done, void *ctx);

/* The whole screen: main.c starts the lock, feeds it the buttons and
 * draws it. done() runs when the lock is over and the console is usable
 * again (the PIN matched and nothing is up, "New day" was done, or -
 * PP_LOCK_CHILD only - B backed out). */
void pinpick_lock_start(int mode, pp_done done, void *ctx);
/* a button: the lock owns every button while it is up, so nothing to
 * report back */
void pinpick_lock_key(int k);
/* the whole frame: the wheel, the lock's lines and the hints */
void pinpick_lock_draw(void);
/* the screen has something new to show since the last draw: a key
 * changed it, or a counter on it counted. main.c's frame loop draws and
 * presents only then; an idle lock stays still */
int pinpick_lock_dirty(void);
/* the lock is over from outside (the rest finished and lifted it, or
 * something else ended the lock): the wheel forgets what it held and
 * done() runs, as when the wheel ended it itself */
void pinpick_lock_stop(void);
/* the lock's view right now: PP_LOCK_BOOT, PP_LOCK_PLAY or PP_LOCK_CHILD,
 * 0 when no lock is up. The main loop reads it to know when the rest
 * completing lifts the screen: only the play-time view closes by itself
 * (the start-up PIN must still be entered, and the wheel switches to the
 * play-time view once the allowance shows there). */
int pinpick_lock_mode(void);

#endif