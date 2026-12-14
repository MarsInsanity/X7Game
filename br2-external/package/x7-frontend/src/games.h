// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * games - the data: systems from /usr/share/x7game/systems.txt (like
 * x7-browser), their display names and models, and the games of a system
 * in /share/roms/<folder>.
 */
#ifndef X7_GAMES_H
#define X7_GAMES_H

#include <stddef.h>
#include <stdint.h>

#include "gmeta.h"
#include "scene.h"

#define G_MAX_SYSTEMS	64
#define G_MAX_EMU	4
/* the entry key buffer: one file or folder name plus the path of a
 * sub-folder game; every caller that holds an entry uses this size so
 * no name is cut short on the way from the list to the writer */
#define G_ENTRY_MAX	288
#define ROMS		"/share/roms"

struct gsystem {
	char folder[32];
	char name[64];		/* display name: the name column of systems.txt */
	char emu[G_MAX_EMU][32];
	int nemu;
	int has_model;		/* <id>.x7s in the models directory */
	int ngames;		/* counted at start, kept */
};

struct ggame {
	char name[128];		/* display name */
	char file[512];		/* full path of the startable file */
	struct gmeta meta;	/* rating, year, genre, players, ...: goes
				   with the list (gmeta.h) */
	int label_missing;	/* the label file is missing or bad: do not
				   try again until the system is opened
				   again (games_label_forget()) */
	unsigned char port;	/* GPORT_*: a port of the Ports system
				   (ports.h) and what it is; 0 any other */
	unsigned char port_native;	/* a native port (else libretro) */
};

/* a port's state (ggame.port): it starts; it needs the user's game files
 * (A opens the "Needs game files" page); it is listed greyed and never
 * starts: not for this console, damaged */
enum { GPORT_NONE, GPORT_OK, GPORT_FILES, GPORT_ARCH, GPORT_BAD };

/* prefix every absolute path with $X7FE_ROOT in a headless build */
void path_of(char *dst, size_t n, const char *path);

/* the system of the rom folder <folder>, shown or not (while
 * games_init() counts, the one being counted too); NULL: none */
const struct gsystem *games_sys_folder(const char *folder);
int  games_init(void);			/* systems + game counts; 0 ok */
int  games_nshown(void);		/* systems with at least 1 game */
const struct gsystem *games_get(int i);	/* i-th shown system */
/* The order of a game list: the names that do not start with an ASCII
 * letter first (the '#' group of the letter jump), then A-Z, without
 * case; equal names by their file. <0, 0, >0 as strcmp(). Whoever finds a
 * game's place in a list again uses this, never a copy. games_name_cmp():
 * the same for two names alone (equal names: 0) */
int games_cmp(const struct ggame *a, const struct ggame *b);
int games_name_cmp(const char *a, const char *b);
/* the games of the i-th system, built on first call and kept */
const struct ggame *games_list(int i, int *n);
int  games_loaded(int i);		/* its list is in memory already */
int  games_share_ready(void);		/* /share/roms exists */
const char *games_share_problem(void);	/* x7-browser's warning, or NULL */

/* The model of the i-th shown system, loaded lazily the first time it is
 * shown and kept; NULL when the system has no (usable) model file. */
struct x7_system *games_model(int i);
/* Give memory back before a game is launched: free every loaded
 * model except the i-th shown system's, and every game list except the
 * i-th's. i < 0 frees everything. */
void games_models_free(int keep);
void games_lists_free(int keep);

/* Rename and delete write the data back. The entry key of a game is
 * its rom file name, or the sub-folder's name for a sub-folder game;
 * games_entry() gives it, the gamelist functions take the system
 * folder and the key. gamelist_set_name() also takes <rel>, the path
 * of the started file relative to the system folder, so it can edit the
 * element the reader shows; it reports 0 ok, -1 damaged or
 * not readable (the file is left alone), -2 out of memory, -3 the card
 * refused (the file is left alone), -4 the gamelist is too big to
 * edit; gamelist_remove_entry() reports 0 ok, -1 damaged, not
 * readable or refused, -2 out of memory, -4 too big to edit. */
int games_entry(int i, int g, char *dst, size_t n);
int gamelist_set_name(const char *folder, const char *entry,
		      const char *rel, const char *name);
int gamelist_remove_entry(const char *folder, const char *entry);
/* the index of the i-th shown system in the full system list (the
 * order of systems.txt): the caches that must not move when the shown
 * list changes are keyed by it. -1 when there is no such system. */
int games_sys_index(int i);
/* every system the card has, shown or not, in the order of systems.txt:
 * the Security page lists them all */
