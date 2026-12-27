// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * positions - the games' saved positions, see positions.h and
 * docs/GAME-SWITCHER.md.
 *
 * x7-position writes a position; this module is the read side plus the
 * frontend's own marks and boot notes. The files themselves - the record's
 * lines, the key, the mark, the note, and what is done to them - are
 * common/x7pos.c's, which x7-position has too. Here: which profile is asked
 * for, the list, and the two keys a game can have.
 */
#include <dirent.h>
#include <stdlib.h>
#include <string.h>

#include "games.h"	/* path_of() */
#include "positions.h"
#include "security.h"	/* sec_child_on(): the profile */

#define KEY_LEN		X7POS_KEY_LEN

/* the profile the positions belong to now: child mode keeps its own
 * saves, slot 99 too (docs/GAME-SWITCHER.md, "Profiles") */
static const char *cur_profile(void)
{
	return sec_child_on() ? POS_CHILD : POS_MAIN;
}

/* a game's key in it; dst holds KEY_LEN + 1 */
static void make_key(const char *folder, const char *entry, char *dst)
{
	x7pos_key(cur_profile(), folder, entry, dst);
}

static void pos_dir(char *dst, size_t n)
{
	path_of(dst, n, POS_DIR);
}

/* newest first; the same moment, by key */
static int pos_cmp(const void *a, const void *b)
{
	const struct position *x = a, *y = b;

	if (x->saved != y->saved)
		return x->saved > y->saved ? -1 : 1;
	return strcmp(x->key, y->key);
}

/* the newest max of what n has so far, kept in out */
static void keep_newest(struct position *out, int *n, int max,
			const struct position *p)
{
	int i, old = 0;

	if (*n < max) {
		out[(*n)++] = *p;
		return;
	}
	for (i = 1; i < *n; i++)
		if (out[i].saved < out[old].saved ||
		    (out[i].saved == out[old].saved &&
		     strcmp(out[i].key, out[old].key) > 0))
			old = i;
	if (p->saved > out[old].saved ||
	    (p->saved == out[old].saved &&
	     strcmp(p->key, out[old].key) < 0))
		out[old] = *p;
}

int positions_list_where(struct position *out, int max,
			 int (*take)(const struct position *p, void *ctx),
			 void *ctx)
{
	char dir[600];
	DIR *d;
	struct dirent *e;
	struct position p;
	int n = 0;

	if (!out || max <= 0)
		return 0;
	pos_dir(dir, sizeof(dir));
	d = opendir(dir);
	if (!d)
		return 0;
	while ((e = readdir(d))) {
		char stem[KEY_LEN + 1];

		/* <key>.pos and nothing else: the writer's temp name and
		 * the pictures are not records */
		if (strlen(e->d_name) != KEY_LEN + strlen(X7POS_RECORD) ||
		    strcmp(e->d_name + KEY_LEN, X7POS_RECORD))
			continue;
		memcpy(stem, e->d_name, KEY_LEN);
		stem[KEY_LEN] = 0;
		if (!x7pos_key_ok(stem) || x7pos_record_read(dir, stem, &p))
			continue;
		/* the other profile's positions are not this one's states */
		if (strcmp(p.profile, cur_profile()))
			continue;
		if (take && !take(&p, ctx))
			continue;
		keep_newest(out, &n, max, &p);
	}
	closedir(d);
	qsort(out, (size_t)n, sizeof(out[0]), pos_cmp);
	return n;
}

int positions_list(struct position *out, int max)
{
	return positions_list_where(out, max, NULL, NULL);
}

static int has_exact(const char *folder, const char *entry)
{
	char dir[600], key[KEY_LEN + 1];
	struct position p;

	if (!folder || !entry)
		return 0;
	make_key(folder, entry, key);
	pos_dir(dir, sizeof(dir));
	if (x7pos_record_read(dir, key, &p) || x7pos_may_be_marked(dir, key))
		return 0;
	/* the stem already says it; compare them all the same */
	return !strcmp(p.folder, folder) && !strcmp(p.entry, entry) &&
	       !strcmp(p.profile, cur_profile());
}

int positions_record_id(const char *folder, const char *entry,
			struct position_id *id)
{
	char dir[600], key[KEY_LEN + 1], old[G_ENTRY_MAX];

