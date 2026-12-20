/* gtetest: ReARMed's GTE as built for X7 (gte.c with the multiply-accumulate
 *  fast path) against the same file without it, on random register contents
 *  and every GTE command with random sf/lm/mx/v/cv fields. Values near the
 *  limits are favoured so the overflow paths get exercised. Prints how many
 *  cases differ (all 64 CP2 registers are compared). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t r[64]; } cp2_t;	/* CP2D then CP2C */

void gteDispatch(void *regs, uint32_t code);
void ref_gteDispatch(void *regs, uint32_t code);

/* what gte.c needs from the rest of the core */
char psxRegs[4096];
void log_unhandled(const char *fmt, ...) { (void)fmt; }

static uint64_t rs = 0x9e3779b97f4a7c15ull;
static uint32_t rnd(void)
{
	rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
	return (uint32_t)(rs >> 16);
}

static uint32_t val(void)
{
	static const uint32_t edge[] = {
		0, 1, 0xffffffff, 0x7fff, 0x8000, 0xffff8000, 0x7fffffff, 0x80000000,
		0x7ff3ffff, 0x7ff40000, 0x80000001, 0x800c0000, 0x800bffff, 0x800c0001,
		0x7ff3fffe, 0x00007fff, 0xffff7fff, 0x3fffffff, 0xc0000000, 0x7fff7fff,
		0x80008000, 0x80007fff, 0x7fff8000, 0x00010001 };
	switch (rnd() % 6) {
	case 0: return edge[rnd() % (sizeof(edge) / sizeof(edge[0]))];
	case 1: return (rnd() & 0xffff) | ((rnd() & 0xffff) << 16);
	case 2: { int32_t s = (int32_t)(rnd() % 4096) - 2048; return ((uint32_t)s & 0xffff) | ((uint32_t)(int16_t)(rnd() % 4096 - 2048) << 16); }
	case 3: return rnd() % 0x10000;
	case 4: return (uint32_t)((int32_t)(rnd() % 0x2000000) - 0x1000000);
	default: return rnd() ^ (rnd() << 16);
	}
}

static const uint8_t ops[] = { 0x01, 0x06, 0x0c, 0x10, 0x11, 0x12, 0x13, 0x14,
	0x16, 0x1b, 0x1c, 0x1e, 0x20, 0x28, 0x29, 0x2a, 0x2d, 0x2e, 0x30, 0x3d,
	0x3e, 0x3f };

int main(int argc, char **argv)
{
	long n = argc > 1 ? atol(argv[1]) : 2000000, bad = 0, i;
	unsigned per_op_bad[64] = {0};

	for (i = 0; i < n; i++) {
		cp2_t a, b;
		uint32_t code;
		int k;

		for (k = 0; k < 64; k++)
			a.r[k] = val();
		code = ops[rnd() % sizeof(ops)] | ((rnd() & 0x1f) << 10) |
			(rnd() & 0x100000 ? 1u << 19 : 0) | ((rnd() & 0x3f) << 13);
		code |= 0x4a000000;
		memcpy(&b, &a, sizeof(a));
		gteDispatch(&a, code);
		ref_gteDispatch(&b, code);
		if (memcmp(&a, &b, sizeof(a))) {
			if (bad < 10) {
				printf("differ: code %08x\n", code);
				for (k = 0; k < 64; k++)
					if (a.r[k] != b.r[k])
						printf("  reg %2d: %08x ref %08x\n", k, a.r[k], b.r[k]);
			}
			bad++;
			per_op_bad[code & 0x3f]++;
		}
	}
	printf("%ld cases, %ld differ\n", n, bad);
	for (i = 0; i < 64; i++)
		if (per_op_bad[i])
			printf("  op %02lx: %u\n", i, per_op_bad[i]);
	return bad != 0;
}
