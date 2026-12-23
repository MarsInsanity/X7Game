// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * apps - the Apps tab, see apps.h.
 *
 * The entries are files, not a table here: adding an app is adding its
 * .app file (and its icon), never changing this code. The format is
 * docs/APPS.md's: Key=Value lines, Name and Exec required, Icon and Order
 * optional, unknown keys and bad lines skipped.
 *
 * Right to left (docs/RTL-PLAN.md 2.4): the grid's first tile is at the
 * top right (the columns mirrored; a tile is drawn centred on its place,
 * its icon not flipped), the title and the drawer mark at the right, the
 * sort word and its bars at the left; Left/Right are screen directions
 * (D1). The panels are symmetric; their text is at the right.
 */
/* rtl: mirrored */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "app.h"
#include "appicon.h"
#include "appperm.h"
#include "appstore.h"
#include "apps.h"
#include "bugrep.h"
#include "dialog.h"
#include "ease.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "icons.h"
#include "input.h"
#include "launch.h"
#include "lift.h"
#include "frameclock.h"
#include "mirror.h"
#include "motion.h"
#include "page.h"
#include "ripple.h"
#include "security.h"
#include "sysconf.h"
#include "sysinfo.h"
#include "toast.h"

#define APPS_DIR	"/usr/share/x7game/apps"
#define USER_APPS_DIR	"/share/apps"
#define LAUNCHER	"/usr/bin/x7-launch"
#define FILE_MAX	4096	/* a .app is a few lines */
#define CONF_MAX	8192	/* an app.conf is longer (Description) */
#define ORDER_NONE	1000
#define APP_MAX_ARGS	8	/* as many as launch_apps.c passes on */
#define RESET_MS	30000	/* the RetroArch reset: a few file moves */

struct app {
	char name[68];		/* localised Name.<lang>, else Name */
	char icon[24];		/* Icon= or IconColor= stem */
	char exec[96];		/* the .app's Exec, or "--userapp <id>" */
	char file[256];		/* "<n>.app" | "<id>/app.conf": sort tie-break,
				 * app_key()'s hash and the Y focus-keep */
	char id[32];		/* the one id everything names it by */
	char ver[16], author[32];
	int order;
	unsigned char user;	/* 1 = /share/apps/<id> */
	unsigned char flags;	/* APPF_* */
};

static struct app apps[APPS_MAX];
static int napps;
static int by_name;		/* the sort: by name, else by Order */

/* the visible apps: the grid walks these positions - a position is an
 * apps[] index - rebuilt by apps_vis_changed() when child mode's rules or
 * the list change */
static int vis[APPS_MAX];
static int nvis;

/* ------------------------------------------------------------ the files */

static char *trim(char *s)
{
	char *e;

	while (*s == ' ' || *s == '\t' || *s == '\r')
		s++;
	e = s + strlen(s);
	while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' ||
			 e[-1] == '\n'))
		*--e = 0;
	return s;
}

/* bounded copies where the source's length is not visible to the compiler
 * (an id from a folder name, a path built from two names) */
static void copy_small(char *dst, size_t n, const char *src)
{
	size_t l = strlen(src);

	if (l >= n)
		l = n - 1;
	memcpy(dst, src, l);
	dst[l] = 0;
}

static void cat_small(char *dst, size_t n, const char *src)
{
	size_t l = strlen(dst), m = strlen(src);

	if (l + m >= n)
		m = n - l - 1;
	memcpy(dst + l, src, m);
	dst[l + m] = 0;
}

static void join_small(char *dst, size_t n, const char *a, const char *b)
{
	copy_small(dst, n, a);
	cat_small(dst, n, "/");
	cat_small(dst, n, b);
}

/* the value into dst without cutting a UTF-8 character in half; 1 when
 * it was cut */
static int copy_value(char *dst, size_t n, const char *v)
{
	size_t m = 0;

	while (v[m]) {
		unsigned char c = (unsigned char)v[m];
		size_t k = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 :
			   c >= 0xC0 ? 2 : 1, j;

		/* a lead byte whose continuation bytes are not all there
		 * (the value ends, or another character starts) is one
		 * byte: stepping k would run past the terminator */
		for (j = 1; j < k; j++)
			if (((unsigned char)v[m + j] & 0xC0) != 0x80) {
				k = 1;
				break;
			}
		if (m + k > n - 1)
			break;
		m += k;
	}
	memcpy(dst, v, m);
	dst[m] = 0;
	return v[m] != 0;
}

/* a single plain file-name component, as x7-launch's entry_ok() has it:
 * no path, no "." or "..", no leading "-" */
static int plain_char(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	       (c >= '0' && c <= '9') || c == '.' || c == '_' ||
	       c == '+' || c == '-';
}

static int plain_stem(const char *s)
{
	const char *p;

	if (!*s || *s == '-' || !strcmp(s, ".") || !strcmp(s, ".."))
		return 0;
	for (p = s; *p; p++)
		if (!plain_char(*p))
			return 0;
	return 1;
}

/* a relative path of plain names, ≤120 bytes, nothing absolute */
static int plain_entry(const char *s)
{
	const char *p = s, *q;

	if (!*s || *s == '/' || strlen(s) > 120)
		return 0;
	for (;;) {
		char part[121];
		size_t l;

		q = strchr(p, '/');
		l = q ? (size_t)(q - p) : strlen(p);
		if (!l || l >= sizeof(part))
			return 0;
		memcpy(part, p, l);
		part[l] = 0;
		if (!plain_stem(part))
			return 0;
		if (!q)
			return 1;
		p = q + 1;
	}
}