	if (!id)
		return -1;
	memset(id, 0, sizeof(*id));
	if (!folder || !entry)
		return -1;
	pos_dir(dir, sizeof(dir));
	make_key(folder, entry, key);
	x7pos_record_id(dir, key, &id->key[0]);
	if (!games_legacy_key(folder, entry, old, sizeof(old))) {
		make_key(folder, old, key);
		x7pos_record_id(dir, key, &id->key[1]);
	}
	/* a boot marker left by an earlier boot is not POWER's save now */
	x7pos_note_id(dir, &id->boot);
	return id->key[0].valid || id->key[1].valid ? 0 : -1;
}

/* what id knows of one of its two records, NULL without an id */
static const struct position_rec_id *was(const struct position_id *id, int slot)
{
	return id ? &id->key[slot] : NULL;
}

static const struct position_rec_id *was_note(const struct position_id *id)
{
	return id ? &id->boot : NULL;
}

int positions_drop_unmarked(const char *folder, const char *entry,
			    const struct position_id *id)
{
	char dir[600], key[KEY_LEN + 1], old[G_ENTRY_MAX];
	int rc = 0;

	if (!folder || !entry)
		return -1;
	pos_dir(dir, sizeof(dir));
	make_key(folder, entry, key);
	if (x7pos_drop_unmarked(dir, key, was(id, 0), was_note(id)))
		rc = -1;
	if (!games_legacy_key(folder, entry, old, sizeof(old))) {
		make_key(folder, old, key);
		if (x7pos_drop_unmarked(dir, key, was(id, 1), was_note(id)))
			rc = -1;
	}
	return rc;
}

/* A loaded place stays on the card, but the game may leave through its
 * own menu (or crash) with no fresh save to write a newer position. Mark
 * it older: the switcher still offers it, while a
 * plain start and the boot resume do not load its state 99 over saves the
 * player made in the game (whose states may carry SRAM). */
int positions_mark_stale(const char *folder, const char *entry,
			 const struct position_id *id)
{
	char dir[600], key[KEY_LEN + 1], old_key[KEY_LEN + 1];
	char old[G_ENTRY_MAX];
	int legacy, rc = 0;

	if (!folder || !entry)
		return -1;
	pos_dir(dir, sizeof(dir));
	make_key(folder, entry, key);
	legacy = !games_legacy_key(folder, entry, old, sizeof(old));
	if (legacy)
		make_key(folder, old, old_key);
	/* only a position that is still there is marked: Exit Game's clear
	 * must not bring an entry back */
	if (x7pos_no_record(dir, key) &&
	    (!legacy || x7pos_no_record(dir, old_key)))
		return -1;
	/* positions_has() resumes either key: mark both, each against the
	 * identity it had at launch (exact -> key[0], legacy -> key[1]) */
	if (x7pos_mark_older(dir, key, was(id, 0), was_note(id)))
		rc = -1;
	if (legacy && x7pos_mark_older(dir, old_key, was(id, 1), was_note(id)))
		rc = -1;
	return rc;
}

/* A position saved while the game's folder was ONE game has the folder's name
 * for its entry (games.h, games_legacy_key()): it is the position of the
 * game that folder used to start, now "Folder/<file>" */
int positions_has(const char *folder, const char *entry)
{
	char old[G_ENTRY_MAX];

	if (!folder || !entry)
		return 0;
	return has_exact(folder, entry) ||
	       (!games_legacy_key(folder, entry, old, sizeof(old)) &&
		has_exact(folder, old));
}

/* a record of this key may still be resumed */
static int unmarked_exact(const char *folder, const char *entry)
{
	char dir[600], key[KEY_LEN + 1];

	make_key(folder, entry, key);
	pos_dir(dir, sizeof(dir));
	return x7pos_unmarked(dir, key);
}

int positions_unmarked(const char *folder, const char *entry)
{
	char old[G_ENTRY_MAX];

	if (!folder || !entry)
		return 0;
	return unmarked_exact(folder, entry) ||
	       (!games_legacy_key(folder, entry, old, sizeof(old)) &&
		unmarked_exact(folder, old));
}

/* the game's record under its key, else under its folder's old one */
static int game_record(const char *dir, const char *folder, const char *entry,
		       struct position *p)
{
	char key[KEY_LEN + 1], old[G_ENTRY_MAX];

	make_key(folder, entry, key);
	if (!x7pos_record_read(dir, key, p) &&
	    !strcmp(p->profile, cur_profile()) &&
	    !strcmp(p->folder, folder) && !strcmp(p->entry, entry))
		return 0;
	if (games_legacy_key(folder, entry, old, sizeof(old)))
		return -1;
	make_key(folder, old, key);
	return !x7pos_record_read(dir, key, p) &&
	       !strcmp(p->profile, cur_profile()) &&
	       !strcmp(p->folder, folder) && !strcmp(p->entry, old) ? 0 : -1;
}

