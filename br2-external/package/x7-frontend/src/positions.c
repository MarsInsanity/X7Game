// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * positions - the games' saved positions, see positions.h and
 * docs/GAME-SWITCHER.md.
 *
 * x7-position writes a position; this module is the read side plus the
 * frontend's own ".stale" mark on a place that was loaded. Nothing here
 * trusts what it finds on the card: a record is a small regular file
 * (no link followed, a bounded size), its lines are the three known keys
 * once each, and its name must be the key of what it says. A record that
 * fails any of it is skipped, never repaired: the state behind it belongs
 * to x7-position and the emulator.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "games.h"	/* path_of() */
#include "positions.h"
#include "security.h"	/* sec_child_on(): the profile */

#define REC_MAX		2048	/* a record: three short lines */
#define MARK_MAX	64	/* boot-resume: one key and its newline */
#define KEY_LEN		16	/* the key: 16 hex digits */

/* FNV-1a 64 (the hash every key is), fed piece by piece */
#define FNV_OFFSET	14695981039346656037ULL
#define FNV_PRIME	1099511628211ULL

static unsigned long long fnv1a(unsigned long long h, const char *s, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++) {
		h ^= (unsigned char)s[i];
		h *= FNV_PRIME;
	}
	return h;
}

/* the profile the positions belong to now: child mode keeps its own
 * saves, slot 99 too (docs/GAME-SWITCHER.md, "Profiles") */
static const char *cur_profile(void)
{
	return sec_child_on() ? POS_CHILD : POS_MAIN;
}

static int profile_ok(const char *p)
{
	return !strcmp(p, POS_MAIN) || !strcmp(p, POS_CHILD);
}

/* The key of a game's position, 16 lower-case hex digits: FNV-1a 64 of
 * profile "\n" folder "\n" entry (docs/GAME-SWITCHER.md). dst holds
 * KEY_LEN + 1. */
static void make_key(const char *profile, const char *folder,
		     const char *entry, char *dst)
{
	unsigned long long h = FNV_OFFSET;

	h = fnv1a(h, profile, strlen(profile));
	h = fnv1a(h, "\n", 1);
	h = fnv1a(h, folder, strlen(folder));
	h = fnv1a(h, "\n", 1);
	h = fnv1a(h, entry, strlen(entry));
	snprintf(dst, KEY_LEN + 1, "%016llx", h);
}

/* a file stem: exactly 16 lower-case hex digits */
static int key_ok(const char *s)
{
	int i;

	for (i = 0; i < KEY_LEN; i++)
		if (!((s[i] >= '0' && s[i] <= '9') ||
		      (s[i] >= 'a' && s[i] <= 'f')))
			return 0;
	return s[KEY_LEN] == 0;
}

/* Read a small regular file whole - no link followed, at most max bytes -
 * into buf, which holds max + 1 (the text and its NUL). The card is the
 * games' to write, so nothing about the file is trusted: not its type,
 * not its size, not what it holds. Its length, or -1. */
static int read_small(const char *path, char *buf, size_t max)
{
	struct stat st;
	size_t got = 0;
	int fd;

	/* O_NONBLOCK: a FIFO by that name would block the open (and the
	 * frontend) forever; it is refused by the type test below */
	fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	if (fd < 0)
		return -1;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
	    (unsigned long long)st.st_size > (unsigned long long)max) {
		close(fd);
		return -1;
	}
	while (got < (size_t)st.st_size) {
		ssize_t r = read(fd, buf + got, (size_t)st.st_size - got);

		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			break;
		got += (size_t)r;
	}
	close(fd);
	if (got != (size_t)st.st_size)
		return -1;
	buf[got] = 0;
	return (int)got;
}

/* One record, strictly: profile= (main or child), folder=, entry= and
 * saved= once each and no other line, no NUL, and the file's stem the key
 * of profile "\n" folder "\n" entry. The text is n bytes. 0 ok (p
 * filled, key is the stem), -1 not a record. */
static int rec_parse(const char *stem, const char *text, size_t n,
		     struct position *p)
{
	char folder[sizeof(p->folder)], entry[sizeof(p->entry)];
	char profile[sizeof(p->profile)];
	long long saved = -1;
	int has_f = 0, has_e = 0, has_s = 0, has_p = 0;
	size_t i = 0;