/* x7-launch's --userapp id: [a-z][a-z0-9._-]{0,30}, no "..", no trailing
 * "." - a folder with any other name cannot be launched */
static int valid_id(const char *s)
{
	size_t i, n = strlen(s);

	if (!n || n > 31 || s[0] < 'a' || s[0] > 'z' || s[n - 1] == '.' ||
	    strstr(s, ".."))
		return 0;
	for (i = 0; i < n; i++) {
		char c = s[i];

		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
		      c == '.' || c == '_' || c == '-'))
			return 0;
	}
	return 1;
}

static void skip_user(const char *id, const char *why)
{
	fprintf(stderr, "x7-frontend: %s: %s\n", id, why);
}

/* /share/apps/<id>/app.conf, with x7-launch's ua_manifest() caps. Every
 * failure skips the folder and says so once; the tab never breaks. */
static int read_user_app(const char *folder, const char *id, struct app *a)
{
	char buf[CONF_MAX + 1], path[900], lang[48];
	char idv[64] = "", namev[68] = "", locv[68] = "";
	char stem[24] = "", colour[24] = "";
	int entry_ok = 0, args = 0, args_bad = 0, root_ask = 0;
	size_t n, i;
	struct stat sb;
	char *line, *save;
	FILE *f;

	memset(a, 0, sizeof(*a));
	a->order = ORDER_NONE;
	a->user = 1;
	copy_small(a->id, sizeof(a->id), id);
	join_small(a->file, sizeof(a->file), id, "app.conf");
	copy_small(a->exec, sizeof(a->exec), "--userapp ");
	cat_small(a->exec, sizeof(a->exec), id);
	join_small(path, sizeof(path), folder, "app.conf");
	if (lstat(path, &sb) || !S_ISREG(sb.st_mode) ||
	    sb.st_size > CONF_MAX) {
		skip_user(id, "app.conf is a link, a folder or too large");
		return -1;
	}
	f = fopen(path, "re");
	if (!f) {
		skip_user(id, "app.conf could not be read");
		return -1;
	}
	n = fread(buf, 1, CONF_MAX, f);
	fclose(f);
	buf[n] = 0;
	/* ua_manifest()'s gsub(/\t/) + [[:cntrl:]] rule, plus a NUL: no
	 * value is ever given to a shell, but control bytes still spoil a
	 * key or a name */
	for (i = 0; i < n; i++) {
		unsigned char ch = (unsigned char)buf[i];

		if (!ch || ch == 0x7f || (ch < 0x20 && ch != '\t' &&
		    ch != '\r' && ch != '\n')) {
			skip_user(id, "a control character in app.conf");
			return -1;
		}
		if (ch == '\t')
			buf[i] = ' ';
	}
	/* a manifest key, not a UI string */
	/* i18n: no */
	snprintf(lang, sizeof(lang), "Name.%s", i18n_id(i18n_current()));
	for (line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *k = trim(line), *v, *eq;

		if (!*k || *k == '#')
			continue;
		eq = strchr(k, '=');
		if (!eq)
			continue;
		*eq = 0;
		k = trim(k);
		v = trim(eq + 1);
		if (strlen(k) > 32) {
			skip_user(id, "a key longer than 32 bytes");
			return -1;
		}
		if (!strcmp(k, "Id")) {
			snprintf(idv, sizeof(idv), "%s", v);
		} else if (!strcmp(k, "Name") || !strcmp(k, lang)) {
			char *dst = !strcmp(k, "Name") ? namev : locv;

			if (strlen(v) > 64 ||
			    copy_value(dst, sizeof(namev), v)) {
				skip_user(id, "a Name longer than 64 bytes");
				return -1;
			}
		} else if (!strcmp(k, "Icon") || !strcmp(k, "IconColor")) {
			int is_colour = !strcmp(k, "IconColor");

			/* a stem is one plain name; never let it near a
			 * path until it has been checked */
			if (!plain_stem(v)) {
				skip_user(id, "an icon stem that is not a plain "
					  "name");
				if (is_colour)
					colour[0] = 0;
				else
					stem[0] = 0;
				continue;
			}
			if (is_colour)
				snprintf(colour, sizeof(colour), "%s", v);
			else
				snprintf(stem, sizeof(stem), "%s", v);
		} else if (!strcmp(k, "Entry")) {
			if (!plain_entry(v)) {
				skip_user(id, "Entry is not a plain relative "
					  "path");
				return -1;
			}
			entry_ok = 1;
		} else if (!strcmp(k, "Args")) {
			const char *s = v;

			while (*s) {
				const char *b;

				while (*s == ' ' || *s == '\t')
					s++;
				if (!*s)
					break;
				b = s;
				while (*s && *s != ' ' && *s != '\t')
					s++;
				args++;
				if (s - b > 256)
					args_bad = 1;
			}
		} else if (!strcmp(k, "Root")) {
			root_ask = !strcmp(v, "ask");
		} else if (!strcmp(k, "Version")) {
			copy_value(a->ver, sizeof(a->ver), v);
		} else if (!strcmp(k, "Author")) {
			copy_value(a->author, sizeof(a->author), v);
		}
		/* Permissions is kept raw in app.conf: the Permissions page
		 * reads it on demand with ua_conf_get(). Description is
		 * 400 B and not copied here: the app page reads it too. */
	}
	if (strcmp(idv, id)) {
		skip_user(id, "Id is not the folder name");
		return -1;
	}
	if (!entry_ok || args > 4 || args_bad) {
		skip_user(id, "Entry or Args failed the manifest checks");
		return -1;
	}
	snprintf(a->name, sizeof(a->name), "%s", locv[0] ? locv : namev);
	if (!a->name[0]) {
		skip_user(id, "no Name");
		return -1;
	}
	/* IconColor wins when it has one; a bad one we already dropped */
	if (colour[0])
		a->flags |= APPF_COLOUR;
	snprintf(a->icon, sizeof(a->icon), "%s", colour[0] ? colour : stem);
	if (root_ask)
		a->flags |= APPF_ROOT_ASK;
	return 0;
}

