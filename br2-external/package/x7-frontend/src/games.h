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
#include "pathof.h"	/* path_of() */
#include "scene.h"

/* the systems, Ports included: systems.txt fills one less, so that Ports
 * always has its place. What is past either limit is named on stderr. */
#define G_MAX_SYSTEMS	96
#define G_MAX_EMU	8
/* Favorites is a system of the Games page that is not in systems.txt: its
 * own index lies past the card's systems and Ports, so the tables behind
 * the shown systems have one more slot than there are card systems. */
#define G_FAV		G_MAX_SYSTEMS
#define G_SLOTS		(G_MAX_SYSTEMS + 1)
#define G_SHOWN_MAX	(G_MAX_SYSTEMS + 2)
/* the most favourites the menu shows and the cache keeps (the gamelist
 * stays the truth; shortcut: more than this are not listed) */
#define G_FAV_MAX	2048
/* the entry key buffer: one file or folder name plus the path of a
 * sub-folder game; every caller that holds an entry uses this size so
 * no name is cut short on the way from the list to the writer */
#define G_ENTRY_MAX	288
#define ROMS		"/share/roms"
#define G_SYSTEMS_FILE	"/usr/share/x7game/systems.txt"
/* Folders that only sort games (a "category": it holds several games, or
 * games and folders) are looked into this deep below the system's folder,
 * and no further; games below the top level are kept up to G_NEST_MAX per
 * system (the Storage page's own cap on game rows, STORS_MAX_GAMES). The
 * top level has no cap, as before. An entry key longer than G_KEY_MAX is
 * never listed (x7-position and x7-hwmon take 255 bytes). */
#define G_MAX_DEPTH	4
#define G_NEST_MAX	8192
#define G_KEY_MAX	255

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
	char file[512];		/* full path of the startable file (a folder
				   entry: of the folder) */
	struct gmeta meta;	/* rating, year, genre, players, ...: goes
				   with the list (gmeta.h) */
	int label_missing;	/* the label file is missing or bad: do not
				   try again until the system is opened
				   again (games_label_forget()) */
	unsigned char port;	/* GPORT_*: a port of the Ports system
				   (ports.h) and what it is; 0 any other */
	unsigned char port_native;	/* a native port (else libretro) */
	unsigned char fav;	/* a favourite (gamelist.xml <favorite>) */
	unsigned char osys;	/* Favorites' entries: the real system's own
				   index in games.c's table */
	unsigned char fav_meta;	/* Favorites' entries: meta was filled from
				   the real game */
	/* Sub-folders (README of the ROM layout, docs/USER-GUIDE.md): the
	 * path of the file below the system's folder starts with the game's
	 * entry key (its first klen bytes: the file's own path, or its
	 * game folder's), after the category folders it sits in (the first
	 * plen bytes, "" at the top level: klen 0 there is the old rule, the
	 * first path component). dir: this is a category folder, not a game
	 * (nsub: the games below it) */
	unsigned char dir;
	unsigned short klen;
	unsigned short plen;
	int nsub;
	/* The file a top-level folder used to start (the scan before the
	 * sub-folders: one game per folder, its first .m3u, else .cue, .chd,
	 * .pbp, .iso, else its first file), in a folder that is a category
	 * now: lklen is the folder's name length, the key the game had ("Folder")
	 * is the first lklen bytes of its key, and what the user set for that key
	 * (settings, position, gamelist name, label) still counts for it. 0: any
	 * other game. */
	unsigned short lklen;
};

/* a port's state (ggame.port): it starts; it needs the user's game files
 * (A opens the "Needs game files" page); it is listed greyed and never
 * starts: not for this console, damaged */
enum { GPORT_NONE, GPORT_OK, GPORT_FILES, GPORT_ARCH, GPORT_BAD };

/* the system of the rom folder <folder>, shown or not (while
 * games_init() counts, the one being counted too); NULL: none */
const struct gsystem *games_sys_folder(const char *folder);
int  games_init(void);			/* systems + game counts; 0 ok */
/* How many games a system's folder shows (after what Customization hides),
 * and what that was counted from: with the same names (a sum over all of
 * them), the same files that can be a game and the same gamelist.xml (its
 * size and date) the number is the same, and the gamelist, by far the most
 * to read, need not be read again. gamecount.c keeps these from one start
 * to the next. */
