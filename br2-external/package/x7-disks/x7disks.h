/*
 * x7disks.h - IPF disk images and zip archives for the X7 Game cores.
 *
 * The IPF decoder is a port of MAME's ipf_dsk.cpp:
 *
 *   copyright-holders:Olivier Galibert
 *   BSD-3-Clause
 *
 *   Copyright (c) Olivier Galibert
 *   All rights reserved.
 *
 *   Redistribution and use in source and binary forms, with or without
 *   modification, are permitted provided that the following conditions are
 *   met:
 *
 *   1. Redistributions of source code must retain the above copyright
 *      notice, this list of conditions and the following disclaimer.
 *   2. Redistributions in binary form must reproduce the above copyright
 *      notice, this list of conditions and the following disclaimer in the
 *      documentation and/or other materials provided with the distribution.
 *   3. Neither the name of the copyright holder nor the names of its
 *      contributors may be used to endorse or promote products derived from
 *      this software without specific prior written permission.
 *
 *   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *   "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 *   A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 *   HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 *   SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 *   LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 *   DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 *   THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 *   (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 *   OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#ifndef X7DISKS_H
#define X7DISKS_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define X7IPF_MAX_TRACKS	169
#define X7IPF_MAX_CELLS		0x80000		/* cells, as bigmfmbuf in uae */
#define X7IPF_MAX_DATA		(64 * 1024)	/* one track's DATA block */
#define X7IPF_MAX_BLOCKS	256
#define X7IPF_MAX_AREAS		32
#define X7IPF_MAX_FILE		(8 * 1024 * 1024)

struct x7ipf_track {
	uint32_t cylinder, head, type;
	uint32_t index_cells, size_cells, block_count;
	uint32_t data_size, data_off, data_crc;
	uint8_t info_set, data_set;
};

struct x7ipf_area {
	uint32_t start, end;	/* cells: [start, end) */
	uint32_t time;		/* cell time, 2000 = normal; weak areas: 0 */
};

struct x7ipf {
	const uint8_t *mem;
	size_t mem_size;
	FILE *file;
	size_t file_size;
	uint32_t encoder_type;
	uint32_t min_cylinder, max_cylinder, min_head, max_head;
	uint32_t ntracks;
	struct x7ipf_track track[X7IPF_MAX_TRACKS];
	uint8_t data[X7IPF_MAX_DATA];
};

struct x7ipf_track_out {
	uint16_t *cells;	/* X7IPF_MAX_CELLS cells: 16 per word, MSB first */
	uint32_t tracklen;	/* cells */
	uint32_t nweak;
	struct x7ipf_area weak[X7IPF_MAX_AREAS];
	uint32_t nspeed;
	struct x7ipf_area speed[X7IPF_MAX_AREAS];
};

struct x7ipf *x7ipf_open(const char *path);
struct x7ipf *x7ipf_open_mem(const void *data, size_t size);
void x7ipf_close(struct x7ipf *ipf);
/* Fill out->cells (from out->cells), out->tracklen and the area lists.
 * Returns 1 on success, 0 for a bad, cut or hostile track. */
int x7ipf_decode(struct x7ipf *ipf, uint32_t idx, struct x7ipf_track_out *out);
/* New random bits for the weak areas of a track already in out->cells. */
void x7ipf_weak_refill(uint16_t *cells, const struct x7ipf_area *weak,
		       uint32_t nweak, uint32_t *rng);

/* An Atari ST drive with an .ipf in it, for the emulator's disk controller
 * (WD1772): the sectors come from the track as it is on the disk, so odd
 * sector numbers, sizes and checksums (copy protection) are read as well.
 * The three reads return the controller's own status bits. */
#define X7FDC_MAX_IDS		128
#define X7FDC_MAX_SECTOR	1024
#define X7FDC_NOT_FOUND		0x10
#define X7FDC_BAD_CRC		0x08
#define X7FDC_DELETED		0x20

