// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * games - the data: the systems of /usr/share/x7game/systems.txt (ported
 * from x7-browser.c), their display names and models, and the games of a
 * system in /share/roms/<folder>.
 *
 * A system's display name is the name column of systems.txt;
 * the model id is the folder, except the "Arcade" system: its folder
 * is mame, its model the MAME cabinet called arcade.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "arcadedb.h"
#include "emus.h"
#include "colors.h"
#include "foldermodel.h"
#include "games.h"
#include "gamelist.h"
#include "i18n.h"
#include "labels.h"
#include "ports.h"
#include "positions.h"
#include "security.h"
#include "settings.h"
#include "toast.h"

#define SYSTEMS_FILE	G_SYSTEMS_FILE
#define MODELS_DIR	"/usr/share/x7game/frontend/models"
#define SHARE_LOW	(8ULL << 20)

static struct gsystem sys[G_SLOTS];	/* G_FAV: the Favorites entry */
static int nsys;				/* every system with an emulator */
static struct gcount cnt[G_MAX_SYSTEMS];	/* their counts (G_PORTS) */
unsigned games_counts_gen;
int shown[G_SHOWN_MAX];		/* the ones with at least 1 game */
int nshown;
static void fav_invalidate(void);

/* the models, loaded lazily and kept (all but the current one are freed
 * before a game is launched); keyed by the system's own index, so a
 * delete that shifts the shown list leaves them in place */
static struct x7_system model_store[G_SLOTS];
static int model_loaded[G_SLOTS];
static int model_failed[G_SLOTS];	/* bad file or no memory */

/* the game lists, built when a system is first opened and kept; keyed
 * by the system's own index, as the models are. The whole list of a system
 * (allbuf: its games and its category folders, grouped by the folder they
 * are in) is one block; lists[]/listn[] are the slice of the folder that
 * is open (the top level at first), which is the list every page reads.
 * flat[] is the search's copy (games only, by name), made when asked for and
 * only when the list has folders or favourites. */
struct ggame *lists[G_SLOTS];
unsigned games_lists_gen;
int listn[G_SLOTS];
static struct ggame *allbuf[G_SLOTS];
static int alln[G_SLOTS];
static struct ggame *flat[G_SLOTS];
static int flatn[G_SLOTS];
static int ndirs[G_SLOTS];
/* the open folder: its path below the system's folder, "" at the top. It
 * outlives the list: a list made again (a reload, a delete) opens it
 * again, or the nearest folder above it that still has games */
static char curdir[G_SLOTS][G_KEY_MAX + 1];
/* the length of the system's folder path the list was made under (a
 * game's path below it starts after that and a '/') */
static size_t basel[G_SLOTS];

/* the cached labels are keyed by the game's place in its list: with the
 * list gone, or another folder's list there, they would show the wrong
 * picture - the slots of the system si go */
static void drop_labels(int si)
{
	int j;

	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si) {
			free(lslot[j].px);
			lslot[j].live = 0;
		}
	labels_preview_drop(si);
}

static int only_si = -1;	/* the system whose list is one game
				   (games_only()), -1 none */

/* the list of the system si goes (the open folder is remembered) */
static void list_drop(int si)
{
	if (only_si == si)
		only_si = -1;
	free(allbuf[si]);
	free(flat[si]);
	allbuf[si] = flat[si] = NULL;
	alln[si] = flatn[si] = ndirs[si] = 0;
	lists[si] = NULL;
	listn[si] = 0;
}

/* the open folder's slice of the whole list: the entries whose folder is
 * curdir (they are together: by_tree()). A folder that has no entry any
 * more (a delete took the last game, a switch hid them) opens the nearest
 * one above it that has */
static void view_set(int si)
{
	size_t bl = basel[si];
	char *cd = curdir[si];

	for (;;) {
		size_t cl = strlen(cd);
		int i, lo = -1, hi = 0;

		for (i = 0; i < alln[si]; i++) {
			const struct ggame *g = &allbuf[si][i];

			if (g->plen == cl &&
			    !memcmp(g->file + bl + 1, cd, cl)) {
				if (lo < 0)
					lo = i;
				hi = i + 1;
			} else if (lo >= 0) {
				break;
			}
		}
		if (lo >= 0 || !cl) {
			lists[si] = allbuf[si] + (lo < 0 ? 0 : lo);
			listn[si] = lo < 0 ? 0 : hi - lo;
			return;
		}
		/* up one folder */
		{
			char *slash = strrchr(cd, '/');

			if (slash)
				*slash = 0;
			else
				cd[0] = 0;
		}
	}
}

/* show the folder <dir> of the system si (its slice, the labels of the
 * old one gone) */
static void view_open(int si, const char *dir)
{
	/* <dir> may be curdir[si] itself (going up): no snprintf from a
	 * buffer into itself */
	if (dir != curdir[si])
		snprintf(curdir[si], sizeof(curdir[si]), "%s", dir);
	view_set(si);
	drop_labels(si);
	games_lists_gen++;
}
/* a list could not be built for lack of memory: remembered until the
 * next games_reload()/games_init() so a frame loop does not rescan and
 * log it every call (views.c asks every frame) */
static int list_failed[G_SLOTS];
static int model_there(const char *id);

/* ------------------------------------------------------------ favourites
 *
 * The favourites of each system as its gamelist says (ggame.fav), kept
 * by rom folder: the cache file holds them from one start to the next,
 * the background count fills them, and a switch in the options panel
 * changes one. Favorites (the entry on Home) is their list. In child mode
 * all of this is the child's own favorites (sec_keep_shown()), and none of
 * it is written to the cache. */
struct gfav {
	char entry[G_ENTRY_MAX];	/* the game's entry key */
	char name[128];			/* its shown name */
};
struct favsys {
	char folder[32];
	struct gfav *v;
	int n, cap;
};
static struct favsys favs[G_SLOTS];
static int nfavsys;
static int fav_total;
static unsigned fav_gen = 1;	/* bumped when the store changes */
static unsigned fav_list_gen;	/* the Favorites list is from fav_gen */
static int fav_lang = -1;

static struct favsys *fav_find(const char *folder, int make)
{
	int i;

	for (i = 0; i < nfavsys; i++)
		if (!strcmp(favs[i].folder, folder))
			return &favs[i];
	if (!make || nfavsys >= G_SLOTS)
		return NULL;
	i = nfavsys++;
	memset(&favs[i], 0, sizeof(favs[i]));
	snprintf(favs[i].folder, sizeof(favs[i].folder), "%s", folder);
	return &favs[i];
}

static void fav_folder_clear(const char *folder)
{
	struct favsys *f = fav_find(folder, 0);

	if (!f)
		return;
	fav_total -= f->n;
	f->n = 0;
	fav_gen++;
}

int games_fav_clear(void)
{
	int i;

	for (i = 0; i < nfavsys; i++)
		free(favs[i].v);
	memset(favs, 0, sizeof(favs));
	nfavsys = 0;
	fav_total = 0;
	fav_gen++;
	return 0;
}

int games_fav_add(const char *folder, const char *entry, const char *name)
{
	struct favsys *f;
	struct gfav *nf;
	size_t el, nl;

	if (!folder || !folder[0] || !entry || !entry[0] || !name)
		return -1;
	el = strlen(entry);
	nl = strlen(name);
	if (el >= G_ENTRY_MAX || nl >= sizeof(((struct gfav *)0)->name))
		return -1;
	if (fav_total >= G_FAV_MAX)
		return -1;
	f = fav_find(folder, 1);
	if (!f)
		return -1;
	if (f->n == f->cap) {
		int nc = f->cap ? f->cap * 2 : 8;

		nf = realloc(f->v, (size_t)nc * sizeof(*nf));
		if (!nf)
			return -1;
		f->v = nf;
		f->cap = nc;
	}
	memcpy(f->v[f->n].entry, entry, el + 1);
	memcpy(f->v[f->n].name, name, nl + 1);
	f->n++;
	fav_total++;
	fav_gen++;
	return 0;
}

int games_fav_count(const char *folder)
{
	struct favsys *f = folder ? fav_find(folder, 0) : NULL;

	return f ? f->n : 0;
}

int games_fav_get(const char *folder, int k, char *entry, size_t en,
		  char *name, size_t nn)
{
	struct favsys *f = folder ? fav_find(folder, 0) : NULL;

	if (!f || k < 0 || k >= f->n)
		return -1;
	if (entry && en)
		snprintf(entry, en, "%s", f->v[k].entry);
	if (name && nn)
		snprintf(name, nn, "%s", f->v[k].name);
	return 0;
}

/* the store's entry of a game of folder, changed in place (a rename) */
static void fav_rename(const char *folder, const char *entry,
		       const char *newname)
{
	struct favsys *f = fav_find(folder, 0);
	int i;

	if (!f || !entry)
		return;
	for (i = 0; f && i < f->n; i++)
		if (!strcmp(f->v[i].entry, entry)) {
			snprintf(f->v[i].name, sizeof(f->v[i].name), "%s",
				 newname);
			fav_gen++;
			return;
		}
}

static void fav_remove(const char *folder, const char *entry)
{
	struct favsys *f = fav_find(folder, 0);
	int i;

	if (!f || !entry)
		return;
	for (i = 0; i < f->n; i++)
		if (!strcmp(f->v[i].entry, entry)) {
			memmove(&f->v[i], &f->v[i + 1],
				(size_t)(f->n - i - 1) * sizeof(f->v[0]));
			f->n--;
			fav_total--;
			fav_gen++;
			return;
		}
}

/* the Favorites entry's system record: a system not in systems.txt, its
 * model <id>.x7s as any other's */
static struct gsystem *fav_sys(void)
{
	struct gsystem *s = &sys[G_FAV];

	if (!s->folder[0]) {
		memset(s, 0, sizeof(*s));
		snprintf(s->folder, sizeof(s->folder), "%s", "favorites");
		s->has_model = model_there(s->folder);
	}
	if (fav_lang != i18n_current()) {
		fav_lang = i18n_current();
		snprintf(s->name, sizeof(s->name), "%s", T("Favorites"));
	}
	return s;
}

/* the favourites of the shown card systems, as Favorites counts them */
static int fav_shown_n(void)
{
	int i, n = 0;

	for (i = 0; i < nsys; i++) {
		if (sys[i].ngames <= 0 || ports_is(sys[i].folder))
			continue;
		n += games_fav_count(sys[i].folder);
		if (n >= G_FAV_MAX)
			return G_FAV_MAX;
	}
	return n;
}

/* prefix every absolute path with $X7FE_ROOT in a headless build */
void path_of(char *dst, size_t n, const char *path)
{
#ifdef X7_HEADLESS
	const char *root = getenv("X7FE_ROOT");

	if (root && root[0]) {
		snprintf(dst, n, "%s%s", root, path);
		return;
	}
#endif
	snprintf(dst, n, "%s", path);
}

static int emu_installed(const char *emu)
{
#ifdef X7_HEADLESS
	const char *missing = getenv("X7FE_EMU_MISSING"), *p;

	for (p = missing; p && *p;) {
		size_t n = strcspn(p, ",");

		if (strlen(emu) == n && !strncmp(p, emu, n))
			return 0;
		p += n + (p[n] == ',');
	}
	return 1;
#else
	char path[256];

	if (!strcmp(emu, "pcsx4all"))
		return access("/usr/bin/pcsx4all", X_OK) == 0;
	snprintf(path, sizeof(path), "/usr/lib/libretro/%s_libretro.so", emu);
	return access(path, R_OK) == 0;
#endif
}

int games_emu_there(const char *emu)
{
	return emu_installed(emu);
}

static int save_like(const char *name);

/* What a system folder lists that others hide (x7-browser.c's the same):
 * ROMS_MD its .md files are roms (picodrive runs them; Sega Pico games are
 * .md too), everywhere else .md is Markdown, a read-me and never a game;
 * ROMS_P8 its .p8.png files are PICO-8 carts (the cart is a picture with
 * the game in it), everywhere else a .png is a picture. (.bin and .gen are
 * no skipped extension: listed as is)
 * ROMS_MCD its .mcd files are games (PocketStation), everywhere else a
 * memory card;
 * ROMS_SCUMMVM, ROMS_PAK, ROMS_DOS only some files are games, the rest is a
 * game's data (only_roms());
 * ROMS_J2ME a .jad beside the .jar of its name is that game. */
#define ROMS_MD		1
#define ROMS_P8		2
#define ROMS_MCD	4
#define ROMS_SCUMMVM	8
#define ROMS_PAK	16
#define ROMS_DOS	32
#define ROMS_J2ME	64

static int md_roms(const char *folder)
{
	static const struct {
		const char *folder;
		int md;
	} rules[] = {
		/* i18n: no */	/* folder names */
		{ "megadrive", ROMS_MD }, { "pico", ROMS_MD },
		/* i18n: no */
		{ "pico8", ROMS_P8 }, { "pocketstation", ROMS_MCD },
		/* i18n: no */
		{ "scummvm", ROMS_SCUMMVM }, { "openbor", ROMS_PAK },
		/* i18n: no */
		{ "dos", ROMS_DOS }, { "j2me", ROMS_J2ME },
	};
	size_t i;

	for (i = 0; i < sizeof(rules) / sizeof(rules[0]); i++)
		if (!strcmp(folder, rules[i].folder))
			return rules[i].md;
	return 0;
}

/* the only files that are games there, by extension (separated by spaces);
 * NULL: every file that is not hidden */
static const char *only_roms(int md)
{
	if (md & ROMS_SCUMMVM)
		return "scummvm";	/* i18n: no */
	if (md & ROMS_PAK)
		return "pak";		/* i18n: no */
	if (md & ROMS_DOS)
		/* i18n: no */
		return "zip dosz exe com bat iso chd cue ins img ima vhd jrc "
		       "tc m3u m3u8 conf";
	return NULL;
}

/* the extension of name is one of list's (separated by spaces) */
static int ext_in_list(const char *name, const char *list)
{
	const char *dot = strrchr(name, '.');
	size_t n, k;

	if (!dot)
		return 0;
	n = strlen(++dot);
	for (; *list; list += k + (list[k] == ' ')) {
		k = strcspn(list, " ");
		if (k == n && !strncasecmp(list, dot, n))
			return 1;
	}
	return 0;
}

/* a PICO-8 cart stored as a picture: name.p8.png */
static int p8_png(const char *name)
{
	size_t n = strlen(name);

	return n > 7 && !strcasecmp(name + n - 7, ".p8.png");
}

/* the extension at <dot> in lower case, "" when it is longer than any that
 * is looked for: every file of the card is compared with some forty of them */
static void ext_lower(const char *dot, char ext[8])
{
	int i;

	for (i = 0; i < 7 && dot[1 + i]; i++)
		ext[i] = (char)(dot[1 + i] >= 'A' && dot[1 + i] <= 'Z' ?
				dot[1 + i] + 32 : dot[1 + i]);
	ext[dot[1 + i] ? 0 : i] = 0;
}

/* <ext> (ext_lower()) is one of list's */
static int ext_among(const char *ext, const char *const *list)
{
	for (; *list; list++)
		if (*ext == **list && !strcmp(ext, *list))
			return 1;
	return 0;
}

/* x7-browser's hidden(); md: what the folder lists that others hide
 * (md_roms()) */
static int hidden(const char *name, int md)
{
	static const char *const skip[] = {
		"txt", "nfo", "xml", "json", "jpg", "jpeg", "png", "gif", "bmp",
		"pdf", "htm", "html", "srm", "sav", "state", "cfg", "ini",
		"db", "lpl", "mcr", "mcd", "mc", "eep", "fla", "rtc", "auto",
		"sta", "state0", "state1", "state2", "state3", "state4",
		"state5", "state6", "state7", "state8", "state9", NULL,
	};
	const char *dot = strrchr(name, '.');
	char ext[8];

	if (name[0] == '.' || !strncasecmp(name, "gamelist.", 9))
		return 1;
	if (!dot)
		return 0;
	if ((md & ROMS_P8) && p8_png(name))
		return 0;
	ext_lower(dot, ext);
	if ((md & ROMS_MCD) && !strcmp(ext, "mcd"))
		return 0;
	if (ext_among(ext, skip) || (!(md & ROMS_MD) && !strcmp(ext, "md")))
		return 1;
	/* every save state slot, .state10 and up too: a save is never a
	 * game, and Delete keeps exactly what is hidden this way */
	return save_like(name);
}

/* the extensions that hold a save or a memory-card image: they are
 * never listed as a game and never removed with one */
static int save_like(const char *name)
{
	static const char *const sv[] = {
		"srm", "sav", "mcr", "mcd", "mc", "eep", "fla", "rtc",
		"auto", "sta", NULL,
	};
	const char *dot = strrchr(name, '.');
	char ext[8];

	if (!dot)
		return 0;
	ext_lower(dot, ext);
	if (ext_among(ext, sv))
		return 1;
	/* .state (the first save state slot), .state1, .state12 ... */
	return !strncasecmp(dot + 1, "state", 5) &&
	       !dot[6 + strspn(dot + 6, "0123456789")];
}

static int ext_is(const char *name, const char *ext)
{
	const char *dot = strrchr(name, '.');

	return dot && !strcasecmp(dot + 1, ext);
}

/* a CD image of some kind in the folder: the .bin & friends are tracks */
static int ext_is_image(const char *name)
{
	return ext_is(name, "cue") || ext_is(name, "m3u") ||
	       ext_is(name, "gdi") || ext_is(name, "ccd");
}

static int ext_is_track(const char *name)
{
	static const char *const tr[] = {
		"bin", "img", "sub", "sbi", "wav", "mp3", "ogg", "raw", NULL,
	};
	int i;

	for (i = 0; tr[i]; i++)
		if (ext_is(name, tr[i]))
			return 1;
	return 0;
}

struct ent {
	char name[256];
	int dir;
	int lnk;	/* a link (followed to know what it is, never into) */
};

static int by_ent(const void *a, const void *b)
{
	return strcasecmp(((const struct ent *)a)->name,
			  ((const struct ent *)b)->name);
}