struct gcount {
	int games;
	int files;
	uint32_t names;
	long long list_size, list_time;
};
/* The counts by a system's own index (games_sys()); Ports has the last
 * place, which systems.txt never fills. */
#define G_PORTS		(G_MAX_SYSTEMS - 1)
const char *games_count_folder(int i);	/* NULL: no system has it */
const struct gcount *games_count_get(int i);
/* Take a newer count. 0 the same number, 1 another one, 2 the system comes
 * or goes with it: games_counts_show() makes the shown systems anew then,
 * and an index of games_get() from before is not valid afterwards */
int  games_count_set(int i, const struct gcount *c);
void games_counts_show(void);
/* Count a system's folder on the card. was (may be NULL): an earlier count,
 * whose number is taken when nothing it came from has changed. 0 ok, -1 out
 * of memory */
int  games_tally(const char *folder, const struct gcount *was,
		 struct gcount *now);
extern unsigned games_counts_gen;	/* bumped when games.c counted */
/* The same as games_init() with counts from before, and no game folder
 * read. 0 ok; -1 one of the systems is not in there: games_init() is due */
struct gkept {
	int n;
	struct {
		char folder[32];
		struct gcount c;
	} s[G_MAX_SYSTEMS];
	struct {
		char folder[32];
		char entry[G_ENTRY_MAX];
		char name[128];
	} *fav;
	int nfav, favcap;
};
int  games_init_kept(const struct gkept *k);
/* Take freshly read counts and favourites from a cache into the running
 * menu (returns 2, as games_count_set() does for a system that came or
 * went); -1 when the file is incomplete or out of memory */
int  games_kept_take(const struct gkept *k);
int  games_nshown(void);		/* systems with at least 1 game */
const struct gsystem *games_get(int i);	/* i-th shown system */
/* the i-th shown system is the Favorites entry (always first when there
 * is a favourite to show) */
int  games_is_favorites(int i);
/* the shown system whose model and settings a game of the i-th shown
 * system belongs to: Favorites gives the game's own system, any other i
 * itself. -1 none. */
int  games_game_sys(int i, int g);
/* The real card system of the game g of shown system i (Favorites: its
 * own system, else i), and the game's entry key. 0 ok, -1 none. */
int  games_real(int i, int g, int *ri, char *entry, size_t n);
/* the game behind a Favorites entry: its real system's entry in that
 * system's list (read if needed), *ri the real system's shown index; NULL
 * when it is gone. The entry's meta is filled from it once and kept
 * (games_real_meta()). */
const struct ggame *games_real_game(int i, int g, int *ri);
const struct gmeta *games_real_meta(int i, int g);
/* Favourites as gamecount.c's file keeps them: its folder (a system's rom
 * folder), entry key and shown name. games_fav_clear frees them all;
 * games_fav_add adds one (0 ok, -1 out of memory or full);
 * games_fav_count / games_fav_get read them back. */
int  games_fav_clear(void);
int  games_fav_add(const char *folder, const char *entry, const char *name);
int  games_fav_count(const char *folder);
int  games_fav_get(const char *folder, int k, char *entry, size_t en,
		   char *name, size_t nn);
/* Add or remove the game g of shown system i as a favourite: the gamelist
 * is written first, then the list and Favorites follow. 0 ok, -1 bad
 * arguments or out of memory, -2 the gamelist is damaged or not readable
 * (not saved), -3 the card refused the write (nothing changed), -4 the
 * gamelist is too big to edit (not saved). */
int  games_fav_set(int i, int g, int on);
/* The order of a game list: the names that do not start with an ASCII
 * letter first (the '#' group of the letter jump), then A-Z, without
 * case; equal names by their file. <0, 0, >0 as strcmp(). Whoever finds a
 * game's place in a list again uses this, never a copy. games_name_cmp():
 * the same for two names alone (equal names: 0) */
