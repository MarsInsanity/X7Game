// SPDX-License-Identifier: Unlicense
/*
 * biosmd5 - a small MD5 for the BIOS checklist. Written from RFC 1321;
 * dedicated to the public domain (Unlicense). Only checksums are kept: no
 * BIOS data is ever stored in the image or in this repository.
 *
 * The update function takes arbitrary byte counts, so the page can feed it
 * a few KiB per frame without holding a whole 512 KiB BIOS in memory.
 */
#ifndef X7_BIOSMD5_H
#define X7_BIOSMD5_H

#include <stddef.h>
#include <stdint.h>

struct md5_ctx {
	uint32_t a, b, c, d;
	uint64_t bytes;
	unsigned char block[64];
	size_t have;
};

void md5_init(struct md5_ctx *c);
void md5_update(struct md5_ctx *c, const void *data, size_t n);
void md5_final(struct md5_ctx *c, unsigned char out[16]);
/* lowercase hex, 32 characters plus the NUL */
void md5_hex(const unsigned char out[16], char hex[33]);

#endif
