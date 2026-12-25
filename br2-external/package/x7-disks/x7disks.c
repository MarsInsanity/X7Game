/*
 * x7disks.c - IPF disk images and zip archives for the X7 Game cores.
 *
 * The IPF decoder is a port of MAME's src/lib/formats/ipf_dsk.cpp by
 * Olivier Galibert (BSD-3-Clause, licence in x7disks.h), written for a
 * console without vectors: one track at a time into the drive's own
 * words, plus the weak and speed areas as short lists.
 */
#include "x7disks.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

static uint32_t be32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
	       ((uint32_t)p[2] << 8) | p[3];
}

static uint16_t le16(const uint8_t *p)
{
	return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
	       ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t crc_buf(const uint8_t *p, uint32_t n)
{
	return (uint32_t)crc32(crc32(0L, Z_NULL, 0), p, n);
}

/* ------------------------------------------------------------------ */
/* IPF tags                                                            */
/* ------------------------------------------------------------------ */

static int xrd(struct x7ipf *x, size_t off, void *buf, size_t n)
{
	if (x->mem) {
		if (off > x->mem_size || n > x->mem_size - off)
			return 0;
		memcpy(buf, x->mem + off, n);
		return 1;
	}
	if (off > x->file_size || n > x->file_size - off)
		return 0;
	if (fseek(x->file, (long)off, SEEK_SET))
		return 0;
	return fread(buf, 1, n, x->file) == n;
}

static int tag_crc_ok(const uint8_t *tag, uint32_t size)
{
	static const uint8_t zero[4] = { 0, 0, 0, 0 };
	uLong c = crc32(0L, Z_NULL, 0);

	if (size < 12)
		return 0;
	c = crc32(c, tag, 8);
	c = crc32(c, zero, 4);
	if (size > 12)
		c = crc32(c, tag + 12, size - 12);
	return (uint32_t)c == be32(tag + 8);
}

static int parse_imge(struct x7ipf *x, const uint8_t *p)
{
	uint32_t idx = be32(p + 64);
	uint32_t cyl = be32(p + 12), head = be32(p + 16);
	struct x7ipf_track *t;

	if (idx >= X7IPF_MAX_TRACKS)
		return 0;
	if (cyl < x->min_cylinder || cyl > x->max_cylinder)
		return 0;
	if (head < x->min_head || head > x->max_head)
		return 0;
	if (be32(p + 24) != 1)		/* sigtype: 2 us cells only */
		return 0;
	if (be32(p + 56) != 0)		/* process */
		return 0;
	t = &x->track[idx];
	t->info_set = 1;
	t->cylinder = cyl;
	t->head = head;
	t->type = be32(p + 20);
	t->index_cells = be32(p + 36);
	t->size_cells = be32(p + 48);
	t->block_count = be32(p + 52);
	return 1;
}

static int parse_data(struct x7ipf *x, const uint8_t *p, size_t payload_off,
		      size_t avail)
{
	uint32_t idx = be32(p + 24);
	uint32_t dsize = be32(p + 12);

	if (idx >= X7IPF_MAX_TRACKS)
		return 0;
	if (dsize > X7IPF_MAX_DATA || dsize > avail)
		return 0;
	x->track[idx].data_set = 1;
	x->track[idx].data_size = dsize;
	x->track[idx].data_off = (uint32_t)payload_off;
	x->track[idx].data_crc = be32(p + 20);
	return 1;
}

static int scan_tags(struct x7ipf *x, size_t size)
{
	static const uint8_t refh[12] = {
		0x43, 0x41, 0x50, 0x53, 0x00, 0x00, 0x00, 0x0c,
		0x1c, 0xd5, 0x73, 0xba
	};
	uint8_t tag[96];
	size_t pos = 0;
	uint32_t ntracks = 0;
	int i;

	if (!xrd(x, 0, tag, 12) || memcmp(tag, refh, 12) != 0)
		return 0;
	while (pos < size) {
		uint8_t hdr[12];
		uint32_t tsize, type;

		if (size - pos < 12 || !xrd(x, pos, hdr, 12))
			return 0;
		tsize = be32(hdr + 4);
		if (tsize < 12 || tsize > size - pos)
			return 0;
		type = be32(hdr);
		switch (type) {
		case 0x43415053:	/* CAPS */
			if (tsize != 12 || !tag_crc_ok(hdr, 12))
				return 0;
			pos += 12;
			break;
		case 0x494e464f:	/* INFO */
			if (tsize != 96 || !xrd(x, pos, tag, 96) ||
			    !tag_crc_ok(tag, 96))
				return 0;
			if (be32(tag + 12) != 1)
				return 0;
			x->encoder_type = be32(tag + 16);
			if (x->encoder_type != 1 && x->encoder_type != 2)
				return 0;
			if (be32(tag + 20) != 1)
				return 0;
			x->min_cylinder = be32(tag + 36);
			x->max_cylinder = be32(tag + 40);
			x->min_head = be32(tag + 44);
			x->max_head = be32(tag + 48);
			pos += 96;
			break;
		case 0x494d4745:	/* IMGE */
			if (tsize != 80 || !xrd(x, pos, tag, 80) ||
			    !tag_crc_ok(tag, 80) || !parse_imge(x, tag))
				return 0;
			pos += 80;
			break;
		case 0x44415441: {	/* DATA */
			uint32_t dsize;

			if (tsize != 28 || !xrd(x, pos, tag, 28) ||
			    !tag_crc_ok(tag, 28))
				return 0;
			if (!parse_data(x, tag, pos + 28, size - pos - 28))
				return 0;
			dsize = be32(tag + 12);
			pos += 28 + (size_t)dsize;
			break;
		}
		default:		/* TRCK, CTEX, CTEI ... */
			pos += tsize;
			break;
		}
	}
	for (i = 0; i < X7IPF_MAX_TRACKS; i++) {
		if (x->track[i].info_set && x->track[i].data_set)
			ntracks++;
		else if (x->track[i].info_set || x->track[i].data_set)
			return 0;
	}
	x->ntracks = ntracks;
	return 1;
}

static struct x7ipf *ipf_alloc(void)
{
	struct x7ipf *x = malloc(sizeof(*x));

	if (x)
		memset(x, 0, sizeof(*x));
	return x;
}

struct x7ipf *x7ipf_open(const char *path)
{
	struct x7ipf *x;
	FILE *f = fopen(path, "rb");
	long sz;

	if (!f)
		return NULL;
	x = ipf_alloc();
	if (!x) {
		fclose(f);
		return NULL;
	}
	if (fseek(f, 0, SEEK_END) || (sz = ftell(f)) < 12 ||
	    sz > X7IPF_MAX_FILE) {
		fclose(f);
		free(x);
		return NULL;
	}
	x->file = f;
	x->file_size = (size_t)sz;
	if (!scan_tags(x, x->file_size)) {
		fclose(f);
		free(x);
		return NULL;
	}
	return x;
}

struct x7ipf *x7ipf_open_mem(const void *data, size_t size)
{
	struct x7ipf *x = ipf_alloc();

	if (!x)
		return NULL;
	if (!data || size < 12 || size > X7IPF_MAX_FILE) {
		free(x);
		return NULL;
	}
	x->mem = data;
	x->mem_size = size;
	if (!scan_tags(x, size)) {
		free(x);
		return NULL;
	}
	return x;
}

void x7ipf_close(struct x7ipf *x)
{
	if (!x)
		return;
	if (x->file)
		fclose(x->file);
	free(x);
}

/* ------------------------------------------------------------------ */
/* IPF track decoder                                                   */
/* ------------------------------------------------------------------ */

struct ipf_dec {
	struct x7ipf *ipf;
	const uint8_t *data;
	const uint8_t *data_end;
	uint32_t data_size;
	const struct x7ipf_track *t;
	uint16_t *cells;
	uint32_t size_cells;
	uint32_t context;
	uint32_t rng;
	int dmb, raw;
	uint32_t nweak;
	struct x7ipf_area weak[X7IPF_MAX_AREAS];
	uint32_t ntset;
	struct x7ipf_area tset[X7IPF_MAX_BLOCKS + 8];
};

static uint32_t xorshift(uint32_t *s)
{
	uint32_t x = *s;

	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*s = x ? x : 1;
	return x;
}

static uint32_t get_cell(const uint16_t *c, uint32_t i)
{
	return (c[i >> 4] >> (15 - (i & 15))) & 1;
}

static void put_cell(uint16_t *cells, uint32_t i, uint32_t bit)
{
	uint16_t m = (uint16_t)(0x8000 >> (i & 15));

	if (bit)
		cells[i >> 4] |= m;
	else
		cells[i >> 4] &= (uint16_t)~m;
}

/* 16 cells from i on, the first one highest */
static uint32_t get_cells(const uint16_t *c, uint32_t i)
{
	uint32_t s = i & 15, v;

	c += i >> 4;
	v = c[0];
	return s ? ((v << s) | (c[1] >> (16 - s))) & 0xffff : v;
}

/* The n low bits of v (1 to 16), the highest first, from cell i on */
static void put_cells(uint16_t *cells, uint32_t i, uint32_t v, uint32_t n)
{
	uint32_t s = 32 - (i & 15) - n, m = (0xffffffffu >> (32 - n)) << s;

	cells += i >> 4;
	v = (v << s) & m;
	cells[0] = (uint16_t)((cells[0] & ~(m >> 16)) | (v >> 16));
	if (m & 0xffff)
		cells[1] = (uint16_t)((cells[1] & ~m) | v);
}

void x7ipf_weak_refill(uint16_t *cells, const struct x7ipf_area *weak,
		       uint32_t nweak, uint32_t *rng)
{
	uint32_t a, i;

	for (a = 0; a < nweak; a++)
		for (i = weak[a].start; i < weak[a].end; i++)
			put_cell(cells, i, xorshift(rng) & 1);
}

static uint32_t rb(const uint8_t **p, uint32_t count)
{
	uint32_t v = 0;

	while (count--)
		v = (v << 8) | *(*p)++;
	return v;
}

static void track_write_raw(struct ipf_dec *d, uint32_t p, const uint8_t *data,
			    uint32_t cells)
{
	uint32_t i;

	for (i = 0; i + 8 <= cells; i += 8)
		put_cells(d->cells, p + i, data[i >> 3], 8);
	if (i < cells)
		put_cells(d->cells, p + i, data[i >> 3] >> (8 - (cells - i)),
			  cells - i);
	if (cells)
		d->context = get_cell(d->cells, p + cells - 1);
}

static void track_write_mfm(struct ipf_dec *d, uint32_t p, const uint8_t *data,
			    uint32_t start_offset, uint32_t patlen,
			    uint32_t cells)
{
	uint32_t i, pos, bit;

	patlen *= 2;
	if (!patlen)
		return;
	for (i = 0, pos = start_offset % patlen; i < cells;
	     i++, pos = pos + 1 < patlen ? pos + 1 : 0) {
		/* a byte at once: its bits with a gap after each, and in the
		 * gaps a one where neither neighbour is one */
		while (!(pos & 15) && patlen - pos >= 16 && cells - i >= 16) {
			uint32_t v = data[pos >> 4];

			v = (v | (v << 4)) & 0x0f0f;
			v = (v | (v << 2)) & 0x3333;
			v = (v | (v << 1)) & 0x5555;
			bit = v & 1;
			v |= ~((v << 1) | (v >> 1) | (d->context << 15)) &
			     0xaaaa;
			d->context = bit;
			put_cells(d->cells, p + i, v, 16);
			i += 16;
			pos += 16;
			if (pos == patlen)
				pos = 0;
		}
		if (i == cells)
			return;
		bit = data[pos >> 4] >> (7 - ((pos >> 1) & 7)) & 1;
		if (pos & 1) {
			put_cell(d->cells, p + i, bit);
			d->context = bit;
		} else {
			put_cell(d->cells, p + i,
				 (d->context || bit) ? 0 : 1);
		}
	}
}

static int add_weak(struct ipf_dec *d, uint32_t start, uint32_t len)
{
	struct x7ipf_area *a;

	if (!len)
		return 1;
	if (d->nweak) {
		a = &d->weak[d->nweak - 1];
		if (a->end == start) {
			a->end += len;
			return 1;
		}
	}
	if (d->nweak >= X7IPF_MAX_AREAS)
		return 0;
	a = &d->weak[d->nweak++];
	a->start = start;
	a->end = start + len;
	a->time = 0;
	return 1;
}

static int track_write_weak(struct ipf_dec *d, uint32_t p, uint32_t cells)
{
	uint32_t i;

	if (!add_weak(d, p, cells))
		return 0;
	for (i = 0; i < cells; i++)
		put_cell(d->cells, p + i, xorshift(&d->rng) & 1);
	d->context = 0;
	return 1;
}

static int gen_block_data(struct ipf_dec *d, const uint8_t *data,
			  const uint8_t *dlimit, uint32_t start, uint32_t limit)
{
	uint32_t tp = start;

	for (;;) {
		uint8_t val;
		uint32_t cnt, param;
		uint64_t tleft, bitcount, bytecount;
		size_t avail;

		if (data >= dlimit) {
			return 0;
		}
		val = *data++;
		cnt = val >> 5;
		avail = (size_t)(dlimit - data);
		if (cnt > avail) {
			return 0;
		}
		param = rb(&data, cnt);
		if (tp > limit) {
			return 0;
		}
		tleft = limit - tp;
		bitcount = d->dmb ? (uint64_t)param : (uint64_t)param * 8;
		bytecount = (bitcount + 7) / 8;
		avail = (size_t)(dlimit - data);
		switch (val & 0x1f) {
		case 0:
			return tleft == 0;
		case 1:
			if (d->raw || bitcount > tleft ||
			    bytecount > avail)
				return 0;
			track_write_raw(d, tp, data, (uint32_t)bitcount);
			data += (uint32_t)bytecount;
			tp += (uint32_t)bitcount;
			break;
		case 2:
		case 3:
			if (d->raw || 2 * bitcount > tleft ||
			    bytecount > avail)
				return 0;
			if (bitcount > 0x7fffffff)
				return 0;
			track_write_mfm(d, tp, data, 0, (uint32_t)bitcount,
					(uint32_t)(2 * bitcount));
			data += (uint32_t)bytecount;
			tp += (uint32_t)(2 * bitcount);
			break;
		case 4:
			if (!d->raw)
				return 0;
			bitcount = (uint64_t)param * 8;
			bytecount = param;
			if (bitcount > tleft || bytecount > avail)
				return 0;
			track_write_raw(d, tp, data, (uint32_t)bitcount);
			data += param;
			tp += (uint32_t)bitcount;
			break;
		case 5:
			if (d->raw || 2 * bitcount > tleft)
				return 0;
			if (!track_write_weak(d, tp, (uint32_t)(2 * bitcount)))
				return 0;
			tp += (uint32_t)(2 * bitcount);
			break;
		default:
			return 0;
		}
	}
}

static int gap_desc_size(const uint8_t **dp, const uint8_t *dlimit,
			 uint32_t *res_size)
{
	const uint8_t *data = *dp;
	uint32_t res = 0;

	for (;;) {
		uint8_t val;
		uint32_t cnt, param;
		size_t avail;

		if (data >= dlimit)
			return 0;
		val = *data++;
		cnt = val >> 5;
		avail = (size_t)(dlimit - data);
		if (cnt > avail) {
			return 0;
		}
		param = rb(&data, cnt);
		switch (val & 0x1f) {
		case 0:
			*dp = data;
			*res_size = res;
			return 1;
		case 1:
			if (param > X7IPF_MAX_CELLS ||
			    res > 0x400000 - param * 2) {
				return 0;
			}
			res += param * 2;
			break;
		case 2: {
			uint64_t nbytes = ((uint64_t)param + 7) / 8;

			if (nbytes > (uint64_t)(size_t)(dlimit - data)) {
				return 0;
			}
			data += (size_t)nbytes;
			break;
		}
		default:
			return 0;
		}
	}
}

static int gen_gap_desc(struct ipf_dec *d, const uint8_t **dpp,
			const uint8_t *dlimit, uint32_t base, uint32_t size,
			int pre)
{
	const uint8_t *data1 = *dpp, *data = *dpp;
	uint8_t pattern[16];
	uint32_t res_size, pattern_size = 0, pos = 0, block_size = 0;

	if (!gap_desc_size(&data1, dlimit, &res_size)) {
		return 0;
	}
	if (res_size > size) {
		return 0;
	}
	memset(pattern, 0, sizeof(pattern));
	for (;;) {
		uint8_t val;
		uint32_t cnt, param;
		size_t avail;

		if (data >= dlimit) {
			return 0;
		}
		val = *data++;
		cnt = val >> 5;
		avail = (size_t)(dlimit - data);
		if (cnt > avail) {
			return 0;
		}
		param = rb(&data, cnt);
		switch (val & 0x1f) {
		case 0:
			*dpp = data;
			return size == pos;
		case 1:
			if (block_size) {
				return 0;
			}
			block_size = param * 2;
			pattern_size = 0;
			break;
		case 2: {
			uint32_t nbytes;

			pattern_size = param;
			if (pattern_size > sizeof(pattern) * 8) {
				return 0;
			}
			nbytes = (pattern_size + 7) / 8;
			if ((size_t)(dlimit - data) < nbytes) {
				return 0;
			}
			memcpy(pattern, data, nbytes);
			data += nbytes;
			if (pre) {
				if (data < dlimit && !(*data & 0x1f))
					block_size = size - pos;
				else if (!block_size)
					block_size = pattern_size;
				if (block_size > size - pos) {
					return 0;
				}
				if (block_size && !pattern_size) {
					return 0;
				}
				track_write_mfm(d, base + pos, pattern, 0,
						pattern_size, block_size);
				pos += block_size;
			} else {
				if (pos == 0 && block_size &&
				    res_size != size)
					block_size = size -
						(res_size - block_size);
				if (!block_size)
					block_size = size - res_size;
				if (block_size > size - pos) {
					return 0;
				}
				if (block_size && !pattern_size) {
					return 0;
				}
				track_write_mfm(d, base + pos, pattern,
						(uint32_t)-block_size,
						pattern_size, block_size);
				pos += block_size;
			}
			block_size = 0;
			break;
		}
		default:
			break;
		}
	}
}

static int gen_block_gap_0(struct ipf_dec *d, uint32_t base,
			   uint32_t gap_cells, uint8_t pattern,
			   uint32_t *spos, uint32_t ipos)
{
	uint32_t delta = 0, rest;

	*spos = (gap_cells >= 16 && ipos >= 16 &&
		 ipos <= gap_cells - 16) ? ipos : gap_cells >> 1;
	track_write_mfm(d, base, &pattern, 0, 8, *spos);
	if (gap_cells & 1) {
		if (*spos >= gap_cells)
			return 0;
		put_cell(d->cells, base + *spos, 0);
		delta++;
	}
	rest = gap_cells - *spos - delta;
	if (rest)
		track_write_mfm(d, base + *spos + delta, &pattern,
				(uint32_t)(*spos + delta - gap_cells), 8,
				rest);
	return 1;
}

static int gen_block_gap_1(struct ipf_dec *d, uint32_t base,
			   uint32_t gap_cells, uint32_t *spos, uint32_t ipos,
			   const uint8_t **data, const uint8_t *dlimit)
{
	*spos = (gap_cells >= 16 && ipos >= 16 &&
		 ipos < gap_cells - 16) ? ipos : 0;
	return gen_gap_desc(d, data, dlimit, base, gap_cells, 1);
}

static int gen_block_gap_2(struct ipf_dec *d, uint32_t base,
			   uint32_t gap_cells, uint32_t *spos, uint32_t ipos,
			   const uint8_t **data, const uint8_t *dlimit)
{
	*spos = (gap_cells >= 16 && ipos >= 16 &&
		 ipos < gap_cells - 16) ? ipos : gap_cells;
	return gen_gap_desc(d, data, dlimit, base, gap_cells, 0);
}

static int gen_block_gap_3(struct ipf_dec *d, uint32_t base,
			   uint32_t gap_cells, uint32_t *spos, uint32_t ipos,
			   const uint8_t **data, const uint8_t *dlimit)
{
	const uint8_t *data1 = *data;
	uint32_t presize, postsize, delta, usable, sposv;

	if (!gap_desc_size(&data1, dlimit, &presize) ||
	    !gap_desc_size(&data1, dlimit, &postsize))
		return 0;
	delta = gap_cells & 1;
	usable = gap_cells - delta;
	if (presize + postsize > usable) {
		uint32_t rem = presize + postsize - usable;
		uint32_t rem0 = rem >> 1, rem1 = rem - rem0;

		if (presize < rem0) {
			rem1 += rem0 - presize;
			rem0 = presize;
		}
		if (postsize < rem1) {
			rem0 += rem1 - postsize;
			rem1 = postsize;
		}
		presize -= rem0;
		postsize -= rem1;
	}
	if (presize + postsize > usable)
		return 0;
	if (gap_cells >= 16 && ipos >= 16 && ipos < gap_cells - 16) {
		sposv = ipos;
		if (sposv < presize)
			sposv = presize;
		if (sposv > usable - postsize)
			sposv = usable - postsize;
	} else {
		sposv = presize + (usable - presize - postsize) / 2;
	}
	*spos = sposv;
	if (!gen_gap_desc(d, data, dlimit, base, sposv, 1))
		return 0;
	if (delta)
		put_cell(d->cells, base + sposv, 0);
	return gen_gap_desc(d, data, dlimit, base + sposv + delta,
			    gap_cells - sposv - delta, 0);
}

static int gen_block(struct ipf_dec *d, uint32_t idx, uint32_t ipos_arg,
		     uint32_t *pos,
		     uint32_t *dpos, uint32_t *gpos, uint32_t *spos)
{
	const uint8_t *thead = d->data + 32 * idx;
	uint32_t data_cells = be32(thead);
	uint32_t gap_cells = be32(thead + 4);
	uint32_t encoder, flags, gap_type, desc_off, gap_off;
	const uint8_t *gap_data;
	uint64_t g64, p64;
	uint32_t ipos;

	if (gap_cells < 8)
		gap_cells = 0;
	encoder = be32(thead + 16);
	if (encoder != 1 && encoder != 2)
		return 0;
	d->raw = encoder == 2;
	flags = d->ipf->encoder_type == 1 ? 0 : be32(thead + 20);
	gap_type = flags & 3;
	d->dmb = (flags & 4) != 0;
	*dpos = *pos;
	g64 = (uint64_t)*dpos + data_cells;
	p64 = g64 + gap_cells;
	if (p64 > d->size_cells) {
		return 0;
	}
	*gpos = (uint32_t)g64;
	*pos = (uint32_t)p64;
	desc_off = be32(thead + 28);
	gap_off = be32(thead + 8);
	if (desc_off > d->data_size ||
	    (gap_type != 0 && gap_off > d->data_size)) {
		return 0;
	}
	if (!gen_block_data(d, d->data + desc_off, d->data_end, *dpos, *gpos)) {
		return 0;
	}
	gap_data = gap_type == 0 ? d->data_end : d->data + gap_off;
	ipos = ipos_arg > *gpos ? ipos_arg - *gpos : 0;
	switch (gap_type) {
	case 0:
		if (!gen_block_gap_0(d, *gpos, gap_cells, (uint8_t)be32(thead + 24),
				     spos, ipos)) {
			return 0;
		}
		break;
	case 1:
		if (!gen_block_gap_1(d, *gpos, gap_cells, spos, ipos,
				     &gap_data, d->data_end)) {
			return 0;
		}
		break;
	case 2:
		if (!gen_block_gap_2(d, *gpos, gap_cells, spos, ipos,
				     &gap_data, d->data_end)) {
			return 0;
		}
		break;
	case 3:
		if (!gen_block_gap_3(d, *gpos, gap_cells, spos, ipos,
				     &gap_data, d->data_end)) {
			return 0;
		}
		break;
	default:
		return 0;
	}
	*spos += *gpos;
	return 1;
}

static int tset_add(struct ipf_dec *d, uint32_t s, uint32_t e, uint32_t time)
{
	if (s >= e)
		return 1;
	if (e > d->size_cells || d->ntset >= X7IPF_MAX_BLOCKS + 8) {
		return 0;
	}
	d->tset[d->ntset].start = s;
	d->tset[d->ntset].end = e;
	d->tset[d->ntset].time = time;
	d->ntset++;
	return 1;
}

static int gen_timings(struct ipf_dec *d, const struct x7ipf_track *t,
		       const uint32_t *data_pos, const uint32_t *gap_pos)
{
	uint32_t i, bc = t->block_count;

	switch (t->type) {
	case 2:
		break;
	case 3:
		if (bc >= 5) {
			if (!tset_add(d, gap_pos[3], data_pos[4], 1890) ||
			    !tset_add(d, data_pos[4], gap_pos[4], 1890))
				return 0;
		}
		if (bc >= 6) {
			if (!tset_add(d, gap_pos[4], data_pos[5], 1990) ||
			    !tset_add(d, data_pos[5], gap_pos[5], 1990))
				return 0;
		}
		if (bc >= 7) {
			if (!tset_add(d, gap_pos[5], data_pos[6], 2090) ||
			    !tset_add(d, data_pos[6], gap_pos[6], 2090))
				return 0;
		}
		break;
	case 4:
		if (!tset_add(d, gap_pos[bc - 1], d->size_cells, 1890) ||
		    !tset_add(d, data_pos[0], gap_pos[0], 1890))
			return 0;
		if (bc >= 2) {
			if (!tset_add(d, gap_pos[0], data_pos[1], 1990) ||
			    !tset_add(d, data_pos[1], gap_pos[1], 1990))
				return 0;
		}
		if (bc >= 3) {
			if (!tset_add(d, gap_pos[1], data_pos[2], 2090) ||
			    !tset_add(d, data_pos[2], gap_pos[2], 2090))
				return 0;
		}
		break;
	case 5:
		if (bc >= 6 && !tset_add(d, data_pos[5], gap_pos[5], 2100))
			return 0;
		break;
	case 6:
		if (bc >= 2 && !tset_add(d, data_pos[1], gap_pos[1], 2200))
			return 0;
		if (bc >= 3 && !tset_add(d, data_pos[2], gap_pos[2], 1800))
			return 0;
		break;
	case 7:
		if (bc >= 2 && !tset_add(d, data_pos[1], gap_pos[1], 2100))
			return 0;
		break;
	case 8:
		if (bc >= 2 && !tset_add(d, data_pos[1], gap_pos[1], 2200))
			return 0;
		if (bc >= 3 && !tset_add(d, data_pos[2], gap_pos[2], 2100))
			return 0;
		if (bc >= 5 && !tset_add(d, data_pos[4], gap_pos[4], 1900))
			return 0;
		if (bc >= 6 && !tset_add(d, data_pos[5], gap_pos[5], 1800))
			return 0;
		if (bc >= 7 && !tset_add(d, data_pos[6], gap_pos[6], 1700))
			return 0;
		break;
	case 9: {
		uint32_t mask;

		if (t->data_size < 28)
			return 0;
		mask = be32(d->data + 24);
		for (i = 1; i < bc; i++)
			if (!tset_add(d, data_pos[i], gap_pos[i],
				      i <= 32 && mask & (1u << (i - 1)) ?
				      1900 : 2100))
				return 0;
		break;
	}
	default:
		return 0;
	}
	return 1;
}

static int rot_areas(const struct x7ipf_area *in, uint32_t n,
		     struct x7ipf_area *out, uint32_t *nout, uint32_t index_cells,
		     uint32_t size)
{
	uint32_t i, o = 0;

	for (i = 0; i < n; i++) {
		uint32_t len = in[i].end - in[i].start;
		uint32_t s = in[i].start + index_cells;
		uint32_t e;

		if (s >= size)
			s -= size;
		e = s + len;
		if (o >= X7IPF_MAX_AREAS)
			return 0;
		if (e <= size) {
			out[o] = in[i];
			out[o].start = s;
			out[o].end = e;
			o++;
		} else {
			out[o] = in[i];
			out[o].start = s;
			out[o].end = size;
			o++;
			if (o >= X7IPF_MAX_AREAS)
				return 0;
			out[o] = in[i];
			out[o].start = 0;
			out[o].end = e - size;
			o++;
		}
	}
	*nout = o;
	return 1;
}

static int finalize_timings(struct ipf_dec *d, struct x7ipf_area *out,
			    uint32_t *nout)
{
	uint32_t bounds[2 * (X7IPF_MAX_BLOCKS + 8) + 2];
	uint32_t nb = 0, i, j, o = 0;

	for (i = 0; i < d->ntset; i++) {
		bounds[nb++] = d->tset[i].start;
		bounds[nb++] = d->tset[i].end;
	}
	for (i = 0; i < nb; i++)
		for (j = i + 1; j < nb; j++)
			if (bounds[j] < bounds[i]) {
				uint32_t tmp = bounds[i];

				bounds[i] = bounds[j];
				bounds[j] = tmp;
			}
	/* unique */
	j = 0;
	for (i = 0; i < nb; i++)
		if (!j || bounds[i] != bounds[j - 1])
			bounds[j++] = bounds[i];
	nb = j;
	for (i = 0; i + 1 < nb; i++) {
		uint32_t s = bounds[i], e = bounds[i + 1], time = 2000;

		for (j = 0; j < d->ntset; j++)
			if (d->tset[j].start <= s && s < d->tset[j].end)
				time = d->tset[j].time;
		if (time == 2000)
			continue;
		if (o && out[o - 1].end == s && out[o - 1].time == time) {
			out[o - 1].end = e;
			continue;
		}
		if (o >= X7IPF_MAX_AREAS)
			return 0;
		out[o].start = s;
		out[o].end = e;
		out[o].time = time;
		o++;
	}
	*nout = o;
	return 1;
}

/* The cell at offset becomes the first one */
static int rotate_cells(uint16_t *cells, uint32_t offset, uint32_t size)
{
	size_t bytes = ((size + 15) / 16) * 2;
	uint16_t *old = malloc(bytes);
	uint32_t i = 0, from = offset;

	if (!old)
		return 0;
	memcpy(old, cells, bytes);
	while (i < size) {
		if (size - i >= 16 && size - from >= 16) {
			put_cells(cells, i, get_cells(old, from), 16);
			i += 16;
			from += 16;
		} else {
			put_cell(cells, i++, get_cell(old, from++));
		}
		if (from == size)
			from = 0;
	}
	free(old);
	return 1;
}
static int generate_track(struct ipf_dec *d, uint32_t idx,
			  struct x7ipf_track_out *out)
{
	const struct x7ipf_track *t = &d->ipf->track[idx];
	uint32_t data_pos[X7IPF_MAX_BLOCKS + 1];
	uint32_t gap_pos[X7IPF_MAX_BLOCKS];
	uint32_t splice_pos[X7IPF_MAX_BLOCKS];
	struct x7ipf_area spd[X7IPF_MAX_AREAS];
	uint32_t nspd = 0, i, pos = 0, real = 0;
	uint64_t re64 = 0;

	if (!t->size_cells) {
		out->tracklen = 0;
		return 1;
	}
	d->t = t;
	d->size_cells = t->size_cells;
	d->cells = out->cells;
	d->context = 0;
	d->nweak = 0;
	d->ntset = 0;
	out->nweak = 0;
	out->nspeed = 0;
	if (t->type == 1) {
		/* noise: an unformatted track */
		uint64_t sz = t->size_cells;

		if (sz > X7IPF_MAX_CELLS)
			return 0;
		memset(out->cells, 0, ((sz + 15) / 16) * 2);
		d->size_cells = (uint32_t)sz;
		if (!track_write_weak(d, 0, (uint32_t)sz))
			return 0;
		out->tracklen = (uint32_t)sz;
		out->weak[0].start = 0;
		out->weak[0].end = (uint32_t)sz;
		out->weak[0].time = 0;
		out->nweak = 1;
		return 1;
	}
	if (t->block_count == 0 || t->block_count > X7IPF_MAX_BLOCKS)
		return 0;
	if ((uint64_t)t->block_count * 32 > t->data_size)
		return 0;
	for (i = 0; i < t->block_count; i++) {
		const uint8_t *th = d->data + 32 * i;
		uint32_t gc = be32(th + 4);

		if (gc < 8)
			gc = 0;
		re64 += be32(th) + gc;
		if (re64 > X7IPF_MAX_CELLS)
			return 0;
	}
	real = (uint32_t)re64;
	if (!real || t->index_cells >= real)
		return 0;
	d->size_cells = real;
	out->tracklen = real;
	memset(out->cells, 0, ((real + 15) / 16) * 2);
	for (i = 0; i < t->block_count; i++) {
		uint32_t ipos = i == t->block_count - 1 ?
			real - t->index_cells : 0xffffffffu;

		if (!gen_block(d, i, ipos, &pos, &data_pos[i],
			       &gap_pos[i], &splice_pos[i])) {
			return 0;
		}
	}
	if (pos != real) {
		return 0;
	}
	data_pos[t->block_count] = pos;
	/* mark the splice: flip the three cells at the last gap's splice */
	{
		uint32_t p = splice_pos[t->block_count - 1] % real;

		for (i = 0; i < 3; i++) {
			put_cell(out->cells, p,
				 !get_cell(out->cells, p));
			p++;
			if (p == real)
				p = 0;
		}
	}
	if (!gen_timings(d, t, data_pos, gap_pos)) {
		return 0;
	}
	if (!finalize_timings(d, spd, &nspd)) {
		return 0;
	}
	if (!rot_areas(d->weak, d->nweak, out->weak, &out->nweak,
		       t->index_cells, real)) {
		return 0;
	}
	if (!rot_areas(spd, nspd, out->speed, &out->nspeed,
		       t->index_cells, real)) {
		return 0;
	}
	if (t->index_cells &&
	    !rotate_cells(out->cells, real - t->index_cells, real))
		return 0;
	out->tracklen = real;
	return 1;
}

int x7ipf_decode(struct x7ipf *x, uint32_t idx, struct x7ipf_track_out *out)
{
	struct ipf_dec *d;
	const struct x7ipf_track *t;
	int ok = 0;

	if (!x || !out || !out->cells || idx >= X7IPF_MAX_TRACKS)
		return 0;
	out->tracklen = 0;
	out->nweak = 0;
	out->nspeed = 0;
	t = &x->track[idx];
	if (!t->info_set || !t->data_set)
		return 0;
	if (t->data_size > X7IPF_MAX_DATA)
		return 0;
	d = malloc(sizeof(*d));
	if (!d)
		return 0;
	memset(d, 0, sizeof(*d));
	d->ipf = x;
	d->t = t;
	d->data_size = t->data_size;
	d->rng = 0x12345678u ^ (idx * 2654435761u);
	if (x->mem) {
		d->data = x->mem + t->data_off;
	} else {
		if (!xrd(x, t->data_off, x->data, t->data_size))
			goto out;
		d->data = x->data;
	}
	d->data_end = d->data + t->data_size;
	if (crc_buf(d->data, t->data_size) != t->data_crc)
		goto out;
	ok = generate_track(d, idx, out);
out:
	free(d);
	return ok;
}

/* ------------------------------------------------------------------ */
/* Atari ST: a track as its disk controller reads it                    */
/* ------------------------------------------------------------------ */

static uint32_t crc16_ccitt(uint32_t crc, uint8_t b)
{
	int i;

	crc ^= (uint32_t)b << 8;
	for (i = 0; i < 8; i++)
		crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xffff :
				       (crc << 1) & 0xffff;
	return crc;
}

/* 16 cells from pos on; the track has no end */
static uint32_t mfm_word(const struct x7fdc *f, uint32_t pos)
{
	uint32_t w = 0;
	int i;

	pos %= f->len;
	for (i = 0; i < 16; i++) {
		w = (w << 1) | get_cell(f->cells, pos);
		if (++pos == f->len)
			pos = 0;
	}
	return w;
}

static uint8_t mfm_byte(uint32_t w)
{
	uint8_t b = 0;
	int k;

	for (k = 0; k < 8; k++)
		b |= (uint8_t)(((w >> (2 * k)) & 1) << k);
	return b;
}

/* Three A1 with a missing clock bit at pos: the byte after them, else -1 */
static int mark_at(const struct x7fdc *f, uint32_t pos)
{
	if (mfm_word(f, pos) != 0x4489 || mfm_word(f, pos + 16) != 0x4489 ||
	    mfm_word(f, pos + 32) != 0x4489)
		return -1;
	return mfm_byte(mfm_word(f, pos + 48));
}

static void add_autostart(struct x7fdc *f);

struct x7fdc *x7fdc_open(const char *path)
{
	struct x7fdc *f = calloc(1, sizeof(*f));

	if (!f)
		return NULL;
	f->cylinder = f->head = -1;
	f->rng = 0x2545f491u;
	f->cells = malloc(X7IPF_MAX_CELLS / 8);
	f->ipf = x7ipf_open(path);
	if (!f->cells || !f->ipf) {
		x7fdc_close(f);
		return NULL;
	}
	add_autostart(f);
	f->pos = 0;
	return f;
}

void x7fdc_close(struct x7fdc *f)
{
	if (!f)
		return;
	x7ipf_close(f->ipf);
	free(f->cells);
	free(f);
}

/* Bring a track under the head and find its addresses */
static int fdc_seek(struct x7fdc *f, int cylinder, int head)
{
	struct x7ipf_track_out out;
	uint32_t i, w = 0;
	int t;

	if (f->cylinder == cylinder && f->head == head) {
		/* weak cells are read differently every time */
		x7ipf_weak_refill(f->cells, f->weak, f->nweak, &f->rng);
		return f->len != 0;
	}
	f->cylinder = cylinder;
	f->head = head;
	f->len = f->nids = f->nweak = 0;
	for (t = 0; t < X7IPF_MAX_TRACKS; t++) {
		const struct x7ipf_track *k = &f->ipf->track[t];

		if (k->info_set && k->data_set &&
		    k->cylinder == (uint32_t)cylinder &&
		    k->head == (uint32_t)head)
			break;
	}
	out.cells = f->cells;
	if (t == X7IPF_MAX_TRACKS || !x7ipf_decode(f->ipf, t, &out) ||
	    out.tracklen < 256)
		return 0;
	f->len = out.tracklen;
	f->pos %= f->len;
	f->nweak = out.nweak;
	memcpy(f->weak, out.weak, out.nweak * sizeof(out.weak[0]));
	for (i = 0; i < f->len + 15 && f->nids < X7FDC_MAX_IDS; i++) {
		struct x7fdc_id *id = &f->id[f->nids];
		uint32_t s, k, crc = 0xffff;
		int m;

		w = ((w << 1) | get_cell(f->cells, i < f->len ? i :
					 i - f->len)) & 0xffff;
		if (i < 15 || w != 0x4489)
			continue;
		s = i - 15;
		m = mark_at(f, s);
		if (m < 0xfc)
			continue;
		id->start = s;
		for (k = 0; k < 3; k++)
			crc = crc16_ccitt(crc, 0xa1);
		crc = crc16_ccitt(crc, (uint8_t)m);
		for (k = 0; k < 6; k++) {
			id->b[k] = mfm_byte(mfm_word(f, s + 64 + 16 * k));
			crc = crc16_ccitt(crc, id->b[k]);
		}
		id->ok = crc == 0;
		f->nids++;
	}
	return 1;
}

/* The first address that starts at or after where the disk is now */
static uint32_t next_id(const struct x7fdc *f)
{
	uint32_t k;

	for (k = 0; k < f->nids; k++)
		if (f->id[k].start >= f->pos)
			return k;
	return 0;
}

int x7fdc_read_sector(struct x7fdc *f, int cylinder, int head, int track,
		      int sector, uint8_t *buf, uint32_t *len)
{
	int status = X7FDC_NOT_FOUND;
	uint32_t n, first;

	for (n = 0; n < f->npatch; n++) {
		const struct x7fdc_patch *q = &f->patch[n];

		if (q->cylinder == cylinder && q->head == head &&
		    q->sector == sector && track == cylinder) {
			memcpy(buf, q->data, 512);
			*len = 512;
			return 0;
		}
	}
	*len = 0;
	if (!fdc_seek(f, cylinder, head))
		return status;
	first = next_id(f);
	for (n = 0; n < f->nids; n++) {
		const struct x7fdc_id *id = &f->id[(first + n) % f->nids];
		uint32_t p = id->start + 64 + 6 * 16, crc = 0xffff, k, size;
		int mark = -1;

		if (id->b[0] != track || id->b[2] != sector)
			continue;
		if (!id->ok) {
			status |= X7FDC_BAD_CRC;
			continue;
		}
		/* the data follow 28 to 43 bytes after the address */
		for (k = 28 * 16 - 15; k <= 43 * 16 && mark < 0; k++)
			if (mfm_word(f, p + k) == 0x4489)
				mark = mark_at(f, p + k);
		if (mark < 0xf8 || mark > 0xfb)
			continue;
		p += k - 1 + 64;
		size = 128u << (id->b[3] & 3);
		for (k = 0; k < 3; k++)
			crc = crc16_ccitt(crc, 0xa1);
		crc = crc16_ccitt(crc, (uint8_t)mark);
		for (k = 0; k < size; k++) {
			buf[k] = mfm_byte(mfm_word(f, p + 16 * k));
			crc = crc16_ccitt(crc, buf[k]);
		}
		for (; k < size + 2; k++)
			crc = crc16_ccitt(crc, mfm_byte(mfm_word(f,
							p + 16 * k)));
		f->pos = (p + 16 * k) % f->len;
		*len = size;
		return (crc ? X7FDC_BAD_CRC : 0) |
		       (mark < 0xfa ? X7FDC_DELETED : 0);
	}
	return status;
}

int x7fdc_read_address(struct x7fdc *f, int cylinder, int head, uint8_t id[6])
{
	const struct x7fdc_id *k;

	if (!fdc_seek(f, cylinder, head) || !f->nids)
		return X7FDC_NOT_FOUND;
	k = &f->id[next_id(f)];
	memcpy(id, k->b, 6);
	f->pos = (k->start + 64 + 6 * 16) % f->len;
	return k->ok ? 0 : X7FDC_BAD_CRC;
}

uint32_t x7fdc_read_track(struct x7fdc *f, int cylinder, int head,
			  uint8_t *buf, uint32_t cap)
{
	uint32_t i, w = 0, bits = 0, n = 0;

	if (!fdc_seek(f, cylinder, head)) {
		/* nothing was ever written here: noise */
		for (n = 0; n < cap && n < 6250; n++)
			buf[n] = (uint8_t)(xorshift(&f->rng) >> 8);
		return n;
	}
	for (i = 0; i < f->len && n < cap; i++) {
		w = ((w << 1) | get_cell(f->cells, i)) & 0xffff;
		if (w == 0x4489 || ++bits == 16) {
			buf[n++] = mfm_byte(w);
			bits = 0;
		}
	}
	return n;
}

/* ------------------------------------------------------------------ */
/* Atari ST: a disk with nothing but a program on it                    */
/* ------------------------------------------------------------------ */

/* Sector n of the file system (512 bytes); 1 when it is all right */
static int fs_read(struct x7fdc *f, uint32_t n, uint8_t *b)
{
	uint8_t full[X7FDC_MAX_SECTOR];
	uint32_t len;
	int t = (int)n / (f->spt * f->sides), h = (int)n / f->spt % f->sides;

	if (x7fdc_read_sector(f, t, h, t, (int)n % f->spt + 1, full, &len) ||
	    len != 512)
		return 0;
	memcpy(b, full, 512);
	return 1;
}

/* That sector's copy in memory, which is read from now on; fresh: empty */
static uint8_t *fs_patch(struct x7fdc *f, uint32_t n, int fresh)
{
	struct x7fdc_patch *q = &f->patch[f->npatch];
	int t = (int)n / (f->spt * f->sides), h = (int)n / f->spt % f->sides;
	uint32_t k;

	for (k = 0; k < f->npatch; k++)
		if (f->patch[k].cylinder == t && f->patch[k].head == h &&
		    f->patch[k].sector == (int)n % f->spt + 1)
			return f->patch[k].data;
	if (k == sizeof(f->patch) / sizeof(f->patch[0]) ||
	    (!fresh && !fs_read(f, n, q->data)))
		return NULL;
	q->cylinder = t;
	q->head = h;
	q->sector = (int)n % f->spt + 1;
	f->npatch++;
	return q->data;
}

/* "NAME    PRG" as NAME.PRG; 0 for a name that cannot stand in the file */
static int fs_name(const uint8_t *d, char *out)
{
	int k;

	for (k = 0; k < 11; k++) {
		if (k == 8)
			*out++ = '.';
		if (d[k] == ' ')
			continue;
		if (d[k] < '!' || d[k] > '~' || d[k] == '@')
			return 0;
		*out++ = (char)d[k];
	}
	*out = 0;
	return 1;
}

/* Many Atari games start from the desktop: find the mouse, open the disk, open
 * the program. When a disk has no boot program and just one .PRG (or no .PRG
 * and just one .TOS), it gets the settings file that EmuTOS, the built-in
 * system, looks for: EMUDESK.INF with a "#Z" line, which starts the program.
 * The file is in no image: the sectors it needs (two of each FAT, one of the
 * folder, one of its own) are read from memory. */
static void add_autostart(struct x7fdc *f)
{
	uint8_t b[X7FDC_MAX_SECTOR], fat[9 * 512 + 1], *p;
	char prg[13] = "", tos[13] = "";
	uint32_t len, spc, nfat, nroot, total, spf, root, data, k, i;
	uint32_t c, at = 0, slot = 0, inf = 0, sum = 0;
	int nprg = 0, ntos = 0, used = 0, medium = 0;

	if (x7fdc_read_sector(f, 0, 0, 0, 1, b, &len) || len != 512)
		return;
	for (k = 0; k < 512; k += 2)
		sum += (uint32_t)b[k] << 8 | b[k + 1];
	if ((sum & 0xffff) == 0x1234) {
		f->start = X7ST_STARTS;
		return;
	}
	spc = b[13];
	nfat = b[16];
	nroot = le16(b + 17);
	total = le16(b + 19);
	spf = le16(b + 22);
	f->spt = le16(b + 24);
	f->sides = le16(b + 26);
	root = 1 + nfat * spf;
	data = root + nroot / 16;
	if (le16(b + 11) != 512 || le16(b + 14) != 1 || spc < 1 || spc > 2 ||
	    nfat < 1 || nfat > 2 || spf < 1 || spf > 9 || nroot < 16 ||
	    nroot > 256 || nroot % 16 || f->spt < 8 || f->spt > 11 ||
	    f->sides < 1 || f->sides > 2 || total <= data || total > 1980)
		return;

	for (k = 0; k < nroot; k++) {
		const uint8_t *d = b + k % 16 * 32;

		if (k % 16 == 0 && !fs_read(f, root + k / 16, b))
			return;
		if (!d[0])
			break;
		if (d[0] == 0xe5) {
			if (!used++)
				slot = k;
			continue;
		}
		if (d[11] & 0x10 && !memcmp(d, "AUTO       ", 11))
			f->start = X7ST_STARTS;
		if (d[11] & 0x18)	/* a folder, the disk's name */
			continue;
		if (!memcmp(d, "EMUDESK INF", 11))
			return;
		if (!memcmp(d, "DESKTOP INF", 11))
			inf = le16(d + 26);
		if (!memcmp(d, "STORY   DAT", 11))
			medium = 1;	/* Infocom: 80 letters in a line */
		if (!f->start && (!memcmp(d + 8, "PRG", 3) ||
				  !memcmp(d + 8, "TOS", 3)))
			f->start = X7ST_PROGRAMS;
		if (!memcmp(d + 8, "PRG", 3) && !nprg++ && !fs_name(d, prg))
			return;
		if (!memcmp(d + 8, "TOS", 3) && !ntos++ && !fs_name(d, tos))
			return;
	}
	if (!used)
		slot = k;
	if (slot == nroot || (nprg ? nprg != 1 : ntos != 1))
		return;
	/* the disk's settings file for Atari's own system knows the
	 * resolution: 2 = medium */
	if (inf >= 2 && data + (inf - 2) * spc < total &&
	    fs_read(f, data + (inf - 2) * spc, b))
		for (k = 0; k + 8 <= 512; k++)
			if (!memcmp(b + k, "#E ", 3)) {
				medium = b[k + 7] == '2';
				break;
			}

	/* a free piece of the disk for it, marked as used in each FAT */
	for (k = 0; k < spf; k++)
		if (!fs_read(f, 1 + k, fat + 512 * k))
			return;
	fat[512 * spf] = 0;
	for (c = 2; c < (total - data) / spc + 2; c++) {
		at = c + c / 2;
		if (at + 1 >= 512 * spf)
			return;
		if (!((c & 1 ? le16(fat + at) >> 4 : le16(fat + at)) & 0xfff))
			break;
	}
	if (c == (total - data) / spc + 2)
		return;
	for (k = 0; k < 2 * nfat; k++) {
		i = at + k % 2;
		p = fs_patch(f, 1 + k / 2 * spf + i / 512, 0);
		if (!p)
			goto none;
		p[i % 512] |= k % 2 ? (c & 1 ? 0xff : 0x0f) :
				      (c & 1 ? 0xf0 : 0xff);
	}
	p = fs_patch(f, data + (c - 2) * spc, 1);
	if (!p)
		goto none;
	len = (uint32_t)snprintf((char *)p, 512,
		"#R 02\r\n#Z %02d A:\\%s@\r\n#E 1A E0 %s 60\r\n"
		"#Q 41 40 43 40 43 40\r\n"
		"#W 00 00 02 06 26 0C 00 @\r\n#W 00 00 02 08 26 0C 00 @\r\n"
		"#W 00 00 02 0A 26 0C 00 @\r\n#W 00 00 02 0D 26 0C 00 @\r\n"
		"#M 00 00 01 FF A DISK A@ @\r\n#M 01 00 01 FF B DISK B@ @\r\n"
		"#F FF 07 @ *.*@\r\n#N FF 07 @ *.*@\r\n#D FF 02 @ *.*@\r\n"
		"#G 06 FF *.APP@ @\r\n#G 06 FF *.PRG@ @\r\n"
		"#P 06 FF *.TTP@ @\r\n#F 06 FF *.TOS@ @\r\n",
		nprg, nprg ? prg : tos, medium ? "FF 01" : "00 00");
	p = fs_patch(f, root + slot / 16, 0);
	if (!p)
		goto none;
	p += slot % 16 * 32;
	memset(p, 0, used ? 32 : 512 - slot % 16 * 32);
	memcpy(p, "EMUDESK INF", 11);
	p[26] = (uint8_t)c;
	p[27] = (uint8_t)(c >> 8);
	p[28] = (uint8_t)len;
	p[29] = (uint8_t)(len >> 8);
	if (f->start != X7ST_STARTS)
		f->start = X7ST_EMUTOS;
	return;
none:
	f->npatch = 0;
}

/* ------------------------------------------------------------------ */
/* zip                                                                 */
/* ------------------------------------------------------------------ */

struct zf {
	FILE *f;
	size_t size;
};

static int zread(struct zf *z, uint32_t off, void *buf, size_t n)
{
	if (off > z->size || n > z->size - off)
		return 0;
	if (fseek(z->f, (long)off, SEEK_SET))
		return 0;
	return fread(buf, 1, n, z->f) == n;
}

static int ext_match(const char *name, const char *exts)
{
	const char *dot = strrchr(name, '.'), *slash = strrchr(name, '/');
	const char *e = exts;

	if (!dot || (slash && slash > dot))
		return 0;
	while (*e) {
		const char *bar = strchr(e, '|');
		size_t len = bar ? (size_t)(bar - e) : strlen(e);

		if (len && strlen(dot) == len && !strncasecmp(dot, e, len))
			return 1;
		if (!bar)
			break;
		e = bar + 1;
	}
	return 0;
}

static int natural_cmp(const char *a, const char *b)
{
	for (;;) {
		if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
			const char *as, *bs;
			size_t al, bl;

			while (*a == '0')
				a++;
			while (*b == '0')
				b++;
			as = a;
			bs = b;
			while (isdigit((unsigned char)*a))
				a++;
			while (isdigit((unsigned char)*b))
				b++;
			al = (size_t)(a - as);
			bl = (size_t)(b - bs);
			if (al != bl)
				return al < bl ? -1 : 1;
			if (al && memcmp(as, bs, al))
				return memcmp(as, bs, al) < 0 ? -1 : 1;
			continue;
		}
		{
			int ca = tolower((unsigned char)*a);
			int cb = tolower((unsigned char)*b);

			if (ca != cb)
				return ca < cb ? -1 : 1;
			if (!ca)
				return 0;
			a++;
			b++;
		}
	}
}

