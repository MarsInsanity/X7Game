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
#include "games.h"
#include "gamelist.h"
#include "i18n.h"
#include "labels.h"
#include "ports.h"
#include "security.h"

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
 * by the system's own index, as the models are */
struct ggame *lists[G_MAX_SYSTEMS];
unsigned games_lists_gen;
int listn[G_MAX_SYSTEMS];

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
 * cannot be read or memory runs out. */
static int read_dir(const char *path, int md, struct ent **out, int *cd)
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
		if (hidden(de->d_name, md))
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
		/* the label pictures live in media/: never a game */
		if (dir && !strcmp(de->d_name, "media"))
			continue;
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

/* the entry key of the game whose file is <file>, under the system
 * folder <base>: its file name, or the sub-folder's name for a
 * sub-folder game - the key the gamelist and security.c use. The file
 * must be under <base> (games_entry() has checked the same); 0 ok,
 * -1 it is not */
static int entry_key_of(const char *base, const char *file,
			char *dst, size_t n)
{
	size_t bl = strlen(base);
	const char *rel, *slash;

	if (strncmp(file, base, bl) || file[bl] != '/')
		return -1;
	rel = file + bl + 1;
	slash = strchr(rel, '/');
	if (slash)
		snprintf(dst, n, "%.*s", (int)(slash - rel), rel);
	else
		snprintf(dst, n, "%s", rel);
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

		if (entry_key_of(base, g[i].file, entry, sizeof(entry)) ||
		    !sec_game_visible(folder, entry))
			continue;
		if (w != i)
			g[w] = g[i];
		w++;
	}
	return w;
}

/* the games of the folder <base>, the rom folder of the system <folder>
 * (a systems.txt folder name): the entries of read_dir() turned into
 * games. A sub-folder is one game when it holds a startable file (the
 * first sorted .m3u, else .cue, .chd, .pbp, .iso, else the first file not
 * hidden by the rules above; one level deep), otherwise it is left out.
 * When a CD image is in the folder, the tracks are skipped. Sorted by
 * display name. Returns the count; *out: malloc'd (the caller frees), or
 * NULL to only count. <sec_filter>: child mode's rule applies too
 * (security.h); 0 for the Security page, which lists what it hides. */
static int scan_games(const char *base, const char *folder,
		      struct ggame **out, int sec_filter)
{
	struct ent *e = NULL;
	struct ggame *g;
	int md = md_roms(folder);
	int cd, n, ng = 0, i;

	/* the Ports system: a game per port folder (ports.c), no gamelist,
	 * no Customization's hiding (a port is in no gamelist: "hide the
	 * unscraped" would hide them all); child mode's rule all the same */
	if (ports_is(folder)) {
		ng = ports_scan(base, &g);
		if (ng < 0)
			return 0;
		if (sec_filter)
			ng = sec_keep_shown(g, ng, base, folder);
		if (ng > 1)
			qsort(g, ng, sizeof(g[0]), by_game);
		if (out)
			*out = g;
		else
			free(g);
		return ng;
	}
	n = read_dir(base, md, &e, &cd);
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
			m = read_dir(path, md, &in, &icd);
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
	free(e);
	if (ng > 1)
		qsort(g, ng, sizeof(g[0]), by_game);
	if (out)
		*out = g;
	else
		free(g);
	return ng;
}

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
	n = scan_games(full, PORTS_FOLDER, &g, 0);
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
	free(lists[nsys]);
	lists[nsys] = g;
	listn[nsys] = n;
	games_lists_gen++;
	ports_si = nsys++;
}

int games_init(void)
{
	char full[600];
	FILE *f;
	char line[256];
	int i;

	nsys = nshown = 0;
	ports_si = -1;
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
			s->ngames = scan_games(full, folder, NULL, 1);
		}
	}
	fclose(f);
	ports_system();
	for (i = 0; i < nsys; i++)
		if (sys[i].ngames > 0)
			shown[nshown++] = i;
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
 * The list is malloc'd (the caller frees); the count comes back, or
 * -1 out of memory or the folder is not one of the card's systems */
