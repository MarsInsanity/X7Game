// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * arcadedb - built-in names for arcade sets, for the files no gamelist.xml
 * entry covers: "sf2.zip" shows as "Street Fighter II: The World Warrior"
 * with its year, maker, genre and players. The table (arcade_db.h) is made
 * by tools/arcade/mkarcade.py from the driver lists of the arcade cores the
 * image ships, so it knows exactly the sets they run. Nothing is written
 * to the card, and a real gamelist always wins.
 */
#ifndef X7_ARCADEDB_H
#define X7_ARCADEDB_H

#include <stddef.h>
#include <stdint.h>

struct ggame;

#define ARCADE_NAME_MAX	128	/* with the NUL, as struct ggame's name */

struct arcade_info {
	char name[ARCADE_NAME_MAX];	/* clones with their region/revision */
	const char *core;	/* the libretro core, "fbalpha2012_cps1" */
	const char *set;	/* "sf2ua" */
	const char *parent;	/* "sf2"; "" for a parent */
	const char *maker;	/* "Capcom"; "" unknown */
	const char *genre;	/* "Fighting"; "" unknown */
	uint16_t year;		/* 0 unknown */
	uint8_t players;	/* 0 unknown */
	uint8_t is_bios;	/* a BIOS: not a game */
	uint8_t is_clone;	/* another version of its parent */
	uint8_t rom_cache;	/* the core keeps its graphics and sound in a
				   cache file: the first start builds it */
	uint8_t rom_cache_secs;	/* that first start's estimate, seconds */
};

/* The set <set> ("sf2", no ".zip", any case) of the core <core> (a
 * systems.txt core name such as "fbalpha2012_neogeo"). 0 and *out filled,
 * -1 when the core does not run that set. */
int arcadedb_find(const char *core, const char *set, struct arcade_info *out);

/* the same for a system with several cores, in their order: the first that
 * runs the set */
int arcadedb_find_any(const char *const *cores, int ncores, const char *set,
		      struct arcade_info *out);

/* The set name of a game file: its name without the folder and the
 * extension ("/share/roms/mame/sf2.zip" -> "sf2"); 0 ok, -1 no name or
 * longer than n - 1. An arcade core knows a set only by that name. */
int arcadedb_set_of(const char *file, char *dst, size_t n);

/* <core> is one of the arcade cores the table covers */
int arcadedb_is_core(const char *core);

/* Every row, for the tests: the count, row i (0 ok, -1 out of range), and
 * the table's size in the program (the rows, the strings). */
int arcadedb_count(void);
int arcadedb_get(int i, struct arcade_info *out);
void arcadedb_bytes(size_t *rows, size_t *strings);

/* The fallback for a freshly scanned list of the system whose cores are
 * <cores>: every game no gamelist entry covered (GMETA_LISTED unset) and
 * whose file name is a set of those cores gets its name and metadata; a
 * BIOS is marked GMETA_NOTGAME ("Hide non-games" hides it). Where gmeta.h
 * defines GMETA_UNSUPPORTED, a file no core of the system runs (a set of
 * a newer MAME) is marked with it, gamelist entry or not. The games keep
 * their order: the caller sorts by name afterwards. Returns how many games
 * were named. */
int arcadedb_apply(const char *const *cores, int ncores, struct ggame *g,
		   int ng);

/* the same, the cores taken from the systems.txt line of the system folder
 * <folder> (games_get()); no arcade core: nothing done */
int arcadedb_apply_folder(const char *folder, struct ggame *g, int ng);

#endif
