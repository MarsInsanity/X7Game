/* Compare bgr555_to_rgb565 and bgr555_to_rgb565_512_to_320 (the build
 * under test) with ReARMed's generic versions (ref_*) for every
 * source/destination alignment and many lengths; check nothing outside the
 * row is written. Built by build.sh; run under qemu-mipsel. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

void bgr555_to_rgb565(void *dst, const void *src, int pixels);
void ref_bgr555_to_rgb565(void *dst, const void *src, int pixels);
void bgr555_to_rgb565_512_to_320(void *dst, const void *src, int dpixels);
void ref_bgr555_to_rgb565_512_to_320(void *dst, const void *src, int dpixels);

#define N 1200
#define GUARD 64
static uint16_t src[2 * N + 64] __attribute__((aligned(64)));
static uint16_t a[N + 2 * GUARD] __attribute__((aligned(64)));
static uint16_t b[N + 2 * GUARD] __attribute__((aligned(64)));

int main(void)
{
	uint32_t x = 12345;
	long cases = 0, bad = 0;
	int i, so, dof, len;

	for (i = 0; i < 2 * N + 64; i++) {
		x = x * 1103515245u + 12345u;
		src[i] = (uint16_t)(x >> 8);
	}
	for (so = 0; so < 16; so++)
	for (dof = 0; dof < 16; dof++)
	for (len = 0; len <= 700; len += (len < 64 ? 1 : 7)) {
		uint16_t *da = a + GUARD + dof, *db = b + GUARD + dof;
		memset(a, 0x5a, sizeof(a));
		memset(b, 0x5a, sizeof(b));
		bgr555_to_rgb565(da, src + so, len);
		ref_bgr555_to_rgb565(db, src + so, len);
		cases++;
		/* the row must match; outside it, ours must be untouched (the
		 * generic version may write past short rows, so not compared) */
		if (memcmp(da, db, len * 2)) {
			if (bad++ < 5) printf("row differs: so=%d dof=%d len=%d\n", so, dof, len);
			continue;
		}
		for (i = 0; i < (int)(sizeof(a) / 2); i++) {
			if (&a[i] >= da && &a[i] < da + len) continue;
			if (a[i] != 0x5a5a) {
				if (bad++ < 5) printf("wrote outside: so=%d dof=%d len=%d at %d\n",
					so, dof, len, (int)(&a[i] - da));
				break;
			}
		}
	}
	/* 512 -> 320: whole groups of 10 destination pixels; the destination
	 * is 32-bit aligned */
	for (so = 0; so < 16; so++)
	for (dof = 0; dof < 32; dof += 2)
	for (len = 0; len <= 400; len++) {
		uint16_t *da = a + GUARD + dof, *db = b + GUARD + dof;
		int done = len / 10 * 10;
		memset(a, 0x5a, sizeof(a));
		memset(b, 0x5a, sizeof(b));
		bgr555_to_rgb565_512_to_320(da, src + so, len);
		ref_bgr555_to_rgb565_512_to_320(db, src + so, len);
		cases++;
		if (memcmp(da, db, done * 2)) {
			if (bad++ < 5) printf("512: row differs: so=%d dof=%d len=%d\n", so, dof, len);
			continue;
		}
		for (i = 0; i < (int)(sizeof(a) / 2); i++) {
			if (&a[i] >= da && &a[i] < da + done) continue;
			if (a[i] != 0x5a5a) {
				if (bad++ < 5) printf("512: wrote outside: so=%d dof=%d len=%d at %d\n",
					so, dof, len, (int)(&a[i] - da));
				break;
			}
		}
	}
	printf("%ld cases, %ld bad\n", cases, bad);
	return bad != 0;
}