/* one key of app.conf, by id or by full path: Version, Author and
 * Description are read on demand, not kept for all 64 apps */
int ua_conf_get(const char *id_or_path, const char *key, char *dst, size_t n)
{
	char rel[600], path[600], line[600];
	size_t kl;
	FILE *f;
	int found = 0;

	if (!id_or_path || !key || !dst || !n)
		return 0;
	dst[0] = 0;
	if (id_or_path[0] == '/') {
		copy_small(rel, sizeof(rel), id_or_path);
	} else {
		join_small(rel, sizeof(rel), USER_APPS_DIR, id_or_path);
		cat_small(rel, sizeof(rel), "/app.conf");
	}
	path_of(path, sizeof(path), rel);
	f = fopen(path, "re");
	if (!f)
		return 0;
	kl = strlen(key);
	while (!found && fgets(line, sizeof(line), f))
		/* i18n: no */
		if (!strncmp(line, key, kl) && line[kl] == '=') {
			char *v = line + kl + 1;

			v[strcspn(v, "\r\n")] = 0;
			snprintf(dst, n, "%s", trim(v));
			found = dst[0] != 0;
		}
	fclose(f);
	return found;
}

/* one .app file; 0 when it has a Name and an Exec */
static int read_app(const char *path, const char *file, struct app *a)
{
	char buf[FILE_MAX + 1], *line, *save;
	struct stat sb;
	FILE *f;
	size_t n;

	memset(a, 0, sizeof(*a));
	a->order = ORDER_NONE;
	if (stat(path, &sb) || !S_ISREG(sb.st_mode) || sb.st_size > FILE_MAX)
		return -1;
	f = fopen(path, "re");
	if (!f)
		return -1;
	n = fread(buf, 1, FILE_MAX, f);
	fclose(f);
	buf[n] = 0;
	for (line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *k = trim(line), *v, *eq;

		if (!*k || *k == '#')
			continue;
		eq = strchr(k, '=');
		if (!eq)
			continue;	/* not a Key=Value line */
		*eq = 0;
		k = trim(k);
		v = trim(eq + 1);
		if (!strcmp(k, "Name")) {
			copy_value(a->name, sizeof(a->name), v);
		} else if (!strcmp(k, "Icon")) {
			copy_value(a->icon, sizeof(a->icon), v);
		} else if (!strcmp(k, "Exec")) {
			/* cut arguments would start something else: such
			 * a file is left out, and says so */
			if (copy_value(a->exec, sizeof(a->exec), v)) {
				fprintf(stderr, "x7-frontend: %s: Exec is too "
					"long, the app is left out\n", file);
				a->exec[0] = 0;
				break;
			}
		} else if (!strcmp(k, "Order")) {
			char *end;
			long o = strtol(v, &end, 10);

			a->order = *v && !*end && o > 0 && o < 1000000 ?
				   (int)o : ORDER_NONE;
		}
	}
	snprintf(a->file, sizeof(a->file), "%s", file);
	{
		/* more arguments than the launch passes: left out, and said */
		int nargs = 0;
		const char *s = a->exec;

		while (*s) {
			while (*s == ' ' || *s == '\t')
				s++;
			if (!*s)
				break;
			nargs++;
			while (*s && *s != ' ' && *s != '\t')
				s++;
		}
		if (nargs > APP_MAX_ARGS) {
			fprintf(stderr, "x7-frontend: %s: more than %d "
				"arguments in Exec, the app is left out\n",
				file, APP_MAX_ARGS);
			return -1;
		}
	}
	/* the built-in's id, once and for all: the "--app <id>" token when
	 * it has one, else the .app file's name without its extension */
	{
		char id[33];
		size_t l;

		id[0] = 0;
		if (!strncmp(a->exec, "--app ", 6))
			sscanf(a->exec + 6, "%32s", id);
		if (!id[0]) {
			l = strlen(file);
			if (l > 4 && !strcmp(file + l - 4, ".app"))
				l -= 4;
			if (l >= sizeof(id))
				l = sizeof(id) - 1;
			memcpy(id, file, l);
			id[l] = 0;
		}
		copy_small(a->id, sizeof(a->id), id);
	}
	return a->name[0] && a->exec[0] ? 0 : -1;
}

static int cmp_order(const void *x, const void *y)
{
	const struct app *a = x, *b = y;
	int c;

	if (a->order != b->order)
		return a->order < b->order ? -1 : 1;
	c = strcasecmp(a->name, b->name);
	return c ? c : strcmp(a->file, b->file);
}

static int cmp_name(const void *x, const void *y)
{
	const struct app *a = x, *b = y;
	int c = strcasecmp(a->name, b->name);

	return c ? c : cmp_order(x, y);
}

