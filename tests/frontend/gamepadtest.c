// SPDX-License-Identifier: GPL-3.0-or-later
/* gamepadtest - the tester's frame-level input edges on their own. Includes
 * the real gamepad.c; input, the clock and nav_pop() are controlled. The
 * build disables ASan's global registration so --gc-sections can drop the
 * unused drawing page and everything it calls. */
#include <stdio.h>
#include <string.h>

#include "gamepad.c"

static int fake_held[K_COUNT], fake_fn, fake_ndev;
static int fake_release[K_COUNT], fake_fn_press, fake_fn_release;
static int edge_clears, pops, fails;
static long long fake_now;
static unsigned long long fake_clock, fake_seqs[K_COUNT], fake_fn_seq;

int input_held(int k)
{
	return k >= 0 && k < K_COUNT ? fake_held[k] : 0;
}

int input_fn_held(void)
{
	return fake_fn;
}

int input_ndev(void)
{
	return fake_ndev;
}

void input_edges_clear(void)
{
	memset(fake_release, 0, sizeof(fake_release));
	fake_fn_press = fake_fn_release = 0;
	edge_clears++;
}

int input_take_release(int k)
{
	int n;

	if (k < 0 || k >= K_COUNT)
		return 0;
	n = fake_release[k];
	fake_release[k] = 0;
	return n;
}

int input_take_fn_press(void)
{
	int n = fake_fn_press;

	fake_fn_press = 0;
	return n;
}

int input_take_fn_release(void)
{
	int n = fake_fn_release;

	fake_fn_release = 0;
	return n;
}

int input_peek_release(int k)
{
	return k >= 0 && k < K_COUNT ? fake_release[k] : 0;
}

unsigned long long input_press_seq(int k)
{
	if (k == -1)
		return fake_fn_seq;
	return k >= 0 && k < K_COUNT ? fake_seqs[k] : 0;
}

static void fake_press(int k)
{
	if (k == -1)
		fake_fn_seq = ++fake_clock;
	else
		fake_seqs[k] = ++fake_clock;
}

long long now_ms(void)
{
	return fake_now;
}

void nav_pop(void)
{
	pops++;
}

static void expect(const char *name, int got, int wanted)
{
	if (got == wanted) {
		printf("ok: %s\n", name);
		return;
	}
	printf("FAIL: %s: got %d, wanted %d\n", name, got, wanted);
	fails = 1;
}

static void reset(void)
{
	memset(tested, 0, sizeof(tested));
	memset(blocked, 0, sizeof(blocked));
	memset(shown, 0, sizeof(shown));
	memset(fake_held, 0, sizeof(fake_held));
	memset(fake_release, 0, sizeof(fake_release));
	memset(fake_seqs, 0, sizeof(fake_seqs));
	page_up = dirty = b_exit = 0;
	last_key = LAST_NONE;
	last_seq = 0;
	fake_clock = fake_fn_seq = 0;
	shown_ndev = -1;
	b_since = -1;
	fn_tested = fn_blocked = fn_shown = 0;
	fake_fn = fake_fn_press = fake_fn_release = 0;
	fake_ndev = 1;
	fake_now = 0;
	edge_clears = pops = 0;
}

static void open_pad(void)
{
	pad_build(NULL);
	(void)pad_anim(NULL, 0.016);
}

static void test_device_count(void)
{
	reset();
	open_pad();
	fake_ndev = 0;
	expect("device removal redraws", pad_anim(NULL, 0.016), 1);
	expect("removed device count stays steady", pad_anim(NULL, 0.016), 0);
	fake_ndev = 2;
	expect("device addition redraws", pad_anim(NULL, 0.016), 1);
	expect("new device count stays steady", pad_anim(NULL, 0.016), 0);
}

static void test_b_hold_restart(void)
{
	reset();
	open_pad();
	fake_held[K_B] = 1;
	fake_press(K_B);
	(void)pad_anim(NULL, 0.016);	/* the first press, at t=0 */
	fake_now = 900;
	fake_release[K_B] = 1;		/* release and press between frames */
	fake_press(K_B);
	(void)pad_anim(NULL, 0.016);
	expect("B release restarts the hold", (int)b_since, 900);
	fake_now = 1000;
	(void)pad_anim(NULL, 0.016);
	expect("the first hold cannot exit at t=1000", pops, 0);
	fake_now = 1899;
	(void)pad_anim(NULL, 0.016);
	expect("the second hold is still short at t=1899", pops, 0);
	fake_now = 1900;
	(void)pad_anim(NULL, 0.016);
	expect("the second hold exits at t=1900", pops, 1);
	(void)pad_anim(NULL, 0.016);
	expect("the held B exits only once", pops, 1);
}

