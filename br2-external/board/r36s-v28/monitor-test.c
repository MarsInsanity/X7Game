// SPDX-License-Identifier: GPL-3.0-or-later
/* Host test: capture the speaker test without opening any sound device. */
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include "monitor.c"

static int fd, writes, peak, closed, error, open_error, period_ms = 11;

static int fake_open(const char *path, int flags)
{
	assert(!strcmp(path, "/dev/snd/pcmC0D0p"));
	assert(flags == (O_WRONLY | O_NONBLOCK | O_CLOEXEC));
	if (!open_error)
		return 3;
	errno = open_error;
	return -1;
}

static int card_write(const int16_t *buf, unsigned long frames)
{
	assert(fd == 3 && frames == 512);
	if (writes == 45)
		assert(buf[0] == 0 && buf[32] == 4096 && buf[96] == -4096);
	for (int i = 0; i < 1024; i += 2) {
		int v = buf[i];

		assert(v == buf[i + 1] && v >= -4096 && v <= 4096);
		if (writes < 30 || writes >= 60)
			assert(!v);
		if (v > peak)
			peak = v;
	}
	writes++;
	return error && writes == 32;
}

#define open fake_open
#define card_params(rate, channels, exact) ((rate) != 48000 || (channels) != 2 || !(exact))
#define ioctl(...) 0
#define mono_ms() (writes * period_ms)
#define card_close() (closed++)
#include "v28-tone.h"

int main(void)
{
	assert(millivolts(-1) == -1 && millivolts(0) == -1);
	assert(millivolts(173) == 4010 && millivolts(180) == 4172);
	assert(millivolts(255) == -1);
	open_error = ENOLINK;
	assert(strstr(v28_play(), "Unplug headphones"));
	open_error = EBUSY;
	assert(strstr(v28_play(), "Audio busy"));
	open_error = ENOENT;
	assert(strstr(v28_play(), "PCM unavailable"));
	assert(!writes && !closed);
	open_error = 0;
	assert(strstr(v28_play(), "Tone sent"));
	assert(writes == 66 && closed == 1 && peak >= 4095);
	writes = 0;
	error = 1;
	assert(strstr(v28_play(), "stopped"));
	assert(writes == 32 && closed == 2);
	writes = error = 0;
	period_ms = 100;
	assert(strstr(v28_play(), "timed out"));
	assert(writes == 13 && closed == 3);
	return 0;
}
