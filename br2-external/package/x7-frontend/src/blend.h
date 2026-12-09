// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * blend - one RGB565 pixel laid over another, for the moves between pages
 * and the toast's fade.
 */
#ifndef X7_BLEND_H
#define X7_BLEND_H

#include <stdint.h>

/* d + (s - d) * a / 32 on 565 pixels, a 0..32: the green is spread to the
 * top half of the word so the three channels are multiplied at once, and
 * no channel carries into the next */
static inline uint16_t mix565(uint16_t d, uint16_t s, uint32_t a)
{
	uint32_t dd = ((uint32_t)d | ((uint32_t)d << 16)) & 0x07E0F81FU;
	uint32_t ss = ((uint32_t)s | ((uint32_t)s << 16)) & 0x07E0F81FU;
	uint32_t r = ((ss * a + dd * (32 - a)) >> 5) & 0x07E0F81FU;

	return (uint16_t)(r | (r >> 16));
}

#endif
