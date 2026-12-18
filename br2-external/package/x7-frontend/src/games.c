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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "arcadedb.h"
#include "colors.h"
#include "foldermodel.h"
#include "games.h"
#include "gamelist.h"
#include "i18n.h"
#include "labels.h"
#include "ports.h"
#include "security.h"
#include "settings.h"
#include "toast.h"

#define SYSTEMS_FILE	"/usr/share/x7game/systems.txt"
#define MODELS_DIR	"/usr/share/x7game/frontend/models"
#define SHARE_LOW	(8ULL << 20)

static struct gsystem sys[G_MAX_SYSTEMS];
static int nsys;				/* every system with an emulator */
int shown[G_MAX_SYSTEMS];	/* the ones with at least 1 game */
int nshown;

/* the models, loaded lazily and kept (all but the current one are freed
 * before a game is launched); keyed by the system's own index, so a
 * delete that shifts the shown list leaves them in place */
static struct x7_system model_store[G_MAX_SYSTEMS];
static int model_loaded[G_MAX_SYSTEMS];
static int model_failed[G_MAX_SYSTEMS];	/* bad file or no memory */

/* the game lists, built when a system is first opened and kept; keyed
 * by the system's own index, as the models are. The whole list of a system
 * (allbuf: its games and its category folders, grouped by the folder they
 * are in) is one block; lists[]/listn[] are the slice of the folder that
 * is open (the top level at first), which is the list every page reads.
 * flat[] is the search's copy (games only, in the order of a top-level
 * list), made when asked for and only when there are folders. */
struct ggame *lists[G_MAX_SYSTEMS];
unsigned games_lists_gen;
int listn[G_MAX_SYSTEMS];
static struct ggame *allbuf[G_MAX_SYSTEMS];
static int alln[G_MAX_SYSTEMS];
static struct ggame *flat[G_MAX_SYSTEMS];
static int flatn[G_MAX_SYSTEMS];
static int ndirs[G_MAX_SYSTEMS];
/* the open folder: its path below the system's folder, "" at the top. It
 * outlives the list: a list made again (a reload, a delete) opens it
 * again, or the nearest folder above it that still has games */
static char curdir[G_MAX_SYSTEMS][G_KEY_MAX + 1];
/* the length of the system's folder path the list was made under (a
 * game's path below it starts after that and a '/') */
static size_t basel[G_MAX_SYSTEMS];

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

/* the list of the system si goes (the open folder is remembered) */
static void list_drop(int si)
{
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
static int list_failed[G_MAX_SYSTEMS];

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
	(void)emu;
	return 1;
#else
	char path[256];

	if (!strcmp(emu, "pcsx4all"))
		return access("/usr/bin/pcsx4all", X_OK) == 0;
	snprintf(path, sizeof(path), "/usr/lib/libretro/%s_libretro.so", emu);
	return access(path, R_OK) == 0;
#endif
}

static int save_like(const char *name);

/* the system folders whose .md files are roms (picodrive runs them; Sega
 * Pico games are .md too): everywhere else .md is Markdown, a read-me and
 * never a game. (.bin and .gen are no skipped extension: listed as is) */
static int md_roms(const char *folder)
{
	return !strcmp(folder, "megadrive") || !strcmp(folder, "pico");
}

/* x7-browser's hidden(); md: the folder is the Mega Drive one (md_roms()) */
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
	int i;

	if (name[0] == '.')
		return 1;
	if (!dot)
		return 0;
	for (i = 0; skip[i]; i++)
		if (!strcasecmp(dot + 1, skip[i]))
			return 1;
	if (!md && !strcasecmp(dot + 1, "md"))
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
	int i;

	if (!dot)
		return 0;
	for (i = 0; sv[i]; i++)
		if (!strcasecmp(dot + 1, sv[i]))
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

	*cd = 0;
	*oom = 0;
	*out = NULL;
	if (skips)
		*skips = 0;
	if (!d)
		return 0;
	while ((de = readdir(d))) {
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
	closedir(d);
	if (n > 1)
		qsort(e, n, sizeof(*e), by_ent);
	*out = e;
	return (int)n;
}