static int zip_cmp(const void *pa, const void *pb)
{
	const struct x7zip_disk *a = pa, *b = pb;
	int c = natural_cmp(a->name, b->name);

	return c ? c : strcmp(a->name, b->name);
}

int x7zip_list(const char *path, const char *exts, struct x7zip_disk *out,
	       int max)
{
	struct zf z;
	uint8_t *tail = NULL;
	size_t tail_len, i;
	uint32_t eocd = 0, total, cd_off, cd_size, p, cd_end;
	struct x7zip_disk *found = NULL;
	int nfound = 0, ret = -1;
	const int found_max = 256;

	z.f = fopen(path, "rb");
	if (!z.f)
		return -1;
	if (fseek(z.f, 0, SEEK_END) || (long)(z.size = (size_t)ftell(z.f)) < 22 ||
	    z.size > 0x40000000u) {
		fclose(z.f);
		return -1;
	}
	tail_len = z.size < 65557 ? z.size : 65557;
	tail = malloc(tail_len);
	if (!tail) {
		fclose(z.f);
		return -1;
	}
	if (!zread(&z, (uint32_t)(z.size - tail_len), tail, tail_len))
		goto out;
	for (i = tail_len - 21; i-- > 0;) {
		if (le32(tail + i) == 0x06054b50u) {
			uint16_t clen = le16(tail + i + 20);

			if ((size_t)i + 22 + clen == tail_len) {
				eocd = (uint32_t)(z.size - tail_len + i);
				break;
			}
		}
	}
	if (!eocd) {
		/* the first byte can hold the signature too */
		if (tail_len >= 22 && le32(tail) == 0x06054b50u &&
		    le16(tail + 20) == tail_len - 22)
			eocd = (uint32_t)(z.size - tail_len);
		else
			goto out;
	}
	{
		const uint8_t *e = tail + (eocd - (uint32_t)(z.size - tail_len));
		uint16_t disk = le16(e + 4), cddisk = le16(e + 6);

		if (disk || cddisk)
			goto out;	/* multi-volume */
		total = le16(e + 10);
		cd_size = le32(e + 12);
		cd_off = le32(e + 16);
	}
	if (cd_off > eocd || cd_size > eocd - cd_off || total == 0xffff ||
	    cd_off == 0xffffffffu || cd_size == 0xffffffffu)
		goto out;
	found = malloc(sizeof(*found) * found_max);
	if (!found)
		goto out;
	cd_end = cd_off + cd_size;
	p = cd_off;
	for (i = 0; i < total; i++) {
		uint8_t h[46];
		char name[X7ZIP_MAX_NAME];
		uint16_t flags, method, nlen, elen, clen;
		uint32_t crc, csize, usize, loff;

		if (p > cd_end || cd_end - p < 46 || !zread(&z, p, h, 46))
			goto out;
		if (le32(h) != 0x02014b50u)
			goto out;
		flags = le16(h + 8);
		method = le16(h + 10);
		crc = le32(h + 16);
		csize = le32(h + 20);
		usize = le32(h + 24);
		nlen = le16(h + 28);
		elen = le16(h + 30);
		clen = le16(h + 32);
		loff = le32(h + 42);
		if ((uint32_t)nlen > cd_end - p - 46)
			goto out;
		if ((uint32_t)46 + nlen + elen + clen > cd_end - p)
			goto out;
		if (nlen == 0 || nlen >= X7ZIP_MAX_NAME)
			goto next_entry;
		if (!zread(&z, p + 46, name, nlen))
			goto out;
		name[nlen] = 0;
		if (memchr(name, 0, nlen) || name[nlen - 1] == '/' ||
		    !ext_match(name, exts))
			goto next_entry;
		if (nfound >= found_max)
			goto next_entry;
		if (flags & 1)		/* encrypted */
			goto out;
		if (method != 0 && method != 8)
			goto out;
		if (usize > X7ZIP_MAX_DISK_SIZE ||
		    csize > X7ZIP_MAX_DISK_SIZE + 65536u)
			goto out;
		if (method == 0 && csize != usize)
			goto out;
		if (loff > cd_off || cd_off - loff < 30)
			goto out;
		memset(&found[nfound], 0, sizeof(found[nfound]));
		memcpy(found[nfound].name, name, nlen + 1);
		found[nfound].size = usize;
		found[nfound].csize = csize;
		found[nfound].crc = crc;
		found[nfound].local_off = loff;
		found[nfound].method = method;
		nfound++;
next_entry:
		p += 46 + nlen + elen + clen;
	}
	if (p != cd_end)
		goto out;
	qsort(found, nfound, sizeof(*found), zip_cmp);
	if (nfound > max)
		nfound = max;
	memcpy(out, found, sizeof(*out) * nfound);
	ret = nfound;
out:
	free(found);
	free(tail);
	fclose(z.f);
	return ret;
}

