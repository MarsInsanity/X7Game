// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * bioscheck - see bioscheck.h. The data file stays the only source of
 * truth; this file only reads it, finds the named files on the card and
 * hashes them a slice at a time.
 */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "bioscheck.h"
#include "games.h"
#include "frameclock.h"

#define BIOS_MAX_SIZE	(16ULL << 20)	/* no hash of a huge file */

static void copy(char *dst, size_t n, const char *s)
{
	size_t l = strlen(s);

	if (l >= n)
		l = n - 1;
	memcpy(dst, s, l);
	dst[l] = 0;
}

static int valid_md5(const char *s)
{
	int i;

	if (strlen(s) != 32)
		return 0;
	for (i = 0; i < 32; i++)
		if (!isxdigit((unsigned char)s[i]))
			return 0;
	return 1;
}

void bios_init(struct bios *b)
{
	memset(b, 0, sizeof(*b));
	b->job = -1;
	b->fd = -1;
}

void bios_root(char *dst, size_t n)
{
	path_of(dst, n, "/share");
}

/* find a system by one of its comma-separated ids */
static int find_sys(struct bios *b, const char *id)
{
	int i;

	for (i = 0; i < b->nsys; i++) {
		const char *p = b->sys[i].id;

		for (;;) {
			const char *c = strchr(p, ',');
			size_t l = c ? (size_t)(c - p) : strlen(p);

			if (l == strlen(id) && !strncmp(p, id, l))
				return i;
			if (!c)
				break;
			p = c + 1;
		}
	}
	return -1;
}

int bios_load(struct bios *b, const char *path)
{
	char abs[512], line[1024], ids[BIOS_GROUP_MAX], name[BIOS_NAME_MAX];
	char rel[BIOS_PATH_MAX], role[16], group[BIOS_GROUP_MAX];
	char md5[33], label[BIOS_LABEL_MAX], source[BIOS_SOURCE_MAX];
	char note[BIOS_NOTE_MAX];
	FILE *f;
	int n = 0;

	bios_init(b);
	if (path)
		copy(abs, sizeof(abs), path);
	else
		path_of(abs, sizeof(abs), "/usr/share/x7game/frontend/bios.tsv");
	f = fopen(abs, "r");
	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		char *col[9], *p = line, *next;
		int i, si;

		n++;
		if (line[0] == '#' || line[0] == '\n' || line[0] == '\r')
			continue;
		line[strcspn(line, "\r\n")] = 0;
		for (i = 0; i < 9; i++) {
			col[i] = p;
			next = p ? strchr(p, '\t') : NULL;
			if (next) {
				*next = 0;
				p = next + 1;
			} else {
				p = NULL;
			}
		}
		/* the ninth column may be '-' (no note), but must be there */
		if (!col[0] || !col[1] || !col[2] || !col[3] || !col[7] ||
		    !col[8])
			continue;
		copy(ids, sizeof(ids), col[0]);
		copy(name, sizeof(name), col[1]);
		copy(rel, sizeof(rel), col[2]);
		copy(role, sizeof(role), col[3]);
		copy(group, sizeof(group), col[4]);
		copy(md5, sizeof(md5), col[5]);
		copy(label, sizeof(label), col[6]);
		copy(source, sizeof(source), col[7]);
		copy(note, sizeof(note), col[8]);
		if (!strcmp(group, "-"))
			group[0] = 0;
		if (!strcmp(note, "-"))
			note[0] = 0;
		if (!valid_md5(md5))
			md5[0] = 0;
		si = find_sys(b, ids);
		if (si < 0) {
			if (b->nsys >= BIOS_MAX_SYS) {
				fprintf(stderr, "x7fe: bios: %s: left out, more "
					"than %d systems\n", rel, BIOS_MAX_SYS);
				continue;
			}
			si = b->nsys++;
			copy(b->sys[si].id, sizeof(b->sys[si].id), ids);
			copy(b->sys[si].name, sizeof(b->sys[si].name), name);
		}
		/* one file row per path; another row of the same path in the
		 * same system is another known-good dump of that file */
		{
			int fi = -1, j;

			for (j = b->sys[si].first; j < b->nfiles; j++)
				if (!strcmp(b->files[j].path, rel)) {
					fi = j;
					break;
				}
			if (fi < 0) {
				if (b->nfiles >= BIOS_MAX_FILES) {
					fprintf(stderr, "x7fe: bios: %s: left out, "
						"more than %d files\n", rel,
						BIOS_MAX_FILES);
					continue;
				}
				fi = b->nfiles++;
				memset(&b->files[fi], 0, sizeof(b->files[fi]));
				copy(b->files[fi].path, sizeof(b->files[fi].path),
				     rel);
				copy(b->files[fi].sys, sizeof(b->files[fi].sys),
				     ids);
				copy(b->files[fi].group,
				     sizeof(b->files[fi].group), group);
				copy(b->files[fi].role,
				     sizeof(b->files[fi].role), role);
				b->files[fi].roletype =
					!strcmp(role, "required") ?
					BIOS_ROLE_REQUIRED :
					!strcmp(role, "option-only") ?
					BIOS_ROLE_OPTION_ONLY :
					!strcmp(role, "provided") ?
					BIOS_ROLE_PROVIDED :
					BIOS_ROLE_OPTIONAL;
				copy(b->files[fi].note,
				     sizeof(b->files[fi].note), note);
				b->files[fi].sysidx = si;
				if (!b->sys[si].nfiles)
					b->sys[si].first = fi;
				b->sys[si].nfiles++;
			}
			if (md5[0]) {
				int di;

				if (b->ndumps >= BIOS_MAX_DUMPS ||
				    b->files[fi].ndumps >=
				    BIOS_MAX_DUMPS_FILE)
					continue;
				di = b->ndumps++;
				copy(b->dumps[di].md5, sizeof(b->dumps[di].md5),
				     md5);
				copy(b->dumps[di].label,
				     sizeof(b->dumps[di].label), label);
				copy(b->dumps[di].source,
				     sizeof(b->dumps[di].source), source);
				b->files[fi].dumps[b->files[fi].ndumps++] = di;
			}
		}
	}
	fclose(f);
	b->loaded = 1;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: bios data systems=%d files=%d dumps=%d "
		"line=%d\n", b->nsys, b->nfiles, b->ndumps, n);