/* the display name: the file name without its extension, then without
 * trailing (...) / [...] groups and spaces */
static void display_name(char *dst, size_t n, const char *file)
{
	char buf[256];
	char *dot, *open;
	size_t len;
	int changed = 1;

	snprintf(buf, sizeof(buf), "%s", file);
	if ((dot = strrchr(buf, '.')) && dot != buf)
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
	snprintf(dst, n, "%s", buf);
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
 * the count follows (the same shape as gmeta_keep_shown()). Outside
 * child mode every game passes, so the list is left alone */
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
		w++;
	}
	return w;
}

/* the games of the folder <base> and of the folders below it: see
 * scan_games() further down, after the helpers it uses */
static int scan_games(const char *base, const char *folder,
		      struct ggame **out, int *nall, int sec_filter, int tree,
		      int *oom, int *skips);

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

static void ports_system(void)
{
	char path[300], full[600];
	struct gsystem *s;
	struct ggame *g = NULL;
	int n;

	ports_si = -1;
	if (nsys >= G_MAX_SYSTEMS)
		return;
	snprintf(path, sizeof(path), "%s/%s", ROMS, PORTS_FOLDER);
	path_of(full, sizeof(full), path);
	n = scan_games(full, PORTS_FOLDER, &g, NULL, 0, 0, NULL, NULL);
	if (n <= 0) {
		free(g);
		return;
	}
	s = &sys[nsys];
	memset(s, 0, sizeof(*s));
	snprintf(s->folder, sizeof(s->folder), "%s", PORTS_FOLDER);
	ports_lang = -1;
	ports_name(s);
	snprintf(s->emu[0], sizeof(s->emu[0]), "%s", PORTS_EMU);
	s->nemu = 1;
	ports_own_model = model_there(PORTS_MODEL);
	s->has_model = model_there(model_id(PORTS_FOLDER));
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
	s->ngames = n;
	list_drop(nsys);
	allbuf[nsys] = lists[nsys] = g;
	alln[nsys] = listn[nsys] = n;
	basel[nsys] = strlen(full);
	curdir[nsys][0] = 0;
	games_lists_gen++;
	ports_si = nsys++;
}

