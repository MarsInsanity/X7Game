// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * storscan - see storscan.h.
 *
 * Everything is under /share (X7DATA, exFAT). The categories are the
 * folders the emulators and the frontend already use:
 *
 *   Games    roms/                 (the whole tree, media included)
 *   Saves    saves/                (save files and save states)
 *   Photos   screenshots/ photos/
 *   Music    music/
 *   Video    videos/
 *   Books    books/
 *   BIOS     bios/
 *   System   system/               (settings, configs, logs, caches)
 *   Other    everything else on the card, root files included
 *
 * A file is counted once, in the category of the folder it is in, the
 * moment the walk meets it. The category totals never depend on which
 * game a file is given to: that is a best effort on top, and what it
 * cannot place is kept as the Games bytes of no game (unmatched), so the
 * games' rows and that remainder always add up to Games. The card's
 * total, used and free come from statvfs, not from the sums: the file
 * system's own overhead is part of those numbers. What the walked files
 * and folders really take (whole clusters) is summed apart, so the page
 * can tell that overhead from bytes the scan never saw.
 *
 * The scan is a stack of directories, never a recursive call and never
 * a follow of a link or a crossing into another device. One directory
 * entry costs one lstat; the caller's budget is checked after each one,
 * so a slow card can make a single step slow but never a whole walk. The
 * stack, the sheet bookkeeping and the games list grow as the card needs,
 * each within a fixed bound; a folder or file the scan has to leave out
 * (unreadable, too deep, a bound reached) is counted in skipped.
 *
 * RetroArch (retroarch-fixed.cfg) puts saves and states in
 * /share/saves, sorted by content directory name and by the core's own
 * name (the user can turn that one off in RetroArch's menu):
 *   saves/<rom folder>/<core's name>/<game>.srm
 *   saves/<rom folder>/<core's name>/<game>.state, .state1 ... (and
 *   .state.png)
 * A game kept in its own folder (a multi-disc .m3u, for example) has
 * its content directory named after that folder, so its saves are in
 * saves/<game folder>/ (and since v0.5.0-rc2 in saves/.folders/<system>/
 * <game folder>/), again in the folder with the core's name.
 * PCSX4All uses:
 *   saves/psx/memcards/<game id>.1.mcr, .2.mcr (or a shared mcdNNN.mcr)
 *   saves/psx/states/<game id>.<slot>.sav
 * The <game id> is the disc's executable id (SLUS01234), which cannot
 * be read without opening the disc; when it happens to match a game's
 * content name the state is shown under that game, otherwise it still
 * counts in Saves but has no game row. RetroArch's names always match.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include "storscan.h"

#define CACHE_NAME	"system/x7-storage.cache"
/* 2: a state's picture is no longer counted as a state; 3: the strict
 * state names, the child-mode saves; 4: every folder walked (a cache of
 * 3 can miss whole system folders), the unmatched, allocated and skipped
 * numbers; 5: the card's used bytes in the header, whole save keys up
 * to STORS_KEY_MAX (a cache of 4 has keys cut at 63 bytes); 6: a list
 * item says when its path was cut (such an item is never deleted); 7: a
 * game's child-mode saves and states; 8: the saves of a game in a folder
 * of its system's (saves/.folders/) are its folder's; 9: those a system's
 * second emulators keep (saves/.cores/) are the game's */
#define CACHE_VERSION	9u
/* a file name and its NUL: a name is at most 255 bytes, so a key made
 * from one in a buffer of this size is never cut */
#define NAME_BUF	256
/* the changed check's slack on the card's used bytes: the cache file's
 * own size is added (writing it moves used after the scan) */
#define USED_SLACK	(8ULL << 20)
#define CACHE_HDR_SIZE	80u
#define CACHE_MAGIC	"X7STOR1"

/* a path under the root: Linux's own limit, so a path the walk cannot
 * hold is one no call could open anyway */
#define STORS_REL_MAX	4096
#define STORS_ABS_MAX	(256 + 1 + STORS_REL_MAX)
/* the walker never follows a link, so only a bind mount could loop;
 * the depth bound ends that, and is far deeper than any real tree */
#define STORS_MAX_DEPTH	128
/* directories waiting to be read, and the bytes of their paths */
#define STORS_MAX_DIRS	65536
#define STORS_DIRPOOL_MAX	(8u << 20)
/* names claimed by a CD sheet in the system folder being read, track
 * files met before the sheet that names them, and the bytes of their
 * names: room for a few ten thousand tracks in one folder */
#define STORS_MAX_CLAIM	65536
#define STORS_MAX_PENDING 65536
#define STORS_NAMEPOOL_MAX	(8u << 20)
/* save states collected for "delete old" in one go */
#define STORS_MAX_STATES	2048
/* the (save folder, content name) lookup for the save pass: at least
 * twice the games, so a probe always meets an empty slot */
#define STORS_KHASH	16384
#if STORS_KHASH < 2 * STORS_MAX_GAMES
#error "STORS_KHASH must be at least twice STORS_MAX_GAMES"
#endif
/* the games list starts this big and doubles up to STORS_MAX_GAMES */
#define STORS_GAMES0	256

/* a save state or a save file in the delete-old list */
struct st_state {
	char path[192];
	char grp[448];	/* its folder (< 192) / its key (< 256) */
	uint64_t bytes;
	int64_t mtime;
};

struct stors_watch {
	char path[192];
	int64_t mtime;
};

/* one scan result: what the page shows, and what a cache holds */
struct stors_result {
	struct stors_cat cats[STORS_CATS];
	uint64_t saves_bytes;	/* within STORS_SAVES */
	uint64_t states_bytes;
	uint64_t child_bytes;	/* within STORS_SAVES: saves-child/ */
	uint32_t child_files;
	uint64_t card_total;	/* statvfs total when scanned */
	uint64_t card_used;	/* statvfs used when the walk ended (for the
				   changed check; not part of the hash) */
	uint64_t unmatched;	/* within STORS_GAMES: given to no game */
	uint64_t alloc;		/* what the walked files and folders take
				   on the card, whole clusters */
	uint32_t skipped;	/* folders and files left out */

	struct stors_game *games;
	int ngames;
	int gcap;

	/* the capped lists: PHOTOS, MUSIC, VIDEO, BOOKS, OTHER */
	struct stors_item *list[STORS_CATS];
	int nlist[STORS_CATS];

	struct stors_watch watch[STORS_MAX_WATCH];
	int nwatch;

	uint64_t hash;
};

/* a directory waiting on the stack; its path is in the stack's own
 * string pool, which grows and shrinks with the stack (last in, first
 * out), so a path costs its length and nothing more */
struct stors_dir {
	uint32_t rel;		/* offset of the path in dpool */
	uint32_t depth;
	int32_t game;		/* -1, or the game whose folder this is */
	uint8_t cat;
	uint8_t level;
};

/* the names are offsets in the system folder's name pool */
struct stors_claim {
	uint32_t name;
	int32_t game;
};

struct stors_pending {
	uint32_t name;
	uint64_t bytes;
};

enum {
	LV_CAT = 0,		/* a category root: its entries are files
				   or system folders */
	LV_SYS,			/* roms/<system>: entries are game files or
				   one game folder */
	LV_GAME,		/* inside a game folder: sum everything */
	LV_PLAIN		/* part of Games but not a game: media/,
				   hidden folders */
};

struct twins;

struct storscan {
	char root[256];
	char cache[320];
	dev_t root_dev;
	int have_root;

	struct stors_result view;
	int view_valid;
	struct stors_result work;
	int have_work;

	int scanning;
	int phase;
	int phase_started;
	int progress;
	int dirs_seen, dirs_done;	/* this category's folders */
	unsigned entries;		/* walked, for the progress */
	uint64_t used0;			/* statvfs used at the start */
	int changed;

	/* the cache is written a record at a time, from the frame loop,
	 * so a slow card never stalls a whole frame at the end */
	int saving;
	int save_phase;
	int save_i;
	int save_j;
	FILE *cf;
	char save_tmp[360];

	/* the walker */
	struct stors_dir *stack;
	int sp, cstack;
	char *dpool;
	size_t dlen, dcap;
	DIR *dir;
	char cur_rel[STORS_REL_MAX];
	int cur_depth;
	int cur_cat;
	int cur_level;
	int cur_game;
	char cur_sys[24];
	/* one entry's paths, kept here rather than on the stack */
	char wrel[STORS_REL_MAX];
	char wabs[STORS_ABS_MAX];

	/* the CD sheet bookkeeping of the system folder being read */
	char *names;
	size_t nnames, cnames;
	struct stors_claim *claim;
	int nclaim, cclaim;
	int32_t *chash;		/* claim index by lowercase name, -1 empty */
	uint32_t chcap;
	struct stors_pending *pending;
	int npend, cpend;
	int saw_sheet;
	int named_only;		/* claim_sheet(): no guessed tracks */
	int removed_only;	/* claim_sheet(): only what Games' delete takes */
	/* while a delete runs: what the card says of the game */
	const struct twins *twins;

	/* (save folder, content name) -> game, for the save pass */
	int32_t khash[STORS_KHASH];
	/* (system, folder) -> the game of that folder of roms/<system>, for
	 * the saves under saves/.folders/ (nested_of()) */
	int32_t fhash[STORS_KHASH];

	int dropped_games;
};

/* ------------------------------------------------------------ helpers */

/* every folder the card owns, for telling Other from a category;
 * photos/ is a second Photos root but not a category of its own */
static const char *const known_dirs[] = {
	"roms", "saves", "saves-child", "screenshots", "photos", "music",
	"videos",
	"books", "bios", "system", NULL
};

/* the five categories that show a file list */
static const int list_cats[] = {
	STORS_PHOTOS, STORS_MUSIC, STORS_VIDEO, STORS_BOOKS, STORS_OTHER,
};

static uint64_t now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* directory stamps need nanoseconds: two saves can land in one second,
 * and the cheap check must see the second one */
static int64_t stamp_ns(const struct stat *st)
{
	return (int64_t)st->st_mtim.tv_sec * 1000000000LL +
	       (int64_t)st->st_mtim.tv_nsec;
}

static void copy_str(char *dst, size_t n, const char *src)
{
	size_t l = strlen(src);

	if (l >= n)
		l = n - 1;
	memcpy(dst, src, l);
	dst[l] = 0;
}

static void lower_str(char *dst, size_t n, const char *src)
{
	size_t i;

	for (i = 0; i + 1 < n && src[i]; i++)
		dst[i] = (char)(src[i] >= 'A' && src[i] <= 'Z' ?
				src[i] + 'a' - 'A' : src[i]);
	dst[i] = 0;
}

static const char *base_name(const char *path)
{
	const char *p = strrchr(path, '/');

	return p ? p + 1 : path;
}

/* the path on the card of rel; -1 when it does not fit (the caller then
 * leaves the file alone rather than touch a cut, other path) */
static int rel_join(char *dst, size_t n, const char *dir, const char *name)
{
	size_t ld = dir ? strlen(dir) : 0, ln = strlen(name);

	if (ld + (ld ? 1 : 0) + ln >= n) {
		if (n)
			dst[0] = 0;
		return -1;
	}
	if (ld) {
		memcpy(dst, dir, ld);
		dst[ld++] = '/';
	}
	memcpy(dst + ld, name, ln + 1);
	return 0;
}

static int abs_of(const struct storscan *s, const char *rel, char *dst,
		  size_t n)
{
	if (rel && rel[0])
		return rel_join(dst, n, s->root, rel);
	return rel_join(dst, n, NULL, s->root);
}

/* make room for need elements in *p (capacity *cap), doubling, never past
 * max; -1 when the bound is reached or memory ran out (the old array is
 * kept either way) */
static int grow(void **p, int *cap, size_t elem, int need, int first,
		int max)
{
	void *q;
	int n = *cap;

	if (need <= n)
		return 0;
	if (need > max)
		return -1;
	if (n < first)
		n = first;
	while (n < need)
		n = n > max / 2 ? max : n * 2;
	q = realloc(*p, (size_t)n * elem);
	if (!q)
		return -1;
	*p = q;
	*cap = n;
	return 0;
}

/* the same for a byte pool */
static int grow_pool(char **p, size_t *cap, size_t need, size_t first,
		     size_t max)
{
	char *q;
	size_t n = *cap;

	if (need <= n)
		return 0;
	if (need > max)
		return -1;
	if (n < first)
		n = first;
	while (n < need)
		n = n > max / 2 ? max : n * 2;
	q = realloc(*p, n);
	if (!q)
		return -1;
	*p = q;
	*cap = n;
	return 0;
}

/* what a file or folder takes on the card: whole clusters, or its size
 * when the file system says less (a sparse file on a test PC) */
static uint64_t alloc_of(const struct stat *st)
{
	uint64_t a = (uint64_t)st->st_blocks * 512u;
	uint64_t z = st->st_size > 0 ? (uint64_t)st->st_size : 0;

	return a > z ? a : z;
}

static int ext_is(const char *name, const char *ext)
{
	const char *dot = strrchr(name, '.');

	return dot && !strcasecmp(dot + 1, ext);
}

static int ext_in(const char *name, const char *const *v)
{
	int i;

	for (i = 0; v[i]; i++)
		if (ext_is(name, v[i]))
			return 1;
	return 0;
}

static int is_track(const char *name)
{
	static const char *const v[] = {
		"bin", "img", "sub", "sbi", "wav", "mp3", "ogg", "raw",
		NULL
	};

	return ext_in(name, v);
}

static int is_sheet(const char *name)
{
	static const char *const v[] = { "cue", "gdi", "ccd", "m3u", NULL };

	return ext_in(name, v);
}

/* files in a rom folder that are notes, pictures, stray saves or copies of
 * gamelist.xml (.bak, .old), never a game (the same kinds games.c hides) */
static int not_a_game(const char *name)
{
	static const char *const v[] = {
		"txt", "nfo", "xml", "json", "jpg", "jpeg", "png", "gif",
		"bmp", "pdf", "htm", "html", "srm", "sav", "cfg", "ini",
		"db", "lpl", "mcr", "mcd", "mc", "eep", "fla", "rtc",
		"auto", "sta", NULL
	};
	const char *dot;

	if (name[0] == '.' || !strncasecmp(name, "gamelist.", 9))
		return 1;
	if (ext_in(name, v))
		return 1;
	dot = strrchr(name, '.');
	return dot && !strncasecmp(dot + 1, "state", 5) &&
	       !dot[6 + strspn(dot + 6, "0123456789")];
}

/* but these are, in their own system's folder (games.c's md_roms()): a
 * PICO-8 cart that is a picture, a PocketStation program in a card image */
static int a_game_there(const char *name, const char *sys)
{
	size_t n = strlen(name);

	if (!strcasecmp(sys, "pico8"))
		return n > 7 && !strcasecmp(name + n - 7, ".p8.png");
	return !strcasecmp(sys, "pocketstation") && ext_is(name, "mcd");
}

/* which startable file names a multi-disc game: the same order
 * games.c uses, so the key is the one RetroArch sees as the content */
static int startable_prio(const char *name)
{
	if (ext_is(name, "m3u"))
		return 5;
	if (ext_is(name, "cue") || ext_is(name, "gdi") ||
	    ext_is(name, "ccd"))
		return 4;
	if (ext_is(name, "chd") || ext_is(name, "pbp"))
		return 3;
	if (ext_is(name, "iso"))
		return 2;
	return 0;
}

/* the file name without its last extension */
static void stem_of(char *dst, size_t n, const char *name)
{
	const char *dot = strrchr(name, '.');
	size_t l = dot && dot != name ? (size_t)(dot - name) : strlen(name);

	if (l >= n)
		l = n - 1;
	memcpy(dst, name, l);
	dst[l] = 0;
}

/* the shown name: no extension, no trailing (...) / [...] tags, no
 * trailing spaces (the same shape games.c shows); the file name when nothing
 * is left */
