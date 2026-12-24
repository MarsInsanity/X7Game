// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7pos - the files of a game's saved position (docs/GAME-SWITCHER.md,
 * "Files"), in one place: compiled into the frontend (positions.c) and into
 * x7-position, which write, read and remove each other's. After a change here
 * rebuild both packages (make x7-frontend-rebuild x7-hwmon-rebuild): Buildroot
 * does not follow br2-external/common.
 *
 * In dir (X7DATA's system/positions), <key> being x7pos_key():
 *   <key>.pos    the record: profile=, folder=, entry= and saved= lines
 *   <key>.x7th   its picture (x7-position makes it, this only removes it)
 *   <key>.stale  the mark: the place is older than what was played since. The
 *                switcher offers it; a plain start and the boot resume do not
 *   <key>.emu    the emulator the place was saved in (x7pos_emu_save()): its
 *                state is that one's, in that one's folder
 *   boot-resume  the note: the key the next start resumes
 *
 * These files stay on the card through an update and through a rollback to
 * the system before it. THE FORMAT DOES NOT CHANGE: x7pos_record_read()
 * refuses a record with any line more, and so does the older system's. What
 * is new goes into a file of its own, as <key>.emu did: the older system
 * leaves it where it is.
 *
 * A bad or missing record is skipped, never repaired. Nothing here touches
 * the emulator's own state file or a game's own save.
 *
 * Functions return 0 when done and -1 when not, unless they say otherwise.
 * The two callers do not do everything alike; where they differ, a flag
 * (x7pos_put()) or a function of its own (x7pos_clear_line()) says so.
 */
#ifndef X7POS_H
#define X7POS_H

#include <stddef.h>
#include <time.h>

#define X7POS_KEY_LEN	16		/* 16 lower-case hex digits */

/* the profile a position belongs to: child mode has its own saves */
#define POS_MAIN	"main"
#define POS_CHILD	"child"

/* a record, as it was read */
struct position {
	char key[X7POS_KEY_LEN + 1];	/* the files' stem */
	char profile[8];		/* POS_MAIN or POS_CHILD */
	char folder[256];		/* the game, as launch.c names it */
	char entry[256];
	long long saved;		/* when, seconds since the epoch */
};

/* which record (or note) it was: a save replaces the file */
struct position_rec_id {
	unsigned long long sum;	/* of its text: FAT and exFAT make inode
				   numbers up, and they can change */
	time_t mtime;
	long mtime_ns;
	int valid;		/* 0: there was none, or it could not be read */
};

/* ------------------------------------------------------- names and files */

/* FNV-1a 64 of profile "\n" folder "\n" entry; dst holds X7POS_KEY_LEN + 1 */
void x7pos_key(const char *profile, const char *folder, const char *entry,
	       char *dst);
int x7pos_key_ok(const char *s);	/* 1: s has a key's shape */

/* dir/<key><ext>; -1 when it does not fit */
int x7pos_path(char *dst, size_t n, const char *dir, const char *key,
	       const char *ext);
#define X7POS_RECORD	".pos"
#define X7POS_PICTURE	".x7th"
#define X7POS_MARK	".stale"
#define X7POS_EMU	".emu"
#define X7POS_EMU_LEN	32	/* an emulator's name and its NUL */

/* Write a file through <path>.tmp, made new and never through a link, and a
 * rename: a reader or a power cut finds the old file or the whole new one.
 * how, any of: */
#define X7POS_SYNC	1	/* the file is forced to the card first */
#define X7POS_SYNC_DIR	2	/* its folder after: the name is there too */
#define X7POS_ONE_WRITE	4	/* a write() cut short fails, it is not gone
				   on with */
int x7pos_put(const char *path, const void *data, size_t len, int how);

/* --------------------------------------------------------- the record */

/* save a record. folder and entry must be checked by the caller: 1 to 255
 * bytes, no control character (a newline would forge a line) */
int x7pos_record_save(const char *dir, const char *profile, const char *folder,
		      const char *entry, long long saved, int how);
/* the record of key, strictly: a small regular file (no link followed), the
 * four lines once each in any order and no other, key the key of what it
 * says */
int x7pos_record_read(const char *dir, const char *key, struct position *p);
/* which record is there now (id->valid 0: none that can be read) */
void x7pos_record_id(const char *dir, const char *key,
		     struct position_rec_id *id);
/* 1: nothing at all by the record's name. One that is there but cannot be
 * read is not "no record" */
int x7pos_no_record(const char *dir, const char *key);

/* ------------------------------------------------------- the emulator */

int x7pos_emu_ok(const char *emu);	/* 1: letters, digits, _ and - */

/* Save which emulator the place is of that x7pos_record_save() is about to
 * record with the same saved. BEFORE the record and through to the card: a
 * record on the card always finds its own file. The file also says when the
 * record it replaces was saved: cut off here, that record goes with the state
 * that has just been written, as it does with one emulator */
int x7pos_emu_save(const char *dir, const char *profile, const char *folder,
		   const char *entry, long long saved, const char *emu);
/* The emulator of the record p, strictly: 1 emu filled (X7POS_EMU_LEN); 0
 * there is no file, or it belongs to another record (saved by the system
 * before this file was made, which knows a game's first emulator only); -1
 * something is there that says nothing */
int x7pos_emu_read(const char *dir, const struct position *p, char *emu);

/* ----------------------------------------------------------- the mark */

/* When the card cannot say whether there is a mark, each asker gets the
 * answer that cannot load an old state: a load asks x7pos_may_be_marked()
 * and then loads nothing; a start that loads nothing asks x7pos_unmarked(),
 * and then marks. */
int x7pos_may_be_marked(const char *dir, const char *key);
/* 1: something is at the record's name and no mark is certainly there */
int x7pos_unmarked(const char *dir, const char *key);

/* Mark the place older. was and note say what was there when the game
 * started: a record saved since, or named by a note written since (POWER),
 * is not marked. Both NULL: whatever is there is marked. 0: marked, or not
 * to be; -1: the mark could not be written */
int x7pos_mark_older(const char *dir, const char *key,
		     const struct position_rec_id *was,
		     const struct position_rec_id *note);
/* ... and when it could not: the record goes, unless x7pos_mark_older()
 * would leave it alone, or it has a mark after all, or (with was) the note
 * names it. A note naming it goes with it. -1: the record is still there */
int x7pos_drop_unmarked(const char *dir, const char *key,
			const struct position_rec_id *was,
			const struct position_rec_id *note);
/* a fresh save takes the mark off; -1: it is still there (errno) */
int x7pos_mark_clear(const char *dir, const char *key);
/* ... or, for a place in an emulator with a folder of its own, puts one there
 * that this system reads as no mark. The system before it takes any file for
 * the mark: it knows nothing of that emulator, and would load the game's
 * first emulator's old state instead at a plain start. So a file has to be
 * there BEFORE the record is: this one, or an older mark, which stays until
 * the record is written (a save that fails must not take it off) and is then
 * replaced by this one. -1: not written, and an older mark is still there */
int x7pos_mark_second(const char *dir, const char *key);

/* ------------------------------------------- the note for the next start */

int x7pos_note_save(const char *dir, const char *key, int how);
void x7pos_note_id(const char *dir, struct position_rec_id *id);
/* Take the note: it is removed before its key is even looked at, so a game
 * that fails at its start is tried once. -1: none, or none that is a key */
int x7pos_note_take(const char *dir, char *key);

/* A note naming key goes, another game's stays, and the folder is forced to
 * the card: a power cut brings nothing back. -1: it is still there */
int x7pos_note_drop(const char *dir, const char *key);

/* ----------------------------------------------------------- clearing */

/* The record first, and through to the card, then its mark, its picture and
 * its emulator: a record that cannot be removed keeps them, so it is not
 * resumed (and not in another emulator). A note
 * naming it goes in any case. -1: something of it is still there */
int x7pos_clear(const char *dir, const char *key);

/* The same for x7-position clear, which takes a note for this game's when its
 * first line is the key, whatever follows it, and does not force the note's
 * removal to the card */
int x7pos_clear_line(const char *dir, const char *key);

#endif
