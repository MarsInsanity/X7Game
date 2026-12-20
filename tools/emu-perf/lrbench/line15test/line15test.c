/*
 * Checks x7_line15_words() (pcsx4all src/port/r36sx/x7_line15.h) against
 * the plain C conversion: every 16-bit value in both halves of a word,
 * every line length from 0 to 70 words at both prefetch distances, and
 * that nothing past the line is written. Prints "line15test: ok" or the
 * first difference.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "x7_line15.h"

static uint32_t src[65536 + 64], dst[65536 + 64], ref[65536 + 64];

static int check(const char *what, int n, int bgr)
{
	int i;

	for (i = 0; i < n; i++)
		ref[i] = bgr ? BGR565X2(src[i]) : RGB565X2(src[i]);
	for (i = 0; i < n; i++)
		if (dst[i] != ref[i]) {
			printf("%s bgr=%d n=%d: word %d src %08x got %08x want %08x\n",
			       what, bgr, n, i, src[i], dst[i], ref[i]);
			return 1;
		}
	for (i = n; i < n + 16; i++)
		if (dst[i] != 0xdeadbeefu) {
			printf("%s bgr=%d n=%d: wrote past the end at word %d\n", what, bgr, n, i);
			return 1;
		}
	return 0;
}

int main(void)
{
	static const uint32_t other[] = { 0x0000, 0xffff, 0x8000, 0x7fff, 0x1234, 0xa5a5 };
	unsigned int i, k;
	int bgr, n, pf, bad = 0;

	for (bgr = 0; bgr < 2; bgr++)
		for (k = 0; k < sizeof(other) / sizeof(other[0]); k++)
			for (int hi = 0; hi < 2; hi++) {
				for (i = 0; i < 65536; i++)
					src[i] = hi ? (i << 16) | other[k] : (other[k] << 16) | i;
				for (i = 0; i < 65536 + 16; i++)
					dst[i] = 0xdeadbeefu;
				x7_line15_words(dst, src, 65536, bgr, 32);
				bad |= check("all values", 65536, bgr);
			}
	srand(1);
	for (i = 0; i < 65536; i++)
		src[i] = ((uint32_t)rand() << 16) ^ (uint32_t)rand();
	for (bgr = 0; bgr < 2; bgr++)
		for (pf = 0; pf <= 32; pf += 32)
			for (n = 0; n <= 70; n++) {
				for (i = 0; i < (unsigned)n + 16; i++)
					dst[i] = 0xdeadbeefu;
				x7_line15_words(dst, src, n, bgr, pf);
				bad |= check("lengths", n, bgr);
			}
#if defined(__mips_dspr2)
	printf("built with the DSP r2 conversion\n");
#endif
	printf("line15test: %s\n", bad ? "FAILED" : "ok");
	return bad;
}
