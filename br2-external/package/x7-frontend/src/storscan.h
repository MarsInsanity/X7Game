// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * storscan - what the Settings > Storage page shows: how much of X7DATA
 * each kind of file takes, the biggest files per category, and the games
 * with their own files, saves and save states.
 *
 * The card can hold thousands of files on a slow SD, so the scan is
 * incremental: the page calls storscan_step() from its frame loop with a
 * few milliseconds to spend, and shows the last result from the cache
 * (/share/system/x7-storage.cache) until the new one is ready.
 */
#ifndef X7_STORSCAN_H
#define X7_STORSCAN_H

#include <stdint.h>
#include <stddef.h>

/* the bar's categories, in the order the page draws them */
enum {
	STORS_GAMES = 0,
	STORS_SAVES,
	STORS_PHOTOS,
	STORS_MUSIC,
	STORS_VIDEO,
	STORS_BOOKS,
	STORS_BIOS,
	STORS_SYSTEM,
	STORS_OTHER,
	STORS_CATS
};

/* a per-category list is capped so a card full of music cannot eat the
 * frontend's memory; the totals still count every file */
#define STORS_MAX_ITEMS		500
/* the games list: enough for a very large set. It grows as the card
 * needs (about 610 bytes a game); past this the extra games still count
 * in the Games total, as bytes of no game, but get no row. */
#define STORS_MAX_GAMES		8192
/* a game's save folder and content name, with the NUL: a longer one is
 * kept empty, so the game is given no saves rather than another game's
 * (a cut name could equal a real one) */
#define STORS_KEY_MAX		128
/* how many directory stamps the cheap "changed?" check keeps */
#define STORS_MAX_WATCH		64

struct stors_cat {
	uint64_t bytes;
	uint32_t files;
};

struct stors_game {
	char sys[24];		/* the roms/ folder, e.g. "snes" */
	char name[96];		/* shown name: file/folder without tags */
	char file[192];		/* path under /share, file or game folder */
	char savedir[STORS_KEY_MAX];	/* save folder: the rom folder, or a
					   game folder for a multi-disc game;
					   lowercase, "" when too long */
	char key[STORS_KEY_MAX];	/* content name RetroArch/PCSX4All
					   use; lowercase, "" when too long */
	uint64_t game_bytes;
	uint64_t save_bytes;
	uint64_t state_bytes;
	uint32_t saves;
	uint32_t states;
	/* child mode's copies (saves-child/, the same layout one level
	 * down: docs/SECURITY.md 6.2), apart from the parent's above */
	uint64_t child_save_bytes;
	uint64_t child_state_bytes;
	uint32_t child_saves;
	uint32_t child_states;
	uint8_t key_prio;	/* which startable file named the key */
	/* set by who asks for a delete, never by the scan: the name of the
	 * file that starts the game (the Games list's); NULL: not known */
	const char *start;
};

struct stors_item {
	char path[192];		/* path under /share */
	uint64_t bytes;
	int64_t mtime;
	uint8_t cut;		/* the path was longer than path[]: shown cut,
				   never deleted (a cut path names another
				   file, or none) */
};

struct stors_free {
	uint64_t bytes;
	uint32_t files;
	/* storscan_delete_game_saves(): saves and states left alone, as they
	 * cannot be shown to be this game's only */
	uint32_t kept;
	uint32_t thumbs;	/* of files: states' pictures, no state */
};

struct storscan;

/* root: the X7DATA mount point, or NULL for /share (a test build honours
 * X7FE_ROOT). NULL when memory ran out. */
struct storscan *storscan_open(const char *root);
void storscan_close(struct storscan *s);

/* load the last result; 1 when a usable cache was found. The page shows
 * that at once and starts storscan_start() behind it. */
int storscan_load_cache(struct storscan *s);
/* a cheap hint (a statvfs and a few stats): 1 when there is no cache, a
 * watched directory changed or the card's used space moved by more than
 * a few megabytes since the scan (files deep in a folder, or rewritten in
 * place, change no watched stamp); 0 when the cache is probably still
 * right */
int storscan_changed(struct storscan *s);

void storscan_start(struct storscan *s);
/* walk (and then write the cache) for about budget_ms and return; 1 when
 * all work is complete */
int storscan_step(struct storscan *s, int budget_ms);
/* 1 while the scan or its cache write is still in progress */
int storscan_scanning(const struct storscan *s);
/* 1 while only the cache write is left: the result is complete, and
 * storscan_step() finishes the write in a few calls */
int storscan_saving(const struct storscan *s);
void storscan_abort(struct storscan *s);
/* 0..1000, for a quiet progress bar */
int storscan_progress(const struct storscan *s);
/* 1 when the last completed scan differed from what was shown before
 * (and the page should redraw), 0 when it was the same */
int storscan_take_changed(struct storscan *s);

const struct stors_cat *storscan_cats(const struct storscan *s);
uint64_t storscan_saves_bytes(const struct storscan *s);
uint64_t storscan_states_bytes(const struct storscan *s);
/* within Saves: child mode's own saves (saves-child/, docs/SECURITY.md
 * 6.2), every file there; given to games as child_* (never as the
 * parent's), deleted only by the child actions below */
uint64_t storscan_child_bytes(const struct storscan *s);
uint32_t storscan_child_files(const struct storscan *s);
uint64_t storscan_used_sum(const struct storscan *s);
/* within Games: the bytes given to no game row (media/, lists, tracks no
 * sheet names, games past STORS_MAX_GAMES); the rows' game_bytes and this
 * add up to the Games total exactly */
uint64_t storscan_unmatched_bytes(const struct storscan *s);
/* what the walked files and folders take on the card in whole clusters
 * (at least their sizes): statvfs's used less this is what the file
 * system keeps for itself, plus anything the scan did not see */
