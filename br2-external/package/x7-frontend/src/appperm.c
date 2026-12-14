// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * appperm - a card app's grants, the Apps tab's first-start prompt and the
 * Permissions page. See appperm.h and docs/APP-PLATFORM.md 2.5/2.6.
 *
 * x7-launch is the authority at run time: this module only writes the file
 * it reads and makes the fingerprint it checks. Nothing here grants a key
 * the manifest did not ask for, and no write follows a link.
 */
/* rtl: mirrored */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "appperm.h"
#include "apps.h"
#include "bootfile.h"
#include "dialog.h"
#include "frame.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "launch.h"
#include "nav.h"
#include "pinpick.h"
#include "security.h"
#include "toast.h"
#include "ui.h"
#include "wlist.h"

#ifdef X7_HEADLESS
static void trace(const char *fmt, ...)
{
	va_list ap;

	fprintf(stderr, "x7fe: perm ");
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}
#else
#define trace(...)	((void)0)
#endif

/* ------------------------------------------------------- the grant file */

#define GRANT_MAX	4096	/* as much as ua_grants() is asked to read */
#define CONF_MAX	8192	/* as in phase A's read_user_app() */
#define USER_APPS_DIR	"/share/apps"

/* x7-launch's --userapp id, re-checked at every write */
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

static char *trim(char *s)
{
	char *e;

	while (*s == ' ' || *s == '\t' || *s == '\r')
		s++;
	e = s + strlen(s);
	while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'))
		e--;
	*e = 0;
	return s;
}

/* the raw boot path, as bootfile_write() takes it (it path_of()s once);
 * for a direct open/lstat use grant_full() instead */
static void grant_path(char *dst, size_t n, const char *id)
{
	/* i18n: no */
	snprintf(dst, n, "%s/%s.perms", PERMS_DIR, id);
}

static void grant_full(char *dst, size_t n, const char *id)
{
	char rel[600];

	grant_path(rel, sizeof(rel), id);
	path_of(dst, n, rel);
}

/* an all-zero grant means nothing is granted */
static void grant_clear(struct appperm *g)
{
	memset(g, 0, sizeof(*g));
}

int appperm_read(const char *id, struct appperm *g)
{
	char path[600], buf[GRANT_MAX + 1], line[600];
	struct stat sb;
	size_t n;
	FILE *f;

	grant_clear(g);
	if (!valid_id(id))
		return -1;
	grant_full(path, sizeof(path), id);
	if (lstat(path, &sb) || !S_ISREG(sb.st_mode))
		return -1;
	f = fopen(path, "re");
	if (!f)
		return -1;
	n = fread(buf, 1, GRANT_MAX, f);
	fclose(f);
	buf[n] = 0;
	/* one Key=Value per line, the last one wins, as ua_grants() has it */
	{
		char *p = buf;

		while (*p) {
			char *e = strchr(p, '\n'), *eq, *k, *v;
			size_t l;

			if (e)
				*e = 0;
			l = strlen(p);
			if (l >= sizeof(line))
				l = sizeof(line) - 1;
			memcpy(line, p, l);
			line[l] = 0;
			p = e ? e + 1 : p + strlen(p);
			k = trim(line);
			if (!*k || *k == '#')
				continue;
			eq = strchr(k, '=');
			if (!eq)
				continue;
			*eq = 0;
			k = trim(k);
			v = trim(eq + 1);
			/* i18n: no - file keys */
			if (!strcmp(k, "root")) {
				g->root = !strcmp(v, "1") ? 1 :
					  !strcmp(v, "refused") ? 2 : 0;
			} else if (!strcmp(k, "root_author")) {
				size_t i;

				if (strlen(v) == 64) {
					for (i = 0; i < 64 &&
					     ((v[i] >= '0' && v[i] <= '9') ||
					      (v[i] >= 'a' && v[i] <= 'f')); i++)
						;
					if (i == 64)
						memcpy(g->root_author, v, 64);
				}
			} else if (!strcmp(k, "root_at")) {
				snprintf(g->root_at, sizeof(g->root_at),
					 "%s", v);
			} else if (!strncmp(k, "storage.", 8)) {
				int i;

				for (i = 0; i < 7; i++) {
					static const char *const a[] = {
					/* i18n: no */
						"games", "saves", "photos",
					/* i18n: no */
						"music", "video", "books",
					/* i18n: no */
						"other" };
					char key[24];

					/* i18n: no */
					snprintf(key, sizeof(key), "storage.%s",
						 a[i]);
					if (!strcmp(k, key)) {
						if (!strcmp(v, "ro") ||
						    !strcmp(v, "rw"))
							snprintf(g->storage[i],
								 sizeof(g->storage[i]),
								 "%s", v);
						break;
					}
				}
			} else if (!strcmp(k, "display")) {
				g->display = !strcmp(v, "1");
			} else if (!strcmp(k, "input")) {
				g->input = !strcmp(v, "1");
			} else if (!strcmp(k, "audio")) {
				g->audio = !strcmp(v, "1");
			} else if (!strcmp(k, "settings")) {
				g->settings = !strcmp(v, "1");
			} else if (!strcmp(k, "asked")) {
				g->asked = !strcmp(v, "1");
			}
		}
	}
	return 0;
}

