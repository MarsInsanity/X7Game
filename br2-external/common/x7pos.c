// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7pos - the files of a game's saved position, see x7pos.h.
 *
 * The card is the games' to write, so nothing about what is found on it is
 * trusted: not a file's type, not its size, not what it holds.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "x7pos.h"

#define REC_MAX		2048	/* a record: four short lines */
#define NOTE_MAX	64	/* boot-resume: one key and its newline */
#define EMU_FILE_MAX	128	/* <key>.emu: three short lines */
#define MARK_SECOND	"second\n"	/* a mark that is none for us */
#define KEY_LEN		X7POS_KEY_LEN
#define PATH_LEN	1024
#define NOTE		"boot-resume"

/* ---------------------------------------------------------------- names */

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

void x7pos_key(const char *profile, const char *folder, const char *entry,
	       char *dst)
{
	unsigned long long h = FNV_OFFSET;

	h = fnv1a(h, profile, strlen(profile));
	h = fnv1a(h, "\n", 1);
	h = fnv1a(h, folder, strlen(folder));
	h = fnv1a(h, "\n", 1);
	h = fnv1a(h, entry, strlen(entry));
	snprintf(dst, KEY_LEN + 1, "%016llx", h);
}

int x7pos_key_ok(const char *s)
{
	int i;

	for (i = 0; i < KEY_LEN; i++)
		if (!((s[i] >= '0' && s[i] <= '9') ||
		      (s[i] >= 'a' && s[i] <= 'f')))
			return 0;
	return s[KEY_LEN] == 0;
}

/* (by hand: a printf() form would make the compiler warn about a cut that
 * the check prevents) */
int x7pos_path(char *dst, size_t n, const char *dir, const char *key,
	       const char *ext)
{
	size_t d = strlen(dir), k = strlen(key), x = strlen(ext);

	if (d + 1 + k + x + 1 > n)
		return -1;
	memcpy(dst, dir, d);
	dst[d] = '/';
	memcpy(dst + d + 1, key, k);
	memcpy(dst + d + 1 + k, ext, x + 1);
	return 0;
}

/* ---------------------------------------------------------------- files */

/* Read a small regular file whole - no link followed, at most max bytes -
 * into buf, which holds max + 1 (the text and its NUL). Its length, or -1. */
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

/* A directory entry survives a power cut only when its folder is synced.
 * Best effort: the file itself is already complete. */
