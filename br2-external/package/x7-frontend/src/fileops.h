// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * fileops - the File Manager's file operations (x7files.c), by system
 * calls only: open, read, write, rename, unlink, mkdir, lstat and their
 * *at() forms. No shell, no system(), no popen(): a name from the card is
 * only ever a name, never a command.
 *
 * Nothing here draws or reads the pad. The program asks the user through
 * the hooks (a name that is there already, an error, the progress and the
 * cancel), and decides what may be touched at all (the PIN, x7files.c)
 * before it calls any of this.
 *
 * Links are never followed. A symlink is copied as the link it is, moved
 * as the link, and deleted as the link; a link to a folder is not entered.
 * Every file and folder is opened through the folder that holds it, with
 * O_NOFOLLOW, and checked again after the open, so a name swapped for a
 * link in between is refused.
 *
 * An operation takes the folder and the name of the item, never a path:
 * the name is one plain name (no '/'), so it can only mean what the folder
 * holds. The folders are real paths (x7files.c resolves them first).
 */
#ifndef X7_FILEOPS_H
#define X7_FILEOPS_H

#include <stddef.h>

/* the errors fileops has of its own, above every errno */
enum {
	FO_E_SAME = 100000,	/* the source and the destination are one file */
	FO_E_KIND,		/* a folder where a file is, or the reverse */
	FO_E_INTO,		/* a folder into itself */
	FO_E_OTHER,		/* not a file, a folder or a link (a device, a
				   pipe, a socket) */
	FO_E_MOUNT,		/* a mount point: another file system */
	FO_E_DEEP,		/* folders nested too deep */
	FO_E_NAME,		/* not a name a file may be given */
	FO_E_SYSFS,		/* the running system (/proc, /sys, /dev, /run
				   ...): not for writing, and not files to
				   copy or measure */
	FO_E_RDONLY,		/* a folder on a file system mounted read-only
				   (the root, for one): nothing is written
				   there, and it is said once, up front, not
				   once per file */
};

/* what a folder is on, by its mount (fo_fs_kind) */
enum {
	FO_FS_NORMAL = 0,	/* stored files */
	FO_FS_BOOT,		/* the boot partition (mounted at /boot): what
				   starts the console; a write is allowed, the
				   program asks first */
	FO_FS_SYSTEM,		/* the running system: proc, sysfs, devtmpfs,
				   devpts, configfs, debugfs, tracefs,
				   securityfs, cgroup and the tmpfs of /run.
				   fileops refuses every write there, and
				   copy and size from it (FO_E_SYSFS) */
};

/* what an operation ends with (the return value) */
enum {
	FO_DONE = 0,		/* all of it was done */
	FO_PARTLY = 1,		/* it went to the end, but something was
				   skipped or failed (the counts say what) */
	FO_CANCELLED = 2,	/* stopped by the user or by a signal */
};

/* what the hooks answer */
enum {
	FO_REPLACE,		/* exists(): write over it (a folder: merge) */
	FO_SKIP,		/* leave this one, go on */
	FO_CANCEL,		/* stop the whole operation */
};

struct fo_hooks {
	/* Bytes done of total, with the name being worked on; total 0: not
	 * known (the count before a copy). Nonzero: stop. NULL: no
	 * progress, never stopped. */
	int (*progress)(void *ctx, const char *name, unsigned long long done,
			unsigned long long total);
	/* The name at path is there already (is_dir: a folder, which is
	 * then merged into). FO_REPLACE, FO_SKIP or FO_CANCEL. NULL: skip. */
	int (*exists)(void *ctx, const char *path, int is_dir);
	/* path could not be done, err is an errno or an FO_E_*. FO_SKIP goes
	 * on with the next one, FO_CANCEL stops. NULL: skip. */
	int (*error)(void *ctx, const char *path, int err);
	void *ctx;
};

/* what an operation did, for the summary (and the tests) */
struct fo_stats {
	unsigned long long bytes;	/* file bytes copied (or counted) */
	unsigned long long used;	/* fo_size: disk space they take */
	unsigned files, dirs, links;	/* made (fo_size: found) */
	unsigned skipped;		/* left alone on the user's word */
	unsigned errors;		/* failed */
	unsigned other_fs;		/* folders of another file system, left
					   alone */
};

/* Is path the folder root, or somewhere inside it? Decided on the real
 * paths (what the system makes of them: links and ".." followed, so
 * "/share/../boot" and a link in /share that points at /boot are outside
 * /share, and "/share2" is not inside "/share"). 1 inside, 0 outside, -1
 * when either cannot be resolved (it is not there, or cannot be read): the
 * caller treats that as outside. real (n bytes), when not NULL, gets the
 * resolved path; it is left empty on -1. */
int fo_within(const char *root, const char *path, char *real, size_t n);