/* the inverse: only grant keys are written; an off switch has no key.
 * Everything the caller did not change was loaded first, so it survives. */
int appperm_write(const char *id, const struct appperm *g)
{
	char path[600], dir[600], text[GRANT_MAX + 1], at[32];
	static const char *const areas[] = {
	/* i18n: no */
		"games", "saves", "photos", "music", "video", "books",
	/* i18n: no */
		"other" };
	struct stat sb;
	time_t t;
	struct tm tm;
	size_t used = 0;
	int i, n;

	if (!valid_id(id))
		return -1;
	grant_path(path, sizeof(path), id);
	/* a link is never followed, neither to write nor to make the dir */
	{
		char full[600];

		grant_full(full, sizeof(full), id);
		if (!lstat(full, &sb) && S_ISLNK(sb.st_mode))
			return -1;
	}
	path_of(dir, sizeof(dir), PERMS_DIR);
	if (mkdir(dir, 0755) && errno != EEXIST)
		return -1;
	lstat(dir, &sb);
	if (!S_ISDIR(sb.st_mode))
		return -1;

	/* when the caller did not supply a time, make one now */
	if (g->root_at[0])
		snprintf(at, sizeof(at), "%s", g->root_at);
	else {
		t = time(NULL);
		localtime_r(&t, &tm);
		strftime(at, sizeof(at), "%Y-%m-%dT%H:%M", &tm);
	}
#define PUT(...) do { \
	n = snprintf(text + used, sizeof(text) - used, __VA_ARGS__); \
	if (n < 0 || (size_t)n >= sizeof(text) - used) return -1; \
	used += (size_t)n; \
} while (0)
	if (g->root == 1) {
		PUT("root=1\n");
		/* i18n: no */
		if (g->root_author[0])
			PUT("root_author=%s\n", g->root_author);
		PUT("root_at=%s\n", at);
	} else if (g->root == 2) {
		PUT("root=refused\n");
	}
	for (i = 0; i < 7; i++)
		if (g->storage[i][0])
			PUT("storage.%s=%s\n", areas[i], g->storage[i]);
	if (g->display)
		PUT("display=1\n");
	if (g->input)
		PUT("input=1\n");
	if (g->audio)
		PUT("audio=1\n");
	if (g->settings)
		PUT("settings=1\n");
	if (g->asked)
		PUT("asked=1\n");
#undef PUT
	trace("write %s %d bytes", id, (int)used);
	return bootfile_write(path, text);
}

/* ---------------------------------------------- the manifest and the fp */

static void conf_value(char *dst, size_t n, const char *v)
{
	size_t l = strlen(v);

	while (l && (v[l - 1] == ' ' || v[l - 1] == '\t' || v[l - 1] == '\r'))
		l--;
	if (l >= n)
		l = n - 1;
	memcpy(dst, v, l);
	dst[l] = 0;
}

static void conf_args(struct ua_conf *c, char *v)
{
	char *p = v;

	c->nargs = 0;
	while (*p && c->nargs < 4) {
		while (*p == ' ' || *p == '\t')
			p++;
		if (!*p)
			break;
		{
			char *b = p, *e;

			while (*p && *p != ' ' && *p != '\t')
				p++;
			e = p;
			while (e > b && (e[-1] == ' ' || e[-1] == '\t'))
				e--;
			if (e - b > 256)
				e = b + 256;
			memcpy(c->args[c->nargs], b, (size_t)(e - b));
			c->args[c->nargs][e - b] = 0;
			c->nargs++;
		}
	}
}

