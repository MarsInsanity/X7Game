/* SPDX-License-Identifier: GPL-2.0-only */
/* Host test: model logical GPIO values and requested delays, not CPU speed. */
#include <assert.h>

enum { DATA, CLOCK };
struct gpio_serializer_keys_dev {
	int data_gpiod, clock_gpiod;
};

static int us, edges, samples, events, frame, fail_edge;

static void udelay(int delay)
{
	us += delay;
}

static int gpiod_set_value_cansleep(int pin, int value)
{
	assert(value == !(edges & 1));
	if (edges < 2)
		assert(pin == DATA && us == 40 * edges);
	else
		assert(pin == CLOCK && us == 120 + 6 * (edges - 2));
	return ++edges == fail_edge ? -1 : 0;
}

static int gpiod_get_value_cansleep(int pin)
{
	assert(pin == DATA && samples < 16 && edges == 2 + 2 * samples);
	assert(us == (samples ? 128 + 12 * (samples - 1) : 48));
	return (frame >> samples++) & 1;
}

static void gpio_keys_button_event(struct gpio_serializer_keys_dev *dev,
				   int slot, int state)
{
	assert(dev && us == 312 && slot == events);
	assert(state == ((frame >> slot) & 1));
	events++;
}

#include "v28-keypad.h"

int main(void)
{
	struct gpio_serializer_keys_dev pad = { DATA, CLOCK };

	/* Idle, all combinations, then a failed clock: finish but don't report. */
	for (frame = 0; frame <= 0x10000; frame++) {
		us = edges = samples = events = 0;
		fail_edge = frame == 0x10000 ? 5 : 0;
		gpio_serializer_keys_poll_v28(&pad);
		assert(edges == 34 && samples == 16 && us == 312);
		assert(events == (fail_edge ? 0 : 16));
	}
	return 0;
}