int games_scan_folder(const char *folder, struct ggame **out)
{
	char path[300], full[600];

	if (!folder || !games_sys_folder(folder))
		return -1;
	snprintf(path, sizeof(path), "%s/%s", ROMS, folder);
	path_of(full, sizeof(full), path);
	return scan_games(full, folder, out, 0);
}

/* the entry key of the game <g> of the system folder <folder> (the key
 * games_scan_folder() listed): its file name, or the sub-folder's name
 * for a sub-folder game - the key the gamelist and security.c use.
 * 0 ok, -1 the game is not under the folder */
int games_key_of(const char *folder, const struct ggame *g,
		 char *dst, size_t n)
{
	char tmp[300], base[600];

	if (!folder || !g)
		return -1;
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, folder);
	path_of(base, sizeof(base), tmp);
	return entry_key_of(base, g->file, dst, n);
}

const struct ggame *games_list(int i, int *n)
{
	char path[300], full[600];
	int si;

	*n = 0;
	if (i < 0 || i >= nshown)
		return NULL;
	si = shown[i];
	if (!lists[si]) {
		const struct gsystem *s = games_get(i);
		struct ggame *g = NULL;
		int ng;

		snprintf(path, sizeof(path), "%s/%s", ROMS, s->folder);
		path_of(full, sizeof(full), path);
		ng = scan_games(full, s->folder, &g, 1);
		if (!g)
			return NULL;		/* out of memory: nothing shown */
		lists[si] = g;
		listn[si] = ng;
		games_lists_gen++;
	}
	*n = listn[si];
	return lists[si];
}

/* the entry key of the game <g> of the i-th shown system: the rom file
 * name, or the sub-folder's name for a sub-folder game. 0 ok, -1 no
 * such game */
int games_entry(int i, int g, char *dst, size_t n)
{
	char tmp[600], base[600];
	const struct gsystem *s;
	const struct ggame *gg;
	const char *rel, *slash;
	int si;

	if (i < 0 || i >= nshown)
		return -1;
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si])
		return -1;
	s = games_get(i);
	gg = &lists[si][g];
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	if (strncmp(gg->file, base, strlen(base)) ||
	    gg->file[strlen(base)] != '/')
		return -1;
	rel = gg->file + strlen(base) + 1;
	slash = strchr(rel, '/');
	if (slash)
		snprintf(dst, n, "%.*s", (int)(slash - rel), rel);
	else
		snprintf(dst, n, "%s", rel);
	return 0;
}

int games_loaded(int i)
{
	return i >= 0 && i < nshown && lists[shown[i]] != NULL;
}

/* forget the list of the i-th system (it changed on the card): the
 * next games_list() builds it again. A pointer into the list is not
 * valid afterwards */
void games_reload(int i)
{
	int j, si;

	if (i < 0 || i >= nshown)
		return;
	si = shown[i];
	if (!lists[si])
		return;
	free(lists[si]);
	lists[si] = NULL;
	listn[si] = 0;
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si) {
			free(lslot[j].px);
			lslot[j].live = 0;
		}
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

/* the track files named by CD image sheets */
struct tracks {
	char (*v)[256];
	size_t n, cap;
};

/* add a name a sheet gives, when it is one a delete may remove: a bare
 * file name of a kind the scan hides as a track. Anything else (a
 * path, a save, the gamelist, another game) is left out, so a sheet
 * can never take it away. 0 ok, -1 out of memory */