	if (memchr(text, 0, n))
		return -1;
	while (i < n) {
		size_t j = i, k, vl;
		const char *val;

		while (j < n && text[j] != '\n')
			j++;
		k = j - i;
		if (!k)
			return -1;	/* an empty line */
		/* no control character anywhere (a CR, a tab, an escape):
		 * the folder and the entry reach the screen and the launch */
		for (size_t c = i; c < j; c++)
			if ((unsigned char)text[c] < 0x20 ||
			    (unsigned char)text[c] == 0x7f)
				return -1;
		val = memchr(text + i, '=', k);
		if (!val)
			return -1;
		vl = (size_t)(text + j - val - 1);
		val++;
		if (!vl)
			return -1;
		if (k - vl == 8 && !memcmp(text + i, "profile=", 8)) {
			if (has_p || vl >= sizeof(profile))
				return -1;
			memcpy(profile, val, vl);
			profile[vl] = 0;
			if (!profile_ok(profile))
				return -1;
			has_p = 1;
		} else if (k - vl == 7 && !memcmp(text + i, "folder=", 7)) {
			if (has_f || vl >= sizeof(folder))
				return -1;
			memcpy(folder, val, vl);
			folder[vl] = 0;
			has_f = 1;
		} else if (k - vl == 6 && !memcmp(text + i, "entry=", 6)) {
			if (has_e || vl >= sizeof(entry))
				return -1;
			memcpy(entry, val, vl);
			entry[vl] = 0;
			has_e = 1;
		} else if (k - vl == 6 && !memcmp(text + i, "saved=", 6)) {
			char num[32], *end;

			if (has_s || vl >= sizeof(num))
				return -1;
			memcpy(num, val, vl);
			num[vl] = 0;
			/* digits only: strtoll() would take a leading space,
			 * a plus or a minus */
			if (num[0] < '0' || num[0] > '9')
				return -1;
			errno = 0;
			saved = strtoll(num, &end, 10);
			if (errno || *end || saved < 0 || end == num)
				return -1;
			has_s = 1;
		} else {
			return -1;	/* not one of the three */
		}
		i = j + (j < n && text[j] == '\n' ? 1 : 0);
	}
	if (!has_p || !has_f || !has_e || !has_s)
		return -1;
	{
		char key[KEY_LEN + 1];

		make_key(profile, folder, entry, key);
		if (strcmp(key, stem))
			return -1;
	}
	memcpy(p->key, stem, KEY_LEN + 1);
	memcpy(p->profile, profile, sizeof(profile));
	memcpy(p->folder, folder, sizeof(folder));
	memcpy(p->entry, entry, sizeof(entry));
	p->saved = saved;
	return 0;
}

/* the record <stem>.pos in dir: 0 ok, -1 not there or not a record */
static int rec_read(const char *dir, const char *stem, struct position *p)
{
	char path[700], buf[REC_MAX + 1];
	int n;

	/* i18n: no */
	snprintf(path, sizeof(path), "%s/%s.pos", dir, stem);
	n = read_small(path, buf, REC_MAX);
	if (n <= 0)
		return -1;
	return rec_parse(stem, buf, (size_t)n, p);
}

/* newest first; the same moment, by key */
static int pos_cmp(const void *a, const void *b)
{
	const struct position *x = a, *y = b;

	if (x->saved != y->saved)
		return x->saved > y->saved ? -1 : 1;
	return strcmp(x->key, y->key);
}

/* the newest max of what n has so far, kept in out */
static void keep_newest(struct position *out, int *n, int max,
			const struct position *p)
{
	int i, old = 0;

	if (*n < max) {
		out[(*n)++] = *p;
		return;
	}
	for (i = 1; i < *n; i++)
		if (out[i].saved < out[old].saved ||
		    (out[i].saved == out[old].saved &&
		     strcmp(out[i].key, out[old].key) > 0))
			old = i;
	if (p->saved > out[old].saved ||
	    (p->saved == out[old].saved &&
	     strcmp(p->key, out[old].key) < 0))
		out[old] = *p;
}

