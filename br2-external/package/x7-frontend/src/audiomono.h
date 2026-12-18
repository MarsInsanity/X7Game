// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * audiomono - the console's mono/stereo output, see audiomono.c.
 *
 * The setting lives in x7game/x7game.cfg on the boot partition, where
 * S00x7boot collects it and S30x7audio writes the ALSA override at boot:
 *
 *   audio_mono=1   mono (the default, also when the key is absent or bad)
 *   audio_mono=0   stereo (headphones)
 *
 * A change is written back to the card (for the next start) and to the two
 * /run files S30x7audio writes (for every sound opened from now on). The
 * frontend's own clips are mono already: sfx.c writes the same sample to
 * both channels, so nothing there needs to change.
 */
#ifndef X7_AUDIOMONO_H
#define X7_AUDIOMONO_H

/* the setting as the boot scripts read it: 1 when absent or not 0 or 1 */
int audio_mono_get(void);
/* save 1 (mono) or 0 (stereo): 0 ok, -1 when the card refused the write */
int audio_mono_set(int on);

#endif
