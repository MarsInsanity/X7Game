// SPDX-License-Identifier: GPL-3.0-or-later
/* The real input.c and gamepad.c over test_watch.c's fake evdev devices. */
#define main test_watch_original_main
#include "test_watch.c"
#undef main
#include "gamepad.c"

long long now_ms(void)
{
	return 0;
}

void nav_pop(void)
{
}

int main(void)
{
	struct timespec ts;
	unsigned long long fn_seq, x_seq;
	int i, k1, k2;

	x7ui__hooks.sec_press = sec_press;
	make(0, 0, 0);
	dev[RAW] = (struct fake){ .name = "gpio-keys",
		.keys = { BTN_MODE, BTN_SOUTH }, .present = 1 };
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_NORTH, BTN_SOUTH }, .present = 1 };
	input_open_raw();
	if (input_ndev() != 2)
		return 2;
	pad_build(NULL);

	clock_gettime(CLOCK_MONOTONIC, &ts);
	ev_sec = ts.tv_sec - 1;
	for (i = 1; i <= 33; i++) {
		ev_usec = i;
		send(RAW, EV_KEY, BTN_MODE, (i & 1) ? 1 : 0);
	}
	ev_usec = 100;
	send(NEW, EV_KEY, BTN_NORTH, 1);
	ev_usec = 101;
	send(NEW, EV_KEY, BTN_NORTH, 0);

	k1 = input_poll(0);
	if (k1 >= 0)
		(void)pad_key(NULL, k1);
	(void)pad_anim(NULL, 0.016);
	k2 = input_poll(0);
	if (k2 >= 0)
		(void)pad_key(NULL, k2);
	(void)pad_anim(NULL, 0.016);
	fn_seq = input_press_seq(-1);
	x_seq = input_press_seq(K_X);
	CHECK(k1 == K_X);
	CHECK(k2 == -1);
	CHECK(fn_seq != 0 && x_seq > fn_seq);
	CHECK(last_key == K_X);
	CHECK(last_seq == x_seq);
	CHECK(tested_n() == 2);

	pad_leave(NULL);
	input_close();
	input_edges_clear();
	reset();
	ev_sec = 1000;
	ev_usec = 0;
	puts(failed ? "FAILED" : "gamepad integration: all checks passed");
	return failed;
}