int positions_list(struct position *out, int max)
{
	char dir[600];
	DIR *d;
	struct dirent *e;
	struct position p;
	int n = 0;

	if (!out || max <= 0)
		return 0;
	path_of(dir, sizeof(dir), POS_DIR);
	d = opendir(dir);
	if (!d)
		return 0;
	while ((e = readdir(d))) {
		char stem[KEY_LEN + 1];

		/* <key>.pos and nothing else: the writer's temp name and
		 * the pictures are not records */
		if (strlen(e->d_name) != KEY_LEN + 4 ||
		    strcmp(e->d_name + KEY_LEN, ".pos"))
			continue;
		memcpy(stem, e->d_name, KEY_LEN);
		stem[KEY_LEN] = 0;
		if (!key_ok(stem) || rec_read(dir, stem, &p))
			continue;
		/* the other profile's positions are not this one's states */
		if (strcmp(p.profile, cur_profile()))
			continue;
		keep_newest(out, &n, max, &p);
	}
	closedir(d);
	qsort(out, (size_t)n, sizeof(out[0]), pos_cmp);
	return n;
}

/* A directory entry survives a power cut only when its folder is synced. */
static void sync_parent(const char *path)
{
	char dir[700];
	char *slash;
	int fd;

	if (strlen(path) >= sizeof(dir))
		return;
	strcpy(dir, path);
	slash = strrchr(dir, '/');
	if (!slash)
		return;
	if (slash == dir)
		slash[1] = 0;
	else
		*slash = 0;
	fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd >= 0) {
		fsync(fd);
		close(fd);
	}
}

/* A tiny file in one piece: a reader never sees half a mark. */
static int put_small(const char *path, const char *text, size_t len)
{
	char tmp[708];			/* a 700-byte path plus ".tmp" */
	int fd, err;

	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	unlink(tmp);
	fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
		  0644);
	if (fd < 0)
		return -1;
	if (write(fd, text, len) != (ssize_t)len || fsync(fd)) {
		err = errno;
		close(fd);
		unlink(tmp);
		errno = err;
		return -1;
	}
	if (close(fd) || rename(tmp, path)) {
		err = errno;
		unlink(tmp);
		errno = err;
		return -1;
	}
	sync_parent(path);
	return 0;
}

/* nothing at the name at all. A file that is there but cannot be read, or
 * looked at (a card error, something else in its place), is not "no file" */
static int no_file(const char *path)
{
	struct stat st;

	return lstat(path, &st) && (errno == ENOENT || errno == ENOTDIR);
}

/* <key>.stale: the position is kept for the switcher but a plain start and
 * the boot resume must not load it. Anything at that name counts (a link
 * included). When the card cannot say, each side takes the answer that
 * cannot load an old state: a load asks may_be_marked() (then nothing is
 * loaded), a drop asks mark_there() (then the record goes). */
static void mark_path(char *path, size_t n, const char *dir, const char *key)
{
	/* i18n: no */
	snprintf(path, n, "%s/%s.stale", dir, key);
}

static int mark_there(const char *dir, const char *key)
{
	char path[700];
	struct stat st;

	mark_path(path, sizeof(path), dir, key);
	return !lstat(path, &st);
}

static int may_be_marked(const char *dir, const char *key)
{
	char path[700];

	mark_path(path, sizeof(path), dir, key);
	return !no_file(path);
}

static int has_exact(const char *folder, const char *entry)
{
	char dir[600], key[KEY_LEN + 1];
	struct position p;

	if (!folder || !entry)
		return 0;
	make_key(cur_profile(), folder, entry, key);
	path_of(dir, sizeof(dir), POS_DIR);
	if (rec_read(dir, key, &p) || may_be_marked(dir, key))
		return 0;
	/* the stem already says it; compare them all the same */
	return !strcmp(p.folder, folder) && !strcmp(p.entry, entry) &&
	       !strcmp(p.profile, cur_profile());
}

static int mark_key(const char *buf, int n, char *key);