void apps_resort(void)
{
	by_name = !strcmp(sysconf_get(SC_APPS_SORT, "order"), "alpha");
	qsort(apps, (size_t)napps, sizeof(apps[0]),
	      by_name ? cmp_name : cmp_order);
	/* the icon cache is keyed by the apps[] index, which a sort moves */
	app_icon_reset();
#ifdef X7_HEADLESS
	{
		/* the test build says the order */
		int i;

		fprintf(stderr, "x7fe: apps (%s):", by_name ? "alpha" :
			"order");
		for (i = 0; i < napps; i++)
			fprintf(stderr, "%s%s", i ? "|" : " ", apps[i].name);
		fprintf(stderr, "\n");
	}
#endif
	apps_vis_changed();
}

static int focus, panel_on, confirm_on, psel;
/* the options row that opened the confirmation: B, X or Cancel puts the
 * focus back on it (its index moves with the rows above it, App Info's) */
static int confirm_row;
static float scr, target;

void apps_init(void)
{
	char dir[600], path[900];
	struct dirent *de;
	DIR *d;
	int i;

	napps = 0;
	path_of(dir, sizeof(dir), APPS_DIR);
	d = opendir(dir);
	if (d) {
		while ((de = readdir(d)) && napps < APPS_MAX) {
			size_t l = strlen(de->d_name);

			if (l < 5 || strcmp(de->d_name + l - 4, ".app"))
				continue;
			snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
			if (!read_app(path, de->d_name, &apps[napps]))
				napps++;
		}
		closedir(d);
	}
	/* Then the card apps. Installing one is copying its folder onto
	 * /share/apps, so the tab scans again every time it is entered.
	 * A bad folder costs one line on stderr, never the whole tab. */
	path_of(dir, sizeof(dir), USER_APPS_DIR);
	d = opendir(dir);
	if (d) {
		while ((de = readdir(d)) && napps < APPS_MAX) {
			char folder[700];
			struct stat sb;

			if (!valid_id(de->d_name))
				continue;
			join_small(folder, sizeof(folder), dir, de->d_name);
			if (lstat(folder, &sb) || !S_ISDIR(sb.st_mode))
				continue;
			if (!read_user_app(folder, de->d_name, &apps[napps]))
				napps++;
		}
		closedir(d);
	}
	apps_resort();
	if (focus >= napps)
		focus = napps ? napps - 1 : 0;
	/* read every card app's grant file now, not only at a first start: an
	 * rc1/rc2 one gets its app= line, another app's goes. Writes nothing
	 * when nothing changed. Not in a safe start (safestart.h): it writes,
	 * and a crash in it must not be met a third time; appperm_gate()
	 * reads the file again before an app starts, child mode too */
	for (i = 0; i < napps; i++)
		if (apps[i].user && !getenv("X7FE_SAFE")) {
			struct appperm g;

			appperm_read(apps[i].id, &g);
		}
}

int apps_count(void)
{
	return napps;
}

/* An app's id, one string for everything that names it: the child-mode
 * rules and the tab's visibility, the Security page's rows, the launch's
 * authorization, the RetroArch reset and the Memory page's label. It is
 * stored at the scan: a card app's "<id>/app.conf" is not a unique file
 * name, so deriving it from Exec or the file would name them all the
 * same. The built-in's comes from its "--app <id>" token, else its .app
 * file's name without the extension - never the display Name. */
static const char *app_id(const struct app *a, char *dst, size_t n)
{
	snprintf(dst, n, "%s", a->id);
	return dst;
}

/* the visible position of an apps[] index, -1 when it is hidden */
static int vis_of(int i)
{
	int v;

	for (v = 0; v < nvis; v++)
		if (vis[v] == i)
			return v;
	return -1;
}

/* the focus sits on a visible app: when the rules hide it, the nearest
 * visible app takes it */
static void focus_fix(void)
{
	int i, v = vis_of(focus);

	if (v >= 0)
		return;
	if (!nvis) {
		focus = 0;
		return;
	}
	v = 0;
	for (i = 1; i < nvis; i++)
		if (abs(vis[i] - focus) < abs(vis[v] - focus))
			v = i;
	focus = vis[v];
}

void apps_vis_changed(void)
{
	int i;

	nvis = 0;
	for (i = 0; i < napps; i++) {
		char id[36];

		apps_id(i, id, sizeof(id));
		if (sec_app_visible(id))
			vis[nvis++] = i;
	}
	focus_fix();
}

/* the app at full-list index i (0..apps_count()-1, hidden or not) */
int apps_id(int i, char *dst, size_t n)
{
	if (i < 0 || i >= napps) {
		dst[0] = 0;
		return -1;
	}
	app_id(&apps[i], dst, n);
	return 0;
}

const char *apps_name(int i)
{
	return i >= 0 && i < napps ? apps[i].name : NULL;
}

int apps_user(int i)
{
	return i >= 0 && i < napps ? apps[i].user : 0;
}

unsigned apps_flags(int i)
{
	return i >= 0 && i < napps ? apps[i].flags : 0;
}

const char *apps_ver(int i)
{
	return i >= 0 && i < napps ? apps[i].ver : NULL;
}

const char *apps_author(int i)
{
	return i >= 0 && i < napps ? apps[i].author : NULL;
}

static int icon_of(const struct app *a);

/* the Settings page's icon in its own slot; a user app's icon is loaded
 * from its folder, a built-in's from the baked masks */