#endif
	(void)n;
	return 0;
}

/* ------------------------------------------------- safe, case-folded path */

/* Walk a plain relative path under root. Every folder is a real directory
 * on the root's device, opened without following a link; the last name is
 * matched case-insensitively (exFAT/FAT) and checked without following a
 * link. dfd_out is the parent directory's fd; actual is the name as found. */
static int resolve(const char *root, const char *rel, int want_dir,
		   char *actual, struct stat *st, int *dfd_out)
{
	char buf[BIOS_PATH_MAX], *part, *slash;
	struct stat rst;
	dev_t dev;
	int dfd = -1, nparts = 0, rc = -1;

	if (!root || !root[0] || !rel || !rel[0] || rel[0] == '/' ||
	    strchr(rel, '\\') || strlen(rel) >= sizeof(buf))
		return -1;
	copy(buf, sizeof(buf), rel);
	dfd = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dfd < 0 || fstat(dfd, &rst))
		goto out;
	dev = rst.st_dev;
	part = buf;
	for (;;) {
		char name[NAME_MAX + 1], *next;
		int found = 0, fd2;

		slash = strchr(part, '/');
		if (slash) {
			*slash = 0;
			next = slash + 1;
		} else {
			next = NULL;
		}
		if (!part[0] || !strcmp(part, ".") || !strcmp(part, "..") ||
		    ++nparts > 8 || strlen(part) > NAME_MAX)
			goto out;
		/* strict name first (the common case); then a case-folded
		 * directory scan, never a link to somewhere else */
		if (!fstatat(dfd, part, st, AT_SYMLINK_NOFOLLOW)) {
			found = 1;
			copy(name, sizeof(name), part);
		} else {
			DIR *d = fdopendir(dup(dfd));
			struct dirent *de;

			if (d) {
				while ((de = readdir(d))) {
					if (strcasecmp(de->d_name, part))
						continue;
					if (!fstatat(dfd, de->d_name, st,
						     AT_SYMLINK_NOFOLLOW)) {
						copy(name, sizeof(name),
						     de->d_name);
						found = 1;
					}
					break;
				}
				closedir(d);
			}
		}
		if (!found || st->st_dev != dev)
			goto out;
		if (!next &&
		    ((want_dir && S_ISDIR(st->st_mode)) ||
		     (!want_dir && S_ISREG(st->st_mode)))) {
			/* the last component is what was asked for; a link
			 * of either kind fails (AT_SYMLINK_NOFOLLOW above) */
			if (actual)
				copy(actual, BIOS_PATH_MAX, name);
			if (dfd_out) {
				*dfd_out = dfd;
				dfd = -1;
			}
			rc = 0;
			goto out;
		}
		if (!S_ISDIR(st->st_mode) || st->st_dev != dev)
			goto out;
		fd2 = openat(dfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW |
			     O_CLOEXEC);
		if (fd2 < 0 || fstat(fd2, &rst) || rst.st_dev != dev) {
			if (fd2 >= 0)
				close(fd2);
			goto out;
		}
		close(dfd);
		dfd = fd2;
		if (!next)
			goto out;
		part = next;
	}