int games_init(void)
{
	char full[600], toast_name[64] = "";
	FILE *f;
	char line[256];
	int i, long_skips = 0;

	nsys = nshown = 0;
	ports_si = -1;
	memset(list_failed, 0, sizeof(list_failed));
	memset(curdir, 0, sizeof(curdir));	/* the systems are counted again */
	path_of(full, sizeof(full), SYSTEMS_FILE);
	f = fopen(full, "re");
	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f) && nsys < G_MAX_SYSTEMS) {
		char folder[32], emus[160], *name, *tok, *save;
		struct gsystem *s = &sys[nsys];
		int used, oom = 0, skips = 0;

		if (line[0] == '#' || sscanf(line, "%31s %159s %n", folder, emus, &used) < 2)
			continue;
		name = line + used;
		name[strcspn(name, "\r\n")] = 0;
		memset(s, 0, sizeof(*s));
		snprintf(s->folder, sizeof(s->folder), "%s", folder);
		/* the name column of systems.txt is the display name */
		snprintf(s->name, sizeof(s->name), "%s", *name ? name : folder);
		for (tok = strtok_r(emus, ",", &save); tok && s->nemu < G_MAX_EMU;
		     tok = strtok_r(NULL, ",", &save))
			if (emu_installed(tok))
				snprintf(s->emu[s->nemu++], sizeof(s->emu[0]), "%s", tok);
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
		{
			char path[300];

			snprintf(path, sizeof(path), "%s/%s", ROMS, folder);
			path_of(full, sizeof(full), path);
			s->ngames = scan_games(full, folder, NULL, NULL, 1, 0,
					       &oom, &skips);
		}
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
	ports_system();
	for (i = 0; i < nsys; i++)
		if (sys[i].ngames > 0)
			shown[nshown++] = i;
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
		int models = 0;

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
	/* "Ports" is a word: in the language shown now */
	if (shown[i] == ports_si)
		ports_name(&sys[ports_si]);
	return &sys[shown[i]];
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

const struct ggame *games_list(int i, int *n)
{
	char path[300], full[600];
	int si;

	*n = 0;
	if (i < 0 || i >= nshown)
		return NULL;
	si = shown[i];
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

/* the entry key of the game <g> of the i-th shown system: the rom file
 * name, or the sub-folder's name for a sub-folder game, or the path of
 * either for a game in a folder that sorts games (games_key_of()). 0 ok,
 * -1 no such game, or a folder of the list */
int games_entry(int i, int g, char *dst, size_t n)
{
	char tmp[600], base[600];
	const struct gsystem *s;
	int si;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si] || lists[si][g].dir)
		return -1;
	s = games_get(i);
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	return game_key_of(base, &lists[si][g], dst, n);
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
	/* no folder: the list is the whole list */
	if (!ndirs[si]) {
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

int games_find(int i, const char *key)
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
	return i >= 0 && i < nshown && lists[shown[i]] != NULL;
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
static int rm_dir(DIR *d, dev_t root_dev, int *kept)
{
	struct dirent *de;
	int err = 0;

	while ((de = readdir(d))) {
		char name[512];
		struct stat st;
		int dfd;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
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
		if (fstatat(dirfd(d), name, &st, AT_SYMLINK_NOFOLLOW))
			continue;	/* gone or cannot be said: skip */
		if (st.st_dev != root_dev) {
			err = -1;	/* a mount point: never cross */
			continue;
		}
		if (S_ISLNK(st.st_mode) || S_ISREG(st.st_mode)) {
			if (unlinkat(dirfd(d), name, 0))
				err = -1;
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

			if (rm_dir(sd, root_dev, &sub_kept))
				err = -1;
			closedir(sd);
			/* a folder that holds a save stays, and so do
			 * the ones above it: that is not a failure */
			if (sub_kept)
				*kept = 1;
			else if (unlinkat(dirfd(d), name, AT_REMOVEDIR))
				err = -1;
		} else {
			err = -1;	/* a device node or the like */
		}
	}
	return err;
}

/* remove the folder <path> and everything in it, or a single file;
 * root_dev is the device the game lives on (see rm_dir()). A save or
 * a memory-card image inside is kept and the folder stays for it.
 * 0 done, -1 nothing was removed, -2 only partly (some entries may
 * already be gone) */
static int rm_tree(const char *path, dev_t root_dev)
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
	err = rm_dir(d, root_dev, &kept);
	closedir(d);
	if (err)
		return -2;	/* partly: some entries may be gone */
	if (kept)
		return 0;	/* the folder stays for the saves */
	if (rmdir(path))
		return -2;	/* it is not empty after all */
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

/* a name an index gives, for the scan: a file's name as it is, or - when
 * the name is a path - the folder it starts in, with a '/' after it (the
 * folder is part of the game). A path that leaves the folder or starts at
 * the root names nothing. 0 ok, -1 out of memory */
static int ref_add(struct tracks *t, const char *name)
{
	const char *p = name, *sep;
	size_t l;
	char buf[256];

	while (p[0] == '.' && (p[1] == '/' || p[1] == '\\'))
		p += 2;
	sep = p + strcspn(p, "/\\");
	l = (size_t)(sep - p);
	if (!l || l >= sizeof(buf) - 1 || (l == 2 && p[0] == '.' && p[1] == '.'))
		return 0;
	memcpy(buf, p, l);
	if (*sep)
		buf[l++] = '/';
	buf[l] = 0;
	return tracks_put(t, buf, l);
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

/* add the track files of the sheet <sheet> of <base> to *t: the FILE
 * lines of a .cue, the fifth field of the lines of a .gdi (after its
 * first line, the track count), the same-stem .img and .sub of a
 * .ccd. A sheet that cannot be read names nothing. 0 ok, -1 out of
 * memory */
static int sheet_tracks(const char *base, const char *sheet,
			struct tracks *t)
{
	char path[1400], line[1200], name[300];
	int cue = ext_is(sheet, "cue"), first = 1, rc = 0;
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
		return 0;
	if (ext_is(sheet, "m3u")) {
		/* a playlist: every line names a file (or a path in a
		 * folder); only the scan's rule reads one (loose) */
		while (!rc && fgets(line, sizeof(line), f)) {
			char *p = m3u_line(line);

			if (p)
				rc = track_add(t, p);
		}
		fclose(f);
		return rc;
	}
	while (!rc && fgets(line, sizeof(line), f)) {
		char *p = line, *w;
		int i;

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
	fclose(f);
	return rc;
}

/* the track files of the CD image sheet <entry> of <base> that no other
 * sheet in the folder names: the ones a delete of it takes. Only files
 * there and regular are listed. A .m3u takes nothing with it: the discs
 * it lists are games of their own. *out: malloc'd (the caller frees);
 * 0 ok, -1 out of memory */
static int cd_rm_tracks(const char *base, const char *entry,
			struct tracks *out)
{
	struct tracks mine = { 0 }, others = { 0 };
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
	while (!rc && (de = readdir(d))) {
		if (de->d_name[0] == '.' || !ext_is_image(de->d_name) ||
		    ext_is(de->d_name, "m3u") ||
		    !strcasecmp(de->d_name, entry))
			continue;
		rc = sheet_tracks(base, de->d_name, &others);
	}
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
		if (lstat(path, &st) || !S_ISREG(st.st_mode))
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
static int rm_cd_refs(const char *base, const char *entry, int *removed)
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
		snprintf(path, sizeof(path), "%s/%s", base, t.v[i]);
		if (unlink(path))
			rc = -1;
		else
			(*removed)++;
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
	int md;			/* the Mega Drive folder (hidden()) */
	int collect;		/* build the games (else only count them) */
	struct ggame *g;
	int n, cap;
	int total;		/* the games met */
	int nested;		/* of them, in folders two or more deep */
	int oom;
	int skips;		/* entries left out: a path too long, a cap */
};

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

/* one game: the file <fname> of the folder <dir>, whose path below the
 * system's folder is <rel> (NULL: the top level). 1 made, 0 left out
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
	if (kl > G_KEY_MAX) {
		c->skips++;
		return 0;
	}
	if (depth >= 2 && c->nested >= G_NEST_MAX) {
		c->skips++;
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
	return 1;
}

/* a file that is never a game of its own: what a CD image keeps beside its
 * tracks (the subchannel, the libcrypt patch) and the audio tracks */
static int sidecar(const char *name)
{
	static const char *const sc[] = {
		/* i18n: no */	/* file extensions, not text */
		"sbi", "sub", "wav", "mp3", "ogg", "raw", NULL,
	};
	int i;

	for (i = 0; sc[i]; i++)
		if (ext_is(name, sc[i]))
			return 1;
	return 0;
}

/* is <name> (a folder: dir) one of the names the indexes gave? The card
 * does not tell upper from lower case */
static int ref_has(const struct tracks *t, const char *name, int dir)
{
	size_t i, l = strlen(name);

	for (i = 0; i < t->n; i++) {
		size_t vl = strlen(t->v[i]);

		if (dir) {
			if (vl == l + 1 && t->v[i][l] == '/' &&
			    !strncasecmp(t->v[i], name, l))
				return 1;
		} else if (vl == l && !strcasecmp(t->v[i], name)) {
			return 1;
		}
	}
	return 0;
}

/* the file name without its extension, to compare two */
static int same_stem(const char *a, const char *b)
{
	const char *da = strrchr(a, '.'), *db = strrchr(b, '.');
	size_t la = da ? (size_t)(da - a) : strlen(a);
	size_t lb = db ? (size_t)(db - b) : strlen(b);

	return la == lb && !strncasecmp(a, b, la);
}

/* the folder <path> (<rel> below the system's folder, <depth> folders
 * deep, 1 at the top level's sub-folders): F_GAME, F_CAT or F_EMPTY; the
 * games of it and below are made on the way. nodescend: it is a link, no
 * folder below it is looked into. The folder is read once. */
static int analyze_folder(struct sctx *c, const char *path, const char *rel,
			  int depth, int nodescend)
{
	struct ent *in = NULL;
	struct tracks refs = { .loose = 1 };
	int icd, m, oom = 0, skips = 0, i, nidx = 0, has_m3u = 0, lone = 0;
	int nfile = 0, ndir = 0, mark = c->n, kind = F_EMPTY;

	m = read_dir(path, c->md, &in, &icd, &oom, &skips);
	c->skips += skips;
	if (oom) {
		c->oom = 1;
		goto out;
	}
	if (m <= 0)
		goto out;
	for (i = 0; i < m; i++) {
		if (in[i].dir || !ext_is_image(in[i].name))
			continue;
		nidx++;
		has_m3u |= ext_is(in[i].name, "m3u");
	}
	/* read the indexes only when they can change the answer: not for a
	 * folder with nothing else in it and no playlist (an index never
	 * names another), and not for the usual one sheet and its one
	 * track, which has the sheet's name */
	if (nidx && (m > nidx || has_m3u)) {
		if (m == 2 && nidx == 1 && !has_m3u) {
			const struct ent *a = !in[0].dir &&
				ext_is_image(in[0].name) ? &in[0] : &in[1];
			const struct ent *b = a == &in[0] ? &in[1] : &in[0];

			lone = !b->dir && (ext_is(b->name, "bin") ||
					   ext_is(b->name, "img")) &&
			       same_stem(a->name, b->name);
			if (lone && ref_add(&refs, b->name)) {
				c->oom = 1;
				goto out;
			}
		}
		if (lone <= 0) {
			for (i = 0; i < m; i++)
				if (!in[i].dir && ext_is_image(in[i].name) &&
				    sheet_tracks(path, in[i].name, &refs)) {
					c->oom = 1;
					goto out;
				}
		}
	}
	for (i = 0; i < m; i++) {
		int r;

		if (in[i].dir || sidecar(in[i].name) ||
		    ref_has(&refs, in[i].name, 0))
			continue;
		r = emit(c, path, rel, in[i].name, depth);
		if (r < 0)
			goto out;
		nfile += r;
	}
	for (i = 0; i < m; i++) {
		char sub[1400], subrel[G_KEY_MAX + 2];
		int l, l2, k;

		if (!in[i].dir || ref_has(&refs, in[i].name, 1))
			continue;	/* the folder of a game's discs */
		if (nodescend || depth >= G_MAX_DEPTH)
			continue;
		l = snprintf(sub, sizeof(sub), "%s/%s", path, in[i].name);
		l2 = snprintf(subrel, sizeof(subrel), "%s/%s", rel,
			      in[i].name);
		if (l < 0 || (size_t)l >= sizeof(sub) || l2 < 0 ||
		    l2 > G_KEY_MAX) {
			c->skips++;
			continue;
		}
		k = analyze_folder(c, sub, subrel, depth + 1, in[i].lnk);
		if (c->oom)
			goto out;
		if (k != F_EMPTY)
			ndir++;
	}
	if (nfile == 1 && ndir == 0) {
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
	}
out:
	free(refs.v);
	free(in);
	return kind;
}

/* the top level: every file is a game (the tracks are left out when an
 * index is there), every folder is judged */
static void scan_top(struct sctx *c)
{
	struct ent *e = NULL;
	int cd, oom = 0, skips = 0, n, i;

	n = read_dir(c->base, c->md, &e, &cd, &oom, &skips);
	c->skips += skips;
	if (oom) {
		c->oom = 1;
		free(e);
		return;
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
			analyze_folder(c, path, e[i].name, 1, e[i].lnk);
			continue;
		}
		if (cd && ext_is_track(e[i].name))
			continue;		/* a track of the CD game */
		emit(c, c->base, NULL, e[i].name, 0);
	}
	free(e);
}

/* the order of a whole list: the games and folders of one folder together
 * (its path below the system's folder, bytewise), the folders first, then
 * as the lists always sorted */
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
	c.collect = out || gmeta_hiding() || (sec_filter && sec_child_on());
	scan_top(&c);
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
	if (ng && (out || gmeta_hiding())) {
		apply_gamelist(base, g, ng);
		/* arcade sets no gamelist entry covers: the built-in names */
		arcadedb_apply_folder(folder, g, ng);
	}
	/* what is hidden goes before the count and the sort */
	ng = gmeta_keep_shown(g, ng);
	if (sec_filter)
		ng = sec_keep_shown(g, ng, base, folder);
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

/* does the folder <path> hold exactly one game (the scan's rule above)?
 * 1 and *start, the name of the file that starts it; -1 it does not (it is
 * a category, or empty), or the folder cannot be read or memory ran out */
static int folder_kind(const char *path, int md, char *start, size_t sn)
{
	struct sctx c;
	const char *name;
	int k;

	memset(&c, 0, sizeof(c));
	c.md = md;
	c.collect = 1;
	k = analyze_folder(&c, path, "k", 1, 0);
	if (k != F_GAME || c.oom || c.n != 1) {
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

/* is the name <v>, as an index gives it (a folder ends in '/'), in the
 * list? */
static int ref_has_raw(const struct tracks *t, const char *v)
{
	size_t i;

	for (i = 0; i < t->n; i++)
		if (!strcasecmp(t->v[i], v))
			return 1;
	return 0;
}

/* remove the game that is the file <path>, in a folder that only sorts
 * games: the file, and what its index names (a sheet's tracks, a
 * playlist's discs and their tracks, a folder of discs) - but never what
 * another index of the folder also names (a shared track): the folder's
 * other games stay. What the index names goes first and the index last, so
 * a game that could not go whole is still there to see. root_dev: the
 * device the game lives on (rm_dir()). 0 done, -1 nothing was removed, -2
 * only partly */
static int rm_unit(const char *path, dev_t root_dev)
{
	struct tracks set = { .loose = 1 }, refs = { .loose = 1 };
	struct tracks others = { .loose = 1 };
	const char *slash = strrchr(path, '/');
	char dir[1400], name[256], full[1700];
	struct dirent *de;
	size_t i, j, dl;
	int rc = 0, removed = 0, bad = 0;
	DIR *d;

	if (!slash)
		return -1;
	dl = (size_t)(slash - path);
	if (dl >= sizeof(dir) || strlen(slash + 1) >= sizeof(name))
		return -1;
	memcpy(dir, path, dl);
	dir[dl] = 0;
	snprintf(name, sizeof(name), "%s", slash + 1);
	if (tracks_put(&set, name, strlen(name))) {
		rc = -1;
		goto out;
	}
	/* the file, what it names, what those name */
	for (i = 0; i < set.n; i++) {
		size_t l = strlen(set.v[i]);

		if (set.v[i][l - 1] == '/' || !ext_is_image(set.v[i]))
			continue;
		refs.n = 0;
		if (sheet_tracks(dir, set.v[i], &refs)) {
			bad = 1;
			break;
		}
		for (j = 0; j < refs.n; j++)
			if (!ref_has_raw(&set, refs.v[j]) &&
			    tracks_put(&set, refs.v[j], strlen(refs.v[j]))) {
				bad = 1;
				break;
			}
		if (bad)
			break;
	}
	/* what the folder's other indexes name stays with them */
	d = opendir(dir);
	if (!d)
		bad = 1;
	while (!bad && d && (de = readdir(d))) {
		if (de->d_name[0] == '.' || !ext_is_image(de->d_name) ||
		    ref_has_raw(&set, de->d_name))
			continue;
		if (sheet_tracks(dir, de->d_name, &others))
			bad = 1;
	}
	if (d)
		closedir(d);
	if (bad) {
		rc = -1;	/* cannot be said: nothing goes */
		goto out;
	}
	for (i = set.n; i-- > 0; ) {
		/* the index itself (the first) is the last to go */
		size_t l = strlen(set.v[i]);
		int folder = set.v[i][l - 1] == '/';
		struct stat st;

		if (ref_has_raw(&others, set.v[i]))
			continue;
		if (snprintf(full, sizeof(full), "%s/%s", dir, set.v[i]) >=
		    (int)sizeof(full)) {
			rc = -2;
			continue;
		}
		if (folder)
			full[strlen(full) - 1] = 0;
		if (lstat(full, &st))
			continue;	/* not there: nothing to remove */
		if (folder) {
			if (rm_tree(full, root_dev) >= 0)
				removed++;
			else
				rc = -2;
		} else if (S_ISREG(st.st_mode) || S_ISLNK(st.st_mode)) {
			if (unlink(full))
				rc = -2;
			else
				removed++;
		}
	}
out:
	free(set.v);
	free(refs.v);
	free(others.v);
	if (rc && !removed)
		return -1;
	return rc;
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
	struct stat st;
	int sidx;

	if (i < 0 || i >= nshown)
		return -1;
	sidx = shown[i];
	if (g < 0 || g >= listn[sidx] || !lists[sidx])
		return -1;
	s = games_get(i);
	if (ports_is(s->folder) ||
	    games_entry(i, g, entry, sizeof(entry)))
		return -1;
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	snprintf(full, sizeof(full), "%s/%s", base, entry);
	if (lstat(full, &st))
		return -1;
	if (S_ISDIR(st.st_mode))
		return folder_kind(full, md_roms(s->folder), start,
				   sizeof(start));
	if (S_ISREG(st.st_mode))
		return 0;
	return -1;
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
	char entry[G_ENTRY_MAX], nm[256], file[512], tmp[600], base[600];
	const struct gsystem *s;
	struct ggame *list;
	const char *saved;
	int ng, j, ni = -1, grc, si;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si])
		return -1;
	s = games_get(i);
	/* a port's name is its config.json's: the options offer no Rename */
	if (ports_is(s->folder) ||
	    games_entry(i, g, entry, sizeof(entry)))
		return -1;
	snprintf(file, sizeof(file), "%s", lists[si][g].file);
	saved = name;
	if (name) {
		snprintf(nm, sizeof(nm), "%s", name);
		saved = gl_squeeze(gl_trim(nm));
		if (!saved[0])
			saved = "";	/* spaces alone: the name goes */
	}
	/* games_entry() has checked that the file is under the system
	 * folder */
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	grc = gamelist_set_name(s->folder, entry, file + strlen(base) + 1,
				saved);
	if (grc)
		return grc == -1 ? -2 : grc == -2 ? -1 : grc;
	list = lists[si];
	ng = listn[si];
	if (saved && saved[0])
		set_name(&list[g], saved);
	else {
		/* (the key of a game in a folder is a path: its last part
		 * is the game's file or folder) */
		display_name(nm, sizeof(nm), strrchr(entry, '/') ?
			     strrchr(entry, '/') + 1 : entry);
		set_name(&list[g], nm);
	}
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
	for (j = 0; j < ng; j++)
		if (!strcmp(list[j].file, file)) {
			ni = j;
			break;
		}
	return ni;
}

/* the files of the i-th shown system changed: forget its list, count
 * it again and rebuild the shown systems */
static void games_recount(int i, const char *base)
{
	int si = shown[i], j, oom = 0;

	games_reload(i);
	sys[si].ngames = scan_games(base, sys[si].folder, NULL, NULL, 1, 0,
				    &oom, NULL);
	if (oom) {
		char msg[160];

		fprintf(stderr, "x7fe: games: %s: out of memory, the system "
			"is hidden\n", sys[si].folder);
		snprintf(msg, sizeof(msg), T("Too many games to list in %s"),
			 sys[si].name);
		set_toast(msg);
	}
	nshown = 0;
	for (j = 0; j < nsys; j++)
		if (sys[j].ngames > 0)
			shown[nshown++] = j;
}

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
	int sidx, rc = 0, tracks = 0;

	if (i < 0 || i >= nshown)
		return -2;
	sidx = shown[i];
	if (g < 0 || g >= listn[sidx] || !lists[sidx])
		return -2;
	s = games_get(i);
	/* a port is a whole folder of someone's program: never from here
	 * (the options offer no Delete) */
	if (ports_is(s->folder) ||
	    games_entry(i, g, entry, sizeof(entry)))
		return -2;
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	snprintf(full, sizeof(full), "%s/%s", base, entry);
	if (stat(base, &bst))
		return -2;
	/* the game itself: a plain file goes, a sub-folder that is one game
	 * goes whole; a link or anything else is refused. A CD image sheet
	 * is read BEFORE it goes: the sheet names the track files, and once
	 * it is gone they cannot be found */
	if (lstat(full, &st))
		return -2;
	if (S_ISDIR(st.st_mode)) {
		if (folder_kind(full, md_roms(s->folder), start,
				sizeof(start)) == 1)
			rc = rm_tree(full, bst.st_dev);
		else
			rc = -1;	/* cannot be said: nothing goes */
	} else if (S_ISREG(st.st_mode)) {
		if (strchr(entry, '/')) {
			/* a game in a folder that sorts games: its own files
			 * (rm_unit()), nothing of the folder's other games */
			rc = rm_unit(full, bst.st_dev);
		} else if (ext_is_image(entry) &&
			   rm_cd_refs(base, entry, &tracks)) {
			rc = -1;	/* tracks stay: keep the game */
		} else if (unlink(full)) {
			rc = -1;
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
		games_recount(i, base);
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
	games_recount(i, base);
	return rc ? -1 : 0;
}

int games_delete_game(struct games_del *d)
{
	char folder[32], entry[G_ENTRY_MAX];
	const char *name;
	const struct gsystem *s;
	int rc;

	if (!d)
		return -2;
	d->rc = -2;
	name = d->name ? d->name : "";
	snprintf(d->msg, sizeof(d->msg), "%s",
		 T("Could not delete the game."));
	if (d->i < 0 || d->i >= nshown)
		return -2;
	s = games_get(d->i);
	if (!s || d->g < 0 || d->g >= listn[shown[d->i]] ||
	    !lists[shown[d->i]] ||
	    games_entry(d->i, d->g, entry, sizeof(entry)))
		return -2;
	snprintf(folder, sizeof(folder), "%s", s->folder);
	rc = games_delete(d->i, d->g);
	if (rc == -2)
		return -2;
	/* the game's own settings go with it, except when the removal was
	 * only partial (rc -3): some of its files may still be there. A
	 * damaged gamelist inside games_delete() still counts as deleted
	 * (rc -1) */
	if (rc != -3)
		settings_drop_entry(folder, entry);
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

	for (i = 0; i < nsys; i++) {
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

	for (i = 0; i < nsys; i++)
		if (i != k && lists[i]) {
			list_drop(i);
			/* the cached labels are keyed by the game's
			 * place in its list: with the list gone they
			 * would show the wrong picture */
			drop_labels(i);
		}
}