static void display_name(char *dst, size_t n, const char *name)
{
	char buf[128];
	size_t len;
	int changed = 1;

	stem_of(buf, sizeof(buf), name);
	len = strlen(buf);
	/* a PICO-8 cart picture: both extensions off (games.c) */
	if (len > 3 && !strcasecmp(name + len, ".png") &&
	    !strcasecmp(buf + len - 3, ".p8"))
		buf[len -= 3] = 0;
	while (changed) {
		changed = 0;
		while (len && buf[len - 1] == ' ')
			buf[--len] = 0;
		if (len && (buf[len - 1] == ')' || buf[len - 1] == ']')) {
			char open = buf[len - 1] == ')' ? '(' : '[';
			size_t i;

			for (i = len - 1; i-- > 0; ) {
				if (buf[i] == open) {
					len = i;
					changed = 1;
					break;
				}
			}
		}
	}
	buf[len] = 0;
	copy_str(dst, n, len ? buf : name);
}

/* ---------------------------------------------------------- the result */

static void result_free(struct stors_result *r)
{
	int i;

	free(r->games);
	r->games = NULL;
	r->ngames = 0;
	for (i = 0; i < STORS_CATS; i++) {
		free(r->list[i]);
		r->list[i] = NULL;
		r->nlist[i] = 0;
	}
	memset(r, 0, sizeof(*r));
}

static int result_alloc(struct stors_result *r)
{
	int i;

	memset(r, 0, sizeof(*r));
	r->games = calloc(STORS_GAMES0, sizeof(*r->games));
	if (!r->games)
		return -1;
	r->gcap = STORS_GAMES0;
	for (i = 0; i < (int)(sizeof(list_cats) / sizeof(list_cats[0])); i++) {
		int c = list_cats[i];

		r->list[c] = calloc(STORS_MAX_ITEMS, sizeof(*r->list[c]));
		if (!r->list[c]) {
			result_free(r);
			return -1;
		}
	}
	return 0;
}

static void result_clear(struct stors_result *r)
{
	int i;

	memset(r->cats, 0, sizeof(r->cats));
	r->saves_bytes = 0;
	r->states_bytes = 0;
	r->child_bytes = 0;
	r->child_files = 0;
	r->card_total = 0;
	r->card_used = 0;
	r->unmatched = 0;
	r->alloc = 0;
	r->skipped = 0;
	r->ngames = 0;
	for (i = 0; i < STORS_CATS; i++)
		r->nlist[i] = 0;
	r->nwatch = 0;
	r->hash = 0;
}

static void cat_add(struct stors_result *r, int cat, uint64_t bytes)
{
	r->cats[cat].bytes += bytes;
	r->cats[cat].files++;
}

static void item_add(struct stors_result *r, int cat, const char *rel,
		     uint64_t bytes, int64_t mtime)
{
	struct stors_item *v = r->list[cat];
	int n = r->nlist[cat];
	int i, worst = 0;

	if (!v)
		return;
	if (n < STORS_MAX_ITEMS) {
		copy_str(v[n].path, sizeof(v[n].path), rel);
		v[n].cut = strlen(rel) >= sizeof(v[n].path);
		v[n].bytes = bytes;
		v[n].mtime = mtime;
		r->nlist[cat] = n + 1;
		return;
	}
	/* keep the biggest (photos: the newest) without a second array */
	for (i = 1; i < n; i++) {
		if (cat == STORS_PHOTOS) {
			if (v[i].mtime < v[worst].mtime)
				worst = i;
		} else if (v[i].bytes < v[worst].bytes) {
			worst = i;
		}
	}
	if (cat == STORS_PHOTOS) {
		if (mtime <= v[worst].mtime)
			return;
	} else if (bytes <= v[worst].bytes) {
		return;
	}
	copy_str(v[worst].path, sizeof(v[worst].path), rel);
	v[worst].cut = strlen(rel) >= sizeof(v[worst].path);
	v[worst].bytes = bytes;
	v[worst].mtime = mtime;
}

static void watch_add(struct stors_result *r, const char *rel, int64_t mtime)
{
	int i;

	/* the storage cache itself lives in system/: writing it moves the
	 * folder's stamp and would make every visit look changed; and
	 * RetroArch writes its config and logs under system/ after every
	 * game (the used bytes still notice a real change there) */
	if (!strcmp(rel, "system") || !strncmp(rel, "system/", 7))
		return;
	if (r->nwatch >= STORS_MAX_WATCH)
		return;
	for (i = 0; i < r->nwatch; i++)
		if (!strcmp(r->watch[i].path, rel)) {
			r->watch[i].mtime = mtime;
			return;
		}
	copy_str(r->watch[r->nwatch].path, sizeof(r->watch[0].path), rel);
	r->watch[r->nwatch].mtime = mtime;
	r->nwatch++;
}

/* --------------------------------------------------------- the games */

/* a save folder or content name into a game's field, lowercase: whole or
 * not at all (a cut name could be another game's whole one) */
static void set_key(char dst[STORS_KEY_MAX], const char *src)
{
	if (strlen(src) >= STORS_KEY_MAX)
		dst[0] = 0;
	else
		lower_str(dst, STORS_KEY_MAX, src);
}

static int game_new(struct storscan *s, const char *name, const char *rel,
		    const char *savedir, const char *key, int prio)
{
	struct stors_result *r = &s->work;
	struct stors_game *g;

	if (grow((void **)&r->games, &r->gcap, sizeof(*r->games),
		 r->ngames + 1, STORS_GAMES0, STORS_MAX_GAMES)) {
		/* no row, but its bytes still count (unmatched) */
		s->dropped_games++;
		return -1;
	}
	g = &r->games[r->ngames];
	memset(g, 0, sizeof(*g));
	copy_str(g->sys, sizeof(g->sys), s->cur_sys);
	display_name(g->name, sizeof(g->name), name);
	copy_str(g->file, sizeof(g->file), rel);
	set_key(g->savedir, savedir);
	set_key(g->key, key);
	g->key_prio = (uint8_t)prio;
	return r->ngames++;
}

/* a Games file's bytes to its game, or to no game when there is none:
 * either way they are counted exactly once */
static void game_add(struct storscan *s, int game, uint64_t bytes)
{
	if (game >= 0 && game < s->work.ngames)
		s->work.games[game].game_bytes += bytes;
	else
		s->work.unmatched += bytes;
}

/* ------------------------------------------------- the sheet bookkeeping */

static void claim_reset(struct storscan *s)
{
	s->nclaim = 0;
	s->npend = 0;
	s->nnames = 0;
	s->saw_sheet = 0;
	if (s->chash)
		memset(s->chash, 0xff, s->chcap * sizeof(*s->chash));
}

/* the walk is over (or stopped): its bookkeeping goes back to the heap,
 * so the frontend holds none of it between scans */
static void walk_free(struct storscan *s)
{
	free(s->stack);
	s->stack = NULL;
	s->sp = s->cstack = 0;
	free(s->dpool);
	s->dpool = NULL;
	s->dlen = s->dcap = 0;
	free(s->names);
	s->names = NULL;
	s->nnames = s->cnames = 0;
	free(s->claim);
	s->claim = NULL;
	s->nclaim = s->cclaim = 0;
	free(s->chash);
	s->chash = NULL;
	s->chcap = 0;
	free(s->pending);
	s->pending = NULL;
	s->npend = s->cpend = 0;
}

/* a name into the system folder's pool: its offset, or -1 */
static int64_t name_put(struct storscan *s, const char *name)
{
	size_t l = strlen(name) + 1;
	size_t at = s->nnames;

	if (grow_pool(&s->names, &s->cnames, at + l, 4096,
		      STORS_NAMEPOOL_MAX))
		return -1;
	memcpy(s->names + at, name, l);
	s->nnames += l;
	return (int64_t)at;
}

/* sheets and file systems do not agree on case: the lookup ignores it */
static uint32_t ci_hash(const char *p)
{
	uint32_t h = 2166136261u;

	for (; *p; p++) {
		unsigned char c = (unsigned char)*p;

		if (c >= 'A' && c <= 'Z')
			c = (unsigned char)(c + 'a' - 'A');
		h = (h ^ c) * 16777619u;
	}
	return h;
}

static int claim_find(const struct storscan *s, const char *name)
{
	uint32_t h;

	if (!s->chcap)
		return -1;
	h = ci_hash(name) & (s->chcap - 1);
	while (s->chash[h] >= 0) {
		const struct stors_claim *c = &s->claim[s->chash[h]];

		if (!strcasecmp(s->names + c->name, name))
			return s->chash[h];
		h = (h + 1) & (s->chcap - 1);
	}
	return -1;
}

/* the table is kept at most half full: a probe always ends */
static int chash_fit(struct storscan *s, int n)
{
	uint32_t cap = s->chcap ? s->chcap : 256;
	int32_t *t;
	int i;

	while ((uint64_t)n * 2 > cap)
		cap *= 2;
	if (cap == s->chcap)
		return 0;
	t = malloc(cap * sizeof(*t));
	if (!t)
		return -1;
	memset(t, 0xff, cap * sizeof(*t));
	for (i = 0; i < s->nclaim; i++) {
		uint32_t h = ci_hash(s->names + s->claim[i].name) & (cap - 1);

		while (t[h] >= 0)
			h = (h + 1) & (cap - 1);
		t[h] = i;
	}
	free(s->chash);
	s->chash = t;
	s->chcap = cap;
	return 0;
}

/* a sheet's name or line without what some PC editors put in front of it:
 * a byte order mark, the current folder's "./" or ".\" (games.c's) */
static char *bare(char *p)
{
	if (!strncmp(p, "\xef\xbb\xbf", 3))
		p += 3;
	while (p[0] == '.' && (p[1] == '/' || p[1] == '\\'))
		p += 2;
	return p;
}

/* a name a sheet gives to game; when a bound is reached the name is not
 * kept, and the file is then counted as a game's of its own or of no
 * game, never lost */
static void claim_add(struct storscan *s, const char *name, int game)
{
	int64_t at;
	int i;
	uint32_t h;

	if (!name[0] || strchr(name, '/') || strchr(name, '\\') ||
	    strstr(name, ".."))
		return;
	i = claim_find(s, name);
	if (i >= 0) {
		if (s->claim[i].game < 0)
			s->claim[i].game = game;
		return;
	}
	if (grow((void **)&s->claim, &s->cclaim, sizeof(*s->claim),
		 s->nclaim + 1, 64, STORS_MAX_CLAIM) ||
	    chash_fit(s, s->nclaim + 1))
		return;
	at = name_put(s, name);
	if (at < 0)
		return;
	s->claim[s->nclaim].name = (uint32_t)at;
	s->claim[s->nclaim].game = game;
	h = ci_hash(name) & (s->chcap - 1);
	while (s->chash[h] >= 0)
		h = (h + 1) & (s->chcap - 1);
	s->chash[h] = s->nclaim;
	s->nclaim++;
}

static int claim_game(const struct storscan *s, const char *name)
{
	int i = claim_find(s, name);

	return i >= 0 ? s->claim[i].game : -1;
}

/* a track met before its sheet: decided when the folder is done. When it
 * cannot wait (a bound reached) its bytes are no game's at once */
static void pending_add(struct storscan *s, const char *name, uint64_t bytes)
{
	int64_t at;

	if (grow((void **)&s->pending, &s->cpend, sizeof(*s->pending),
		 s->npend + 1, 64, STORS_MAX_PENDING) ||
	    (at = name_put(s, name)) < 0) {
		s->work.unmatched += bytes;
		return;
	}
	s->pending[s->npend].name = (uint32_t)at;
	s->pending[s->npend].bytes = bytes;
	s->npend++;
}

/* the next white-space field of a sheet line, cut in place; a field in
 * quotes may hold spaces */
static char *sheet_field(char **pp)
{
	char *p = *pp, *start;
	char stop;

	while (*p == ' ' || *p == '\t')
		p++;
	if (!*p)
		return NULL;
	stop = *p == '"' ? '"' : 0;
	if (stop)
		p++;
	start = p;
	while (*p && (stop ? *p != stop : *p != ' ' && *p != '\t'))
		p++;
	if (*p)
		*p++ = 0;
	*pp = p;
	return start;
}

/* a track a .cue or .gdi names. named_only (a top-level file's own, and
 * the other sheets beside it): a track's kind alone, as at the top Games
 * hides no other - an .iso is listed by itself. removed_only: as games.c's
 * track_add() takes it, no path, not even "./" */
static void claim_track(struct storscan *s, char *name, int game)
{
	if (!s->removed_only)
		name = bare(name);
	else if (name[0] == '.')
		return;
	if (s->named_only && !is_track(name))
		return;
	claim_add(s, name, game);
}

/* claim the files a .cue/.gdi/.ccd/.m3u names, without reading their
 * sizes: each is added when the walker reaches it (or at the end of the
 * folder from the pending list), so a sheet with 30 tracks does not
 * cause 30 stats in one step */
static void claim_sheet(struct storscan *s, const char *abs, int game,
			int depth)
{
	/* a name is at most 255 bytes: a line naming one fits whole */
	char line[1024], stem[256], tmp[300];
	const char *ext = strrchr(abs, '.');
	struct stat st;
	int lines = 0;
	FILE *f;

	if (!ext || depth > 2)
		return;
	if (lstat(abs, &st) || !S_ISREG(st.st_mode))
		return;
	f = fopen(abs, "re");
	if (!f)
		return;
	if (!strcasecmp(ext + 1, "m3u")) {
		while (fgets(line, sizeof(line), f) && lines++ < 4096) {
			char *p = line;
			char *end;

			line[strcspn(line, "\r\n")] = 0;
			while (*p == ' ' || *p == '\t')
				p++;
			end = p + strlen(p);
			while (end > p && (end[-1] == ' ' || end[-1] == '\t'))
				*--end = 0;
			if (!*p || *p == '#')
				continue;
			p = bare(p);
			claim_add(s, p, game);
			if (is_sheet(p) && !ext_is(p, "m3u") && !strchr(p, '/') &&
			    !strchr(p, '\\') && !strstr(p, "..")) {
				const char *slash = strrchr(abs, '/');
				char sub[STORS_ABS_MAX];
				size_t dl, pl = strlen(p);

				if (!slash)
					continue;
				/* the sheet's folder and the name, whole
				 * or not at all */
				dl = (size_t)(slash - abs);
				if (dl + 1 + pl >= sizeof(sub))
					continue;
				memcpy(sub, abs, dl);
				sub[dl] = '/';
				memcpy(sub + dl + 1, p, pl + 1);
				claim_sheet(s, sub, game, depth + 1);
			}
		}
		fclose(f);
		return;
	}
	if (!strcasecmp(ext + 1, "ccd")) {
		stem_of(stem, sizeof(stem), base_name(abs));
		snprintf(tmp, sizeof(tmp), "%s.img", stem);
		claim_add(s, tmp, game);
		snprintf(tmp, sizeof(tmp), "%s.sub", stem);
		claim_add(s, tmp, game);
		fclose(f);
		return;
	}
	/* a .cue names FILE lines; a .gdi names its track in the 5th field
	 * of every line after the first (the track count) */
	if (!strcasecmp(ext + 1, "cue")) {
		int found = 0;

		lines = 0;
		while (fgets(line, sizeof(line), f) && lines++ < 4096) {
			char *p = line, *w;

			line[strcspn(line, "\r\n")] = 0;
			if (!s->removed_only)
				p = bare(p);
			else if (!strncmp(p, "\xef\xbb\xbf", 3))
				p += 3;
			w = sheet_field(&p);
			if (!w || strcasecmp(w, "FILE"))
				continue;
			w = sheet_field(&p);
			if (w) {
				claim_track(s, w, game);
				found = 1;
			}
		}
		if (!found && !s->named_only) {
			/* a sheet with no readable FILE line: the usual
			 * same-stem tracks are still its own */
			stem_of(stem, sizeof(stem), base_name(abs));
			snprintf(tmp, sizeof(tmp), "%s.bin", stem);
			claim_add(s, tmp, game);
			snprintf(tmp, sizeof(tmp), "%s.img", stem);
			claim_add(s, tmp, game);
		}
	} else {
		int first = 1;

		lines = 0;
		while (fgets(line, sizeof(line), f) && lines++ < 4096) {
			char *p = line, *w;
			int i;

			line[strcspn(line, "\r\n")] = 0;
			if (first) {
				first = 0;
				continue;
			}
			w = sheet_field(&p);
			for (i = 1; i < 5 && w; i++)
				w = sheet_field(&p);
			if (w)
				claim_track(s, w, game);
		}
	}
	fclose(f);
}

