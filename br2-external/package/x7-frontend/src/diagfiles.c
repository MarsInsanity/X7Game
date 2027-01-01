// SPDX-License-Identifier: GPL-3.0-or-later
/* diagfiles - every visited file and its visibility reason. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "diagdata.h"
#include "i18n.h"
#include "security.h"

struct start_ref {
	char *rel;
	int game;
};

struct key_ref {
	char key[G_ENTRY_MAX];
	int game;
};

struct indexes {
	struct start_ref *start;
	int nstart;
	struct key_ref *key;
	int nkey;
};

static void indexes_free(struct indexes *ix)
{
	int i;

	for (i = 0; i < ix->nstart; i++)
		free(ix->start[i].rel);
	free(ix->start);
	free(ix->key);
	memset(ix, 0, sizeof(*ix));
}

static int cmp_start(const void *a, const void *b)
{
	return strcmp(((const struct start_ref *)a)->rel,
		      ((const struct start_ref *)b)->rel);
}

static int cmp_key(const void *a, const void *b)
{
	return strcmp(((const struct key_ref *)a)->key,
		      ((const struct key_ref *)b)->key);
}

static int indexes_build(struct diag_report *r, struct indexes *ix)
{
	int i;
	size_t bl = strlen(r->base);

	memset(ix, 0, sizeof(*ix));
	if (r->ngames > 0) {
		ix->start = calloc((size_t)r->ngames, sizeof(*ix->start));
		ix->key = calloc((size_t)r->ngames, sizeof(*ix->key));
		if (!ix->start || !ix->key)
			goto fail;
	}
	for (i = 0; i < r->ngames; i++) {
		const char *file = r->games[i].file, *rel = file;
		char key[G_ENTRY_MAX];

		if (!strncmp(file, r->base, bl) && file[bl] == '/')
			rel = file + bl + 1;
		ix->start[ix->nstart].rel = strdup(rel);
		if (!ix->start[ix->nstart].rel)
			goto fail;
		ix->start[ix->nstart].game = i;
		ix->nstart++;
		if (!games_key_of(r->systems[r->current].folder, &r->games[i],
				  key, sizeof(key)) && key[0]) {
			snprintf(ix->key[ix->nkey].key, sizeof(ix->key[ix->nkey].key),
				 "%s", key);
			ix->key[ix->nkey].game = i;
			ix->nkey++;
		}
	}
	if (ix->nstart > 1)
		qsort(ix->start, (size_t)ix->nstart, sizeof(*ix->start), cmp_start);
	if (ix->nkey > 1)
		qsort(ix->key, (size_t)ix->nkey, sizeof(*ix->key), cmp_key);
	return 0;
fail:
	indexes_free(ix);
	return -1;
}

static int find_start(const struct indexes *ix, const char *rel)
{
	int lo = 0, hi = ix->nstart;

	while (lo < hi) {
		int mid = lo + (hi - lo) / 2;
		int cmp = strcmp(rel, ix->start[mid].rel);

		if (!cmp)
			return ix->start[mid].game;
		if (cmp < 0)
			hi = mid;
		else
			lo = mid + 1;
	}
	return -1;
}

static int find_key(const struct indexes *ix, const char *key)
{
	int lo = 0, hi = ix->nkey;

	while (lo < hi) {
		int mid = lo + (hi - lo) / 2;
		int cmp = strcmp(key, ix->key[mid].key);

		if (!cmp)
			return ix->key[mid].game;
		if (cmp < 0)
			hi = mid;
		else
			lo = mid + 1;
	}
	return -1;
}

static int parent_key(const struct indexes *ix, const char *rel)
{
	char *tmp = strdup(rel);
	int game = -1;

	if (!tmp)
		return -1;
	for (;;) {
		char *slash = strrchr(tmp, '/');

		if (!slash)
			break;
		*slash = 0;
		game = find_key(ix, tmp);
		if (game >= 0)
			break;
	}
	free(tmp);
	return game;
}

static int diag_game_visible(struct diag_report *r, int game)
{
	int reason = diag_game_reason(r, game);

	return reason == DF_SHOWN || reason == DF_UNSUPPORTED;
}

static int start_prefix(struct diag_report *r, const struct indexes *ix,
			const char *rel)
{
	size_t n = strlen(rel);
	int lo = 0, hi = ix->nstart;

	while (lo < hi) {
		int mid = lo + (hi - lo) / 2;

		if (strcmp(ix->start[mid].rel, rel) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	for (; lo < ix->nstart && !strncmp(ix->start[lo].rel, rel, n); lo++)
		if (ix->start[lo].rel[n] == '/' &&
		    diag_game_visible(r, ix->start[lo].game))
			return 1;
	return 0;
}

static int key_prefix(struct diag_report *r, const struct indexes *ix,
			      const char *rel)
{
	size_t n = strlen(rel);
	int lo = 0, hi = ix->nkey;

	while (lo < hi) {
		int mid = lo + (hi - lo) / 2;

		if (strcmp(ix->key[mid].key, rel) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	for (; lo < ix->nkey && !strncmp(ix->key[lo].key, rel, n); lo++)
		if (ix->key[lo].key[n] == '/' &&
		    diag_game_visible(r, ix->key[lo].game))
			return 1;
	return 0;
}

static struct diag_file *add_file(struct diag_report *r, char *rel)
{
	struct diag_file *nf, *f;

	nf = realloc(r->files, (size_t)(r->nfiles + 1) * sizeof(*nf));
	if (!nf) {
		free(rel);
		r->scan_error = ENOMEM;
		return NULL;
	}
	r->files = nf;
	f = &nf[r->nfiles];
	memset(f, 0, sizeof(*f));
	f->rel = rel;
	f->game = -1;
	f->reason = DF_NOT_STARTABLE;
	r->nfiles++;
	return f;
}

static int raw_reason(unsigned flags)
{
	if (flags & G_RAW_DOTFILE)
		return DF_DOTFILE;
	if (flags & G_RAW_GAMELIST)
		return DF_GAMELIST;
	if (flags & G_RAW_SAVE)
		return DF_SAVE_FILE;
	if (flags & G_RAW_EXTENSION)
		return DF_EXTENSION;
	if (flags & G_RAW_MEDIA)
		return DF_MEDIA_FOLDER;
	if (flags & G_RAW_DATA)
		return DF_DATA_FILE;
	if (flags & G_RAW_NAME_LONG)
		return DF_NAME_LONG;
	return 0;
}

static int entry_stop(const struct diag_report *r, const struct diag_file *f)
{
	int raw = raw_reason(f->flags);

	if (raw)
		return raw;
	if (f->link_bad)
		return DF_LINK;
	if ((f->is_dir && f->depth >= G_MAX_DEPTH) ||
	    (!f->is_dir && f->depth > G_MAX_DEPTH))
		return DF_DEPTH_LIMIT;
	if (strlen(f->rel) > G_KEY_MAX)
		return DF_PATH_LONG;
	if (!f->is_dir && strlen(r->base) + 1 + strlen(f->rel) >=
	    sizeof(r->games[0].file))
		return DF_PATH_LONG;
	return 0;
}

static int walk(struct diag_report *r, const char *folder, const char *dir,
		const char *rel, int depth, int parent_stop)
{
	struct dirent *de;
	DIR *d = opendir(dir);
	int rc;

	if (!d)
		return errno;
	while ((errno = 0, de = readdir(d))) {
		char *full = NULL, *child = NULL;
		struct diag_file *f;
		struct stat st;
		int is_dir, is_link, link_bad = 0, fi, rc2;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (asprintf(&full, "%s/%s", dir, de->d_name) < 0 ||
		    asprintf(&child, "%s%s%s", rel, *rel ? "/" : "", de->d_name) < 0) {
			free(full);
			free(child);
			r->scan_error = ENOMEM;
			closedir(d);
			return ENOMEM;
		}
		if (lstat(full, &st)) {
			int error = errno;

			f = add_file(r, child);
			if (f) {
				f->reason = DF_SCAN_ERROR;
				f->error = error;
			}
			free(full);
			continue;
		}
		is_dir = S_ISDIR(st.st_mode);
		is_link = S_ISLNK(st.st_mode);
		if (is_link) {
			struct stat target;

			/* read_dir() follows a link to learn its type, but analyze_folder()
			 * does not descend through a linked directory. */
			link_bad = stat(full, &target) != 0;
			if (!link_bad)
				is_dir = S_ISDIR(target.st_mode);
		}
		f = add_file(r, child);
		if (!f) {
			free(full);
			closedir(d);
			return ENOMEM;
		}
		f->is_dir = is_dir;
		f->is_link = is_link;
		f->link_bad = link_bad;
		f->depth = depth;
		f->flags = games_raw_flags(folder, de->d_name, is_dir);
		f->stop = parent_stop ? DF_PARENT_EXCLUDED : entry_stop(r, f);
		fi = r->nfiles - 1;
		if (is_dir && !is_link) {
			rc2 = walk(r, folder, full, r->files[fi].rel, depth + 1,
				   r->files[fi].stop != 0);
			if (rc2) {
				r->files[fi].walk_error = rc2;
				r->scan_error = rc2;
			}
		}
		free(full);
	}
	rc = errno;
	closedir(d);
	return rc;
}