/* the game sort: the names that do not start with an ASCII letter
 * (digits, symbols, non-ASCII) form the '#' group and come first, so
 * the letter groups are contiguous (views_letter_jump() jumps by the
 * same groups); within a group the comparison is case-insensitive,
 * and names that compare equal fall back to the file name, so the
 * order is stable */
int games_name_cmp(const char *a, const char *b)
{
	unsigned char ca = (unsigned char)a[0];
	unsigned char cb = (unsigned char)b[0];
	int la = (ca >= 'A' && ca <= 'Z') || (ca >= 'a' && ca <= 'z');
	int lb = (cb >= 'A' && cb <= 'Z') || (cb >= 'a' && cb <= 'z');

	if (la != lb)
		return la ? 1 : -1;
	return strcasecmp(a, b);
}

int games_cmp(const struct ggame *ga, const struct ggame *gb)
{
	int r = games_name_cmp(ga->name, gb->name);

	return r ? r : strcmp(ga->file, gb->file);
}

static int by_game(const void *a, const void *b)
{
	return games_cmp(a, b);
}

/* J2ME: a .jad beside the .jar of its name is that game: marked (dir -1)
 * in the sorted list e */
static void jad_mark(struct ent *e, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++) {
		struct ent jar;

		if (e[i].dir || !ext_in_list(e[i].name, "jad"))
			continue;
		memcpy(jar.name, e[i].name, sizeof(jar.name));
		jar.name[strlen(jar.name) - 1] = 'r';
		if (bsearch(&jar, e, n, sizeof(*e), by_ent))
			e[i].dir = -1;
	}
}

/* read a rom folder (or a game's sub-folder): the entries x7-browser
 * would show, sorted by name; md: the system is the Mega Drive one
 * (hidden()); *cd: an image extension is present.
 * *out: a malloc'd, growable array (the caller frees) - no fixed cap,
 * a full NES or GBA set holds thousands of games. NULL when the folder
 * cannot be read or memory runs out (*oom says which: 1 memory).
 * *skips (may be NULL): entries dropped because their name is too long
 * for struct ent - counted so the caller can tell the user. */
static int read_dir(const char *path, int md, struct ent **out, int *cd,
		    int *oom, int *skips)
{
	char full[1280];
	DIR *d = opendir(path);
	struct dirent *de;
	struct ent *e = NULL;
	size_t n = 0, cap = 0;
	const char *only = only_roms(md);

	*cd = 0;
	*oom = 0;
	*out = NULL;
	if (skips)
		*skips = 0;
	if (!d) {
		if (skips && errno != ENOENT)
			*skips = 1;	/* what is in it is not known */
		return 0;
	}
	while ((errno = 0, de = readdir(d))) {
		int dir, lnk = 0;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (hidden(de->d_name, md))
			continue;
		/* exFAT and FAT give the type with the name; stat() only
		 * when it is unknown, or to follow a link */
		if (de->d_type == DT_DIR || de->d_type == DT_REG) {
			dir = de->d_type == DT_DIR;
		} else if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
			struct stat st;

			snprintf(full, sizeof(full), "%s/%s", path, de->d_name);
			if (de->d_type == DT_LNK)
				lnk = 1;
			else if (!lstat(full, &st) && S_ISLNK(st.st_mode))
				lnk = 1;
			if (stat(full, &st))
				continue;
			if (S_ISDIR(st.st_mode))
				dir = 1;
			else if (S_ISREG(st.st_mode))
				dir = 0;
			else
				continue;
		} else {
			continue;
		}
		/* the label pictures live in media/: never a game */
		if (dir && !strcmp(de->d_name, "media"))
			continue;
		if (!dir && only && !ext_in_list(de->d_name, only))
			continue;	/* a game's data */
		/* a name that would not fit would start the wrong path:
		 * drop it, but say how many were dropped (silently hiding
		 * a game is worse than the truncated path we avoid) */
		if (strlen(de->d_name) >= sizeof(e[0].name)) {
			if (skips)
				(*skips)++;
			continue;
		}
		if (n == cap) {
			size_t ncap = cap ? cap * 2 : 32;
			struct ent *ne = realloc(e, ncap * sizeof(*ne));

			if (!ne) {
				free(e);
				closedir(d);
				*oom = 1;
				return 0;
			}
			e = ne;
			cap = ncap;
		}
		snprintf(e[n].name, sizeof(e[n].name), "%s", de->d_name);
		e[n].dir = dir;
		e[n].lnk = lnk;
		n++;
		if (!dir && ext_is_image(de->d_name))
			*cd = 1;
	}
	if (errno && skips)
		(*skips)++;	/* the listing stopped short */
	closedir(d);
	if (n > 1)
		qsort(e, n, sizeof(*e), by_ent);
	if (md & ROMS_J2ME) {
		size_t i, w = 0;

		jad_mark(e, n);
		for (i = 0; i < n; i++)
			if (e[i].dir >= 0)
				e[w++] = e[i];
		n = w;
	}
	*out = e;
	return (int)n;
}

/* the display name: the file name without its extension, then without
 * trailing (...) / [...] groups and spaces; never empty: the file name when
 * nothing is left (" (USA).nes") */
static void display_name(char *dst, size_t n, const char *file)
{
	char buf[256];
	char *dot, *open;
	size_t len;
	int changed = 1;

	snprintf(buf, sizeof(buf), "%s", file);
	/* a PICO-8 cart picture: both extensions go (celeste.p8.png) */
	if (p8_png(buf) && strlen(buf) > 7)
		buf[strlen(buf) - 7] = 0;
	else if ((dot = strrchr(buf, '.')) && dot != buf)
		*dot = 0;
	len = strlen(buf);
	while (changed) {
		changed = 0;
		while (len && buf[len - 1] == ' ') {
			buf[--len] = 0;
			changed = 1;
		}
		if (len && buf[len - 1] == ')') {
			int depth = 0;

			open = NULL;
			for (size_t i = len; i-- > 0; ) {
				if (buf[i] == ')')
					depth++;
				else if (buf[i] == '(' && --depth == 0) {
					open = buf + i;
					break;
				}
			}
			if (open) {
				len = open - buf;
				changed = 1;
			}
		} else if (len && buf[len - 1] == ']') {
			open = NULL;
			for (size_t i = len; i-- > 0; )
				if (buf[i] == '[') {
					open = buf + i;
					break;
				}
			if (open) {
				len = open - buf;
				changed = 1;
			}
		}
	}
	snprintf(dst, n, "%s", buf[0] ? buf : file);
}

/* The file the scan before the sub-folders started for a top-level folder
 * (the folder was one game, its key the folder's name): the first .m3u,
 * else .cue, .chd, .pbp, .iso, else the first file that is not a track of
 * the folder's CD image (icd). in: what read_dir() found in it. NULL: none */
static const char *legacy_start(const struct ent *in, int m, int icd)
{
	static const char *const pri[] = {
		/* i18n: no */	/* file extensions, not text */
		"m3u", "cue", "chd", "pbp", "iso", NULL,
	};
	int i, j;

	for (j = 0; pri[j]; j++)
		for (i = 0; i < m; i++)
			if (!in[i].dir && ext_is(in[i].name, pri[j]))
				return in[i].name;
	for (i = 0; i < m; i++)
		if (!in[i].dir && !(icd && ext_is_track(in[i].name)))
			return in[i].name;
	return NULL;
}

/* the length of the entry key of the game <g>, whose path below the
 * system folder is <rel>: the key is the first part of that path. A game
 * the scan made says how long (klen); one that does not (a port) has the
 * old key, the first path component */
static size_t key_len(const struct ggame *g, const char *rel)
{
	const char *slash;

	if (g->klen)
		return g->klen;
	slash = strchr(rel, '/');
	return slash ? (size_t)(slash - rel) : strlen(rel);
}

/* the entry key of the game <g> of the system folder <base>: the file's
 * name for a game in a plain file at the top level, the sub-folder's name
 * for a game kept in a folder there - the key the gamelist, the settings,
 * the positions and security.c use; deeper, the same with the path of the
 * file or of its game folder below <base> ("Category/Game.nes"), so two
 * games of one name in two folders never share a key. The game must be
 * under <base> (games_entry() has checked the same); 0 ok, -1 it is not */
static int game_key_of(const char *base, const struct ggame *g,
		       char *dst, size_t n)
{
	size_t bl = strlen(base), kl;
	const char *rel;

	if (strncmp(g->file, base, bl) || g->file[bl] != '/')
		return -1;
	rel = g->file + bl + 1;
	kl = key_len(g, rel);
	if (!kl || kl >= n || kl > strlen(rel))
		return -1;
	memcpy(dst, rel, kl);
	dst[kl] = 0;
	return 0;
}

/* child mode's rule on the games of one system: what it hides goes, and
 * the count follows (the same shape as gmeta_keep_shown()). The favorites
 * are the child's then (security.h), not the gamelist's. Outside child mode
 * every game passes, so the list is left alone */
static int sec_keep_shown(struct ggame *g, int ng, const char *base,
			  const char *folder)
{
	int i, w = 0;

	if (!sec_child_on())
		return ng;
	for (i = 0; i < ng; i++) {
		char entry[G_ENTRY_MAX];

		if (game_key_of(base, &g[i], entry, sizeof(entry)) ||
		    !sec_game_visible(folder, entry))
			continue;
		if (w != i)
			g[w] = g[i];
		g[w++].fav = (unsigned char)sec_game_fav(folder, entry);
	}
	return w;
}

/* the games of the folder <base> and of the folders below it: see
 * scan_games() further down, after the helpers it uses */
static int scan_games(const char *base, const char *folder,
		      struct ggame **out, int *nall, int sec_filter, int tree,
		      int *oom, int *skips);
static int scan_skips;		/* the entries games_tally() left out */
static int folder_kind(const char *path, int md, const char *key,
		       char *start, size_t sn);
static void other_cores_run(const char *folder, struct ggame *g, int ng);
static int scan_favs;		/* games_tally(): fill the favourite store */

/* the model id is the folder, except the "Arcade" system: its folder is
 * mame, its model the MAME cabinet called arcade */
static int ports_own_model;	/* the owner's ports.x7s is there */

static const char *model_id(const char *folder)
{
	if (ports_is(folder))
		return ports_own_model ? PORTS_MODEL : PORTS_MODEL_STANDIN;
	return strcmp(folder, "mame") ? folder : "arcade";
}

static int model_there(const char *id)
{
	char path[300], full[600];

	snprintf(path, sizeof(path), "%s/%s.x7s", MODELS_DIR, id);
	path_of(full, sizeof(full), path);
	return access(full, R_OK) == 0;
}

/* the Ports system (ports.h), after the systems of systems.txt: only when
 * the card has a port, child mode or not (the Security page lists it to
 * allow or block). Its list is read now, once, and kept as a game list
 * is (games_list() builds it again after games_reload()) */
static int ports_si = -1;	/* its index in sys[], -1 none */
static int ports_lang = -1;	/* the language its name is in */

static void ports_name(struct gsystem *s)
{
	if (ports_lang != i18n_current()) {
		ports_lang = i18n_current();
		snprintf(s->name, sizeof(s->name), "%s", T("Ports"));
	}
}

/* the Ports system with n games, no list of them yet */
static void ports_place(int n)
{
	struct gsystem *s = &sys[nsys];

	memset(s, 0, sizeof(*s));
	snprintf(s->folder, sizeof(s->folder), "%s", PORTS_FOLDER);
	ports_lang = -1;
	ports_name(s);
	snprintf(s->emu[0], sizeof(s->emu[0]), "%s", PORTS_EMU);
	s->nemu = 1;
	ports_own_model = model_there(PORTS_MODEL);
	s->has_model = model_there(model_id(PORTS_FOLDER));
	s->ngames = n;
	list_drop(nsys);
	curdir[nsys][0] = 0;
	games_lists_gen++;
	ports_si = nsys++;
}

static void ports_system(void)
{
	char path[300], full[600];
	struct ggame *g = NULL;
	int n;

	memset(&cnt[G_PORTS], 0, sizeof(cnt[G_PORTS]));
	snprintf(path, sizeof(path), "%s/%s", ROMS, PORTS_FOLDER);
	path_of(full, sizeof(full), path);
	n = scan_games(full, PORTS_FOLDER, &g, NULL, 0, 0, NULL, NULL);
	cnt[G_PORTS].files = n > 0 ? n : 0;
	if (n <= 0) {
		free(g);
		return;
	}
	ports_place(n);
	/* child mode's rule on the list read: what it hides goes */
	{
		int all = n;

		n = sec_keep_shown(g, n, full, PORTS_FOLDER);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: ports: %d on the card, %d shown, "
			"model %s\n", all, n, model_id(PORTS_FOLDER));
#else
		(void)all;
#endif
	}
	sys[ports_si].ngames = cnt[G_PORTS].games = n;
	allbuf[ports_si] = lists[ports_si] = g;
	alln[ports_si] = listn[ports_si] = n;
	basel[ports_si] = strlen(full);
}

/* the shown systems: the ones with a game, Favorites first when at least
 * one favourite can be shown */
void games_counts_show(void)
{
	int i, fn = fav_shown_n();

	nshown = 0;
	if (fn > 0) {
		struct gsystem *fs = fav_sys();

		fs->ngames = fn;
		shown[nshown++] = G_FAV;
	}
	for (i = 0; i < nsys; i++)
		if (sys[i].ngames > 0)
			shown[nshown++] = i;
}

const char *games_count_folder(int i)
{
	if (i == G_PORTS)
		return PORTS_FOLDER;
	return i >= 0 && i < (ports_si >= 0 ? ports_si : nsys) ?
	       sys[i].folder : NULL;
}

const struct gcount *games_count_get(int i)
{
	return &cnt[i];
}

int games_count_set(int i, const struct gcount *c)
{
	int si = i == G_PORTS ? ports_si : i, was;

	cnt[i] = *c;
	if (si < 0) {
		if (c->games <= 0)
			return 0;
		ports_place(c->games);
		return 2;
	}
	was = sys[si].ngames;
	sys[si].ngames = c->games;
	if (was == c->games)
		return 0;
	return (was > 0) != (c->games > 0) ? 2 : 1;
}

/* the counts kept from before for one folder; NULL: none */
static const struct gcount *kept_of(const struct gkept *k, const char *folder)
{
	int i;

	for (i = 0; i < k->n; i++)
		if (!strcmp(k->s[i].folder, folder))
			return &k->s[i].c;
	return NULL;
}

#ifdef X7_HEADLESS
/* a test: no memory for this one of a cache file's favourites */
static int fav_oom(const char *entry)
{
	const char *t = getenv("X7FE_FAV_OOM");

	return t && !strcmp(t, entry);
}
#else
#define fav_oom(entry)	0
#endif

/* the favourites of a cache file, into the store: all of them, or it stays
 * as it was (-1, out of memory) */
static int kept_favs(const struct gkept *k)
{
	struct favsys was[G_SLOTS];
	int i, n = nfavsys, total = fav_total;

	memcpy(was, favs, sizeof(was));
	memset(favs, 0, sizeof(favs));
	nfavsys = fav_total = 0;
	for (i = 0; i < k->nfav; i++)
		if (fav_oom(k->fav[i].entry) ||
		    games_fav_add(k->fav[i].folder, k->fav[i].entry,
				  k->fav[i].name))
			break;
	if (i < k->nfav) {
		games_fav_clear();
		memcpy(favs, was, sizeof(favs));
		nfavsys = n;
		fav_total = total;
		return -1;
	}
	while (n-- > 0)
		free(was[n].v);
	fav_gen++;
	return 0;
}

/* games_init(), or with <k> games_init_kept() */
static int systems_init(const struct gkept *k)
{
	char full[600], toast_name[64] = "";
	FILE *f;
	char line[512];
	int long_skips = 0;

	nsys = nshown = 0;
	ports_si = -1;
	memset(list_failed, 0, sizeof(list_failed));
	memset(curdir, 0, sizeof(curdir));	/* the systems are counted again */
	/* Favorites starts over; its favourites come from the cache when k
	 * has them, else from the counting below */
	list_drop(G_FAV);
	drop_labels(G_FAV);
	memset(&sys[G_FAV], 0, sizeof(sys[G_FAV]));
	fav_lang = -1;
	fav_list_gen = 0;
	if (k) {
		if (kept_favs(k))
			return -1;
	} else
		games_fav_clear();
	path_of(full, sizeof(full), SYSTEMS_FILE);
	f = fopen(full, "re");
	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f)) {
		char folder[32], emus[G_MAX_EMU * 32], *name, *tok, *save;
		struct gsystem *s;
		int used, oom = 0, skips = 0;

		if (!strchr(line, '\n') && !feof(f)) {
			int c;

			while ((c = getc(f)) != EOF && c != '\n')
				;
			fprintf(stderr, "x7fe: games: systems.txt: a line is "
				"too long, cut: %.40s\n", line);
		}
		if (line[0] == '#' || sscanf(line, "%31s %255s %n", folder, emus, &used) < 2)
			continue;
		/* one place is kept for Ports */
		if (nsys >= G_MAX_SYSTEMS - 1) {
			fprintf(stderr, "x7fe: games: %s: left out, more than "
				"%d systems\n", folder, G_MAX_SYSTEMS - 1);
			continue;
		}
		s = &sys[nsys];
		name = line + used;
		name[strcspn(name, "\r\n")] = 0;
		memset(s, 0, sizeof(*s));
		snprintf(s->folder, sizeof(s->folder), "%s", folder);
		/* the name column of systems.txt is the display name */
		snprintf(s->name, sizeof(s->name), "%s", *name ? name : folder);
		for (tok = strtok_r(emus, ",", &save); tok;
		     tok = strtok_r(NULL, ",", &save)) {
			if (!emu_installed(tok))
				continue;
			if (s->nemu < G_MAX_EMU)
				snprintf(s->emu[s->nemu++], sizeof(s->emu[0]),
					 "%s", tok);
			else
				fprintf(stderr, "x7fe: games: %s: emulator %s "
					"left out, more than %d\n", folder, tok,
					G_MAX_EMU);
		}
		if (!s->nemu)
			continue;
		{
			char path[300];
			const char *id = model_id(folder);

			snprintf(path, sizeof(path), "%s/%s.x7s", MODELS_DIR, id);
			path_of(full, sizeof(full), path);
			s->has_model = access(full, R_OK) == 0;
		}
		/* in the list before it is counted: the arcade names find
		 * its cores by its folder (games_sys_folder()) */
		nsys++;
		if (k) {
			const struct gcount *c = kept_of(k, folder);

			if (!c) {
				fclose(f);
				return -1;
			}
			cnt[nsys - 1] = *c;
		} else {
			oom = games_tally(folder, NULL, &cnt[nsys - 1]);
			skips = scan_skips;
		}
		s->ngames = cnt[nsys - 1].games;
		long_skips += skips;
		/* a folder too big to count is not the same as an empty
		 * one: say so (stderr) and show it (a toast below) */
		if (oom) {
			fprintf(stderr, "x7fe: games: %s: out of memory, the "
				"system is hidden\n", folder);
			if (!toast_name[0])
				snprintf(toast_name, sizeof(toast_name), "%s",
					 s->name);
		}
	}
	fclose(f);
	if (!k) {
		ports_system();
		games_counts_gen++;
	} else {
		const struct gcount *c = kept_of(k, PORTS_FOLDER);

		if (!c)
			return -1;
		games_count_set(G_PORTS, c);
	}
	games_counts_show();
	if (toast_name[0])
	{
		char msg[160];

		snprintf(msg, sizeof(msg), T("Too many games to list in %s"),
			 toast_name);
		set_toast(msg);
	}
	/* entries whose names would not fit struct ent (or whose path would
	 * not fit a key, or past the cap of games in folders) were dropped:
	 * one line for the whole card, the way an OOM hide is reported. A new
	 * toast string would need an i18n key (strings.tsv), so stderr is
	 * the diagnostic here */
	if (long_skips)
		fprintf(stderr, "x7fe: games: %d entries skipped: names too "
			"long, or too many in folders\n", long_skips);