static void test_initial_b(void)
{
	reset();
	fake_held[K_B] = 1;
	fake_press(K_B);
	open_pad();
	expect("initially held B starts blocked", blocked[K_B], 1);
	fake_now = 100;
	fake_release[K_B] = 1;		/* release and press between frames */
	fake_press(K_B);
	(void)pad_anim(NULL, 0.016);
	expect("initial B release edge unblocks it", blocked[K_B], 0);
	expect("initial B fresh press is tested", tested[K_B], 1);
	expect("initial B release restarts the hold", (int)b_since, 100);
	fake_now = 1099;
	(void)pad_anim(NULL, 0.016);
	expect("initial B second hold is short at t=1099", pops, 0);
	fake_now = 1100;
	(void)pad_anim(NULL, 0.016);
	expect("initial B second hold exits at t=1100", pops, 1);
}

static void test_initial_release(void)
{
	reset();
	fake_held[K_X] = 1;
	fake_press(K_X);
	fake_release[K_X] = 1;		/* old edges from before page entry */
	fake_fn_press = 1;
	pad_build(NULL);
	expect("page entry clears an old release", fake_release[K_X], 0);
	expect("page entry clears an old FN press", fake_fn_press, 0);
	expect("page entry clears the edges once", edge_clears, 1);
	expect("initially held X starts blocked", blocked[K_X], 1);
	(void)pad_anim(NULL, 0.016);
	expect("pre-entry FN edge stays ignored", fn_tested, 0);
	fake_now = 100;
	fake_release[K_X] = 1;		/* X is down again at this frame */
	fake_press(K_X);
	(void)pad_anim(NULL, 0.016);
	expect("release edge unblocks initial X", blocked[K_X], 0);
	expect("fresh X press is tested", tested[K_X], 1);
	expect("fresh X press is the last button", last_key, K_X);
}

static void test_fn_edges(void)
{
	reset();
	open_pad();
	fake_press(K_A);
	note_key(K_A);
	(void)pad_anim(NULL, 0.016);
	fake_fn_press = 1;
	fake_fn_release = 1;		/* a complete tap between frames */
	fake_press(-1);
	fake_now = 16;
	(void)pad_anim(NULL, 0.016);
	expect("FN tap between frames is tested", fn_tested, 1);
	expect("FN tap updates the last button", last_key, -1);
	expect("FN tap adds one tested input", tested_n(), 2);
	fake_press(K_X);
	note_key(K_X);
	(void)pad_anim(NULL, 0.016);
	fake_fn_press = 1;
	fake_fn = 1;
	fake_press(-1);
	fake_now = 32;
	(void)pad_anim(NULL, 0.016);
	expect("repeat FN press updates the last button", last_key, -1);
	expect("repeat FN press does not add to the count", tested_n(), 3);

	reset();
	fake_fn = 1;
	fake_press(-1);
	open_pad();
	expect("initially held FN starts blocked", fn_blocked, 1);
	fake_fn_press = 1;
	fake_fn_release = 1;		/* release and fresh press between frames */
	fake_press(-1);
	fake_now = 100;
	(void)pad_anim(NULL, 0.016);
	expect("FN release edge unblocks the initial hold", fn_blocked, 0);
	expect("fresh FN press after the initial hold is tested", fn_tested, 1);
}

static void test_blocked_tap(void)
{
	reset();
	fake_held[K_X] = 1;
	fake_press(K_X);
	open_pad();
	(void)pad_key(NULL, K_X);
	expect("entry hold stays blocked in pad_key", blocked[K_X], 1);
	expect("entry hold is not tested by pad_key", tested[K_X], 0);
	expect("entry hold is not the last button", last_key, LAST_NONE);
	fake_release[K_X] = 1;
	fake_held[K_X] = 0;
	fake_press(K_X);
	(void)pad_key(NULL, K_X);
	expect("queued tap release clears the entry block", blocked[K_X], 0);
	expect("complete fresh tap is tested", tested[K_X], 1);
	expect("complete fresh tap is the last button", last_key, K_X);
	(void)pad_anim(NULL, 0.016);
	expect("the consumed release does not double-count the tap", tested_n(), 1);
}

static void test_press_order(void)
{
	reset();
	open_pad();
	fake_fn_press = fake_fn_release = 1;
	fake_press(-1);
	fake_release[K_X] = 1;
	fake_press(K_X);
	(void)pad_key(NULL, K_X);
	(void)pad_anim(NULL, 0.016);
	expect("an earlier FN cannot overwrite a later X", last_key, K_X);
	expect("FN before X still tests FN", fn_tested, 1);
	expect("FN before X still tests X", tested[K_X], 1);
	expect("FN before X counts both inputs", tested_n(), 2);

	reset();
	open_pad();
	fake_release[K_X] = 1;
	fake_press(K_X);
	fake_fn_press = fake_fn_release = 1;
	fake_press(-1);
	(void)pad_key(NULL, K_X);
	(void)pad_anim(NULL, 0.016);
	expect("a later FN overwrites an earlier X", last_key, -1);
	expect("X before FN still tests X", tested[K_X], 1);
	expect("X before FN still tests FN", fn_tested, 1);
	expect("X before FN counts both inputs", tested_n(), 2);
}

int main(void)
{
	test_device_count();
	test_b_hold_restart();
	test_initial_b();
	test_initial_release();
	test_fn_edges();
	test_blocked_tap();
	test_press_order();
	printf("%s\n", fails ? "FAIL: gamepadtest" : "gamepadtest: PASS");
	return fails;
}
