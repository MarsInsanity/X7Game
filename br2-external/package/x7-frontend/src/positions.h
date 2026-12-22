// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * positions - the games' saved positions, read by the Game Switcher and
 * the start-up resume (docs/GAME-SWITCHER.md). x7-position (x7-hwmon
 * package) writes a position; the frontend lists, reads, clears, takes the
 * boot marker and marks a position older once it is loaded.
 */
#ifndef X7_POSITIONS_H
#define X7_POSITIONS_H

#include <stddef.h>
#include <sys/types.h>
#include <time.h>

#define POS_SLOT	99		/* the state slot a position uses: never
					   one the FN menu's Save/Load lists */
#define POS_DIR		"/share/system/positions"	/* through path_of() */
#define POS_MAX		12		/* the switcher shows the newest ones */

/* A position belongs to a profile (docs/GAME-SWITCHER.md, "Profiles"): in
 * child mode the emulators keep their saves, slot 99 too, in the child
 * profile. Everything below acts on the current profile only:
 * sec_child_on() ? POS_CHILD : POS_MAIN. */
#define POS_MAIN	"main"
#define POS_CHILD	"child"

struct position {
	char key[17];			/* 16 hex digits: the files' stem */
	char profile[8];		/* POS_MAIN or POS_CHILD */
	char folder[256];		/* the game, as launch.c names it */
	char entry[256];
	long long saved;		/* when, seconds since the epoch */
};

/* the current profile's positions on the card, newest first; returns how
 * many (<= max) */
int positions_list(struct position *out, int max);
/* 1 when the game has a position the plain start may resume: a position
 * left by a game that quit itself is marked older and does not count, nor
 * does one whose mark the card cannot say */
int positions_has(const char *folder, const char *entry);
/* 1 when there is a record a later plain start could still resume, for a
 * start that does not load it to mark: here what the card cannot say counts
 * as not marked,
 * and a record that cannot be read counts as there */
int positions_unmarked(const char *folder, const char *entry);
/* the entry the game's record names (its exact key, or the folder's old
 * key when that folder used to be one game), for focusing the switcher on
 * the game just left; 0 when found */
int positions_record_entry(const char *folder, const char *entry, char *dst,
			   size_t n);
/* One record's identity when the game started: a fresh save during the run
 * (POWER, x7-position --boot) replaces the file, so it is not marked older.
 * The two slots are the exact key and the folder's old, legacy key. */
struct position_rec_id {
	unsigned long long sum;	/* of its text: FAT and exFAT make inode
				   numbers up, and they can change */
	time_t mtime;
	long mtime_ns;
	int valid;
};
struct position_id {
	struct position_rec_id key[2];	/* exact, legacy */
	struct position_rec_id boot;	/* boot-resume marker, if any */
};
/* the records a game starts with, for positions_mark_stale(); 0 when any
 * was found */
int positions_record_id(const char *folder, const char *entry,
			struct position_id *id);
/* keep a loaded position for the switcher but mark it older: a
 * plain start and the boot resume then leave it alone, an explicit pick
 * still loads it. A fresh x7-position save removes the mark. No-op when
 * there is no record (Exit Game or the time's-up state cleared it), when
 * the record changed since id, or when a boot marker names it. id may be
 * NULL to mark whatever is there now. A record that is there but cannot be
 * read is marked too (it cannot be shown to be fresh), unless a boot marker
 * written since id names it */
int positions_mark_stale(const char *folder, const char *entry,
			 const struct position_id *id);
/* remove the game's position of the current profile (record, thumbnail, a
 * boot marker and an older mark naming it); 0 when there is none left */
/* Drop only the keys whose older mark could not be written, and only if
 * their record is still the one the game started with and no boot-resume
 * names it: a fresh save during the run is never cleared, nor a record
 * whose older mark is there. id NULL (the load's own mark): the record
 * goes, and a boot marker naming it */
int positions_drop_unmarked(const char *folder, const char *entry,
			    const struct position_id *id);
int positions_clear(const char *folder, const char *entry);
/* the same in both profiles: for a game that is deleted */
int positions_forget(const char *folder, const char *entry);
/* the boot marker POWER left (x7-position save --boot): fills folder and
 * entry and removes the marker (one try only: a game that fails at start
 * must not trap the console); 0 when there was one. A marker whose
 * position is the other profile's is removed all the same, unused (-1) */
int positions_boot_take(char *folder, size_t fn, char *entry, size_t en);
/* a boot marker naming the game's position goes, the position stays */
void positions_boot_drop(const char *folder, const char *entry);
/* write the boot marker for the game's position again (a power-off before
 * its place was loaded): 0 written */
int positions_boot_mark(const char *folder, const char *entry);
/* the thumbnail's path for a position (the .x7th file), "" if none */
void positions_thumb_path(const struct position *p, char *dst, size_t n);

#endif
