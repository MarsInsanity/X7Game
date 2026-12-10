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
 * A file is counted once, in the category of the folder it is in. The
 * card's total, used and free come from statvfs, not from the sums: the
 * file system's own overhead is part of those numbers.
 *
 * The scan is a stack of directories, never a recursive call and never
 * a follow of a link or a crossing into another device. One directory
 * entry costs one lstat; the caller's budget is checked after each one,
 * so a slow card can make a single step slow but never a whole walk.
 *
 * RetroArch (retroarch-fixed.cfg) puts saves and states in
 * /share/saves, sorted by content directory name:
 *   saves/<rom folder>/<game>.srm
 *   saves/<rom folder>/<game>.state, .state1 ... (and .state.png)
 * A game kept in its own folder (a multi-disc .m3u, for example) has
 * its content directory named after that folder, so its saves are in
 * saves/<game folder>/.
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
 * state names, the child-mode saves */
#define CACHE_VERSION	3u
#define CACHE_HDR_SIZE	80u
#define CACHE_MAGIC	"X7STOR1"

/* the walker: deep enough for a media tree, shallow enough to keep the
 * stack small and to stop a link farm from running away */
#define STORS_MAX_DEPTH	16
/* names claimed by a CD sheet in the system folder being read */
#define STORS_MAX_CLAIM	1024
/* track files met before the sheet that names them */
#define STORS_MAX_PENDING 1024
/* save states collected for "delete old" in one go */
#define STORS_MAX_STATES	2048
/* the (save folder, content name) lookup for the save pass */
#define STORS_KHASH	4096

/* a save state or a save file in the delete-old list */
struct st_state {
	char path[192];
	char grp[320];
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

	struct stors_game *games;
	int ngames;

	/* the capped lists: PHOTOS, MUSIC, VIDEO, BOOKS, OTHER */
	struct stors_item *list[STORS_CATS];
	int nlist[STORS_CATS];

	struct stors_watch watch[STORS_MAX_WATCH];
	int nwatch;

	uint64_t hash;
};

struct stors_dir {
	char rel[192];
	uint32_t depth;
	int16_t game;		/* -1, or the game whose folder this is */
	uint8_t cat;
	uint8_t level;
};

struct stors_claim {
	char name[128];
	int game;
};

struct stors_pending {
	char name[128];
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
	struct stors_dir stack[STORS_MAX_DEPTH];
	int sp;
	DIR *dir;
	char cur_rel[192];
	int cur_depth;
	int cur_cat;
	int cur_level;
	int cur_game;
	char cur_sys[24];

	/* the CD sheet bookkeeping of the system folder being read */
	struct stors_claim claim[STORS_MAX_CLAIM];
	int nclaim;
	struct stors_pending pending[STORS_MAX_PENDING];
	int npend;
	int saw_sheet;

