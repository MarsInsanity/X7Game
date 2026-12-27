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

#include "x7pos.h"	/* the files: struct position, struct position_rec_id,
			   POS_MAIN and POS_CHILD */

#define POS_DIR		"/share/system/positions"	/* through path_of() */
#define POS_MAX		100		/* the switcher shows the newest ones, as
					   many as the setting says
					   (sysconf_gs_games(), never more) */

/* A position belongs to a profile (docs/GAME-SWITCHER.md, "Profiles"): in
 * child mode the emulators keep their saves, slot 99 too, in the child
 * profile. Everything below acts on the current profile only:
 * sec_child_on() ? POS_CHILD : POS_MAIN. (struct position and the two names
 * are x7pos.h's.) */

/* the current profile's positions on the card, newest first; returns how
 * many (<= max) */
int positions_list(struct position *out, int max);
/* as positions_list(), of the newest max records take() answers 1 for (take
 * NULL: all of them; ctx is passed on): a record it refuses takes no place,
 * so older ones come in */
int positions_list_where(struct position *out, int max,
			 int (*take)(const struct position *p, void *ctx),
			 void *ctx);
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
/* that record itself; 0 when found */
int positions_get(const char *folder, const char *entry, struct position *p);
/* The emulator that record's place was saved in (x7pos_emu_read()): 1 emu
 * filled (X7POS_EMU_LEN bytes), 0 nothing says it (a place from before this
 * was kept, or of an older system), -1 what says it is damaged */
int positions_emu(const char *folder, const char *entry, char *emu);
/* One record's identity when the game started: a fresh save during the run
 * (POWER, x7-position --boot) replaces the file, so it is not marked older.
 * The two slots are the exact key and the folder's old, legacy key. */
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