/* the system folder is done: tracks met before their sheet go to the
 * game that named them; if no sheet named them at all they are games of
 * their own (some systems use .bin as the rom), unless the folder has
 * sheets: then a track no sheet names is a leftover, counted in Games
 * but given to no game (as games.c shows no row for it either) */
static void resolve_pending(struct storscan *s)
{
	int i;

	for (i = 0; i < s->npend; i++) {
		const char *nm = s->names + s->pending[i].name;
		uint64_t bytes = s->pending[i].bytes;
		int g = claim_game(s, nm);

		if (g < 0 && !s->saw_sheet &&
		    (ext_is(nm, "bin") || ext_is(nm, "img") ||
		     ext_is(nm, "raw"))) {
			char key[NAME_BUF];

			if (!rel_join(s->wrel, sizeof(s->wrel), s->cur_rel,
				      nm)) {
				stem_of(key, sizeof(key), nm);
				g = game_new(s, nm, s->wrel, s->cur_sys, key,
					     1);
			}
		}
		game_add(s, g, bytes);
	}
	s->npend = 0;
}

/* ------------------------------------------------------- the save keys */

static uint64_t str_hash(const char *a, const char *b)
{
	uint64_t h = 1469598103934665603ULL;
	const char *p;

	for (p = a; *p; p++)
		h = (h ^ (unsigned char)*p) * 1099511628211ULL;
	h = (h ^ '/') * 1099511628211ULL;
	for (p = b; *p; p++)
		h = (h ^ (unsigned char)*p) * 1099511628211ULL;
	return h;
}

/* is g a folder of its system's folder (a game folder, or a category), not
 * a file at its top? Its save folder is the folder's own name. */
static int is_folder_game(const struct stors_game *g)
{
	char low[sizeof(g->sys)];

	if (!g->savedir[0] || !g->sys[0])
		return 0;
	lower_str(low, sizeof(low), g->sys);
	return strcmp(low, g->savedir) != 0;
}

static void key_index_build(struct storscan *s)
{
	int i;

	for (i = 0; i < STORS_KHASH; i++)
		s->khash[i] = s->fhash[i] = -1;
	for (i = 0; i < s->work.ngames; i++) {
		const struct stors_game *g = &s->work.games[i];
		uint32_t h = (uint32_t)str_hash(g->savedir, g->key) &
			     (STORS_KHASH - 1);

		if (!g->savedir[0] || !g->key[0])
			continue;	/* a name too long: no saves */
		while (s->khash[h] >= 0)
			h = (h + 1) & (STORS_KHASH - 1);
		s->khash[h] = i;
	}
	for (i = 0; i < s->work.ngames; i++) {
		const struct stors_game *g = &s->work.games[i];
		char lsys[sizeof(g->sys)];
		uint32_t h;

		if (!is_folder_game(g))
			continue;
		lower_str(lsys, sizeof(lsys), g->sys);
		h = (uint32_t)str_hash(lsys, g->savedir) & (STORS_KHASH - 1);
		while (s->fhash[h] >= 0)
			h = (h + 1) & (STORS_KHASH - 1);
		s->fhash[h] = i;
	}
}

/* A system's second emulators keep their saves in saves/.cores/<emulator>/
 * (saves-child/ likewise), laid out as saves/ is (x7-launch-retroarch.sh,
 * ra_second()). p is what follows saves/ or saves-child/: what follows
 * ".cores/<emulator>/" when it is in there, else p itself. The rules of whose
 * file it is are the same from there on. */
#define CORES_NAME	".cores"
static const char *past_cores(const char *p)
{
	size_t l = sizeof(CORES_NAME) - 1;
	const char *q;

	/* (a card put back from a PC may have it in capitals; cores_walk()
	 * finds that one too) */
	if (strncasecmp(p, CORES_NAME, l) || p[l] != '/')
		return p;
	q = strchr(p + l + 1, '/');
	return q && q != p + l + 1 && q[1] ? q + 1 : p;
}

/* ".folders/<system>/<folder>/<more>" (what follows saves/ or
 * saves-child/): x7-launch keeps the saves of a game that is in a folder
 * of its system's folder there, one folder of its own for each, so two of
 * the same name never share (docs/USER-GUIDE.md). <more> is at least the
 * file's name. The system and the folder, lowercase: 1, or 0 when p is not
 * in that layout. */
#define NEST_DIR	".folders/"
static int nested_parse(const char *p, char *sys, size_t sn, char *top,
			size_t tn)
{
	const char *a, *b, *c;
	char buf[NAME_BUF];

	/* (in any case, as nested_walk() finds it) */
	if (strncasecmp(p, NEST_DIR, sizeof(NEST_DIR) - 1))
		return 0;
	a = p + sizeof(NEST_DIR) - 1;
	b = strchr(a, '/');
	if (!b || b == a)
		return 0;
	c = strchr(b + 1, '/');
	if (!c || c == b + 1 || !c[1])
		return 0;
	if ((size_t)(b - a) >= sizeof(buf) || (size_t)(c - b - 1) >= sizeof(buf))
		return 0;
	memcpy(buf, a, (size_t)(b - a));
	buf[b - a] = 0;
	lower_str(sys, sn, buf);
	memcpy(buf, b + 1, (size_t)(c - b - 1));
	buf[c - b - 1] = 0;
	lower_str(top, tn, buf);
	return 1;
}

/* the game of saves/.folders/<system>/<folder>/...: its game row, or -1
 * (a folder with no row, a name too long) */
static int nested_game(const struct storscan *s, const char *sys,
		       const char *top)
{
	uint32_t h = (uint32_t)str_hash(sys, top) & (STORS_KHASH - 1);
	int guard = 0;

	while (s->fhash[h] >= 0) {
		const struct stors_game *g = &s->work.games[s->fhash[h]];
		char lsys[sizeof(g->sys)];

		lower_str(lsys, sizeof(lsys), g->sys);
		if (!strcmp(lsys, sys) && !strcmp(g->savedir, top))
			return s->fhash[h];
		h = (h + 1) & (STORS_KHASH - 1);
		if (++guard > STORS_KHASH)
			break;
	}
	return -1;
}

static int game_by_key(const struct storscan *s, const char *dir,
		       const char *key)
{
	uint32_t h = (uint32_t)str_hash(dir, key) & (STORS_KHASH - 1);
	int guard = 0;

	if (!dir[0] || !key[0])
		return -1;
	while (s->khash[h] >= 0) {
		const struct stors_game *g = &s->work.games[s->khash[h]];

		if (!strcmp(g->savedir, dir) && !strcmp(g->key, key))
			return s->khash[h];
		h = (h + 1) & (STORS_KHASH - 1);
		if (++guard > STORS_KHASH)
			break;
	}
	return -1;
}

/* where a RetroArch state's suffix starts in a file name: ".state",
 * ".state<digits>", either one optionally followed by ".png" (its
 * picture) or ".auto", at the end of the name and nowhere else
 * ("Foo.statement.srm" is no state); NULL when there is none */
static const char *state_suffix(const char *b)
{
	const char *p = b, *best = NULL;

	while ((p = strchr(p, '.'))) {
		const char *q = p + 1;

		if (!strncasecmp(q, "state", 5)) {
			q += 5;
			q += strspn(q, "0123456789");
			if (!*q || !strcasecmp(q, ".png") ||
			    !strcasecmp(q, ".auto"))
				best = p;
		}
		p++;
	}
	return best;
}

/* is rel, a path from the top of the card, in PCSX4All's folder of states
 * (saves/psx/states/, the child's likewise)? That one only: a game's folder
 * or a category called "states" holds battery saves as well */
static int in_psx_states(const char *rel)
{
	size_t n = !strncasecmp(rel, "saves-child/", 12) ? 12 :
		   !strncasecmp(rel, "saves/", 6) ? 6 : 0;

	return n && !strncasecmp(rel + n, "psx/states/", 11);
}

static int is_state_name(const char *rel, const char *name)
{
	if (in_psx_states(rel))
		return 1;
	return state_suffix(base_name(name)) != NULL;
}

/* RetroArch's picture of a state (<game>.state1.png): its bytes are the
 * state's, but it is not a state of its own (counts, "keep the newest") */
static int is_state_thumb(const char *name)
{
	const char *b = base_name(name), *s = state_suffix(b);

	return s && ext_is(s, "png");
}

/* the name RetroArch/PCSX4All use for a state, without its slot */
static void state_key(char *dst, size_t n, const char *rel, const char *name)
{
	char buf[NAME_BUF];
	char *dot;

	copy_str(buf, sizeof(buf), name);
	if (in_psx_states(rel)) {
		dot = strrchr(buf, '.');
		if (dot && !strcasecmp(dot + 1, "sav")) {
			char *dot2 = dot;

			while (dot2 > buf && dot2[-1] != '.')
				dot2--;
			if (dot2 > buf && dot2 - 1 > buf) {
				char *d = dot2 - 1;
				char *q;
				int digits = 1;

				if (*d == '.') {
					for (q = d + 1; q < dot; q++)
						if (*q < '0' || *q > '9')
							digits = 0;
					if (digits)
						*d = 0;
				}
			} else {
				*dot = 0;
			}
		} else if (dot) {
			*dot = 0;
		}
	} else {
		const char *suf = state_suffix(buf);

		dot = suf ? buf + (suf - buf) : NULL;
		if (dot)
			*dot = 0;
		else {
			dot = strrchr(buf, '.');
			if (dot && dot != buf)
				*dot = 0;
		}
	}
	copy_str(dst, n, buf);
}

/* a save file's name without its extension; PCSX4All memcards name the
 * card slot before the extension */
static void save_key(char *dst, size_t n, const char *name)
{
	char buf[NAME_BUF];
	char *dot;

	copy_str(buf, sizeof(buf), name);
	if (ext_is(buf, "mcr") || ext_is(buf, "mcd")) {
		dot = strrchr(buf, '.');
		if (dot && dot > buf + 1 && dot[-1] >= '1' && dot[-1] <= '9' &&
		    dot[-2] == '.')
			dot[-2] = 0;
		else if (dot)
			*dot = 0;
	} else {
		dot = strrchr(buf, '.');
		if (dot && dot != buf)
			*dot = 0;
	}
	copy_str(dst, n, buf);
}

static void save_match(struct storscan *s, const char *rel, const char *name,
		       uint64_t bytes)
{
	char dir[NAME_BUF], key[NAME_BUF], low[NAME_BUF], lowkey[NAME_BUF];
	const char *p;
	const char *slash;
	int state = is_state_name(rel, name);
	int child = !strncmp(rel, "saves-child/", 12);
	int g;

	/* child mode's own saves (docs/SECURITY.md 6.2): a sub-total of
	 * Saves, every file of it; given to a game as its child_* by the
	 * same rules as the parent's below (saves-child/ mirrors saves/),
	 * never as the parent's */
	if (child) {
		s->work.child_bytes += bytes;
		s->work.child_files++;
	}
	/* saves/<folder>/...: the folder is the content directory name
	 * RetroArch sorted by, or "psx" for PCSX4All. A name longer than the
	 * buffers is cut: it then matches no game, so nothing of it is ever
	 * deleted as a game's */
	p = past_cores(rel + (child ? 12 : 6));	/* "saves/", "saves-child/" */
	slash = strchr(p, '/');
	if (!slash || (size_t)(slash - p) >= sizeof(dir)) {
		/* a file directly in saves/, or a folder name too long:
		 * counted, but no game's */
		dir[0] = 0;
	} else {
		memcpy(dir, p, (size_t)(slash - p));
		dir[slash - p] = 0;
	}
	lower_str(low, sizeof(low), dir);
	if (state)
		state_key(key, sizeof(key), rel, name);
	else
		save_key(key, sizeof(key), name);
	lower_str(lowkey, sizeof(lowkey), key);
	/* (the child's screenshots folder is no game's save folder) */
	g = child && !strcmp(low, "screenshots") ? -1 :
	    game_by_key(s, low, lowkey);
	/* saves/.folders/<system>/<folder>/..., the saves of a game in a
	 * folder of its system's: all of them are the folder's, whatever
	 * the file is called (a category has a row, not one for each of its
	 * games) */
	{
		char nsys[NAME_BUF], ntop[NAME_BUF];

		if (nested_parse(p, nsys, sizeof(nsys), ntop, sizeof(ntop)))
			g = nested_game(s, nsys, ntop);
	}
	/* a dotted file is no game's save (x7-launch's marker and its
	 * temporary copy): its bytes are in the totals, no game has it, and
	 * game_walk() never deletes it */
	if (name[0] == '.')
		g = -1;
	if (child) {
		if (g < 0)
			return;
		if (state) {
			s->work.games[g].child_state_bytes += bytes;
			if (!is_state_thumb(name))
				s->work.games[g].child_states++;
		} else {
			s->work.games[g].child_save_bytes += bytes;
			s->work.games[g].child_saves++;
		}
		return;
	}
	if (state) {
		s->work.states_bytes += bytes;
		if (g >= 0) {
			s->work.games[g].state_bytes += bytes;
			if (!is_state_thumb(name))
				s->work.games[g].states++;
		}
	} else {
		s->work.saves_bytes += bytes;
		if (g >= 0) {
			s->work.games[g].save_bytes += bytes;
			s->work.games[g].saves++;
		}
	}
}

/* ------------------------------------------------------ the incremental walk */

/* a folder to read later. A folder with a thousand game folders puts a
 * thousand entries here at once, so the stack grows with them; a folder
 * it cannot take is counted as skipped, and the page then says the scan
 * missed something rather than show its bytes as System's */
static int push_dir(struct storscan *s, const char *rel, int depth, int cat,
		    int level, int game)
{
	struct stors_dir *d;
	size_t l = strlen(rel) + 1;

	if (depth > STORS_MAX_DEPTH ||
	    grow((void **)&s->stack, &s->cstack, sizeof(*s->stack),
		 s->sp + 1, 64, STORS_MAX_DIRS) ||
	    grow_pool(&s->dpool, &s->dcap, s->dlen + l, 16384,
		      STORS_DIRPOOL_MAX)) {
		s->work.skipped++;
		return 0;
	}
	d = &s->stack[s->sp++];
	d->rel = (uint32_t)s->dlen;
	memcpy(s->dpool + s->dlen, rel, l);
	s->dlen += l;
	d->depth = (uint32_t)depth;
	d->cat = (uint8_t)cat;
	d->level = (uint8_t)level;
	d->game = game;
	s->dirs_seen++;
	return 1;
}

/* a directory entry, checked without following a link */
static int dir_is_ours(const struct storscan *s, const char *abs,
		       struct stat *st)
{
	if (lstat(abs, st))
		return 0;
	if (S_ISLNK(st->st_mode) || !S_ISDIR(st->st_mode))
		return 0;
	return st->st_dev == s->root_dev;
}

/* push a child directory if it is a plain directory on our device; the
 * page's cheap "changed?" check remembers the first two levels */
static int push_child(struct storscan *s, const char *rel, int depth,
		      int cat, int level, int game)
{
	struct stat st;

	if (abs_of(s, rel, s->wabs, sizeof(s->wabs)) ||
	    !dir_is_ours(s, s->wabs, &st))
		return 0;
	if (!push_dir(s, rel, depth, cat, level, game))
		return 0;
	s->work.alloc += alloc_of(&st);
	if (depth <= 2)
		watch_add(&s->work, rel, stamp_ns(&st));
	return 1;
}

/* X7DATA itself and each category root, for the cheap check */
static void watch_roots(struct storscan *s)
{
	struct stat st;
	int i;

	if (!abs_of(s, "", s->wabs, sizeof(s->wabs)) && !stat(s->wabs, &st)) {
		watch_add(&s->work, "", stamp_ns(&st));
		s->work.alloc += alloc_of(&st);
	}
	for (i = 0; known_dirs[i]; i++) {
		if (!abs_of(s, known_dirs[i], s->wabs, sizeof(s->wabs)) &&
		    !stat(s->wabs, &st))
			watch_add(&s->work, known_dirs[i],
				  stamp_ns(&st));
	}
}

/* the entries of /share that are not one of the named folders: files
 * directly on the card and unknown folders */