/* What the folder dir is on: FO_FS_NORMAL, FO_FS_BOOT or FO_FS_SYSTEM.
 * Decided on the device the folder is on, through the kernel's mount table
 * (its file system type) - never on the name or the path that led there,
 * so a link or a ".." changes nothing; the file system's own magic number
 * is asked only when the table cannot be read or does not know the device.
 * Fails closed: a folder that cannot be opened or looked at is
 * FO_FS_SYSTEM. */
int fo_fs_kind(const char *dir);
/* The same for the item dir/name: a folder that is a mount point is its
 * own file system (the worse of its own and the one holding it); anything
 * else is on the folder's. */
int fo_fs_kind_at(const char *dir, const char *name);
/* The worst kind of dir and the n names in it (fo_fs_kind and
 * fo_fs_kind_at's answers together). dir is opened once, and the mount
 * table read for it and for a name only when that name is a folder on
 * another file system than dir's (a mount point): a folder of thousands of
 * names is one look at the folder and the mount table, not one per name.
 * Fails closed as fo_fs_kind_at does. */
int fo_fs_kind_names(const char *dir, const char **names, int n);
/* The same as fo_fs_kind(dir), and *ro (when not NULL) is 1 when the mount
 * the folder is on is read-only: the mount table's ro flag, the mount's
 * own option or the superblock's (after " - "), or fstatvfs()'s ST_RDONLY
 * when the table is unreadable or does not know the device. 0 when not, or
 * when it cannot be told (the write then says what is wrong). One look at
 * the folder and the mount table for both. */
int fo_fs_kind_ro(const char *dir, int *ro);
/* Another mount table than /proc/self/mountinfo (the tests'); NULL or ""
 * for the real one. */
void fo_fs_mountinfo(const char *path);
/* How many times the mount table has been read since the program started
 * (the tests'). */
int fo_mount_scans(void);

/* 1 when the folder dir is on a file system mounted read-only: the mount
 * table's ro flag for it (the mount's own option or the superblock's; the
 * fallback's fstatvfs when the table cannot say; the same flag
 * fo_fs_kind_ro returns). Every write is refused there up front
 * with FO_E_RDONLY (fo_copy to it, fo_delete and fo_move from it,
 * fo_mkdir, fo_rename), so a delete of /usr is one message, not one error
 * per file. 0 when it is not, or cannot be told (the write then says what
 * is wrong). */
int fo_fs_readonly(const char *dir);
/* The tests' way to make a folder read-only: fn(fd) says it for the folder
 * open on fd; NULL for the real one. */
void fo_fs_readonly_hook(int (*fn)(int fd));

/* A run of copies and moves into one folder (the File Manager's one action
 * over many names): between fo_batch(1) and fo_batch(0) the destination is
 * looked at for a dead copy's temporary files once, not before every item.
 * Outside, every copy looks (as it did). fo_clean_scans() counts the looks
 * made since the program started (the tests'). */
void fo_batch(int on);
int fo_clean_scans(void);

/* 1 when name is one plain name for a new file or folder: not empty, not
 * "." or "..", no '/', no control character, at most 255 bytes. Otherwise
 * 0, and *why (when not NULL) says it: EINVAL for a bad character or an
 * empty name, ENAMETOOLONG for one over 255 bytes. */
int fo_name_ok(const char *name, int *why);

/* The size of dir/name: bytes (st->bytes), the disk space (st->used), and
 * the files, folders and links in it. Folders on another file system are
 * not entered (st->other_fs counts them). */
int fo_size(const char *dir, const char *name, struct fo_stats *st,
	    const struct fo_hooks *h);

/* dir/name into the folder ddir, under the same name: a file, a folder
 * with all in it, or a link. A name that exists: h->exists decides. Mode,
 * owner and times are kept where the file system lets them be. The
 * destination file is made under a temporary name and renamed when it is
 * whole, so an error or a cancel leaves the old file and no half-written
 * one. */
int fo_copy(const char *dir, const char *name, const char *ddir,
	    const struct fo_hooks *h, struct fo_stats *st);

/* The same, then the source goes: by rename() on one file system, else by
 * copy and delete - and the source is deleted only when the whole copy
 * was done (nothing skipped, nothing failed). */
int fo_move(const char *dir, const char *name, const char *ddir,
	    const struct fo_hooks *h, struct fo_stats *st);

/* dir/name away, a folder with all in it. A link is removed, never what it
 * points at. A mount point is refused. */
int fo_delete(const char *dir, const char *name, const struct fo_hooks *h,
	      struct fo_stats *st);

/* a new folder dir/name (mode 0755): 0, or an errno (EEXIST when it is
 * there; EINVAL or ENAMETOOLONG for a name fo_name_ok() refuses) */
int fo_mkdir(const char *dir, const char *name);

/* dir/from becomes dir/to: 0, or an errno (EEXIST when to is there already,
 * another file; the same file under a name that differs in case is
 * allowed; EINVAL or ENAMETOOLONG for a name fo_name_ok() refuses) */
int fo_rename(const char *dir, const char *from, const char *to);

#endif
