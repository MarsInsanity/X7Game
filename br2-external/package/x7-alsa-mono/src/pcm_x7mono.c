/*
 * x7mono: an ALSA PCM plugin that plays (left + right) / 2 on both channels.
 *
 * X7 Game's consoles have one speaker, so the default playback device mixes
 * stereo down to mono. alsa-lib's own "route" plugin can do that, but its
 * general code spends about 0.3 microseconds on every output sample on the
 * R36SX (it sums in floating point, one sample at a time, through tables of
 * jump targets): 0.44 ms of every 16.7 ms video frame, in every emulator.
 * This plugin does only this one mix, in a plain integer loop: 0.02 ms.
 * The samples are the same (tests/boot: alsacfgtest mix).
 *
 *	pcm.x7-route-mono {
 *		type x7mono
 *		slave.pcm "hw:0,0"
 *	}
 *
 * 16-bit stereo in and out, any rate the slave takes (put "plug" above it
 * for other formats, as for route). An odd sum rounds down, so the result is
 * at most one step (of 65536) below the exact mean.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>

static inline void *area_at(const snd_pcm_channel_area_t *a, snd_pcm_uframes_t off)
{
	return (char *)a->addr + (a->first + a->step * off) / 8;
}

/* both channels in one buffer, 4 bytes a frame, left first */
static inline int interleaved(const snd_pcm_channel_area_t *a)
{
	return a[0].addr == a[1].addr && a[0].step == 32 && a[1].step == 32 &&
	       (a[0].first & 7) == 0 && a[1].first == a[0].first + 16;
}

static snd_pcm_sframes_t x7mono_transfer(snd_pcm_extplug_t *ext,
					 const snd_pcm_channel_area_t *dst_areas,
					 snd_pcm_uframes_t dst_offset,
					 const snd_pcm_channel_area_t *src_areas,
					 snd_pcm_uframes_t src_offset,
					 snd_pcm_uframes_t size)
{
	snd_pcm_uframes_t i;

	(void)ext;
	if (interleaved(src_areas) && interleaved(dst_areas)) {
		const int16_t *s = area_at(&src_areas[0], src_offset);
		void *dp = area_at(&dst_areas[0], dst_offset);

		if (((uintptr_t)dp & 3) == 0) {
			/* the usual case. The destination is often the sound
			 * card's own buffer, mapped uncached: one 32-bit
			 * store a frame, and never a read from it */
			uint32_t *d = dp;

			for (i = 0; i < size; i++) {
				uint32_t m = (uint16_t)((s[2 * i] + s[2 * i + 1]) >> 1);

				d[i] = m | (m << 16);
			}
		} else {
			int16_t *d = dp;

			for (i = 0; i < size; i++) {
				int16_t m = (s[2 * i] + s[2 * i + 1]) >> 1;

				d[2 * i] = m;
				d[2 * i + 1] = m;
			}
		}
		return size;
	}
	{
		/* any other layout (separate buffers a channel, ...) */
		const char *sl = area_at(&src_areas[0], src_offset);
		const char *sr = area_at(&src_areas[1], src_offset);
		char *dl = area_at(&dst_areas[0], dst_offset);
		char *dr = area_at(&dst_areas[1], dst_offset);
		const unsigned int sls = src_areas[0].step / 8, srs = src_areas[1].step / 8;
		const unsigned int dls = dst_areas[0].step / 8, drs = dst_areas[1].step / 8;

		for (i = 0; i < size; i++) {
			int16_t l, r, m;

			memcpy(&l, sl, 2);
			memcpy(&r, sr, 2);
			m = (l + r) >> 1;
			memcpy(dl, &m, 2);
			memcpy(dr, &m, 2);
			sl += sls; sr += srs; dl += dls; dr += drs;
		}
	}
	return size;
}

static int x7mono_close(snd_pcm_extplug_t *ext)
{
	free(ext);
	return 0;
}

static const snd_pcm_extplug_callback_t x7mono_callback = {
	.transfer = x7mono_transfer,
	.close = x7mono_close,
};

SND_PCM_PLUGIN_DEFINE_FUNC(x7mono)
{
	snd_config_iterator_t i, next;
	snd_config_t *sconf = NULL;
	snd_pcm_extplug_t *ext;
	int err;

	snd_config_for_each(i, next, conf) {
		snd_config_t *n = snd_config_iterator_entry(i);
		const char *id;

		if (snd_config_get_id(n, &id) < 0)
			continue;
		if (!strcmp(id, "comment") || !strcmp(id, "type") || !strcmp(id, "hint"))
			continue;
		if (!strcmp(id, "slave")) {
			sconf = n;
			continue;
		}
		SNDERR("x7mono: unknown field %s", id);
		return -EINVAL;
	}
	if (!sconf) {
		SNDERR("x7mono: no slave defined");
		return -EINVAL;
	}

	ext = calloc(1, sizeof(*ext));
	if (!ext)
		return -ENOMEM;
	ext->version = SND_PCM_EXTPLUG_VERSION;
	ext->name = "X7 Game mono mix";
	ext->callback = &x7mono_callback;
	ext->private_data = ext;

	err = snd_pcm_extplug_create(ext, name, root, sconf, stream, mode);
	if (err < 0) {
		free(ext);
		return err;
	}
	/* from here on, closing the PCM frees ext (x7mono_close) */
	if ((err = snd_pcm_extplug_set_param(ext, SND_PCM_EXTPLUG_HW_CHANNELS, 2)) < 0 ||
	    (err = snd_pcm_extplug_set_slave_param(ext, SND_PCM_EXTPLUG_HW_CHANNELS, 2)) < 0 ||
	    (err = snd_pcm_extplug_set_param(ext, SND_PCM_EXTPLUG_HW_FORMAT, SND_PCM_FORMAT_S16)) < 0 ||
	    (err = snd_pcm_extplug_set_slave_param(ext, SND_PCM_EXTPLUG_HW_FORMAT, SND_PCM_FORMAT_S16)) < 0) {
		snd_pcm_extplug_delete(ext);
		return err;
	}
	*pcmp = ext->pcm;
	return 0;
}

SND_PCM_PLUGIN_SYMBOL(x7mono);