static void scan_root_other(struct storscan *s)
{
	struct dirent *de;
	DIR *d;
	int i;
	struct stat st;

	if (abs_of(s, "", s->wabs, sizeof(s->wabs)))
		return;
	d = opendir(s->wabs);
	if (!d) {
		s->work.skipped++;
		return;
	}
	while ((de = readdir(d))) {
		const char *rel = de->d_name;
		int known = 0;

		if (!strcmp(rel, ".") || !strcmp(rel, ".."))
			continue;
		if (abs_of(s, rel, s->wabs, sizeof(s->wabs)) ||
		    lstat(s->wabs, &st)) {
			s->work.skipped++;
			continue;
		}
		if (S_ISLNK(st.st_mode) || st.st_dev != s->root_dev)
			continue;
		/* "Roms" made on a PC is roms on the card (exFAT and FAT
		 * do not tell case apart): its category's, never Other's.
		 * Only a directory can be that category: a plain file with
		 * the same name is nobody's, so it belongs to Other. */
		if (S_ISDIR(st.st_mode))
			for (i = 0; known_dirs[i]; i++)
				if (!strcasecmp(rel, known_dirs[i])) {
					known = 1;
					break;
				}
		if (known)
			continue;
		if (S_ISDIR(st.st_mode)) {
			if (push_dir(s, rel, 1, STORS_OTHER, LV_CAT, -1))
				s->work.alloc += alloc_of(&st);
			watch_add(&s->work, rel, stamp_ns(&st));
		} else if (S_ISREG(st.st_mode)) {
			cat_add(&s->work, STORS_OTHER, (uint64_t)st.st_size);
			s->work.alloc += alloc_of(&st);
			item_add(&s->work, STORS_OTHER, rel,
				 (uint64_t)st.st_size, stamp_ns(&st));
		}
	}
	closedir(d);
}

/* start the next category: push its root folders, or list /share for
 * Other. Returns with scanning still 1. */
static void start_phase(struct storscan *s)
{
	switch (s->phase) {
	case STORS_GAMES:
		push_child(s, "roms", 1, STORS_GAMES, LV_CAT, -1);
		break;
	case STORS_SAVES:
		key_index_build(s);
		push_child(s, "saves", 1, STORS_SAVES, LV_CAT, -1);
		push_child(s, "saves-child", 1, STORS_SAVES, LV_CAT, -1);
		break;
	case STORS_PHOTOS:
		push_child(s, "screenshots", 1, STORS_PHOTOS, LV_CAT, -1);
		push_child(s, "photos", 1, STORS_PHOTOS, LV_CAT, -1);
		break;
	case STORS_MUSIC:
		push_child(s, "music", 1, STORS_MUSIC, LV_CAT, -1);
		break;
	case STORS_VIDEO:
		push_child(s, "videos", 1, STORS_VIDEO, LV_CAT, -1);
		break;
	case STORS_BOOKS:
		push_child(s, "books", 1, STORS_BOOKS, LV_CAT, -1);
		break;
	case STORS_BIOS:
		push_child(s, "bios", 1, STORS_BIOS, LV_CAT, -1);
		break;
	case STORS_SYSTEM:
		push_child(s, "system", 1, STORS_SYSTEM, LV_CAT, -1);
		break;
	case STORS_OTHER:
		scan_root_other(s);
		break;
	}
}

static void finish_scan(struct storscan *s);
static void start_save(struct storscan *s);
static void save_one(struct storscan *s);

/* the progress figure: each category's share of the walk, Games the
 * bulk of it, and within one the folders read of those found so far.
 * It never goes back (a folder full of game folders adds many at once) */
static void phase_progress(struct storscan *s)
{
	static const int share[STORS_CATS] = {
		600, 120, 60, 40, 40, 20, 20, 60, 40
	};
	int base = 0, i, p;

	for (i = 0; i < s->phase && i < STORS_CATS; i++)
		base += share[i];
	p = base;
	if (s->phase < STORS_CATS && s->dirs_seen > 0)
		p += (int)((long long)share[s->phase] * s->dirs_done /
			   s->dirs_seen);
	/* one folder of 3000 discs is one folder: what is read of the
	 * card's used bytes moves the figure inside it */
	if (s->used0 && s->work.alloc < s->used0) {
		int q = (int)(s->work.alloc * 1000 / s->used0);

		if (q > p)
			p = q;
	}
	if (p > 999)
		p = 999;
	if (p > s->progress)
		s->progress = p;
}

/* move to the next category that has a folder, or finish */
static void advance_phase(struct storscan *s)
{
	while (s->scanning && s->sp == 0 && !s->dir) {
		if (s->phase_started) {
			s->phase++;
			s->phase_started = 0;
		}
		if (s->phase >= STORS_CATS) {
			finish_scan(s);
			return;
		}
		s->phase_started = 1;
		s->dirs_seen = s->dirs_done = 0;
		phase_progress(s);
		start_phase(s);
		if (s->sp > 0)
			return;
	}
}

/* open the next directory on the stack; 0 when the stack is empty */
static int next_dir(struct storscan *s)
{
	while (s->sp > 0) {
		struct stors_dir d = s->stack[--s->sp];

		/* the top entry's path is the last in the pool */
		copy_str(s->cur_rel, sizeof(s->cur_rel), s->dpool + d.rel);
		s->dlen = d.rel;
		if (abs_of(s, s->cur_rel, s->wabs, sizeof(s->wabs)) ||
		    !(s->dir = opendir(s->wabs))) {
			s->work.skipped++;
			s->dirs_done++;
			continue;
		}
		s->cur_depth = (int)d.depth;
		s->cur_cat = d.cat;
		s->cur_level = d.level;
		s->cur_game = d.game;
		if (d.level == LV_SYS) {
			copy_str(s->cur_sys, sizeof(s->cur_sys),
				 base_name(s->cur_rel));
			claim_reset(s);
		}
		return 1;
	}
	return 0;
}

/* the folder whose entries are games is done: its deferred tracks are
 * resolved before any game folder below it is walked */
static void end_dir(struct storscan *s)
{
	if (s->cur_level == LV_SYS)
		resolve_pending(s);
	if (s->dir) {
		closedir(s->dir);
		s->dir = NULL;
	}
	/* a folder counts as done once read: its subfolders are on the
	 * stack by then, so the share done never runs ahead */
	s->dirs_done++;
	phase_progress(s);
}

/* one regular file in a game folder: its size, and the startable file
 * whose name the emulators use for saves */
static void game_folder_file(struct storscan *s, const char *name,
			     uint64_t bytes)
{
	struct stors_game *g;

	if (s->cur_game < 0 || s->cur_game >= s->work.ngames) {
		game_add(s, -1, bytes);
		return;
	}
	g = &s->work.games[s->cur_game];
	g->game_bytes += bytes;
	if (startable_prio(name) > g->key_prio) {
		char key[NAME_BUF];

		stem_of(key, sizeof(key), name);
		set_key(g->key, key);
		g->key_prio = (uint8_t)startable_prio(name);
	}
}

/* one entry of roms/<system>, where a file is a game and a folder is a
 * game of its own */
static void system_entry(struct storscan *s, const char *rel,
			 const char *name, const char *abs,
			 const struct stat *st)
{
	uint64_t bytes = (uint64_t)st->st_size;
	int g, claimed;

	claimed = claim_game(s, name);
	if (claimed >= 0) {
		game_add(s, claimed, bytes);
		if (is_sheet(name))
			claim_sheet(s, abs, claimed, 0);
		return;
	}
	if (is_sheet(name)) {
		char key[NAME_BUF];
		int prio = startable_prio(name);

		stem_of(key, sizeof(key), name);
		g = game_new(s, name, rel, s->cur_sys, key, prio);
		game_add(s, g, bytes);
		s->saw_sheet = 1;
		claim_sheet(s, abs, g, 0);
		return;
	}
	if (is_track(name)) {
		pending_add(s, name, bytes);
		return;
	}
	if (not_a_game(name) && !a_game_there(name, s->cur_sys)) {
		game_add(s, -1, bytes);
		return;
	}
	{
		char key[NAME_BUF];

		stem_of(key, sizeof(key), name);
		g = game_new(s, name, rel, s->cur_sys, key, 1);
		game_add(s, g, bytes);
	}
}

/* one entry while walking: count it, then act for the level it is in */
static void one_entry(struct storscan *s, const struct dirent *de)
{
	char *rel = s->wrel, *abs = s->wabs;
	const char *name = de->d_name;
	struct stat st;
	int depth = s->cur_depth + 1;

	if (!strcmp(name, ".") || !strcmp(name, ".."))
		return;
	/* a path too long to open, or a file that cannot be read: left
	 * out, and said so */
	if (rel_join(rel, sizeof(s->wrel), s->cur_rel, name) ||
	    abs_of(s, rel, abs, sizeof(s->wabs)) || lstat(abs, &st)) {
		s->work.skipped++;
		return;
	}
	/* a link, a FIFO, a device or a mount point is not ours */
	if (S_ISLNK(st.st_mode) || st.st_dev != s->root_dev)
		return;

	if (S_ISDIR(st.st_mode)) {
		int cat = s->cur_cat, level = s->cur_level, game = s->cur_game;

		if (s->cur_level == LV_CAT && s->cur_cat == STORS_GAMES) {
			/* a hidden folder is not a system to open */
			level = name[0] == '.' ? LV_PLAIN : LV_SYS;
			game = -1;
		} else if (s->cur_level == LV_SYS) {
			if (!strcmp(name, "media") || name[0] == '.') {
				/* label pictures and hidden folders:
				 * part of Games, not a game */
				level = LV_PLAIN;
				game = -1;
			} else {
				/* a game folder: it is one game */
				char key[NAME_BUF];

				lower_str(key, sizeof(key), name);
				game = game_new(s, name, rel, name, key, 0);
				level = LV_GAME;
			}
		}
		if (push_dir(s, rel, depth, cat, level, game))
			s->work.alloc += alloc_of(&st);
		if (depth <= 2)
			watch_add(&s->work, rel, stamp_ns(&st));
		return;
	}
	if (!S_ISREG(st.st_mode))
		return;
	/* our own bookkeeping is not user data, and a result must not
	 * change because its cache was written */
	if (!strcmp(rel, CACHE_NAME) ||
	    !strcmp(rel, CACHE_NAME ".tmp"))
		return;

	s->work.alloc += alloc_of(&st);
	cat_add(&s->work, s->cur_cat, (uint64_t)st.st_size);
	if (s->cur_level == LV_GAME) {
		game_folder_file(s, name, (uint64_t)st.st_size);
		return;
	}
	if (s->cur_level == LV_SYS) {
		system_entry(s, rel, name, abs, &st);
		return;
	}
	/* LV_CAT and LV_PLAIN: in Games, a file of no game (media/,
	 * gamelist.xml next to the system folders, hidden folders) */
	if (s->cur_cat == STORS_GAMES) {
		game_add(s, -1, (uint64_t)st.st_size);
		return;
	}
	if (s->cur_cat == STORS_SAVES)
		save_match(s, rel, name, (uint64_t)st.st_size);
	else if (s->cur_cat == STORS_PHOTOS || s->cur_cat == STORS_MUSIC ||
		 s->cur_cat == STORS_VIDEO || s->cur_cat == STORS_BOOKS ||
		 s->cur_cat == STORS_OTHER)
		item_add(&s->work, s->cur_cat, rel, (uint64_t)st.st_size,
			 stamp_ns(&st));
}

/* one directory entry (or a directory change) per call; the caller's
 * budget is checked in storscan_step() */
static void scan_one(struct storscan *s)
{
	struct dirent *de;

	if (!s->dir) {
		if (!next_dir(s)) {
			advance_phase(s);
			if (!s->scanning)
				return;
			if (!next_dir(s))
				return;
		}
	}
	errno = 0;
	de = readdir(s->dir);
	if (!de) {
		/* a card read error ends the folder early: the rest of it
		 * is missing from the sums, and the page is told so */
		if (errno)
			s->work.skipped++;
		end_dir(s);
		return;
	}
	one_entry(s, de);
	if (!(++s->entries & 31))
		phase_progress(s);
}

/* ------------------------------------------------------ sorting results */

static int by_bytes(const void *a, const void *b)
{
	const struct stors_item *x = a, *y = b;

	if (x->bytes != y->bytes)
		return x->bytes < y->bytes ? 1 : -1;
	return strcmp(x->path, y->path);
}

static int by_newest(const void *a, const void *b)
{
	const struct stors_item *x = a, *y = b;

	if (x->mtime != y->mtime)
		return x->mtime < y->mtime ? 1 : -1;
	return strcmp(x->path, y->path);
}

static int by_game(const void *a, const void *b)
{
	const struct stors_game *x = a, *y = b;
	uint64_t tx = x->game_bytes + x->save_bytes + x->state_bytes;
	uint64_t ty = y->game_bytes + y->save_bytes + y->state_bytes;

	if (tx != ty)
		return tx < ty ? 1 : -1;
	if (x->game_bytes != y->game_bytes)
		return x->game_bytes < y->game_bytes ? 1 : -1;
	return strcmp(x->name, y->name);
}

/* --------------------------------------------------------- result hash */

static void hash_add(uint64_t *h, const void *p, size_t n)
{
	const unsigned char *b = p;
	size_t i;

	for (i = 0; i < n; i++)
		*h = (*h ^ b[i]) * 1099511628211ULL;
}

static void hash_u64(uint64_t *h, uint64_t v)
{
	unsigned char b[8];
	int i;

	for (i = 0; i < 8; i++)
		b[i] = (unsigned char)(v >> (8 * i));
	hash_add(h, b, 8);
}

static void hash_str(uint64_t *h, const char *s)
{
	uint64_t l = strlen(s);

	hash_u64(h, l);
	hash_add(h, s, (size_t)l);
}

static uint64_t result_hash(const struct stors_result *r)
{
	uint64_t h = 1469598103934665603ULL;
	int i, j;

	for (i = 0; i < STORS_CATS; i++) {
		hash_u64(&h, r->cats[i].bytes);
		hash_u64(&h, r->cats[i].files);
	}
	hash_u64(&h, r->saves_bytes);
	hash_u64(&h, r->states_bytes);
	hash_u64(&h, r->child_bytes);
	hash_u64(&h, r->card_total);
	hash_u64(&h, r->unmatched);
	hash_u64(&h, r->alloc);
	hash_u64(&h, r->skipped);
	hash_u64(&h, (uint64_t)r->ngames);
	for (i = 0; i < r->ngames; i++) {
		const struct stors_game *g = &r->games[i];

		hash_str(&h, g->sys);
		hash_str(&h, g->name);
		hash_str(&h, g->file);
		hash_str(&h, g->savedir);
		hash_str(&h, g->key);
		hash_u64(&h, g->game_bytes);
		hash_u64(&h, g->save_bytes);
		hash_u64(&h, g->state_bytes);
		hash_u64(&h, g->saves);
		hash_u64(&h, g->states);
		hash_u64(&h, g->child_save_bytes);
		hash_u64(&h, g->child_state_bytes);
		hash_u64(&h, g->child_saves);
		hash_u64(&h, g->child_states);
		hash_u64(&h, g->key_prio);
	}
	for (i = 0; i < (int)(sizeof(list_cats) / sizeof(list_cats[0])); i++) {
		int c = list_cats[i];

		hash_u64(&h, (uint64_t)r->nlist[c]);
		for (j = 0; j < r->nlist[c]; j++) {
			hash_str(&h, r->list[c][j].path);
			hash_u64(&h, r->list[c][j].cut);
			hash_u64(&h, r->list[c][j].bytes);
			hash_u64(&h, (uint64_t)r->list[c][j].mtime);
		}
	}
	hash_u64(&h, (uint64_t)r->nwatch);
	for (i = 0; i < r->nwatch; i++) {
		hash_str(&h, r->watch[i].path);
		hash_u64(&h, (uint64_t)r->watch[i].mtime);
	}
	return h;
}

/* --------------------------------------------------------- the cache */

static void put_u32(FILE *f, uint32_t v)
{
	unsigned char b[4];
	int i;

	for (i = 0; i < 4; i++)
		b[i] = (unsigned char)(v >> (8 * i));
	fwrite(b, 1, 4, f);
}

static void put_u64(FILE *f, uint64_t v)
{
	unsigned char b[8];
	int i;

	for (i = 0; i < 8; i++)
		b[i] = (unsigned char)(v >> (8 * i));
	fwrite(b, 1, 8, f);
}