out:
	if (dfd >= 0)
		close(dfd);
	return rc;
}

int bios_find(const char *root, const char *rel, char *actual,
	      struct stat *st)
{
	struct stat local;
	int dfd = -1, rc;

	rc = resolve(root, rel, 0, actual, st ? st : &local, &dfd);
	if (dfd >= 0)
		close(dfd);
	return rc;
}

/* open the named file itself, without following a link (the parent was
 * already checked by resolve) */
static int open_bios_file(struct bios *b, const char *rel)
{
	char actual[BIOS_PATH_MAX];
	struct stat st;
	int dfd = -1, fd = -1;

	if (resolve(b->root, rel, 0, actual, &st, &dfd))
		return -1;
	fd = openat(dfd, actual, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	close(dfd);
	if (fd >= 0) {
		struct stat fst;

		if (fstat(fd, &fst) || !S_ISREG(fst.st_mode) ||
		    fst.st_dev != st.st_dev ||
		    fst.st_size != st.st_size) {
			close(fd);
			fd = -1;
		}
	}
	return fd;
}

/* ------------------------------------------------------------ cache */

const struct bios_cache *bios_cache_get(const struct bios *b,
					 const char *path, int64_t size,
					 int64_t mtime)
{
	int i;

	for (i = 0; i < b->ncache; i++)
		if (b->cache[i].size == size && b->cache[i].mtime == mtime &&
		    !strcasecmp(b->cache[i].path, path))
			return &b->cache[i];
	return NULL;
}

void bios_cache_put(struct bios *b, const char *path, int64_t size,
		    int64_t mtime, const char *md5)
{
	int i, use = -1;

	for (i = 0; i < b->ncache; i++)
		if (!strcasecmp(b->cache[i].path, path)) {
			use = i;
			break;
		}
	if (use < 0) {
		if (b->ncache >= BIOS_CACHE_MAX) {
			/* forget the oldest entry: a full card cannot grow
			 * the cache without bound */
			use = 0;
			memmove(&b->cache[0], &b->cache[1],
				sizeof(b->cache) - sizeof(b->cache[0]));
			b->ncache--;
		} else {
			use = b->ncache++;
		}
	}
	memset(&b->cache[use], 0, sizeof(b->cache[use]));
	copy(b->cache[use].path, sizeof(b->cache[use].path), path);
	copy(b->cache[use].md5, sizeof(b->cache[use].md5), md5);
	b->cache[use].size = size;
	b->cache[use].mtime = mtime;
}

/* --------------------------------------------------------- checking */

static int dump_matches(const struct bios *b, const struct bios_file *f,
			const char *md5, char *label, size_t n)
{
	int i;

	for (i = 0; i < f->ndumps; i++)
		if (!strcasecmp(b->dumps[f->dumps[i]].md5, md5)) {
			copy(label, n, b->dumps[f->dumps[i]].label);
			return 1;
		}
	return 0;
}

int bios_scan(struct bios *b)
{
	int i;

	if (!b->loaded)
		return -1;
	bios_root(b->root, sizeof(b->root));
	if (b->job >= 0 && b->fd >= 0) {
		close(b->fd);
		b->fd = -1;
	}
	b->job = -1;
	for (i = 0; i < b->nfiles; i++) {
		struct bios_file *f = &b->files[i];
		struct stat st;
		const struct bios_cache *c;
		char label[BIOS_LABEL_MAX];

		f->state = BIOS_MISSING;
		f->found[0] = 0;
		f->matched[0] = 0;
		if (bios_find(b->root, f->path, f->found, &st)) {
#ifdef X7_HEADLESS
			fprintf(stderr, "x7fe: bios %s missing\n", f->path);
#endif
			continue;
		}
		f->size = (int64_t)st.st_size;
		f->mtime = (int64_t)st.st_mtime;
		if (!f->ndumps || f->size <= 0 ||
		    (uint64_t)f->size > BIOS_MAX_SIZE) {
			f->state = BIOS_FOUND_UNCHECKED;
		} else if ((c = bios_cache_get(b, f->found, f->size,
					       f->mtime))) {
			if (dump_matches(b, f, c->md5, label, sizeof(label))) {
				f->state = BIOS_OK;
				copy(f->matched, sizeof(f->matched), label);
			} else {
				f->state = BIOS_WRONG;
			}
		} else {
			f->state = BIOS_CHECKING;
		}
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: bios %s state=%d size=%lld\n",
			f->path, f->state, (long long)f->size);
#endif
	}
	b->dirty = 1;
	return 0;
}