static void sync_parent(const char *path)
{
	char dir[PATH_LEN];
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

static int write_all(int fd, const char *p, size_t len, int one_write)
{
	if (one_write)
		return write(fd, p, len) == (ssize_t)len ? 0 : -1;
	while (len) {
		ssize_t n = write(fd, p, len);

		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			return -1;
		p += n;
		len -= (size_t)n;
	}
	return 0;
}

int x7pos_put(const char *path, const void *data, size_t len, int how)
{
	char tmp[PATH_LEN + 8];
	size_t n = strlen(path);
	int fd, err;

	if (n + sizeof(".tmp") > sizeof(tmp))
		return -1;
	memcpy(tmp, path, n);
	memcpy(tmp + n, ".tmp", sizeof(".tmp"));
	unlink(tmp);
	fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
		  0644);
	if (fd < 0)
		return -1;
	if (write_all(fd, data, len, how & X7POS_ONE_WRITE) ||
	    ((how & X7POS_SYNC) && fsync(fd))) {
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
	if (how & X7POS_SYNC_DIR)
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

/* unlink a file: 0 gone or was not there, -1 it is still there */
static int drop(const char *path)
{
	if (!unlink(path) || errno == ENOENT)
		return 0;
	return -1;
}

/* the same of dir/<key><ext> (a path that does not fit names no file) */
static int drop_part(const char *dir, const char *key, const char *ext)
{
	char path[PATH_LEN];

	return x7pos_path(path, sizeof(path), dir, key, ext) ? 0 : drop(path);
}

/* what is in a file: its text's sum and its time */
static void file_id(const char *path, struct position_rec_id *id)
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

static int same_id(const struct position_rec_id *a,
		   const struct position_rec_id *b)
{
	return a->valid && b->valid && a->sum == b->sum &&
	       a->mtime == b->mtime && a->mtime_ns == b->mtime_ns;
}

/* ----------------------------------------------------------- the record */

int x7pos_record_save(const char *dir, const char *profile, const char *folder,
		      const char *entry, long long saved, int how)
{
	char path[PATH_LEN], key[KEY_LEN + 1], text[REC_MAX + 1];
	int n;

	x7pos_key(profile, folder, entry, key);
	if (x7pos_path(path, sizeof(path), dir, key, X7POS_RECORD))
		return -1;
	n = snprintf(text, sizeof(text),
		     "profile=%s\nfolder=%s\nentry=%s\nsaved=%lld\n",
		     profile, folder, entry, saved);
	if (n < 0 || (size_t)n >= sizeof(text))
		return -1;
	return x7pos_put(path, text, (size_t)n, how);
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
			if (strcmp(profile, POS_MAIN) &&
			    strcmp(profile, POS_CHILD))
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
			return -1;	/* not one of the four */
		}
		i = j + (j < n && text[j] == '\n' ? 1 : 0);
	}
	if (!has_p || !has_f || !has_e || !has_s)
		return -1;
	{
		char key[KEY_LEN + 1];

		x7pos_key(profile, folder, entry, key);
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

int x7pos_record_read(const char *dir, const char *key, struct position *p)
{
	char path[PATH_LEN], buf[REC_MAX + 1];
	int n;

	if (x7pos_path(path, sizeof(path), dir, key, X7POS_RECORD))
		return -1;
	n = read_small(path, buf, REC_MAX);
	if (n <= 0)
		return -1;
	return rec_parse(key, buf, (size_t)n, p);
}

void x7pos_record_id(const char *dir, const char *key,
		     struct position_rec_id *id)
{
	char path[PATH_LEN];

	memset(id, 0, sizeof(*id));
	if (!x7pos_path(path, sizeof(path), dir, key, X7POS_RECORD))
		file_id(path, id);
}

int x7pos_no_record(const char *dir, const char *key)
{
	char path[PATH_LEN];

	return x7pos_path(path, sizeof(path), dir, key, X7POS_RECORD) ||
	       no_file(path);
}

/* --------------------------------------------------------- the emulator */

int x7pos_emu_ok(const char *emu)
{
	size_t i;

	for (i = 0; emu[i]; i++)
		if (i >= X7POS_EMU_LEN - 1 ||
		    !((emu[i] >= 'a' && emu[i] <= 'z') ||
		      (emu[i] >= 'A' && emu[i] <= 'Z') ||
		      (emu[i] >= '0' && emu[i] <= '9') ||
		      emu[i] == '_' || emu[i] == '-'))
			return 0;
	return i > 0;
}

int x7pos_emu_save(const char *dir, const char *profile, const char *folder,
		   const char *entry, long long saved, const char *emu)
{
	char path[PATH_LEN], key[KEY_LEN + 1], text[EMU_FILE_MAX + 1];
	struct position old;
	int n;

	x7pos_key(profile, folder, entry, key);
	if (!x7pos_emu_ok(emu) ||
	    x7pos_path(path, sizeof(path), dir, key, X7POS_EMU))
		return -1;
	n = snprintf(text, sizeof(text), "emu=%s\nsaved=%lld\n", emu, saved);
	if (!x7pos_record_read(dir, key, &old))
		n += snprintf(text + n, sizeof(text) - (size_t)n,
			      "before=%lld\n", old.saved);
	if ((size_t)n >= sizeof(text))
		return -1;
	return x7pos_put(path, text, (size_t)n, X7POS_SYNC | X7POS_SYNC_DIR);
}

/* the number after name on the line at *s, which goes on to the next one;
 * -1: that is not what the line is */
static long long emu_time(char **s, const char *name)
{
	size_t l = strlen(name);
	long long t;
	char *end;

	if (strncmp(*s, name, l) || (*s)[l] < '0' || (*s)[l] > '9')
		return -1;
	errno = 0;
	t = strtoll(*s + l, &end, 10);
	if (errno || *end != '\n')
		return -1;
	*s = end + 1;
	return t;
}

int x7pos_emu_read(const char *dir, const struct position *p, char *emu)
{
	char path[PATH_LEN], buf[EMU_FILE_MAX + 1], *s, *end;
	long long saved, before = -1;
	int n;

	if (x7pos_path(path, sizeof(path), dir, p->key, X7POS_EMU) ||
	    no_file(path))
		return 0;
	n = read_small(path, buf, EMU_FILE_MAX);
	if (n <= 0 || memchr(buf, 0, (size_t)n) || strncmp(buf, "emu=", 4))
		return -1;
	s = buf + 4;
	end = strchr(s, '\n');
	if (!end)
		return -1;
	*end = 0;
	if (!x7pos_emu_ok(s))
		return -1;
	end++;
	saved = emu_time(&end, "saved=");
	if (saved >= 0 && *end)
		before = emu_time(&end, "before=");
	if (saved < 0 || *end)
		return -1;
	if (p->saved != saved && p->saved != before)
		return 0;
	strcpy(emu, s);
	return 1;
}

/* ------------------------------------------------------------- the note */

/* the key a note of n bytes names: exactly 16 hex digits and an optional
 * newline, by its length, not strlen() (a NUL inside would cut
 * "<key>\0junk" down to a key). 0 ok, -1 not a note */
static int note_key(const char *buf, int n, char *key)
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
	return x7pos_key_ok(key) ? 0 : -1;
}

/* 1: the note at path names key, strictly */
static int note_names(const char *path, const char *key)
{
	char buf[NOTE_MAX + 1], named[KEY_LEN + 1];
	int n = read_small(path, buf, NOTE_MAX);

	return !note_key(buf, n, named) && !strcmp(named, key);
}

/* 1: its first line is key, whatever follows (x7pos_clear_line()) */
static int note_starts(const char *path, const char *key)
{
	char buf[128];
	ssize_t n;
	int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);

	if (fd < 0)
		return 0;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return 0;
	buf[n] = 0;
	buf[strcspn(buf, "\r\n")] = 0;
	return !strcmp(buf, key);
}

