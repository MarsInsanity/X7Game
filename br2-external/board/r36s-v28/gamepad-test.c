// SPDX-License-Identifier: GPL-3.0-or-later
/* Host test: feed evdev records directly, without opening an input device. */
#include "gamepad.c"
#include <assert.h>

static long long tick;

long long now_ms(void)
{
	return ++tick;
}

static void key(int fd, int code, int value)
{
	handle(fd, &(struct input_event){ .type = EV_KEY, .code = code, .value = value });
}

int main(void)
{
	n_fd = 2;
	device[0].fd = device[1].fd = -1;
	device[0].held[B_START] = 1;
	recompute();
	key(0, BTN_START, 2);
	key(0, BTN_START, 1);
	key(0, KEY_ENTER, 1);
	assert(held[B_START] && !tested[B_START] && last_activity == 0);
	key(0, BTN_START, 0);
	assert(!held[B_START] && !tested[B_START]);

	key(0, BTN_EAST, 1);
	key(1, BTN_TL2, 1);
	assert(held[B_A] && held[B_L2] && max_sim == 2);
	handle(0, &(struct input_event){ .type = EV_SYN, .code = SYN_DROPPED });
	key(0, BTN_SELECT, 1);
	handle(0, &(struct input_event){ .type = EV_SYN, .code = SYN_REPORT });
	assert(!held[B_A] && tested[B_A] && !tested[B_SELECT] && held[B_L2]);
	key(1, BTN_TL2, 0);

	for (int i = 0; i < B_COUNT; i++) {
		key(0, btn[i].code, 1);
		assert(held[i] && tested[i] && last_btn == i && last_down);
		key(0, btn[i].code, 0);
		assert(!held[i] && tested[i] && !last_down);
	}
	return 0;
}
