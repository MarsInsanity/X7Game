// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * appstore - the two on-card folders of a user app (docs/APPS.md): the
 * app itself in /share/apps/<id> and its saved data in
 * /share/appdata/<id>. Sizes are counted a time slice at a time so the
 * Settings list never stalls one frame; the removal never follows a link
 * and never leaves the folder's device.
 */
#ifndef X7_APPSTORE_H
#define X7_APPSTORE_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/* the caps of the size walk (§3.6) */
#define ASZ_MAX_DEPTH		16
#define ASZ_MAX_ENTRIES		5000

/* one pending folder of the walk, relative to the folder's root */
struct asz_frame {
	char rel[200];
	unsigned char depth;
};

struct appsize {
	unsigned long long app;	/* bytes allocated under apps/<id> */
	unsigned long long data;	/* bytes allocated under appdata/<id> */
	unsigned n;			/* entries looked at so far */
	int done;			/* both folders finished */
	int capped;			/* too deep, too many entries or a long path */
	int stage;			/* 0 apps, 1 appdata, 2 finished */
	int sp;				/* pending folders */
	dev_t dev;			/* device the current folder lives on */
	struct asz_frame stack[64];
};

/* /share/apps/<id> (data 0) or /share/appdata/<id> (data 1), through
 * path_of(); dst is "" when the id is not a plain folder name. */
void appstore_dir(char *dst, size_t n, const char *id, int data);

/* walk one time slice: 1 when both folders are done, 0 for another call.
 * lstat only; st_blocks * 512, never below st_size; no links, no other
 * device, depth <= ASZ_MAX_DEPTH, at most ASZ_MAX_ENTRIES. */
int  appsize_step(const char *id, struct appsize *s, int budget_ms);

/* remove a folder safely: lstat only, links and anything on another
 * device are left in place. No count or depth cap (an app of any size goes
 * whole; only a path of 600 bytes or more is left, and then -1). A link at
 * path, a file there, or a mount at path is refused (-1) without touching
 * it.
 * freed (when given) is the bytes of the regular files actually removed. */
int  rm_tree(const char *path, unsigned long long *freed);

#endif