int x7zip_extract(const char *path, const struct x7zip_disk *disk,
		  unsigned char *dst, size_t cap)
{
	struct zf z;
	uint8_t h[30];
	uint32_t data_off;
	uint8_t *in = NULL;
	int ret = 0;

	if (disk->size > X7ZIP_MAX_DISK_SIZE || disk->size > cap)
		return 0;
	z.f = fopen(path, "rb");
	if (!z.f)
		return 0;
	if (fseek(z.f, 0, SEEK_END)) {
		fclose(z.f);
		return 0;
	}
	z.size = (size_t)ftell(z.f);
	if (!zread(&z, disk->local_off, h, 30) || le32(h) != 0x04034b50u) {
		fclose(z.f);
		return 0;
	}
	data_off = disk->local_off + 30 + le16(h + 26) + le16(h + 28);
	if (data_off < disk->local_off || data_off > z.size ||
	    disk->csize > z.size - data_off) {
		fclose(z.f);
		return 0;
	}
	if (disk->method == 0) {
		if (disk->csize != disk->size ||
		    !zread(&z, data_off, dst, disk->size)) {
			fclose(z.f);
			return 0;
		}
	} else if (disk->method == 8) {
		z_stream zs;
		uint8_t dummy;
		int r;

		if (disk->csize > X7ZIP_MAX_DISK_SIZE + 65536u)
			goto out;
		in = malloc(disk->csize ? disk->csize : 1);
		if (!in)
			goto out;
		if (!zread(&z, data_off, in, disk->csize))
			goto out;
		memset(&zs, 0, sizeof(zs));
		if (inflateInit2(&zs, -15) != Z_OK)
			goto out;
		zs.next_in = in;
		zs.avail_in = disk->csize;
		zs.next_out = disk->size ? dst : &dummy;
		zs.avail_out = disk->size ? disk->size : 1;
		r = inflate(&zs, Z_FINISH);
		inflateEnd(&zs);
		if (r != Z_STREAM_END || zs.total_out != disk->size)
			goto out;
	} else {
		goto out;
	}
	if (crc_buf(dst, disk->size) != disk->crc)
		goto out;
	ret = 1;
out:
	free(in);
	fclose(z.f);
	return ret;
}