static int track_add(struct tracks *t, const char *name)
{
	size_t l = strlen(name);

	if (!l || l >= sizeof(t->v[0]) || strchr(name, '/') ||
	    strchr(name, '\\') || strstr(name, ".."))
		return 0;
	if (name[0] == '.' || !ext_is_track(name) || save_like(name))
		return 0;
	if (t->n == t->cap) {
		size_t ncap = t->cap ? t->cap * 2 : 16;
		void *nv = realloc(t->v, ncap * sizeof(t->v[0]));

		if (!nv)
			return -1;
		t->v = nv;
		t->cap = ncap;
	}
	memcpy(t->v[t->n++], name, l + 1);
	return 0;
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

/* remove the track files of the CD image sheet <entry> of <base>,
 * keeping those another sheet in the folder still names. A .m3u takes
 * nothing with it: the discs it lists are games of their own. The
 * sheet itself is not removed here. *removed: the files that went.
 * 0 ok, -1 a track could not be removed */
static int rm_cd_refs(const char *base, const char *entry, int *removed)
{
	struct tracks mine = { 0 }, others = { 0 };
	char path[1400];
	struct dirent *de;
	struct stat st;
	size_t i, j;
	DIR *d;
	int rc = 0;

	*removed = 0;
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
		if (unlink(path))
			rc = -1;
		else
			(*removed)++;
	}
out:
	free(mine.v);
	free(others.v);
	return rc;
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
		display_name(nm, sizeof(nm), entry);
		set_name(&list[g], nm);
	}
	if (ng > 1)
		qsort(list, (size_t)ng, sizeof(*list), by_game);
	games_lists_gen++;	/* the same array, its rows moved */
	/* the list moved: the cached labels are keyed by the game's
	 * place in it, so they would show the wrong picture - the
	 * slots of this system go (keyed by the system, not by its
	 * shown place, which a later delete may change) */
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si) {
			free(lslot[j].px);
			lslot[j].live = 0;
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
static void games_recount(int i, const char *base)
{
	int si = shown[i], j;

	games_reload(i);
	sys[si].ngames = scan_games(base, sys[si].folder, NULL, 1);
	nshown = 0;
	for (j = 0; j < nsys; j++)
		if (sys[j].ngames > 0)
			shown[nshown++] = j;
}

/* remove the game <g> of the system <i> for good: its file (or its
 * sub-folder with its contents), its label picture, its gamelist
 * entries. The saves and memory-card images are not touched (they
 * are not under the game's folder, and the ones inside it are kept,
 * with the folder). A CD image sheet takes its track files with it.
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
	/* the game itself: a plain file goes, a sub-folder with its
	 * contents; a link or anything else is refused. A CD image
	 * sheet is read BEFORE it goes: the sheet names the track
	 * files, and once it is gone they cannot be found */
	if (lstat(full, &st))
		return -2;
	if (S_ISDIR(st.st_mode))
		rc = rm_tree(full, bst.st_dev);
	else if (S_ISREG(st.st_mode)) {
		if (ext_is_image(entry) &&
		    rm_cd_refs(base, entry, &tracks))
			rc = -1;	/* tracks stay: keep the game */
		else if (unlink(full))
			rc = -1;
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
	/* the gamelist entries: a damaged gamelist is left alone and the
	 * delete still counts (its entries name files that are gone) */
	if (gamelist_remove_entry(s->folder, entry) != 0)
		rc = -1;
	sync();
	/* the list and the counts follow the card */
	games_recount(i, base);
	return rc ? -1 : 0;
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
}

void games_lists_free(int keep)
{
	int i, j, k = keep >= 0 && keep < nshown ? shown[keep] : -1;

	for (i = 0; i < nsys; i++)
		if (i != k && lists[i]) {
			free(lists[i]);
			lists[i] = NULL;
			listn[i] = 0;
			/* the cached labels are keyed by the game's
			 * place in its list: with the list gone they
			 * would show the wrong picture */
			for (j = 0; j < LABELS; j++)
				if (lslot[j].live && lslot[j].sys == i) {
					free(lslot[j].px);
					lslot[j].live = 0;
				}
		}
}