static void rec_id(const char *path, struct position_rec_id *id)
{
	char buf[REC_MAX + 1];
	struct stat st;
	int n;

	memset(id, 0, sizeof(*id));
	n = read_small(path, buf, REC_MAX);
	if (n < 0 || stat(path, &st))
		return;
	id->sum = fnv1a(FNV_OFFSET, buf, (size_t)n);
	id->mtime = st.st_mtim.tv_sec;
	id->mtime_ns = st.st_mtim.tv_nsec;
	id->valid = 1;
}

int positions_record_id(const char *folder, const char *entry,
			struct position_id *id)
{
	char dir[600], key[KEY_LEN + 1], path[700];
	char old[G_ENTRY_MAX];
	int i, n = 0;

	if (!id)
		return -1;
	memset(id, 0, sizeof(*id));
	if (!folder || !entry)
		return -1;
	path_of(dir, sizeof(dir), POS_DIR);
	make_key(cur_profile(), folder, entry, key);
	/* i18n: no */
	snprintf(path, sizeof(path), "%s/%s.pos", dir, key);
	rec_id(path, &id->key[n++]);
	if (!games_legacy_key(folder, entry, old, sizeof(old))) {
		make_key(cur_profile(), folder, old, key);
		/* i18n: no */
		snprintf(path, sizeof(path), "%s/%s.pos", dir, key);
		rec_id(path, &id->key[n]);
	}
	/* a boot marker left by an earlier boot is not POWER's save now */
	/* i18n: no */
	snprintf(path, sizeof(path), "%s/boot-resume", dir);
	rec_id(path, &id->boot);
	for (i = 0; i < 2; i++)
		if (id->key[i].valid)
			return 0;
	return -1;
}

static int drop(const char *path);

static int rec_same(const struct position_rec_id *a,
		    const struct position_rec_id *b)
{
	return a->valid && b->valid && a->sum == b->sum &&
	       a->mtime == b->mtime && a->mtime_ns == b->mtime_ns;
}

/* 0: the record is still the one the game started with, or cannot be read;
 * 1: fresh (a save during the run) or a boot-resume written now names it;
 * -1: no record */
static int markable(const char *dir, const char *key,
		    const struct position_id *ids, int slot)
{
	char path[700], mark[700], buf[MARK_MAX + 1], named[KEY_LEN + 1];
	struct position_rec_id cur, boot;
	int n;

	/* i18n: no */
	snprintf(path, sizeof(path), "%s/%s.pos", dir, key);
	rec_id(path, &cur);
	if (!cur.valid && no_file(path))
		return -1;		/* no record */
	/* one that cannot be read cannot be shown to be fresh: only the boot
	 * marker below can say that POWER has just written it */
	if (ids && cur.valid && !rec_same(&cur, &ids->key[slot]))
		return 1;		/* fresh, not the pick's old place */
	/* POWER's boot resume wins, but a marker already here at launch is
	 * from an earlier boot (power_resume off leaves it): not this run's */
	if (ids) {
		/* i18n: no */
		snprintf(mark, sizeof(mark), "%s/boot-resume", dir);
		n = read_small(mark, buf, MARK_MAX);
		if (!mark_key(buf, n, named) && !strcmp(named, key)) {
			/* i18n: no */
			snprintf(path, sizeof(path), "%s/boot-resume", dir);
			rec_id(path, &boot);
			if (!rec_same(&boot, &ids->boot))
				return 1;	/* written during this game */
		}
	}
	return 0;
}

/* Mark one key, unless a fresh save replaced its record while the game ran
 * or a boot marker already names it. 0: marked, skipped or no record;
 * -1: the mark could not be written. */
static int mark_exact(const char *dir, const char *key,
		      const struct position_id *ids, int slot)
{
	char stale[700];

	if (markable(dir, key, ids, slot))
		return 0;		/* fresh or boot-named: leave it alone */
	/* i18n: no */
	snprintf(stale, sizeof(stale), "%s/%s.stale", dir, key);
	return put_small(stale, "1\n", 2);
}

/* A mark could not be written: drop just this key's old record, never a
 * fresh one, nor, with ids, one a boot-resume names. Without ids this is the
 * load's own mark: nothing has been saved yet, so a marker naming the record
 * is an old one and goes too. 0: dropped, skipped or no record; -1: the
 * record could not be removed. */