static void finish_job(struct bios *b)
{
	struct bios_file *f = &b->files[b->job];
	unsigned char sum[16];
	char hex[33], label[BIOS_LABEL_MAX];

	md5_final(&b->ctx, sum);
	md5_hex(sum, hex);
	bios_cache_put(b, f->found, f->size, f->mtime, hex);
	if (dump_matches(b, f, hex, label, sizeof(label))) {
		f->state = BIOS_OK;
		copy(f->matched, sizeof(f->matched), label);
	} else {
		f->state = BIOS_WRONG;
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: bios %s md5=%s state=%d %s\n",
		f->found, hex, f->state, f->matched);
#endif
	close(b->fd);
	b->fd = -1;
	b->job = -1;
	b->dirty = 1;
}

int bios_step(struct bios *b, int budget_ms)
{
	long long end = now_ms() + (budget_ms > 0 ? budget_ms : 0);
	int i;

	for (;;) {
		struct bios_file *f;
		ssize_t got;

		if (b->job < 0) {
			for (i = 0; i < b->nfiles; i++)
				if (b->files[i].state == BIOS_CHECKING)
					break;
			if (i >= b->nfiles)
				return 0;
			b->job = i;
			b->done = 0;
			b->fd = open_bios_file(b, b->files[i].path);
			if (b->fd < 0) {
				b->files[i].state = BIOS_MISSING;
				b->job = -1;
				b->dirty = 1;
				continue;
			}
			md5_init(&b->ctx);
		}
		f = &b->files[b->job];
		got = read(b->fd, b->buf, sizeof(b->buf));
		if (got < 0 && (errno == EINTR || errno == EAGAIN))
			continue;
		if (got <= 0) {
			if (b->done != (uint64_t)f->size) {
				/* the file changed under us: never trust a
				 * partial hash, and never retry it in a loop */
				f->state = BIOS_FOUND_UNCHECKED;
				if (b->fd >= 0)
					close(b->fd);
				b->fd = -1;
				b->job = -1;
				b->dirty = 1;
				continue;
			}
			finish_job(b);
			continue;
		}
		md5_update(&b->ctx, b->buf, (size_t)got);
		b->done += (uint64_t)got;
		if (now_ms() >= end && b->done < (uint64_t)f->size)
			return 1;
	}
}

int bios_busy(const struct bios *b)
{
	int i;

	if (b->job >= 0)
		return 1;
	for (i = 0; i < b->nfiles; i++)
		if (b->files[i].state == BIOS_CHECKING)
			return 1;
	return 0;
}

unsigned bios_take_dirty(struct bios *b)
{
	unsigned d = b->dirty;

	b->dirty = 0;
	return d;
}

int bios_group_is_region(const char *group, char *region, size_t n)
{
	if (!group || strncmp(group, "region:", 7) || !group[7])
		return 0;
	if (region)
		copy(region, n, group + 7);
	return 1;
}

/* does the shipped core load this file with its shipped settings? */
static int counts_for_default(const struct bios_file *f)
{
	return f->roletype != BIOS_ROLE_OPTION_ONLY &&
	       f->roletype != BIOS_ROLE_PROVIDED;
}

static int file_good(const struct bios_file *f)
{
	return counts_for_default(f) &&
	       (f->state == BIOS_OK || f->state == BIOS_FOUND_UNCHECKED);
}

/* Is one file of this region group there? Only discs of that region need
 * it; option-only alternatives never cover a region. */