int apps_icon_draw(int i, int x, int y, int size, uint16_t c)
{
	char folder[700];
	const struct app *a;
	int id;

	if (i < 0 || i >= napps || size < 1)
		return 0;
	a = &apps[i];
	if (a->user) {
		path_of(folder, sizeof(folder), USER_APPS_DIR);
		cat_small(folder, sizeof(folder), "/");
		cat_small(folder, sizeof(folder), a->id);
		{
			int ok = app_icon_draw(i, folder, a->icon,
					       a->flags & APPF_COLOUR ? 1 : 0,
					       x, y, size, c);

			if (!ok)
				apps[i].flags |= APPF_BADICON;
			return ok;
		}
	}
	id = icon_of(a);
	if (id < 0)
		return 0;
	/* rtl: placed - the caller mirrored (x, y) */
	icon_draw_fit(id, x, y, size, size, c);
	return 1;
}

int apps_any_visible(void)
{
	return nvis > 0;
}

/* ---------------------------------------------------------- the drawer */

#define COLS		4
#define TITLE_Y		60
#define DIVIDER_Y	96
#define GRID_Y0		100
#define GRID_Y1		446
#define ROW_H		130
#define COL_W		150
#define GRID_X		20
#define TILE		64
#define TILE_R		14
#define GLYPH		46

static const struct {
	const char *stem;
	int icon;
} known_icons[] = {
	{ "retroarch", ICON_APP_RETROARCH },
	{ "pcsx4all", ICON_APP_PCSX4ALL },
	{ "files", ICON_APP_FILES },
};

static int icon_of(const struct app *a)
{
	size_t i;

	for (i = 0; i < sizeof(known_icons) / sizeof(known_icons[0]); i++)
		if (!strcmp(a->icon, known_icons[i].stem))
			return known_icons[i].icon;
	return -1;
}

/* the drawer's own mark: a 2 x 2 grid of rounded squares (19 px wide),
 * its left edge at x */
#define MARK_W	19
static void drawer_mark(int x, int y)
{
	int i;

	/* rtl: placed - x is apps_draw()'s rtl_x(); the mark is symmetric */
	for (i = 0; i < 4; i++)
		gfx_round_rect(x + (i % 2) * 11, y + (i / 2) * 11, 8, 8, 3,
			       C_ACCENT);
}

/* the sort: three lines, each shorter, then the word, at the end side
 * (mirrored as a group right to left: the word at the left edge, the
 * lines after it) */
static void draw_sort(void)
{
	const char *w = by_name ? T("ALPHABETIC") : T("DEFAULT ORDER");
	int x = 620 - gfx_text_width(15, w), i;

	rtl_text_end(620, TITLE_Y + 8, 15, C_ACCENT, w);
	for (i = 0; i < 3; i++)
		gfx_fill(rtl_x(x - 20, 12 - 4 * i), TITLE_Y + 11 + i * 5,
			 12 - 4 * i, 2, C_ACCENT);
}

static void draw_tile(int index, const struct app *a, int cx, int top,
		      int focused, float lift)
{
	char name[64], folder[700];
	int id, tx, ty, drawn = 0;

	/* rtl: placed - cx is apps_draw()'s rtl_px(): the tile is drawn
	 * centred on it, its icon and letter not flipped */
	if (focused) {
		/* the focused tile stands up from the page */
		lift_shadow(cx - 68, top + 4, 136, 122, 16, lift);
		top -= lift_dy(lift);
		gfx_round_rect(cx - 68, top + 4, 136, 122, 16, C_SEL);
	}
	tx = cx - TILE / 2;
	ty = top + 14;
	/* the app's glyph on a tinted rounded square: a card app's own
	 * icon first, then the built-in masks, then its first letter */
	gfx_round_rect(tx, ty, TILE, TILE, TILE_R, C_SURFACE);
	if (a->user && a->icon[0]) {
		path_of(folder, sizeof(folder), USER_APPS_DIR);
		cat_small(folder, sizeof(folder), "/");
		cat_small(folder, sizeof(folder), a->id);
		drawn = app_icon_draw(index, folder, a->icon,
				      a->flags & APPF_COLOUR ? 1 : 0,
				      cx - GLYPH / 2,
				      ty + (TILE - GLYPH) / 2, GLYPH,
				      C_ACCENT);
		if (!drawn)
			apps[index].flags |= APPF_BADICON;
	}
	if (!drawn && !a->user) {
		id = icon_of(a);
		if (id >= 0) {
			int iw = icon_width(id, GLYPH);

			icon_draw(id, cx - iw / 2, ty + (TILE - GLYPH) / 2,
				  GLYPH, C_ACCENT);
			drawn = 1;
		}
	}
	if (!drawn) {
		/* the whole first character, whatever its length in
		 * UTF-8 */
		unsigned char c = (unsigned char)a->name[0];
		size_t k = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 :
			   c >= 0xC0 ? 2 : 1;
		char l[5];

		memcpy(l, a->name, k);
		l[k] = 0;
		gfx_text_center(cx, ty + 18, 24, C_ACCENT, l);
	}
	/* the ROOT stand-in: the mask cannot be generated, so the tile
	 * says the word (§2.6) while the manifest asks for root */
	if (a->flags & APPF_ROOT_ASK)
		app_root_chip(tx - 2, ty - 9);
	gfx_text_fit(name, sizeof(name), 16, 132, a->name);
	gfx_text_center(cx, top + 92, 16, focused ? C_ACCENT : C_INK, name);
}