int appperm_conf(const char *id, struct ua_conf *c)
{
	char rel[600], path[900], buf[CONF_MAX + 1], line[600];
	struct stat sb;
	size_t n;
	FILE *f;
	int entry = 0;

	if (!valid_id(id) || !c)
		return -1;
	memset(c, 0, sizeof(*c));
	snprintf(c->id, sizeof(c->id), "%s", id);
	path_of(rel, sizeof(rel), USER_APPS_DIR);
	/* i18n: no */
	snprintf(path, sizeof(path), "%s/%s/app.conf", rel, id);
	if (lstat(path, &sb) || !S_ISREG(sb.st_mode) ||
	    sb.st_size > CONF_MAX)
		return -1;
	f = fopen(path, "re");
	if (!f)
		return -1;
	n = fread(buf, 1, CONF_MAX, f);
	fclose(f);
	buf[n] = 0;
	{
		char *p = buf;

		while (*p) {
			char *e = strchr(p, '\n'), *k, *v;
			size_t l;

			if (e)
				*e = 0;
			l = strlen(p);
			if (l >= sizeof(line))
				l = sizeof(line) - 1;
			memcpy(line, p, l);
			line[l] = 0;
			p = e ? e + 1 : p + strlen(p);
			k = trim(line);
			if (!*k || *k == '#')
				continue;
			/* i18n: no - file keys */
			if (!strncmp(k, "root_author", 11) &&
			    k[11] == '=')
				continue;
			v = strchr(k, '=');
			if (!v)
				continue;
			*v++ = 0;
			k = trim(k);
			v = trim(v);
#define IS(kname)	(!strcmp(k, kname))
			if (IS("Author"))
				conf_value(c->author, sizeof(c->author), v);
			else if (IS("Entry")) {
				conf_value(c->entry, sizeof(c->entry), v);
				entry = c->entry[0] != 0;
			} else if (IS("Version"))
				conf_value(c->ver, sizeof(c->ver), v);
			else if (IS("Args"))
				conf_args(c, v);
			else if (IS("Permissions"))
				conf_value(c->perms, sizeof(c->perms), v);
			else if (IS("Root"))
				c->root_ask = !strcmp(v, "ask");
#undef IS
		}
	}
	return entry ? 0 : -1;
}

/* the walk: one line "<sha256>  <bytes>  <relpath>\n" per plain file,
 * sorted by relpath (byte order, the C locale), hashed as one stream. */
struct fp_file {
	char *path;
	unsigned long long bytes;
	unsigned char sha[32];
};

static int fp_read_dir(const char *top, const char *rel, int depth,
		       struct fp_file **list, int *n, int *cap,
		       unsigned long long *total)
{
	char dir[1400], full[1700];
	struct dirent *de;
	DIR *d;

	if (depth > 16)
		return -1;
	if (rel[0])
		snprintf(dir, sizeof(dir), "%s/%s", top, rel);
	else
		snprintf(dir, sizeof(dir), "%s", top);
	d = opendir(dir);
	if (!d)
		return -1;
	while ((de = readdir(d))) {
		const char *name = de->d_name;
		char r[1400];
		unsigned char digest[32], buf[8192];
		struct stat sb;
		unsigned long long bytes = 0;
		ssize_t got;
		FILE *f;
		size_t i;

		if (!strcmp(name, ".") || !strcmp(name, ".."))
			continue;
		for (i = 0; name[i]; i++)
			if (((unsigned char)name[i] < 0x20) ||
			    name[i] == 0x7f || name[i] == '\\') {
				closedir(d);
				return -1;
			}
		if (rel[0])
			snprintf(r, sizeof(r), "%s/%s", rel, name);
		else
			snprintf(r, sizeof(r), "%s", name);
		snprintf(full, sizeof(full), "%s/%s", dir, name);
		if (lstat(full, &sb) || S_ISLNK(sb.st_mode)) {
			closedir(d);
			return -1;
		}
		if (S_ISDIR(sb.st_mode)) {
			if (fp_read_dir(top, r, depth + 1, list, n, cap,
					total)) {
				closedir(d);
				return -1;
			}
			continue;
		}
		if (!S_ISREG(sb.st_mode)) {
			closedir(d);
			return -1;
		}
		if (*n >= 1000 || *total + (unsigned long long)sb.st_size >
		    33554432ULL) {
			closedir(d);
			return -1;
		}
		{
			struct sec_sha256 s;
			int bad;

			f = fopen(full, "re");
			if (!f) {
				closedir(d);
				return -1;
			}
			sec_sha256_init(&s);
			while ((got = fread(buf, 1, sizeof(buf), f)) > 0) {
				sec_sha256_update(&s, buf, (size_t)got);
				bytes += (unsigned long long)got;
			}
			bad = ferror(f);
			fclose(f);
			if (bad) {
				closedir(d);
				return -1;
			}
			sec_sha256_final(&s, digest);
		}
		if (bytes != (unsigned long long)sb.st_size) {
			closedir(d);
			return -1;
		}
		if (*n == *cap) {
			int cap2 = *cap ? *cap * 2 : 32;
			struct fp_file *more = realloc(*list,
					(size_t)cap2 * sizeof(**list));

			if (!more) {
				closedir(d);
				return -1;
			}
			*list = more;
			*cap = cap2;
		}
		(*list)[*n].path = malloc(strlen(r) + 1);
		if (!(*list)[*n].path) {
			closedir(d);
			return -1;
		}
		strcpy((*list)[*n].path, r);
		(*list)[*n].bytes = bytes;
		memcpy((*list)[*n].sha, digest, 32);
		*total += bytes;
		(*n)++;
	}
	closedir(d);
	return 0;
}