static int nest_below(const struct diag_report *r, const char *rel);

static void unmatched(struct diag_report *r, struct diag_file *f,
		      const struct indexes *ix)
{
	int raw = raw_reason(f->flags);

	if (raw)
		f->reason = raw;
	else if (!f->is_dir && (f->flags & G_RAW_TRACK))
		f->reason = DF_TRACK_FILE;
	else if (!f->is_dir && (f->flags & G_RAW_SIDECAR))
		f->reason = DF_SIDECAR_FILE;
	else if (f->is_link)
		f->reason = DF_LINK;
	else if (f->is_dir) {
		if (start_prefix(r, ix, f->rel) || key_prefix(r, ix, f->rel))
			f->reason = DF_CATEGORY;
		else if (nest_below(r, f->rel))
			f->reason = DF_NEST_LIMIT;
		else
			f->reason = DF_EMPTY_FOLDER;
	} else
		f->reason = DF_NOT_STARTABLE;
}

static int cmp_file(const void *a, const void *b)
{
	const struct diag_file *x = a, *y = b;
	int cmp = strcasecmp(x->rel, y->rel);

	return cmp ? cmp : strcmp(x->rel, y->rel);
}

static void nest_skip(const char *rel, const char *name, void *ctx)
{
	struct diag_report *r = ctx;
	char *path = NULL, **nf;

	if ((rel && *rel ? asprintf(&path, "%s/%s", rel, name) :
	     asprintf(&path, "%s", name)) < 0) {
		r->scan_error = ENOMEM;
		return;
	}
	nf = realloc(r->skip_files, (size_t)(r->nskip_files + 1) * sizeof(*nf));
	if (!nf) {
		free(path);
		r->scan_error = ENOMEM;
		return;
	}
	r->skip_files = nf;
	r->skip_files[r->nskip_files++] = path;
}