static void draw_panel(void);

/* the app's own number for the lift, from its file: the same app keeps
 * it when Y sorts the grid again (FNV-1a) */
static unsigned app_key(const struct app *a)
{
	unsigned h = 2166136261u;
	const char *s;

	for (s = a->file; *s; s++)
		h = (h ^ (unsigned char)*s) * 16777619u;
	return h;
}

int apps_draw(void)
{
	static const char *const l[] = { "Y", "X", "A" };
	static const char *const n[] = { N_("SORT"), N_("OPTIONS"),
					 N_("OPEN") };
	int i, vf, off = (int)(scr + 0.5f);

	if (!nvis)
		return 0;
	drawer_mark(rtl_x(22, MARK_W), TITLE_Y + 8);
	rtl_text_start(52, TITLE_Y + 4, 20, C_INK, T("Applications"));
	draw_sort();
	gfx_fill(GRID_X, DIVIDER_Y, 640 - 2 * GRID_X, 1, C_SURFACE);
	gfx_set_clip(0, GRID_Y0, 640, GRID_Y1);
	vf = vis_of(focus);
	for (i = 0; i < nvis; i++) {
		const struct app *a = &apps[vis[i]];
		int top = GRID_Y0 + (i / COLS) * ROW_H - off;

		if (top + ROW_H <= GRID_Y0 || top >= GRID_Y1)
			continue;
		/* the column mirrored: the first tile at the top right */
		draw_tile(vis[i], a,
			  rtl_px(GRID_X + COL_W / 2 + (i % COLS) * COL_W),
			  top, i == vf,
			  i == vf ? lift_amount(LIFT_APP(app_key(a))) :
				   0.0f);
	}
	gfx_set_clip(0, 0, 640, 480);
	/* the first-start prompt is hosted here, after the grid and inside
	 * the restored clip; its rows and hints own the whole screen */
	if (appperm_modal_open()) {
		appperm_modal_draw();
		return 1;
	}
	if (panel_on)
		draw_panel();
	else
		draw_hints(l, n, 3);
	return 1;
}

/* the focused row in view: the scroll heads there */
static void follow(void)
{
	int v = vis_of(focus);
	float top, vh = (float)(GRID_Y1 - GRID_Y0);

	if (v < 0)
		return;
	top = (float)((v / COLS) * ROW_H);
	if (top < target)
		target = top;
	if (top + ROW_H > target + vh)
		target = top + ROW_H - vh;
	if (target < 0)
		target = 0;
}

int apps_tick(double dt)
{
	static struct glide g;

	if (motion_level() == MOTION_MAX) {
		if (scr != target) {
			scr = target;
			return 1;
		}
		return 0;
	}
	return glide_step(&g, &scr, target, dt, EASE_SCROLL);
}

/* ------------------------------------------------- the options panel */

#define PX		90
#define PW		460

enum { P_OPEN, P_APPINFO, P_RESET, P_UNINSTALL };

static const char *const panel_names[] = {
	N_("Open"), N_("App Info"), N_("Reset RetroArch settings"),
	N_("Uninstall")
};

/* rows has room for four: a card app named retroarch is a card app to
 * uninstall and RetroArch to reset */
static int panel_rows(int *rows)
{
	char id[32];
	int n = 0;

	rows[n++] = P_OPEN;
	/* the app's page on the Settings tab: only when Settings is there
	 * (child mode takes it away, so the row goes too) */
	if (sec_settings_allowed())
		rows[n++] = P_APPINFO;
	/* a card app can be removed from the card, like Settings > Apps -
	 * and like it, not in child mode: that page is the parent's, and
	 * there is no PIN on this path */
	if (sec_settings_allowed() && !apps_id(focus, id, sizeof(id)) &&
	    apps[focus].user)
		rows[n++] = P_UNINSTALL;
	/* the reset is RetroArch's own: by the app's id, as the Security
	 * page and the launch know it */
	if (!apps_id(focus, id, sizeof(id)) && !strcmp(id, "retroarch"))
		rows[n++] = P_RESET;
	return n;
}

/* The app's options and its confirmations are Android dialogs (dialog.h),
 * made again from the state for every draw and key. psel is the focus: a
 * row of the options, or a button of the confirmation (0 CANCEL, the
 * negative one; 1 the action). confirm_on: 0 none, 1 reset, 2 uninstall. */
static long long panel_t0;
static int un_keep;			/* 0 unchecked: the data goes with the app */
static char un_id[32];			/* the tile's id, before apps_init() */
static char un_title[200];		/* the dialog keeps the pointer */
static char un_size[48];		/* the data folder's formatted size */
static char un_keep_text[96];		/* the checkbox's text, also kept by dlg */

/* the Uninstall confirmation names the data folder's size: one bounded
 * walk when the dialog opens, not one on every draw or key. The same safe
 * walker the Settings page uses counts allocated bytes without links. */
static void un_size_get(void)
{
	struct appsize sz;
	int i;

	memset(&sz, 0, sizeof(sz));
	for (i = 0; i < 16 && !appsize_step(un_id, &sz, 5); i++)
		;
	sysinfo_size(un_size, sizeof(un_size), sz.data);
}