static void put_str(FILE *f, const char *s)
{
	size_t l = strlen(s);

	if (l > 65535)
		l = 65535;
	put_u32(f, (uint32_t)l);
	fwrite(s, 1, l, f);
}

static int get_u32(FILE *f, uint32_t *v)
{
	unsigned char b[4];
	int i;

	if (fread(b, 1, 4, f) != 4)
		return -1;
	*v = 0;
	for (i = 0; i < 4; i++)
		*v |= (uint32_t)b[i] << (8 * i);
	return 0;
}

static int get_u64(FILE *f, uint64_t *v)
{
	unsigned char b[8];
	int i;

	if (fread(b, 1, 8, f) != 8)
		return -1;
	*v = 0;
	for (i = 0; i < 8; i++)
		*v |= (uint64_t)b[i] << (8 * i);
	return 0;
}

static int get_str(FILE *f, char *dst, size_t n)
{
	uint32_t l;

	if (get_u32(f, &l) || l >= n)
		return -1;
	if (fread(dst, 1, l, f) != l)
		return -1;
	dst[l] = 0;
	return 0;
}

/* write the header's fixed part; all little-endian whatever the host */
static void cache_header(FILE *f, const struct stors_result *r)
{
	unsigned char pad[4] = { 0, 0, 0, 0 };
	int i;

	fwrite(CACHE_MAGIC, 1, 8, f);
	put_u32(f, CACHE_VERSION);
	put_u32(f, CACHE_HDR_SIZE);
	put_u32(f, (uint32_t)r->ngames);
	put_u32(f, (uint32_t)r->nwatch);
	for (i = 0; i < (int)(sizeof(list_cats) / sizeof(list_cats[0])); i++)
		put_u32(f, (uint32_t)r->nlist[list_cats[i]]);
	put_u64(f, r->card_total);
	put_u64(f, r->hash);
	put_u64(f, (uint64_t)time(NULL));
	put_u64(f, r->card_used);
	fwrite(pad, 1, 4, f);
}

/* the cache is disposable and its write is split across frames: no
 * fsync here, the rename still swaps in either the old file or the new
 * one whole, and a power cut may only lose the cache (a rescan rebuilds
 * it) */
static void save_fail(struct storscan *s)
{
	if (s->cf)
		fclose(s->cf);
	s->cf = NULL;
	unlink(s->save_tmp);
	s->saving = 0;
	s->progress = 1000;
}

static void start_save(struct storscan *s)
{
	if (!s->have_root || !s->view_valid || !s->view.games) {
		s->progress = 1000;
		return;
	}
	snprintf(s->save_tmp, sizeof(s->save_tmp), "%s.tmp", s->cache);
	s->cf = fopen(s->save_tmp, "wb");
	if (!s->cf) {
		s->progress = 1000;
		return;
	}
	cache_header(s->cf, &s->view);
	if (ferror(s->cf)) {
		save_fail(s);
		return;
	}
	s->save_phase = 0;
	s->save_i = 0;
	s->save_j = 0;
	s->saving = 1;
}

/* one record per call; storscan_step() calls it until its budget runs
 * out, so a large cache costs a few frames, never one long freeze */
static void save_one(struct storscan *s)
{
	if (!s->cf) {
		s->saving = 0;
		return;
	}
	switch (s->save_phase) {
	case 0:
		if (s->save_i < STORS_CATS) {
			put_u64(s->cf, s->view.cats[s->save_i].bytes);
			put_u32(s->cf, s->view.cats[s->save_i].files);
			s->save_i++;
		} else if (s->save_i == STORS_CATS) {
			put_u64(s->cf, s->view.saves_bytes);
			put_u64(s->cf, s->view.states_bytes);
			put_u64(s->cf, s->view.child_bytes);
			put_u32(s->cf, s->view.child_files);
			put_u64(s->cf, s->view.unmatched);
			put_u64(s->cf, s->view.alloc);
			put_u32(s->cf, s->view.skipped);
			s->save_i++;
		} else {
			s->save_phase = 1;
			s->save_i = 0;
		}
		break;
	case 1:
		if (s->save_i < s->view.ngames) {
			const struct stors_game *g =
				&s->view.games[s->save_i];

			put_str(s->cf, g->sys);
			put_str(s->cf, g->name);
			put_str(s->cf, g->file);
			put_str(s->cf, g->savedir);
			put_str(s->cf, g->key);
			put_u64(s->cf, g->game_bytes);
			put_u64(s->cf, g->save_bytes);
			put_u64(s->cf, g->state_bytes);
			put_u32(s->cf, g->saves);
			put_u32(s->cf, g->states);
			put_u64(s->cf, g->child_save_bytes);
			put_u64(s->cf, g->child_state_bytes);
			put_u32(s->cf, g->child_saves);
			put_u32(s->cf, g->child_states);
			put_u32(s->cf, g->key_prio);
			s->save_i++;
		} else {
			s->save_phase = 2;
			s->save_i = 0;
			s->save_j = 0;
		}
		break;
	case 2:
		if (s->save_i <
		    (int)(sizeof(list_cats) / sizeof(list_cats[0]))) {
			int c = list_cats[s->save_i];

			if (s->save_j < s->view.nlist[c]) {
				const struct stors_item *it =
					&s->view.list[c][s->save_j];

				put_u64(s->cf, it->bytes);
				put_u64(s->cf, (uint64_t)it->mtime);
				put_str(s->cf, it->path);
				put_u32(s->cf, it->cut);
				s->save_j++;
			} else {
				s->save_i++;
				s->save_j = 0;
			}
		} else {
			s->save_phase = 3;
			s->save_i = 0;
		}
		break;
	case 3:
		if (s->save_i < s->view.nwatch) {
			put_u64(s->cf,
				(uint64_t)s->view.watch[s->save_i].mtime);
			put_str(s->cf, s->view.watch[s->save_i].path);
			s->save_i++;
		} else {
			s->save_phase = 4;
		}
		break;
	default:
		if (fflush(s->cf) || ferror(s->cf)) {
			save_fail(s);
			return;
		}
		if (fclose(s->cf)) {
			s->cf = NULL;
			unlink(s->save_tmp);
			s->saving = 0;
			s->progress = 1000;
			return;
		}
		s->cf = NULL;
		if (rename(s->save_tmp, s->cache))
			unlink(s->save_tmp);
		s->saving = 0;
		s->progress = 1000;
		return;
	}
	if (ferror(s->cf))
		save_fail(s);
}

int storscan_load_cache(struct storscan *s)
{
	char path[360], magic[9], pad[4];
	uint32_t version, hdr, ngames, nwatch, nl[5];
	uint64_t card_total, hash, when, card_used;
	FILE *f;
	int i, j;

	if (!s->have_root || !s->view.games || s->scanning || s->saving)
		return 0;
	snprintf(path, sizeof(path), "%s", s->cache);
	f = fopen(path, "rb");
	if (!f)
		return 0;
	if (fread(magic, 1, 8, f) != 8 || memcmp(magic, CACHE_MAGIC, 8) ||
	    get_u32(f, &version) || get_u32(f, &hdr) ||
	    get_u32(f, &ngames) || get_u32(f, &nwatch))
		goto bad;
	for (i = 0; i < 5; i++)
		if (get_u32(f, &nl[i]))
			goto bad;
	if (get_u64(f, &card_total) || get_u64(f, &hash) ||
	    get_u64(f, &when) || get_u64(f, &card_used))
		goto bad;
	(void)when;
	if (fread(pad, 1, 4, f) != 4)
		goto bad;
	if (version != CACHE_VERSION || hdr != CACHE_HDR_SIZE ||
	    ngames > STORS_MAX_GAMES || nwatch > STORS_MAX_WATCH)
		goto bad;
	for (i = 0; i < 5; i++)
		if (nl[i] > STORS_MAX_ITEMS)
			goto bad;
	{
		/* a cache from another card holds the wrong sums */
		uint64_t total = 0, used, freeb;

		if (storscan_card(s, &total, &used, &freeb) == 0 &&
		    total != card_total)
			goto bad;
		(void)used;
		(void)freeb;
	}

	result_clear(&s->view);
	s->view.card_total = card_total;
	s->view.card_used = card_used;
	for (i = 0; i < STORS_CATS; i++) {
		uint64_t b;
		uint32_t n;

		if (get_u64(f, &b) || get_u32(f, &n))
			goto bad;
		s->view.cats[i].bytes = b;
		s->view.cats[i].files = n;
	}
	if (get_u64(f, &s->view.saves_bytes) ||
	    get_u64(f, &s->view.states_bytes) ||
	    get_u64(f, &s->view.child_bytes) ||
	    get_u32(f, &s->view.child_files) ||
	    get_u64(f, &s->view.unmatched) ||
	    get_u64(f, &s->view.alloc) ||
	    get_u32(f, &s->view.skipped))
		goto bad;
	if (grow((void **)&s->view.games, &s->view.gcap,
		 sizeof(*s->view.games), (int)ngames, STORS_GAMES0,
		 STORS_MAX_GAMES))
		goto bad;
	for (i = 0; i < (int)ngames; i++) {
		struct stors_game *g = &s->view.games[i];
		uint32_t v;

		memset(g, 0, sizeof(*g));	/* what the cache has not */
		if (get_str(f, g->sys, sizeof(g->sys)) ||
		    get_str(f, g->name, sizeof(g->name)) ||
		    get_str(f, g->file, sizeof(g->file)) ||
		    get_str(f, g->savedir, sizeof(g->savedir)) ||
		    get_str(f, g->key, sizeof(g->key)) ||
		    get_u64(f, &g->game_bytes) || get_u64(f, &g->save_bytes) ||
		    get_u64(f, &g->state_bytes) || get_u32(f, &g->saves) ||
		    get_u32(f, &g->states) ||
		    get_u64(f, &g->child_save_bytes) ||
		    get_u64(f, &g->child_state_bytes) ||
		    get_u32(f, &g->child_saves) ||
		    get_u32(f, &g->child_states) || get_u32(f, &v))
			goto bad;
		g->key_prio = (uint8_t)v;
	}
	s->view.ngames = (int)ngames;
	for (i = 0; i < (int)(sizeof(list_cats) / sizeof(list_cats[0])); i++) {
		int c = list_cats[i];

		for (j = 0; j < (int)nl[i]; j++) {
			uint64_t b, m;
			uint32_t cut;

			if (get_u64(f, &b) || get_u64(f, &m) ||
			    get_str(f, s->view.list[c][j].path,
				    sizeof(s->view.list[c][j].path)) ||
			    get_u32(f, &cut) || cut > 1)
				goto bad;
			s->view.list[c][j].bytes = b;
			s->view.list[c][j].mtime = (int64_t)m;
			s->view.list[c][j].cut = (uint8_t)cut;
		}
		s->view.nlist[c] = (int)nl[i];
	}
	for (i = 0; i < (int)nwatch; i++) {
		uint64_t m;

		if (get_u64(f, &m) ||
		    get_str(f, s->view.watch[i].path,
			    sizeof(s->view.watch[i].path)))
			goto bad;
		s->view.watch[i].mtime = (int64_t)m;
	}
	s->view.nwatch = (int)nwatch;
	if (fgetc(f) != EOF)
		goto bad;
	fclose(f);
	if (result_hash(&s->view) != hash)
		goto bad_nofile;
	s->view.hash = hash;
	s->view_valid = 1;
	return 1;
bad:
	fclose(f);
bad_nofile:
	result_clear(&s->view);
	s->view_valid = 0;
	return 0;
}

/* the used bytes moved by more than the slack (8 MB and what the cache
 * file itself takes on the card) */
static int used_moved(const struct storscan *s, uint64_t now, uint64_t then)
{
	uint64_t slack = USED_SLACK, d = now > then ? now - then : then - now;
	struct stat st;

	if (!stat(s->cache, &st))
		slack += alloc_of(&st);
	return d > slack;
}

int storscan_changed(struct storscan *s)
{
	char abs[600];
	struct stat st;
	uint64_t total = 0, used, freeb;
	int i;

	if (!s->view_valid)
		return 1;
	if (storscan_card(s, &total, &used, &freeb))
		return 1;
	(void)freeb;
	if (total != s->view.card_total)
		return 1;
	if (s->view.nwatch == 0)
		return 1;
	/* files added, removed or grown deep in a folder, or rewritten in
	 * place, move no watched stamp: the card's used bytes say it */
	if (used_moved(s, used, s->view.card_used))
		return 1;
	for (i = 0; i < s->view.nwatch; i++) {
		if (abs_of(s, s->view.watch[i].path, abs, sizeof(abs)) ||
		    lstat(abs, &st) || !S_ISDIR(st.st_mode) ||
		    stamp_ns(&st) != s->view.watch[i].mtime)
			return 1;
	}
	return 0;
}

/* ------------------------------------------------------- scan start/end */

static void finish_scan(struct storscan *s)
{
	struct stors_result tmp;

	if (s->dir) {
		closedir(s->dir);
		s->dir = NULL;
	}
	walk_free(s);
	s->scanning = 0;
	s->progress = 999;
	{
		uint64_t total, used, freeb;

		if (!storscan_card(s, &total, &used, &freeb))
			s->work.card_used = used;
	}

	qsort(s->work.games, (size_t)s->work.ngames,
	      sizeof(s->work.games[0]), by_game);
	{
		int i;

		for (i = 0; i < (int)(sizeof(list_cats) / sizeof(list_cats[0]));
		     i++) {
			int c = list_cats[i];
			int (*cmp)(const void *, const void *) =
				c == STORS_PHOTOS ? by_newest : by_bytes;

			if (s->work.nlist[c] > 1)
				qsort(s->work.list[c],
				      (size_t)s->work.nlist[c],
				      sizeof(s->work.list[c][0]), cmp);
		}
	}
	s->work.hash = result_hash(&s->work);

	if (s->view_valid && s->view.hash == s->work.hash) {
		/* same card, same files: the cache on screen was right. Its
		 * used bytes are brought up to date (written again when they
		 * moved past the slack, or every visit would scan again) */
		int stale = used_moved(s, s->work.card_used,
				       s->view.card_used);

		s->view.card_used = s->work.card_used;
		result_free(&s->work);
		s->have_work = 0;
		s->changed = 0;
		s->progress = 1000;
		if (stale)
			start_save(s);
		return;
	}
	tmp = s->view;
	s->view = s->work;
	s->work = tmp;
	s->view_valid = 1;
	s->changed = 1;
	result_free(&s->work);	/* the old view, now the work buffer */
	s->have_work = 0;
	start_save(s);
}

void storscan_start(struct storscan *s)
{
	char abs[600];
	struct stat st;
	uint64_t total, used, freeb;

	if (!s || !s->have_root)
		return;
	storscan_abort(s);
	if (!s->work.games && result_alloc(&s->work))
		return;
	result_clear(&s->work);
	s->have_work = 1;
	s->dropped_games = 0;
	s->phase = 0;
	s->phase_started = 0;
	s->progress = 0;
	s->dir = NULL;
	walk_free(s);
	if (abs_of(s, "", abs, sizeof(abs)) ||
	    stat(abs, &st) || !S_ISDIR(st.st_mode) ||
	    storscan_card(s, &total, &used, &freeb)) {
		s->have_work = 0;
		result_free(&s->work);
		return;
	}
	(void)freeb;
	s->used0 = used;
	s->entries = 0;
	s->root_dev = st.st_dev;
	s->work.card_total = total;
	watch_roots(s);
	s->scanning = 1;
	advance_phase(s);
}

int storscan_step(struct storscan *s, int budget_ms)
{
	uint64_t end;

	if (!s || (!s->scanning && !s->saving))
		return 1;
	if (budget_ms < 0)
		budget_ms = 0;
	end = now_ms() + (uint64_t)budget_ms;
	do {
		if (s->scanning) {
			scan_one(s);
			if (!s->scanning && !s->saving)
				return 1;
		} else {
			save_one(s);
			if (!s->saving)
				return 1;
		}
	} while (now_ms() < end);
	return 0;
}

int storscan_scanning(const struct storscan *s)
{
	return s && (s->scanning || s->saving);
}

int storscan_saving(const struct storscan *s)
{
	return s && !s->scanning && s->saving;
}

