// SPDX-License-Identifier: Unlicense
/*
 * biosmd5 - MD5 from RFC 1321, written for X7 Game and dedicated to the
 * public domain (Unlicense). Compact and incremental: the BIOS page feeds
 * it a block at a time across frames. The target (MIPS 74Kc) is
 * little-endian, as are the hosts the tests run on; the byte words below
 * are loaded that way, matching the RFC's little-endian digest words.
 */
#include <string.h>

#include "biosmd5.h"

static const uint32_t K[64] = {
	0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu,
	0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
	0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu,
	0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
	0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau,
	0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
	0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu,
	0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
	0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu,
	0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
	0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u,
	0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
	0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u,
	0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
	0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u,
	0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u
};

static const unsigned char S[64] = {
	7, 12, 17, 22,  7, 12, 17, 22,  7, 12, 17, 22,  7, 12, 17, 22,
	5,  9, 14, 20,  5,  9, 14, 20,  5,  9, 14, 20,  5,  9, 14, 20,
	4, 11, 16, 23,  4, 11, 16, 23,  4, 11, 16, 23,  4, 11, 16, 23,
	6, 10, 15, 21,  6, 10, 15, 21,  6, 10, 15, 21,  6, 10, 15, 21
};

#define ROT(x, n)	(((x) << (n)) | ((x) >> (32 - (n))))

static void block(struct md5_ctx *c, const unsigned char *p)
{
	uint32_t m[16], a, b, cc, d;
	int i;

	for (i = 0; i < 16; i++)
		m[i] = (uint32_t)p[i * 4] | ((uint32_t)p[i * 4 + 1] << 8) |
		       ((uint32_t)p[i * 4 + 2] << 16) |
		       ((uint32_t)p[i * 4 + 3] << 24);
	a = c->a;
	b = c->b;
	cc = c->c;
	d = c->d;
	for (i = 0; i < 64; i++) {
		uint32_t f;
		int g;

		if (i < 16) {
			f = (b & cc) | (~b & d);
			g = i;
		} else if (i < 32) {
			f = (d & b) | (~d & cc);
			g = (5 * i + 1) & 15;
		} else if (i < 48) {
			f = b ^ cc ^ d;
			g = (3 * i + 5) & 15;
		} else {
			f = cc ^ (b | ~d);
			g = (7 * i) & 15;
		}
		f += a + K[i] + m[g];
		a = d;
		d = cc;
		cc = b;
		b += ROT(f, S[i]);
	}
	c->a += a;
	c->b += b;
	c->c += cc;
	c->d += d;
}

void md5_init(struct md5_ctx *c)
{
	c->a = 0x67452301u;
	c->b = 0xefcdab89u;
	c->c = 0x98badcfeu;
	c->d = 0x10325476u;
	c->bytes = 0;
	c->have = 0;
}

void md5_update(struct md5_ctx *c, const void *data, size_t n)
{
	const unsigned char *p = data;

	c->bytes += n;
	if (c->have) {
		size_t t = 64 - c->have;

		if (t > n)
			t = n;
		memcpy(c->block + c->have, p, t);
		c->have += t;
		p += t;
		n -= t;
		if (c->have == 64) {
			block(c, c->block);
			c->have = 0;
		}
	}
	while (n >= 64) {
		block(c, p);
		p += 64;
		n -= 64;
	}
	if (n) {
		memcpy(c->block, p, n);
		c->have = n;
	}
}

void md5_final(struct md5_ctx *c, unsigned char out[16])
{
	uint64_t bits = c->bytes * 8;
	unsigned char pad[128];	/* 1..64 zeros plus 8 length bytes */
	size_t n = (c->have < 56) ? 56 - c->have : 120 - c->have;
	int i;

	memset(pad, 0, sizeof(pad));
	pad[0] = 0x80;
	md5_update(c, pad, n);
	for (i = 0; i < 8; i++)
		pad[i] = (unsigned char)(bits >> (i * 8));
	md5_update(c, pad, 8);
	for (i = 0; i < 4; i++) {
		/* the digest is A, B, C, D, each little-endian */
		out[i] = (unsigned char)(c->a >> (i * 8));
		out[4 + i] = (unsigned char)(c->b >> (i * 8));
		out[8 + i] = (unsigned char)(c->c >> (i * 8));
		out[12 + i] = (unsigned char)(c->d >> (i * 8));
	}
}

void md5_hex(const unsigned char out[16], char hex[33])
{
	static const char digits[] = "0123456789abcdef";
	int i;

	for (i = 0; i < 16; i++) {
		hex[i * 2] = digits[out[i] >> 4];
		hex[i * 2 + 1] = digits[out[i] & 15];
	}
	hex[32] = 0;
}
