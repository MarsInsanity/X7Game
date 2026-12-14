// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * binreader - the checked binary reader the two model loaders share (
 * scene.c's .x7s and setmodel.c's .x7m), and the whole-file read they both
 * begin with.
 *
 * tools/frontend/mkmodels.py packs both formats little-endian, with no
 * padding beyond the formats'. The scalars are assembled byte by byte, so
 * a read never depends on the host's byte order and never makes an
 * unaligned access (MIPS faults on those). A read that does not fit the
 * buffer sets err and leaves the cursor alone; the caller checks the error
 * at the end of a record, or of the file, and refuses it.
 */
#ifndef X7_BINREADER_H
#define X7_BINREADER_H

#include <stddef.h>
#include <stdint.h>

#include "scene.h"

struct bin_reader {
	const uint8_t *p;
	const uint8_t *end;
	int err;
};

void bin_init(struct bin_reader *r, const void *buf, size_t len);
int  bin_err(const struct bin_reader *r);

/* the next byte, or 0 (and err) at the end */
uint8_t  bin_u8(struct bin_reader *r);
uint16_t bin_u16(struct bin_reader *r);
uint32_t bin_u32(struct bin_reader *r);
int32_t  bin_i32(struct bin_reader *r);
float    bin_f32(struct bin_reader *r);
/* n bytes copied to dst, or nothing copied (and err) when they do not fit */
void bin_bytes(struct bin_reader *r, void *dst, size_t n);
void bin_skip(struct bin_reader *r, size_t n);
/* a NUL-padded fixed-size name; n counts the NUL */
void bin_name(struct bin_reader *r, char *dst, size_t n);

/* The whole of path in memory, or NULL: a missing file, an unreadable or
 * non-regular one, one larger than max bytes, or a short read. *len gets
 * its size. The caller frees the buffer. */
void *bin_whole_file(const char *path, size_t max, size_t *len);

/* The mesh record both formats end with (scene.c's struct x7_mesh),
 * decoded from r with the caller's own limits. The caller's mesh must
 * already be zeroed (memset or calloc). glass: this format's triangles
 * carry scene.h's glass bit, which is kept per triangle (glass0) and
 * counted (nshell); the settings models pack the same bit as a material
 * but never use glass0. The format's own record checks (counts, indices)
 * are made here; the caller keeps whatever surrounds the mesh. 0 ok,
 * -1 a bad record. */
int bin_mesh(struct bin_reader *r, struct x7_mesh *m, unsigned max_verts,
	     unsigned max_tris, int glass);

#endif