void storscan_abort(struct storscan *s)
{
	if (!s)
		return;
	if (s->dir) {
		closedir(s->dir);
		s->dir = NULL;
	}
	if (s->cf) {
		fclose(s->cf);
		s->cf = NULL;
		unlink(s->save_tmp);
	}
	s->saving = 0;
	walk_free(s);
	s->scanning = 0;
	if (s->have_work) {
		result_free(&s->work);
		s->have_work = 0;
	}
}

int storscan_progress(const struct storscan *s)
{
	return s ? s->progress : 0;
}

int storscan_take_changed(struct storscan *s)
{
	int c;

	if (!s)
		return 0;
	c = s->changed;
	s->changed = 0;
	return c;
}

/* ------------------------------------------------------------- reading */

struct storscan *storscan_open(const char *root)
{
	struct storscan *s;
	char abs[600];
	struct stat st;

	s = calloc(1, sizeof(*s));
	if (!s)
		return NULL;
	if (root && root[0]) {
		copy_str(s->root, sizeof(s->root), root);
	} else {
#ifdef X7_HEADLESS
		const char *r = getenv("X7FE_ROOT");
		int l = r && r[0] ? snprintf(s->root, sizeof(s->root),
					     "%s/share", r) : -1;

		/* a root too long to hold is no root (have_root stays 0
		 * below), never a cut path to another folder */
		if (l >= (int)sizeof(s->root))
			s->root[0] = 0;
		else if (l < 0)
			copy_str(s->root, sizeof(s->root), "/share");
#else
		copy_str(s->root, sizeof(s->root), "/share");
#endif
	}
	/* no trailing slash: the walker joins with one */
	{
		size_t l = strlen(s->root);

		while (l > 1 && s->root[l - 1] == '/')
			s->root[--l] = 0;
	}
	snprintf(s->cache, sizeof(s->cache), "%s/%s", s->root, CACHE_NAME);
	if (s->root[0] && !abs_of(s, "", abs, sizeof(abs)) &&
	    !stat(abs, &st) && S_ISDIR(st.st_mode)) {
		s->have_root = 1;
		s->root_dev = st.st_dev;
	} else {
		s->have_root = 0;
	}
	if (result_alloc(&s->view)) {
		free(s);
		return NULL;
	}
	return s;
}

void storscan_close(struct storscan *s)
{
	if (!s)
		return;
	storscan_abort(s);
	result_free(&s->view);
	free(s);
}

const struct stors_cat *storscan_cats(const struct storscan *s)
{
	return s ? s->view.cats : NULL;
}

uint64_t storscan_saves_bytes(const struct storscan *s)
{
	return s ? s->view.saves_bytes : 0;
}

uint64_t storscan_child_bytes(const struct storscan *s)
{
	return s ? s->view.child_bytes : 0;
}

uint32_t storscan_child_files(const struct storscan *s)
{
	return s ? s->view.child_files : 0;
}

uint64_t storscan_states_bytes(const struct storscan *s)
{
	return s ? s->view.states_bytes : 0;
}

uint64_t storscan_used_sum(const struct storscan *s)
{
	uint64_t n = 0;
	int i;

	if (!s)
		return 0;
	for (i = 0; i < STORS_CATS; i++)
		n += s->view.cats[i].bytes;
	return n;
}

uint64_t storscan_unmatched_bytes(const struct storscan *s)
{
	return s ? s->view.unmatched : 0;
}

uint64_t storscan_alloc_bytes(const struct storscan *s)
{
	return s ? s->view.alloc : 0;
}

uint32_t storscan_skipped(const struct storscan *s)
{
	return s ? s->view.skipped : 0;
}

void storscan_split(const struct storscan *s, uint64_t total, uint64_t used,
		    uint64_t *overhead, uint64_t *unseen)
{
	uint64_t sum = storscan_used_sum(s), took, lim, over;

	*overhead = *unseen = 0;
	if (!s || used <= sum)
		return;
	/* whole clusters are the file system's way of keeping files, not
	 * bytes the scan missed: a card of small roms loses gigabytes so */
	took = s->view.alloc > sum ? s->view.alloc : sum;
	over = used > took ? used - took : 0;
	/* what is left is the file system's tables (a few megabytes) or
	 * files the scan never saw; past 2 % of the card (1 GB at most) it
	 * is no table */
	lim = total / 50;
	if (lim > STORS_UNSEEN_MAX)
		lim = STORS_UNSEEN_MAX;
	if (over > lim)
		*unseen = over;
	*overhead = used - sum - *unseen;
}

int storscan_ngames(const struct storscan *s)
{
	return s ? s->view.ngames : 0;
}

const struct stors_game *storscan_game(const struct storscan *s, int i)
{
	if (!s || i < 0 || i >= s->view.ngames)
		return NULL;
	return &s->view.games[i];
}

int storscan_nitems(const struct storscan *s, int cat)
{
	if (!s || cat < 0 || cat >= STORS_CATS)
		return 0;
	return s->view.nlist[cat];
}

const struct stors_item *storscan_item(const struct storscan *s, int cat,
				       int i)
{
	if (!s || cat < 0 || cat >= STORS_CATS || i < 0 ||
	    i >= s->view.nlist[cat] || !s->view.list[cat])
		return NULL;
	return &s->view.list[cat][i];
}

int storscan_card(struct storscan *s, uint64_t *total, uint64_t *used,
		  uint64_t *freeb)
{
	char abs[600];
	struct statvfs v;
	uint64_t bs;

	if (!s || !s->have_root)
		return -1;
	if (abs_of(s, "", abs, sizeof(abs)) || statvfs(abs, &v) ||
	    !v.f_blocks)
		return -1;
	bs = v.f_frsize ? (uint64_t)v.f_frsize : (uint64_t)v.f_bsize;
	*total = (uint64_t)v.f_blocks * bs;
	*freeb = (uint64_t)v.f_bavail * bs;
	*used = *total - (uint64_t)v.f_bfree * bs;
	return 0;
}

/* ---------------------------------------------------------- the clean-ups */

/* walk one folder and count (dry) or unlink its regular files; links,
 * devices and mount points are left alone. The root itself stays. */
static int clear_walk(struct storscan *s, const char *rel, int depth,
		      int dry, struct stors_free *out)
{
	char abs[600], child[600];
	struct dirent *de;
	struct stat st;
	DIR *d;
	int rc = 0;

	if (depth > 12)
		return -1;
	if (abs_of(s, rel, abs, sizeof(abs)))
		return -1;
	d = opendir(abs);
	if (!d)
		return -1;
	while ((errno = 0, de = readdir(d))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		/* a path that does not fit is never cut into another one
		 * that might be removed in its place */
		if (rel_join(child, sizeof(child), rel, de->d_name) ||
		    abs_of(s, child, abs, sizeof(abs))) {
			rc = -1;
			continue;
		}
		if (lstat(abs, &st)) {
			if (errno != ENOENT)
				rc = -1;
			continue;
		}
		if (st.st_dev != s->root_dev)
			continue;
		if (S_ISLNK(st.st_mode) || S_ISFIFO(st.st_mode) ||
		    S_ISSOCK(st.st_mode) || S_ISCHR(st.st_mode) ||
		    S_ISBLK(st.st_mode))
			continue;
		if (S_ISDIR(st.st_mode)) {
			if (clear_walk(s, child, depth + 1, dry, out))
				rc = -1;
			/* empty now, or it stays for what is in it */
			if (!dry && rmdir(abs) && errno != ENOTEMPTY &&
			    errno != EEXIST)
				rc = -1;
		} else if (S_ISREG(st.st_mode)) {
			if (!dry && unlink(abs)) {
				rc = -1;
				continue;
			}
			out->bytes += (uint64_t)st.st_size;
			out->files++;
		}
	}
	if (errno)
		rc = -1;
	closedir(d);
	return rc;
}

int storscan_clear_cache(struct storscan *s, int dry_run,
			 struct stors_free *freed)
{
	static const char *const dirs[] = {
		"system/retroarch/cache",
		/* not the thumbnails: without a network they cannot be
		 * fetched again, and they may be packs the user copied */
		"system/retroarch/logs",
		NULL
	};
	struct stors_free f = { 0 };
	int rc = 0, i;

	if (freed)
		*freed = f;
	if (!s || !s->have_root)
		return -1;
	for (i = 0; dirs[i]; i++) {
		char abs[600];
		struct stat st;

		if (abs_of(s, dirs[i], abs, sizeof(abs)))
			continue;
		if (lstat(abs, &st)) {
			if (errno != ENOENT)
				rc = -1;
			continue;
		}
		if (!S_ISDIR(st.st_mode) || st.st_dev != s->root_dev)
			continue;
		if (clear_walk(s, dirs[i], 0, dry_run, &f))
			rc = -1;
	}
	if (freed)
		*freed = f;
	return rc;
}

static void state_collect_add(struct st_state *v, int *n, const char *rel,
			      const char *name, uint64_t bytes, int64_t mtime)
{
	char dir[sizeof(v->path)], key[NAME_BUF];
	const char *slash;

	if (*n >= STORS_MAX_STATES) {
		(*n)++;		/* counted, not kept: the caller says partly */
		return;
	}
	slash = strrchr(rel, '/');
	/* a path longer than the list holds is left alone: a cut path
	 * could name another file, and this list is for deleting */
	if (!slash || strlen(rel) >= sizeof(v[0].path))
		return;
	copy_str(dir, sizeof(dir), rel);
	dir[slash - rel] = 0;
	state_key(key, sizeof(key), rel, name);
	snprintf(v[*n].grp, sizeof(v[*n].grp), "%s/%s", dir, key);
	copy_str(v[*n].path, sizeof(v[*n].path), rel);
	v[*n].bytes = bytes;
	v[*n].mtime = mtime;
	(*n)++;
}

/* 0, or -1: not all of it could be read */
static int state_collect(struct storscan *s, const char *rel, int depth,
			  struct st_state *v, int *n)
{
	char abs[600], child[600];
	struct dirent *de;
	struct stat st;
	DIR *d;
	int rc = 0;

	if (depth > 12)
		return 0;
	if (abs_of(s, rel, abs, sizeof(abs)))
		return 0;
	d = opendir(abs);
	if (!d)
		return errno == ENOENT ? 0 : -1;
	while ((errno = 0, de = readdir(d))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (rel_join(child, sizeof(child), rel, de->d_name) ||
		    abs_of(s, child, abs, sizeof(abs)))
			continue;
		if (lstat(abs, &st)) {
			if (errno != ENOENT)
				rc = -1;
			continue;
		}
		if (st.st_dev != s->root_dev)
			continue;
		if (S_ISLNK(st.st_mode) || S_ISFIFO(st.st_mode) ||
		    S_ISSOCK(st.st_mode))
			continue;
		if (S_ISDIR(st.st_mode))
			rc |= state_collect(s, child, depth + 1, v, n);
		else if (S_ISREG(st.st_mode) &&
			 is_state_name(child, de->d_name) &&
			 !is_state_thumb(de->d_name))
			state_collect_add(v, n, child, de->d_name,
					  (uint64_t)st.st_size,
					  stamp_ns(&st));
	}
	if (errno)
		rc = -1;
	closedir(d);
	return rc;
}

static int by_state(const void *a, const void *b)
{
	const struct st_state *x = a, *y = b;
	int c = strcmp(x->grp, y->grp);

	if (c)
		return c;
	if (x->mtime != y->mtime)
		return x->mtime < y->mtime ? 1 : -1;
	return strcmp(x->path, y->path);
}

int storscan_delete_old_states(struct storscan *s, int keep, int dry_run,
			       struct stors_free *freed)
{
	struct stors_free f = { 0 };
	struct st_state *v;
	int n = 0, i, rc = 0;

	if (freed)
		*freed = f;
	if (!s || !s->have_root)
		return -1;
	if (keep < 0)
		keep = 0;
	if (keep > 999)
		keep = 999;
	v = calloc(STORS_MAX_STATES, sizeof(*v));
	if (!v)
		return -1;
	rc = state_collect(s, "saves", 0, v, &n);
	if (n > STORS_MAX_STATES) {
		/* more than one go takes: these are sorted out (never one of
		 * a game's newest: those of the rest are newer or not
		 * there), the others wait for the next go, and it is said */
		n = STORS_MAX_STATES;
		rc = -1;
	}
	if (n > 1)
		qsort(v, (size_t)n, sizeof(v[0]), by_state);
	for (i = 0; i < n; ) {
		int j = i + 1;

		while (j < n && !strcmp(v[j].grp, v[i].grp))
			j++;
		/* the newest keep stay; the rest go, oldest first */
		if (j - i > keep) {
			int k;

			for (k = i + keep; k < j; k++) {
				char abs[600], thumb[620];
				struct stat st;

				if (abs_of(s, v[k].path, abs, sizeof(abs))) {
					rc = -1;
					continue;
				}
				/* the path came from the walk, but check
				 * once more that it is still a plain file;
				 * the state goes first, its picture after,
				 * and only what went is counted */
				if (!dry_run &&
				    (lstat(abs, &st) || !S_ISREG(st.st_mode) ||
				     st.st_dev != s->root_dev || unlink(abs))) {
					rc = -1;
					continue;
				}
				f.bytes += v[k].bytes;
				f.files++;
				snprintf(thumb, sizeof(thumb), "%s.png", abs);
				if (lstat(thumb, &st)) {
					/* none there, or a name ".png" does not
					 * fit on; anything else does not say */
					if (errno != ENOENT &&
					    errno != ENAMETOOLONG)
						rc = -1;
				} else if (S_ISREG(st.st_mode) &&
					   st.st_dev == s->root_dev) {
					if (!dry_run && unlink(thumb)) {
						rc = -1;
						continue;
					}
					/* its bytes, not a state of its own */
					f.bytes += (uint64_t)st.st_size;
				}
			}
		}
		i = j;
	}
	free(v);
	if (freed)
		*freed = f;
	return rc;
}

/* ------------------------------------------------ one game's saves */

/* a file that has a row here but none on the Games page (games.c's
 * sidecar() and hidden()): a soft patch beside its game, a read-me */
static int no_game(const char *name, const char *sys)
{
	return ext_is(name, "ips") || ext_is(name, "bps") ||
	       ext_is(name, "ups") || ext_is(name, "xdelta") ||
	       (ext_is(name, "md") && strcasecmp(sys, "megadrive") &&
		strcasecmp(sys, "pico"));
}

/* a file in a folder of the system sys that may be a game, and so write
 * saves (a .bin no sheet of ours names may be one) */
static int game_name(const char *name, const char *sys)
{
	static const char *const extra[] = {
		"sbi", "sub", "wav", "mp3", "ogg", "raw", NULL
	};

	if (not_a_game(name) && !a_game_there(name, sys))
		return 0;
	return !ext_in(name, extra) && !no_game(name, sys);
}

/* what a delete asks the card itself, which the scan's rows cannot say (an
 * image a playlist took the row of, games past the cap, files added since):
 * the game files whose saves would be named key, in every folder that saves
 * in saves/<savedir>/, but for g's own */
struct twins {
	const struct stors_game *g;
	const char *key;
	const struct storscan *own;	/* the names that are g's */
	char own_dir[STORS_ABS_MAX];	/* ...in this folder */
	int whole;			/* own_dir goes whole, with the game */
	int spare;			/* a game folder whose start is not
					 * known: one file there is it */
	int here;			/* one in g's own folder */
	int any;			/* one anywhere */
};

/* the folder rel of the system sys: its game files (sub 0), or (sub 1) its
 * folders of the save folder's name, their game files */
