// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * slide - the two page pictures and the frames put together from them.
 *
 * The pictures are malloc'd only while a move runs: each is about 550 KB,
 * and the emulators need nearly all of the memory, so nothing stays.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "gfx.h"
#include "motion.h"
#include "slide.h"

#define PIC_W	640
#define PIC_H	(480 - SL_Y0)

static uint16_t *pic[2];
static uint16_t bg = RGB(255, 255, 255);	/* what the pages stand on */

void slide_set_background(uint16_t c)
{
	bg = c;
}

int slide_begin(void)
{
	/* Reduce motion Max: no move, the caller changes page at once */
	if (motion_level() == MOTION_MAX)
		return -1;
	if (pic[0])
		slide_end();
#ifdef X7_HEADLESS
	/* the test build can play "no memory for the pictures" */
	if (getenv("X7FE_NOSLIDE"))
		return -1;
#endif
	pic[0] = malloc((size_t)PIC_W * PIC_H * sizeof(uint16_t));
	pic[1] = malloc((size_t)PIC_W * PIC_H * sizeof(uint16_t));
	if (!pic[0] || !pic[1]) {
		slide_end();
		return -1;
	}
	return 0;
}

void slide_end(void)
{
	free(pic[0]);
	free(pic[1]);
	pic[0] = pic[1] = NULL;
}

int slide_active(void)
{
	return pic[0] != NULL;
}

void slide_grab(int which)
{
	int y;

	if (!pic[which] || !gfx_hi)
		return;
	for (y = 0; y < PIC_H; y++)
		memcpy(&pic[which][(size_t)y * PIC_W], &gfx_hi[SL_Y0 + y][0],
		       PIC_W * sizeof(uint16_t));
}

void slide_full(int dir, float pos)
{
	int dx, y;

	if (!pic[0] || !pic[1])
		return;
	dx = (int)(PIC_W * pos + 0.5f);
	if (dx < 0)
		dx = 0;
	if (dx > PIC_W)
		dx = PIC_W;
	for (y = 0; y < PIC_H; y++) {
		const uint16_t *a = &pic[SLIDE_OUT][(size_t)y * PIC_W];
		const uint16_t *b = &pic[SLIDE_IN][(size_t)y * PIC_W];
		uint16_t *d = &gfx_hi[SL_Y0 + y][0];

		if (dir > 0) {
			/* the old page's right part is left of the screen's
			 * edge first, the new page enters from the right */
			memcpy(d, a + dx, (PIC_W - dx) * sizeof(uint16_t));
			memcpy(d + PIC_W - dx, b, dx * sizeof(uint16_t));
		} else {
			memcpy(d + dx, a, (PIC_W - dx) * sizeof(uint16_t));
			memcpy(d, b + PIC_W - dx, dx * sizeof(uint16_t));
		}
	}
}

/* d + (s - d) * a / 32 on 565 pixels, a 0..32: the green is spread to the
 * top half of the word so the three channels are multiplied at once */
static inline uint16_t mix565(uint16_t d, uint16_t s, uint32_t a)
{
	uint32_t dd = ((uint32_t)d | ((uint32_t)d << 16)) & 0x07E0F81FU;
	uint32_t ss = ((uint32_t)s | ((uint32_t)s << 16)) & 0x07E0F81FU;
	uint32_t r = ((ss * a + dd * (32 - a)) >> 5) & 0x07E0F81FU;

	return (uint16_t)(r | (r >> 16));
}

/* one picture laid over the row at the offset off (the picture's pixel x
 * lands on x + off), a 0..32 of it showing; the rest of the row stays */
static void lay_row(uint16_t *d, const uint16_t *src, int off, uint32_t a)
{
	int x0 = off > 0 ? off : 0;
	int x1 = off < 0 ? PIC_W + off : PIC_W;
	int x;

	if (a == 0 || x1 <= x0)
		return;
	if (a >= 32) {
		memcpy(d + x0, src + x0 - off, (size_t)(x1 - x0) *
		       sizeof(uint16_t));
		return;
	}
	for (x = x0; x < x1; x++)
		d[x] = mix565(d[x], src[x - off], a);
}

void slide_axis(int dir, float pos, float fade_out, float fade_in)
{
	int off_out = -dir * (int)(SLIDE_AXIS_DIST * pos + 0.5f);
	int off_in = dir * (int)(SLIDE_AXIS_DIST * (1.0f - pos) + 0.5f);
	uint32_t ao = (uint32_t)(fade_out * 32.0f + 0.5f);
	uint32_t ai = (uint32_t)(fade_in * 32.0f + 0.5f);
	int x, y;

	if (!pic[0] || !pic[1])
		return;
	if (ao > 32)
		ao = 32;
	if (ai > 32)
		ai = 32;
	for (y = 0; y < PIC_H; y++) {
		uint16_t *d = &gfx_hi[SL_Y0 + y][0];

		/* both pages stand on the background: each fades through it */
		for (x = 0; x < PIC_W; x++)
			d[x] = bg;
		lay_row(d, &pic[SLIDE_OUT][(size_t)y * PIC_W], off_out, ao);
		lay_row(d, &pic[SLIDE_IN][(size_t)y * PIC_W], off_in, ai);
	}
}
