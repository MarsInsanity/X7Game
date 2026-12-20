/* pfbench: prefetch strategies for the 15-to-16-bit frame conversion on the
 *  R36SX. A 368x240 frame from a PS1-VRAM-sized buffer (rows 2 KB apart,
 *  as vout_flip() converts it, one call per row) into a packed buffer.
 *   v0: prefetch 192 bytes ahead in the row (what cspace.c does now)
 *   v1: 384 bytes ahead
 *   v2: v0 plus the same spot one VRAM row down (the next call's data)
 *   v3: v2 plus a load from the next row's start (TLB entry for its page,
 *       which a prefetch alone can't get) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

#define PFS(d_) __asm__ __volatile__ ("pref 30, 0(%0)" :: "r"(d_) : "memory")
#define ONE(i_) { uint32_t p_ = ((const uint32_t *)s)[i_]; \
	d[i_] = ((p_ & 0x001f001f) << 11) | ((p_ & 0x03e003e0) << 1) | ((p_ & 0x7c007c00) >> 10); }

static volatile uint32_t sink;

#define VARIANT(name_, AHEAD, NEXTROW, TOUCH) \
static void name_(uint16_t *dst, const uint16_t *src, int pixels) \
{ \
	uint32_t *d = (uint32_t *)dst; const uint16_t *s = src; int n = pixels >> 1; \
	if (TOUCH) sink = *(volatile const uint32_t *)(src + 1024); \
	for (; n >= 8; n -= 8, s += 16, d += 8) { \
		__builtin_prefetch(s + AHEAD); \
		if (NEXTROW) __builtin_prefetch(s + 1024); \
		PFS(d); \
		ONE(0); ONE(1); ONE(2); ONE(3); ONE(4); ONE(5); ONE(6); ONE(7); \
	} \
	for (; n > 0; n--, s += 2, d++) ONE(0); \
}
VARIANT(v0, 96, 0, 0)
VARIANT(v1, 192, 0, 0)
VARIANT(v2, 96, 1, 0)
VARIANT(v3, 96, 1, 1)

typedef void (*fn)(uint16_t *, const uint16_t *, int);

static double frame(fn f, uint16_t *vram, uint16_t *out, int frames)
{
	double t0 = now();
	int i, y;
	for (i = 0; i < frames; i++) {
		/* the GPU has drawn over a different part of VRAM since */
		const uint16_t *base = vram + (i & 1) * 512 * 1024 / 2;
		for (y = 0; y < 240; y++)
			f(out + y * 368, base + y * 1024, 368);
	}
	return (now() - t0) / frames * 1e6;
}

int main(int argc, char **argv)
{
	int frames = argc > 1 ? atoi(argv[1]) : 200, i, r;
	/* two 1 MB "VRAMs" so a frame never starts cache-warm */
	uint16_t *vram = aligned_alloc(4096, 2 * 1024 * 1024);
	uint16_t *out = aligned_alloc(4096, 368 * 240 * 2 + 64);
	for (i = 0; i < 1024 * 1024; i++)
		vram[i] = (uint16_t)(i * 2654435761u >> 13);
	memset(out, 0, 368 * 240 * 2);
	for (r = 0; r < 3; r++)
		printf("368x240: v0 %7.1f us  v1 %7.1f us  v2 %7.1f us  v3 %7.1f us\n",
			frame(v0, vram, out, frames), frame(v1, vram, out, frames),
			frame(v2, vram, out, frames), frame(v3, vram, out, frames));
	return 0;
}
