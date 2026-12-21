// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * positions - the games' saved positions, read by the Game Switcher and
 * the start-up resume (docs/GAME-SWITCHER.md). x7-position (x7-hwmon
 * package) writes a position; the frontend lists, reads, clears, takes the
 * boot marker and marks a switcher pick older when its game ends without
 * a fresh save.
 */
#ifndef X7_POSITIONS_H
#define X7_POSITIONS_H

#include <stddef.h>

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
 * left by a game that quit itself is marked older and does not count */
int positions_has(const char *folder, const char *entry);
/* keep a switcher pick's position for the switcher but mark it older: a
 * plain start and the boot resume then leave it alone, an explicit pick
 * still loads it. A fresh x7-position save removes the mark. No-op when
 * there is no record (Exit Game or the time's-up state cleared it) */
int positions_mark_stale(const char *folder, const char *entry);
/* remove the game's position of the current profile (record, thumbnail, a
 * boot marker and an older mark naming it); 0 when there is none left */
int positions_clear(const char *folder, const char *entry);
/* the boot marker POWER left (x7-position save --boot): fills folder and
 * entry and removes the marker (one try only: a game that fails at start
 * must not trap the console); 0 when there was one. A marker whose
 * position is the other profile's is removed all the same, unused (-1) */
int positions_boot_take(char *folder, size_t fn, char *entry, size_t en);
/* the thumbnail's path for a position (the .x7th file), "" if none */
void positions_thumb_path(const struct position *p, char *dst, size_t n);

#endif