#ifdef X7_HEADLESS
	{
		int i, models = 0;

		for (i = 0; i < nsys; i++)
			if (sys[i].ngames > 0)
				models += sys[i].has_model;
		fprintf(stderr, "x7fe: systems: %d of %d shown, %d with a "
			"model:", nshown, nsys, models);
		for (i = 0; i < nsys; i++)
			fprintf(stderr, " %s=%d%s", sys[i].folder, sys[i].ngames,
				sys[i].has_model ? "" : "(no model)");
		fprintf(stderr, "\n");
	}
#endif
	return 0;
}

int games_init(void)
{
	return systems_init(NULL);
}

int games_init_kept(const struct gkept *k)
{
	return systems_init(k);
}

/* the process looked at the card: take its counts and favourites into the
 * running menu (nothing on the card is read here), then show them.
 * 2: the shown systems may have changed (as when one comes or goes); -1:
 * nothing is taken */
int games_kept_take(const struct gkept *k)
{
	int i;

	for (i = 0; i < G_MAX_SYSTEMS; i++) {
		const char *folder = games_count_folder(i);

		if (folder && !kept_of(k, folder))
			return -1;
	}
	if (kept_favs(k))
		return -1;
	for (i = 0; i < G_MAX_SYSTEMS; i++) {
		const char *folder = games_count_folder(i);

		if (folder)
			games_count_set(i, kept_of(k, folder));
	}
	fav_invalidate();
	games_counts_show();
	return 2;
}

const struct gsystem *games_sys_folder(const char *folder)
{
	int i;

	for (i = 0; i < nsys; i++)
		if (!strcmp(sys[i].folder, folder))
			return &sys[i];
	return NULL;
}

int games_nshown(void)
{
	return nshown;
}

const struct gsystem *games_get(int i)
{
	if (i < 0 || i >= nshown)
		return NULL;
	/* "Ports" and "Favorites" are words: in the language shown now */
	if (shown[i] == G_FAV)
		return fav_sys();
	if (shown[i] == ports_si)
		ports_name(&sys[ports_si]);
	return &sys[shown[i]];
}

int games_is_favorites(int i)
{
	return i >= 0 && i < nshown && shown[i] == G_FAV;
}

int games_game_sys(int i, int g)
{
	int si, own, j;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (si != G_FAV)
		return i;
	if (!lists[si] || g < 0 || g >= listn[si])
		return -1;
	own = lists[si][g].osys;
	for (j = 0; j < nshown; j++)
		if (shown[j] == own)
			return j;
	return -1;
}

/* the system's own index behind the i-th shown system: the caches
 * (models, lists, label slots) are keyed by it, so a delete that
 * shifts the shown list leaves them in place. -1 no such system */
int games_sys_index(int i)
{
	if (i < 0 || i >= nshown)
		return -1;
	return shown[i];
}

int games_total(void)
{
	return nsys;
}

/* the i-th system the card has (0..games_total()-1), shown or not, in
 * the order of systems.txt: the Security page lists them all */
const struct gsystem *games_sys(int i)
{
	if (i < 0 || i >= nsys)
		return NULL;
	if (i == ports_si)
		ports_name(&sys[ports_si]);
	return &sys[i];
}

static int scan_unhidden;	/* games_scan_all(): Customization hides nothing */
static struct gscan_diag *scan_diag;

/* the games of one system folder as the card holds them, with only
 * Customization's hiding (gmeta.h) and no child mode's rule: the
 * Security page needs the games child mode hides now, to allow them.
 * Every game of every folder, no folder entries. The list is malloc'd
 * (the caller frees); the count comes back, or -1 out of memory or the
 * folder is not one of the card's systems */
int games_scan_folder(const char *folder, struct ggame **out)
{
	char path[300], full[600];
	int n, oom = 0;

	if (!folder || !games_sys_folder(folder))
		return -1;
	snprintf(path, sizeof(path), "%s/%s", ROMS, folder);
	path_of(full, sizeof(full), path);
	n = scan_games(full, folder, out, NULL, 0, 0, &oom, NULL);
	return oom ? -1 : n;
}

/* the same with no hiding at all, not even Customization's: every game of
 * the folder the card has (the Security page splits a folder's entry into
 * one for each game it covered, hidden ones too) */
int games_scan_unfiltered(const char *folder, struct ggame **out,
			  struct gscan_diag *diag)
{
	char path[300], full[600];
	int n, oom = 0, skips = 0;

	if (!folder || !out)
		return -1;
	snprintf(path, sizeof(path), "%s/%s", ROMS, folder);
	path_of(full, sizeof(full), path);
	if (diag)
		diag->depth_cut = 0;
	scan_unhidden = 1;
	scan_diag = diag;
	n = scan_games(full, folder, out, NULL, 0, 0, &oom, &skips);
	scan_diag = NULL;
	scan_unhidden = 0;
	if (diag)
		diag->count = skips + diag->depth_cut;
	return oom ? -1 : n;
}

int games_scan_all(const char *folder, struct ggame **out)
{
	if (!folder || !games_sys_folder(folder))
		return -1;
	return games_scan_unfiltered(folder, out, NULL);
}

/* the entry key of the game <g> of the system folder <folder> (the key
 * games_scan_folder() listed): its file name, or the sub-folder's name
 * for a sub-folder game, the path of either below the system's folder
 * for a game in a folder that only sorts games - the key the gamelist
 * and security.c use. 0 ok, -1 the game is not under the folder */
int games_key_of(const char *folder, const struct ggame *g,
		 char *dst, size_t n)
{
	char tmp[300], base[600];

	if (!folder || !g)
		return -1;
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, folder);
	path_of(base, sizeof(base), tmp);
	return game_key_of(base, g, dst, n);
}

/* Can the scan have made this key? Every part of the path is a name it lists:
 * no hidden one, no "..", none empty, and not the label pictures' folder */
static int key_listed(const char *key, int md)
{
	char part[256];
	size_t n;

	for (;; key += n + 1) {
		n = strcspn(key, "/");
		if (!n || n >= sizeof(part))
			return 0;
		memcpy(part, key, n);
		part[n] = 0;
		if (hidden(part, md) || (key[n] && !strcmp(part, "media")))
			return 0;
		if (!key[n])
			return 1;
	}
}

/* The game <key> of the system <s>, whose folder is <base>, as the scan lists
 * it, but found by its key alone: nothing else of the folder is read. Its
 * name is the file's. 1 a file or a folder of one game, 0 not there or
 * something else (*e is the path as it stands), -1 its path is too long */
static int game_by_key(const struct gsystem *s, const char *base,
		       const char *key, struct ggame *e)
{
	struct stat st;
	char full[1400], start[256];
	const char *slash = strrchr(key, '/');
	size_t kl = strlen(key);
	int l, there = 0;

	if (!kl || kl > G_KEY_MAX)
		return -1;
	l = snprintf(full, sizeof(full), "%s/%s", base, key);
	if (l <= 0 || (size_t)l >= sizeof(full))
		return -1;
	if (!stat(full, &st)) {
		there = S_ISREG(st.st_mode);
		/* a folder of one game: its startable file */
		if (S_ISDIR(st.st_mode) &&
		    folder_kind(full, md_roms(s->folder), key, start,
				sizeof(start)) == 1) {
			l = snprintf(full, sizeof(full), "%s/%s/%s", base, key,
				     start);
			if (l <= 0 || (size_t)l >= sizeof(full))
				return -1;
			there = 1;
		}
	}
	if (strlen(full) >= sizeof(e->file))
		return -1;
	memset(e, 0, sizeof(*e));
	gmeta_clear(&e->meta);
	display_name(e->name, sizeof(e->name), slash ? slash + 1 : key);
	memcpy(e->file, full, strlen(full) + 1);
	e->klen = (unsigned short)kl;
	return there;
}

/* ggame.lklen of a favourite as mark_legacy() gives it: the length of its
 * folder's name when it is the game "Folder/file" that the folder used to
 * start, else 0. last: the folder looked into last and that file, for the
 * next favourite in it */
static size_t fav_legacy(const char *base, int md, const char *entry,
			 char last[2][256])
{
	const char *slash = strchr(entry, '/');
	size_t l = slash ? (size_t)(slash - entry) : 0;

	if (!l || l >= sizeof(last[0]) || strchr(slash + 1, '/'))
		return 0;
	if (strncmp(last[0], entry, l) || last[0][l]) {
		char path[1400];
		struct ent *in;
		const char *start;
		int m, icd, oom;

		memcpy(last[0], entry, l);
		last[0][l] = 0;
		snprintf(path, sizeof(path), "%s/%s", base, last[0]);
		m = read_dir(path, md, &in, &icd, &oom, NULL);
		start = legacy_start(in, m, icd);
		snprintf(last[1], sizeof(last[1]), "%s", start ? start : "");
		free(in);
	}
	return strcmp(slash + 1, last[1]) ? 0 : l;
}

/* the Favorites list: the favourites of every shown system that are still
 * on the card, by name (games_cmp), each knowing its real system. Built from
 * the store, the gamelists are not read; only the folder of a game in one
 * is looked into, for its startable file or its old key. */
static struct ggame *fav_list_build(int *nout)
{
	struct ggame *g = NULL;
	int n = 0, cap = 0, j, k;

	*nout = 0;
	for (j = 0; j < nshown && n < G_FAV_MAX; j++) {
		int si = shown[j];
		const struct gsystem *s;
		struct favsys *f;
		char tmp[300], base[600], last[2][256] = { "", "" };

		if (si == G_FAV || si < 0 || si >= nsys)
			continue;
		s = &sys[si];
		if (s->ngames <= 0 || ports_is(s->folder))
			continue;
		f = fav_find(s->folder, 0);
		if (!f)
			continue;
		snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
		path_of(base, sizeof(base), tmp);
		for (k = 0; k < f->n && n < G_FAV_MAX; k++) {
			struct ggame *e;

			if (n == cap) {
				int nc = cap ? cap * 2 : 16;
				struct ggame *ng = realloc(g,
					(size_t)nc * sizeof(*ng));

				if (!ng) {
					free(g);
					return NULL;
				}
				g = ng;
				cap = nc;
			}
			e = &g[n];
			/* (deleted on a PC, and not counted again yet) */
			if (game_by_key(s, base, f->v[k].entry, e) <= 0)
				continue;
			set_name(e, f->v[k].name);
			e->lklen = (unsigned short)fav_legacy(base,
				md_roms(s->folder), f->v[k].entry, last);
			e->fav = 1;
			e->osys = (unsigned char)si;
			e->meta.flags = GMETA_LISTED;
			arcadedb_apply_folder(s->folder, e, 1);
			other_cores_run(s->folder, e, 1);
			n++;
		}
	}
	if (n > 1)
		qsort(g, (size_t)n, sizeof(*g), by_game);
	*nout = n;
	return g;
}

const struct ggame *games_list(int i, int *n)
{
	char path[300], full[600];
	int si;

	*n = 0;
	if (i < 0 || i >= nshown)
		return NULL;
	si = shown[i];
	if (si == G_FAV) {
		if (!lists[si] || fav_list_gen != fav_gen) {
			struct ggame *ng;
			int nn = 0;

			ng = fav_list_build(&nn);
			list_drop(si);
			drop_labels(si);
			allbuf[si] = lists[si] = ng;
			alln[si] = listn[si] = nn;
			ndirs[si] = 0;
			basel[si] = 0;
			fav_list_gen = fav_gen;
			games_lists_gen++;
		}
		*n = listn[si];
		return lists[si];
	}
	if (!list_failed[si] && !lists[si]) {
		const struct gsystem *s = games_get(i);
		struct ggame *g = NULL;
		int ng, nall = 0, oom = 0;

		snprintf(path, sizeof(path), "%s/%s", ROMS, s->folder);
		path_of(full, sizeof(full), path);
		ng = scan_games(full, s->folder, &g, &nall, 1, 1, &oom, NULL);
		if (!g) {
			/* out of memory: nothing shown; say so once, not
			 * every frame (views.c asks for the list again) */
			if (oom) {
				char msg[160];

				list_failed[si] = 1;
				fprintf(stderr, "x7fe: games: %s: out of memory, "
					"its list is empty\n", s->folder);
				snprintf(msg, sizeof(msg),
					 T("Too many games to list in %s"),
					 s->name);
				set_toast(msg);
			}
			return NULL;
		}
		allbuf[si] = g;
		alln[si] = nall;
		ndirs[si] = nall - ng;
		basel[si] = strlen(full);
		view_set(si);
		games_lists_gen++;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: games: %s: %d games, %d folders, "
			"open \"%s\"\n", s->folder, ng, ndirs[si], curdir[si]);
#endif
	}
	*n = listn[si];
	return lists[si];
}

int games_only(int i, const char *key)
{
	const struct gsystem *s = games_get(i);
	char path[300], base[600], dir[G_KEY_MAX + 1];
	const char *slash;
	struct ggame *g;
	int si;

	if (!s || !key || games_is_favorites(i) || ports_is(s->folder) ||
	    sec_child_on())
		return -1;
	si = shown[i];
	if (lists[si] || list_failed[si] ||
	    !key_listed(key, md_roms(s->folder)))
		return -1;
	snprintf(path, sizeof(path), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), path);
	g = malloc(sizeof(*g));
	if (!g || game_by_key(s, base, key, g) != 1) {
		free(g);
		return -1;
	}
	slash = strrchr(key, '/');
	g->plen = slash ? (unsigned short)(slash - key) : 0;
	arcadedb_apply_folder(s->folder, g, 1);
	other_cores_run(s->folder, g, 1);
	games_only_end();
	allbuf[si] = g;
	alln[si] = 1;
	basel[si] = strlen(base);
	only_si = si;
	snprintf(dir, sizeof(dir), "%.*s", (int)g->plen, key);
	view_open(si, dir);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: games: %s: only \"%s\" is listed\n", s->folder,
		key);
#endif
	return 0;
}

int games_only_end(void)
{
	int si = only_si;

	if (si < 0)
		return 0;
	list_drop(si);
	drop_labels(si);
	games_lists_gen++;
	return 1;
}

/* the entry key of the game <g> of the i-th shown system: the rom file
 * name, or the sub-folder's name for a sub-folder game, or the path of
 * either for a game in a folder that sorts games (games_key_of()). 0 ok,
 * -1 no such game, or a folder of the list */
int games_entry(int i, int g, char *dst, size_t n)
{
	char tmp[600], base[600];
	const struct gsystem *s;
	int si, own;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si] || lists[si][g].dir)
		return -1;
	if (si == G_FAV) {
		own = lists[si][g].osys;
		if (own < 0 || own >= nsys)
			return -1;
		snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, sys[own].folder);
		path_of(base, sizeof(base), tmp);
		return game_key_of(base, &lists[si][g], dst, n);
	}
	s = games_get(i);
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	return game_key_of(base, &lists[si][g], dst, n);
}

int games_real(int i, int g, int *ri, char *entry, size_t n)
{
	char tmp[600], base[600];
	int si, own, j, k;
	const struct ggame *gg;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (!lists[si] && !games_list(i, &k))
		return -1;
	if (g < 0 || g >= listn[si] || !lists[si])
		return -1;
	if (si != G_FAV) {
		if (ri)
			*ri = i;
		return games_entry(i, g, entry, n);
	}
	gg = &lists[si][g];
	own = gg->osys;
	if (own < 0 || own >= nsys)
		return -1;
	for (j = 0; j < nshown; j++)
		if (shown[j] == own)
			break;
	if (j >= nshown)
		return -1;
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, sys[own].folder);
	path_of(base, sizeof(base), tmp);
	if (game_key_of(base, gg, entry, n))
		return -1;
	if (ri)
		*ri = j;
	return 0;
}

int games_is_dir(int i, int g)
{
	int si;

	if (i < 0 || i >= nshown)
		return 0;
	si = shown[i];
	return g >= 0 && g < listn[si] && lists[si] && lists[si][g].dir;
}

/* the last folder of a path ("A/B" -> "A", "A" -> "") */
static void dir_parent(char *path)
{
	char *slash = strrchr(path, '/');

	if (slash)
		*slash = 0;
	else
		path[0] = 0;
}