/* ------------------------------------------------------------------ */
/* The disks of a zip as files                                          */
/* ------------------------------------------------------------------ */

static const char *base_name(const char *name)
{
	const char *s = strrchr(name, '/');

	return s ? s + 1 : name;
}

/* How much of their names all disks have in common: up to the bracket of
 * "(Disk 1)", "(Disk 2)", or to the number of "game1", "game2" */
static size_t common_start(const struct x7zip_disk *d, int n)
{
	const char *a = base_name(d[0].name);
	size_t len = strlen(a), i;
	int k;

	for (k = 1; k < n; k++) {
		const char *b = base_name(d[k].name);

		for (i = 0; i < len && a[i] == b[i]; i++)
			;
		len = i;
	}
	for (i = len; i > 0 && a[i - 1] != ')'; i--)
		if (a[i - 1] == '(')
			return i;
	while (len > 0 && isdigit((unsigned char)a[len - 1]))
		len--;
	return len;
}

/* A disk's own part of its name, for the emulator's disk menu: "Disk 1";
 * "Game Disk" for the one that has none */
static void disk_tag(const char *name, size_t common, char *tag, size_t cap)
{
	const char *p = base_name(name) + common, *dot = strrchr(name, '.');
	size_t n = 0;

	for (; p < dot && n + 1 < cap; p++) {
		if (isalnum((unsigned char)*p) || (n && strchr("-.&'", *p)))
			tag[n++] = *p;
		else if (n && tag[n - 1] != ' ')
			tag[n++] = ' ';
	}
	while (n && tag[n - 1] == ' ')
		n--;
	tag[n] = 0;
	if (!n)
		snprintf(tag, cap, "Game Disk");
}