uint64_t storscan_alloc_bytes(const struct storscan *s);
/* folders and files the last scan had to leave out (unreadable, too
 * deep, a path too long, a bound reached); 0 when it saw everything */
uint32_t storscan_skipped(const struct storscan *s);
/* statvfs's used beyond the categories' sum, in two: overhead, what the
 * file system keeps for itself (whole clusters, its tables: System's),
 * and unseen, bytes the scan cannot explain, nonzero only past 2 % of
 * total (STORS_UNSEEN_MAX at most) so a scan that missed files shows
 * that rather than a big System */
#define STORS_UNSEEN_MAX	1000000000ULL
void storscan_split(const struct storscan *s, uint64_t total, uint64_t used,
		    uint64_t *overhead, uint64_t *unseen);

/* the games, biggest total (files + saves + states) first */
int storscan_ngames(const struct storscan *s);
const struct stors_game *storscan_game(const struct storscan *s, int i);

/* the capped list of a category: PHOTOS newest first, MUSIC, VIDEO,
 * BOOKS and OTHER biggest first; 0 for the other categories */
int storscan_nitems(const struct storscan *s, int cat);
const struct stors_item *storscan_item(const struct storscan *s, int cat, int i);

/* the card numbers, straight from statvfs, never cached */
int storscan_card(struct storscan *s, uint64_t *total, uint64_t *used,
		  uint64_t *freeb);

/* The clean-up actions. Both only ever look under the folders they name,
 * never follow a link and never cross to another device. dry_run reports
 * what would go without touching anything; otherwise the files are
 * removed and the bytes actually freed are reported.
 *
 * storscan_clear_cache(): RetroArch's cache and log folders (rebuildable);
 * never the thumbnails (no network to get them back, and they may be the
 * user's packs), saves, states, configs, playlists or remaps, and not the
 * frontend's own storage cache.
 *
 * storscan_delete_old_states(): in every game's save states, keeps the
 * newest `keep` and removes the older ones (RetroArch .state slots and
 * PCSX4All .sav states), a state's picture (.png) with it; files counts the
 * states, bytes their pictures too. 0 done, -1 partly (some files may be
 * gone, or there were more states than one go sorts out: the rest stays
 * for the next one), the dry run the same. */
int storscan_clear_cache(struct storscan *s, int dry_run,
			 struct stors_free *freed);
int storscan_delete_old_states(struct storscan *s, int keep, int dry_run,
			       struct stors_free *freed);

/* One game's save files (STORS_DEL_SAVES) and save states with their
 * pictures (STORS_DEL_STATES), found by the same rules the scan uses to
 * give them to the game. g is a game of this scan's result, start set by
 * the caller. Only what can be shown to be this game's goes: in a game
 * folder's saves those named as g->start (g->key when NULL), of its
 * .folders/ folder those directly in it or in the core's folder there, and
 * nothing another game saves under too, by the scan or by the card as it is
 * now; the rest is counted in kept.
 * 0 done, -1 partly or not at all. */
#define STORS_DEL_SAVES		1
#define STORS_DEL_STATES	2
/* with either: child mode's copies under saves-child/ instead (never
 * both trees in one call; without it saves-child/ is never touched, so a
 * game deleted with its saves keeps the child's) */
#define STORS_DEL_CHILD		4
/* the game is deleted too (before this call, or after its dry run): a
 * file of it that Games' delete leaves on the card is then a game of its
 * own, unless another sheet names it */
#define STORS_DEL_GONE		8
int storscan_delete_game_saves(struct storscan *s, const struct stors_game *g,
			       int what, int dry_run, struct stors_free *freed);

/* Child mode's files of one game (what the scan gave it as child_*):
 * its saves by name, then its states newest first, a state's picture
 * counted in the state. v holds max; the number found (all of them, even
 * past max: then only max are filled, which ones as the folder lists
 * them), -1 on error. An item whose path does not fit is cut (and never
 * deleted). */
struct stors_cfile {
	struct stors_item it;
	uint8_t state;		/* a save state, not a save */
};
int storscan_child_game_files(struct storscan *s, const struct stors_game *g,
			      struct stors_cfile *v, int max);
/* the game a file under saves-child/ belongs to by the scan's rules (its
 * folder and name): an index for storscan_game(), -1 none */
int storscan_child_game_of(const struct storscan *s, const char *rel);
/* every file under saves-child/ (saves, states, screenshots): removed
 * (or counted, dry_run), the folder itself kept, the folders under it
 * removed once empty (the launcher makes them again). A link is never
 * followed nor removed, a folder of another device never entered;
 * saves-child/ itself a link or no folder: -1, nothing touched. 0 done,
 * -1 partly. */
int storscan_delete_child_all(struct storscan *s, int dry_run,
			      struct stors_free *freed);

/* One file of a file category (STORS_PHOTOS, MUSIC, VIDEO, BOOKS, OTHER),
 * rel its path under /share as the item lists have it. Refused (-1,
 * nothing touched) unless rel is a plain relative path (no "." or ".."
 * part, no empty part, no backslash) inside that category's own folders
 * (Photos: screenshots/ and photos/; Other: a file directly on the card or
 * in a folder no category or the system owns; Saves: a file under
 * saves-child/ only, child mode's, never the parent's saves/ nor
 * saves-child/ itself), every folder on the way a real folder on the card
 * (a link is refused, not followed) and the file itself a regular file
 * there. A save state of Saves takes its picture (<state>.png) with it.
 * Games, BIOS and System are never deleted here. dry_run only checks and
 * counts. 0 done (freed: the file, its size), -1 refused or failed. */
int storscan_delete_item(struct storscan *s, int cat, const char *rel,
			 int dry_run, struct stors_free *freed);

#endif