static int cmp_path(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

/* slash: find rel+'/' without making that string. */
static int skip_lower(const struct diag_report *r, const char *rel, int slash)
{
	size_t n = strlen(rel);
	int lo = 0, hi = r->nskip_files;

	while (lo < hi) {
		int mid = lo + (hi - lo) / 2, cmp;

		cmp = slash ? strncmp(r->skip_files[mid], rel, n) :
			      strcmp(r->skip_files[mid], rel);
		if (slash && !cmp)
			cmp = (unsigned char)r->skip_files[mid][n] - '/';
		if (cmp < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

static int nest_skipped(const struct diag_report *r, const char *rel)
{
	int at = skip_lower(r, rel, 0);

	return at < r->nskip_files && !strcmp(rel, r->skip_files[at]);
}

static int nest_below(const struct diag_report *r, const char *rel)
{
	size_t n = strlen(rel);
	int at = skip_lower(r, rel, 1);
	const char *path;

	if (at >= r->nskip_files)
		return 0;
	path = r->skip_files[at];
	return !strncmp(path, rel, n) && path[n] == '/';
}

void diag_files_clear(struct diag_report *r)
{
	int i;

	for (i = 0; i < r->nfiles; i++)
		free(r->files[i].rel);
	for (i = 0; i < r->nskip_files; i++)
		free(r->skip_files[i]);
	free(r->files);
	free(r->skip_files);
	free(r->games);
	free(r->base);
	r->files = NULL;
	r->skip_files = NULL;
	r->games = NULL;
	r->base = NULL;
	r->nfiles = r->ngames = r->nskip_files = 0;
	r->current = -1;
	r->scan_error = r->scan_skips = r->games_error = 0;
}

int diag_files_load(struct diag_report *r, int system)
{
	struct diag_system *s;
	struct indexes ix;
	struct gscan_diag diag = { .nest_skip = nest_skip, .ctx = r };
	char root[600];
	int i, rc;

	diag_files_clear(r);
	if (system < 0 || system >= r->nsystems)
		return -1;
	r->current = system;
	s = &r->systems[system];
	path_of(root, sizeof(root), ROMS);
	if (asprintf(&r->base, "%s/%s", root, s->folder) < 0) {
		r->scan_error = ENOMEM;
		return -1;
	}
	r->ngames = games_scan_unfiltered(s->folder, &r->games, &diag);
	r->scan_skips = diag.count;
	if (r->ngames < 0) {
		r->ngames = 0;
		r->scan_error = r->games_error = ENOMEM;
	}
	if (indexes_build(r, &ix)) {
		r->scan_error = r->games_error = ENOMEM;
		memset(&ix, 0, sizeof(ix));
	}
	rc = walk(r, s->folder, r->base, "", 0, 0);
	if (rc)
		r->scan_error = rc;
	if (r->nskip_files > 1)
		qsort(r->skip_files, (size_t)r->nskip_files,
		      sizeof(*r->skip_files), cmp_path);
	for (i = 0; i < r->nfiles; i++) {
		struct diag_file *f = &r->files[i];
		int game;

		if (f->walk_error || f->error) {
			f->reason = DF_SCAN_ERROR;
			if (f->walk_error)
				f->error = f->walk_error;
			continue;
		}
		game = find_start(&ix, f->rel);
		if (game >= 0) {
			f->game = game;
			f->reason = diag_game_reason(r, game);
			continue;
		}
		if (f->stop && f->stop != DF_PATH_LONG) {
			f->reason = f->stop;
			continue;
		}
		if (r->games_error) {
			f->reason = DF_SCAN_ERROR;
			f->error = r->games_error;
			continue;
		}
		if (f->stop) {
			f->reason = f->stop;
			continue;
		}
		game = find_key(&ix, f->rel);
		if (game >= 0) {
			f->game = game;
			f->reason = diag_game_reason(r, game);
			if (f->is_dir && f->reason == DF_SHOWN)
				f->reason = DF_GAME_FOLDER;
			continue;
		}
		if (nest_skipped(r, f->rel)) {
			f->reason = DF_NEST_LIMIT;
			continue;
		}
		if (f->is_link && f->is_dir) {
			f->reason = DF_LINK;
			continue;
		}
		game = parent_key(&ix, f->rel);
		if (game >= 0) {
			f->game = game;
			f->reason = DF_GROUPED;
			continue;
		}
		unmatched(r, f, &ix);
	}
	indexes_free(&ix);
	if (r->nfiles > 1)
		qsort(r->files, (size_t)r->nfiles, sizeof(*r->files), cmp_file);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: devfiles %s games %d entries %d error %d\n",
		s->folder, r->ngames, r->nfiles, r->scan_error);
	fprintf(stderr, "x7fe: devskips %s %d %d\n", s->folder,
		r->scan_skips, r->nskip_files);
	for (i = 0; i < r->nfiles; i++) {
		char reason[512];

		fprintf(stderr, "x7fe: devfile %s|%d|%s|%s\n", r->files[i].rel,
			r->files[i].reason, diag_file_value(r, i),
			diag_file_reason(r, i, reason, sizeof(reason)));
	}
#endif
	return r->scan_error ? -1 : 0;
}

const char *diag_file_value(const struct diag_report *r, int i)
{
	switch (r->files[i].reason) {
	case DF_SHOWN:
	case DF_UNSUPPORTED:
	case DF_GAME_FOLDER:
		return T("Shown");
	case DF_GROUPED:
	case DF_TRACK_FILE:
	case DF_SIDECAR_FILE:
		return T("Grouped");
	case DF_CATEGORY:
		return T("Folder");
	default:
		return T("Hidden");
	}
}

const char *diag_file_reason(const struct diag_report *r, int i,
			     char *buf, size_t n)
{
	const struct diag_file *f = &r->files[i];
	const struct diag_system *s = &r->systems[r->current];

	if (!n)
		return buf;
	switch (f->reason) {
	case DF_SHOWN: {
		char key[G_ENTRY_MAX];
		size_t kl;

		if (!games_key_of(s->folder, &r->games[f->game], key, sizeof(key))) {
			kl = strlen(key);
			if (kl && kl < strlen(f->rel) && !strncmp(f->rel, key, kl) &&
			    f->rel[kl] == '/') {
				snprintf(buf, n, T("Start file for game folder %s: %s"),
					 key, r->games[f->game].name);
				break;
			}
		}
		snprintf(buf, n, T("Shown as a startable game: %s"),
			 r->games[f->game].name);
		break;
	}
	case DF_UNSUPPORTED:
		snprintf(buf, n, "%s", T("Shown, but no installed emulator can start this file"));
		break;
	case DF_GAME_FOLDER:
		snprintf(buf, n, T("Shown as a game folder: %s"),
			 r->games[f->game].name);
		break;
	case DF_GROUPED: {
		char key[G_ENTRY_MAX];

		if (!games_key_of(s->folder, &r->games[f->game], key, sizeof(key)))
			snprintf(buf, n, T("Not a separate game: grouped with %s"), key);
		else
			snprintf(buf, n, "%s", T("Not a separate game: grouped with another file"));
		break;
	}
	case DF_CATEGORY:
		snprintf(buf, n, "%s", T("Category folder: opens to the games inside"));
		break;
	case DF_UNKNOWN_FOLDER:
		snprintf(buf, n, "%s", T("Hidden: parent folder is not in systems.txt"));
		break;
	case DF_NO_EMULATOR:
		snprintf(buf, n, T("Hidden: no emulator is installed for this system (%s)"),
			 s->emus);
		break;
	case DF_LIST_FULL:
		snprintf(buf, n, "%s", T("Hidden: the frontend system list is full"));
		break;
	case DF_NOTGAME:
		snprintf(buf, n, "%s", T("Hidden by Customization: marked as not a game"));
		break;
	case DF_META_HIDDEN:
		snprintf(buf, n, "%s", T("Hidden by Customization: gamelist has hidden=true"));
		break;
	case DF_UNSCRAPED:
		snprintf(buf, n, "%s", T("Hidden by Customization: no gamelist entry"));
		break;
	case DF_CUSTOM_HIDDEN:
		snprintf(buf, n, "%s", T("Hidden by Customization"));
		break;
	case DF_CHILD_SYSTEM:
		snprintf(buf, n, "%s", T("Hidden by child mode: system is blocked"));
		break;
	case DF_CHILD_GAME:
		snprintf(buf, n, "%s", T("Hidden by child mode: game is blocked"));
		break;
	case DF_DOTFILE:
		snprintf(buf, n, "%s", T("Hidden: dotfile"));
		break;
	case DF_GAMELIST:
		snprintf(buf, n, "%s", T("Hidden: gamelist metadata"));
		break;
	case DF_SAVE_FILE:
		snprintf(buf, n, "%s", T("Hidden: save or memory-card file"));
		break;
	case DF_EXTENSION:
		snprintf(buf, n, "%s", T("Hidden: non-game filename extension"));
		break;
	case DF_DATA_FILE:
		snprintf(buf, n, "%s", T("Hidden: game data, not a startable file for this system"));
		break;
	case DF_MEDIA_FOLDER:
		snprintf(buf, n, "%s", T("Hidden: label and artwork folder"));
		break;
	case DF_NAME_LONG:
		snprintf(buf, n, "%s", T("Hidden: filename is too long for the game scanner"));
		break;
	case DF_PATH_LONG:
		snprintf(buf, n, "%s", T("Hidden: path is too long for a game key"));
		break;
	case DF_DEPTH_LIMIT:
		snprintf(buf, n, "%s", T("Hidden: below the scanner maximum folder depth"));
		break;
	case DF_NEST_LIMIT:
		snprintf(buf, n, T("Hidden: the nested-game limit of %d was reached"),
			 G_NEST_MAX);
		break;
	case DF_TRACK_FILE:
		snprintf(buf, n, "%s", T("Not a separate game: disc track or grouped data"));
		break;
	case DF_SIDECAR_FILE:
		snprintf(buf, n, "%s", T("Not a separate game: sidecar or patch data"));
		break;
	case DF_LINK:
		snprintf(buf, n, "%s", T("Hidden: this symbolic link is not a startable game"));
		break;
	case DF_EMPTY_FOLDER:
		snprintf(buf, n, "%s", T("Hidden: no startable game inside this folder"));
		break;
	case DF_NOT_STARTABLE:
		snprintf(buf, n, "%s", T("Hidden: not a startable game under this system's scan rules"));
		break;
	case DF_PARENT_EXCLUDED:
		snprintf(buf, n, "%s", T("Hidden: an enclosing folder is excluded by the scanner"));
		break;
	default:
		snprintf(buf, n, T("Hidden: the entry could not be scanned (%s)"),
			 strerror(f->error ? f->error : r->scan_error));
		break;
	}
	return buf;
}