static void panel_dlg(struct dlg *d)
{
	int rows[4], n = panel_rows(rows), i;

	if (confirm_on == 1) {
		dlg_begin(d, T("Reset RetroArch settings?"),
			  T("RetroArch's settings go back to the ones the "
			    "console came with: the controls, the hotkeys, "
			    "the menu's options. The old file is kept as "
			    "retroarch.cfg.old. Games, saves and core options "
			    "are not touched."), DLG_DESTRUCTIVE);
		dlg_button(d, T("Cancel"));
		dlg_button(d, T("Reset RetroArch settings"));
	} else if (confirm_on == 2) {
		snprintf(un_keep_text, sizeof(un_keep_text),
			 T("Keep %s of app data."), un_size);
		dlg_begin(d, un_title, NULL, DLG_DESTRUCTIVE);
		dlg_check(d, un_keep_text, NULL, &un_keep);
		dlg_button(d, T("Cancel"));
		dlg_button(d, T("Uninstall"));
	} else {
		dlg_begin(d, apps[focus].name, NULL, 0);
		for (i = 0; i < n; i++)
			dlg_row(d, T(panel_names[rows[i]]), NULL, 0);
	}
	d->t0 = panel_t0;
	dlg_focus(d, psel);
}

static void draw_panel(void)
{
	const char *const *l, *const *n;
	static struct dlg d;
	int k;

	panel_dlg(&d);
	dlg_draw(&d);
	k = dlg_hints(&d, &l, &n);
	draw_hints(l, n, k);
}

/* the child gets the signals' usual handling back, as a game does */
static void child_signals(void)
{
	signal(SIGPIPE, SIG_DFL);
	signal(SIGINT, SIG_DFL);
	signal(SIGQUIT, SIG_DFL);
	signal(SIGTERM, SIG_DFL);
	signal(SIGHUP, SIG_DFL);
}

/* x7-launch --reset-config retroarch, waited for (30 s at most: then it
 * is stopped); its exit status, -1 when it could not run or hung */
static int run_reset(void)
{
	pid_t pid;

#ifdef X7_HEADLESS
	const char *fake = getenv("X7FE_FAKE_RESET");

	fprintf(stderr, "x7fe: reset command: %s --reset-config retroarch\n",
		LAUNCHER);
	if (!fake)
		return 0;
	pid = fork();
	if (pid == 0) {
		child_signals();
		setpgid(0, 0);
		execl("/bin/sh", "sh", "-c", fake, "x7-launch",
		      "--reset-config", "retroarch", (char *)NULL);
		_exit(127);
	}
#else
	pid = fork();
	if (pid == 0) {
		child_signals();
		setpgid(0, 0);
		execl(LAUNCHER, LAUNCHER, "--reset-config", "retroarch",
		      (char *)NULL);
		_exit(127);
	}
#endif
	if (pid < 0)
		return -1;
	setpgid(pid, pid);
	return child_wait(pid, RESET_MS);
}

static void do_reset(void)
{
	int rc = run_reset();

	if (rc == 0)
		set_toast(T("RetroArch settings reset"));
	else if (rc == 4)
		set_toast(T("An emulator is running: RetroArch settings not "
			    "reset"));
	else if (rc == 1)
		set_toast(T("Could not reset the RetroArch settings"));
	else {
		char m[64];

		snprintf(m, sizeof(m), T("Could not reset the RetroArch "
			 "settings (error %d)"), rc);
		set_toast(m);
	}
}

/* the same safe delete and rescan as Settings > Apps' Uninstall: the card
 * folder, the optional data folder and the perms file, then the tile goes
 * away in this run (apps_vis_changed() also puts the focus back on a tile) */
static void do_uninstall(void)
{
	char appdir[600], datadir[600], rel[600], perms[700];
	unsigned long long freed = 0;
	int ok = 1;

	/* the options only offer this outside child mode; a panel that was
	 * already open when child mode came on must not finish it */
	if (sec_child_on()) {
		set_toast(T("Could not uninstall the app"));
		return;
	}
	appstore_dir(appdir, sizeof(appdir), un_id, 0);
	appstore_dir(datadir, sizeof(datadir), un_id, 1);
	if (!appdir[0] || rm_tree(appdir, &freed))
		ok = 0;
	if (ok && !un_keep && datadir[0])
		rm_tree(datadir, &freed);
	if (ok) {
		path_of(rel, sizeof(rel), PERMS_DIR);
		/* i18n: no */
		snprintf(perms, sizeof(perms), "%s/%.31s.perms", rel, un_id);
		unlink(perms);
		/* the id leaves child mode's lists too: another app that
		 * later gets this id must not be allowed by the parent's
		 * choice for this one (a failed save leaves it, as a rule
		 * that cannot be written always does) */
		sec_app_forget(un_id);
	}
	/* look at the card again either way: a removal that stopped early
	 * (a path too long to follow) leaves what it left, and the tile must
	 * show that and not a stale list */
	apps_init();
	apps_vis_changed();
	set_toast(ok ? T("App uninstalled") : T("Could not uninstall the app"));
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: apps uninstall %s data=%d ok=%d\n", un_id,
		!un_keep, ok);
#endif
}

/* the app as the launcher and child mode's rules name it: the one id
 * (app_id()), never the display name */
static void launch_focused(void)
{
	char id[32];

	apps_id(focus, id, sizeof(id));
	if (!appperm_gate(id))
		return;		/* the first-start prompt is up instead */
	start_app(apps[focus].exec, id);
}