static int drop_mark_failed(const char *dir, const char *key,
			    const struct position_id *ids, int slot)
{
	char path[700], stale[700], mark[700], buf[MARK_MAX + 1];
	char named[KEY_LEN + 1];
	int n;

	if (markable(dir, key, ids, slot) != 0)
		return 0;
	/* this key's mark is on the card (the other key's is the one that
	 * failed, or it was marked before): put_small() leaves it alone when
	 * it fails, and nothing resumes a marked record */
	if (mark_there(dir, key))
		return 0;
	/* i18n: no */
	snprintf(mark, sizeof(mark), "%s/boot-resume", dir);
	n = read_small(mark, buf, MARK_MAX);
	if (!mark_key(buf, n, named) && !strcmp(named, key)) {
		if (ids)
			return 0;	/* the next start resumes it */
		drop(mark);
	}
	/* the record first, and through to the card: one that stays keeps
	 * whatever mark it has. A mark left alone is cleared by the next
	 * save of this key (x7-position) */
	/* i18n: no */
	snprintf(path, sizeof(path), "%s/%s.pos", dir, key);
	if (drop(path))
		return -1;
	sync_parent(path);
	/* i18n: no */
	snprintf(stale, sizeof(stale), "%s/%s.stale", dir, key);
	drop(stale);
	/* i18n: no */
	snprintf(path, sizeof(path), "%s/%s.x7th", dir, key);
	drop(path);
	return 0;
}

int positions_drop_unmarked(const char *folder, const char *entry,
			    const struct position_id *id)
{
	char dir[600], key[KEY_LEN + 1], old[G_ENTRY_MAX];
	int rc = 0;

	if (!folder || !entry)
		return -1;
	path_of(dir, sizeof(dir), POS_DIR);
	make_key(cur_profile(), folder, entry, key);
	if (drop_mark_failed(dir, key, id, 0))
		rc = -1;
	if (!games_legacy_key(folder, entry, old, sizeof(old))) {
		make_key(cur_profile(), folder, old, key);
		if (drop_mark_failed(dir, key, id, 1))
			rc = -1;
	}
	return rc;
}

/* A loaded place stays on the card, but the game may leave through its
 * own menu (or crash) with no fresh save to write a newer position. Mark
 * it older: the switcher still offers it, while a
 * plain start and the boot resume do not load its state 99 over saves the
 * player made in the game (whose states may carry SRAM). */
int positions_mark_stale(const char *folder, const char *entry,
			 const struct position_id *id)
{
	char dir[600], key[KEY_LEN + 1], old_key[KEY_LEN + 1];
	char old[G_ENTRY_MAX];
	int legacy, rc = 0;

	if (!folder || !entry)
		return -1;
	path_of(dir, sizeof(dir), POS_DIR);
	make_key(cur_profile(), folder, entry, key);
	legacy = !games_legacy_key(folder, entry, old, sizeof(old));
	if (legacy)
		make_key(cur_profile(), folder, old, old_key);
	/* only a position that is still there is marked: Exit Game's clear
	 * must not bring an entry back */
	if (markable(dir, key, NULL, 0) < 0 &&
	    (!legacy || markable(dir, old_key, NULL, 1) < 0))
		return -1;
	/* positions_has() resumes either key: mark both, each against the
	 * identity it had at launch (exact -> key[0], legacy -> key[1]) */
	if (mark_exact(dir, key, id, 0))
		rc = -1;
	if (legacy && mark_exact(dir, old_key, id, 1))
		rc = -1;
	return rc;
}

/* A position saved while the game's folder was ONE game has the folder's name
 * for its entry (games.h, games_legacy_key()): it is the position of the
 * game that folder used to start, now "Folder/<file>" */
int positions_has(const char *folder, const char *entry)
{
	char old[G_ENTRY_MAX];

	if (!folder || !entry)
		return 0;
	return has_exact(folder, entry) ||
	       (!games_legacy_key(folder, entry, old, sizeof(old)) &&
		has_exact(folder, old));
}

