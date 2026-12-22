// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * appperm - the grants a user gave a card app, and the two places they are
 * asked for: the Apps tab's first-start prompt and Settings > Apps >
 * Permissions (docs/APP-PLATFORM.md 2.5/2.6).
 *
 * The file /boot/x7game/apps/<id>.perms is the one x7-launch reads. app=
 * says which app got the grants (a hash of its Name and Author): for any
 * other app in that folder they do not count. The other keys are exactly
 * the ones ua_grants() knows, plus two of the frontend's own that the
 * launcher ignores: asked (the prompt was answered "no") and
 * root_at (when full control was granted). Writing is read-modify-write:
 * the caller loads the whole file, changes the fields it owns and writes
 * the whole file back, so one switch never drops the others. A switch that
 * is off has no key at all - absence is what ua_grants() calls "no grant".
 */
#ifndef X7_APPPERM_H
#define X7_APPPERM_H

#include "page.h"
#include "wlist.h"

#define PERMS_DIR	"/boot/x7game/apps"

/* the keys a manifest can ask for, in the order they are shown */
enum {
	AP_GAMES, AP_SAVES, AP_PHOTOS, AP_MUSIC, AP_VIDEO, AP_BOOKS, AP_OTHER,
	AP_DISPLAY, AP_INPUT, AP_AUDIO, AP_SETTINGS,
	AP_ROOT,
	AP_NETWORK, AP_BACKGROUND,
	AP_NKINDS
};

/* what the manifest asked for (the row builder never offers more) */
struct ua_perms {
	unsigned char asked[AP_NKINDS];
	int n;			/* how many of them, for the headless row dump */
};

/* what ua_grants() reads, plus the frontend's two own keys */
struct appperm {
	int root;		/* 0 absent, 1 granted, 2 refused */
	char root_author[65];	/* 64 lowercase hex, or empty */
	char root_at[32];	/* ISO minute, display only */
	char storage[7][3];	/* "", "ro" or "rw" */
	int display, input, audio, settings;
	int asked;		/* 1: the first-start prompt was answered "no" */
};

/* the manifest fields the grants and the fingerprint hash, read on demand */
struct ua_conf {
	char name[65];		/* Name=, not Name.<lang>: it only tags grants */
	char id[32], author[64], entry[121], ver[32];	/* x7-launch's limits:
				   Author 63, Entry 120, Version 31 bytes */
	char args[4][257];
	int nargs;
	int cut;		/* a field above those limits was cut: the
				   fingerprint x7-launch makes is another one,
				   so root is not possible (fail closed) */
	char perms[256];	/* raw Permissions, for the notes too */
	int root_ask;
};

/* read/write the whole grant file: 0 ok, -1 none/unreadable/refused.
 * appperm_read() records app= in a file from before it. For another app's it
 * takes back child mode's allowance for the id and, once that is saved,
 * removes the file. apps_init() reads every card app's. A file or app.conf
 * that cannot be read to its end changes nothing: -1 with a cleared grant,
 * from appperm_load() too, and a caller that gets it writes none. A change
 * on the Permissions page or the prompt that is not saved says so in a toast.
 * appperm_write() re-checks the id, refuses a link and uses bootfile_write(). */
int  appperm_read(const char *id, struct appperm *g);
int  appperm_write(const char *id, const struct appperm *g);
/* the two halves together: the file's grants and the manifest's request */
int  appperm_load(const char *id, struct appperm *g, struct ua_perms *asked);
/* read one app.conf's fingerprint fields (0 ok) */
int  appperm_conf(const char *id, struct ua_conf *c);
/* byte-identical to x7-launch's fp and tests/boot/run-tests.sh's Python:
 * sha256(Id\nAuthor\nEntry\nVersion\nArgs\n<folder digest>\n), lowercase.
 * 0 ok, -1 the folder could not be checked (then root is not in effect). */
int  appperm_fingerprint(char out[65], const char *id,
			 const struct ua_conf *c);

/* the one row builder both hosts use; ids are PERM_BASE + the perm index,
 * with the storage choosers at PERM_BASE + 100 + the index. editable adds
 * the root warning and leaves the switches live (the modal); when it is 0
 * the rows are read-only notes (child mode). style AP_ROWS_PLAIN keeps the
 * sheet's layout; AP_ROWS_SETTINGS gives each row a small icon and a
 * divider for Settings > Apps > Permissions. */
#define PERM_BASE	100
#define AP_ROWS_PLAIN	0
#define AP_ROWS_SETTINGS 1
void appperm_rows(struct wlist *l, const char *id, int editable, int style);

/* the Apps-tab prompt, owned here and hosted by apps.c:
 * gate returns 1 to start the app, 0 when it put the prompt up */
int  appperm_gate(const char *id);
int  appperm_modal_open(void);	/* 0 in child mode, whatever is pending */
void appperm_modal_close(void);	/* child mode came on: answer it "no" */
int  appperm_modal_mode(void);	/* 3 while the prompt is up */
void appperm_modal_draw(void);
int  appperm_modal_key(int k);

/* Settings > Apps > Permissions, pushed by phase C's app page: set the id
 * first (nav_push() takes no context), then nav_push(&pd_app_perms, NULL). */
void appperm_page_set(const char *id);
extern const struct page_def pd_app_perms;

#endif
