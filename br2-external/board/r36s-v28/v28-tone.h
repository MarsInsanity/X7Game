/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Included by sfx.c: use its exact, non-blocking ALSA path. The diagnostic
 * has no sound thread. A single burst, identical on both channels. */
#include <math.h>

static void v28_period(int16_t *buf, int n)
{
	int i;

	/* 750 Hz, peak 1/8 scale, 21 ms fade at either end. */
	for (i = 0; i < 512; i++) {
		int t = n * 512 + i, gain = t;
		if (gain > 30 * 512 - 1 - t)
			gain = 30 * 512 - 1 - t;
		if (gain > 1024)
			gain = 1024;
		buf[2 * i] = buf[2 * i + 1] = gain <= 0 ? 0 :
			(int16_t)(4 * gain * sin((i & 63) * (2 * M_PI / 64)));
	}
}

const char *v28_play(void)
{
	int16_t samples[512 * 2];
	long long until;
	int n;
	const char *result = "PCM setup failed";

	fd = open("/dev/snd/pcmC0D0p", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		if (errno == ENOLINK)
			return "Unplug headphones";
		if (errno == EBUSY)
			return "Audio busy - test skipped";
		return "PCM unavailable";
	}
	if (card_params(48000, 2, 1) || ioctl(fd, SNDRV_PCM_IOCTL_PREPARE))
		goto done;
	/* 320 ms of silence lets the driver check DMA and bring up the amp.
	 * The silent tail exceeds the full three-period queue before DROP. */
	until = mono_ms() + 1300;
	for (n = -30; n < 36; n++) {
		v28_period(samples, n);
		if (mono_ms() >= until || card_write(samples, 512)) {
			result = "PCM stopped or timed out";
			goto done;
		}
	}
	result = "Tone sent - did you hear it?";
done:
	card_close();
	return result;
}