static int fp_cmp(const void *a, const void *b)
{
	const struct fp_file *x = a, *y = b;

	return strcmp(x->path, y->path);
}

int appperm_fingerprint(char out[65], const char *id,
			const struct ua_conf *c)
{
	char rel[600], top[700], line[1700], argline[1100], folder[65];
	struct fp_file *list = NULL;
	struct stat sb;
	struct sec_sha256 s;
	unsigned char digest[32];
	unsigned long long total = 0;
	int n = 0, cap = 0, i, j, rc = -1, argn = 0;

	out[0] = 0;
	if (!valid_id(id) || !c)
		return -1;
	path_of(rel, sizeof(rel), USER_APPS_DIR);
	snprintf(top, sizeof(top), "%s/%s", rel, id);
	if (lstat(top, &sb) || !S_ISDIR(sb.st_mode))
		return -1;
	if (fp_read_dir(top, "", 0, &list, &n, &cap, &total))
		goto done;
	qsort(list, (size_t)n, sizeof(list[0]), fp_cmp);
	sec_sha256_init(&s);
	for (i = 0; i < n; i++) {
		char hex[65];

		for (j = 0; j < 32; j++)
			snprintf(hex + 2 * j, 3, "%02x", list[i].sha[j]);
		snprintf(line, sizeof(line), "%s  %llu  %s\n", hex,
			 list[i].bytes, list[i].path);
		sec_sha256_update(&s, line, strlen(line));
	}
	sec_sha256_final(&s, digest);
	for (j = 0; j < 32; j++)
		snprintf(folder + 2 * j, 3, "%02x", digest[j]);
	argline[0] = 0;
	for (i = 0; i < c->nargs; i++) {
		if (argn)
			strcat(argline, " ");
		strcat(argline, c->args[i]);
		argn = 1;
	}
	snprintf(line, sizeof(line), "%s\n%s\n%s\n%s\n%s\n%s\n",
		 c->id, c->author, c->entry, c->ver, argline, folder);
	sec_sha256(line, strlen(line), digest);
	for (j = 0; j < 32; j++)
		snprintf(out + 2 * j, 3, "%02x", digest[j]);
	out[64] = 0;
	trace("fp %s %s", id, out);
	rc = 0;
done:
	for (i = 0; i < n; i++)
		free(list[i].path);
	free(list);
	return rc;
}

/* -------------------------------------------------------------- the rows */

static const char *const perm_title[AP_NKINDS] = {
	N_("Your games"), N_("Saves and save states"),
	N_("Photos and screenshots"), N_("Music"), N_("Videos"), N_("Books"),
	N_("The rest of the card"), N_("Draw on the screen"),
	N_("Use the buttons"), N_("Play sound"),
	N_("Change brightness and volume"), N_("Full control of the console"),
	N_("No network: this console has none."),
	N_("Not offered: an app runs only while it is on the screen.")
};

/* a paragraph as centred wl_text rows, as secpage.c's wl_para() */
static void para(struct wlist *l, const char *s)
{
	char line[sizeof(((struct wrow *)0)->title)];

	while (*s) {
		const char *next = s;
		int maxw = 560;
		size_t len = gfx_text_line(16, maxw, s, &next);

		while (len >= sizeof(line) && maxw > 160) {
			maxw -= 40;
			len = gfx_text_line(16, maxw, s, &next);
		}
		if (len >= sizeof(line)) {
			len = sizeof(line) - 1;
			while (len > 0 &&
			       ((unsigned char)s[len] & 0xC0) == 0x80)
				len--;
			next = s + len;
		}
		if (!len)
			break;
		memcpy(line, s, len);
		line[len] = 0;
		wl_text(l, line);
		s = next > s ? next : s + len;
		while (*s == ' ')
			s++;
	}
}

