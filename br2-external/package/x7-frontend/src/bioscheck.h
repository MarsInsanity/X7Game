// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * bioscheck - the data and MD5 check behind Settings > System > BIOS
 * Checklist.
 *
 * The data file (assets/bios/bios.tsv, installed as
 * /usr/share/x7game/frontend/bios.tsv) is the only source of truth: a row
 * per known-good dump, with the path relative to X7DATA, required/optional,
 * a "one of" group, the region/revision and the source of the checksum.
 * Several rows with the same path are one file with several good dumps.
 *
 * Roles:
 *   required     the shipped core loads this under its defaults
 *   optional     a fallback exists; a missing file is never "Something missing"
 *   option-only  loaded only when the named core option is changed; it is
 *                Optional and never satisfies the system's "All good"
 *   provided     X7 Game copies this file itself; never counted as missing
 *
 * Groups are either a plain "one of" id (any one file is enough) or
 * "region:<name>", where only discs of that region need the group.
 *
 * Hashing is incremental (bios_step() with a few milliseconds of work per
 * call) and the result is cached by (path, size, mtime) for the session.
 * Only checksums travel with the image: no BIOS bytes are read into the
 * data file or written back to the card.
 */
#ifndef X7_BIOSCHECK_H
#define X7_BIOSCHECK_H

#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>

#include "biosmd5.h"

#define BIOS_MAX_SYS		48
#define BIOS_MAX_FILES		224
#define BIOS_MAX_DUMPS		280
#define BIOS_MAX_DUMPS_FILE	10
#define BIOS_PATH_MAX		168
#define BIOS_LABEL_MAX		96
#define BIOS_SOURCE_MAX		128
#define BIOS_NAME_MAX		72
#define BIOS_GROUP_MAX		32
#define BIOS_NOTE_MAX		160
#define BIOS_CACHE_MAX		160
#define BIOS_CHUNK		32768	/* bytes per slice of a hash */

/* a file's state, and the system's summary */
enum {
	BIOS_UNKNOWN = 0,	/* not looked at yet */
	BIOS_CHECKING,		/* present, being hashed */
	BIOS_OK,		/* md5 matched a good dump */
	BIOS_WRONG,		/* the file is there, its md5 is not known-good */
	BIOS_MISSING,		/* no file of that name on the card */
	BIOS_FOUND_UNCHECKED	/* found, no checksum published (or too big) */
};
enum {
	BIOS_SUM_CHECKING = 0,
	BIOS_SUM_GOOD,
	BIOS_SUM_MISSING,
	BIOS_SUM_WRONG
};

/* the role, read from the data file */
enum {
	BIOS_ROLE_REQUIRED = 0,
	BIOS_ROLE_OPTIONAL,
	BIOS_ROLE_OPTION_ONLY,
	BIOS_ROLE_PROVIDED
};

struct bios_dump {
	char md5[33];
	char label[BIOS_LABEL_MAX];
	char source[BIOS_SOURCE_MAX];
};

struct bios_file {
	char path[BIOS_PATH_MAX];	/* relative to X7DATA */
	char sys[BIOS_GROUP_MAX];	/* first system id (for the detail page) */
	char group[BIOS_GROUP_MAX];	/* "one of" group, "" = stand-alone */
	char role[16];			/* the data file's word */
	char note[BIOS_NOTE_MAX];	/* UI string key, or "" */
	int roletype;			/* BIOS_ROLE_* */
	int sysidx;			/* index in b->sys */
	int ndumps;
	int dumps[BIOS_MAX_DUMPS_FILE];
	/* the live check */
	unsigned char state;
	char found[BIOS_PATH_MAX];	/* the name as found (case-insensitive) */
	int64_t size, mtime;
	char matched[BIOS_LABEL_MAX];	/* the dump's label when OK */
};

struct bios_system {
	char id[BIOS_GROUP_MAX];	/* roms folder(s), comma separated */
	char name[BIOS_NAME_MAX];	/* display name from the data file */
	int first, nfiles;
};

struct bios_cache {
	char path[BIOS_PATH_MAX];
	int64_t size, mtime;
	char md5[33];
};

struct bios {
	struct bios_system sys[BIOS_MAX_SYS];
	int nsys;
	struct bios_file files[BIOS_MAX_FILES];
	int nfiles;
	struct bios_dump dumps[BIOS_MAX_DUMPS];
	int ndumps;
	struct bios_cache cache[BIOS_CACHE_MAX];
	int ncache;
	/* one hash job at a time: a whole BIOS is never held in memory */
	int job;			/* file index, -1 when none */
	int fd;
	uint64_t done;
	struct md5_ctx ctx;
	unsigned char buf[BIOS_CHUNK];
	char root[256];
	unsigned dirty;			/* a state changed since the last read */
	int loaded;
};

void bios_init(struct bios *b);
/* parse the data file; path NULL means the installed one, with the
 * headless build's X7FE_ROOT prefix. 0 ok, -1 missing or damaged. */
int bios_load(struct bios *b, const char *path);
/* /share (or the headless root's /share) into dst */
void bios_root(char *dst, size_t n);

/* Look up <rel> under <root> without following a link and without
 * leaving the card (every component is a real directory on the root's
 * device). FAT/exFAT names match case-insensitively; on a match, actual[]
 * receives the name as found. 0 ok, -1 not there or refused. */
int bios_find(const char *root, const char *rel, char *actual,
	      struct stat *st);

/* Check every file: use the cache where (path, size, mtime) still holds,
 * otherwise queue the file for hashing. 0 ok. */
int bios_scan(struct bios *b);
/* Spend up to budget_ms hashing queued files; 1 while work is left. */
int bios_step(struct bios *b, int budget_ms);
int bios_busy(const struct bios *b);
unsigned bios_take_dirty(struct bios *b);

/* the summary of one system (BIOS_SUM_*), whether its rom folder has
 * games on the card, and the "region:<name>" groups not covered */
int bios_system_status(const struct bios *b, int s);
/* 1 when a file that the system needs is not on the card at all, under none
 * of its names (of the regions one is enough). A wrong file counts as there:
 * bios_scan() alone answers this, no hash is worked out */
int bios_system_lacks(const struct bios *b, int s);
/* the same for the system with this roms folder, with a list of its own: a
 * game of it did not start. 0 when the system needs none, or it cannot be
 * told */
int bios_folder_lacks(const char *folder);
/* missing optional BIOS files a working system can do without: only the
 * roles shown as Optional on the detail page (optional and option-only),
 * never a required or provided row, a satisfied "one of" group or a region
 * file (those are in bios_system_uncovered). An unsatisfied group counts
 * once however many names it has; ungrouped rows count one each. */
int bios_system_optional_missing(const struct bios *b, int s);
int bios_has_games(const struct bios *b, int s);
int bios_system_uncovered(const struct bios *b, int s, char *dst, size_t n);
int bios_group_is_region(const char *group, char *region, size_t n);
/* a system's index by its roms folder, or -1 */
int bios_system_detail(const struct bios *b, const char *sysid);
const char *bios_system_name(const struct bios *b, int s);

/* the session cache, exported for the unit test */
const struct bios_cache *bios_cache_get(const struct bios *b,
					 const char *path, int64_t size,
					 int64_t mtime);
void bios_cache_put(struct bios *b, const char *path, int64_t size,
		    int64_t mtime, const char *md5);

#endif