int games_dir_open(int i, int g)
{
	int si;
	const char *rel;
	char dir[G_KEY_MAX + 1];
	size_t kl;

	if (!games_is_dir(i, g))
		return -1;
	si = shown[i];
	rel = lists[si][g].file + basel[si] + 1;
	kl = lists[si][g].klen;
	if (kl >= sizeof(dir))
		return -1;
	memcpy(dir, rel, kl);
	dir[kl] = 0;
	view_open(si, dir);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: folder open %s \"%s\": %d entries\n",
		sys[si].folder, curdir[si], listn[si]);
#endif
	return 0;
}

int games_dir_up(int i)
{
	char left[G_KEY_MAX + 1];
	size_t ll;
	int si, k;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (!lists[si] || !curdir[si][0])
		return -1;
	snprintf(left, sizeof(left), "%s", curdir[si]);
	ll = strlen(left);
	dir_parent(curdir[si]);
	view_open(si, curdir[si]);
	/* the cursor goes back to the folder just left */
	for (k = 0; k < listn[si]; k++) {
		const struct ggame *g = &lists[si][k];

		if (g->dir && g->klen == ll &&
		    !memcmp(g->file + basel[si] + 1, left, ll))
			break;
	}
	if (k >= listn[si])
		k = 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: folder up %s \"%s\": %d entries, left at %d\n",
		sys[si].folder, curdir[si], listn[si], k);
#endif
	return k;
}

int games_dir_depth(int i)
{
	const char *p;
	int n = 1;

	if (i < 0 || i >= nshown || !curdir[shown[i]][0])
		return 0;
	for (p = curdir[shown[i]]; *p; p++)
		n += *p == '/';
	return n;
}

const char *games_dir_path(int i)
{
	if (i < 0 || i >= nshown)
		return "";
	return curdir[shown[i]];
}

void games_dir_top(int i)
{
	int si;

	if (i < 0 || i >= nshown)
		return;
	si = shown[i];
	if (!curdir[si][0])
		return;
	curdir[si][0] = 0;
	if (lists[si])
		view_open(si, "");
}

void games_dir_goto(int i, const char *dir)
{
	int si;

	if (i < 0 || i >= nshown || !dir)
		return;
	si = shown[i];
	if (!strcmp(dir, curdir[si]))
		return;
	if (lists[si])
		view_open(si, dir);
	else
		snprintf(curdir[si], sizeof(curdir[si]), "%s", dir);
}

const struct ggame *games_all(int i, int *n)
{
	int si, j, k = 0;

	*n = 0;
	if (!games_list(i, n) || i < 0 || i >= nshown)
		return NULL;
	si = shown[i];
	/* no folder, no favourite before the others (Favorites itself is by
	 * name): the list is the whole list */
	if (!ndirs[si] && (si == G_FAV || !*n || !allbuf[si][0].fav)) {
		*n = alln[si];
		return allbuf[si];
	}
	if (!flat[si]) {
		flat[si] = malloc((size_t)(alln[si] - ndirs[si] + 1) *
				  sizeof(*flat[si]));
		if (!flat[si]) {
			*n = 0;
			return NULL;
		}
		for (j = 0; j < alln[si]; j++)
			if (!allbuf[si][j].dir)
				flat[si][k++] = allbuf[si][j];
		flatn[si] = k;
		if (k > 1)
			qsort(flat[si], (size_t)k, sizeof(flat[si][0]),
			      by_game);
	}
	*n = flatn[si];
	return flat[si];
}

/* open the folder of the game at place a of the whole list; its place in
 * the folder's list */
static int reveal_at(int si, int a)
{
	const struct ggame *g = &allbuf[si][a];
	char dir[G_KEY_MAX + 1];
	size_t pl = g->plen;

	if (pl >= sizeof(dir))
		return -1;
	memcpy(dir, g->file + basel[si] + 1, pl);
	dir[pl] = 0;
	if (strcmp(dir, curdir[si]))
		view_open(si, dir);
	if (a < lists[si] - allbuf[si] || a >= lists[si] - allbuf[si] + listn[si])
		return -1;
	return a - (int)(lists[si] - allbuf[si]);
}

int games_reveal(int i, const char *file)
{
	int si, n, a;

	if (!file || !games_list(i, &n))
		return -1;
	si = shown[i];
	for (a = 0; a < alln[si]; a++)
		if (!allbuf[si][a].dir && !strcmp(allbuf[si][a].file, file))
			return reveal_at(si, a);
	return -1;
}

int games_find_exact(int i, const char *key)
{
	size_t kl;
	int si, n, a;

	if (!key || !key[0] || !games_list(i, &n))
		return -1;
	si = shown[i];
	kl = strlen(key);
	for (a = 0; a < alln[si]; a++) {
		const struct ggame *g = &allbuf[si][a];
		const char *rel = g->file + basel[si] + 1;

		if (!g->dir && key_len(g, rel) == kl && !memcmp(rel, key, kl))
			return reveal_at(si, a);
	}
	return -1;
}

int games_find(int i, const char *key)
{
	size_t kl;
	int si, n, a;

	a = games_find_exact(i, key);
	if (a >= 0)
		return a;
	if (!key || !key[0] || !games_list(i, &n))
		return -1;
	si = shown[i];
	kl = strlen(key);
	/* the key a folder had when it was one game (a position, a boot
	 * marker or a remembered game from before it became a category):
	 * the game that folder used to start */
	for (a = 0; a < alln[si]; a++) {
		const struct ggame *g = &allbuf[si][a];
		const char *rel = g->file + basel[si] + 1;

		if (!g->dir && g->lklen == kl && !memcmp(rel, key, kl))
			return reveal_at(si, a);
	}
	return -1;
}

/* the legacy key (ggame.lklen) of a game: the folder's name */
static int legacy_of(const struct ggame *g, size_t bl, char *dst, size_t n)
{
	const char *rel = g->file + bl + 1;

	if (g->dir || !g->lklen || g->lklen >= n)
		return -1;
	memcpy(dst, rel, g->lklen);
	dst[g->lklen] = 0;
	return 0;
}

int games_legacy_entry(int i, int g, char *dst, size_t n)
{
	/* its key is "Folder/file" and starts with the old one, also for a
	 * game on the Favorites page */
	if (games_entry(i, g, dst, n) || !lists[shown[i]][g].lklen)
		return -1;
	dst[lists[shown[i]][g].lklen] = 0;
	return 0;
}

int games_legacy_key(const char *folder, const char *entry, char *dst,
		     size_t n)
{
	size_t kl;
	int si, a;

	if (!folder || !entry || !entry[0])
		return -1;
	kl = strlen(entry);
	for (si = 0; si < nsys; si++)
		if (!strcmp(sys[si].folder, folder))
			break;
	if (si >= nsys || !allbuf[si])
		return -1;
	for (a = 0; a < alln[si]; a++) {
		const struct ggame *g = &allbuf[si][a];

		if (g->lklen && key_len(g, g->file + basel[si] + 1) == kl &&
		    !memcmp(g->file + basel[si] + 1, entry, kl))
			return legacy_of(g, basel[si], dst, n);
	}
	return -1;
}

const char *games_setting_own(int i, int g, const char *key)
{
	char entry[G_ENTRY_MAX], old[G_ENTRY_MAX];
	const struct gsystem *s;
	const char *v;
	int ri;

	if (games_real(i, g, &ri, entry, sizeof(entry)) || !(s = games_get(ri)))
		return NULL;
	v = settings_get_own(s->folder, entry, key);
	if (!v && !games_legacy_entry(i, g, old, sizeof(old)))
		v = settings_get_own(s->folder, old, key);
	return v;
}

int games_setting_set(int i, int g, const char *key, const char *val)
{
	char entry[G_ENTRY_MAX], old[G_ENTRY_MAX];
	const struct gsystem *s;
	int rc, ri;

	if (games_real(i, g, &ri, entry, sizeof(entry)) || !(s = games_get(ri)))
		return -1;
	rc = settings_set(s->folder, entry, key, val);
	/* "System default" must not let the line of the folder's old key
	 * (games_setting_own()) come back as the game's own */
	if (!rc && !val && !games_legacy_entry(i, g, old, sizeof(old)) &&
	    settings_get_own(s->folder, old, key))
		rc = settings_set(s->folder, old, key, NULL);
	return rc;
}
int games_folder_games(int i, int g, const struct ggame *out[3])
{
	const char *p;
	size_t pl;
	int si, a, pass, n = 0;

	if (i < 0 || i >= nshown)
		return 0;
	si = shown[i];
	if (!lists[si] || g < 0 || g >= listn[si] || !lists[si][g].dir)
		return 0;
	p = lists[si][g].file + basel[si] + 1;
	pl = strlen(p);
	/* pass 0: the games directly in the folder; pass 1: those of the
	 * folders below it, in the list's order */
	for (pass = 0; pass < 2 && n < 3; pass++)
		for (a = 0; a < alln[si] && n < 3; a++) {
			const struct ggame *e = &allbuf[si][a];
			const char *rel = e->file + basel[si] + 1;

			if (e->dir || strncmp(rel, p, pl) || rel[pl] != '/')
				continue;
			if ((e->plen == pl) != (pass == 0))
				continue;
			out[n++] = e;
		}
	return n;
}

/* the folder model (folder/folder.x7f), loaded the first time a folder is
 * drawn and kept; given back with the others before a game starts */
static struct x7_folder folder_store;
static int folder_loaded, folder_failed;

struct x7_folder *games_folder(void)
{
	char path[600];

	if (folder_loaded)
		return &folder_store;
	if (folder_failed)
		return NULL;	/* not again every frame */
	path_of(path, sizeof(path), MODELS_DIR "/folder/folder.x7f");
	if (x7f_load(path, &folder_store)) {
		folder_failed = 1;
		return NULL;
	}
	folder_loaded = 1;
	return &folder_store;
}

int games_loaded(int i)
{
	if (i < 0 || i >= nshown)
		return 0;
	/* Favorites is made from the cache in a moment: no loading frame */
	if (shown[i] == G_FAV)
		return 1;
	return lists[shown[i]] != NULL;
}

/* forget the list of the i-th system (it changed on the card): the
 * next games_list() builds it again, with the same folder open when it
 * still has games. A pointer into the list is not valid afterwards */
void games_reload(int i)
{
	int si;

	if (i < 0 || i >= nshown)
		return;
	si = shown[i];
	list_failed[si] = 0;	/* a real reload may try again */
	if (!lists[si])
		return;
	list_drop(si);
	drop_labels(si);
}

/* remove the entries of the open folder <d>: every file and folder
 * goes, except a save or a memory-card image (it sets *kept and
 * stays, so the folder is kept for it). A link is never followed (it
 * is unlinked, its target is not touched); an entry on another device
 * (a mount point) is refused, never crossed. 0 done, -1 an entry
 * could not be removed (earlier ones may already be gone) */
static int rm_dir(DIR *d, dev_t root_dev, int *kept, const char *skip,
		  uint64_t *bytes, int sheets)
{
	struct dirent *de;
	int err = 0;

	while ((errno = 0, de = readdir(d))) {
		char name[512];
		struct stat st;
		int dfd;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..") ||
		    (skip && !strcmp(de->d_name, skip)))
			continue;
		if (save_like(de->d_name)) {
			*kept = 1;
			continue;
		}
		if (snprintf(name, sizeof(name), "%s", de->d_name) >=
		    (int)sizeof(name)) {
			err = -1;
			continue;
		}
		if (fstatat(dirfd(d), name, &st, AT_SYMLINK_NOFOLLOW)) {
			if (errno != ENOENT)
				err = -1;	/* cannot be said */
			continue;
		}
		if (st.st_dev != root_dev) {
			err = -1;	/* a mount point: never cross */
			continue;
		}
		if (S_ISLNK(st.st_mode) || S_ISREG(st.st_mode)) {
			if (ext_is_image(name) != sheets)
				continue;	/* the other pass's */
			if (unlinkat(dirfd(d), name, 0))
				err = -1;
			else if (S_ISREG(st.st_mode))
				*bytes += (uint64_t)st.st_size;
		} else if (S_ISDIR(st.st_mode)) {
			DIR *sd;

			dfd = openat(dirfd(d), name,
				     O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
			if (dfd < 0) {
				err = -1;
				continue;
			}
			sd = fdopendir(dfd);
			if (!sd) {
				close(dfd);
				err = -1;
				continue;
			}
			int sub_kept = 0;

			if (rm_dir(sd, root_dev, &sub_kept, NULL, bytes,
				   sheets))
				err = -1;
			closedir(sd);
			/* a folder that holds a save stays, and so do
			 * the ones above it: that is not a failure */
			if (sub_kept)
				*kept = 1;
			else if (sheets &&
				 unlinkat(dirfd(d), name, AT_REMOVEDIR))
				err = -1;
		} else {
			err = -1;	/* a device node or the like */
		}
	}
	if (errno)
		err = -1;	/* the listing broke off */
	return err;
}

/* remove the folder <path> and everything in it, or a single file;
 * root_dev is the device the game lives on (see rm_dir()). A save or
 * a memory-card image inside is kept and the folder stays for it. The
 * CD sheets and playlists go after all other files, and the file that
 * starts the game (start, or NULL) last, each only when all before went:
 * a delete cut short still shows the folder as the one game, to be done
 * again (a track without its sheet would be a second one).
 * bytes: what the files removed held is added.
 * 0 done, -1 nothing was removed, -2 only partly (some entries may
 * already be gone) */