int appperm_load(const char *id, struct appperm *g, struct ua_perms *asked)
{
	struct ua_conf c;
	char raw[sizeof(c.perms)], *p;
	int i;

	appperm_read(id, g);
	memset(asked, 0, sizeof(*asked));
	if (appperm_conf(id, &c))
		return -1;
	/* the commas below become NULs: keep c.perms whole for the notes */
	snprintf(raw, sizeof(raw), "%s", c.perms);
	/* i18n: no - manifest keys */
	for (p = raw; *p;) {
		char *e = strchr(p, ','), key[32];
		size_t l;

		if (e)
			*e = 0;
		l = strlen(p);
		if (l >= sizeof(key))
			l = sizeof(key) - 1;
		memcpy(key, p, l);
		key[l] = 0;
		p = e ? e + 1 : p + strlen(p);
		trim(key);
		for (i = 0; i <= AP_SETTINGS; i++) {
			static const char *const k[] = {
			/* i18n: no */
				"storage.games", "storage.saves",
			/* i18n: no */
				"storage.photos", "storage.music",
			/* i18n: no */
				"storage.video", "storage.books",
			/* i18n: no */
				"storage.other", "display", "input", "audio",
			/* i18n: no */
				"settings" };

			if (!strcmp(key, k[i])) {
				asked->asked[i] = 1;
				asked->n++;
				break;
			}
		}
	}
	if (c.root_ask) {
		asked->asked[AP_ROOT] = 1;
		asked->n++;
	}
	if (strstr(c.perms, "network")) {
		asked->asked[AP_NETWORK] = 1;
		asked->n++;
	}
	if (strstr(c.perms, "background")) {
		asked->asked[AP_BACKGROUND] = 1;
		asked->n++;
	}
	trace("load %s perms=[%s] n=%d net=%d bg=%d", id, c.perms,
	      asked->n, asked->asked[AP_NETWORK], asked->asked[AP_BACKGROUND]);
	return 0;
}

void appperm_rows(struct wlist *l, const char *id, int editable)
{
	static const char *const access[] = { N_("Read only"),
					      N_("Read and write") };
	struct appperm g;
	struct ua_perms asked;
	struct ua_conf c;
	int i, on, pos;

	appperm_load(id, &g, &asked);
	for (i = 0; i <= AP_SETTINGS; i++) {
		if (!asked.asked[i])
			continue;
		on = i < 7 ? g.storage[i][0] != 0 :
		     i == AP_DISPLAY ? g.display : i == AP_INPUT ? g.input :
		     i == AP_AUDIO ? g.audio : g.settings;
		{
			struct wrow *r = wl_toggle(l, PERM_BASE + i,
						   T(perm_title[i]), NULL, on);

			if (!editable)
				r->flags |= WF_DISABLED;
		}
		if (i < 7 && on) {
			struct wrow *r;

			pos = !strcmp(g.storage[i], "rw");
			r = wl_choice(l, PERM_BASE + 100 + i, T("Access"),
				      access, 2, pos);
			if (!editable)
				r->flags |= WF_DISABLED;
		}
	}
	if (asked.asked[AP_ROOT]) {
		char sub[88] = "";

		if (g.root == 2)
			snprintf(sub, sizeof(sub), "%s",
				 T("Full control: refused"));
		else if (g.root == 1) {
			if (!appperm_conf(id, &c) &&
			    !appperm_fingerprint(sub, id, &c) &&
			    !strcmp(sub, g.root_author))
				snprintf(sub, sizeof(sub), "%s",
					 T("Full control: granted"));
			else
				snprintf(sub, sizeof(sub), "%s",
					 T("Not in effect: the app changed"));
		}
		{
			struct wrow *r = wl_toggle(l, PERM_BASE + AP_ROOT,
						   T(perm_title[AP_ROOT]), sub,
						   g.root == 1);

			if (!editable)
				r->flags |= WF_DISABLED;
		}
		if (editable) {
			para(l, T("It can read, change or delete every file: "
				  "your games, saves, music, photos."));
			para(l, T("It can change your PIN, your settings and "
				  "the console's own software."));
			para(l, T("Only give this to an app you trust "
				  "completely. It is not checked by X7 Game."));
		}
	}
	if (asked.asked[AP_NETWORK])
		wl_text(l, T(perm_title[AP_NETWORK]));
	if (asked.asked[AP_BACKGROUND])
		wl_text(l, T(perm_title[AP_BACKGROUND]));
#ifdef X7_HEADLESS
	{
		int k;

		for (k = 0; k < l->n; k++) {
			const struct wrow *r = &l->rows[k];

			trace("row %s %d %s | %s | %s | %s | %d | %d",
			      id, r->id,
			      r->kind == W_TOGGLE ? "toggle" :
			      r->kind == W_CHOICE ? "choice" :
			      r->kind == W_TEXT ? "text" : "row",
			      r->title, r->sub, r->value, r->on, r->pos);
		}
	}
#endif
}