/* By its name: 0 for the disk a game starts from, 2 for one it does not */
static int start_rank(const char *tag)
{
	static const char *const start[] = {
		"boot", "start", "program", "game disk", "dual"
	};
	static const char *const other[] = {
		"data", "install", "level", "course", "construction"
	};
	char t[64];
	size_t i;

	for (i = 0; tag[i] && i + 1 < sizeof(t); i++)
		t[i] = (char)tolower((unsigned char)tag[i]);
	t[i] = 0;
	if (strstr(t, "save"))
		return 2;
	if (!strncmp(t, "disk 1", 6) && !isdigit((unsigned char)t[6]))
		return 0;
	for (i = 0; i < sizeof(start) / sizeof(start[0]); i++)
		if (strstr(t, start[i]))
			return 0;
	for (i = 0; i < sizeof(other) / sizeof(other[0]); i++)
		if (strstr(t, other[i]))
			return 2;
	return 1;
}

static uint32_t amiga_long(const uint16_t *cells, uint32_t len, uint32_t p,
			   uint32_t even)
{
	uint32_t i, v = 0;

	/* the odd bits come first, the even ones `even` cells later */
	for (i = 0; i < 32; i += 2) {
		v = (v << 1) | get_cell(cells, (p + i + 1) % len);
		v = (v << 1) | get_cell(cells, (p + even + i + 1) % len);
	}
	return v;
}

