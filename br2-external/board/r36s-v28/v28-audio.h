/* SPDX-License-Identifier: GPL-2.0 */
/* Included only in the diagnostic's HC16xx playback driver. */
#include <linux/gpio/consumer.h>

static int v28_audio_init(struct hc16xx_i2s *i2s)
{
	struct device *dev = i2s->dev;

	if (!of_machine_is_compatible("x7game,r36s-v28"))
		return -ENODEV;
	i2s->gate = devm_ioremap(dev, 0x18800064, 4);
	if (!i2s->gate)
		return -ENOMEM;
	i2s->hp = devm_gpiod_get(dev, "hp", GPIOD_IN);
	if (IS_ERR(i2s->hp))
		return PTR_ERR(i2s->hp);
	i2s->amp = devm_gpiod_get(dev, "amp", GPIOD_ASIS);
	if (IS_ERR(i2s->amp))
		return PTR_ERR(i2s->amp);
	if (gpiod_cansleep(i2s->hp) || gpiod_cansleep(i2s->amp) ||
	    !gpiod_is_single_ended(i2s->amp) || !gpiod_is_active_low(i2s->amp))
		return -EINVAL;
	return 0;
}

static int v28_audio_idle(struct hc16xx_i2s *i2s)
{
	int reset = reset_control_status(i2s->rst);

	if (reset < 0)
		return reset;
	if (gpiod_get_value(i2s->hp))
		return -ENOLINK;
	/* Never read a clock-gated SND0 or reset a firmware DMA ring. */
	if (!(readl(i2s->gate) & BIT(15)) && !reset &&
	    ((readl(hc16xx_reg(i2s, SND_CTRL)) & BIT(16)) ||
	     readl(hc16xx_reg(i2s, SND_RING))))
		return -EBUSY;
	return gpiod_direction_input(i2s->amp);
}

static void v28_mute(struct hc16xx_i2s *i2s)
{
	/* L19 is open drain: off = input, never drive high. */
	gpiod_set_value(i2s->amp, 0);
	i2s->preroll = 0;
}

/* Called under the PCM stream lock. Only unmute after 200 ms of actual
 * DMA progress through the silent lead-in. Stop on jack insertion. */
static bool v28_speaker(struct hc16xx_i2s *i2s, unsigned int bytes)
{
	if (gpiod_get_value(i2s->hp) ||
	    (readl(hc16xx_reg(i2s, SND_FMT)) & 3) != 1)
		return false;
	if (i2s->preroll < 9600 * 4) {
		i2s->preroll += bytes;
		if (i2s->preroll >= 9600 * 4 && gpiod_set_value(i2s->amp, 1))
			return false;
	}
	return true;
}