/* -------------------------------------------- the Apps-tab prompt itself */

#define MODAL_CANCEL	1
#define MODAL_ALLOW	2

enum { ROOT_NONE, ROOT_CONFIRM, ROOT_AGAIN };

static int modal_on;
static char modal_id[32];
static char modal_name[68];
static struct wlist modal_list;
static int modal_root;		/* ROOT_* */
static struct dlg modal_dlg;
static int modal_back_state;

static void modal_build(void)
{
	wl_begin(&modal_list, 112);
	wl_text(&modal_list, T("Choose what this app may do."));
	appperm_rows(&modal_list, modal_id, 1);
	wl_row(&modal_list, MODAL_CANCEL, T("Cancel"), NULL, NULL, 0);
	wl_row(&modal_list, MODAL_ALLOW, T("Allow"), NULL, NULL, 0);
	wl_end(&modal_list);
}

/* copy what the rows say now into a grant and write the whole file */
static void rows_apply(const struct wlist *l, const char *id)
{
	struct appperm g;
	struct ua_perms asked;
	int i, k, on[7] = { 0 };

	appperm_load(id, &g, &asked);
	/* toggles first: a storage switch turned off drops its area even
	 * though the chooser row under it is still in this old list */
	for (i = 0; i < l->n; i++) {
		const struct wrow *r = &l->rows[i];

		if (r->id < PERM_BASE || r->id >= PERM_BASE + AP_NKINDS)
			continue;
		k = r->id - PERM_BASE;
		if (k < 7) {
			on[k] = r->on;
			snprintf(g.storage[k], sizeof(g.storage[k]), "%s",
				 r->on ? "ro" : "");
		} else if (k == AP_DISPLAY)
			g.display = r->on;
		else if (k == AP_INPUT)
			g.input = r->on;
		else if (k == AP_AUDIO)
			g.audio = r->on;
		else if (k == AP_SETTINGS)
			g.settings = r->on;
		/* root only goes to 1 after the confirm and PIN */
		else if (k == AP_ROOT && !r->on)
			g.root = 0;
	}
	for (i = 0; i < l->n; i++) {
		const struct wrow *r = &l->rows[i];

		if (r->id < PERM_BASE + 100 ||
		    r->id >= PERM_BASE + 100 + 7)
			continue;
		k = r->id - PERM_BASE - 100;
		if (on[k])
			snprintf(g.storage[k], sizeof(g.storage[k]), "%s",
				 r->pos ? "rw" : "ro");
	}
	appperm_write(id, &g);
}

static void root_grant(int ok)
{
	struct appperm g;
	struct ua_perms asked;
	struct ua_conf c;
	char fp[65];

	appperm_load(modal_id, &g, &asked);
	modal_root = ROOT_NONE;
	modal_dlg.nbtn = 0;
	trace("root %s ok=%d", modal_id, ok);
	if (ok && !appperm_conf(modal_id, &c) &&
	    !appperm_fingerprint(fp, modal_id, &c)) {
		g.root = 1;
		snprintf(g.root_author, sizeof(g.root_author), "%s", fp);
		g.root_at[0] = 0;	/* appperm_write() stamps the minute */
	} else {
		g.root = 2;
		g.root_author[0] = 0;
	}
	appperm_write(modal_id, &g);
	modal_build();
}

static void pin_done(int ok, void *ctx)
{
	(void)ctx;
	state = modal_back_state;
	trans_t = 0;
	force_next_full = 1;
	root_grant(ok);
}

static void root_step2(void)
{
	if (sec_pin_set()) {
		modal_back_state = state;
		state = ST_LOCK;
		force_next_full = 1;
		pinpick_lock_start(PP_LOCK_CONFIRM, pin_done, NULL);
		return;
	}
	modal_root = ROOT_AGAIN;
	dlg_begin(&modal_dlg, T("Full control of the console"),
		  T("Only give this to an app you trust completely. It is "
		    "not checked by X7 Game."), 0);
	dlg_button(&modal_dlg, T("Cancel"));
	dlg_button(&modal_dlg, T("Grant full control…"));
	dlg_focus(&modal_dlg, 0);
}