/* a record of this key may still be resumed: something is at its name and
 * no mark is certainly there */
static int unmarked_exact(const char *folder, const char *entry)
{
	char dir[600], path[700], key[KEY_LEN + 1];

	make_key(cur_profile(), folder, entry, key);
	path_of(dir, sizeof(dir), POS_DIR);
	/* i18n: no */
	snprintf(path, sizeof(path), "%s/%s.pos", dir, key);
	return !no_file(path) && !mark_there(dir, key);
}

int positions_unmarked(const char *folder, const char *entry)
{
	char old[G_ENTRY_MAX];

	if (!folder || !entry)
		return 0;
	return unmarked_exact(folder, entry) ||
	       (!games_legacy_key(folder, entry, old, sizeof(old)) &&
		unmarked_exact(folder, old));
}

int positions_record_entry(const char *folder, const char *entry, char *dst,
			   size_t n)
{
	char dir[600], key[KEY_LEN + 1], old[G_ENTRY_MAX];
	struct position p;

	if (!folder || !entry || !dst || !n)
		return -1;
	path_of(dir, sizeof(dir), POS_DIR);
	make_key(cur_profile(), folder, entry, key);
	if (!rec_read(dir, key, &p) && !strcmp(p.profile, cur_profile()) &&
	    !strcmp(p.folder, folder) && !strcmp(p.entry, entry))
		goto found;
	if (!games_legacy_key(folder, entry, old, sizeof(old))) {
		make_key(cur_profile(), folder, old, key);
		if (!rec_read(dir, key, &p) &&
		    !strcmp(p.profile, cur_profile()) &&
		    !strcmp(p.folder, folder) && !strcmp(p.entry, old))
			goto found;
	}
	return -1;
found:
	if (strlen(p.entry) >= n)
		return -1;
	strcpy(dst, p.entry);
	return 0;
}

/* unlink a file: 0 gone or was not there, -1 it is still there */
static int drop(const char *path)
{
	if (!unlink(path) || errno == ENOENT)
		return 0;
	return -1;
}

/* the key a boot marker of n bytes names: exactly 16 hex digits and an
 * optional newline, by its length, not strlen() (a NUL inside would cut
 * "<key>\0junk" down to a key). 0 ok, -1 not a marker */
static int mark_key(const char *buf, int n, char *key)
{
	size_t l = (size_t)n;

	if (n <= 0)
		return -1;
	if (buf[l - 1] == '\n')
		l--;
	if (l != KEY_LEN || memchr(buf, 0, l))
		return -1;
	memcpy(key, buf, KEY_LEN);
	key[KEY_LEN] = 0;
	return key_ok(key) ? 0 : -1;
}

/* a boot marker naming this key goes: 0 gone or not this one, -1 it is
 * still there */
static int drop_marker(const char *dir, const char *key)
{
	char mark[700], buf[MARK_MAX + 1], named[KEY_LEN + 1];
	int n, rc = 0;

	/* i18n: no */
	snprintf(mark, sizeof(mark), "%s/boot-resume", dir);
	n = read_small(mark, buf, MARK_MAX);
	if (!mark_key(buf, n, named) && !strcmp(named, key) && drop(mark))
		rc = -1;
	/* a removal a power cut undoes would bring back an old place */
	sync_parent(mark);
	return rc;
}

void positions_boot_drop(const char *folder, const char *entry)
{
	char dir[600], key[KEY_LEN + 1], old[G_ENTRY_MAX];

	if (!folder || !entry)
		return;
	path_of(dir, sizeof(dir), POS_DIR);
	make_key(cur_profile(), folder, entry, key);
	drop_marker(dir, key);
	if (!games_legacy_key(folder, entry, old, sizeof(old))) {
		make_key(cur_profile(), folder, old, key);
		drop_marker(dir, key);
	}
}

