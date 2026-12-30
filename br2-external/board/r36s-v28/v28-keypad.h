/* SPDX-License-Identifier: GPL-2.0-only */
/* Included by gpio_serializer_keys.c in the V28 kernel only. */
#define V28_CLOCKS 16

static void gpio_serializer_keys_poll_v28(struct gpio_serializer_keys_dev *bdev)
{
	int state[V28_CLOCKS], err;

	/* Active-low clock and open-drain data. L1 precedes the first pulse. */
	err = gpiod_set_value_cansleep(bdev->data_gpiod, 1);
	udelay(40);
	err |= gpiod_set_value_cansleep(bdev->data_gpiod, 0);
	udelay(8);
	state[0] = gpiod_get_value_cansleep(bdev->data_gpiod);
	udelay(72);

	/* Finish the frame before reporting keys; pulse 16 only resets the pad. */
	for (int i = 1; i <= V28_CLOCKS; i++) {
		err |= gpiod_set_value_cansleep(bdev->clock_gpiod, 1);
		udelay(6);
		err |= gpiod_set_value_cansleep(bdev->clock_gpiod, 0);
		udelay(2);
		if (i < V28_CLOCKS)
			state[i] = gpiod_get_value_cansleep(bdev->data_gpiod);
		udelay(4);
	}
	if (err)
		return;
	for (int i = 0; i < V28_CLOCKS; i++)
		gpio_keys_button_event(bdev, i, state[i]);
}