static void root_confirm(void)
{
	/* dialogs keep these pointers until they close: they must outlive
	 * this call */
	static char head[100], msg[512];
	const char *b1 = T("It can read, change or delete every file: "
			   "your games, saves, music, photos.");
	const char *b2 = T("It can change your PIN, your settings and the "
			   "console's own software.");
	const char *b3 = T("Only give this to an app you trust completely. "
			   "It is not checked by X7 Game.");

	snprintf(head, sizeof(head), T("%s wants full control of this console."),
		 modal_name);
	snprintf(msg, sizeof(msg), "%s\n%s\n%s", b1, b2, b3);
	modal_root = ROOT_CONFIRM;
	dlg_begin(&modal_dlg, head, msg, 0);
	dlg_button(&modal_dlg, T("Cancel"));
	dlg_button(&modal_dlg, T("Grant full control…"));
	dlg_focus(&modal_dlg, 0);
}

static void modal_launch(void)
{
	char exec[96], id[32];

	snprintf(id, sizeof(id), "%s", modal_id);
	/* i18n: no */
	snprintf(exec, sizeof(exec), "--userapp %s", id);
	modal_on = 0;
	modal_root = ROOT_NONE;
	ui_seq++;
	start_app(exec, id);
}

static void modal_cancel(void)
{
	struct appperm g;
	struct ua_perms asked;

	appperm_load(modal_id, &g, &asked);
	g.asked = 1;
	appperm_write(modal_id, &g);
	modal_on = 0;
	modal_root = ROOT_NONE;
	ui_seq++;
	trace("cancel %s", modal_id);
}

static int modal_dlg_key(int k)
{
	int ev = dlg_key(&modal_dlg, k);

	trace("dlg key %d -> %d pick=%d focus=%d nbtn=%d", k, ev,
	      modal_dlg.pick, modal_dlg.focus, modal_dlg.nbtn);
	switch (ev) {
	case DLG_CANCEL:
		/* cancelling only the root sub-choice keeps the prompt up */
		root_grant(0);
		return 1;
	case DLG_PRESS:
		if (modal_dlg.pick != 1)
			root_grant(0);
		else if (modal_root == ROOT_CONFIRM)
			root_step2();	/* step 1: maybe the PIN */
		else
			root_grant(1);	/* step 2, past the PIN */
		return 1;
	}
	return 1;
}

int appperm_gate(const char *id)
{
	struct appperm g;
	struct ua_perms asked;
	int i, index = -1;
	char aid[32];

#ifdef X7_HEADLESS
	{
		const char *forced = getenv("X7FE_PERM_FORCE_ID");

		if (forced && forced[0])
			id = forced;
	}
#endif
	for (i = 0; i < apps_count(); i++)
		if (!apps_id(i, aid, sizeof(aid)) && !strcmp(aid, id)) {
			index = i;
			break;
		}
	if (index >= 0 && !apps_user(index)) {
		trace("gate %s built-in", id);
		return 1;
	}
	if (sec_child_on()) {
		trace("gate %s child", id);
		return 1;
	}
	/* a file means the prompt has been answered (Allow wrote grants,
	 * Cancel wrote asked=1); a manifest with nothing to ask needs none */
	if (!appperm_read(id, &g) &&
#ifdef X7_HEADLESS
	    !getenv("X7FE_PERM_FORCE_PROMPT") &&
#endif
	    1) {
		trace("gate %s answered", id);
		return 1;
	}
	if (appperm_load(id, &g, &asked) && !asked.n) {
		trace("gate %s nothing asked", id);
		return 1;
	}
	snprintf(modal_id, sizeof(modal_id), "%s", id);
	if (index >= 0 && apps_name(index))
		snprintf(modal_name, sizeof(modal_name), "%s",
			 apps_name(index));
	else
		snprintf(modal_name, sizeof(modal_name), "%s", id);
	modal_on = 1;
	modal_root = ROOT_NONE;
	modal_build();
	ui_seq++;
	trace("gate %s prompt", id);
	return 0;
}

int appperm_modal_open(void)
{
	return modal_on;
}

int appperm_modal_mode(void)
{
	return modal_on ? 3 : 0;
}

void appperm_modal_draw(void)
{
	static const char *const l[] = { "A", "B" };
	static const char *const n[] = { N_("SELECT"), N_("CANCEL") };

	if (!modal_on)
		return;
	gfx_fill(0, 100, 640, 350, C_BG);
	gfx_text_center(320, 74, 20, C_INK, T("Choose what this app may do."));
	wl_draw(&modal_list);
	if (modal_root != ROOT_NONE) {
		dlg_draw(&modal_dlg);
		{
			const char *const *dl, *const *dn;
			int k = dlg_hints(&modal_dlg, &dl, &dn);

			draw_hints(dl, dn, k);
		}
		return;
	}
	draw_hints(l, n, 2);
}

