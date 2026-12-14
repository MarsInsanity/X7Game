// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7alloc - the counted allocator the drawing and scanning modules use
 * (storage.c's st_alloc(), usage.c's u_alloc()): a zeroed block with a
 * two-size_t header that remembers its size, so the module can say how
 * much it holds.
 *
 * The first size_t of the header is the block's size, the second keeps
 * the payload aligned: the target ABI (mipsel, -mabi=32) has
 * sizeof(size_t) == 4 but wants 8-byte alignment for uint64_t, and the
 * blocks hold uint64_t fields (storage.c's struct sort_key's key, the
 * usage bar's vertices); one size_t would leave every block 4 mod 8, and
 * the accesses would work only through the kernel's slow unaligned-access
 * emulation.
 */
#ifndef X7_ALLOC_H
#define X7_ALLOC_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

_Static_assert(sizeof(size_t) * 2 % _Alignof(uint64_t) == 0,
	       "the header must keep the blocks uint64_t-aligned");

/* n zeroed bytes, *held += n; NULL when out of memory */
static inline void *x7_alloc(size_t n, long *held)
{
	size_t *p = calloc(1, n + sizeof(size_t) * 2);

	if (!p)
		return NULL;
	p[0] = n;
	*held += (long)n;
	return p + 2;
}

/* give back a block of x7_alloc(); NULL is fine */
static inline void x7_free(void *q, long *held)
{
	size_t *p = q;

	if (!p)
		return;
	*held -= (long)p[-2];
	free(p - 2);
}

#endif