/* Does an Amiga start from this disk? It takes the first two sectors: "DOS"
 * and a right checksum. */
static int amiga_boots(const uint8_t *img, size_t size, int is_ipf)
{
	uint32_t block[256], sum = 0, i, k, have = 0;
	struct x7ipf_track_out out;
	struct x7ipf *x;

	if (!is_ipf) {
		if (size < 1024)
			return 0;
		for (i = 0; i < 256; i++)
			block[i] = be32(img + 4 * i);
		have = 3;
	} else {
		uint32_t w = 0, t;

		out.cells = malloc(X7IPF_MAX_CELLS / 8);
		x = x7ipf_open_mem(img, size);
		for (t = 0; x && t < X7IPF_MAX_TRACKS; t++)
			if (x->track[t].info_set && !x->track[t].cylinder &&
			    !x->track[t].head)
				break;
		if (x && out.cells && t < X7IPF_MAX_TRACKS &&
		    x7ipf_decode(x, t, &out))
			for (i = 0; out.tracklen && have != 3 &&
			     i < out.tracklen + 31; i++) {
				uint32_t len = out.tracklen, p = i + 1, info;

				w = (w << 1) | get_cell(out.cells, i % len);
				if (i < 31 || w != 0x44894489)
					continue;
				info = amiga_long(out.cells, len, p, 32);
				if (info >> 24 != 0xff ||
				    ((info >> 8) & 0xff) > 1)
					continue;
				k = (info >> 8) & 0xff;
				have |= 1u << k;
				/* past info, label and the two checksums */
				p += 64 + 256 + 64 + 64;
				for (t = 0; t < 128; t++)
					block[128 * k + t] = amiga_long(
						out.cells, len, p + 32 * t,
						4096);
			}
		x7ipf_close(x);
		free(out.cells);
	}
	if (have != 3 || block[0] >> 8 != 0x444f53)
		return 0;
	for (i = 0; i < 256; i++) {
		sum += block[i];
		if (sum < block[i])
			sum++;
	}
	return sum == 0xffffffffu;
}