int appperm_modal_key(int k)
{
	int ev;

	if (!modal_on)
		return 0;
	if (modal_root != ROOT_NONE)
		return modal_dlg_key(k);
	if (k == K_B) {
		modal_cancel();
		return 1;
	}
	ev = wl_key(&modal_list, k);
	wl_tick(&modal_list, 10.0);	/* no separate tick: settle the scroll */
	if (ev == WL_CHANGED) {
		const struct wrow *r = wl_focused(&modal_list);

		rows_apply(&modal_list, modal_id);
		if (r && r->id == PERM_BASE + AP_ROOT && r->on)
			root_confirm();	/* two steps, never root on sight */
		else
			modal_build();
		ui_seq++;
		return 1;
	}
	if (ev == WL_ACTIVATE) {
		const struct wrow *r = wl_focused(&modal_list);

		if (r && r->id == MODAL_CANCEL)
			modal_cancel();
		else if (r && r->id == MODAL_ALLOW)
			modal_launch();
		return 1;
	}
	return 1;
}

/* ------------------------------------------- Settings > Apps > Permissions */

static char page_id[32];

void appperm_page_set(const char *id)
{
	snprintf(page_id, sizeof(page_id), "%s", id ? id : "");
}

static void perms_build(struct page *p)
{
	wl_begin(&p->wl, p->wl.view_top);
	wl_text(&p->wl, T("Choose what this app may do."));
	appperm_rows(&p->wl, page_id, !sec_child_on());
	wl_end(&p->wl);
}

static struct dlg confirm_dlg;
static int confirm_page;		/* 1 the root confirm over Permissions */
static const struct page_def pd_app_root_confirm;

static void perms_act(struct page *p, int ev, int id)
{
	struct appperm g;
	struct ua_perms asked;
	static char head[100], msg[512];
	int i, on = 0;

	if (ev != WL_CHANGED)
		return;
	if (id == PERM_BASE + AP_ROOT) {
		for (i = 0; i < p->wl.n; i++)
			if (p->wl.rows[i].id == id) {
				on = p->wl.rows[i].on;
				break;
			}
		if (!on) {		/* revocation: no second gate */
			appperm_load(page_id, &g, &asked);
			g.root = 0;
			g.root_author[0] = 0;
			appperm_write(page_id, &g);
			nav_refresh();
			return;
		}
	} else {
		rows_apply(&p->wl, page_id);
		nav_refresh();
		return;
	}
	snprintf(head, sizeof(head), T("%s wants full control of this console."),
		 page_id);
	snprintf(msg, sizeof(msg), "%s\n%s\n%s",
		 T("It can read, change or delete every file: "
		   "your games, saves, music, photos."),
		 T("It can change your PIN, your settings and the "
		   "console's own software."),
		 T("Only give this to an app you trust completely. "
		   "It is not checked by X7 Game."));
	dlg_begin(&confirm_dlg, head, msg, 0);
	dlg_button(&confirm_dlg, T("Cancel"));
	dlg_button(&confirm_dlg, T("Grant full control…"));
	dlg_focus(&confirm_dlg, 0);
	confirm_page = 1;
	nav_push(&pd_app_root_confirm, NULL);
}

static void confirm_draw(struct page *p)
{
	dlg_draw(&confirm_dlg);
}

static void page_pin_done(int ok, void *ctx)
{
	(void)ctx;
	nav_pop();			/* the confirm page */
	confirm_page = 0;
	root_grant(ok);
	nav_refresh();
}

static int confirm_key(struct page *p, int k)
{
	switch (dlg_key(&confirm_dlg, k)) {
	case DLG_CANCEL:
		nav_pop();
		confirm_page = 0;
		return 1;
	case DLG_PRESS:
		if (confirm_dlg.pick == 0) {
			nav_pop();
			confirm_page = 0;
			return 1;
		}
		nav_pop();
		confirm_page = 0;
		if (sec_pin_set()) {
			modal_back_state = state;
			pinpick_lock_start(PP_LOCK_CONFIRM, page_pin_done,
					   NULL);
		} else {
			root_grant(1);
			nav_refresh();
		}
		return 1;
	}
	return 1;
}

static int confirm_hints(struct page *p, const char *const **letters,
			 const char *const **labels)
{
	return dlg_hints(&confirm_dlg, letters, labels);
}

static const struct page_def pd_app_root_confirm = {
	.name = N_("Permissions"),
	.key = confirm_key,
	.draw = confirm_draw,
	.hints = confirm_hints,
	.anim = nav_dialog_anim,
	.flags = PF_DIALOG,
};

const struct page_def pd_app_perms = {
	.name = N_("Permissions"),
	.build = perms_build,
	.act = perms_act,
};