static int panel_key(int k)
{
	int rows[4], n = panel_rows(rows);
	struct dlg d;

	panel_dlg(&d);
	if (k == K_X) {		/* closes the options, as B */
		if (confirm_on) {
			/* the confirmation answers X as B: back to the
			 * options, the way options.c's delete panel
			 * closes its own confirm */
			confirm_on = 0;
			psel = confirm_row;
			/* panel_t0 stays: a refill of the dialog that is up,
			 * not a new one that fades in */
		} else {
			panel_on = 0;
		}
		ui_seq++;
		return 1;
	}
	switch (dlg_key(&d, k)) {
	case DLG_MOVED:
		psel = d.focus;
		break;
	case DLG_CANCEL:
		if (confirm_on) {
			confirm_on = 0;	/* back to the options */
			psel = confirm_row;
		} else {
			panel_on = 0;
		}
		break;
	case DLG_PRESS:			/* a button of the confirmation */
		if (d.pick == 1 && confirm_on == 2) {
			do_uninstall();
			confirm_on = panel_on = 0;
		} else if (d.pick == 1) {
			confirm_on = panel_on = 0;
			do_reset();
		} else {
			confirm_on = 0;	/* Cancel, like B */
			psel = confirm_row;
		}
		break;
	case DLG_CHECK:		/* A on the Uninstall checkbox: dlg_key()
				 * already flipped un_keep through its pointer */
		psel = d.pick;	/* refilled as it is: panel_t0 stays, no new
				 * open animation */
		break;
	case DLG_SELECT:		/* a row of the options */
		psel = d.pick;
		if (rows[d.pick] == P_OPEN) {
			panel_on = 0;
			launch_focused();
		} else if (rows[d.pick] == P_APPINFO) {
			/* the panel goes and the Settings tab slides in on
			 * the app's page */
			char id[32];

			panel_on = 0;
			apps_id(focus, id, sizeof(id));
			nav_open_app_info(id);
		} else if (rows[d.pick] == P_RESET) {
			confirm_on = 1;
			confirm_row = d.pick;
			psel = 0;	/* Cancel first */
			panel_t0 = now_ms();
		} else if (rows[d.pick] == P_UNINSTALL) {
			apps_id(focus, un_id, sizeof(un_id));
			/* i18n: no - the name is the app's own */
			snprintf(un_title, sizeof(un_title), T("Uninstall %s?"),
				 apps_name(focus));
			un_keep = 0;		/* unchecked deletes the data */
			un_size_get();
			confirm_on = 2;
			confirm_row = d.pick;
			psel = 0;	/* the checkbox first */
			panel_t0 = now_ms();
		}
		break;
	}
	(void)n;
	ui_seq++;
	return 1;
}

/* child mode came on with the options (or a confirmation) open: they go,
 * so the child finds the grid and not the parent's menu */
void apps_panel_close(void)
{
	panel_on = confirm_on = 0;
	psel = 0;
}

int apps_modal(void)
{
	return panel_on || appperm_modal_open();
}

int apps_mode(void)
{
	if (appperm_modal_open())
		return appperm_modal_mode();	/* 3: the grant prompt */
	return !panel_on ? 0 : confirm_on ? 2 : 1;
}

int apps_key(int k)
{
	int v = vis_of(focus);

	if (!nvis)
		return 0;
	if (appperm_modal_open())
		return appperm_modal_key(k);
	if (panel_on)
		return panel_key(k);
	if (v < 0)
		v = 0;
	/* screen directions (D1): right to left the grid's columns are
	 * mirrored, so Left goes to the next tile in the row */
	switch (rtl_key(k)) {
	case K_LEFT:
		if (v % COLS)
			v--;
		break;
	case K_RIGHT:
		if (v % COLS < COLS - 1 && v + 1 < nvis)
			v++;
		break;
	case K_UP:
		if (v >= COLS)
			v -= COLS;
		break;
	case K_DOWN:
		if (v + COLS < nvis)
			v += COLS;
		else if (v / COLS < (nvis - 1) / COLS)
			v = nvis - 1;	/* the last row is shorter */
		break;
	case K_A:
		launch_focused();
		return 1;
	case K_X:
		panel_on = 1;
		confirm_on = 0;
		psel = 0;
		panel_t0 = now_ms();
#ifdef X7_HEADLESS
		{
			int rows[4], n = panel_rows(rows), i;
			char id[32];

			apps_id(focus, id, sizeof(id));
			fprintf(stderr, "x7fe: app options %s:", id);
			for (i = 0; i < n; i++)
				fprintf(stderr, " [%s]", T(panel_names[rows[i]]));
			fprintf(stderr, "\n");
		}
#endif
		ui_seq++;
		return 1;
	case K_Y:
		by_name = !by_name;
		if (sysconf_set(SC_APPS_SORT, by_name ? "alpha" : "order"))
			set_toast(T("Could not save the setting"));
		{
			char keep[256];
			int i;

			/* the focus stays on the same app */
			snprintf(keep, sizeof(keep), "%s", apps[focus].file);
			apps_resort();
			for (i = 0; i < napps; i++)
				if (!strcmp(apps[i].file, keep)) {
					focus = i;
					break;
				}
			focus_fix();
#ifdef X7_HEADLESS
			fprintf(stderr, "x7fe: apps focus after sort: %s\n",
				apps[focus].name);
#endif
		}
		follow();
		ui_seq++;
		return 1;
	default:
		return 0;
	}
	if (focus != vis[v]) {
		focus = vis[v];
		follow();
		ui_seq++;
	}
	return 1;
}
