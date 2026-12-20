/* Time the converters on the console: a frame of 240 rows from a PS1-VRAM
 * sized buffer (2 KB row stride) into a packed 320- or 368-wide frame,
 * ours against ReARMed's generic versions. Built by build.sh. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void bgr555_to_rgb565(void *dst, const void *src, int pixels);
void ref_bgr555_to_rgb565(void *dst, const void *src, int pixels);
void bgr555_to_rgb565_512_to_320(void *dst, const void *src, int dpixels);
void ref_bgr555_to_rgb565_512_to_320(void *dst, const void *src, int dpixels);

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

typedef void (*fn)(void *, const void *, int);

static double frame(fn f, uint16_t *vram, uint16_t *out, int w, int sw, int frames)
{
	double t0 = now();
	int i, y;
	for (i = 0; i < frames; i++)
		for (y = 0; y < 240; y++)
			f(out + y * w, vram + (y * 2 + (i & 1)) * 1024 + (i & 7) * 8, sw == 512 ? w : w);
	return (now() - t0) / frames * 1e6;
}

int main(int argc, char **argv)
{
	int frames = argc > 1 ? atoi(argv[1]) : 200;
	uint16_t *vram = aligned_alloc(64, 1024 * 512 * 2);
	uint16_t *out = aligned_alloc(64, 368 * 240 * 2);
	int i, r;

	for (i = 0; i < 1024 * 512; i++)
		vram[i] = (uint16_t)(i * 2654435761u >> 13);
	memset(out, 0, 368 * 240 * 2);
	for (r = 0; r < 3; r++) {
		printf("512->320: ref %7.1f us  new %7.1f us\n",
			frame(ref_bgr555_to_rgb565_512_to_320, vram, out, 320, 512, frames),
			frame(bgr555_to_rgb565_512_to_320, vram, out, 320, 512, frames));
		printf("320:      ref %7.1f us  new %7.1f us\n",
			frame(ref_bgr555_to_rgb565, vram, out, 320, 320, frames),
			frame(bgr555_to_rgb565, vram, out, 320, 320, frames));
		printf("368:      ref %7.1f us  new %7.1f us\n",
			frame(ref_bgr555_to_rgb565, vram, out, 368, 368, frames),
			frame(bgr555_to_rgb565, vram, out, 368, 368, frames));
	}
	return 0;
}