static void twins_in(struct storscan *s, struct twins *t, const char *rel,
		     const char *sys, int sub)
{
	char abs[600];
	struct dirent *de;
	struct stat st;
	DIR *d;
	int mine = !strcasecmp(rel, t->own_dir);

	/* a folder that goes with the game holds no other: the card is
	 * then read the same before the delete and after it */
	if (mine && t->whole)
		return;
	if (abs_of(s, rel, abs, sizeof(abs))) {
		t->here = t->any = 1;
		return;
	}
	d = opendir(abs);
	if (!d) {
		/* what cannot be read may hold one */
		if (errno != ENOENT && errno != ENOTDIR)
			t->here = t->any = 1;
		return;
	}
	while ((errno = 0, de = readdir(d))) {
		char name[NAME_BUF], low[NAME_BUF], child[600];

		if (sub)
			lower_str(low, sizeof(low), de->d_name);
		else {
			stem_of(name, sizeof(name), de->d_name);
			lower_str(low, sizeof(low), name);
		}
		if (strcmp(low, sub ? t->g->savedir : t->key))
			continue;
		if (!sub && (!game_name(de->d_name, sys) ||
			     (mine && claim_find(t->own, de->d_name) >= 0)))
			continue;
		if (rel_join(child, sizeof(child), rel, de->d_name) ||
		    abs_of(s, child, abs, sizeof(abs)) || stat(abs, &st)) {
			t->here = t->any = 1;
		} else if (sub) {
			if (S_ISDIR(st.st_mode))
				twins_in(s, t, child, sys, 0);
		} else if (S_ISDIR(st.st_mode)) {
			;
		} else if (mine && t->spare) {
			t->spare = 0;
		} else {
			t->any = 1;
			t->here |= mine;
		}
		errno = 0;
	}
	if (errno)
		t->here = t->any = 1;
	closedir(d);
}

/* every roms/<system>: the one of the save folder's name, and the folders
 * of that name in any of them */
static void twins_find(struct storscan *s, struct twins *t)
{
	char abs[600], rel[300];
	struct dirent *de;
	DIR *d;

	if (abs_of(s, "roms", abs, sizeof(abs)) || !(d = opendir(abs))) {
		t->here = t->any = 1;
		return;
	}
	while ((errno = 0, de = readdir(d))) {
		char low[NAME_BUF];

		if (de->d_name[0] == '.')
			continue;
		if (rel_join(rel, sizeof(rel), "roms", de->d_name)) {
			t->here = t->any = 1;
			continue;
		}
		lower_str(low, sizeof(low), de->d_name);
		if (!strcmp(low, t->g->savedir))
			twins_in(s, t, rel, de->d_name, 0);
		twins_in(s, t, rel, de->d_name, 1);
	}
	if (errno)
		t->here = t->any = 1;
	closedir(d);
}

/* a game folder whose start is not known: its sheets of the key's name are
 * its own, with what they name; 0 it has none */
static int own_sheets(struct storscan *s, const struct twins *t,
		      struct storscan *own)
{
	char abs[600], path[900];
	struct dirent *de;
	DIR *d;
	int n = 0;

	if (abs_of(s, t->own_dir, abs, sizeof(abs)) || !(d = opendir(abs)))
		return 0;
	while ((de = readdir(d))) {
		char name[NAME_BUF], low[NAME_BUF];

		stem_of(name, sizeof(name), de->d_name);
		lower_str(low, sizeof(low), name);
		if (strcmp(low, t->key) || !is_sheet(de->d_name))
			continue;
		claim_add(own, de->d_name, 0);
		snprintf(path, sizeof(path), "%s/%s", abs, de->d_name);
		claim_sheet(own, path, 0, 0);
		n++;
	}
	closedir(d);
	return n;
}

/* what the folder's other sheets name stays hidden when g goes: claimed
 * with g's own, as no game either (mine: g's sheet) */
static void other_sheets(struct storscan *s, const struct twins *t,
			 const char *mine, struct storscan *own)
{
	char abs[600], path[900];
	struct dirent *de;
	DIR *d;

	if (abs_of(s, t->own_dir, abs, sizeof(abs)) || !(d = opendir(abs)))
		return;
	while ((de = readdir(d))) {
		if (de->d_name[0] == '.' || !is_sheet(de->d_name) ||
		    ext_is(de->d_name, "m3u") || !strcasecmp(de->d_name, mine))
			continue;
		snprintf(path, sizeof(path), "%s/%s", abs, de->d_name);
		claim_sheet(own, path, 0, 0);
	}
	closedir(d);
}

/* the file (under /share) is one of g's own: its start, or named by it */
static int own_file(const struct twins *t, const char *file)
{
	size_t l = strlen(t->own_dir);

	return !strncasecmp(file, t->own_dir, l) && file[l] == '/' &&
	       !strchr(file + l + 1, '/') &&
	       claim_find(t->own, file + l + 1) >= 0;
}

/* Is there another game, still on the card, that saves in g's save folder:
 * under the name key, or (key NULL) a game folder of the same name in
 * another system's folder, whose saves/<folder>/ is then g's too? */
static int other_game(const struct storscan *s, const struct stors_game *g,
		      const char *key)
{
	int i, self = 0;

	for (i = 0; i < storscan_ngames(s); i++) {
		const struct stors_game *h = storscan_game(s, i);
		char abs[600];
		struct stat st;

		if (strcmp(h->savedir, g->savedir) ||
		    no_game(h->file, h->sys) || own_file(s->twins, h->file) ||
		    (key ? strcmp(h->key, key) : !is_folder_game(h)))
			continue;
		if (!self && !strcmp(h->file, g->file)) {
			self = 1;
			continue;
		}
		/* one deleted since the scan holds nothing back (a path cut
		 * to fit the row cannot be looked for: it counts) */
		if (strlen(h->file) < sizeof(h->file) - 1 &&
		    !abs_of(s, h->file, abs, sizeof(abs)) &&
		    lstat(abs, &st) && errno == ENOENT)
			continue;
		return 1;
	}
	return 0;
}

/* rest: a file of saves/.folders/<system>/<folder>/, by what follows that.
 * Is it a save of a game in one of the folder's own sub-folders, or may it be
 * one? Not right in the folder, nor one folder further down: RetroArch makes
 * that one, with the core's name. When the game's folder has a sub-folder of
 * that name it cannot be told (saves are right in there with RetroArch's
 * "Sort Saves into Folders by Core Name" off; with that off, what is left of
 * a sub-folder looks like a core's folder once that is gone: deleted on a PC,
 * or a moment ago with its game). */
static int in_sub_folder(const struct storscan *del, const char *rest)
{
	const char *slash = strchr(rest, '/');
	char rel[600], abs[600];
	struct stat st;

	if (!slash)
		return 0;
	if (strchr(slash + 1, '/') || !del ||
	    (size_t)snprintf(rel, sizeof(rel), "%s/%.*s", del->twins->own_dir,
			     (int)(slash - rest), rest) >= sizeof(rel) ||
	    abs_of(del, rel, abs, sizeof(abs)))
		return 1;
	return !lstat(abs, &st) || errno != ENOENT;
}

/* does the file child (its name name), under saves/ or saves-child/
 * (plen: the length of that prefix and its slash), belong to g by the
 * scan's rules (save_match())? 1 a save, 2 a state (or its picture), 0
 * not g's. -1 and -2: the same, but it cannot be shown to be g's alone, so
 * a delete leaves it: a folder that is one game now may hold the saves of
 * one deleted from it, and two games may save under one name.
 * del: the scan a delete asks for; NULL: only whose file it is is asked
 * (either sign, g->start not looked at) */
static int game_file_kind(const struct storscan *del, const char *child,
			  const char *name, size_t plen,
			  const struct stors_game *g)
{
	char dir[NAME_BUF], key[NAME_BUF], low[NAME_BUF], lowkey[NAME_BUF];
	char start[NAME_BUF];
	const char *p = past_cores(child + plen), *slash = strchr(p, '/');
	int state, kind;

	if (!slash || (size_t)(slash - p) >= sizeof(dir))
		return 0;
	memcpy(dir, p, (size_t)(slash - p));
	dir[slash - p] = 0;
	lower_str(low, sizeof(low), dir);
	if (plen == 12 && !strcmp(low, "screenshots"))
		return 0;	/* the child's screenshots: no game's saves */
	state = is_state_name(child, name);
	if (state)
		state_key(key, sizeof(key), child, name);
	else
		save_key(key, sizeof(key), name);
	lower_str(lowkey, sizeof(lowkey), key);
	kind = state ? 2 : 1;
	start[0] = 0;
	if (del && g->start && is_folder_game(g)) {
		char stem[NAME_BUF];

		stem_of(stem, sizeof(stem), g->start);
		lower_str(start, sizeof(start), stem);
	}
	{
		/* saves/.folders/<system>/<folder>/...: the folder's, as
		 * save_match() gives it, and of them the game's own are
		 * those named as the file that starts it */
		char nsys[NAME_BUF], ntop[NAME_BUF], gsys[sizeof(g->sys)];

		if (nested_parse(p, nsys, sizeof(nsys), ntop, sizeof(ntop))) {
			if (name[0] == '.')
				return 0;	/* x7-launch's marker: not a save */
			lower_str(gsys, sizeof(gsys), g->sys);
			if (!is_folder_game(g) || strcmp(nsys, gsys) ||
			    strcmp(ntop, g->savedir))
				return 0;
			/* (p: .folders/<system>/<folder>/<more>) */
			if (in_sub_folder(del, strchr(strchr(p +
				sizeof(NEST_DIR) - 1, '/') + 1, '/') + 1))
				return -kind;
			if (strcmp(lowkey, start[0] ? start : g->key) ||
			    (del && del->twins->here))
				return -kind;
			return kind;
		}
	}
	/* saves/<folder>/<the started file>.*: a game folder's saves of
	 * before, which x7-launch copied to .folders/ and left there. With
	 * the start known, one of the folder's own name may be a deleted
	 * game's: it stays */
	if (strcmp(low, g->savedir))
		return 0;
	if (start[0] && strcmp(lowkey, start))
		return strcmp(lowkey, g->key) ? 0 : -kind;
	if (!start[0] && strcmp(lowkey, g->key))
		return 0;
	if (del && (del->twins->any || other_game(del, g, lowkey) ||
		    (is_folder_game(g) && other_game(del, g, NULL))))
		return -kind;
	return kind;
}

/* walk saves/ (or saves-child/: plen 12) for the files save_match()
 * would give to g: the save files (STORS_DEL_SAVES) and the states with
 * their pictures (STORS_DEL_STATES); counted (dry) or removed */
static int game_walk(struct storscan *s, const char *rel, int depth,
		     const struct stors_game *g, int what, int dry,
		     struct stors_free *out, size_t plen)
{
	char abs[600], child[600];
	struct dirent *de;
	struct stat st;
	DIR *d;
	int rc = 0;

	if (depth > 12)
		return -1;
	if (abs_of(s, rel, abs, sizeof(abs)))
		return -1;
	d = opendir(abs);
	if (!d)		/* no saves/ at all: nothing to do */
		return depth || errno != ENOENT ? -1 : 0;
	while ((errno = 0, de = readdir(d))) {
		int kind;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (rel_join(child, sizeof(child), rel, de->d_name) ||
		    abs_of(s, child, abs, sizeof(abs))) {
			rc = -1;
			continue;
		}
		if (lstat(abs, &st)) {
			if (errno != ENOENT)
				rc = -1;
			continue;
		}
		if (st.st_dev != s->root_dev || S_ISLNK(st.st_mode))
			continue;
		if (S_ISDIR(st.st_mode)) {
			if (game_walk(s, child, depth + 1, g, what, dry, out,
				      plen))
				rc = -1;
			continue;
		}
		if (!S_ISREG(st.st_mode))
			continue;
		/* a dotted file is x7-launch's (the marker that says the old
		 * saves were copied, its temporary copy): not a save, so a
		 * delete keeps it and the old saves are not copied back */
		if (de->d_name[0] == '.')
			continue;
		/* the same split as the scan's (save_match()) */
		kind = game_file_kind(s, child, de->d_name, plen, g);
		if (!kind || !(what & (kind == 2 || kind == -2 ?
				       STORS_DEL_STATES : STORS_DEL_SAVES)))
			continue;
		if (kind < 0) {
			out->kept += !(kind == -2 && is_state_thumb(de->d_name));
			continue;
		}
		if (!dry && unlink(abs)) {
			rc = -1;
			continue;
		}
		out->bytes += (uint64_t)st.st_size;
		out->files++;
		out->thumbs += kind == 2 && is_state_thumb(de->d_name);
	}
	if (errno)
		rc = -1;
	closedir(d);
	return rc;
}

/* one folder of <rel> by its lowercase name (the card's own spelling, as a
 * real folder of the card): its path in out, 0; -1 there is none; -2 the
 * card does not say */
static int sub_by_lower(struct storscan *s, const char *rel, const char *low,
			char *out, size_t on)
{
	char abs[600];
	struct dirent *de;
	struct stat st;
	DIR *d;
	int found = -1;

	if (abs_of(s, rel, abs, sizeof(abs)))
		return -1;
	d = opendir(abs);
	if (!d)
		return errno == ENOENT ? -1 : -2;
	while (found == -1 && (errno = 0, de = readdir(d))) {
		char l[NAME_BUF], child[600];

		lower_str(l, sizeof(l), de->d_name);
		if (strcmp(l, low) || rel_join(child, sizeof(child), rel,
					       de->d_name) ||
		    abs_of(s, child, abs, sizeof(abs)))
			continue;
		if (lstat(abs, &st)) {
			if (errno == ENOENT)
				continue;
			found = -2;
			break;
		}
		if (!S_ISDIR(st.st_mode) || st.st_dev != s->root_dev ||
		    strlen(child) >= on)
			continue;
		memcpy(out, child, strlen(child) + 1);
		found = 0;
	}
	if (found == -1 && errno && errno != ENOENT)
		found = -2;
	closedir(d);
	return found;
}

/* g's files under <base>/.folders/<system>/<folder>/ (nested_parse());
 * plen as game_walk()'s */
static int nested_walk(struct storscan *s, const char *base, size_t plen,
		       const struct stors_game *g, int what, int dry,
		       struct stors_free *out)
{
	char rel[600], a[600], b[600], lsys[sizeof(g->sys)];
	int rc;

	lower_str(lsys, sizeof(lsys), g->sys);
	/* each folder on the way a real folder of the card, no link */
	if ((rc = sub_by_lower(s, base, ".folders", a, sizeof(a))) ||
	    (rc = sub_by_lower(s, a, lsys, b, sizeof(b))) ||
	    (rc = sub_by_lower(s, b, g->savedir, rel, sizeof(rel))))
		/* none of its saves there: nothing to do */
		return rc == -1 ? 0 : -1;
	return game_walk(s, rel, 1, g, what, dry, out, plen);
}

/* g's files under one folder laid out as saves/ is: saves/ itself,
 * saves-child/ or a .cores/<emulator>/ in one. Only <base>/<its folder>/
 * (the folder's name as on the card: the scan keeps it lowercased) */
static int root_walk(struct storscan *s, const char *base, size_t plen,
		     const struct stors_game *g, int what, int dry,
		     struct stors_free *out)
{
	char abs[600];
	struct dirent *de;
	struct stat st;
	DIR *d;
	int rc = 0;

	if (abs_of(s, base, abs, sizeof(abs)))
		return -1;
	d = opendir(abs);
	if (!d)
		return errno == ENOENT ? 0 : -1;
	while ((errno = 0, de = readdir(d))) {
		char low[NAME_BUF], rel[600];

		if (de->d_name[0] == '.')
			continue;
		lower_str(low, sizeof(low), de->d_name);
		if (strcmp(low, g->savedir))
			continue;
		/* a real folder on the card, as the walk below wants it */
		if (rel_join(rel, sizeof(rel), base, de->d_name) ||
		    abs_of(s, rel, abs, sizeof(abs))) {
			rc = -1;
			continue;
		}
		if (lstat(abs, &st)) {
			if (errno != ENOENT)
				rc = -1;
			continue;
		}
		if (!S_ISDIR(st.st_mode) || st.st_dev != s->root_dev)
			continue;
		if (game_walk(s, rel, 1, g, what, dry, out, plen))
			rc = -1;
	}
	if (errno)
		rc = -1;
	closedir(d);
	/* a game in a folder of its system's folder: <base>/.folders/
	 * <system>/<its folder>/, whatever the files in it are called */
	if (is_folder_game(g) &&
	    nested_walk(s, base, plen, g, what, dry, out))
		rc = -1;
	return rc;
}

/* ... and under each emulator's of <base>/.cores/ */
static int cores_walk(struct storscan *s, const char *base, size_t plen,
		      const struct stors_game *g, int what, int dry,
		      struct stors_free *out)
{
	char abs[600], cores[600], rel[600];
	struct dirent *de;
	struct stat st;
	DIR *d;
	int rc = sub_by_lower(s, base, CORES_NAME, cores, sizeof(cores));

