// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * games - the data: the systems of /usr/share/x7game/systems.txt (ported
 * from x7-browser.c), their display names and models, and the games of a
 * system in /share/roms/<folder>.
 *
 * A system's display name is the name column of systems.txt;
 * the model id is the folder, except fbneo -> arcade.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "games.h"

#define ROMS		"/share/roms"
#define SYSTEMS_FILE	"/usr/share/x7game/systems.txt"
#define MODELS_DIR	"/usr/share/x7game/frontend/models"
#define SHARE_LOW	(8ULL << 20)

static struct gsystem sys[G_MAX_SYSTEMS];
static int nsys;				/* every system with an emulator */
static int shown[G_MAX_SYSTEMS];	/* the ones with at least 1 game */
static int nshown;

/* the models, loaded lazily and kept (all but the current one are freed
 * before a game is launched) */
static struct x7_system model_store[G_MAX_SYSTEMS];
static int model_loaded[G_MAX_SYSTEMS];
static int model_failed[G_MAX_SYSTEMS];	/* bad file or no memory */

/* the game lists, built when a system is first opened and kept */
static struct ggame *lists[G_MAX_SYSTEMS];
static int listn[G_MAX_SYSTEMS];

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

/* x7-browser's hidden() */
static int hidden(const char *name)
{
	static const char *const skip[] = {
		"txt", "nfo", "xml", "json", "jpg", "jpeg", "png", "gif", "bmp",
		"pdf", "md", "htm", "html", "srm", "sav", "state", "cfg", "ini",
		"db", "lpl", NULL,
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
	return 0;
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
};

static int by_ent(const void *a, const void *b)
{
	return strcasecmp(((const struct ent *)a)->name,
			  ((const struct ent *)b)->name);
}

static int by_game(const void *a, const void *b)
{
	return strcasecmp(((const struct ggame *)a)->name,
			  ((const struct ggame *)b)->name);
}

/* read a rom folder (or a game's sub-folder): the entries x7-browser
 * would show, sorted by name; *cd: an image extension is present.
 * *out: a malloc'd, growable array (the caller frees) - no fixed cap,
 * a full NES or GBA set holds thousands of games. NULL when the folder
 * cannot be read or memory runs out. */
static int read_dir(const char *path, struct ent **out, int *cd)
{
	char full[1280];
	DIR *d = opendir(path);
	struct dirent *de;
	struct ent *e = NULL;
	size_t n = 0, cap = 0;

	*cd = 0;
	*out = NULL;
	if (!d)
		return 0;
	while ((de = readdir(d))) {
		int dir;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (hidden(de->d_name))
			continue;
		/* exFAT and FAT give the type with the name; stat() only
		 * when it is unknown, or to follow a link */
		if (de->d_type == DT_DIR || de->d_type == DT_REG) {
			dir = de->d_type == DT_DIR;
		} else if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
			struct stat st;

			snprintf(full, sizeof(full), "%s/%s", path, de->d_name);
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
		/* a name that would not fit would start the wrong path */
		if (strlen(de->d_name) >= sizeof(e[0].name))
			continue;
		if (n == cap) {
			size_t ncap = cap ? cap * 2 : 32;
			struct ent *ne = realloc(e, ncap * sizeof(*ne));

			if (!ne) {
				free(e);
				closedir(d);
				return 0;
			}
			e = ne;
			cap = ncap;
		}
		snprintf(e[n].name, sizeof(e[n].name), "%s", de->d_name);
		e[n].dir = dir;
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

/* the games of the folder <base>: the entries of read_dir() turned into
 * games. A sub-folder is one game when it holds a startable file (the
 * first sorted .m3u, else .cue, .chd, .pbp, .iso, else the first file not
 * hidden by the rules above; one level deep), otherwise it is left out.
 * When a CD image is in the folder, the tracks are skipped. Sorted by
 * display name. Returns the count; *out: malloc'd (the caller frees), or
 * NULL to only count. */
static int scan_games(const char *base, struct ggame **out)
{
	struct ent *e = NULL;
	struct ggame *g;
	int cd, n, ng = 0, i;

	n = read_dir(base, &e, &cd);
	g = calloc(n ? (size_t)n : 1, sizeof(*g));
	if (!g) {
		free(e);
		return 0;
	}
	for (i = 0; i < n; i++) {
		if (e[i].dir) {
			char path[1280];
			struct ent *in = NULL;
			int icd, m, j, k;
			const char *start = NULL;
			static const char *const pri[] = {
				"m3u", "cue", "chd", "pbp", "iso", NULL,
			};

			snprintf(path, sizeof(path), "%s/%s", base, e[i].name);
			m = read_dir(path, &in, &icd);
			for (j = 0; pri[j] && !start; j++)
				for (k = 0; k < m; k++)
					if (!in[k].dir && ext_is(in[k].name, pri[j])) {
						start = in[k].name;
						break;
					}
			if (!start)
				for (k = 0; k < m && !start; k++)
					if (!in[k].dir &&
					    !(icd && ext_is_track(in[k].name)))
						start = in[k].name;
			/* start points into in[]: build the path BEFORE
			 * free(in) (use-after-free). Build into path[]
			 * (big enough for the worst case) and copy only
			 * when it fits ggame.file. */
			if (start) {
				int l = snprintf(path, sizeof(path),
						"%s/%s/%s", base, e[i].name,
						start);
				if (l > 0 && (size_t)l < sizeof(g[ng].file)) {
					display_name(g[ng].name,
						     sizeof(g[ng].name),
						     e[i].name);
					memcpy(g[ng].file, path,
					       (size_t)l + 1);
					ng++;
				}
			}
			free(in);
			continue;
		}
		if (cd && ext_is_track(e[i].name))
			continue;		/* a track of the CD game */
		display_name(g[ng].name, sizeof(g[ng].name), e[i].name);
		snprintf(g[ng].file, sizeof(g[ng].file), "%s/%s",
			 base, e[i].name);
		ng++;
	}
	free(e);
	if (ng > 1)
		qsort(g, ng, sizeof(g[0]), by_game);
	if (out)
		*out = g;
	else
		free(g);
	return ng;
}

int games_init(void)
{
	char full[600];
	FILE *f;
	char line[256];
	int i;

	nsys = nshown = 0;
	path_of(full, sizeof(full), SYSTEMS_FILE);
	f = fopen(full, "re");
	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f) && nsys < G_MAX_SYSTEMS) {
		char folder[32], emus[160], *name, *tok, *save;
		struct gsystem *s = &sys[nsys];
		int used;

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
		/* the model id: the folder, except fbneo -> arcade */
		{
			char path[300];
			const char *id = !strcmp(folder, "fbneo") ? "arcade" : folder;

			snprintf(path, sizeof(path), "%s/%s.x7s", MODELS_DIR, id);
			path_of(full, sizeof(full), path);
			s->has_model = access(full, R_OK) == 0;
		}
		{
			char path[300];

			snprintf(path, sizeof(path), "%s/%s", ROMS, folder);
			path_of(full, sizeof(full), path);
			s->ngames = scan_games(full, NULL);
		}
		nsys++;
	}
	fclose(f);
	for (i = 0; i < nsys; i++)
		if (sys[i].ngames > 0)
			shown[nshown++] = i;
	return 0;
}

int games_nshown(void)
{
	return nshown;
}

const struct gsystem *games_get(int i)
{
	if (i < 0 || i >= nshown)
		return NULL;
	return &sys[shown[i]];
}

const struct ggame *games_list(int i, int *n)
{
	char path[300], full[600];

	*n = 0;
	if (i < 0 || i >= nshown)
		return NULL;
	if (!lists[i]) {
		const struct gsystem *s = games_get(i);
		struct ggame *g = NULL;
		int ng;

		snprintf(path, sizeof(path), "%s/%s", ROMS, s->folder);
		path_of(full, sizeof(full), path);
		ng = scan_games(full, &g);
		if (!g)
			return NULL;		/* out of memory: nothing shown */
		lists[i] = g;
		listn[i] = ng;
	}
	*n = listn[i];
	return lists[i];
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
		return "X7DATA is read-only: games will not save. Check the card on a PC.";
	if ((unsigned long long)v.f_bavail * v.f_frsize < SHARE_LOW)
		return "X7DATA is almost full: games may not save.";
	return NULL;
}

struct x7_system *games_model(int i)
{
	char base[300], path[600];
	const struct gsystem *s;

	if (i < 0 || i >= nshown)
		return NULL;
	s = games_get(i);
	if (!s->has_model)
		return NULL;
	if (model_loaded[i])
		return &model_store[i];
	if (model_failed[i])
		return NULL;	/* not again every frame */
	snprintf(base, sizeof(base), "%s/%s.x7s", MODELS_DIR,
		 !strcmp(s->folder, "fbneo") ? "arcade" : s->folder);
	path_of(path, sizeof(path), base);
	if (x7s_load(path, &model_store[i])) {
		model_failed[i] = 1;
		return NULL;
	}
	model_loaded[i] = 1;
	return &model_store[i];
}

void games_models_free(int keep)
{
	int i;

	for (i = 0; i < nshown; i++) {
		if (i != keep && model_loaded[i]) {
			x7s_free(&model_store[i]);
			model_loaded[i] = 0;
		}
		model_failed[i] = 0;	/* memory is back: may load now */
	}
}

void games_lists_free(int keep)
{
	int i;

	for (i = 0; i < nshown; i++)
		if (i != keep && lists[i]) {
			free(lists[i]);
			lists[i] = NULL;
			listn[i] = 0;
		}
}