int positions_get(const char *folder, const char *entry, struct position *p)
{
	char dir[600];

	pos_dir(dir, sizeof(dir));
	return game_record(dir, folder, entry, p);
}

int positions_record_entry(const char *folder, const char *entry, char *dst,
			   size_t n)
{
	char dir[600];
	struct position p;

	if (!folder || !entry || !dst || !n)
		return -1;
	pos_dir(dir, sizeof(dir));
	if (game_record(dir, folder, entry, &p) || strlen(p.entry) >= n)
		return -1;
	strcpy(dst, p.entry);
	return 0;
}

int positions_emu(const char *folder, const char *entry, char *emu)
{
	char dir[600];
	struct position p;

	if (!folder || !entry)
		return 0;
	pos_dir(dir, sizeof(dir));
	return game_record(dir, folder, entry, &p) ? 0 :
	       x7pos_emu_read(dir, &p, emu);
}

void positions_boot_drop(const char *folder, const char *entry)
{
	char dir[600], key[KEY_LEN + 1], old[G_ENTRY_MAX];

	if (!folder || !entry)
		return;
	pos_dir(dir, sizeof(dir));
	make_key(folder, entry, key);
	x7pos_note_drop(dir, key);
	if (!games_legacy_key(folder, entry, old, sizeof(old))) {
		make_key(folder, old, key);
		x7pos_note_drop(dir, key);
	}
}

static int clear_exact(const char *profile, const char *folder,
		       const char *entry)
{
	char dir[600], key[KEY_LEN + 1];

	x7pos_key(profile, folder, entry, key);
	pos_dir(dir, sizeof(dir));
	return x7pos_clear(dir, key);
}

/* the game's position, and the one it had under its folder's name */
static int clear_game(const char *profile, const char *folder,
		      const char *entry)
{
	char old[G_ENTRY_MAX];
	int rc;

	if (!folder || !entry)
		return -1;
	rc = clear_exact(profile, folder, entry);
	if (!games_legacy_key(folder, entry, old, sizeof(old)) &&
	    clear_exact(profile, folder, old))
		rc = -1;
	return rc;
}

int positions_clear(const char *folder, const char *entry)
{
	return clear_game(cur_profile(), folder, entry);
}

int positions_forget(const char *folder, const char *entry)
{
	int a = clear_game(POS_MAIN, folder, entry);
	int b = clear_game(POS_CHILD, folder, entry);

	return a || b ? -1 : 0;
}

int positions_boot_take(char *folder, size_t fn, char *entry, size_t en)
{
	char dir[600], key[KEY_LEN + 1];
	struct position p;

	if (!folder || !fn || !entry || !en)
		return -1;
	pos_dir(dir, sizeof(dir));
	/* one try only: the marker goes before anything is resolved, so a
	 * game that fails at its start is not tried again at every start */
	if (x7pos_note_take(dir, key) || x7pos_record_read(dir, key, &p))
		return -1;
	/* a position of the other profile (child mode was turned on or off
	 * since): its state is not where this profile's emulators look.
	 * The marker is gone all the same, unused */
	if (strcmp(p.profile, cur_profile()))
		return -1;
	/* a position left by a game that quit itself is for the switcher only:
	 * its state 99 may be older than the player's in-game saves */
	if (x7pos_may_be_marked(dir, key))
		return -1;
	if (strlen(p.folder) >= fn || strlen(p.entry) >= en)
		return -1;
	strcpy(folder, p.folder);
	strcpy(entry, p.entry);
	return 0;
}

int positions_boot_mark(const char *folder, const char *entry)
{
	char dir[600], key[KEY_LEN + 1], old[G_ENTRY_MAX];

	if (!folder || !entry)
		return -1;
	/* the key positions_has() found it under */
	if (!has_exact(folder, entry)) {
		if (games_legacy_key(folder, entry, old, sizeof(old)) ||
		    !has_exact(folder, old))
			return -1;
		entry = old;
	}
	make_key(folder, entry, key);
	pos_dir(dir, sizeof(dir));
	return x7pos_note_save(dir, key, X7POS_SYNC | X7POS_SYNC_DIR |
			       X7POS_ONE_WRITE);
}

void positions_thumb_path(const struct position *p, char *dst, size_t n)
{
	char dir[600];

	if (!dst || !n)
		return;
	if (!p || !x7pos_key_ok(p->key)) {
		dst[0] = 0;
		return;
	}
	pos_dir(dir, sizeof(dir));
	if (x7pos_path(dst, n, dir, p->key, X7POS_PICTURE))
		dst[0] = 0;
}
