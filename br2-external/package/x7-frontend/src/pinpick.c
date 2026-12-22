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
#include "page.h"
#include "pinpick.h"
#include "pinwheel.h"
#include "security.h"
#include "toast.h"

_Static_assert(PW_MIN == SEC_PIN_MIN && PW_MAX == SEC_PIN_MAX,
	       "pinwheel's slots are security.h's PIN lengths");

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
 * Settings page or the whole-screen lock. The slots (pinwheel.c) are
 * shared; the flow (page) and the lockmode are not both up at once. */
static struct pw_state w;	/* the wheel's slots and digits */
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
					   mark it; the timer below is
					   what pinpick_lock_dirty()
					   compares with */
static int lock_wait_s;		/* the cool-down's seconds then */

static pp_done done_cb;
static void *done_ctx;
static int new_lock = 1;	/* PP_SET: the start-up lock a first PIN
				   comes with (pinpick_open_new) */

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

/* the cool-down counts down first ("Try again in 0:27"); once this
 * session had a wrong try, the tries left show too */
static void draw_status(int y)
{
	int wait = sec_wait_s();

	pw_draw_status(y, wait, wait <= 0 && wrong_seen ? sec_tries_left() : 0,
		       wrong_seen);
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

	if (!pw_full(&w))
		return;		/* an untouched slot: nothing to enter yet */
	if (flow == PP_VERIFY || (flow == PP_CHANGE && phase == 0)) {
		pw_digits(&w, buf);
		rc = sec_verify_pin(buf);
		explicit_bzero(buf, sizeof(buf));
		if (rc == SEC_OK) {
			if (flow == PP_CHANGE) {
				/* the current PIN: now the new one, its
				 * length asked again */
				phase = 1;
				pw_start(&w, SEC_PIN_MIN);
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
		pw_keep_first(&w);
		phase = confirm_phase();
		pw_clear(&w);
		trace("phase %d", phase);
		return;
	}
	if (!pw_match_first(&w)) {
		set_toast(T("The two PINs did not match"));
		phase = enter_phase();
		pw_clear(&w);
		trace("mismatch");
		return;
	}
	/* a first PIN with the start-up lock it was made for; a changed one
	 * keeps the lock as it is */
	pw_digits(&w, buf);
	rc = flow == PP_SET && !sec_pin_set() ?
	     sec_set_pin_lock(buf, new_lock) : sec_set_pin(buf);
	explicit_bzero(buf, sizeof(buf));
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
		enum pw_take a = pw_take_length(&w, k);

		if (a == PW_TAKE_NONE)
			return 0;
		if (a == PW_TAKE_CANCEL)
			page_finish(0);
		else if (a == PW_TAKE_ENTERED) {
			phase = enter_phase();
			trace("length %d", w.ndig);
		}
		return 1;
	}
	{
		enum pw_take a = pw_take_digit(&w, k,
					       k == K_A || k == K_START ?
					       sec_wait_s() : 0);

		if (a == PW_TAKE_NONE)
			return 0;
		if (a == PW_TAKE_CANCEL)
			page_finish(0);
		else if (a == PW_TAKE_ENTERED)
			page_enter();
		return 1;
	}
}

static void pp_draw(struct page *p)
{
	rtl_text_start(10, 80, 20, C_INK, T(wheel_title()));
	if ((flow == PP_SET && phase == 0) ||
	    (flow == PP_CHANGE && phase == 1))
		pw_draw_lengths(&w, 150);
	else
		pw_draw_wheel(&w, 140);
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
	.flags = PF_PROMPT,
};

/* the page mode's open: the wheel over the Settings page that is up.
 * title NULL: the breadcrumb's word is "PIN". */
static void open_page(int flow_, pp_done done, void *ctx, const char *title)
{
	flow = flow_;
	done_cb = done;
	done_ctx = ctx;
	wrong_seen = 0;
	phase = 0;
	pw_start(&w, flow_ == PP_VERIFY || flow_ == PP_CHANGE ?
		 sec_pin_len() : SEC_PIN_MIN);	/* the PIN's own length */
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
	pw_start(&w, sec_pin_len());	/* every lock mode has a PIN set */
	trace("lock %s", mode == PP_LOCK_BOOT ? "boot"
			 : mode == PP_LOCK_PLAY ? "play"
			 : mode == PP_LOCK_CHILD ? "child" : "confirm");
	if (unreadable_lock())
		trace("lock: the security file could not be read");
}

/* the digits against the stored PIN, with the count and the cool-down
 * security.c keeps. What a matched PIN does is the lockmode's. */
static void lock_enter(void)
{
	char buf[SEC_PIN_MAX + 1];
	int rc;

	if (!pw_full(&w))
		return;
	pw_digits(&w, buf);
	rc = sec_verify_pin(buf);
	explicit_bzero(buf, sizeof(buf));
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
			pw_clear(&w);
			wrong_seen = 0;
			trace("the allowance is used up: the lock screen");
		} else {
			lock_finish(1);
		}
	} else if (lockmode == PP_LOCK_PLAY) {
		/* being present is not a new round: the PIN opens
		 * "New day", which resets the count and lifts the lock -
		 * the only way it lifts */
		rc = sec_new_day();
		if (rc != 0) {
			trace("new day not saved %d", rc);
			set_toast(T("Could not save the setting"));
		} else {
			set_toast(T("New day"));
		}
		trace("new day");
		lock_finish(1);
	} else {
		/* leaving child mode, or confirming a grant: the wheel's
		 * only job was to prove a parent is present */
		lock_finish(1);
	}
}

void pinpick_lock_key(int k)
{
	enum pw_take a;

	if (!locked || unreadable_lock())
		return;
	if (sec_wait_s() > 0 && (k == K_A || k == K_START))
		return;		/* cool-down: A does nothing until zero */
	/* every button the lock takes shows on the screen: the wheel
	 * moves, the tries line appears, the view switches */
	lock_dirty = 1;
	a = pw_take_digit(&w, k, 0);
	if (a == PW_TAKE_ENTERED)
		lock_enter();
	else if (a == PW_TAKE_CANCEL &&
		 (lockmode == PP_LOCK_CHILD || lockmode == PP_LOCK_CONFIRM))
		lock_finish(0);
	/* the boot and play locks have nothing behind: B stays */
}

/* the lock screen has something new to show: a key marked it, or the
 * cool-down counted a second on. frame.c draws and presents only then -
 * an idle lock would otherwise paint the same screen over and over */
int pinpick_lock_dirty(void)
{
	int wait = sec_wait_s();

	if (lock_dirty || wait != lock_wait_s) {
		lock_dirty = 0;
		lock_wait_s = wait;
		return 1;
	}
	return 0;
}

void pinpick_lock_draw(void)
{
	static const char *const l[] = { "A" };
	static const char *const n[] = { N_("CONFIRM") };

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
		/* the lock stays until a parent enters the PIN and chooses
		 * "New day" - no waiting lifts it (docs/SECURITY.md 5.2) */
		gfx_text_center(320, 112, 15, C_INK2,
				T("Ask a parent to unlock"));
		trace("lock play: %s", T("Ask a parent to unlock"));
		pw_draw_wheel(&w, 196);
		gfx_text_center(320, 318, 15, C_INK2,
				T("Enter the PIN to start a new day"));
		draw_status(346);
	} else {
		gfx_text_center(320, 110, 20, C_INK,
				lockmode == PP_LOCK_CHILD
					? T("Child mode - enter PIN to leave")
					: T("Enter PIN"));
		pw_draw_wheel(&w, 176);
		draw_status(300);
	}
	draw_hints(l, n, 1);
}