	/* (save folder, content name) -> game, for the save pass */
	int32_t khash[STORS_KHASH];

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

static void abs_of(const struct storscan *s, const char *rel, char *dst,
		   size_t n)
{
	if (rel && rel[0])
		snprintf(dst, n, "%s/%s", s->root, rel);
	else
		snprintf(dst, n, "%s", s->root);
}

static void rel_join(char *dst, size_t n, const char *dir, const char *name)
{
	if (dir && dir[0])
		snprintf(dst, n, "%s/%s", dir, name);
	else
		snprintf(dst, n, "%s", name);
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

/* files in a rom folder that are notes, pictures or stray saves, never
 * a game of their own (the same kinds games.c hides) */
static int not_a_game(const char *name)
{
	static const char *const v[] = {
		"txt", "nfo", "xml", "json", "jpg", "jpeg", "png", "gif",
		"bmp", "pdf", "htm", "html", "srm", "sav", "cfg", "ini",
		"db", "lpl", "mcr", "mcd", "mc", "eep", "fla", "rtc",
		"auto", "sta", NULL
	};
	const char *dot;

	if (name[0] == '.')
		return 1;
	if (ext_in(name, v))
		return 1;
	dot = strrchr(name, '.');
	return dot && !strncasecmp(dot + 1, "state", 5) &&
	       !dot[6 + strspn(dot + 6, "0123456789")];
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
 * trailing spaces (the same shape games.c shows) */
static void display_name(char *dst, size_t n, const char *name)
{
	char buf[128];
	size_t len;
	int changed = 1;

	stem_of(buf, sizeof(buf), name);
	len = strlen(buf);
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
	copy_str(dst, n, buf);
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
	r->games = calloc(STORS_MAX_GAMES, sizeof(*r->games));
	if (!r->games)
		return -1;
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
	v[worst].bytes = bytes;
	v[worst].mtime = mtime;
}

static void watch_add(struct stors_result *r, const char *rel, int64_t mtime)
{
	int i;

	/* the storage cache itself lives in system/: writing it moves the
	 * folder's stamp and would make every visit look changed */
	if (!strcmp(rel, "system"))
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

static int game_new(struct storscan *s, const char *name, const char *rel,
		    const char *savedir, const char *key, int prio)
{
	struct stors_result *r = &s->work;
	struct stors_game *g;

	if (r->ngames >= STORS_MAX_GAMES) {
		s->dropped_games++;
		return -1;
	}
	g = &r->games[r->ngames];
	memset(g, 0, sizeof(*g));
	copy_str(g->sys, sizeof(g->sys), s->cur_sys);
	display_name(g->name, sizeof(g->name), name);
	copy_str(g->file, sizeof(g->file), rel);
	lower_str(g->savedir, sizeof(g->savedir), savedir);
	lower_str(g->key, sizeof(g->key), key);
	g->key_prio = (uint8_t)prio;
	return r->ngames++;
}

static void game_add(struct storscan *s, int game, uint64_t bytes)
{
	if (game >= 0 && game < s->work.ngames)
		s->work.games[game].game_bytes += bytes;
}

/* ------------------------------------------------- the sheet bookkeeping */

static void claim_reset(struct storscan *s)
{
	s->nclaim = 0;
	s->npend = 0;
	s->saw_sheet = 0;
}

static void claim_add(struct storscan *s, const char *name, int game)
{
	int i;

	if (!name[0] || strchr(name, '/') || strchr(name, '\\') ||
	    strstr(name, ".."))
		return;
	for (i = 0; i < s->nclaim; i++)
		if (!strcasecmp(s->claim[i].name, name)) {
			if (s->claim[i].game < 0)
				s->claim[i].game = game;
			return;
		}
	if (s->nclaim >= STORS_MAX_CLAIM)
		return;
	copy_str(s->claim[s->nclaim].name, sizeof(s->claim[0].name), name);
	s->claim[s->nclaim].game = game;
	s->nclaim++;
}

static int claim_game(const struct storscan *s, const char *name)
{
	int i;

	for (i = 0; i < s->nclaim; i++)
		if (!strcasecmp(s->claim[i].name, name))
			return s->claim[i].game;
	return -1;
}

static void pending_add(struct storscan *s, const char *name, uint64_t bytes)
{
	if (s->npend >= STORS_MAX_PENDING)
		return;
	copy_str(s->pending[s->npend].name, sizeof(s->pending[0].name),
		 name);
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

/* claim the files a .cue/.gdi/.ccd/.m3u names, without reading their
 * sizes: each is added when the walker reaches it (or at the end of the
 * folder from the pending list), so a sheet with 30 tracks does not
 * cause 30 stats in one step */
static void claim_sheet(struct storscan *s, const char *abs, int game,
			int depth)
{
	char line[512], stem[128], tmp[1200];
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
			claim_add(s, p, game);
			if (ext_is(p, "cue") && !strchr(p, '/') &&
			    !strchr(p, '\\') && !strstr(p, "..")) {
				char sub[600];

				snprintf(sub, sizeof(sub), "%s", abs);
				{
					char *slash = strrchr(sub, '/');

					if (!slash)
						continue;
					*slash = 0;
					snprintf(tmp, sizeof(tmp), "%s/%s",
						 sub, p);
				}
				claim_sheet(s, tmp, game, depth + 1);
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
			w = sheet_field(&p);
			if (!w || strcasecmp(w, "FILE"))
				continue;
			w = sheet_field(&p);
			if (w) {
				claim_add(s, w, game);
				found = 1;
			}
		}
		if (!found) {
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
				claim_add(s, w, game);
		}
	}
	fclose(f);
}

/* the system folder is done: tracks met before their sheet go to the
 * game that named them; if no sheet named them at all they are games of
 * their own (some systems use .bin as the rom) */
static void resolve_pending(struct storscan *s)
{
	int i;

	for (i = 0; i < s->npend; i++) {
		const char *nm = s->pending[i].name;
		uint64_t bytes = s->pending[i].bytes;
		int g = claim_game(s, nm);

		if (g >= 0) {
			game_add(s, g, bytes);
		} else if (!s->saw_sheet &&
			   (ext_is(nm, "bin") || ext_is(nm, "img") ||
			    ext_is(nm, "raw"))) {
			char rel[600], key[128];
			int ng;

			rel_join(rel, sizeof(rel), s->cur_rel, nm);
			stem_of(key, sizeof(key), nm);
			ng = game_new(s, nm, rel, s->cur_sys, key, 1);
			if (ng >= 0)
				game_add(s, ng, bytes);
		}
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

static void key_index_build(struct storscan *s)
{
	int i;

	for (i = 0; i < STORS_KHASH; i++)
		s->khash[i] = -1;
	for (i = 0; i < s->work.ngames; i++) {
		const struct stors_game *g = &s->work.games[i];
		uint32_t h = (uint32_t)str_hash(g->savedir, g->key) &
			     (STORS_KHASH - 1);

		while (s->khash[h] >= 0)
			h = (h + 1) & (STORS_KHASH - 1);
		s->khash[h] = i;
	}
}

static int game_by_key(const struct storscan *s, const char *dir,
		       const char *key)
{
	uint32_t h = (uint32_t)str_hash(dir, key) & (STORS_KHASH - 1);
	int guard = 0;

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

static int is_state_name(const char *rel, const char *name)
{
	if (strstr(rel, "/states/"))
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
	char buf[128];
	char *dot;

	copy_str(buf, sizeof(buf), name);
	if (strstr(rel, "/states/")) {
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
	char buf[128];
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
	char dir[128], key[128], low[128], lowkey[128];
	const char *p;
	const char *slash;
	int state = is_state_name(rel, name);
	int g;

	/* child mode's own saves (docs/SECURITY.md 6.2): a sub-total of
	 * Saves, never given to a game (no action here deletes them) */
	if (!strncmp(rel, "saves-child/", 12)) {
		s->work.child_bytes += bytes;
		s->work.child_files++;
		return;
	}
	/* saves/<folder>/...: the folder is the content directory name
	 * RetroArch sorted by, or "psx" for PCSX4All. A name longer than the
	 * buffers is cut: it then matches no game, so nothing of it is ever
	 * deleted as a game's */
	p = rel + 6;		/* past "saves/" */
	slash = strchr(p, '/');
	if (!slash) {
		/* a file directly in saves/: split it, no game row */
		dir[0] = 0;
	} else {
		if ((size_t)(slash - p) >= sizeof(dir))
			return;
		memcpy(dir, p, (size_t)(slash - p));
		dir[slash - p] = 0;
	}
	lower_str(low, sizeof(low), dir);
	if (state)
		state_key(key, sizeof(key), rel, name);
	else
		save_key(key, sizeof(key), name);
	lower_str(lowkey, sizeof(lowkey), key);
	g = game_by_key(s, low, lowkey);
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

static int push_dir(struct storscan *s, const char *rel, int depth, int cat,
		    int level, int game)
{
	struct stors_dir *d;

	if (s->sp >= STORS_MAX_DEPTH || depth > STORS_MAX_DEPTH)
		return 0;
	d = &s->stack[s->sp++];
	copy_str(d->rel, sizeof(d->rel), rel);
	d->depth = (uint32_t)depth;
	d->cat = (uint8_t)cat;
	d->level = (uint8_t)level;
	d->game = (int16_t)game;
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
	char abs[600];
	struct stat st;

	abs_of(s, rel, abs, sizeof(abs));
	if (!dir_is_ours(s, abs, &st))
		return 0;
	if (!push_dir(s, rel, depth, cat, level, game))
		return 0;
	if (depth <= 2)
		watch_add(&s->work, rel, stamp_ns(&st));
	return 1;
}

/* X7DATA itself and each category root, for the cheap check */
static void watch_roots(struct storscan *s)
{
	char abs[600];
	struct stat st;
	int i;

	abs_of(s, "", abs, sizeof(abs));
	if (!stat(abs, &st))
		watch_add(&s->work, "", stamp_ns(&st));
	for (i = 0; known_dirs[i]; i++) {
		abs_of(s, known_dirs[i], abs, sizeof(abs));
		if (!stat(abs, &st))
			watch_add(&s->work, known_dirs[i],
				  stamp_ns(&st));
	}
}

/* the entries of /share that are not one of the named folders: files
 * directly on the card and unknown folders */
static void scan_root_other(struct storscan *s)
{
	char abs[600], rel[600];
	struct dirent *de;
	DIR *d;
	int i;
	struct stat st;

	abs_of(s, "", abs, sizeof(abs));
	d = opendir(abs);
	if (!d)
		return;
	while ((de = readdir(d))) {
		int known = 0;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		snprintf(rel, sizeof(rel), "%s", de->d_name);
		abs_of(s, rel, abs, sizeof(abs));
		if (lstat(abs, &st))
			continue;
		if (S_ISLNK(st.st_mode) || st.st_dev != s->root_dev)
			continue;
		for (i = 0; known_dirs[i]; i++)
			if (!strcmp(de->d_name, known_dirs[i])) {
				known = 1;
				break;
			}
		if (known)
			continue;
		if (S_ISDIR(st.st_mode)) {
			push_dir(s, rel, 1, STORS_OTHER, LV_CAT, -1);
			watch_add(&s->work, rel, stamp_ns(&st));
		} else if (S_ISREG(st.st_mode)) {
			cat_add(&s->work, STORS_OTHER, (uint64_t)st.st_size);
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
		s->progress = s->phase * 1000 / STORS_CATS;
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
		char abs[600];

		abs_of(s, d.rel, abs, sizeof(abs));
		s->dir = opendir(abs);
		if (!s->dir)
			continue;
		copy_str(s->cur_rel, sizeof(s->cur_rel), d.rel);
		s->cur_depth = (int)d.depth;
		s->cur_cat = d.cat;
		s->cur_level = d.level;
		s->cur_game = d.game;
		if (d.level == LV_SYS) {
			copy_str(s->cur_sys, sizeof(s->cur_sys),
				 base_name(d.rel));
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
}

/* one regular file in a game folder: its size, and the startable file
 * whose name the emulators use for saves */
static void game_folder_file(struct storscan *s, const char *name,
			     uint64_t bytes)
{
	struct stors_game *g;

	if (s->cur_game < 0 || s->cur_game >= s->work.ngames)
		return;
	g = &s->work.games[s->cur_game];
	g->game_bytes += bytes;
	if (startable_prio(name) > g->key_prio) {
		char key[128];

		stem_of(key, sizeof(key), name);
		lower_str(g->key, sizeof(g->key), key);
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
		char key[128];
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
	if (not_a_game(name))
		return;
	{
		char key[128];

		stem_of(key, sizeof(key), name);
		g = game_new(s, name, rel, s->cur_sys, key, 1);
		game_add(s, g, bytes);
	}
}

/* one entry while walking: count it, then act for the level it is in */
static void one_entry(struct storscan *s, const struct dirent *de)
{
	char rel[600], abs[600];
	const char *name = de->d_name;
	struct stat st;
	int depth = s->cur_depth + 1;

	if (!strcmp(name, ".") || !strcmp(name, ".."))
		return;
	if ((size_t)snprintf(rel, sizeof(rel), "%s/%s", s->cur_rel, name) >=
	    sizeof(rel))
		return;
	abs_of(s, rel, abs, sizeof(abs));
	if (lstat(abs, &st))
		return;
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
				char key[128];

				lower_str(key, sizeof(key), name);
				game = game_new(s, name, rel, name, key, 0);
				level = LV_GAME;
			}
		}
		if (depth > STORS_MAX_DEPTH)
			return;
		push_dir(s, rel, depth, cat, level, game);
		if (depth <= 2)
			watch_add(&s->work, rel, stamp_ns(&st));
		return;
	}
	if (!S_ISREG(st.st_mode))
		return;
	if (!strcmp(rel, CACHE_NAME) ||
	    !strcmp(rel, CACHE_NAME ".tmp"))
		return;		/* our own bookkeeping is not user data */

	cat_add(&s->work, s->cur_cat, (uint64_t)st.st_size);
	if (s->cur_level == LV_GAME) {
		game_folder_file(s, name, (uint64_t)st.st_size);
		return;
	}
	if (s->cur_level == LV_SYS) {
		system_entry(s, rel, name, abs, &st);
		return;
	}
	/* LV_CAT */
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
	de = readdir(s->dir);
	if (!de) {
		end_dir(s);
		return;
	}
	one_entry(s, de);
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
		hash_u64(&h, g->key_prio);
	}
	for (i = 0; i < (int)(sizeof(list_cats) / sizeof(list_cats[0])); i++) {
		int c = list_cats[i];

		hash_u64(&h, (uint64_t)r->nlist[c]);
		for (j = 0; j < r->nlist[c]; j++) {
			hash_str(&h, r->list[c][j].path);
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
	put_u64(f, 0);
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

int storscan_save_cache(struct storscan *s)
{
	char tmp[360];
	FILE *f;
	int i, j, ok;

	if (!s->have_root || !s->view.games || s->scanning || s->saving)
		return 0;
	snprintf(tmp, sizeof(tmp), "%s.tmp", s->cache);
	f = fopen(tmp, "wb");
	if (!f)
		return 0;
	cache_header(f, &s->view);
	for (i = 0; i < STORS_CATS; i++) {
		put_u64(f, s->view.cats[i].bytes);
		put_u32(f, s->view.cats[i].files);
	}
	put_u64(f, s->view.saves_bytes);
	put_u64(f, s->view.states_bytes);
	put_u64(f, s->view.child_bytes);
	put_u32(f, s->view.child_files);
	for (i = 0; i < s->view.ngames; i++) {
		const struct stors_game *g = &s->view.games[i];

		put_str(f, g->sys);
		put_str(f, g->name);
		put_str(f, g->file);
		put_str(f, g->savedir);
		put_str(f, g->key);
		put_u64(f, g->game_bytes);
		put_u64(f, g->save_bytes);
		put_u64(f, g->state_bytes);
		put_u32(f, g->saves);
		put_u32(f, g->states);
		put_u32(f, g->key_prio);
	}
	for (i = 0; i < (int)(sizeof(list_cats) / sizeof(list_cats[0])); i++) {
		int c = list_cats[i];

		for (j = 0; j < s->view.nlist[c]; j++) {
			put_u64(f, s->view.list[c][j].bytes);
			put_u64(f, (uint64_t)s->view.list[c][j].mtime);
			put_str(f, s->view.list[c][j].path);
		}
	}
	for (i = 0; i < s->view.nwatch; i++) {
		put_u64(f, (uint64_t)s->view.watch[i].mtime);
		put_str(f, s->view.watch[i].path);
	}
	ok = !ferror(f) && !fflush(f) && !fsync(fileno(f));
	if (fclose(f))
		ok = 0;
	if (!ok || rename(tmp, s->cache)) {
		unlink(tmp);
		return 0;
	}
	return 1;
}

int storscan_load_cache(struct storscan *s)
{
	char path[360], magic[9], pad[4];
	uint32_t version, hdr, ngames, nwatch, nl[5];
	uint64_t card_total, hash, when, extra;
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
	    get_u64(f, &when) || get_u64(f, &extra))
		goto bad;
	(void)when;
	(void)extra;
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
	    get_u32(f, &s->view.child_files))
		goto bad;
	for (i = 0; i < (int)ngames; i++) {
		struct stors_game *g = &s->view.games[i];
		uint32_t v;

		if (get_str(f, g->sys, sizeof(g->sys)) ||
		    get_str(f, g->name, sizeof(g->name)) ||
		    get_str(f, g->file, sizeof(g->file)) ||
		    get_str(f, g->savedir, sizeof(g->savedir)) ||
		    get_str(f, g->key, sizeof(g->key)) ||
		    get_u64(f, &g->game_bytes) || get_u64(f, &g->save_bytes) ||
		    get_u64(f, &g->state_bytes) || get_u32(f, &g->saves) ||
		    get_u32(f, &g->states) || get_u32(f, &v))
			goto bad;
		g->key_prio = (uint8_t)v;
	}
	s->view.ngames = (int)ngames;
	for (i = 0; i < (int)(sizeof(list_cats) / sizeof(list_cats[0])); i++) {
		int c = list_cats[i];

		for (j = 0; j < (int)nl[i]; j++) {
			uint64_t b, m;

			if (get_u64(f, &b) || get_u64(f, &m) ||
			    get_str(f, s->view.list[c][j].path,
				    sizeof(s->view.list[c][j].path)))
				goto bad;
			s->view.list[c][j].bytes = b;
			s->view.list[c][j].mtime = (int64_t)m;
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
	(void)used;
	(void)freeb;
	if (total != s->view.card_total)
		return 1;
	if (s->view.nwatch == 0)
		return 1;
	for (i = 0; i < s->view.nwatch; i++) {
		abs_of(s, s->view.watch[i].path, abs, sizeof(abs));
		if (lstat(abs, &st) || !S_ISDIR(st.st_mode) ||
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
	s->sp = 0;
	s->scanning = 0;
	s->progress = 999;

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
		/* same card, same files: the cache on screen was right */
		result_free(&s->work);
		s->have_work = 0;
		s->changed = 0;
		s->progress = 1000;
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
	s->sp = 0;
	s->dir = NULL;
	abs_of(s, "", abs, sizeof(abs));
	if (stat(abs, &st) || !S_ISDIR(st.st_mode) ||
	    storscan_card(s, &total, &used, &freeb)) {
		s->have_work = 0;
		result_free(&s->work);
		return;
	}
	(void)used;
	(void)freeb;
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
	s->sp = 0;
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

		if (r && r[0])
			snprintf(s->root, sizeof(s->root), "%s/share", r);
		else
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
	abs_of(s, "", abs, sizeof(abs));
	if (!stat(abs, &st) && S_ISDIR(st.st_mode)) {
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
	abs_of(s, "", abs, sizeof(abs));
	if (statvfs(abs, &v) || !v.f_blocks)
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
	abs_of(s, rel, abs, sizeof(abs));
	d = opendir(abs);
	if (!d)
		return -1;
	while ((de = readdir(d))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if ((size_t)snprintf(child, sizeof(child), "%s/%s", rel,
				    de->d_name) >= sizeof(child)) {
			rc = -1;
			continue;
		}
		abs_of(s, child, abs, sizeof(abs));
		if (lstat(abs, &st) || st.st_dev != s->root_dev)
			continue;
		if (S_ISLNK(st.st_mode) || S_ISFIFO(st.st_mode) ||
		    S_ISSOCK(st.st_mode) || S_ISCHR(st.st_mode) ||
		    S_ISBLK(st.st_mode))
			continue;
		if (S_ISDIR(st.st_mode)) {
			if (clear_walk(s, child, depth + 1, dry, out))
				rc = -1;
			if (!dry)
				rmdir(abs);	/* empty now, or it stays */
		} else if (S_ISREG(st.st_mode)) {
			if (!dry && unlink(abs)) {
				rc = -1;
				continue;
			}
			out->bytes += (uint64_t)st.st_size;
			out->files++;
		}
	}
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
	struct stors_free f = { 0, 0 };
	int rc = 0, i;

	if (freed)
		*freed = f;
	if (!s || !s->have_root)
		return -1;
	for (i = 0; dirs[i]; i++) {
		char abs[600];
		struct stat st;

		abs_of(s, dirs[i], abs, sizeof(abs));
		if (lstat(abs, &st) || !S_ISDIR(st.st_mode) ||
		    st.st_dev != s->root_dev)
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
	char dir[160], key[128];
	const char *slash;

	if (*n >= STORS_MAX_STATES)
		return;
	slash = strrchr(rel, '/');
	if (!slash)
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

static void state_collect(struct storscan *s, const char *rel, int depth,
			  struct st_state *v, int *n)
{
	char abs[600], child[600];
	struct dirent *de;
	struct stat st;
	DIR *d;

	if (depth > 12)
		return;
	abs_of(s, rel, abs, sizeof(abs));
	d = opendir(abs);
	if (!d)
		return;
	while ((de = readdir(d))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if ((size_t)snprintf(child, sizeof(child), "%s/%s", rel,
				    de->d_name) >= sizeof(child))
			continue;
		abs_of(s, child, abs, sizeof(abs));
		if (lstat(abs, &st) || st.st_dev != s->root_dev)
			continue;
		if (S_ISLNK(st.st_mode) || S_ISFIFO(st.st_mode) ||
		    S_ISSOCK(st.st_mode))
			continue;
		if (S_ISDIR(st.st_mode))
			state_collect(s, child, depth + 1, v, n);
		else if (S_ISREG(st.st_mode) &&
			 is_state_name(child, de->d_name) &&
			 !is_state_thumb(de->d_name))
			state_collect_add(v, n, child, de->d_name,
					  (uint64_t)st.st_size,
					  stamp_ns(&st));
	}
	closedir(d);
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
	struct stors_free f = { 0, 0 };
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
	state_collect(s, "saves", 0, v, &n);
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

				abs_of(s, v[k].path, abs, sizeof(abs));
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
				if (!lstat(thumb, &st) && S_ISREG(st.st_mode) &&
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

/* walk saves/ for the files save_match() would give to g: the save
 * files (STORS_DEL_SAVES) and the states with their pictures
 * (STORS_DEL_STATES); counted (dry) or removed */
static int game_walk(struct storscan *s, const char *rel, int depth,
		     const struct stors_game *g, int what, int dry,
		     struct stors_free *out)
{
	char abs[600], child[600];
	struct dirent *de;
	struct stat st;
	DIR *d;
	int rc = 0;

	if (depth > 12)
		return -1;
	abs_of(s, rel, abs, sizeof(abs));
	d = opendir(abs);
	if (!d)
		return depth ? -1 : 0;	/* no saves/ at all: nothing to do */
	while ((de = readdir(d))) {
		char dir[128], key[128], low[128], lowkey[128];
		const char *p, *slash;
		int state;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if ((size_t)snprintf(child, sizeof(child), "%s/%s", rel,
				    de->d_name) >= sizeof(child))
			continue;
		abs_of(s, child, abs, sizeof(abs));
		if (lstat(abs, &st) || st.st_dev != s->root_dev ||
		    S_ISLNK(st.st_mode))
			continue;
		if (S_ISDIR(st.st_mode)) {
			if (game_walk(s, child, depth + 1, g, what, dry, out))
				rc = -1;
			continue;
		}
		if (!S_ISREG(st.st_mode))
			continue;
		/* the same split as the scan's (save_match()) */
		p = child + 6;		/* past "saves/" */
		slash = strchr(p, '/');
		if (!slash || (size_t)(slash - p) >= sizeof(dir))
			continue;
		memcpy(dir, p, (size_t)(slash - p));
		dir[slash - p] = 0;
		lower_str(low, sizeof(low), dir);
		state = is_state_name(child, de->d_name);
		if (state)
			state_key(key, sizeof(key), child, de->d_name);
		else
			save_key(key, sizeof(key), de->d_name);
		lower_str(lowkey, sizeof(lowkey), key);
		if (strcmp(low, g->savedir) || strcmp(lowkey, g->key))
			continue;
		if (!(what & (state ? STORS_DEL_STATES : STORS_DEL_SAVES)))
			continue;
		if (!dry && unlink(abs)) {
			rc = -1;
			continue;
		}
		out->bytes += (uint64_t)st.st_size;
		out->files++;
	}
	closedir(d);
	return rc;
}

int storscan_delete_game_saves(struct storscan *s, const struct stors_game *g,
			       int what, int dry_run, struct stors_free *freed)
{
	struct stors_free f = { 0, 0 };
	char dir[512];
	struct dirent *de;
	struct stat st;
	DIR *d;
	int rc;

	if (freed)
		*freed = f;
	if (!s || !s->have_root || !g || !g->key[0] || !g->savedir[0])
		return -1;
	/* only saves/<its folder>/ (the folder's name as on the card: the
	 * scan keeps it lowercased); never saves-child/ */
	abs_of(s, "saves", dir, sizeof(dir));
	d = opendir(dir);
	if (!d)
		return 0;	/* no saves at all: nothing to do */
	rc = 0;
	while ((de = readdir(d))) {
		char low[128], rel[300];

		if (de->d_name[0] == '.')
			continue;
		lower_str(low, sizeof(low), de->d_name);
		if (strcmp(low, g->savedir))
			continue;
		snprintf(rel, sizeof(rel), "saves/%s", de->d_name);
		/* a real folder on the card, as the walk below wants it */
		abs_of(s, rel, dir, sizeof(dir));
		if (lstat(dir, &st) || !S_ISDIR(st.st_mode) ||
		    st.st_dev != s->root_dev)
			continue;
		if (game_walk(s, rel, 1, g, what, dry_run, &f))
			rc = -1;
	}
	closedir(d);
	if (freed)
		*freed = f;
	return rc;
}
