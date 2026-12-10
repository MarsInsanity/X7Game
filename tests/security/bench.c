#include <stdio.h>
#include <time.h>
#include "security.h"

int main(void)
{
	unsigned char out[32];
	const char *p = "1234";
	const char *s = "0123456789abcdef";
	struct timespec a, b;
	double ms;
	int it[] = { 10000, 40000, 100000 };
	unsigned int i;

	for (i = 0; i < 3; i++) {
		clock_gettime(CLOCK_MONOTONIC, &a);
		sec_pbkdf2_sha256(p, 4, s, 16, it[i], out, 32);
		clock_gettime(CLOCK_MONOTONIC, &b);
		ms = (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6;
		printf("iters=%d  %.1f ms  %.3f us/iter\n", it[i], ms,
		       ms * 1000 / it[i]);
	}
	return 0;
}