struct x7fdc_id {
	uint32_t start;			/* its first cell */
	uint8_t b[6];			/* track, side, sector, size, CRC */
	uint8_t ok;			/* the CRC is right */
};

/* a sector that is read from memory instead (x7fdc_open) */
struct x7fdc_patch {
	int cylinder, head, sector;
	uint8_t data[512];
};

/* What an Atari ST does with the disk that is in it when it is switched on */
enum {
	X7ST_NOTHING,		/* shows its desktop */
	X7ST_PROGRAMS,		/* the same, there are programs to choose from */
	X7ST_EMUTOS,		/* only EmuTOS starts it (x7fdc_open) */
	X7ST_STARTS		/* starts it: a boot program or an AUTO folder */
};

struct x7fdc {
	struct x7ipf *ipf;
	uint16_t *cells;
	int cylinder, head;		/* the track in cells, -1: none */
	uint32_t len;			/* its cells, 0: not formatted */
	uint32_t pos;			/* how far the disk has turned */
	uint32_t rng, nweak, nids;
	struct x7ipf_area weak[X7IPF_MAX_AREAS];
	struct x7fdc_id id[X7FDC_MAX_IDS];
	int spt, sides;			/* the file system's */
	int start;			/* X7ST_... */
	uint32_t npatch;
	struct x7fdc_patch patch[6];
};

/* A disk that would only bring up the Atari's desktop gets a settings file
 * for EmuTOS, in memory, that starts the one program on it. */
struct x7fdc *x7fdc_open(const char *path);
void x7fdc_close(struct x7fdc *f);
/* The sector with this track and sector number in its address; buf holds
 * X7FDC_MAX_SECTOR bytes, *len is what the sector has. */
int x7fdc_read_sector(struct x7fdc *f, int cylinder, int head, int track,
		      int sector, uint8_t *buf, uint32_t *len);
/* The next address that comes by. */
int x7fdc_read_address(struct x7fdc *f, int cylinder, int head,
		       uint8_t id[6]);
/* All bytes of a track from the index on; returns how many (up to cap). */
uint32_t x7fdc_read_track(struct x7fdc *f, int cylinder, int head,
			  uint8_t *buf, uint32_t cap);

/* zip: central directory reader, stored and deflated entries, with zlib */
#define X7ZIP_MAX_DISKS		20
#define X7ZIP_MAX_NAME		512
#define X7ZIP_MAX_DISK_SIZE	(4 * 1024 * 1024)
#define X7DISK_DIR		"/tmp/x7-disks"
#define X7DISK_PATH_MAX		96

struct x7zip_disk {
	char name[X7ZIP_MAX_NAME];	/* entry name, natural order */
	uint32_t size;			/* uncompressed bytes */
	uint32_t csize;			/* compressed bytes */
	uint32_t crc;
	uint32_t local_off;
	uint16_t method;		/* 0 stored, 8 deflated */
};

/* exts: "|.ipf|.adf|" style, lower case, with the dots. Returns the number
 * of disks found (up to max), or -1 for a bad archive. */
int x7zip_list(const char *path, const char *exts, struct x7zip_disk *out,
	       int max);
/* Decompress one entry; dst must hold cap bytes. 1 on success, 0 on error
 * (bad sizes, CRC or data). */
int x7zip_extract(const char *path, const struct x7zip_disk *disk,
		  unsigned char *dst, size_t cap);

/* Unpack the disks of a zip into dir, which is emptied first (a game that
 * was killed leaves its disks there). paths[] gets the files, named as the
 * disks are: "Disk 1.ipf", "Boot Disk.ipf". The disk that starts the game
 * comes first, whatever its name is: on an Amiga or, with amiga 0, on an
 * Atari ST. Returns how many disks there are; a broken one is left out, and
 * so are the last ones when there is no room. -1: a bad archive, or no disk
 * could be unpacked. */
int x7zip_unpack(const char *path, const char *exts, const char *dir,
		 int amiga, char paths[][X7DISK_PATH_MAX], int max);
void x7zip_remove(const char *dir);

#ifdef __cplusplus
}
#endif

#endif
