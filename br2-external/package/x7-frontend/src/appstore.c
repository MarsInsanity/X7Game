// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * appstore - appstore.h. The size walk and the removal share one rule:
 * lstat, never follow a link, never cross a device. All paths are already
 * through path_of(), so a headless build reads a fake X7FE_ROOT tree.
 */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "appstore.h"
#include "games.h"		/* path_of() */
#include "frameclock.h"		/* now_ms() */

#define USER_APPS_DIR	"/share/apps"
#define USER_DATA_DIR	"/share/appdata"
#define PATH_MAX_LOCAL	600

/* x7-launch's --userapp id rule, re-checked here: a size or a removal
 * must never put a forged id ("../evil") into a path. */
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

/* what a file takes on the card: whole blocks, or st_size when the file
 * system says less (a sparse file, or a test tree); storscan.c:382. */
static unsigned long long alloc_of(const struct stat *st)
{
	unsigned long long a = (unsigned long long)st->st_blocks * 512u;
	unsigned long long z = st->st_size > 0 ? (unsigned long long)st->st_size : 0;

	return a > z ? a : z;
}

/* join two path pieces without ever cutting one into another: -1 and dst
 * empty when the whole path does not fit. */
static int join_path(char *dst, size_t n, const char *a, const char *b)
{
	size_t la = strlen(a), lb = b ? strlen(b) : 0;

	if (!n || la + lb + 2 > n)
		return -1;
	memcpy(dst, a, la);
	dst[la] = '/';
	if (lb)
		memcpy(dst + la + 1, b, lb);
	dst[la + 1 + lb] = 0;
	return 0;
}

void appstore_dir(char *dst, size_t n, const char *id, int data)
{
	char rel[PATH_MAX_LOCAL];

	if (!dst || !n)
		return;
	dst[0] = 0;
	if (!id || !valid_id(id))
		return;
	/* i18n: no - a path */
	snprintf(rel, sizeof(rel), "%s/%s",
		 data ? USER_DATA_DIR : USER_APPS_DIR, id);
	path_of(dst, n, rel);
}

/* ------------------------------------------------------------ the sizes */

static void walk_push(struct appsize *s, const char *rel, int depth)
{
	struct asz_frame *f;

	if (depth > ASZ_MAX_DEPTH || s->n > ASZ_MAX_ENTRIES) {
		s->capped = 1;
		return;
	}
	if (s->sp >= (int)(sizeof(s->stack) / sizeof(s->stack[0]))) {
		s->capped = 1;
		return;
	}
	f = &s->stack[s->sp++];
	if (snprintf(f->rel, sizeof(f->rel), "%s", rel) >=
	    (int)sizeof(f->rel)) {
		s->capped = 1;
		--s->sp;
		return;
	}
	f->depth = (unsigned char)depth;
}

/* one directory: add the regular files, queue the child folders. A link,
 * a mount or a special file is skipped, never opened. */
static void walk_one(struct appsize *s, const char *id, const char *rel,
		     int depth)
{
	char root[PATH_MAX_LOCAL], abs[PATH_MAX_LOCAL], cabs[PATH_MAX_LOCAL];
	char crel[sizeof(s->stack[0].rel)];
	struct dirent *de;
	struct stat st;
	DIR *d;

	appstore_dir(root, sizeof(root), id, s->stage);
	if (!root[0])
		return;
	/* a path that does not fit is never cut into another one that would
	 * count a different folder */
	if (rel[0]) {
		if (join_path(abs, sizeof(abs), root, rel)) {
			s->capped = 1;
			return;
		}
	} else {
		snprintf(abs, sizeof(abs), "%s", root);
	}
	d = opendir(abs);
	if (!d)
		return;
	while ((de = readdir(d))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (rel[0]) {
			if (join_path(crel, sizeof(crel), rel, de->d_name)) {
				s->capped = 1;
				continue;
			}
		} else {
			if (snprintf(crel, sizeof(crel), "%s",
				     de->d_name) >= (int)sizeof(crel)) {
				s->capped = 1;
				continue;
			}
		}
		if (join_path(cabs, sizeof(cabs), abs, de->d_name)) {
			s->capped = 1;
			continue;
		}
		if (lstat(cabs, &st) || st.st_dev != s->dev)
			continue;
		if (++s->n > ASZ_MAX_ENTRIES) {
			s->capped = 1;
			break;
		}
		if (S_ISDIR(st.st_mode)) {
			walk_push(s, crel, depth + 1);
		} else if (S_ISREG(st.st_mode)) {
			if (s->stage == 0)
				s->app += alloc_of(&st);
			else
				s->data += alloc_of(&st);
		}
		/* links, sockets, devices and FIFOs count for nothing */
	}
	closedir(d);
}