int games_total(void);
const struct gsystem *games_sys(int i);
/* the games of one system folder as the card holds them, with only
 * Customization's hiding and no child mode's rule: the Security page
 * needs the games child mode hides now, to allow them. The list is
 * malloc'd (the caller frees); the count comes back, or -1 out of
 * memory or the folder is not one of the card's systems */
int games_scan_folder(const char *folder, struct ggame **out);
/* the entry key of the game <g> of the system folder <folder> (the key
 * games_scan_folder() listed): its file name, or the sub-folder's name
 * for a sub-folder game. 0 ok, -1 the game is not under the folder */
int games_key_of(const char *folder, const struct ggame *g,
		 char *dst, size_t n);
/* Rename the game <g> of the i-th shown system: the gamelist gets the
 * new name (NULL or empty removes it and the file name shows), the
 * list is sorted again. The game's new place in its list; -1 bad
 * arguments or out of memory, -2 the gamelist is damaged or not
 * readable (not saved), -3 the card refused the write (nothing
 * changed), -4 the gamelist is too big to edit (not saved). */
int games_rename(int i, int g, const char *name);
/* Remove the game <g> of the i-th shown system for good: its file (or,
 * when it is the only game in its sub-folder, the sub-folder with its
 * contents; a sub-folder that holds several games loses only the
 * startable file the scan starts and its CD tracks), its label picture,
 * its gamelist entries; the system is recounted and the shown list
 * rebuilt (a display index from before is not valid when the system ran
 * out of games). 0 done, -1 the gamelist was damaged, not readable, too
 * big or would not write (the files are gone either way), -2 the game
 * itself could not be removed (nothing was removed), -3 the game is only
 * partly removed (some files may be gone; the system is recounted as
 * above, the gamelist and the label are left alone). */
int games_delete(int i, int g);
/* The whole delete a page runs: the game's files (games_delete()), its
 * own settings (unless only a part of it could go, kind 2), and the card's
 * colours, with the text the toast says. <kind> is games_delete_kind()
 * read before it went (the confirmation and the Storage page's counts
 * need it then); *msg receives one of the three delete texts, 160 bytes
 * (the name is kept short: the longest text adds 37 characters). The
 * shown indices may have moved: the page fixes its own selection after.
 * Returns 0, -1 or -3 as games_delete(), or -2 when nothing went (a game
 * that cannot be named; *msg says so). */
struct games_del {
	int i;			/* the i-th shown system */
	int g;			/* the game's place in its list */
	const char *name;	/* what the toast calls it */
	int kind;		/* games_delete_kind(), read before it goes */
	/* filled in: */
	int rc;
	char msg[160];
};
int games_delete_game(struct games_del *d);
/* What games_delete() will do with the game <g> of the i-th shown
 * system: 1 the whole sub-folder goes (it holds exactly one game), 0
 * the game's file alone goes (a plain rom, or one game of a folder that
 * holds several: its startable file and CD tracks), -1 the game cannot
 * be deleted (a link, a device, a folder nothing startable is found in,
 * or memory ran out). The delete confirmation uses it to say what will
 * really go. */
int games_delete_kind(int i, int g);
/* The bytes and files a delete of one game in a folder that holds
 * several takes (games_delete_kind() 2: the startable file and the CD
 * tracks it names that no other sheet keeps, not the folder's other
 * games): 1 and *bytes, *files filled; 0 when the game is not such a
 * partial case; -1 when it cannot be said. */
int games_delete_part_bytes(int i, int g, unsigned long long *bytes,
			    int *files);
/* Forget the list of the i-th system (it changed on the card); the
 * next games_list() builds it again. */
void games_reload(int i);

/* The cartridge labels (roms/<folder>/media/x7/<key>.x7l, RGB565).
 * games_label() returns the picture of the game from the cache, or NULL
 * when it is not cached (yet); *w, *h receive its size. games_label_load()
 * tries one file once: 1 when the label is in the cache afterwards,
 * 0 when the file is missing, bad or memory ran out (a missing or bad
 * file is then not tried again until games_label_forget()). */
const uint16_t *games_label(int i, int g, int *w, int *h);
int games_label_state(int i, int g);	/* 0 not loaded, 1 loaded,
					   2 missing or bad */
int games_label_load(int i, int g);
void games_label_free(void);		/* free the whole cache (before a
					   game is launched) */
void games_label_forget(int i);		/* forget the missing marks of the
					   i-th system (when it is opened
					   again) */
/* bumped whenever a picture is put in the cache: a label pointer that
 * compares equal to an earlier one may hold other pixels once this moved
 * (a freed slot's memory given to the next label) */
extern unsigned games_label_gen;
/* bumped whenever a games list is built or its order changes (a scan, a
 * rescan, the hide filter, a delete, a rename): what a list's rows look
 * like may differ though its array and length do not */
extern unsigned games_lists_gen;

#endif
