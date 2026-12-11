// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * labelfit - a picture fitted to a label, not cropped to it (a port's
 * box art on its microSD card, labels.c).
 *
 * r3d.c shows a label picture centre-cropped to the label's aspect: right
 * for a game's cover on a cartridge, wrong for a picture that is a whole
 * object, like a port's box art (a floppy disk, square, on a portrait
 * label). labelfit() builds the label's own texture from such a picture:
 * the whole picture scaled to fit the label, centred, the rest of the label
 * in the colour of the card. The texture has the label's aspect, so r3d
 * has nothing left to crop; it is no larger than the decoder's picture
 * (THUMB_W x THUMB_H), so the memory a label takes does not change.
 */
#ifndef X7_LABELFIT_H
#define X7_LABELFIT_H

#include <stdint.h>

/* a picture whose aspect is within this factor of the label's is left to
 * the crop (it cuts a few percent): 1.12 */
#define LABELFIT_MARGIN	1.12f

/* the texture for src (sw x sh, RGB565) on a label of aspect (width over
 * height) over bg: malloc'd, *ow x *oh, or NULL when the picture is close
 * enough to the label's shape to be cropped as before (or on no memory or
 * a bad argument: the caller uses src as it is) */
uint16_t *labelfit(const uint16_t *src, int sw, int sh, float aspect,
		   uint16_t bg, int *ow, int *oh);

#endif