int games_cmp(const struct ggame *a, const struct ggame *b);
int games_name_cmp(const char *a, const char *b);
/* the games of the i-th system, built on first call and kept */
const struct ggame *games_list(int i, int *n);
/* Folders that sort games. games_list() is the list of the folder that is
 * open in the system (the top level until games_dir_open()): its category
 * folders first (entries with dir set, never started), then its games, each
 * group in games_cmp() order; a folder with no game below it (after what
 * Customization and child mode hide) is not listed. A folder is ONE GAME
 * (never a category, whatever it holds besides) when it has exactly one
 * game: one file that no index names, or one index (.cue, .gdi, .ccd, .m3u)
 * with the files it names - and no other file, no folder with a game
 * in it. Everything else is a category. */
int  games_is_dir(int i, int g);	/* the g-th entry is a folder */
/* open the folder entry g of the i-th system's list (the list becomes the
 * folder's; 0 ok, -1 not a folder) */
int  games_dir_open(int i, int g);
/* back up one folder: the index, in the new list, of the folder just left
 * (so the cursor goes back to it); -1 when the top level is open */
int  games_dir_up(int i);
/* the open folder: 0 at the top level, else how many folders deep */
int  games_dir_depth(int i);
/* its path below the system's folder ("" at the top level, else
 * "Category/Sub") */
const char *games_dir_path(int i);
/* the top level is open again (a system opened from Home) */
void games_dir_top(int i);
/* open the folder of that path (as games_dir_path() gave it): a page that
 * changed the open folder puts it back; one that is gone opens the nearest
 * folder above it that still holds games */
void games_dir_goto(int i, const char *dir);
/* every game of the system, in all its folders, sorted by name (the search):
 * no folder entries, no favourites first. A game's index here is not its
 * index in games_list() */
const struct ggame *games_all(int i, int *n);
/* open the folder that holds the game <file> (a path as ggame.file has
 * it): games_list() is that folder's list afterwards; the game's index in
 * it, -1 when it is not on the card */
int  games_reveal(int i, const char *file);
/* the same by the game's entry key (games_entry()) */
/* (a key a folder had when it was one game finds the file the old scan
 * started: games_legacy_entry()) */
int  games_find(int i, const char *key);
/* the same without that: the key must be a game's own */
int  games_find_exact(int i, const char *key);
/* The folder entry g of the open folder: its first (up to) three games, in
 * the list's order: the games directly in it, then, when it has fewer, the
 * games of its sub-folders in their list order, folder after folder. Sub-
 * folders are looked into only for what is missing; a folder is never one
 * of the three. Pointers into the system's whole list (valid until the list
 * is made again); returns how many (0..3). */
int  games_folder_games(int i, int g, const struct ggame *out[3]);
/* The pictures (labels) of those games, on their media in the folder
 * model's pocket: px[k] is the box art of the k-th game (w x h RGB565) or
 * NULL (none on the card, none read yet); n the games it has; more:
 * pictures still to be read, one is read each call (call again next
 * frame). The arrays belong to the cache (four folders are kept); valid
 * until the next call for another folder. */
struct gpreview {
	const uint16_t *px[3];
	int w[3], h[3];
	int n, more;
};
void games_folder_preview(int i, int g, struct gpreview *pv);
/* The folder model (assets/models/folder/folder.json, packed as
 * folder/folder.x7f), loaded the first time and kept; NULL when the image
 * has none (the list then draws a plain entry with a picture of a folder
 * of its own). */
struct x7_folder;
struct x7_folder *games_folder(void);
int  games_loaded(int i);		/* its list is in memory already */
/* The list of the i-th system with only the game <key> in it, found by its
 * path: the start that goes straight back into a game needs no other, and
 * reading a folder of thousands of games and its gamelist takes seconds. Its
 * place in the list (as games_find()), or -1: take games_find(), which reads
 * the system (its list is there already, child mode, a port, a key that is no
 * game's own path). No page may show this list: games_only_end() drops it (1:
 * there was one), and the next games_list() reads the system */
int  games_only(int i, const char *key);
int  games_only_end(void);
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
/* The key the game <g> of the i-th shown system had when its folder was
 * ONE game (the folder's name; ggame.lklen), 0 and *dst filled, or -1 when
 * it has none. What the user set for that key before the folder became a
 * category (its settings, a saved position, a gamelist name, a label) keeps
 * counting for the game that folder used to start: a lookup of the new key
 * that finds nothing asks for this one (never a rewrite of what is on the
 * card). */