int appsize_step(const char *id, struct appsize *s, int budget_ms)
{
	long long end;

	if (!s)
		return 1;
	if (s->done)
		return 1;
	if (!id || !valid_id(id)) {
		s->done = 1;
		return 1;
	}
	if (budget_ms < 0)
		budget_ms = 0;
	end = now_ms() + (long long)budget_ms;

	do {
		struct asz_frame *f;

		if (s->sp == 0) {
			char root[PATH_MAX_LOCAL];
			struct stat st;

			if (s->stage >= 2) {
				s->done = 1;
				return 1;
			}
			appstore_dir(root, sizeof(root), id, s->stage);
			/* the root itself must be a plain folder here */
			if (!root[0] || lstat(root, &st) ||
			    !S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) {
				s->stage++;
				continue;
			}
			s->dev = st.st_dev;
			walk_push(s, "", 0);
		}
		f = &s->stack[--s->sp];
		walk_one(s, id, f->rel, f->depth);
		if (s->sp == 0)
			s->stage++;
	} while (s->stage < 2 && now_ms() < end);

	if (s->stage >= 2)
		s->done = 1;
	return s->done;
}

/* ------------------------------------------------------------ the removal */

/* The removal's caps are not the size walk's: those are for a Settings list
 * that must not stall a frame, and a cap of theirs here left an app of more
 * than 5000 files (or 16 folders deep) half removed - broken, still listed,
 * "Could not uninstall". These are high enough for any real app, and a tree
 * past one is a failure said as one (-1: the caller keeps the tile and says
 * "Could not uninstall"), never a half removal called a success. The depth
 * cap also bounds what the recursion holds: each level keeps a DIR open
 * (~32 KB and a descriptor), so a pathologically deep folder would otherwise
 * take megabytes and hundreds of descriptors; the path buffer bounds it too,
 * but only to a few hundred levels. The entry cap bounds a running app that
 * keeps creating files while Clear data walks it. RM_MAX_ENTRIES is for a
 * test to build small (200 000 files is not a unit test). */
#define RM_MAX_DEPTH	64
#ifndef RM_MAX_ENTRIES
#define RM_MAX_ENTRIES	200000
#endif

struct rm_state {
	unsigned long long freed;
	unsigned long n;
	dev_t dev;
	int rc;
};

static void rm_walk(struct rm_state *r, const char *abs, int depth)
{
	char child[PATH_MAX_LOCAL];
	struct dirent *de;
	struct stat st;
	DIR *d;

	if (depth > RM_MAX_DEPTH) {
		r->rc = -1;
		return;
	}
	d = opendir(abs);
	if (!d) {
		r->rc = -1;
		return;
	}
	while ((de = readdir(d))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (++r->n > RM_MAX_ENTRIES) {
			r->rc = -1;
			break;
		}
		/* i18n: no - paths */
		if (snprintf(child, sizeof(child), "%s/%s", abs,
			     de->d_name) >= (int)sizeof(child)) {
			r->rc = -1;
			continue;
		}
		if (lstat(child, &st) || st.st_dev != r->dev)
			continue;
		if (S_ISLNK(st.st_mode) || S_ISFIFO(st.st_mode) ||
		    S_ISSOCK(st.st_mode) || S_ISCHR(st.st_mode) ||
		    S_ISBLK(st.st_mode))
			continue;
		if (S_ISDIR(st.st_mode)) {
			rm_walk(r, child, depth + 1);
			/* empty now, or it still holds a link: leave it */
			rmdir(child);
		} else if (S_ISREG(st.st_mode)) {
			if (unlink(child)) {
				r->rc = -1;
				continue;
			}
			r->freed += alloc_of(&st);
		}
	}
	closedir(d);
}

int rm_tree(const char *path, unsigned long long *freed)
{
	struct rm_state r;
	struct stat st, parent;
	char slash[PATH_MAX_LOCAL], parent_path[PATH_MAX_LOCAL];
	char *s;

	if (freed)
		*freed = 0;
	if (!path || !*path)
		return -1;
	memset(&r, 0, sizeof(r));
	snprintf(slash, sizeof(slash), "%s", path);
	s = strrchr(slash, '/');
	if (!s || s == slash)
		return -1;
	*s = 0;
	snprintf(parent_path, sizeof(parent_path), "%s", slash);
	/* a link at the root, a file or a mount are all refused before
	 * anything below them is touched */
	if (lstat(path, &st) || S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode) ||
	    lstat(parent_path, &parent) || parent.st_dev != st.st_dev)
		return -1;
	r.dev = st.st_dev;
	rm_walk(&r, path, 0);
	/* ignore this: a link left inside keeps the folder (what Clear data
	 * wants), and the caller makes it again either way */
	rmdir(path);
	if (freed)
		*freed = r.freed;
	return r.rc;
}
