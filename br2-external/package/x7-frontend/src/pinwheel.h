// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * pinwheel - the console's digit wheel for a PIN (docs/SECURITY.md 3.4):
 * a row of digit slots, Left/Right the slot, Up/Down the digit 0-9
 * (wrapping), A the next slot (on the last: enter), START enter, B back a
 * slot (cancel on the first). The same wheel and status line the frontend
 * draws (pinpick.c) and libx7ui's x7ui_pinpad() puts up in an app.
 *
 * Nothing here stores or checks a PIN: the caller asks security.c (or its
 * own callback) and acts on what it returns.
 */
#ifndef X7_PINWHEEL_H
#define X7_PINWHEEL_H

#include <stddef.h>

#define PW_MIN	4	/* slots of the shortest PIN (SEC_PIN_MIN) */
#define PW_MAX	6	/* slots of the longest PIN (SEC_PIN_MAX) */

struct pw_state {
	int ndig;		/* slots the wheel shows */
	int field;		/* the focused slot */
	int dig[PW_MAX];	/* the digits typed; -1: untouched, "_" */
	int first[PW_MAX];	/* the first entry, for the confirm compare */
	int len_sel;		/* the length card picked (0: 4 digits) */
};

/* a fresh wheel of ndig slots, nothing typed, first length card picked */
void pw_start(struct pw_state *s, int ndig);
/* empty the slots and focus the first one (ndig and len_sel kept) */
void pw_clear(struct pw_state *s);
/* Left/Right pick a slot, Up/Down its digit (0-9 wrapping; an untouched
 * slot starts at 0 going up, 9 going down). 1 when the button was the
 * wheel's. The slots keep their left-to-right order in both directions. */
int  pw_move(struct pw_state *s, int k);
int  pw_full(const struct pw_state *s);
/* the digits as sec_set_pin()/sec_verify_pin() take them (full wheel) */
void pw_digits(const struct pw_state *s, char *out);
/* remember the digits typed (the first entry of a new PIN) and compare a
 * later entry with them */
void pw_keep_first(struct pw_state *s);
int  pw_match_first(const struct pw_state *s);

/* what a button did on the wheel */
enum pw_take {
	PW_TAKE_NONE = 0,	/* not the wheel's */
	PW_TAKE_USED,		/* moved a slot or digit, or blocked while
				   waiting */
	PW_TAKE_ENTERED,	/* the last slot, every slot filled: enter */
	PW_TAKE_CANCEL,		/* B on the first slot */
};

/* one button on the digit wheel. While wait_s > 0, A and START do
 * nothing (the cool-down); the D-pad and B still move or back out. */
enum pw_take pw_take_digit(struct pw_state *s, int k, int wait_s);
/* one button on the length cards: Left/Up one down, Right/Down one up, A
 * or START picks the length (ndig set and the wheel emptied) and says
 * ENTERED, B says CANCEL; anything else NONE. The cards' order mirrors in
 * a right-to-left language, so Left/Right are through rtl_key(). */
enum pw_take pw_take_length(struct pw_state *s, int k);

void pw_draw_wheel(const struct pw_state *s, int top);
void pw_draw_lengths(const struct pw_state *s, int top);
/* The line under the wheel: NULL when there is nothing to say; else buf
 * holds "Try again in M:SS" while wait_s > 0, or "tries left: N" when
 * wrong_seen and no wait, translated. */
const char *pw_status_text(char *buf, size_t n, int wait_s, int tries_left,
			   int wrong_seen);
void pw_draw_status(int y, int wait_s, int tries_left, int wrong_seen);

#endif