int games_legacy_entry(int i, int g, char *dst, size_t n);
/* the same for the game of the system folder <folder> with the entry key
 * <entry> (a list of that system is in memory: the game is being started
 * or shown), for the files that are keyed by names alone (positions) */
int games_legacy_key(const char *folder, const char *entry, char *dst,
		     size_t n);
/* settings_get_own() of a game, then of its legacy key (games_legacy_entry) */
const char *games_setting_own(int i, int g, const char *key);
/* settings_set() of a game's own line; a removal (val NULL) takes the line of
 * its legacy key too. 0 saved */
int games_setting_set(int i, int g, const char *key, const char *val);
/* A new frame is drawn: the folder pictures asked for from now on are the
 * frame's, and are not given up to another folder of the same frame */
void games_labels_frame(void);
int gamelist_set_name(const char *folder, const char *entry,
		      const char *rel, const char *name);
int gamelist_set_favorite(const char *folder, const char *entry,
			  const char *rel, const char *name, int on,
			  const char *old);
int gamelist_remove_entry(const char *folder, const char *entry);
/* the same for the element of exactly this path (nothing inside it) */
int gamelist_remove_exact(const char *folder, const char *entry);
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
/* the same without Customization's hiding: every game the folder holds */
int games_scan_all(const char *folder, struct ggame **out);
/* the same scan for a diagnostic of any folder, even one the menu does not know.
 * count includes depth cuts; depth_cut is those cuts on their own. nest_skip
 * names the entries cut by the nested-game cap. */
struct gscan_diag {
	int count;
	int depth_cut;
	void (*nest_skip)(const char *rel, const char *name, void *ctx);
	void *ctx;
};
int games_scan_unfiltered(const char *folder, struct ggame **out,
			  struct gscan_diag *diag);
int games_emu_there(const char *emu);
/* the raw-name rules the scan uses, for the Developer Options inspector */
enum {
	G_RAW_DOTFILE = 1u << 0, G_RAW_GAMELIST = 1u << 1,
	G_RAW_SAVE = 1u << 2, G_RAW_EXTENSION = 1u << 3,
	G_RAW_DATA = 1u << 4, G_RAW_MEDIA = 1u << 5,
	G_RAW_NAME_LONG = 1u << 6, G_RAW_TRACK = 1u << 7,
	G_RAW_SIDECAR = 1u << 8, G_RAW_IMAGE = 1u << 9,
};
unsigned games_raw_flags(const char *folder, const char *name, int is_dir);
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
 * for a game that is a folder of its own, the sub-folder with its
 * contents; a game in a folder that sorts games loses only its own files:
 * the file and what its index names), its label picture, its gamelist
 * entries; the system is recounted and the shown list
 * rebuilt (a display index from before is not valid when the system ran
 * out of games). 0 done, -1 the gamelist was damaged, not readable, too
 * big or would not write (the files are gone either way), -2 the game
 * itself could not be removed (nothing was removed), -3 the game is only
 * partly removed (some files may be gone; the system is recounted as
 * above, the gamelist and the label are left alone). */
int games_delete(int i, int g);
/* The whole delete a page runs: the game's files (games_delete()), its
 * own settings (unless only a part of it could go), and the card's
 * colours, with the text the toast says; *msg receives one of the three
 * delete texts, 160 bytes (the name is kept short: the longest text adds
 * 37 characters). The shown indices may have moved: the page fixes its own
 * selection after. Returns 0, -1 or -3 as games_delete(), or -2 when
 * nothing went (a game that cannot be named; *msg says so). */
struct games_del {
	int i;			/* the i-th shown system */
	int g;			/* the game's place in its list */
	const char *name;	/* what the toast calls it */
	/* filled in: */
	int rc;
	char msg[160];
	uint64_t freed;		/* what the removed files held */
};
int games_delete_game(struct games_del *d);
/* What games_delete() will do with the game <g> of the i-th shown
 * system: 1 the whole sub-folder goes (the game is a folder of its own),
 * 0 the game's file alone goes (a plain rom, or a game in a folder that
 * sorts games: its own file and what its index names), -1 the game cannot
 * be deleted (a link, a device, a folder entry (a category), or memory ran
 * out). The delete confirmation uses it to say what will really go. */
int games_delete_kind(int i, int g);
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