static int clear_exact(const char *profile, const char *folder,
		       const char *entry)
{
	char dir[600], path[700], key[KEY_LEN + 1];
	int rc = 0;

	if (!folder || !entry)
		return -1;
	make_key(profile, folder, entry, key);
	path_of(dir, sizeof(dir), POS_DIR);
	/* the record first, and through to the card, as drop_mark_failed()
	 * does: one that stays keeps its mark and picture */
	/* i18n: no */
	snprintf(path, sizeof(path), "%s/%s.pos", dir, key);
	if (drop(path)) {
		rc = -1;
	} else {
		sync_parent(path);
		/* i18n: no */
		snprintf(path, sizeof(path), "%s/%s.x7th", dir, key);
		if (drop(path))
			rc = -1;
		/* i18n: no */
		snprintf(path, sizeof(path), "%s/%s.stale", dir, key);
		if (drop(path))
			rc = -1;
	}
	/* a boot marker naming it: the next start must not resume a game
	 * whose position is gone */
	if (drop_marker(dir, key))
		rc = -1;
	return rc;
}

/* the game's position, and the one it had under its folder's name */
static int clear_game(const char *profile, const char *folder,
		      const char *entry)
{
	char old[G_ENTRY_MAX];
	int rc;

	if (!folder || !entry)
		return -1;
	rc = clear_exact(profile, folder, entry);
	if (!games_legacy_key(folder, entry, old, sizeof(old)) &&
	    clear_exact(profile, folder, old))
		rc = -1;
	return rc;
}

int positions_clear(const char *folder, const char *entry)
{
	return clear_game(cur_profile(), folder, entry);
}

int positions_forget(const char *folder, const char *entry)
{
	int a = clear_game(POS_MAIN, folder, entry);
	int b = clear_game(POS_CHILD, folder, entry);

	return a || b ? -1 : 0;
}

int positions_boot_take(char *folder, size_t fn, char *entry, size_t en)
{
	char dir[600], mark[700], buf[MARK_MAX + 1], key[KEY_LEN + 1];
	struct position p;
	int n;

	if (!folder || !fn || !entry || !en)
		return -1;
	path_of(dir, sizeof(dir), POS_DIR);
	/* i18n: no */
	snprintf(mark, sizeof(mark), "%s/boot-resume", dir);
	n = read_small(mark, buf, MARK_MAX);
	if (n <= 0)
		return -1;
	/* one try only: the marker goes before anything is resolved, so a
	 * game that fails at its start is not tried again at every start */
	if (unlink(mark))
		return -1;
	if (mark_key(buf, n, key) || rec_read(dir, key, &p))
		return -1;
	/* a position of the other profile (child mode was turned on or off
	 * since): its state is not where this profile's emulators look.
	 * The marker is gone all the same, unused */
	if (strcmp(p.profile, cur_profile()))
		return -1;
	/* a position left by a game that quit itself is for the switcher only:
	 * its state 99 may be older than the player's in-game saves */
	if (may_be_marked(dir, key))
		return -1;
	if (strlen(p.folder) >= fn || strlen(p.entry) >= en)
		return -1;
	strcpy(folder, p.folder);
	strcpy(entry, p.entry);
	return 0;
}

int positions_boot_mark(const char *folder, const char *entry)
{
	char dir[600], mark[700], key[KEY_LEN + 2], old[G_ENTRY_MAX];

	if (!folder || !entry)
		return -1;
	/* the key positions_has() found it under */
	if (!has_exact(folder, entry)) {
		if (games_legacy_key(folder, entry, old, sizeof(old)) ||
		    !has_exact(folder, old))
			return -1;
		entry = old;
	}
	make_key(cur_profile(), folder, entry, key);
	key[KEY_LEN] = '\n';
	key[KEY_LEN + 1] = 0;
	path_of(dir, sizeof(dir), POS_DIR);
	/* i18n: no */
	snprintf(mark, sizeof(mark), "%s/boot-resume", dir);
	return put_small(mark, key, KEY_LEN + 1);
}

void positions_thumb_path(const struct position *p, char *dst, size_t n)
{
	char dir[600];

	if (!dst || !n)
		return;
	if (!p || !key_ok(p->key)) {
		dst[0] = 0;
		return;
	}
	path_of(dir, sizeof(dir), POS_DIR);
	/* i18n: no */
	snprintf(dst, n, "%s/%s.x7th", dir, p->key);
}
