// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * pinpick - the PIN wheel (docs/SECURITY.md 3.4). One wheel shape for
 * every PIN the console asks: the start-up lock, the play-time lock, the
 * Settings pages (set, change, remove) and the confirmations before
 * something the PIN guards.
 *
 * The wheel is the console's own picker shape - a row of digit slots,
 * Left/Right which slot, Up/Down that digit 0-9 wrapping at the ends, A
 * the next slot (on the last: enter), START enter, B back one slot -
 * because that is what the clock and the brightness pickers already
 * taught. Digits are shown, not masked: the screen is only readable from
 * in front, and a child who can see a typo can fix it instead of
 * failing a try.
 *
 * Two ways up: over a Settings page it is a page of its own (nav.c
 * pushes it, the breadcrumb says what it is for); the whole-screen lock
 * (main.c's ST_LOCK) feeds it buttons and draws it. Nothing here stores
 * anything: security.c does the counting and the KDF, the wheel asks it
 * and acts on what it returns.
 *
 * Right to left (docs/RTL-PLAN.md 1.3): the digit wheel stays left to
 * right - a PIN is a number, typed and read left to right like the
 * digits on the slots - so its slots keep their places and Left/Right
 * stay the screen's (which they are anyway on an unmirrored row). The
 * length cards are a choice, not a number: their order mirrors (4 digits
 * at the right) and Left/Right go through rtl_key(). The heading starts
 * at the start side; the lock screen is centred.
 */
/* rtl: mirrored */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "mirror.h"
#include "nav.h"
#include "pinpick.h"
#include "security.h"
#include "toast.h"

#ifdef X7_HEADLESS
/* the test build says what the wheel did: the lines the scenarios
 * assert on. A real variadic function (the format is checked against
 * the arguments, like T()'s). */
static void trace(const char *fmt, ...)
{
	va_list ap;

	fprintf(stderr, "x7fe: pinpick ");
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}
#else
#define trace(...)	((void)0)
#endif

/* ------------------------------------------------------- the wheel */

/* one wheel, shown one way or the other at a time: the page over a
 * Settings page or the whole-screen lock. The slots are shared; the
 * flow (page) and the lockmode are not both up at once. */
static int ndig;		/* how many slots the wheel shows */
static int field;		/* the slot in focus */
static int dig[SEC_PIN_MAX];	/* the digits typed; -1: untouched, "_" */
static int first[SEC_PIN_MAX];	/* the first entry, for the compare */
static int len_sel;		/* the length card picked (0: 4 digits) */
static int wrong_seen;		/* a wrong try this session: the "tries
				   left" line shows (security.c's own count
				   is the one that matters; this is only
				   when to say it) */

static int flow;			/* enum pp_flow, while the page is up */
static int phase;			/* PP_SET: 0 length, 1 enter, 2 confirm;
					   PP_CHANGE: 0 verify, 1 length,
					   2 enter, 3 confirm */
static int locked;			/* the whole-screen lock is up */
static int lockmode;			/* enum pp_lock, while the lock is up */
static int lock_dirty;		/* the lock screen has something new
					   since the last draw: the keys
					   mark it; the two counters below
					   are what pinpick_lock_dirty()
					   compares the timers with */
static int lock_wait_s;		/* the cool-down's seconds then */
static int lock_rest_min;		/* the rest's minutes then */

static pp_done done_cb;
static void *done_ctx;
static int new_lock = 1;	/* PP_SET: the start-up lock a first PIN
				   comes with (pinpick_open_new) */

static void clear_digits(void)
{
	int i;

	for (i = 0; i < SEC_PIN_MAX; i++)
		dig[i] = -1;
	field = 0;
}

/* Left and Right pick the slot; Up and Down that digit, 0-9 wrapping at
 * the ends (an untouched slot starts at 0 going up, 9 going down). 1
 * when the button was the wheel's. The wheel is laid out left to right in
 * both directions: Left and Right are the screen's as they are. */
static int wheel_move(int k)
{
	/* rtl: screen */
	switch (k) {
	case K_LEFT:
		if (field > 0)
			field--;
		return 1;
	case K_RIGHT:
		if (field < ndig - 1)
			field++;
		return 1;
	case K_UP:
		dig[field] = dig[field] < 0 ? 0 : (dig[field] + 1) % 10;
		return 1;
	case K_DOWN:
		dig[field] = dig[field] < 0 ? 9 : (dig[field] + 9) % 10;
		return 1;
	}
	return 0;
}

/* every slot holds a digit: the wheel can be entered */
static int wheel_full(void)
{
	int i;

	for (i = 0; i < ndig; i++)
		if (dig[i] < 0)
			return 0;
	return 1;
}

/* the wheel's digits as sec_set_pin()/sec_verify_pin() take them (only
 * called when the wheel is full) */
static void digits_str(char *out)
{
	int i;

	for (i = 0; i < ndig; i++)
		out[i] = (char)('0' + dig[i]);
	out[ndig] = '\0';
}

/* the second entry equals the first? */
static int digits_match(const int *a)
{
	int i;

	for (i = 0; i < ndig; i++)
		if (dig[i] != a[i])
			return 0;
	return 1;
}

/* what the wheel asks for now, as an English key */
static const char *wheel_title(void)
{
	if (flow == PP_SET) {
		if (phase == 0)
			return N_("4, 5 or 6 digits?");
		if (phase == 2)
			return N_("Enter it again");
		return N_("Enter PIN");
	}
	if (flow == PP_CHANGE && (phase == 1 || phase == 3))
		return phase == 1 ? N_("4, 5 or 6 digits?")
				  : N_("Enter it again");
	return N_("Enter PIN");
}

/* ------------------------------------------------------- the drawing */

#define SLOT_W		78	/* a digit slot: six of them with the gaps
				   fit the screen with room around */
#define SLOT_H		104
#define SLOT_GAP	12
#define ARROW_H		7	/* the little triangles above and below */
#define CARD_W		120	/* a length card (4, 5 or 6 digits) */
#define CARD_H		90
#define CARD_GAP	24

/* a small triangle, point up or down, centred on cx, top at y */
static void arrow(int cx, int y, int up, uint16_t c)
{
	int i;

	/* rtl: placed - on a wheel slot, which keeps its place */
	for (i = 0; i < ARROW_H; i++) {
		int w = up ? i : ARROW_H - 1 - i;

		gfx_fill(cx - w, y + i, 2 * w + 1, 1, c);
	}
}

/* the wheel: the digit slots in a row, the focused one lit, an untouched
 * slot a grey "_". top is the slots' top edge. */
static void draw_wheel(int top)
{
	int total = ndig * SLOT_W + (ndig - 1) * SLOT_GAP;
	int x = 320 - total / 2, i;

	for (i = 0; i < ndig; i++) {
		int foc = i == field, cx = x + SLOT_W / 2;
		char buf[2];

		/* rtl: same - the wheel's slots keep their order */
		gfx_round_rect(x, top, SLOT_W, SLOT_H, 12,
			       foc ? C_FILL : C_BORDER);
		/* rtl: same - the wheel's slots keep their order */
		gfx_round_rect(x + (foc ? 3 : 1), top + (foc ? 3 : 1),
			       SLOT_W - (foc ? 6 : 2),
			       SLOT_H - (foc ? 6 : 2), foc ? 9 : 11,
			       foc ? C_SEL : C_PANEL);
		arrow(cx, top + 10, 1, foc ? C_ACCENT : C_INK3);
		if (dig[i] < 0)
			buf[0] = '_', buf[1] = '\0';
		else {
			buf[0] = (char)('0' + dig[i]);
			buf[1] = '\0';
		}
		/* rtl: same - a digit on its slot */
		gfx_text_center(cx, top + 32, 48, foc ? C_ACCENT
						: dig[i] < 0 ? C_INK3 : C_INK,
				buf);
		arrow(cx, top + SLOT_H - 10 - ARROW_H, 0,
		      foc ? C_ACCENT : C_INK3);
		x += SLOT_W + SLOT_GAP;
	}
}

/* the length cards of setting a PIN: 4, 5 or 6 digits, 4 the suggestion
 * (len_sel picks); the question is the page's heading. Laid out left to
 * right, each card mirrored as a box: right to left 4 is at the right */
static void draw_length_cards(int top)
{
	int total = 3 * CARD_W + 2 * CARD_GAP;
	int x = 320 - total / 2, i;

	for (i = 0; i < 3; i++) {
		int foc = i == len_sel;
		int cx = rtl_x(x, CARD_W), in = foc ? 3 : 1;
		char buf[2];

		buf[0] = (char)('4' + i);
		buf[1] = '\0';
		gfx_round_rect(cx, top, CARD_W, CARD_H, 12,
			       foc ? C_FILL : C_BORDER);
		gfx_round_rect(rtl_x(x + in, CARD_W - 2 * in), top + in,
			       CARD_W - 2 * in, CARD_H - 2 * in, foc ? 9 : 11,
			       foc ? C_SEL : C_PANEL);
		gfx_text_center(rtl_px(x + CARD_W / 2), top + 20, 48,
				foc ? C_ACCENT : C_INK, buf);
		x += CARD_W + CARD_GAP;
	}
}

/* the cool-down counts down first ("Try again in 0:27"); once this
 * session had a wrong try, the tries left show too */
static void draw_status(int y)
{
	int wait = sec_wait_s();
	char buf[48];

	if (wait > 0)
		snprintf(buf, sizeof(buf), T("Try again in %d:%02d"),
			 wait / 60, wait % 60);
	else if (wrong_seen)
		snprintf(buf, sizeof(buf), T("tries left: %d"),
			 sec_tries_left());
	else
		return;
	gfx_text_center(320, y, 15, C_INK2, buf);
}

/* ------------------------------------------------------- the page mode */

/* the phases of the set flow: the digits are entered, then entered
 * again and compared. PP_CHANGE verifies first, so its set phases sit
 * one higher. */
static int enter_phase(void)
{
	return flow == PP_CHANGE ? 2 : 1;
}

static int confirm_phase(void)
{
	return flow == PP_CHANGE ? 3 : 2;
}

/* the page's own finish: the wheel closes first, then done() runs - done()
 * may open a page of its own (the Settings pages do) */
static void page_finish(int ok)
{
	pp_done cb = done_cb;
	void *ctx = done_ctx;

	done_cb = NULL;
	done_ctx = NULL;
	nav_pop();
	trace("done ok=%d", ok);
	if (cb)
		cb(ok, ctx);
}

/* A on the last slot, or START: what the page does with the digits.
 * The verifying flows ask security.c; the set flow remembers the first
 * entry, compares the second with it, then stores. */
static void page_enter(void)
{
	char buf[SEC_PIN_MAX + 1];
	int rc;

	if (!wheel_full())
		return;		/* an untouched slot: nothing to enter yet */
	digits_str(buf);
	if (flow == PP_VERIFY || (flow == PP_CHANGE && phase == 0)) {
		rc = sec_verify_pin(buf);
		if (rc == SEC_OK) {
			if (flow == PP_CHANGE) {
				/* the current PIN: now the new one, its
				 * length asked again */
				phase = 1;
				len_sel = 0;
				ndig = SEC_PIN_MIN;
				wrong_seen = 0;	/* a right PIN clears it */
				trace("verified, a new PIN now");
			} else {
				page_finish(1);
			}
		} else if (rc == SEC_WRONG) {
			wrong_seen = 1;
			trace("wrong PIN");
		} else {
			trace("waiting %d s", sec_wait_s());
		}
		return;
	}
	if (phase == enter_phase()) {
		memcpy(first, dig, sizeof(first));
		phase = confirm_phase();
		clear_digits();
		trace("phase %d", phase);
		return;
	}
	if (!digits_match(first)) {
		set_toast(T("The two PINs did not match"));
		phase = enter_phase();
		clear_digits();
		trace("mismatch");
		return;
	}
	/* a first PIN with the start-up lock it was made for; a changed one
	 * keeps the lock as it is */
	rc = flow == PP_SET && !sec_pin_set() ?
	     sec_set_pin_lock(buf, new_lock) : sec_set_pin(buf);
	if (rc == SEC_OK) {
		trace("PIN stored");
		page_finish(1);
	} else {
		trace("set failed %d", rc);
		set_toast(T("Could not save the setting"));
		page_finish(0);
	}
}

/* a button on the page: 1 when the wheel used it up. B is always the
 * wheel's: on the first slot it backs out (done 0), never nav's close -
 * the opener has to hear about it. */
static int pp_key(struct page *p, int k)
{
	if ((flow == PP_SET && phase == 0) ||
	    (flow == PP_CHANGE && phase == 1)) {
		/* the length cards: Left/Right (the screen's: the cards'
		 * order mirrors) or Up/Down move, A picks */
		switch (rtl_key(k)) {
		case K_LEFT:
		case K_UP:
			if (len_sel > 0)
				len_sel--;
			return 1;
		case K_RIGHT:
		case K_DOWN:
			if (len_sel < 2)
				len_sel++;
			return 1;
		case K_A:
		case K_START:
			ndig = SEC_PIN_MIN + len_sel;
			clear_digits();
			phase = enter_phase();
			trace("length %d", ndig);
			return 1;
		case K_B:
			page_finish(0);
			return 1;
		}
		return 0;
	}
	if (wheel_move(k))
		return 1;
	if (sec_wait_s() > 0 && (k == K_A || k == K_START))
		return 1;	/* cool-down: A does nothing until it is zero */
	switch (k) {
	case K_B:
		if (field > 0) {
			field--;
			return 1;
		}
		page_finish(0);
		return 1;
	case K_A:
		if (field < ndig - 1)
			field++;
		else
			page_enter();
		return 1;
	case K_START:
		page_enter();
		return 1;
	}
	return 0;
}

static void pp_draw(struct page *p)
{
	rtl_text_start(10, 80, 20, C_INK, T(wheel_title()));
	if ((flow == PP_SET && phase == 0) ||
	    (flow == PP_CHANGE && phase == 1))
		draw_length_cards(150);
	else
		draw_wheel(140);
	draw_status(270);
}

static int pp_hints(struct page *p, const char *const **letters,
		    const char *const **labels)
{
	if ((flow == PP_SET && phase == 0) ||
	    (flow == PP_CHANGE && phase == 1)) {
		static const char *const l[] = { HINT_DPAD_LR, "A" };
		static const char *const n[] = { N_("CHANGE"), N_("SET") };

		*letters = l;
		*labels = n;
		return 2;
	}
	static const char *const l[] = { "B", "A" };
	static const char *const n[] = { N_("BACK"), N_("CONFIRM") };

	*letters = l;
	*labels = n;
	return 2;
}

static const struct page_def pd_pin = {
	.name = N_("PIN"),
	.key = pp_key,
	.draw = pp_draw,
	.hints = pp_hints,
};

/* the page mode's open: the wheel over the Settings page that is up.
 * title NULL: the breadcrumb's word is "PIN". */
static void open_page(int flow_, pp_done done, void *ctx, const char *title)
{
	flow = flow_;
	done_cb = done;
	done_ctx = ctx;
	wrong_seen = 0;
	len_sel = 0;
	phase = 0;
	ndig = SEC_PIN_MIN;
	clear_digits();
	if (flow_ == PP_VERIFY || flow_ == PP_CHANGE)
		ndig = sec_pin_len();	/* the PIN's own length */
	trace("open %s", flow_ == PP_VERIFY ? "verify"
				      : flow_ == PP_SET ? "set" : "change");
	nav_push(&pd_pin, title ? title : "PIN");
}

void pinpick_open(int flow_, pp_done done, void *ctx)
{
	new_lock = 1;
	open_page(flow_, done, ctx, NULL);
}

void pinpick_open_new(int boot_lock, pp_done done, void *ctx)
{
	new_lock = boot_lock != 0;
	open_page(PP_SET, done, ctx, NULL);
}

void sec_confirm_pin(const char *title, pp_done done, void *ctx)
{
	open_page(PP_VERIFY, done, ctx, title);
}

/* --------------------------------------------- the whole-screen lock */

/* the lock is over: the wheel forgets what it held, then done() runs
 * (main.c leaves ST_LOCK on it) */
static void lock_finish(int ok)
{
	pp_done cb = done_cb;
	void *ctx = done_ctx;

	locked = 0;
	done_cb = NULL;
	done_ctx = NULL;
	trace("lock over ok=%d", ok);
	if (cb)
		cb(ok, ctx);
}

/* The start-up lock over a security file that could not be read: no PIN
 * can be checked, so no wheel - the screen says what happened and the
 * way out (the files deleted on a PC), and takes no button */
static int unreadable_lock(void)
{
	return lockmode == PP_LOCK_BOOT && sec_unreadable();
}

void pinpick_lock_start(int mode, pp_done done, void *ctx)
{
	locked = 1;
	lockmode = mode;
	done_cb = done;
	done_ctx = ctx;
	wrong_seen = 0;
	lock_dirty = 1;		/* the first frame always shows */
	ndig = sec_pin_len();	/* every lock mode has a PIN set */
	clear_digits();
	trace("lock %s", mode == PP_LOCK_BOOT ? "boot"
			 : mode == PP_LOCK_PLAY ? "play" : "child");
	if (unreadable_lock())
		trace("lock: the security file could not be read");
}

int pinpick_lock_mode(void)
{
	return locked ? lockmode : 0;
}

/* the digits against the stored PIN, with the count and the cool-down
 * security.c keeps. What a matched PIN does is the lockmode's. */
static void lock_enter(void)
{
	char buf[SEC_PIN_MAX + 1];
	int rc;

	if (!wheel_full())
		return;
	digits_str(buf);
	rc = sec_verify_pin(buf);
	if (rc == SEC_WRONG) {
		wrong_seen = 1;
		trace("wrong PIN");
		return;
	}
	if (rc != SEC_OK) {
		trace("waiting %d s", sec_wait_s());
		return;
	}
	if (lockmode == PP_LOCK_BOOT) {
		/* the PIN matched: the Games page - or the play-time lock
		 * when the allowance is still used up */
		if (sec_limit_locked()) {
			lockmode = PP_LOCK_PLAY;
			clear_digits();
			wrong_seen = 0;
			trace("the allowance is used up: the lock screen");
		} else {
			lock_finish(1);
		}
	} else if (lockmode == PP_LOCK_PLAY) {
		/* being present is not a new round: the PIN opens
		 * "New day", which resets both counters at once */
		rc = sec_new_day();
		if (rc != 0)
			trace("new day not saved %d", rc);
		set_toast(T("New day"));
		trace("new day");
		lock_finish(1);
	} else {
		lock_finish(1);	/* leaving child mode */
	}
}

void pinpick_lock_key(int k)
{
	if (!locked || unreadable_lock())
		return;
	if (sec_wait_s() > 0 && (k == K_A || k == K_START))
		return;		/* cool-down: A does nothing until zero */
	/* every button the lock takes shows on the screen: the wheel
	 * moves, the tries line appears, the view switches */
	lock_dirty = 1;
	if (wheel_move(k))
		return;
	switch (k) {
	case K_B:
		if (field > 0) {
			field--;
		} else if (lockmode == PP_LOCK_CHILD) {
			lock_finish(0);
		}
		/* the boot and play locks have nothing behind: B stays */
		return;
	case K_A:
		if (field < ndig - 1)
			field++;
		else
			lock_enter();
		return;
	case K_START:
		lock_enter();
		return;
	}
}

/* the lock screen has something new to show: a key marked it, or the
 * cool-down counted a second on, or the play-time rest counted a minute
 * on. frame.c draws and presents only then - an idle lock would
 * otherwise paint the same screen over and over */
int pinpick_lock_dirty(void)
{
	int wait = sec_wait_s(), rest_min = 0;

	if (lockmode == PP_LOCK_PLAY) {
		int left = sec_rest_left_s();

		rest_min = left >= 0 ? (left + 59) / 60 : 0;
	}
	if (lock_dirty || wait != lock_wait_s ||
	    (lockmode == PP_LOCK_PLAY && rest_min != lock_rest_min)) {
		lock_dirty = 0;
		lock_wait_s = wait;
		lock_rest_min = rest_min;
		return 1;
	}
	return 0;
}

void pinpick_lock_draw(void)
{
	static const char *const l[] = { "A" };
	static const char *const n[] = { N_("CONFIRM") };
	char buf[48];
	int wait;

	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, 0, 640, 480, C_BG);
	if (unreadable_lock()) {
		gfx_text_center(320, 190, 20, C_INK,
				T("Security settings could not be read"));
		gfx_text_center(320, 232, 15, C_INK2,
				T("Delete the security files in X7GAME/x7game "
				  "on a PC."));
		return;
	}
	if (lockmode == PP_LOCK_PLAY) {
		gfx_text_center(320, 76, 20, C_INK,
				T("Play time is over for today"));
		/* the rest is the console's ON time, standby included
		 * (docs/SECURITY.md 5.2) */
		gfx_text_center(320, 112, 15, C_INK2,
				T("The rest only counts while the console "
				  "is on"));
		trace("lock play: %s",
		      T("The rest only counts while the console is on"));
		wait = sec_rest_left_s();
		snprintf(buf, sizeof(buf), T("Play again in %d min"),
			 wait >= 0 ? (wait + 59) / 60 : 0);
		gfx_text_center(320, 146, 20, C_ACCENT, buf);
		draw_wheel(196);
		gfx_text_center(320, 318, 15, C_INK2,
				T("Enter the PIN to start a new day"));
		draw_status(346);
	} else {
		gfx_text_center(320, 110, 20, C_INK,
				lockmode == PP_LOCK_CHILD
					? T("Child mode - enter PIN to leave")
					: T("Enter PIN"));
		draw_wheel(176);
		draw_status(300);
	}
	draw_hints(l, n, 1);
}

void pinpick_lock_stop(void)
{
	if (locked)
		lock_finish(1);
}