int x7pos_note_save(const char *dir, const char *key, int how)
{
	char path[PATH_LEN], text[KEY_LEN + 2];

	if (!x7pos_key_ok(key) || x7pos_path(path, sizeof(path), dir, NOTE, ""))
		return -1;
	memcpy(text, key, KEY_LEN);
	text[KEY_LEN] = '\n';
	return x7pos_put(path, text, KEY_LEN + 1, how);
}

void x7pos_note_id(const char *dir, struct position_rec_id *id)
{
	char path[PATH_LEN];

	memset(id, 0, sizeof(*id));
	if (!x7pos_path(path, sizeof(path), dir, NOTE, ""))
		file_id(path, id);
}

int x7pos_note_take(const char *dir, char *key)
{
	char path[PATH_LEN], buf[NOTE_MAX + 1];
	int n;

	if (x7pos_path(path, sizeof(path), dir, NOTE, ""))
		return -1;
	n = read_small(path, buf, NOTE_MAX);
	if (n <= 0)
		return -1;
	if (unlink(path))
		return -1;
	return note_key(buf, n, key);
}

int x7pos_note_drop(const char *dir, const char *key)
{
	char path[PATH_LEN];
	int rc = 0;

	if (x7pos_path(path, sizeof(path), dir, NOTE, ""))
		return 0;
	if (note_names(path, key) && drop(path))
		rc = -1;
	/* a removal a power cut undoes would bring back an old place */
	sync_parent(path);
	return rc;
}

/* ------------------------------------------------------------- the mark */

/* x7pos_mark_second()'s */
static int is_second(const char *path)
{
	char buf[sizeof(MARK_SECOND)];

	return read_small(path, buf, sizeof(buf) - 1) > 0 &&
	       !strcmp(buf, MARK_SECOND);
}

static int mark_there(const char *dir, const char *key)
{
	char path[PATH_LEN];
	struct stat st;

	/* anything else at that name counts, a link too: that fails closed */
	return !x7pos_path(path, sizeof(path), dir, key, X7POS_MARK) &&
	       !lstat(path, &st) && !is_second(path);
}

int x7pos_may_be_marked(const char *dir, const char *key)
{
	char path[PATH_LEN];

	return x7pos_path(path, sizeof(path), dir, key, X7POS_MARK) ||
	       (!no_file(path) && !is_second(path));
}

int x7pos_unmarked(const char *dir, const char *key)
{
	return !x7pos_no_record(dir, key) && !mark_there(dir, key);
}

int x7pos_mark_clear(const char *dir, const char *key)
{
	return drop_part(dir, key, X7POS_MARK);
}