static int region_covered(const struct bios *b, const struct bios_system *y,
			  const char *region)
{
	int i;

	for (i = y->first; i < y->first + y->nfiles && i < b->nfiles; i++) {
		char r[BIOS_GROUP_MAX];

		if (!bios_group_is_region(b->files[i].group, r, sizeof(r)) ||
		    strcmp(r, region))
			continue;
		if (file_good(&b->files[i]))
			return 1;
	}
	return 0;
}

int bios_system_uncovered(const struct bios *b, int s, char *dst, size_t n)
{
	const struct bios_system *y;
	int i, first = 1;

	dst[0] = 0;
	if (s < 0 || s >= b->nsys)
		return 0;
	y = &b->sys[s];
	for (i = y->first; i < y->first + y->nfiles && i < b->nfiles; i++) {
		char r[BIOS_GROUP_MAX], x[BIOS_GROUP_MAX];
		int j, seen = 0;

		if (!bios_group_is_region(b->files[i].group, r, sizeof(r)))
			continue;
		for (j = y->first; j < i; j++)
			if (bios_group_is_region(b->files[j].group, x,
						 sizeof(x)) &&
			    !strcmp(x, r))
				seen = 1;
		if (seen || region_covered(b, y, r))
			continue;
		if (!first && n > 1)
			strncat(dst, ",", n - strlen(dst) - 1);
		strncat(dst, r, n - strlen(dst) - 1);
		first = 0;
	}
	return !first;
}

int bios_system_status(const struct bios *b, int s)
{
	const struct bios_system *y;
	int i, j, status = BIOS_SUM_GOOD, region_system = 0;
	int region_good = 0;

	if (s < 0 || s >= b->nsys)
		return BIOS_SUM_GOOD;
	y = &b->sys[s];

	/* Sega CD: any one complete region is enough. Regions not covered
	 * are listed beside the summary instead of saying "missing". */
	for (i = y->first; i < y->first + y->nfiles && i < b->nfiles; i++) {
		char r[BIOS_GROUP_MAX];

		if (!bios_group_is_region(b->files[i].group, r, sizeof(r)))
			continue;
		region_system = 1;
		if (region_covered(b, y, r))
			region_good = 1;
	}
	if (region_system) {
		if (region_good)
			return BIOS_SUM_GOOD;
		for (i = y->first; i < y->first + y->nfiles && i < b->nfiles;
		     i++) {
			const struct bios_file *f = &b->files[i];

			if (!counts_for_default(f))
				continue;
			if (f->state == BIOS_CHECKING)
				return BIOS_SUM_CHECKING;
			if (f->state == BIOS_WRONG)
				status = BIOS_SUM_WRONG;
		}
		return status == BIOS_SUM_WRONG ? BIOS_SUM_WRONG :
						  BIOS_SUM_MISSING;
	}

	for (i = y->first; i < y->first + y->nfiles && i < b->nfiles; i++) {
		const struct bios_file *f = &b->files[i];
		int ok = 0, bad = 0, missing = 0, checking = 0;

		if (!counts_for_default(f)) {
			/* option-only and X7-provided files never decide the
			 * system's summary, even when they are wrong */
			continue;
		}
		ok = file_good(f);
		bad = f->state == BIOS_WRONG;
		missing = f->state == BIOS_MISSING;
		checking = f->state == BIOS_CHECKING;
		/* a single good file satisfies a "one of" group */
		if (f->group[0]) {
			for (j = y->first;
			     j < y->first + y->nfiles && j < b->nfiles; j++) {
				const struct bios_file *g = &b->files[j];

				if (g == f || strcmp(g->group, f->group) ||
				    strcmp(g->role, f->role))
					continue;
				if (file_good(g))
					ok = 1;
				if (g->state == BIOS_WRONG)
					bad = 1;
				if (g->state == BIOS_MISSING)
					missing = 1;
				if (g->state == BIOS_CHECKING)
					checking = 1;
			}
			/* one good dump satisfies the whole group: a wrong
			 * alternative does not stop the system working */
			if (ok)
				bad = 0;
		}
		/* an optional file missing is fine: the core has a fallback */
		if (f->roletype == BIOS_ROLE_OPTIONAL)
			missing = 0;
		if (f->state == BIOS_FOUND_UNCHECKED)
			missing = 0;
		if (checking)
			status = BIOS_SUM_CHECKING;
		else if (bad && status != BIOS_SUM_MISSING)
			status = BIOS_SUM_WRONG;
		else if (missing && !ok)
			status = BIOS_SUM_MISSING;
	}
	return status;
}