	if (rc)
		return rc == -1 ? 0 : -1;
	if (abs_of(s, cores, abs, sizeof(abs)))
		return -1;
	d = opendir(abs);
	if (!d)
		return errno == ENOENT ? 0 : -1;
	while ((errno = 0, de = readdir(d))) {
		if (de->d_name[0] == '.')
			continue;
		if (rel_join(rel, sizeof(rel), cores, de->d_name) ||
		    abs_of(s, rel, abs, sizeof(abs))) {
			rc = -1;
			continue;
		}
		if (lstat(abs, &st)) {
			if (errno != ENOENT)
				rc = -1;
			continue;
		}
		if (S_ISDIR(st.st_mode) && st.st_dev == s->root_dev &&
		    root_walk(s, rel, plen, g, what, dry, out))
			rc = -1;
	}
	if (errno)
		rc = -1;
	closedir(d);
	return rc;
}

int storscan_delete_game_saves(struct storscan *s, const struct stors_game *g,
			       int what, int dry_run, struct stors_free *freed)
{
	struct stors_free f = { 0 };
	char dir[600];
	struct stat st;
	int rc;
	/* the parent's saves/ or, asked for, the child's saves-child/:
	 * never both, so the parent's actions never touch the child's */
	const char *base = what & STORS_DEL_CHILD ? "saves-child" : "saves";
	char key[NAME_BUF], file[STORS_ABS_MAX];
	const char *name;
	struct storscan *own;
	struct twins t = { 0 };

	if (freed)
		*freed = f;
	if (!s || !s->have_root || !g || !g->key[0] || !g->savedir[0])
		return -1;
	if (abs_of(s, base, dir, sizeof(dir)))
		return -1;
	/* the tree itself a real folder of the card, not a link to one */
	if (lstat(dir, &st))
		return errno == ENOENT ? 0 : -1;
	if (!S_ISDIR(st.st_mode) || st.st_dev != s->root_dev)
		return 0;	/* not ours: nothing */
	/* g's own files: the one that starts it and what that names */
	own = calloc(1, sizeof(*own));
	if (!own)
		return -1;
	t.g = g;
	t.own = own;
	snprintf(t.own_dir, sizeof(t.own_dir), "%s", g->file);
	file[0] = 0;
	if (!is_folder_game(g)) {
		snprintf(file, sizeof(file), "%s", g->file);
		if (strrchr(t.own_dir, '/'))
			*strrchr(t.own_dir, '/') = 0;
	} else if (g->start) {
		snprintf(file, sizeof(file), "%s/%s", g->file, g->start);
	}
	/* a game folder goes whole. A file alone at the top takes the tracks
	 * its sheet names and no more (games.c's rm_cd_refs()): the discs of
	 * a playlist stay, games of their own */
	own->named_only = !is_folder_game(g);
	own->removed_only = own->named_only && (what & STORS_DEL_GONE);
	name = strrchr(file, '/');
	if (name) {
		claim_add(own, name + 1, 0);
		if (is_sheet(name + 1) &&
		    (is_folder_game(g) || !ext_is(name + 1, "m3u")) &&
		    !abs_of(s, file, dir, sizeof(dir)))
			claim_sheet(own, dir, 0, 0);
		if (own->removed_only) {
			own->removed_only = 0;
			other_sheets(s, &t, name + 1, own);
		}
	}
	/* the name the card is asked for: whole, as game_file_kind() matches
	 * it. A row's key (set_key()) is empty from STORS_KEY_MAX on, which
	 * would ask for no file at all */
	stem_of(dir, sizeof(dir), g->start ? g->start : "");
	if (is_folder_game(g) && dir[0])
		lower_str(key, sizeof(key), dir);
	else
		snprintf(key, sizeof(key), "%s", g->key);
	t.key = key;
	t.spare = is_folder_game(g) && !g->start && !own_sheets(s, &t, own);
	t.whole = is_folder_game(g) && (what & STORS_DEL_GONE);
	twins_find(s, &t);
	s->twins = &t;
	rc = root_walk(s, base, strlen(base) + 1, g, what, dry_run, &f);
	if (cores_walk(s, base, strlen(base) + 1, g, what, dry_run, &f))
		rc = -1;
	s->twins = NULL;
	free(own->names);
	free(own->claim);
	free(own->chash);
	free(own);
	if (freed)
		*freed = f;
	return rc;
}

/* ------------------------------------------------ child mode's saves */

struct cf_walk {
	struct stors_cfile *v;
	int max, n;
};

static void cf_add(struct cf_walk *w, const char *rel, const struct stat *st,
		   int state)
{
	struct stors_cfile *c;

	if (w->n++ >= w->max)
		return;		/* counted, not kept */
	c = &w->v[w->n - 1];
	memset(c, 0, sizeof(*c));
	/* a path that does not fit is shown cut and never deleted: cut, it
	 * could name another file */
	if (strlen(rel) >= sizeof(c->it.path)) {
		c->it.cut = 1;
		memcpy(c->it.path, rel, sizeof(c->it.path) - 1);
	} else {
		copy_str(c->it.path, sizeof(c->it.path), rel);
	}
	c->it.bytes = (uint64_t)st->st_size;
	c->it.mtime = stamp_ns(st);
	c->state = (uint8_t)state;
}

/* g's files under saves-child/, as game_walk() finds them */
static void cf_walk(struct storscan *s, const char *rel, int depth,
		    const struct stors_game *g, struct cf_walk *w,
		    struct cf_walk *pics)
{
	char abs[600], child[600];
	struct dirent *de;
	struct stat st;
	DIR *d;

	if (depth > 12 || abs_of(s, rel, abs, sizeof(abs)))
		return;
	d = opendir(abs);
	if (!d)
		return;
	while ((de = readdir(d))) {
		int kind;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (rel_join(child, sizeof(child), rel, de->d_name) ||
		    abs_of(s, child, abs, sizeof(abs)))
			continue;
		if (lstat(abs, &st) || st.st_dev != s->root_dev ||
		    S_ISLNK(st.st_mode))
			continue;
		if (S_ISDIR(st.st_mode)) {
			cf_walk(s, child, depth + 1, g, w, pics);
			continue;
		}
		if (!S_ISREG(st.st_mode))
			continue;
		kind = game_file_kind(NULL, child, de->d_name, 12, g);
		if (!kind)
			continue;
		if (kind < 0)
			kind = -kind;
		/* a state's picture: its bytes go to the state (below) */
		cf_add(kind == 2 && is_state_thumb(de->d_name) ? pics : w,
		       child, &st, kind == 2);
	}
	closedir(d);
}

static int by_cfile(const void *a, const void *b)
{
	const struct stors_cfile *x = a, *y = b;

	/* saves by name, then states newest first */
	if (x->state != y->state)
		return x->state - y->state;
	if (x->state && x->it.mtime != y->it.mtime)
		return x->it.mtime < y->it.mtime ? 1 : -1;
	return strcmp(x->it.path, y->it.path);
}

int storscan_child_game_files(struct storscan *s, const struct stors_game *g,
			      struct stors_cfile *v, int max)
{
	struct cf_walk w = { v, max, 0 }, pics = { NULL, 64, 0 };
	char abs[600], rel_st[sizeof(v->it.path)];
	struct stat st;
	int i, j, kept;

	if (!s || !s->have_root || !g || !v || max < 0)
		return -1;
	if (!g->key[0] || !g->savedir[0])
		return 0;	/* a name too long: no saves of it */
	if (abs_of(s, "saves-child", abs, sizeof(abs)) || lstat(abs, &st) ||
	    !S_ISDIR(st.st_mode) || st.st_dev != s->root_dev)
		return 0;
	pics.v = calloc((size_t)pics.max, sizeof(*pics.v));
	if (!pics.v)
		return -1;
	cf_walk(s, "saves-child", 1, g, &w, &pics);
	kept = w.n < max ? w.n : max;
	/* each picture to its state ("<state>.png"); one with no state
	 * shown is a row of its own, so nothing of the game's is hidden */
	for (i = 0; i < pics.n && i < pics.max; i++) {
		size_t l = strlen(pics.v[i].it.path);

		for (j = 0; j < kept; j++)
			if (v[j].state && !v[j].it.cut &&
			    strlen(v[j].it.path) + 4 == l &&
			    !strncmp(v[j].it.path, pics.v[i].it.path, l - 4))
				break;
		if (j < kept) {
			v[j].it.bytes += pics.v[i].it.bytes;
			continue;
		}
		/* its state is on the card but past max: the picture is
		 * still the state's, not a file of its own */
		if (!pics.v[i].it.cut && l > 4 && l - 4 < sizeof(rel_st)) {
			memcpy(rel_st, pics.v[i].it.path, l - 4);
			rel_st[l - 4] = 0;
			if (!abs_of(s, rel_st, abs, sizeof(abs)) &&
			    !lstat(abs, &st) && S_ISREG(st.st_mode))
				continue;
		}
		if (kept < max)
			v[kept++] = pics.v[i];
		w.n++;
	}
	free(pics.v);
	if (kept > 1)
		qsort(v, (size_t)kept, sizeof(*v), by_cfile);
	return w.n;
}

int storscan_child_game_of(const struct storscan *s, const char *rel)
{
	const char *name;
	int i;

	if (!s || !rel || strncmp(rel, "saves-child/", 12))
		return -1;
	name = strrchr(rel, '/') + 1;
	for (i = 0; i < s->view.ngames; i++)
		if (game_file_kind(NULL, rel, name, 12, &s->view.games[i]))
			return i;
	return -1;
}

int storscan_delete_child_all(struct storscan *s, int dry_run,
			      struct stors_free *freed)
{
	struct stors_free f = { 0 };
	char abs[600];
	struct stat st;
	int rc;

	if (freed)
		*freed = f;
	if (!s || !s->have_root)
		return -1;
	/* the folder itself a real folder of the card: a link (to the
	 * parent's saves, or anywhere) is refused whole, never followed */
	if (abs_of(s, "saves-child", abs, sizeof(abs)) || lstat(abs, &st) ||
	    !S_ISDIR(st.st_mode) || st.st_dev != s->root_dev)
		return -1;
	/* every regular file under it; links, devices and other file
	 * systems left alone; a folder under it removed once empty, the
	 * folder itself kept */
	rc = clear_walk(s, "saves-child", 0, dry_run, &f);
	if (freed)
		*freed = f;
	return rc;
}

/* ------------------------------------------------ one file of a category */

/* folders of the card that look like Other's but are an app's: the Apps
 * tab installs and removes them whole, a file taken out of one could
 * break the app */
static const char *const app_dirs[] = { "apps", "appdata", NULL };

/* the card's file systems (exFAT, FAT) do not tell "Roms" from "roms":
 * neither does this */
static int in_list(const char *name, const char *const *v)
{
	int i;

	for (i = 0; v[i]; i++)
		if (!strcasecmp(name, v[i]))
			return 1;
	return 0;
}

static int cat_owns(int cat, const char *first, int last);

/* is the folder st (just opened from the card's root rfd) one of the
 * card's own folders that cat does not own, under another name? The
 * names differ only in case, or one is FAT's 8.3 name of the other: the
 * file system finds the same folder by both, so the folder itself is
 * compared, not its name */
static int alias_of_protected(int rfd, int cat, const struct stat *st)
{
	const char *const *lists[2] = { known_dirs, app_dirs };
	struct stat p;
	int l, i;

	for (l = 0; l < 2; l++)
		for (i = 0; lists[l][i]; i++) {
			if (cat_owns(cat, lists[l][i], 0))
				continue;	/* its own folder */
			if (!fstatat(rfd, lists[l][i], &p, AT_SYMLINK_NOFOLLOW) &&
			    S_ISDIR(p.st_mode) && p.st_dev == st->st_dev &&
			    p.st_ino == st->st_ino)
				return 1;
		}
	return 0;
}

/* may a file whose path starts with folder first (or is the file itself,
 * last 1) be deleted as one of cat's? */
static int cat_owns(int cat, const char *first, int last)
{
	static const char *const photos[] = { "screenshots", "photos", NULL };
	static const char *const music[] = { "music", NULL };
	static const char *const videos[] = { "videos", NULL };
	static const char *const books[] = { "books", NULL };

	switch (cat) {
	case STORS_PHOTOS:
		return !last && in_list(first, photos);
	case STORS_MUSIC:
		return !last && in_list(first, music);
	case STORS_VIDEO:
		return !last && in_list(first, videos);
	case STORS_BOOKS:
		return !last && in_list(first, books);
	case STORS_OTHER:
		/* a file directly on the card, or in a folder that is no
		 * category's and no app's */
		return last || (!in_list(first, known_dirs) &&
				!in_list(first, app_dirs));
	case STORS_SAVES:
		/* child mode's saves only (docs/SECURITY.md 6.2), a file
		 * under saves-child/, never the folder itself; the parent's
		 * saves/ go only with their game's actions */
		return !last && !strcasecmp(first, "saves-child");
	default:
		/* Games, BIOS, System: never from here */
		return 0;
	}
}

int storscan_delete_item(struct storscan *s, int cat, const char *rel,
			 int dry_run, struct stors_free *freed)
{
	char buf[STORS_REL_MAX], *part, *next;
	struct stors_free f = { 0 };
	struct stat st;
	int dfd, rc = -1, first = 1;
	size_t l;

	if (freed)
		*freed = f;
	if (!s || !s->have_root || !rel)
		return -1;
	l = strlen(rel);
	/* a plain relative path: no root, no backslash, no empty, "." or
	 * ".." part (so it cannot climb out of the folder it names); and no
	 * longer than a list item holds whole (a cut path names another
	 * file, or none) */
	if (!l || l >= sizeof(((struct stors_item *)0)->path) - 1 ||
	    rel[0] == '/' || rel[l - 1] == '/' || strchr(rel, '\\'))
		return -1;
	memcpy(buf, rel, l + 1);
	dfd = open(s->root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dfd < 0)
		return -1;
	if (fstat(dfd, &st) || st.st_dev != s->root_dev)
		goto out;
	for (part = buf; ; part = next) {
		char *slash = strchr(part, '/');
		int nfd;

		if (slash)
			*slash = 0;
		next = slash ? slash + 1 : NULL;
		if (!part[0] || !strcmp(part, ".") || !strcmp(part, ".."))
			goto out;
		if (first && !cat_owns(cat, part, !next))
			goto out;
		if (!next)
			break;
		/* a real folder of the card, opened without following a
		 * link: what was checked is what is walked into */
		nfd = openat(dfd, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW |
			     O_CLOEXEC);
		if (nfd < 0 || fstat(nfd, &st) || st.st_dev != s->root_dev ||
		    (first && alias_of_protected(dfd, cat, &st))) {
			if (nfd >= 0)
				close(nfd);
			goto out;
		}
		close(dfd);
		dfd = nfd;
		first = 0;
	}
	if (fstatat(dfd, part, &st, AT_SYMLINK_NOFOLLOW) ||
	    !S_ISREG(st.st_mode) || st.st_dev != s->root_dev)
		goto out;
	/* the storage cache is the scanner's own, never a user's file */
	if (cat == STORS_OTHER && !strcmp(rel, CACHE_NAME))
		goto out;
	if (!dry_run && unlinkat(dfd, part, 0))
		goto out;
	f.bytes = (uint64_t)st.st_size;
	f.files = 1;
	rc = 0;
	/* a save state's picture goes with it (RetroArch's <state>.png,
	 * in the same folder): its bytes, not a file of its own */
	if (cat == STORS_SAVES && is_state_name(rel, part) &&
	    !is_state_thumb(part)) {
		char pic[NAME_BUF + 8];
		size_t pl = strlen(part);
		struct stat ps;

		if (pl + 5 > sizeof(pic))
			goto out;	/* no name that long has a picture */
		memcpy(pic, part, pl);
		memcpy(pic + pl, ".png", 5);
		if (!fstatat(dfd, pic, &ps, AT_SYMLINK_NOFOLLOW) &&
		    S_ISREG(ps.st_mode) && ps.st_dev == s->root_dev &&
		    (dry_run || !unlinkat(dfd, pic, 0)))
			f.bytes += (uint64_t)ps.st_size;
	}
out:
	if (dfd >= 0)
		close(dfd);
	if (freed)
		*freed = f;
	return rc;
}