int x7pos_mark_second(const char *dir, const char *key)
{
	char path[PATH_LEN];

	/* (an older mark must not stay, whatever becomes of the new one) */
	if (x7pos_mark_clear(dir, key) ||
	    x7pos_path(path, sizeof(path), dir, key, X7POS_MARK))
		return -1;
	return x7pos_put(path, MARK_SECOND, strlen(MARK_SECOND), 0);
}

/* 1: the record is there and is the place the game started with, or cannot
 * be read. 0: there is none, it is fresh (a save during the run), or a note
 * written during the run names it */
static int is_older(const char *dir, const char *key,
		    const struct position_rec_id *was,
		    const struct position_rec_id *note)
{
	char path[PATH_LEN];
	struct position_rec_id cur;

	x7pos_record_id(dir, key, &cur);
	if (!cur.valid && x7pos_no_record(dir, key))
		return 0;
	/* one that cannot be read cannot be shown to be fresh: only the note
	 * below can say that POWER has just written it */
	if (was && cur.valid && !same_id(&cur, was))
		return 0;		/* fresh, not the pick's old place */
	/* POWER's boot resume wins, but a note already here at launch is
	 * from an earlier boot (power_resume off leaves it): not this run's */
	if (note && !x7pos_path(path, sizeof(path), dir, NOTE, "") &&
	    note_names(path, key)) {
		file_id(path, &cur);
		if (!same_id(&cur, note))
			return 0;	/* written during this game */
	}
	return 1;
}

int x7pos_mark_older(const char *dir, const char *key,
		     const struct position_rec_id *was,
		     const struct position_rec_id *note)
{
	char path[PATH_LEN];

	if (!is_older(dir, key, was, note))
		return 0;
	if (x7pos_path(path, sizeof(path), dir, key, X7POS_MARK))
		return -1;
	return x7pos_put(path, "1\n", 2,
			 X7POS_SYNC | X7POS_SYNC_DIR | X7POS_ONE_WRITE);
}

/* ------------------------------------------------------------- removing */

/* The one order a place is removed in: the record first, and through to the
 * card, so one that stays (or that a power cut brings back) keeps whatever
 * mark it has. A mark left alone is cleared by the next save of this key.
 * -1: the record is still there, and nothing else was touched; 1: it is
 * gone, its mark, picture or emulator is not */
static int remove_place(const char *dir, const char *key)
{
	char path[PATH_LEN];
	int rc = 0;

	if (x7pos_path(path, sizeof(path), dir, key, X7POS_RECORD))
		return 0;
	if (drop(path))
		return -1;
	sync_parent(path);
	if (drop_part(dir, key, X7POS_MARK))
		rc = 1;
	if (drop_part(dir, key, X7POS_PICTURE))
		rc = 1;
	if (drop_part(dir, key, X7POS_EMU))
		rc = 1;
	return rc;
}

int x7pos_drop_unmarked(const char *dir, const char *key,
			const struct position_rec_id *was,
			const struct position_rec_id *note)
{
	char path[PATH_LEN];

	if (!is_older(dir, key, was, note))
		return 0;
	/* this key's mark is on the card (another key's is the one that
	 * failed, or it was marked before): x7pos_put() leaves it alone when
	 * it fails, and nothing resumes a marked record */
	if (mark_there(dir, key))
		return 0;
	if (!x7pos_path(path, sizeof(path), dir, NOTE, "") &&
	    note_names(path, key)) {
		if (was)
			return 0;	/* the next start resumes it */
		/* the load's own mark: nothing has been saved yet, so a note
		 * naming the record is an old one */
		drop(path);
	}
	return remove_place(dir, key) < 0 ? -1 : 0;
}

int x7pos_clear(const char *dir, const char *key)
{
	int rc = remove_place(dir, key) ? -1 : 0;

	/* the next start must not resume a game whose position is gone */
	if (x7pos_note_drop(dir, key))
		rc = -1;
	return rc;
}

int x7pos_clear_line(const char *dir, const char *key)
{
	char path[PATH_LEN];
	int rc = remove_place(dir, key) ? -1 : 0;

	if (!x7pos_path(path, sizeof(path), dir, NOTE, "") &&
	    note_starts(path, key) && drop(path))
		rc = -1;
	return rc;
}