/* does the one file do for the other? */
static int same_need(const struct bios_file *f, const struct bios_file *g)
{
	if (!f->group[0] || !g->group[0])
		return f == g;
	return !strcmp(f->group, g->group) ||
	       (bios_group_is_region(f->group, NULL, 0) &&
		bios_group_is_region(g->group, NULL, 0));
}

int bios_system_lacks(const struct bios *b, int s)
{
	int i, j, first, end;

	if (s < 0 || s >= b->nsys)
		return 0;
	first = b->sys[s].first;
	end = first + b->sys[s].nfiles;
	if (end > b->nfiles)
		end = b->nfiles;
	for (i = first; i < end; i++) {
		if (b->files[i].roletype != BIOS_ROLE_REQUIRED)
			continue;
		for (j = first; j < end; j++)
			if (b->files[j].roletype == BIOS_ROLE_REQUIRED &&
			    b->files[j].state != BIOS_MISSING &&
			    same_need(&b->files[i], &b->files[j]))
				break;
		if (j == end)
			return 1;
	}
	return 0;
}

int bios_folder_lacks(const char *folder)
{
	struct bios *b = malloc(sizeof(*b));	/* 300 KB: not on the stack */
	int s, lacks = 0;

	if (!b)
		return 0;
	bios_init(b);
	if (!bios_load(b, NULL)) {
		s = bios_system_detail(b, folder);
		if (s >= 0) {
			bios_scan(b);
			lacks = bios_system_lacks(b, s);
		}
	}
	free(b);
	return lacks;
}

/* Missing optional BIOS files a working system can do without. Only the
 * roles shown as Optional on the detail page count (optional and
 * option-only); required and X7-provided rows never do. Region files are
 * left to bios_system_uncovered()'s "Not covered:" note. A "one of" group
 * is one file the user can add, under several names: count an unsatisfied
 * group once, at its first optional row, and each ungrouped row on its own. */
int bios_system_optional_missing(const struct bios *b, int s)
{
	const struct bios_system *y;
	int i, j, end, n = 0;

	if (s < 0 || s >= b->nsys)
		return 0;
	y = &b->sys[s];
	end = y->first + y->nfiles;
	if (end > b->nfiles)
		end = b->nfiles;
	for (i = y->first; i < end; i++) {
		const struct bios_file *f = &b->files[i];

		if (f->state != BIOS_MISSING ||
		    (f->roletype != BIOS_ROLE_OPTIONAL &&
		     f->roletype != BIOS_ROLE_OPTION_ONLY))
			continue;
		if (bios_group_is_region(f->group, NULL, 0))
			continue;
		if (f->group[0]) {
			/* an earlier missing optional row of the group already
			 * counted it; one good row satisfies the whole group */
			for (j = y->first; j < i; j++) {
				const struct bios_file *g = &b->files[j];

				if (g->state == BIOS_MISSING &&
				    (g->roletype == BIOS_ROLE_OPTIONAL ||
				     g->roletype == BIOS_ROLE_OPTION_ONLY) &&
				    !strcmp(g->group, f->group))
					break;
			}
			if (j < i)
				continue;
			for (j = y->first; j < end; j++) {
				const struct bios_file *g = &b->files[j];

				if (g != f && !strcmp(g->group, f->group) &&
				    file_good(g))
					break;
			}
			if (j < end)
				continue;
		}
		n++;
	}
	return n;
}

int bios_has_games(const struct bios *b, int s)
{
	const struct gsystem *g;
	char id[BIOS_GROUP_MAX], *p, *next;

	if (s < 0 || s >= b->nsys)
		return 0;
	copy(id, sizeof(id), b->sys[s].id);
	p = id;
	for (;;) {
		next = strchr(p, ',');
		if (next)
			*next = 0;
		g = games_sys_folder(p);
		if (g && g->ngames > 0)
			return 1;
		if (!next)
			return 0;
		p = next + 1;
	}
}

int bios_system_detail(const struct bios *b, const char *sysid)
{
	int i;

	for (i = 0; i < b->nsys; i++)
		if (!strcasecmp(b->sys[i].id, sysid))
			return i;
	return -1;
}

const char *bios_system_name(const struct bios *b, int s)
{
	return (s >= 0 && s < b->nsys) ? b->sys[s].name : "";
}