static int rm_tree(const char *path, dev_t root_dev, const char *start,
		   uint64_t *bytes)
{
	struct stat st;
	DIR *d;
	int dfd, kept = 0, err;

	if (fstatat(AT_FDCWD, path, &st, AT_SYMLINK_NOFOLLOW))
		return -1;
	if (S_ISLNK(st.st_mode) || S_ISREG(st.st_mode))
		return unlinkat(AT_FDCWD, path, 0) ? -1 : 0;
	if (!S_ISDIR(st.st_mode))
		return -1;
	if (st.st_dev != root_dev)
		return -1;	/* a mount point: not ours to empty */
	dfd = openat(AT_FDCWD, path,
		     O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (dfd < 0)
		return -1;
	d = fdopendir(dfd);
	if (!d) {
		close(dfd);
		return -1;
	}
	err = rm_dir(d, root_dev, &kept, start, bytes, 0);
	if (!err) {
		rewinddir(d);
		err = rm_dir(d, root_dev, &kept, start, bytes, 1);
	}
	if (!err && start) {
		if (fstatat(dirfd(d), start, &st, AT_SYMLINK_NOFOLLOW)) {
			if (errno != ENOENT)
				err = -1;	/* the game may be there */
		} else if (unlinkat(dirfd(d), start, 0)) {
			err = -1;
		} else if (S_ISREG(st.st_mode)) {
			*bytes += (uint64_t)st.st_size;
		}
	}
	closedir(d);
	if (err)
		return -2;	/* partly: some entries may be gone */
	if (kept)
		return 0;	/* the folder stays for the saves */
	if (rmdir(path)) {
		if (errno == ENOTEMPTY || errno == EEXIST)
			return -2;	/* it is not empty after all */
		/* the game is gone: the rest of its delete (saves, place,
		 * settings) must follow, as no row is left to do it from */
		fprintf(stderr, "x7fe: games: %s: the emptied folder could "
			"not be removed: %s\n", path, strerror(errno));
	}
	return 0;
}

/* the track files named by CD image sheets; loose: every name an index
 * gives, whatever it is (ref_add()), for the scan's rule of what belongs to
 * which game - not only the track files a delete may remove */
struct tracks {
	char (*v)[256];
	size_t n, cap;
	int loose;
};

static char *m3u_line(char *line);

static int tracks_put(struct tracks *t, const char *name, size_t l)
{
	if (t->n == t->cap) {
		size_t ncap = t->cap ? t->cap * 2 : 16;
		void *nv = realloc(t->v, ncap * sizeof(t->v[0]));

		if (!nv)
			return -1;
		t->v = nv;
		t->cap = ncap;
	}
	memcpy(t->v[t->n], name, l);
	t->v[t->n++][l] = 0;
	return 0;
}

/* a name an index gives, as the path of the file below the index's folder:
 * its parts joined by '/' (a PC editor writes '\'), without "./" and
 * "//". A name with a ".." part, or one that starts at the root, names
 * nothing (an index never reaches out of the folder it is in); nor does
 * one that is too long. The length, or 0 */
static size_t ref_norm(const char *name, char *out, size_t on)
{
	size_t l = 0;
	const char *p = name;

	while (*p) {
		size_t k = strcspn(p, "/\\");

		if (k == 0 && p == name)
			return 0;	/* starts at the root */
		if (k == 2 && p[0] == '.' && p[1] == '.')
			return 0;
		if (k && !(k == 1 && p[0] == '.')) {
			if (l + k + 2 > on)
				return 0;
			if (l)
				out[l++] = '/';
			memcpy(out + l, p, k);
			l += k;
		}
		p += k;
		if (*p)
			p++;
	}
	out[l] = 0;
	return l;
}

/* a name an index gives, for the scan: the file's path below the index's
 * folder (ref_norm()); only that file is named, never the folder it is in.
 * 0 ok, -1 out of memory */
static int ref_add(struct tracks *t, const char *name)
{
	char buf[256];
	size_t l = ref_norm(name, buf, sizeof(buf));

	return l ? tracks_put(t, buf, l) : 0;
}

/* The names of a folder, for the lookups of the scan: lower case and sorted
 * (the card does not tell upper from lower case), so a name is found with
 * a bisection and a folder of a thousand sheets costs a thousand lookups,
 * not a million comparisons */
static void ref_lower(char *s)
{
	for (; *s; s++)
		if (*s >= 'A' && *s <= 'Z')
			*s = (char)(*s + 32);
}

static int by_ref(const void *a, const void *b)
{
	return strcmp(a, b);
}

static void refs_sort(struct tracks *t)
{
	size_t i;

	for (i = 0; i < t->n; i++)
		ref_lower(t->v[i]);
	if (t->n > 1)
		qsort(t->v, t->n, sizeof(t->v[0]), by_ref);
}

/* is the file <name> (of the folder the names are below) in the sorted list */
static int refs_has(const struct tracks *t, const char *name)
{
	char key[256];

	if (!t->n || strlen(name) >= sizeof(key))
		return 0;
	memcpy(key, name, strlen(name) + 1);
	ref_lower(key);
	return bsearch(key, t->v, t->n, sizeof(t->v[0]), by_ref) != NULL;
}

/* add a name a sheet gives, when it is one a delete may remove: a bare
 * file name of a kind the scan hides as a track. Anything else (a
 * path, a save, the gamelist, another game) is left out, so a sheet
 * can never take it away. 0 ok, -1 out of memory */
static int track_add(struct tracks *t, const char *name)
{
	size_t l = strlen(name);

	if (t->loose)
		return ref_add(t, name);
	if (!l || l >= sizeof(t->v[0]) || strchr(name, '/') ||
	    strchr(name, '\\') || strstr(name, ".."))
		return 0;
	if (name[0] == '.' || !ext_is_track(name) || save_like(name))
		return 0;
	return tracks_put(t, name, l);
}

/* the next field of a sheet line at *pp, in quotes (it may then hold
 * spaces) or bare, cut in place; NULL at the end of the line */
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

/* a sheet is read up to this many bytes and may name this many files: a
 * bigger one is not a CD image sheet but something else with the name of
 * one (or damaged), and a folder of a thousand of them must not take the
 * card's time and the console's memory for it. All the sheets of one
 * folder together may name FOLDER_REFS files */
#define SHEET_MAX	65536
#define SHEET_REFS	512
#define FOLDER_REFS	4096

/* add the track files of the sheet <sheet> of <base> to *t: the FILE
 * lines of a .cue, the fifth field of the lines of a .gdi (after its
 * first line, the track count), the lines of a .m3u, the same-stem .img
 * and .sub of a .ccd. A sheet that is gone (or a folder with its name)
 * names nothing. 0 ok, -1 out of memory, 1 the sheet is bigger than
 * SHEET_MAX or names more than SHEET_REFS files: it is not read (nothing of
 * it is added), -2 it cannot be opened or read through: what it names is
 * not known, so a delete must not go on (the scan takes what it got) */
static int sheet_tracks(const char *base, const char *sheet,
			struct tracks *t)
{
	char path[1400], line[1200], name[300];
	int cue = ext_is(sheet, "cue"), first = 1, rc = 0, unread;
	size_t seen = 0, n0 = t->n;
	FILE *f;

	if (ext_is(sheet, "ccd")) {
		const char *dot = strrchr(sheet, '.');
		int stem = (int)(dot - sheet);

		snprintf(name, sizeof(name), "%.*s.img", stem, sheet);
		if (track_add(t, name))
			return -1;
		snprintf(name, sizeof(name), "%.*s.sub", stem, sheet);
		return track_add(t, name);
	}
	snprintf(path, sizeof(path), "%s/%s", base, sheet);
	f = fopen(path, "re");
	if (!f)
		return errno == ENOENT ? 0 : -2;
	if (ext_is(sheet, "m3u")) {
		/* a playlist: every line names a file (or a path in a
		 * folder); only the scan's rule reads one (loose) */
		while (!rc && fgets(line, sizeof(line), f)) {
			char *p;

			seen += strlen(line);
			if (seen > SHEET_MAX || t->n - n0 > SHEET_REFS) {
				rc = 1;
				break;
			}
			p = m3u_line(line);
			if (p)
				rc = track_add(t, p);
		}
		unread = ferror(f) && errno != EISDIR;
		fclose(f);
		if (rc > 0 || t->n - n0 > SHEET_REFS) {
			t->n = n0;
			rc = 1;
		}
		return !rc && unread ? -2 : rc;
	}
	while (!rc && fgets(line, sizeof(line), f)) {
		char *p = line, *w;
		int i;

		seen += strlen(line);
		if (seen > SHEET_MAX || t->n - n0 > SHEET_REFS) {
			rc = 1;
			break;
		}
		line[strcspn(line, "\r\n")] = 0;
		/* the mark some PC editors put in front of a file */
		if (!strncmp(p, "\xef\xbb\xbf", 3))
			p += 3;
		w = sheet_field(&p);
		if (!w)
			continue;
		if (cue) {
			if (strcasecmp(w, "FILE"))
				continue;
			w = sheet_field(&p);
		} else if (first) {
			first = 0;
			continue;
		} else {
			for (i = 1; i < 5 && w; i++)
				w = sheet_field(&p);
		}
		if (w)
			rc = track_add(t, w);
	}
	unread = ferror(f) && errno != EISDIR;
	fclose(f);
	if (rc > 0 || t->n - n0 > SHEET_REFS) {
		t->n = n0;
		rc = 1;
	}
	return !rc && unread ? -2 : rc;
}

/* the track files of the CD image sheet <entry> of <base> that no other
 * sheet in the folder names: the ones a delete of it takes. Only files
 * there and regular are listed. A .m3u takes nothing with it: the discs
 * it lists are games of their own. *out: malloc'd (the caller frees);
 * 0 ok, -1 out of memory */
static int cd_rm_tracks(const char *base, const char *entry,
			struct tracks *out)
{
	/* mine: only what a delete may take. others: every file they name,
	 * "./Shr.bin" and ".\Shr.bin" as Shr.bin */
	struct tracks mine = { 0 }, others = { .loose = 1 };
	char path[1400];
	struct dirent *de;
	struct stat st;
	size_t i, j;
	DIR *d;
	int rc = 0;

	out->n = 0;
	if (ext_is(entry, "m3u"))
		return 0;
	if (sheet_tracks(base, entry, &mine)) {
		rc = -1;
		goto out;
	}
	if (!mine.n)
		goto out;
	d = opendir(base);
	if (!d) {
		rc = -1;
		goto out;
	}
	while (!rc && (errno = 0, de = readdir(d))) {
		if (de->d_name[0] == '.' || !ext_is_image(de->d_name) ||
		    ext_is(de->d_name, "m3u") ||
		    !strcasecmp(de->d_name, entry))
			continue;
		rc = sheet_tracks(base, de->d_name, &others);
	}
	if (!rc && errno)
		rc = -1;	/* a sheet may be unseen */
	closedir(d);
	if (rc)
		goto out;
	for (i = 0; i < mine.n; i++) {
		/* the card does not tell upper from lower case */
		for (j = 0; j < others.n; j++)
			if (!strcasecmp(mine.v[i], others.v[j]))
				break;
		if (j < others.n)
			continue;
		snprintf(path, sizeof(path), "%s/%s", base, mine.v[i]);
		/* not there, or not a plain file: nothing of ours */
		if (lstat(path, &st)) {
			if (errno == ENOENT)
				continue;
			rc = -1;
			goto out;
		}
		if (!S_ISREG(st.st_mode))
			continue;
		if (track_add(out, mine.v[i])) {
			rc = -1;
			goto out;
		}
	}
out:
	free(mine.v);
	free(others.v);
	return rc;
}

/* remove the track files of the CD image sheet <entry> of <base>,
 * keeping those another sheet in the folder still names (cd_rm_tracks()).
 * The sheet itself is not removed here. *removed: the files that went.
 * 0 ok, -1 a track could not be removed */
static int rm_cd_refs(const char *base, const char *entry, int *removed,
		      uint64_t *bytes)
{
	struct tracks t = { 0 };
	char path[1400];
	size_t i;
	int rc = 0;

	*removed = 0;
	if (cd_rm_tracks(base, entry, &t)) {
		free(t.v);
		return -1;
	}
	for (i = 0; i < t.n; i++) {
		struct stat st;

		snprintf(path, sizeof(path), "%s/%s", base, t.v[i]);
		if (lstat(path, &st) || unlink(path)) {
			rc = -1;
		} else {
			(*removed)++;
			*bytes += (uint64_t)st.st_size;
		}
	}
	free(t.v);
	return rc;
}

/* one line of a playlist, trimmed: NULL for an empty line or a comment */
static char *m3u_line(char *line)
{
	char *p = line;
	size_t l;

	l = strlen(p);
	while (l && (p[l - 1] == ' ' || p[l - 1] == '\t' ||
		     p[l - 1] == '\r' || p[l - 1] == '\n'))
		p[--l] = 0;
	/* the mark some PC editors put in front of a file */
	if (!strncmp(p, "\xef\xbb\xbf", 3))
		p += 3;
	while (*p == ' ' || *p == '\t')
		p++;
	if (!*p || *p == '#')
		return NULL;
	/* a line may start with the current folder's mark */
	while (p[0] == '.' && (p[1] == '/' || p[1] == '\\'))
		p += 2;
	return *p ? p : NULL;
}

/* ------------------------------------------------------------ the scan
 *
 * What a rom folder holds, below the system's own folder. A plain file at
 * the top level is a game; a folder there (or deeper) is judged by what is
 * in it, never by its name:
 *
 *  - it is ONE GAME when it holds exactly one game: one file no index
 *    names, or one index (a .cue, .gdi, .ccd or .m3u) with the files it
 *    names (the .bin tracks, the discs of a playlist, even a folder of
 *    them) - and nothing else that could start: no other file, no folder
 *    with a game in it. The game is the file (the index, or the lone
 *    file), the entry key (saves, settings, positions) is the folder's
 *    path - the same key a folder game always had, at the top level;
 *  - it is a CATEGORY when it holds more: each of its games is an entry of
 *    its own, in the folder, the sub-folders that hold games are folders
 *    in the list, and so on, G_MAX_DEPTH deep;
 *  - it is nothing when no game is in it: it is not listed.
 *
 * Whether a file belongs to an index is read from the index (the FILE lines
 * of a .cue, the track lines of a .gdi, the lines of an .m3u, the
 * same-named .img and .sub of a .ccd), never guessed from the extension.
 * The extra files of a CD image that no game is made of - .sbi, .sub and
 * the audio - are never a game; a .bin no index names is.
 *
 * The top level is as it always was: every file is a game, the tracks are
 * left out when an index is there. */

enum { F_EMPTY, F_GAME, F_CAT };

struct sctx {
	const char *base;	/* the system's folder */
	int md;			/* what the folder lists (md_roms()) */
	int collect;		/* build the games (else only count them) */
	struct ggame *g;
	int n, cap;
	int total;		/* the games met */
	int nested;		/* of them, in folders two or more deep */
	int oom;
	int skips;		/* entries left out: a path too long, a cap */
	uint32_t names;		/* a sum over the names read (names_add()) */
	int cut;		/* folders below G_MAX_DEPTH not looked into */
};
static int scan_files;		/* what the last scan met (struct gcount) */
static uint32_t scan_names;

static int ctx_grow(struct sctx *c)
{
	int ncap = c->cap ? c->cap * 2 : 64;
	struct ggame *ng = realloc(c->g, (size_t)ncap * sizeof(*ng));

	if (!ng) {
		c->oom = 1;
		return -1;
	}
	memset(ng + c->cap, 0, (size_t)(ncap - c->cap) * sizeof(*ng));
	c->g = ng;
	c->cap = ncap;
	return 0;
}

/* the entries of the folder <rel> (NULL: the top level) go into the sum
 * over the names (struct gcount): of their order on the card it says
 * nothing */
static void names_add(struct sctx *c, const char *rel, const struct ent *e,
		      int n)
{
	uint32_t top = 2166136261u, h;
	const char *s;
	int i;

	for (s = rel ? rel : ""; *s; s++)
		top = (top ^ (unsigned char)*s) * 16777619u;
	for (i = 0; i < n; i++) {
		h = (top ^ (e[i].dir ? '/' : '|')) * 16777619u;
		for (s = e[i].name; *s; s++)
			h = (h ^ (unsigned char)*s) * 16777619u;
		c->names += h;
	}
}

/* one game: the file <fname> of the folder <dir>, whose path below the
 * system's folder is <rel> (NULL: the top level). 1 made, 2 made, but its
 * key (the file's path) is too long, so it is a game only if the folder
 * turns out to be one game (its key is then the folder's), 0 left out
 * (counted in skips), -1 out of memory */
static int emit(struct sctx *c, const char *dir, const char *rel,
		const char *fname, int depth)
{
	size_t rl = rel ? strlen(rel) : 0, fl = strlen(fname), kl;
	char full[1400];
	struct ggame *g;
	int l;

	kl = rl ? rl + 1 + fl : fl;
	/* x7-position and x7-hwmon take a key of 255 bytes at most */
	if (kl > G_KEY_MAX && (!rl || rl > G_KEY_MAX)) {
		c->skips++;
		return 0;
	}
	if (depth >= 2 && c->nested >= G_NEST_MAX) {
		c->skips++;
		if (scan_diag && scan_diag->nest_skip)
			scan_diag->nest_skip(rel, fname, scan_diag->ctx);
		return 0;
	}
	l = snprintf(full, sizeof(full), "%s/%s", dir, fname);
	if (l <= 0 || (size_t)l >= sizeof(g->file)) {
		c->skips++;
		return 0;
	}
	if (c->collect) {
		if (c->n == c->cap && ctx_grow(c))
			return -1;
		g = &c->g[c->n++];
		display_name(g->name, sizeof(g->name), fname);
		memcpy(g->file, full, (size_t)l + 1);
		g->klen = (unsigned short)kl;
		g->plen = (unsigned short)rl;
	}
	c->total++;
	if (depth >= 2)
		c->nested++;
	return kl > G_KEY_MAX ? 2 : 1;
}

/* a file that is never a game of its own: what a CD image keeps beside its
 * tracks (the subchannel, the libcrypt patch) and the audio tracks, and the
 * patches RetroArch applies to the game of the same name (soft patching:
 * Game.sfc with Game.ips is one game) */
static int sidecar(const char *name)
{
	static const char *const sc[] = {
		/* i18n: no */	/* file extensions, not text */
		"sbi", "sub", "wav", "mp3", "ogg", "raw",
		/* i18n: no */
		"ips", "bps", "ups", "xdelta", NULL,
	};
	int i;

	for (i = 0; sc[i]; i++)
		if (ext_is(name, sc[i]))
			return 1;
	return 0;
}

unsigned games_raw_flags(const char *folder, const char *name, int is_dir)
{
	int md = md_roms(folder);
	unsigned f = 0;

	if (name[0] == '.')
		f |= G_RAW_DOTFILE;
	if (!strncasecmp(name, "gamelist.", 9))
		f |= G_RAW_GAMELIST;
	if (hidden(name, md))
		f |= save_like(name) ? G_RAW_SAVE : G_RAW_EXTENSION;
	if (is_dir && !strcmp(name, "media"))
		f |= G_RAW_MEDIA;
	if (!is_dir && only_roms(md) && !ext_in_list(name, only_roms(md)))
		f |= G_RAW_DATA;
	if (strlen(name) >= 256)
		f |= G_RAW_NAME_LONG;
	if (ext_is_track(name))
		f |= G_RAW_TRACK;
	if (sidecar(name) || ((md & ROMS_J2ME) && ext_in_list(name, "jad")))
		f |= G_RAW_SIDECAR;
	if (ext_is_image(name))
		f |= G_RAW_IMAGE;
	return f;
}

/* the file name without its extension, to compare two */
static int same_stem(const char *a, const char *b)
{
	const char *da = strrchr(a, '.'), *db = strrchr(b, '.');
	size_t la = da ? (size_t)(da - a) : strlen(a);
	size_t lb = db ? (size_t)(db - b) : strlen(b);

	return la == lb && !strncasecmp(a, b, la);
}

/* a hash of the stem, without case (same_stem()) */
static uint32_t stem_hash(const char *name)
{
	const char *dot = strrchr(name, '.');
	size_t n = dot ? (size_t)(dot - name) : strlen(name);
	uint32_t h = 2166136261u;

	while (n--) {
		unsigned char ch = (unsigned char)*name++;

		if (ch >= 'A' && ch <= 'Z')
			ch = (unsigned char)(ch + 32);
		h = (h ^ ch) * 16777619u;
	}
	return h;
}

/* The same-stem rule. A folder of CD images with no playlist, no folder and
 * no file but the images (.cue, .gdi, .ccd), their .bin and .img tracks and
 * what a CD keeps beside them (sidecar()) is read without opening a sheet
 * when every track has the stem of an image (Game.cue with Game.bin): those
 * are the tracks of that game. A folder of a thousand games is then a
 * directory read and a hash. hide[i] is set for such a track. 1 the rule
 * covers the folder, 0 it does not (a sheet may name anything: the sheets
 * are read), -1 out of memory */
static int stems_cover(const struct ent *in, int m, unsigned char *hide)
{
	uint32_t cap = 16, mask;
	int *tab, i, rc = 1;

	for (i = 0; i < m; i++)
		if (in[i].dir)
			return 0;
	while (cap < 2 * (uint32_t)m)
		cap *= 2;
	mask = cap - 1;
	tab = malloc((size_t)cap * sizeof(*tab));
	if (!tab)
		return -1;
	for (i = 0; i < (int)cap; i++)
		tab[i] = -1;
	for (i = 0; i < m; i++) {
		uint32_t h;

		if (!ext_is_image(in[i].name))
			continue;
		h = stem_hash(in[i].name) & mask;
		while (tab[h] >= 0)
			h = (h + 1) & mask;
		tab[h] = i;
	}
	for (i = 0; i < m && rc == 1; i++) {
		uint32_t h;
		int hit = 0;

		if (ext_is_image(in[i].name) || sidecar(in[i].name))
			continue;
		if (!ext_is(in[i].name, "bin") && !ext_is(in[i].name, "img")) {
			rc = 0;
			break;
		}
		h = stem_hash(in[i].name) & mask;
		while (tab[h] >= 0) {
			if (same_stem(in[tab[h]].name, in[i].name)) {
				hit = 1;
				break;
			}
			h = (h + 1) & mask;
		}
		if (hit)
			hide[i] = 1;
		else
			rc = 0;
	}
	free(tab);
	return rc;
}

/* the names of t (sorted, lower case, ref_lower()) that are inside the
 * sub-folder <name>, with its path cut off, into *out: what an index of
 * the folder named in it (a playlist of "Discs/d1.cue"). 0 ok, -1 out of
 * memory */
static int refs_inside(const struct tracks *t, const char *name,
		       struct tracks *out)
{
	char pre[260];
	size_t pl, lo = 0, hi = t->n;

	if (!t->n || strlen(name) + 2 > sizeof(pre))
		return 0;
	/* i18n: no */
	snprintf(pre, sizeof(pre), "%s/", name);
	ref_lower(pre);
	pl = strlen(pre);
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;

		if (strcmp(t->v[mid], pre) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	for (; lo < t->n && !strncmp(t->v[lo], pre, pl); lo++)
		if (tracks_put(out, t->v[lo] + pl, strlen(t->v[lo] + pl)))
			return -1;
	return 0;
}

/* When the file a top-level folder used to start (legacy_start()) is a game
 * of the folder now, the folder's name is its legacy key (ggame.lklen). */
static void mark_legacy(struct sctx *c, int mark, const struct ent *in, int m,
			int icd, const char *rel)
{
	const char *start = legacy_start(in, m, icd);
	size_t rl = strlen(rel), bl;
	int i;

	if (!start || !c->base || !rl || rl > G_KEY_MAX)
		return;
	bl = strlen(c->base);
	for (i = mark; i < c->n; i++) {
		struct ggame *g = &c->g[i];

		if (g->plen == rl && !strcmp(g->file + bl + 1 + rl + 1, start)) {
			g->lklen = (unsigned short)rl;
			return;
		}
	}
}

/* Where all but some files are a game's data (only_roms()): can the folder
 * <dir>/<name>, below the depth the lists go, hold a game? Data may lie that
 * deep, and must not stop the game's folder from being deleted. 1 it can, or
 * that cannot be said */
static int may_hold_game(const char *dir, const char *name, int md, int level)
{
	char path[1400];
	struct ent *in = NULL;
	int m, cd, oom = 0, skips = 0, i, r;

	if (level > 16 || snprintf(path, sizeof(path), "%s/%s", dir, name) >=
	    (int)sizeof(path))
		return 1;
	m = read_dir(path, md, &in, &cd, &oom, &skips);
	r = oom || skips;
	for (i = 0; i < m && !r; i++)
		r = !in[i].dir || (!in[i].lnk &&
		     may_hold_game(path, in[i].name, md, level + 1));
	free(in);
	return r;
}

/* the folder <path> (<rel> below the system's folder, <depth> folders
 * deep, 1 at the top level's sub-folders): F_GAME, F_CAT or F_EMPTY; the
 * games of it and below are made on the way. nodescend: it is a link, no
 * folder below it is looked into, and it is a game or nothing (what a link
 * leads to is not a category of the card). inh: the files of this folder
 * that an index above it named (a playlist's "Discs/d1.cue"), or NULL. The
 * folder is read once. */
static int analyze_folder(struct sctx *c, const char *path, const char *rel,
			  int depth, int nodescend, const struct tracks *inh)
{
	struct ent *in = NULL;
	struct tracks refs = { .loose = 1 };
	unsigned char *hide = NULL;
	int icd, m, oom = 0, skips = 0, i, nidx = 0, has_m3u = 0, unsure = 0;
	int nfile = 0, ndir = 0, longn = 0, mark = c->n, kind = F_EMPTY;
	int total0 = c->total, nested0 = c->nested;

	m = read_dir(path, c->md, &in, &icd, &oom, &skips);
	c->skips += skips;
	if (oom) {
		c->oom = 1;
		goto out;
	}
	if (m <= 0)
		goto out;
	names_add(c, rel, in, m);
	for (i = 0; inh && i < (int)inh->n; i++)
		if (tracks_put(&refs, inh->v[i], strlen(inh->v[i]))) {
			c->oom = 1;
			goto out;
		}
	for (i = 0; i < m; i++) {
		if (in[i].dir || !ext_is_image(in[i].name))
			continue;
		nidx++;
		has_m3u |= ext_is(in[i].name, "m3u");
	}
	/* read the indexes only when they can change the answer: not for a
	 * folder with nothing else in it and no playlist (an index never
	 * names another), and not for one whose tracks have the stems of
	 * its sheets (stems_cover()) */
	if (nidx && (m > nidx || has_m3u)) {
		int cover = 0;

		if (!has_m3u) {
			hide = calloc((size_t)m, 1);
			if (!hide) {
				c->oom = 1;
				goto out;
			}
			cover = stems_cover(in, m, hide);
			if (cover < 0) {
				c->oom = 1;
				goto out;
			}
		}
		for (i = 0; i < m && !cover; i++) {
			int r;

			if (in[i].dir || !ext_is_image(in[i].name))
				continue;
			r = sheet_tracks(path, in[i].name, &refs);
			if (r == -1) {
				c->oom = 1;
				goto out;
			}
			/* a sheet too big to read, or too many names for one
			 * folder: what the folder is cannot be said from its
			 * sheets. It is a category (the index is an entry), and
			 * its track files are no games */
			if (r > 0)
				unsure = 1;
			if (refs.n > FOLDER_REFS) {
				unsure = 1;
				break;
			}
		}
	}
	refs_sort(&refs);
	for (i = 0; i < m; i++) {
		int r;

		if (in[i].dir || sidecar(in[i].name) || (hide && hide[i]) ||
		    refs_has(&refs, in[i].name) ||
		    (unsure && ext_is_track(in[i].name)))
			continue;
		r = emit(c, path, rel, in[i].name, depth);
		if (r < 0)
			goto out;
		if (r == 2)
			longn++;
		if (r)
			nfile++;
	}
	for (i = 0; i < m; i++) {
		char sub[1400], subrel[G_KEY_MAX + 2];
		struct tracks sub_inh = { .loose = 1 };
		int l, l2, k;

		if (!in[i].dir)
			continue;
		if (nodescend)
			continue;
		if (depth >= G_MAX_DEPTH) {
			if (!only_roms(c->md) ||
			    may_hold_game(path, in[i].name, c->md, depth))
				c->cut++;
			continue;
		}
		l = snprintf(sub, sizeof(sub), "%s/%s", path, in[i].name);
		l2 = snprintf(subrel, sizeof(subrel), "%s/%s", rel,
			      in[i].name);
		if (l < 0 || (size_t)l >= sizeof(sub) || l2 < 0 ||
		    l2 > G_KEY_MAX) {
			c->skips++;
			continue;
		}
		/* only the files an index named are hidden, not the folder
		 * they are in: what else is there is a game of its own */
		if (refs_inside(&refs, in[i].name, &sub_inh)) {
			free(sub_inh.v);
			c->oom = 1;
			goto out;
		}
		k = analyze_folder(c, sub, subrel, depth + 1, in[i].lnk,
				   sub_inh.n ? &sub_inh : NULL);
		free(sub_inh.v);
		if (c->oom)
			goto out;
		if (k != F_EMPTY)
			ndir++;
	}
	if (nfile == 1 && ndir == 0 && !unsure) {
		/* the folder is the game: its key is the folder's path, and
		 * it sits where the folder sat */
		const char *slash = strrchr(rel, '/');

		kind = F_GAME;
		if (c->collect && c->n == mark + 1) {
			struct ggame *g = &c->g[mark];

			g->klen = (unsigned short)strlen(rel);
			g->plen = slash ? (unsigned short)(slash - rel) : 0;
			display_name(g->name, sizeof(g->name),
				     slash ? slash + 1 : rel);
		}
	} else if (nfile || ndir) {
		kind = F_CAT;
		/* a file whose path is too long for a key is a game only when
		 * its folder is one (the key is then the folder's): not here */
		if (longn) {
			int w = mark, r;

			for (r = mark; r < c->n; r++)
				if (c->g[r].klen <= G_KEY_MAX)
					c->g[w++] = c->g[r];
			c->n = w;
			c->total -= longn;
			if (depth >= 2)
				c->nested -= longn;
			c->skips += longn;
		}
		if (depth == 1 && c->collect)
			mark_legacy(c, mark, in, m, icd, rel);
	}
	if (nodescend && kind == F_CAT) {
		/* a link is a folder of the card only as one game: what is
		 * beyond it may be anywhere */
		if (c->collect)
			c->n = mark;
		c->total = total0;
		c->nested = nested0;
		kind = F_EMPTY;
	}
out:
	free(refs.v);
	free(hide);
	free(in);
	return kind;
}

/* DOS: an .img at the top level is a floppy disk, a game, unless it is a
 * track of one of the CD images there (refs: what those name) */
static int dos_disk(const struct ent *e, int n, const struct tracks *refs,
		    const char *name)
{
	int i;

	if (!ext_in_list(name, "img") || refs_has(refs, name))
		return 0;
	for (i = 0; i < n; i++)
		if (!e[i].dir && ext_is_image(e[i].name) &&
		    same_stem(e[i].name, name))
			return 0;
	return 1;
}

/* the top level: every file is a game (the tracks are left out when an
 * index is there), every folder is judged */
static void scan_top(struct sctx *c)
{
	struct ent *e = NULL;
	struct tracks refs = { .loose = 1 };
	int cd, oom = 0, skips = 0, n, i;

	n = read_dir(c->base, c->md, &e, &cd, &oom, &skips);
	c->skips += skips;
	if (oom) {
		c->oom = 1;
		free(e);
		return;
	}
	names_add(c, NULL, e, n);
	if (cd && (c->md & ROMS_DOS)) {
		for (i = 0; i < n && !c->oom; i++)
			if (!e[i].dir && ext_is_image(e[i].name) &&
			    sheet_tracks(c->base, e[i].name, &refs) == -1)
				c->oom = 1;
		refs_sort(&refs);
	}
	for (i = 0; i < n && !c->oom; i++) {
		char path[1400];
		int l;

		if (e[i].dir) {
			l = snprintf(path, sizeof(path), "%s/%s", c->base,
				     e[i].name);
			if (l < 0 || (size_t)l >= sizeof(path)) {
				c->skips++;
				continue;
			}
			analyze_folder(c, path, e[i].name, 1, e[i].lnk, NULL);
			continue;
		}
		if (cd && ext_is_track(e[i].name) &&
		    !((c->md & ROMS_DOS) && dos_disk(e, n, &refs, e[i].name)))
			continue;		/* a track of the CD game */
		emit(c, c->base, NULL, e[i].name, 0);
	}
	free(refs.v);
	free(e);
}

/* the order of a whole list: the games and folders of one folder together
 * (its path below the system's folder, bytewise), the favourites first,
 * then the folders, then the rest, as the lists always sorted */
static size_t sort_bl;

static int by_tree(const void *a, const void *b)
{
	const struct ggame *x = a, *y = b;
	size_t m = x->plen < y->plen ? x->plen : y->plen;
	int c = memcmp(x->file + sort_bl + 1, y->file + sort_bl + 1, m);

	if (c)
		return c;
	if (x->plen != y->plen)
		return x->plen < y->plen ? -1 : 1;
	if (x->fav != y->fav)
		return x->fav ? -1 : 1;
	if (x->dir != y->dir)
		return x->dir ? -1 : 1;
	return games_cmp(x, y);
}

/* a folder to be listed: its path, the games below it */
struct dnode {
	char rel[G_KEY_MAX + 1];
	int nsub;
};

/* where rel is in d[0..n), sorted: 1 found at *pos, 0 would go at *pos */
static int dn_find(const struct dnode *d, int n, const char *rel, int *pos)
{
	int lo = 0, hi = n;

	while (lo < hi) {
		int mid = lo + (hi - lo) / 2, c = strcmp(d[mid].rel, rel);

		if (!c) {
			*pos = mid;
			return 1;
		}
		if (c < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	*pos = lo;
	return 0;
}

/* the folders that hold games (what is left after the hiding): one entry
 * each, after the games, g is grown (NULL: out of memory, g is freed).
 * *ng the entries now, *nd how many are folders */
static struct ggame *add_dirs(const char *base, struct ggame *g, int *ng,
			      int *nd)
{
	struct dnode *d = NULL;
	struct ggame *ngm;
	size_t bl = strlen(base);
	int n = 0, cap = 0, i, j;

	*nd = 0;
	for (i = 0; i < *ng; i++) {
		const char *rel;
		size_t pl = g[i].plen, pos = 0;

		if (!pl)
			continue;
		rel = g[i].file + bl + 1;
		for (;;) {
			size_t end = pos;
			char tmp[G_KEY_MAX + 1];
			int at;

			while (end < pl && rel[end] != '/')
				end++;
			memcpy(tmp, rel, end);
			tmp[end] = 0;
			if (!dn_find(d, n, tmp, &at)) {
				if (n == cap) {
					int ncap = cap ? cap * 2 : 16;
					struct dnode *nd2 = realloc(d,
						(size_t)ncap * sizeof(*d));

					if (!nd2) {
						free(d);
						free(g);
						return NULL;
					}
					d = nd2;
					cap = ncap;
				}
				memmove(d + at + 1, d + at,
					(size_t)(n - at) * sizeof(*d));
				memcpy(d[at].rel, tmp, end + 1);
				d[at].nsub = 0;
				n++;
			}
			d[at].nsub++;
			if (end >= pl)
				break;
			pos = end + 1;
		}
	}
	ngm = realloc(g, (size_t)(*ng + (n ? n : 1)) * sizeof(*g));
	if (!ngm) {
		free(d);
		free(g);
		return NULL;
	}
	g = ngm;
	for (j = 0; j < n; j++) {
		struct ggame *e = &g[*ng + j];
		const char *slash = strrchr(d[j].rel, '/');

		memset(e, 0, sizeof(*e));
		gmeta_clear(&e->meta);
		set_name(e, slash ? slash + 1 : d[j].rel);
		snprintf(e->file, sizeof(e->file), "%s/%s", base, d[j].rel);
		e->dir = 1;
		e->klen = (unsigned short)strlen(d[j].rel);
		e->plen = slash ? (unsigned short)(slash - d[j].rel) : 0;
		e->nsub = d[j].nsub;
	}
	free(d);
	*ng += n;
	*nd = n;
	return g;
}

/* arcadedb_apply_folder() marks what no arcade core of the system knows.
 * The system may have another emulator that runs the file (Geolith its
 * .neo): no mark then */
static void other_cores_run(const char *folder, struct ggame *g, int ng)
{
	const struct gsystem *s = games_sys_folder(folder);
	int i, k;

	for (i = 0; s && i < ng; i++) {
		if (!(g[i].meta.flags & GMETA_UNSUPPORTED))
			continue;
		for (k = 0; k < s->nemu; k++)
			if (!arcadedb_is_core(s->emu[k]) &&
			    emus_can_run(s->emu[k], g[i].file)) {
				g[i].meta.flags &= (uint8_t)~GMETA_UNSUPPORTED;
				break;
			}
	}
}

/* the games of the folder <base>, the rom folder of the system <folder>
 * (a systems.txt folder name), and of the folders below it (the scan
 * above): the entries of read_dir() turned into games. Names are the
 * gamelist's where it has one. Returns the count of games; *out: malloc'd
 * (the caller frees), or NULL to only count. With <tree>, *out also holds
 * the folders that hold games (never counted), grouped by the folder they
 * are in and sorted (by_tree()), *nall the whole count; without it, the
 * games alone, sorted by name. <sec_filter>: child mode's rule applies too
 * (security.h); 0 for the Security page, which lists what it hides.
 * *oom (may be NULL): 1 when the count failed for lack of memory (the
 * folder may hold games, the count is 0) - a count of 0 with *oom 0 is
 * "no games". *skips (may be NULL): entries that never became games (a
 * name or path too long to represent, a cap), so they can be told to the
 * user. */
static int scan_games(const char *base, const char *folder,
		      struct ggame **out, int *nall, int sec_filter, int tree,
		      int *oom, int *skips)
{
	struct sctx c;
	struct ggame *g;
	int ng, nd = 0;

	if (oom)
		*oom = 0;
	if (skips)
		*skips = 0;
	if (nall)
		*nall = 0;
	/* the Ports system: a game per port folder (ports.c), no gamelist,
	 * no Customization's hiding (a port is in no gamelist: "hide the
	 * unscraped" would hide them all); child mode's rule all the same */
	if (ports_is(folder)) {
		ng = ports_scan(base, &g);
		scan_files = ng > 0 ? ng : 0;
		if (ng < 0) {
			if (oom)
				*oom = 1;
			return 0;
		}
		if (sec_filter)
			ng = sec_keep_shown(g, ng, base, folder);
		if (ng > 1)
			qsort(g, ng, sizeof(g[0]), by_game);
		if (nall)
			*nall = ng;
		if (out)
			*out = g;
		else
			free(g);
		return ng;
	}
	memset(&c, 0, sizeof(c));
	c.base = base;
	c.md = md_roms(folder);
	/* the games are made when a list is wanted, and for a count when
	 * something can take some away: Customization's hiding (it needs
	 * the gamelist) and child mode's rule */
	c.collect = out || gmeta_hiding() || (sec_filter && sec_child_on()) ||
		    scan_favs;
	scan_top(&c);
	if (scan_diag)
		scan_diag->depth_cut = c.cut;
	scan_files = c.total;
	scan_names = c.names;
	if (skips)
		*skips += c.skips;
#ifdef X7_HEADLESS
	/* the tests force the allocation failure of one system's scan: the
	 * count at start (X7FE_SCAN_OOM), or the list a system opens with
	 * (X7FE_LIST_OOM: the count is fine, the list is not) */
	{
		const char *t = getenv("X7FE_SCAN_OOM");

		if (t && *t && !strcmp(t, folder))
			c.oom = 1;
		t = getenv("X7FE_LIST_OOM");
		if (out && t && *t && !strcmp(t, folder))
			c.oom = 1;
	}
#endif
	if (c.oom) {
		free(c.g);
		if (oom)
			*oom = 1;
		return 0;
	}
	if (!c.collect)
		return c.total;
	g = c.g;
	ng = c.n;
	/* the gamelist names replace the file-name ones, then the sort
	 * follows the new display names. The count at start needs the
	 * gamelist and the arcade names only when Customization hides some
	 * of what they mark (gmeta.h) */
	if (ng && (out || gmeta_hiding() || scan_favs)) {
		apply_gamelist(base, g, ng);
		/* arcade sets no gamelist entry covers: the built-in names */
		arcadedb_apply_folder(folder, g, ng);
		other_cores_run(folder, g, ng);
	}
	/* what is hidden goes before the count and the sort (but for a scan that
	 * wants every game: games_scan_all()) */
	if (!scan_unhidden)
		ng = gmeta_keep_shown(g, ng);
	if (sec_filter)
		ng = sec_keep_shown(g, ng, base, folder);
	if (scan_favs) {
		int k;

		fav_folder_clear(folder);
		for (k = 0; g && k < ng; k++) {
			char entry[G_ENTRY_MAX];

			if (!g[k].fav || g[k].dir || g[k].port)
				continue;
			if (!game_key_of(base, &g[k], entry, sizeof(entry)))
				/* (full at G_FAV_MAX: the rest are not listed) */
				games_fav_add(folder, entry, g[k].name);
		}
	}
	if (!out) {
		free(g);
		return ng;
	}
	if (!g) {
		g = calloc(1, sizeof(*g));
		if (!g) {
			if (oom)
				*oom = 1;
			return 0;
		}
	}
#ifdef X7_HEADLESS
	/* the test build names a short list's games as they are shown */
	if (ng <= 8) {
		fprintf(stderr, "x7fe: list %s:", folder);
		for (int k = 0; k < ng; k++)
			fprintf(stderr, " [%s]", g[k].name);
		fprintf(stderr, "\n");
	}
#endif
	if (tree) {
		int games = ng;

		g = add_dirs(base, g, &ng, &nd);
		if (!g) {
			if (oom)
				*oom = 1;
			return 0;
		}
		sort_bl = strlen(base);
		if (ng > 1)
			qsort(g, (size_t)ng, sizeof(g[0]), by_tree);
		if (nall)
			*nall = ng;
		*out = g;
		return games;
	}
	if (ng > 1)
		qsort(g, ng, sizeof(g[0]), by_game);
	if (nall)
		*nall = ng;
	*out = g;
	return ng;
}

int games_tally(const char *folder, const struct gcount *was,
		struct gcount *now)
{
	char path[300], base[600], list[640];
	struct stat st;
	int oom = 0;

	snprintf(path, sizeof(path), "%s/%s", ROMS, folder);
	path_of(base, sizeof(base), path);
	memset(now, 0, sizeof(*now));
	scan_skips = 0;
	if (ports_is(folder)) {
		now->games = scan_games(base, folder, NULL, NULL, 1, 0, &oom,
					NULL);
		now->files = scan_files;
		return oom ? -1 : 0;
	}
	/* (its size and date first: one that is written while it is read is
	 * read again the next time) */
	snprintf(list, sizeof(list), "%s/gamelist.xml", base);
	if (!stat(list, &st)) {
		now->list_size = (long long)st.st_size;
		now->list_time = (long long)st.st_mtime;
	}
	if (was) {
		struct sctx c;

		memset(&c, 0, sizeof(c));
		c.base = base;
		c.md = md_roms(folder);
		scan_top(&c);
		if (c.oom)
			return -1;
		if (c.total == was->files && c.names == was->names &&
		    now->list_size == was->list_size &&
		    now->list_time == was->list_time) {
			*now = *was;
			return 0;
		}
	}
	scan_favs = 1;
	now->games = scan_games(base, folder, NULL, NULL, 1, 0, &oom,
				&scan_skips);
	scan_favs = 0;
	now->files = scan_files;
	now->names = scan_names;
	return oom ? -1 : 0;
}

/* how many folders deep the game with the entry key <key> is: its parts */
static int key_depth(const char *key)
{
	int n = 1;

	for (; *key; key++)
		n += *key == '/';
	return n;
}

/* does the folder <path>, the game with the key <key> (its path below the
 * system's folder), hold exactly one game (the scan's rule above)? 1 and
 * *start, the name of the file that starts it; -1 it does not (it is a
 * category, or empty), or the folder cannot be read or memory ran out */
static int folder_kind(const char *path, int md, const char *key,
		       char *start, size_t sn)
{
	struct sctx c;
	const char *name;
	int k;

	memset(&c, 0, sizeof(c));
	c.md = md;
	c.collect = 1;
	k = analyze_folder(&c, path, key, key_depth(key), 0, NULL);
	/* the whole folder goes with this answer: not when the scan left
	 * something in it unseen (it may still show as one game) */
	if (k != F_GAME || c.oom || c.skips || c.cut || c.n != 1) {
		free(c.g);
		return -1;
	}
	name = strrchr(c.g[0].file, '/');
	name = name ? name + 1 : c.g[0].file;
	k = strlen(name) < sn;	/* a name that does not fit is no start */
	if (k)
		memcpy(start, name, strlen(name) + 1);
	free(c.g);
	return k ? 1 : -1;
}

/* the folders of <rel> below <dir>, each a real folder on the device
 * root_dev (no link, no mount point): what a path of the card must be
 * before anything is done through it. 0 so, -1 not */
static int path_inside(const char *dir, const char *rel, dev_t root_dev)
{
	char p[1700];
	const char *s = rel, *e;
	struct stat st;
	size_t l = strlen(dir);

	if (l >= sizeof(p))
		return -1;
	memcpy(p, dir, l + 1);
	while ((e = strchr(s, '/'))) {
		size_t k = (size_t)(e - s);

		if (l + 1 + k >= sizeof(p))
			return -1;
		p[l++] = '/';
		memcpy(p + l, s, k);
		l += k;
		p[l] = 0;
		if (lstat(p, &st) || !S_ISDIR(st.st_mode) ||
		    st.st_dev != root_dev)
			return -1;
		s = e + 1;
	}
	return 0;
}

/* the path <v> (below a folder), in the list as the card spells it? */
static int ref_has_raw(const struct tracks *t, const char *v)
{
	size_t i;

	for (i = 0; i < t->n; i++)
		if (!strcasecmp(t->v[i], v))
			return 1;
	return 0;
}

/* add <rel> (with the folder <pre> of the index it was found in, "" or one
 * ending in '/') to *t unless it is there: 0 ok, -1 out of memory, 1 too
 * long or too many */
static int unit_add(struct tracks *t, const char *pre, const char *rel)
{
	char full[512];

	if (snprintf(full, sizeof(full), "%s%s", pre, rel) >= 256)
		return 1;
	if (ref_has_raw(t, full))
		return 0;
	if (t->n >= FOLDER_REFS)
		return 1;
	return tracks_put(t, full, strlen(full));
}

/* the folder part of a path with its '/', "" for a name alone */
static size_t dir_part(const char *p)
{
	const char *s = strrchr(p, '/');

	return s ? (size_t)(s - p) + 1 : 0;
}

/* remove the game that is the file <path>, in a folder that only sorts
 * games: the index and exactly the files it names (a sheet's tracks, a
 * playlist's discs and what those name, also in a folder below), each one
 * a file inside the folder of the index (no "..", no link on the way, the
 * device of the game), never a save and never what another index of the
 * folders it touched also names (a shared track): the folder's other games
 * stay. What the index names goes first and the index last, so a game that
 * could not go whole is still there to see; the folders below that this
 * leaves empty go with it. root_dev: the device the game lives on
 * (rm_dir()). beside: a second file of the game in its folder (a J2ME
 * game's .jad), "" none. 0 done, -1 nothing was removed, -2 only partly */
static int rm_unit(const char *path, dev_t root_dev, const char *beside)
{
	struct tracks set = { .loose = 1 }, refs = { .loose = 1 };
	struct tracks others = { .loose = 1 }, dirs = { .loose = 1 };
	const char *slash = strrchr(path, '/');
	char dir[1400], name[256], full[1700];
	size_t i, j, dl;
	int rc = 0, removed = 0, bad = 0, stuck = 0;

	if (!slash)
		return -1;
	dl = (size_t)(slash - path);
	if (dl >= sizeof(dir) || strlen(slash + 1) >= sizeof(name))
		return -1;
	memcpy(dir, path, dl);
	dir[dl] = 0;
	snprintf(name, sizeof(name), "%s", slash + 1);
	if (tracks_put(&set, name, strlen(name)) ||
	    (beside[0] && tracks_put(&set, beside, strlen(beside)))) {
		rc = -1;
		goto out;
	}
	/* the file, what it names, what those name (a sheet names files
	 * beside it: in the folder it is in) */
	for (i = 0; i < set.n && !bad; i++) {
		size_t pl = dir_part(set.v[i]);
		char pre[256], sdir[1700];

		if (!ext_is_image(set.v[i]))
			continue;
		memcpy(pre, set.v[i], pl);
		pre[pl] = 0;
		/* i18n: no */
		if (snprintf(sdir, sizeof(sdir), "%s/%.*s", dir, (int)pl, pre) >=
		    (int)sizeof(sdir)) {
			bad = 1;
			break;
		}
		if (pl)
			sdir[strlen(sdir) - 1] = 0;
		refs.n = 0;
		if (sheet_tracks(sdir, set.v[i] + pl, &refs)) {
			bad = 1;
			break;
		}
		for (j = 0; j < refs.n && !bad; j++)
			bad = unit_add(&set, pre, refs.v[j]);
	}
	/* the folders the files are in: the other indexes there keep what
	 * they name */
	for (i = 0; i < set.n && !bad; i++) {
		char pre[256];
		size_t pl = dir_part(set.v[i]);

		memcpy(pre, set.v[i], pl);
		pre[pl] = 0;
		if (!ref_has_raw(&dirs, pre) && tracks_put(&dirs, pre, pl))
			bad = 1;
	}
	for (i = 0; i < dirs.n && !bad; i++) {
		char sdir[1700];
		struct dirent *de;
		DIR *d;

		if (snprintf(sdir, sizeof(sdir), "%s/%s", dir, dirs.v[i]) >=
		    (int)sizeof(sdir)) {
			bad = 1;
			break;
		}
		if (dirs.v[i][0])
			sdir[strlen(sdir) - 1] = 0;
		d = opendir(sdir);
		if (!d) {
			bad = 1;
			break;
		}
		while (!bad && (errno = 0, de = readdir(d))) {
			char rel[512];

			if (de->d_name[0] == '.' || !ext_is_image(de->d_name))
				continue;
			if (snprintf(rel, sizeof(rel), "%s%s", dirs.v[i],
				     de->d_name) >= 256 ||
			    ref_has_raw(&set, rel))
				continue;
			refs.n = 0;
			if (sheet_tracks(sdir, de->d_name, &refs)) {
				bad = 1;
				break;
			}
			for (j = 0; j < refs.n && !bad; j++)
				bad = unit_add(&others, dirs.v[i], refs.v[j]);
		}
		if (!bad && errno)
			bad = 1;	/* a sheet may be unseen */
		closedir(d);
	}
	/* a file of the game that another index names stays, and then so
	 * must what that file names (a disc two playlists list keeps its
	 * tracks). The list grows as it is walked, until nothing is added */
	for (i = 0; i < others.n && !bad; i++) {
		char rel[256], pre[256], sdir[1700];
		size_t pl;

		if (!ext_is_image(others.v[i]) ||
		    !ref_has_raw(&set, others.v[i]))
			continue;
		snprintf(rel, sizeof(rel), "%s", others.v[i]);
		pl = dir_part(rel);
		memcpy(pre, rel, pl);
		pre[pl] = 0;
		/* i18n: no */
		if (snprintf(sdir, sizeof(sdir), "%s/%.*s", dir, (int)pl, pre) >=
		    (int)sizeof(sdir)) {
			bad = 1;
			break;
		}
		if (pl)
			sdir[strlen(sdir) - 1] = 0;
		refs.n = 0;
		if (sheet_tracks(sdir, rel + pl, &refs)) {
			bad = 1;
			break;
		}
		for (j = 0; j < refs.n && !bad; j++)
			bad = unit_add(&others, pre, refs.v[j]);
	}
	if (bad) {
		rc = -1;	/* cannot be said: nothing goes */
		goto out;
	}
	for (i = set.n; i-- > 0; ) {
		/* the index itself (the first) is the last to go */
		struct stat st;

		/* (not the game itself, the first: a PocketStation game
		 * may be a .mcd) */
		if (ref_has_raw(&others, set.v[i]) ||
		    (i && save_like(set.v[i])))
			continue;
		/* a file would not go: the sheets left, the index among
		 * them, keep the game listed, to be deleted again */
		if (stuck && ext_is_image(set.v[i]))
			continue;
		if (path_inside(dir, set.v[i], root_dev) ||
		    snprintf(full, sizeof(full), "%s/%s", dir, set.v[i]) >=
		    (int)sizeof(full)) {
			rc = -2;
			continue;
		}
		if (lstat(full, &st)) {
			if (errno != ENOENT) {
				rc = -2;
				stuck = 1;
			}
			continue;	/* not there: nothing to remove */
		}
		if (st.st_dev != root_dev ||
		    !(S_ISREG(st.st_mode) || S_ISLNK(st.st_mode))) {
			rc = -2;	/* not a file of the game's device */
			continue;
		}
		if (unlink(full)) {
			rc = -2;
			stuck = 1;
		} else {
			removed++;
		}
	}
	/* a folder this left empty goes, the deepest first (a folder with
	 * anything left in it stays: rmdir() refuses). Not when a file would
	 * not go: the next delete looks into each of them again */
	for (i = 0; !stuck && i < dirs.n; i++) {
		size_t best = 0, bl = 0;
		int any = 0;

		for (j = 0; j < dirs.n; j++)
			if (dirs.v[j][0] && strlen(dirs.v[j]) >= bl) {
				best = j;
				bl = strlen(dirs.v[j]);
				any = 1;
			}
		if (!any)
			break;
		if (snprintf(full, sizeof(full), "%s/%s", dir, dirs.v[best]) <
		    (int)sizeof(full) &&
		    !path_inside(dir, dirs.v[best], root_dev)) {
			full[strlen(full) - 1] = 0;
			rmdir(full);
		}
		dirs.v[best][0] = 0;
	}
out:
	free(set.v);
	free(refs.v);
	free(others.v);
	free(dirs.v);
	if (rc && !removed)
		return -1;
	return rc;
}

/* J2ME: the name of the .jad that goes with the .jar <path>, "" none */
static void jad_beside(const char *path, char *name, size_t n)
{
	const char *slash = strrchr(path, '/');
	char dir[1400];
	struct dirent *de;
	DIR *d;

	name[0] = 0;
	if (!slash || (size_t)(slash - path) >= sizeof(dir))
		return;
	memcpy(dir, path, (size_t)(slash - path));
	dir[slash - path] = 0;
	d = opendir(dir);
	if (!d)
		return;
	while (!name[0] && (de = readdir(d)))
		if (de->d_name[0] != '.' && ext_in_list(de->d_name, "jad") &&
		    same_stem(de->d_name, slash + 1) &&
		    strlen(de->d_name) < n)
			memcpy(name, de->d_name, strlen(de->d_name) + 1);
	closedir(d);
}

/* remove that .jad. It goes before the .jar, which lists the game: a delete
 * cut short can be done again. 0 done */
static int rm_jad(const char *path, int *removed, uint64_t *bytes)
{
	struct stat st;

	if (lstat(path, &st) || unlink(path))
		return -1;
	(*removed)++;
	*bytes += (uint64_t)st.st_size;
	return 0;
}

/* what games_delete() will do with the game <g> of the i-th shown
 * system: 1 the whole sub-folder goes (it holds exactly one game), 0 the
 * game's file alone goes (a plain rom, or one game of a folder that
 * holds several: just its startable file and CD tracks), -1 the game
 * cannot be deleted (a link, a device, a folder nothing startable is
 * found in). The delete confirmation says what the value means. */
int games_delete_kind(int i, int g)
{
	char tmp[600], base[600], full[1400], entry[G_ENTRY_MAX], start[256];
	const struct gsystem *s;
	struct stat st, bst;
	int sidx, ri;

	if (i < 0 || i >= nshown)
		return -1;
	sidx = shown[i];
	if (g < 0 || g >= listn[sidx] || !lists[sidx])
		return -1;
	if (games_real(i, g, &ri, entry, sizeof(entry)))
		return -1;
	s = games_get(ri);
	if (!s || ports_is(s->folder))
		return -1;
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	snprintf(full, sizeof(full), "%s/%s", base, entry);
	if (lstat(full, &st))
		return -1;
	/* a game in a folder: each folder on the way a real one */
	if (strchr(entry, '/') && (stat(base, &bst) ||
				   path_inside(base, entry, bst.st_dev)))
		return -1;
	if (S_ISDIR(st.st_mode))
		return folder_kind(full, md_roms(s->folder), entry, start,
				   sizeof(start));
	if (S_ISREG(st.st_mode))
		return 0;
	return -1;
}

/* the game behind a Favorites entry (or any game): its real system's
 * entry in that system's list, read if needed */
const struct ggame *games_real_game(int i, int g, int *ri)
{
	char entry[G_ENTRY_MAX];
	int r, own, n, a;
	const struct ggame *list;
	size_t el;

	if (games_real(i, g, &r, entry, sizeof(entry)))
		return NULL;
	if (ri)
		*ri = r;
	list = games_list(r, &n);
	if (!list)
		return NULL;
	own = shown[r];
	el = strlen(entry);
	for (a = 0; a < alln[own]; a++) {
		const struct ggame *e = &allbuf[own][a];
		const char *rel = e->file + basel[own] + 1;
		size_t kl = key_len(e, rel);

		if (!e->dir && kl == el && !memcmp(rel, entry, kl))
			return e;
	}
	return NULL;
}

const struct gmeta *games_real_meta(int i, int g)
{
	int si, r;
	struct ggame *stub;
	const struct ggame *rg;

	if (i < 0 || i >= nshown)
		return NULL;
	si = shown[i];
	if (si != G_FAV) {
		int n;
		const struct ggame *l = games_list(i, &n);

		return l && g >= 0 && g < n ? &l[g].meta : NULL;
	}
	if (!lists[si] || g < 0 || g >= listn[si])
		return NULL;
	stub = &lists[si][g];
	if (!stub->fav_meta) {
		rg = games_real_game(i, g, &r);
		if (!rg)
			return NULL;
		stub->meta = rg->meta;
		stub->fav_meta = 1;
	}
	return &stub->meta;
}

/* the Favorites list and its label slots are stale */
static void fav_invalidate(void)
{
	fav_gen++;
	if (lists[G_FAV]) {
		list_drop(G_FAV);
		drop_labels(G_FAV);
	}
}

int games_fav_set(int i, int g, int on)
{
	char entry[G_ENTRY_MAX], tmp[600], base[600], rel[700], old[G_ENTRY_MAX];
	const struct gsystem *s;
	const struct ggame *pg;
	char folder[32], listp[700];
	struct stat was, lst;
	size_t bl, el;
	int si, ri, own, grc, k, fresh, has_old;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (!lists[si] && !games_list(i, &k))
		return -1;
	if (g < 0 || g >= listn[si] || !lists[si])
		return -1;
	pg = &lists[si][g];
	if (pg->dir || pg->port)
		return -1;
	if (games_real(i, g, &ri, entry, sizeof(entry)))
		return -1;
	s = games_get(ri);
	if (!s || ports_is(s->folder))
		return -1;
	own = shown[ri];
	snprintf(folder, sizeof(folder), "%s", s->folder);
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, folder);
	path_of(base, sizeof(base), tmp);
	bl = strlen(base);
	if (strncmp(pg->file, base, bl) || pg->file[bl] != '/' ||
	    !pg->file[bl + 1] ||
	    snprintf(rel, sizeof(rel), "%s", pg->file + bl + 1) >=
	    (int)sizeof(rel))
		return -1;
	/* the folder's old key (lklen), before anything is written */
	has_old = !on && !games_legacy_entry(i, g, old, sizeof(old));
	snprintf(listp, sizeof(listp), "%s/gamelist.xml", base);
	fresh = !stat(listp, &was) &&
		was.st_size == cnt[own].list_size &&
		was.st_mtime == cnt[own].list_time;
	grc = gamelist_set_favorite(folder, entry, rel, pg->name, on,
				    has_old ? old : NULL);
	if (grc)
		return grc == -1 ? -2 : grc == -2 ? -1 : grc;
	/* the store the Favorites entry and the cache follow */
	if (on) {
		int have = 0;
		struct favsys *f = fav_find(folder, 0);

		for (k = 0; f && k < f->n; k++)
			if (!strcmp(f->v[k].entry, entry)) {
				have = 1;
				break;
			}
		if (!have)
			(void)games_fav_add(folder, entry, pg->name);
	} else {
		fav_remove(folder, entry);
	}
	/* a real system's list in memory: the flag and the order */
	if (lists[own]) {
		el = strlen(entry);
		for (k = 0; k < alln[own]; k++) {
			struct ggame *e = &allbuf[own][k];
			const char *r2 = e->file + basel[own] + 1;
			size_t kl = key_len(e, r2);

			if (e->dir)
				continue;
			if (kl == el && !memcmp(r2, entry, kl)) {
				e->fav = on ? 1 : 0;
				break;
			}
		}
		sort_bl = basel[own];
		if (alln[own] > 1)
			qsort(allbuf[own], (size_t)alln[own],
			      sizeof(allbuf[own][0]), by_tree);
		view_set(own);
		free(flat[own]);
		flat[own] = NULL;
		flatn[own] = 0;
		drop_labels(own);
	}
	fav_invalidate();
	/* the gamelist's new size and date: the cache file is right only
	 * when the store of this folder was right before the write; -1
	 * makes the next look read it again */
	if (fresh && !stat(listp, &lst)) {
		cnt[own].list_size = (long long)lst.st_size;
		cnt[own].list_time = (long long)lst.st_mtime;
	} else {
		cnt[own].list_time = -1;
	}
	games_counts_gen++;
	games_counts_show();
	games_lists_gen++;
	return 0;
}

/* rename the game <g> of the system <i>: the gamelist of the system
 * folder gets the new name first (NULL or an empty name removes the
 * gamelist's one and the file name shows), then the in-memory list
 * follows and is sorted again. The name is squeezed and trimmed the
 * way the reader reads it, so what shows and what is saved agree, and
 * a name of nothing but spaces counts as empty. Returns the game's
 * new place in its list, -1 when the arguments are bad or memory ran
 * out (nothing changed), -2 when the gamelist is damaged or not
 * readable (the rename was not saved), -3 when the card refused the
 * write (nothing changed), -4 when the gamelist is too big to edit
 * (not saved). */
int games_rename(int i, int g, const char *name)
{
	char entry[G_ENTRY_MAX], newname[128], nm[256], file[512], tmp[600];
	char base[600];
	const struct gsystem *s;
	struct ggame *list;
	const char *saved;
	int ng, j, ni = -1, grc, si, ri, favpage;
	size_t bl;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si])
		return -1;
	favpage = si == G_FAV;
	if (games_real(i, g, &ri, entry, sizeof(entry)))
		return -1;
	s = games_get(ri);
	/* a port's name is its config.json's: the options offer no Rename */
	if (!s || ports_is(s->folder))
		return -1;
	snprintf(file, sizeof(file), "%s", lists[si][g].file);
	saved = name;
	if (name) {
		snprintf(nm, sizeof(nm), "%s", name);
		saved = gl_squeeze(gl_trim(nm));
		if (!saved[0])
			saved = "";	/* spaces alone: the name goes */
	}
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	bl = strlen(base);
	if (strncmp(file, base, bl) || file[bl] != '/')
		return -1;
	grc = gamelist_set_name(s->folder, entry, file + bl + 1, saved);
	if (grc)
		return grc == -1 ? -2 : grc == -2 ? -1 : grc;
	/* what a counting process has read has the old name in it */
	if (lists[si][g].fav)
		games_counts_gen++;
	if (saved && saved[0]) {
		snprintf(newname, sizeof(newname), "%s", saved);
	} else {
		/* (the key of a game in a folder is a path: its last part
		 * is the game's file or folder) */
		const char *last = strrchr(entry, '/');

		display_name(newname, sizeof(newname),
			     last ? last + 1 : entry);
	}
	if (favpage) {
		list = lists[si];
		ng = listn[si];
		set_name(&list[g], newname);
		if (ng > 1)
			qsort(list, (size_t)ng, sizeof(*list), by_game);
		fav_rename(s->folder, entry, newname);
		fav_list_gen = fav_gen;
		drop_labels(si);
		/* the real system's list in memory still has the old name */
		if (lists[shown[ri]]) {
			list_drop(shown[ri]);
			drop_labels(shown[ri]);
		}
		games_lists_gen++;	/* the same array, its rows moved */
		for (j = 0; j < ng; j++)
			if (!strcmp(list[j].file, file)) {
				ni = j;
				break;
			}
		return ni;
	}
	list = lists[si];
	ng = listn[si];
	set_name(&list[g], newname);
	if (list[g].fav)
		fav_rename(s->folder, entry, newname);
	/* the folder's entries only, which sort as they did */
	sort_bl = basel[si];
	if (ng > 1)
		qsort(list, (size_t)ng, sizeof(*list), by_tree);
	/* the search's copy holds the old name */
	free(flat[si]);
	flat[si] = NULL;
	flatn[si] = 0;
	games_lists_gen++;	/* the same array, its rows moved */
	/* the list moved: the cached labels are keyed by the game's
	 * place in it, so they would show the wrong picture - the
	 * slots of this system go (keyed by the system, not by its
	 * shown place, which a later delete may change) */
	drop_labels(si);
	/* Favorites holds the old name if it was built */
	if (lists[G_FAV]) {
		list_drop(G_FAV);
		drop_labels(G_FAV);
	}
	for (j = 0; j < ng; j++)
		if (!strcmp(list[j].file, file)) {
			ni = j;
			break;
		}
	return ni;
}

/* the files of the i-th shown system changed: forget its list, count
 * it again and rebuild the shown systems */
static void games_recount(int i)
{
	int si = shown[i], oom;

	games_reload(i);
	oom = games_tally(sys[si].folder, NULL, &cnt[si]);
	sys[si].ngames = cnt[si].games;
	games_counts_gen++;
	if (oom) {
		char msg[160];

		fprintf(stderr, "x7fe: games: %s: out of memory, the system "
			"is hidden\n", sys[si].folder);
		snprintf(msg, sizeof(msg), T("Too many games to list in %s"),
			 sys[si].name);
		set_toast(msg);
	}
	games_counts_show();
}

/* what the files the last games_delete() removed held (0 for a game in a
 * folder that sorts games: Storage, which asks, has no row for one) */
static uint64_t del_bytes;

/* remove the game <g> of the system <i> for good: its file (or, for a game
 * that is a sub-folder of its own, the sub-folder with its contents), its
 * label picture, its gamelist entries. A game in a folder that sorts games
 * (a category) loses only its own files (rm_unit(): the file, what its
 * index names): the folder, its other games and their pictures stay. The
 * saves and memory-card images are not touched (they are not under the
 * game's folder, and the ones inside it are kept, with the folder). A CD
 * image sheet takes its track files with it.
 * The system is recounted and the shown list rebuilt: a display
 * index from before is not valid when the system ran out of games,
 * and the list of the system is forgotten (the next games_list()
 * builds it again).
 * 0 done, -1 the gamelist was damaged or would not write (the files
 * are gone either way), -2 the game itself could not be removed
 * (nothing was removed), -3 only partly (some of its files are gone,
 * the label and the gamelist are left alone) */
int games_delete(int i, int g)
{
	char tmp[600], base[600], full[1400], rel[500], entry[G_ENTRY_MAX];
	char start[256];
	const struct gsystem *s;
	struct stat st, bst;
	int sidx, ri, rc = 0, tracks = 0;

	del_bytes = 0;
	if (i < 0 || i >= nshown)
		return -2;
	sidx = shown[i];
	if (g < 0 || g >= listn[sidx] || !lists[sidx])
		return -2;
	if (games_real(i, g, &ri, entry, sizeof(entry)))
		return -2;
	s = games_get(ri);
	/* a port is a whole folder of someone's program: never from here
	 * (the options offer no Delete) */
	if (!s || ports_is(s->folder))
		return -2;
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	snprintf(full, sizeof(full), "%s/%s", base, entry);
	if (stat(base, &bst))
		return -2;
	/* (a row of Favorites is from the cache file, not from the card: only
	 * a game that its system's list has goes) */
	if (sidx == G_FAV && !games_real_game(i, g, NULL))
		return -2;
	/* the game itself: a plain file goes, a sub-folder that is one game
	 * goes whole; a link or anything else is refused. A CD image sheet
	 * is read BEFORE it goes: the sheet names the track files, and once
	 * it is gone they cannot be found */
	if (lstat(full, &st))
		return -2;
	/* a game in a folder: each folder on the way a real one on the
	 * game's device, and the game itself on it too */
	if (strchr(entry, '/') &&
	    (path_inside(base, entry, bst.st_dev) ||
	     st.st_dev != bst.st_dev))
		return -2;
	if (S_ISDIR(st.st_mode)) {
		if (folder_kind(full, md_roms(s->folder), entry, start,
				sizeof(start)) == 1)
			rc = rm_tree(full, bst.st_dev, start, &del_bytes);
		else
			rc = -1;	/* cannot be said: nothing goes */
	} else if (S_ISREG(st.st_mode)) {
		char jad[256] = "", other[1400];

		if ((md_roms(s->folder) & ROMS_J2ME) &&
		    ext_in_list(entry, "jar"))
			jad_beside(full, jad, sizeof(jad));
		snprintf(other, sizeof(other), "%s/%s", base, jad);
		if (strchr(entry, '/')) {
			/* a game in a folder that sorts games: its own files
			 * (rm_unit()), nothing of the folder's other games */
			rc = rm_unit(full, bst.st_dev, jad);
		} else if (ext_is_image(entry) &&
			   rm_cd_refs(base, entry, &tracks, &del_bytes)) {
			rc = -1;	/* tracks stay: keep the game */
		} else if (jad[0] && rm_jad(other, &tracks, &del_bytes)) {
			rc = -1;
		} else if (unlink(full)) {
			rc = -1;
		} else {
			del_bytes += (uint64_t)st.st_size;
		}
		if (rc && tracks)
			rc = -2;	/* some tracks are gone already */
	} else
		rc = -1;
	if (rc == -1)
		return -2;
	if (rc) {
		/* what is left must show as it now is on the card */
		sync();
		games_recount(ri);
		fav_invalidate();
		return -3;
	}
	/* the label picture (a missing one is fine) */
	snprintf(rel, sizeof(rel), "%s/%s/media/x7/%s.x7l", ROMS,
		 s->folder, entry);
	path_of(full, sizeof(full), rel);
	unlink(full);
	/* the gamelist entries of the game: a damaged gamelist is left alone
	 * and the delete still counts (its entries name files that are
	 * gone) */
	if (gamelist_remove_entry(s->folder, entry) != 0)
		rc = -1;
	sync();
	/* the list and the counts follow the card */
	games_recount(ri);
	fav_invalidate();
	return rc ? -1 : 0;
}

int games_delete_game(struct games_del *d)
{
	char folder[32], entry[G_ENTRY_MAX], old[G_ENTRY_MAX];
	const char *name;
	const struct gsystem *s;
	int rc, has_old, ri;

	if (!d)
		return -2;
	d->rc = -2;
	name = d->name ? d->name : "";
	snprintf(d->msg, sizeof(d->msg), "%s",
		 T("Could not delete the game."));
	if (d->i < 0 || d->i >= nshown)
		return -2;
	if (!games_get(d->i) || d->g < 0 || d->g >= listn[shown[d->i]] ||
	    !lists[shown[d->i]] ||
	    games_real(d->i, d->g, &ri, entry, sizeof(entry)))
		return -2;
	s = games_get(ri);
	if (!s)
		return -2;
	snprintf(folder, sizeof(folder), "%s", s->folder);
	/* the folder's old key, when this is the file the old scan started (read
	 * before the list moves) */
	has_old = !games_legacy_entry(d->i, d->g, old, sizeof(old));
	rc = games_delete(d->i, d->g);
	d->freed = del_bytes;
	if (rc == -2)
		return -2;
	/* the game's own settings go with it, except when the removal was
	 * only partial (rc -3): some of its files may still be there. A
	 * damaged gamelist inside games_delete() still counts as deleted
	 * (rc -1) */
	if (rc != -3) {
		settings_drop_entry(folder, entry);
		/* nor its place in the switcher, the boot resume's marker
		 * with it: a file added later under the name starts afresh */
		positions_forget(folder, entry);
		if (has_old) {
			/* its heir is gone: the next disc of the folder (the
			 * folder is one game again, under that very key) must not
			 * inherit what was kept for the folder: settings, the
			 * position, the gamelist's name, the label */
			char lp[600], full[700];

			settings_drop_entry(folder, old);
			positions_forget(folder, old);
			gamelist_remove_exact(folder, old);
			snprintf(lp, sizeof(lp), "%s/%s/media/x7/%s.x7l", ROMS,
				 folder, old);
			path_of(full, sizeof(full), lp);
			unlink(full);
		}
	}
	colors_invalidate();
	d->rc = rc;
	if (rc == -1)
		snprintf(d->msg, sizeof(d->msg),
			 T("Deleted %s (gamelist.xml not updated)"), name);
	else if (rc == -3)
		snprintf(d->msg, sizeof(d->msg),
			 T("Could not delete everything of %s"), name);
	else
		snprintf(d->msg, sizeof(d->msg), T("Deleted %s"), name);
	return rc;
}

int games_share_ready(void)
{
	char path[300];
	struct stat st;

	path_of(path, sizeof(path), ROMS);
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* x7-browser's share_problem(), with the paths through path_of() */
const char *games_share_problem(void)
{
	char sh[300], root[300];
	struct stat a, b;
	struct statvfs v;

	path_of(sh, sizeof(sh), "/share");
	path_of(root, sizeof(root), "/");
	if (stat(sh, &a) || stat(root, &b) || a.st_dev == b.st_dev)
		return NULL;
	if (statvfs(sh, &v))
		return NULL;
	if (v.f_flag & ST_RDONLY)
		return T("X7DATA is read-only: games will not save. Check "
			 "the card on a PC.");
	if ((unsigned long long)v.f_bavail * v.f_frsize < SHARE_LOW)
		return T("X7DATA is almost full: games may not save.");
	return NULL;
}

struct x7_system *games_model(int i)
{
	char base[300], path[600];
	const struct gsystem *s;
	int si;

	if (i < 0 || i >= nshown)
		return NULL;
	si = shown[i];
	s = games_get(i);
	if (!s->has_model)
		return NULL;
	if (model_loaded[si])
		return &model_store[si];
	if (model_failed[si])
		return NULL;	/* not again every frame */
	snprintf(base, sizeof(base), "%s/%s.x7s", MODELS_DIR,
		 model_id(s->folder));
	path_of(path, sizeof(path), base);
	if (x7s_load(path, &model_store[si])) {
		model_failed[si] = 1;
		return NULL;
	}
	model_loaded[si] = 1;
	return &model_store[si];
}

void games_models_free(int keep)
{
	int i, k = keep >= 0 && keep < nshown ? shown[keep] : -1;

	for (i = 0; i < G_SLOTS; i++) {
		if (i != k && model_loaded[i]) {
			x7s_free(&model_store[i]);
			model_loaded[i] = 0;
		}
		model_failed[i] = 0;	/* memory is back: may load now */
	}
	if (folder_loaded) {
		x7f_free(&folder_store);
		folder_loaded = 0;
	}
	folder_failed = 0;
}

void games_lists_free(int keep)
{
	int i, k = keep >= 0 && keep < nshown ? shown[keep] : -1;

	for (i = 0; i < G_SLOTS; i++)
		if (i != k && lists[i]) {
			list_drop(i);
			/* the cached labels are keyed by the game's
			 * place in its list: with the list gone they
			 * would show the wrong picture */
			drop_labels(i);
		}
}