/* The same question for an Atari ST: 0 for yes, 5 for programs to choose
 * from, 10 for no. Only an .ipf is looked at. */
static int st_rank(const char *path)
{
	struct x7fdc *f = x7fdc_open(path);
	int start = f ? f->start : X7ST_STARTS;

	x7fdc_close(f);
	return start >= X7ST_EMUTOS ? 0 : start == X7ST_PROGRAMS ? 5 : 10;
}

static void empty_dir(const char *dir)
{
	struct dirent *e;
	char p[512];
	DIR *d = opendir(dir);

	if (!d)
		return;
	while ((e = readdir(d)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") &&
		    snprintf(p, sizeof(p), "%s/%s", dir, e->d_name) <
		    (int)sizeof(p))
			unlink(p);
	closedir(d);
}

void x7zip_remove(const char *dir)
{
	empty_dir(dir);
	rmdir(dir);
}

static int write_file(const char *path, const uint8_t *buf, size_t n)
{
	FILE *f = fopen(path, "wb");
	int ok;

	if (!f)
		return 0;
	ok = fwrite(buf, 1, n, f) == n;
	if (fclose(f))
		ok = 0;
	if (!ok)
		unlink(path);
	return ok;
}

int x7zip_unpack(const char *path, const char *exts, const char *dir,
		 int amiga, char paths[][X7DISK_PATH_MAX], int max)
{
	struct x7zip_disk *d;
	struct stat st;
	uint8_t *buf;
	size_t common;
	int n, i, done = 0, first = 0, best = 99;

	if (max > X7ZIP_MAX_DISKS)
		max = X7ZIP_MAX_DISKS;
	d = malloc(sizeof(*d) * X7ZIP_MAX_DISKS);
	buf = malloc(X7ZIP_MAX_DISK_SIZE);
	n = d && buf ? x7zip_list(path, exts, d, max) : -1;
	if (n <= 0)
		goto out;
	if (!lstat(dir, &st) && !S_ISDIR(st.st_mode))
		unlink(dir);
	empty_dir(dir);
	if (mkdir(dir, 0700) && errno != EEXIST)
		goto out;
	common = common_start(d, n);
	for (i = 0; i < n; i++) {
		const char *ext = strrchr(d[i].name, '.');
		char tag[32], *p = paths[done];
		int rank, k;

		disk_tag(d[i].name, common, tag, sizeof(tag));
		snprintf(p, X7DISK_PATH_MAX, "%s/%s%s", dir, tag, ext);
		/* two of the same name: the second gets a number */
		for (k = i + 1; !access(p, F_OK) && k < 100; k++)
			snprintf(p, X7DISK_PATH_MAX, "%s/%d%s", dir, k, ext);
		if (!x7zip_extract(path, &d[i], buf, X7ZIP_MAX_DISK_SIZE)) {
			fprintf(stderr, "x7disks: %s is broken\n", d[i].name);
			continue;
		}
		if (!write_file(p, buf, d[i].size)) {
			fprintf(stderr, "x7disks: no room for %s\n",
				d[i].name);
			break;
		}
		if (!amiga)
			rank = best ? st_rank(p) : 0;
		else
			rank = start_rank(tag) + (amiga_boots(buf, d[i].size,
				!strcasecmp(ext, ".ipf")) ? 0 : 10);
		if (rank < best) {
			best = rank;
			first = done;
		}
		done++;
	}
	if (first && best < 10) {
		char p[X7DISK_PATH_MAX];

		memcpy(p, paths[first], sizeof(p));
		for (i = first; i; i--)
			memcpy(paths[i], paths[i - 1], sizeof(p));
		memcpy(paths[0], p, sizeof(p));
	}
	if (!done)
		x7zip_remove(dir);
out:
	free(d);
	free(buf);
	return done ? done : n > 0 ? -1 : n;
}
