// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-audio - the volume (the sound card's control) and the headphone jack.
 */
#include "hwmon.h"

/* ---------------------------------------------------------------- volume */

int volume = -1;		/* 0..255, the last MIXER_CTL read or set */

/* Read (set = 0) or set MIXER_CTL through the ALSA control device, by its
 * name. No amixer process: nothing can hang the monitor or finish late,
 * after a newer level or standby's mute, and a failure is seen. 0 = done. */
static int mixer_io(int set, int *v)
{
	struct snd_ctl_elem_value ev;
	int fd, r, err;

	fd = open(MIXER_DEV, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return -1;
	memset(&ev, 0, sizeof(ev));
	ev.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
	snprintf((char *)ev.id.name, sizeof(ev.id.name), "%s", MIXER_CTL);
	if (set)
		ev.value.integer.value[0] = *v;
	r = ioctl(fd, set ? SNDRV_CTL_IOCTL_ELEM_WRITE : SNDRV_CTL_IOCTL_ELEM_READ, &ev);
	err = errno;
	close(fd);
	if (r < 0) {
		errno = err;
		return -1;
	}
	if (!set) {
		long x = ev.value.integer.value[0];

		if (x < 0 || x > 255)
			return -1;
		*v = (int)x;
	}
	return 0;
}

/* the card's level now, -1 = no card */
int volume_read(void)
{
	int v;

	return mixer_io(0, &v) ? -1 : v;
}

/* 0 = the card took it */
int mixer_set(int v)
{
	return mixer_io(1, &v);
}

/* the mixer level as the percent the user hears, mapped the same way the
 * step itself and the event log use; -1 until the mixer was read */
int volume_percent(void)
{
	return volume < 0 ? -1 : (volume * 100 + 127) / 255;
}

/* The volume the console starts with: volume_percent in x7game.cfg, 0 to
 * 100; without one, or with nonsense, VOLUME_DEFAULT. (Only for the
 * monitor's first start: after a crash the level is the user's.) */
void volume_start(void)
{
	char value[32];
	long pct;

	if (conf_get("volume_percent", value, sizeof(value)) || parse_num(value, &pct) || pct < 0)
		pct = VOLUME_DEFAULT;
	if (pct > 100)
		pct = 100;
	if (mixer_set((int)(pct * 255 / 100)))
		say(C_AUDIO, "Volume: the sound card did not take %ld%% (%s)", pct, strerror(errno));
}

void volume_step(int up)
{
	/* from the card's level, not ours: a boxed app with "settings"
	 * opens the same control */
	int v = volume_read();

	if (v >= 0)
		volume = v;
	if (volume < 0)
		return;
	volume += up ? 16 : -16;
	if (volume > 255)
		volume = 255;
	if (volume < 0)
		volume = 0;
	if (mixer_set(volume)) {
		say(C_AUDIO, "Volume: the sound card did not take %d (%s)", volume,
		    strerror(errno));
		volume = volume_read();
		if (volume < 0)
			return;
	}
	display_state_write();
	overlay_publish(OV_VOLUME, volume_percent());
}

/* ------------------------------------------------------------- headphones */

char audio_sysfs[256];	/* .../1880a000.audio/headphones */

static int headphone_pin(void)
{
	char buf[128];
	char *s;

	if (!audio_sysfs[0] || read_file(audio_sysfs, buf, sizeof(buf)))
		return -1;
	s = strstr(buf, "level=");
	return s ? atoi(s + 6) : -1;
}

void report_headphones(int in, int initial)
{
	int pin = headphone_pin();

	if (in)
		say(C_AUDIO, "Headphone jack: %s -> sound on the HEADPHONES (speaker off)",
		    initial ? "headphones in" : "PLUGGED IN");
	else
		say(C_AUDIO, "Headphone jack: %s -> sound on the SPEAKER", initial ? "empty" : "UNPLUGGED");
	if (pin >= 0 && !initial)
		say(C_AUDIO, "  (detect pin L15 reads %d; if this is reversed, set headphone_plugged_level=%d in x7game/x7game.cfg)",
		    pin, in ? !pin : pin);
}

int headphones_now(void)
{
	unsigned long sw[(SW_MAX + 8 * sizeof(long)) / (8 * sizeof(long))];
	int i;

	for (i = 0; i < ninputs; i++) {
		if (strcmp(inputs[i].name, "R36S headphone jack"))
			continue;
		memset(sw, 0, sizeof(sw));
		if (ioctl(inputs[i].fd, EVIOCGSW(sizeof(sw)), sw) < 0)
			return -1;
		return !!(sw[SW_HEADPHONE_INSERT / (8 * sizeof(long))] &
			  (1UL << (SW_HEADPHONE_INSERT % (8 * sizeof(long)))));
	}
	return -1;
}
