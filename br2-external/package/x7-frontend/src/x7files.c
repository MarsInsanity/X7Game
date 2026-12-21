// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-files - the File Manager: two panels, drawn with libx7ui, running as
 * root from the Apps tab (x7-launch --app files). It sees the whole system;
 * going outside /share (X7DATA) asks for the console's PIN once per run,
 * and without a PIN set it is refused. Never available in child mode.
 *
 * Every change is made by fileops.c (system calls only: no shell, no
 * system(), no popen()), so a file name is only ever a name. This file
 * decides what may be touched at all, asks the user, and draws.
 *
 * rtl: placed - every x here is the left-to-right design's, and rx() /
 * text_start() / text_end() mirror it for a language that reads right to
 * left. The D-pad's Left and Right keep meaning the sides of the screen.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "fileops.h"
#include "security.h"
#include "x7ui.h"

#define T(s)	x7ui_tr(s)
#define N_(s)	s

/* the test build says what the program did, on stderr, for the tests to read */
#ifdef X7_HEADLESS
#define TRACE(...) do { fprintf(stderr, "x7files: " __VA_ARGS__); fputc('\n', stderr); } while (0)
extern long long vm_now;	/* x7ui_core.c: the test's frame clock */
extern unsigned long x7_test_statfs_calls;	/* statwrap.c: statfs calls */
#else
#define TRACE(...) do { } while (0)
#endif

/* the places. The test build moves them (X7FILES_* in the environment): the
 * folder the files start in, the top of the tree, the flag a PC raises when
 * it has the drive, and whether the drive counts as mounted. */
#define SHARE_DIR	"/share"
#define TOP_DIR		"/"
#define USB_FLAG	"/run/x7-usb-transfer"

static const char *root_dir = SHARE_DIR;
static const char *top_dir = TOP_DIR;
static const char *usb_flag = USB_FLAG;
static char root_real[PATH_MAX];	/* root_dir, as the system resolves it */
static char top_real[PATH_MAX];

#define MAX_ENTRIES	20000		/* a folder with more shows the first */
#define VIEW_MAX	(256 * 1024)	/* the biggest file View opens */

/* the screen's design (640x480) */
#define PANEL_W		294
#define PANEL_X0	20
#define PANEL_X1	326
#define PANEL_Y		44
#define PANEL_H		352
#define ROW_H		24
#define ROWS		13
#define ROWS_Y		(PANEL_Y + 32)

struct ent {
	char *name;
	off_t size;
	unsigned char dir;	/* a folder, or a link to one */
	unsigned char link;	/* a symbolic link */
	unsigned char up;	/* the ".." row */
	unsigned char marked;
};

struct panel {
	char path[PATH_MAX];	/* a real path */
	struct ent *e;
	int n, sel, top;
	int truncated;
	unsigned long long free_b, total_b;
	int have_space;
};

static struct panel P[2];
static int act;		/* the active panel */
static int unlocked;	/* the PIN was entered in this run */
static int quit;

/* ------------------------------------------------------------- helpers */

static int rtl(void)
{
	return x7ui_rtl();
}

/* a message, and a toast: through here so the test build can trace them */
static int say(const char *title, const char *text, const char *ok)
{
	TRACE("msg %s | %s", title, text);
	return x7ui_msgbox(title, text, ok);
}

static void toast(const char *text, int ms)
{
	TRACE("toast %s", text);
	x7ui_toast(text, ms, 0);
}
/* a box at design x, w wide: where it goes on the screen */
static int rx(int x, int w)
{
	return rtl() ? 640 - x - w : x;
}

static void box(int x, int y, int w, int h, uint16_t c)
{
	x7ui_fill(rx(x, w), y, w, h, c);
}

static void rbox(int x, int y, int w, int h, int r, uint16_t c)
{
	x7ui_round_rect(rx(x, w), y, w, h, r, c);
}

/* text that starts at design x (it ends there in a right-to-left language) */
static void text_start(int x, int top, int size, uint16_t c, const char *s)
{
	int w = x7ui_text_width(size, s);

	x7ui_text(rtl() ? 640 - x - w : x, top, size, c, s);
}

/* text that ends at design x */
static void text_end(int x, int top, int size, uint16_t c, const char *s)
{
	int w = x7ui_text_width(size, s);

	x7ui_text(rtl() ? 640 - x : x - w, top, size, c, s);
}

/* the length of the UTF-8 character that starts at s (1 for a bad byte) */
static int u8len(const unsigned char *s)
{
	int n = *s < 0x80 ? 1 : (*s >> 5) == 6 ? 2 : (*s >> 4) == 14 ? 3 :
		(*s >> 3) == 30 ? 4 : 1;
	int i;

	for (i = 1; i < n; i++)
		if ((s[i] & 0xC0) != 0x80)
			return 1;
	return n;
}

/* the byte offset of every character of s (u8len's idea of a character):
 * offs[0..c], offs[c] = len. offs has room for len + 1. Returns c. */
static size_t char_offsets(const char *s, size_t len, size_t *offs)
{
	size_t i = 0, c = 0;

	while (i < len) {
		size_t k = (size_t)u8len((const unsigned char *)s + i);

		if (i + k > len)
			k = len - i;
		offs[c++] = i;
		i += k;
	}
	offs[c] = len;
	return c;
}

/* s into dst (n bytes, at least 4) in at most px pixels at size: cut at the
 * end with "..." - the longest start, on a character boundary, that fits.
 * A longer start is never narrower, so the answer is found by halving the
 * characters (a name is measured about log2(length) times, not length
 * times: a path of thousands of bytes is drawn on every frame). */
static void fit_end(char *dst, size_t n, int size, int px, const char *s)
{
	size_t len = strlen(s), c, lo, hi, *offs;

	if (len < n && x7ui_text_width(size, s) <= px) {
		memcpy(dst, s, len + 1);
		return;
	}
	offs = malloc((len + 1) * sizeof(*offs));
	if (!offs) {
		/* no memory: what fits the buffer, on a boundary */
		size_t cut = n >= 4 ? n - 4 : 0;

		if (cut > len)
			cut = len;
		while (cut && (((unsigned char)s[cut]) & 0xC0) == 0x80)
			cut--;
		memcpy(dst, s, cut);
		memcpy(dst + cut, "...", 4);
		return;
	}
	c = char_offsets(s, len, offs);
	/* lo characters fit (0: only the dots), hi + 1 or more do not */
	lo = 0;
	hi = c;
	while (lo < hi) {
		size_t mid = lo + (hi - lo + 1) / 2, b = offs[mid];

		if (b + 4 > n) {
			hi = mid - 1;
			continue;
		}
		memcpy(dst, s, b);
		memcpy(dst + b, "...", 4);
		if (x7ui_text_width(size, dst) > px)
			hi = mid - 1;
		else
			lo = mid;
	}
	memcpy(dst, s, offs[lo]);
	memcpy(dst + offs[lo], "...", 4);
	free(offs);
}

/* the same, cut at the start: the end of a path is what matters. The
 * shortest tail that fits is found by halving too. */
static void fit_start(char *dst, size_t n, int size, int px, const char *s)
{
	size_t len = strlen(s), c, lo, hi, *offs;

	if (x7ui_text_width(size, s) <= px && len < n) {
		memcpy(dst, s, len + 1);
		return;
	}
	offs = malloc((len + 1) * sizeof(*offs));
	if (!offs) {
		/* i18n: no */
		snprintf(dst, n, "...");
		return;
	}
	c = char_offsets(s, len, offs);
	/* the tail from character j (1 <= j < c) fits when j >= lo; c: only
	 * the dots (a tail never shorter than one character) */
	lo = 1;
	hi = c;
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;
		int fits = len - offs[mid] + 4 <= n;

		if (fits) {
			/* i18n: no */
			snprintf(dst, n, "...%s", s + offs[mid]);
			fits = x7ui_text_width(size, dst) <= px;
		}
		if (fits)
			hi = mid;
		else
			lo = mid + 1;
	}
	if (lo < c)
		/* i18n: no */
		snprintf(dst, n, "...%s", s + offs[lo]);
	else
		/* i18n: no */
		snprintf(dst, n, "...");
	free(offs);
}

/* a size for people: "812 B", "3.4 MB". The decimal sign follows the
 * language; the units are the same everywhere */
static int comma_lang(void)
{
	/* i18n: no */
	static const char langs[] = " de es fr it pt-BR ru uk cnr vi id ";
	char key[16];

	snprintf(key, sizeof(key), " %s ", x7ui_lang());
	return strstr(langs, key) != NULL;
}
static void fmt_size(char *b, size_t n, unsigned long long v)
{
	/* i18n: no */
	static const char *const unit[] = { "B", "KB", "MB", "GB", "TB" };
	double d = (double)v;
	int u = 0;
	char *p;

	while (d >= 1024.0 && u < 4) {
		d /= 1024.0;
		u++;
	}
	if (u == 0) {
		/* i18n: no */
		snprintf(b, n, "%llu %s", v, unit[0]);
	} else {
		/* i18n: no */
		snprintf(b, n, d < 10 ? "%.1f %s" : "%.0f %s", d, unit[u]);
	}
	if (comma_lang() && (p = strchr(b, '.')))
		*p = ',';
}

/* the exact count with a space between the thousands, for Size */
static void fmt_exact(char *b, size_t n, unsigned long long v)
{
	char tmp[32];
	size_t len, i, o = 0;

	snprintf(tmp, sizeof(tmp), "%llu", v);
	len = strlen(tmp);
	for (i = 0; i < len && o + 2 < n; i++) {
		if (i && (len - i) % 3 == 0)
			b[o++] = ' ';
		b[o++] = tmp[i];
	}
	b[o] = 0;
}

static int join(char *dst, size_t n, const char *dir, const char *name)
{
	int r = snprintf(dst, n, "%s%s%s", dir,
			 !strcmp(dir, "/") ? "" : "/", name);

	return r < 0 || (size_t)r >= n ? -1 : 0;
}

static long long mono_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* TEMPORARY DIAGNOSTICS, kept for the owner's next console run (remove
 * after it): the delete question's timing, in monotonic milliseconds,
 * written to stderr in every build (x7-launch runs the File Manager with
 * its output in last-game.log, the log a bug report collects), so one
 * console run shows where the time between choosing Delete and the
 * question goes. Delete chosen, each check done, and the question drawn
 * (through x7ui_dialog_drawn()). */
static long long dt0;
static int op_timed;		/* op_ok() called for the delete question */

static void dt_mark(const char *what)
{
	long long now = mono_ms();

	if (!dt0)
		dt0 = now;
	fprintf(stderr, "x7-files: delete timing: %s t=%lld ms (+%lld ms)\n",
		what, now, now - dt0);
}

static void delete_drawn(void)
{
	dt_mark("question drawn");
}

/* an error in words: ours, translated, and the system's for the rest */
static const char *err_text(int e)
{
	switch (e) {
	case FO_E_SAME:
		return T("Both are the same file");
	case FO_E_KIND:
		return T("A folder and a file cannot replace each other");
	case FO_E_INTO:
		return T("A folder cannot go into itself");
	case FO_E_OTHER:
		return T("Not a file, folder or link");
	case FO_E_MOUNT:
		return T("Another drive: left alone");
	case FO_E_DEEP:
		return T("The folders are nested too deep");
	case FO_E_SYSFS:
		return T("This is the console's live system, not stored "
			 "files. It cannot be changed, copied or measured "
			 "here.");
	case FO_E_RDONLY:
		return T("This folder is read-only");
	case FO_E_NAME:
	case EINVAL:
		return T("This name cannot be used");
	case ENAMETOOLONG:
		return T("The name is too long");
	case ENOSPC:
		return T("There is no space left");
	case EACCES:
	case EPERM:
		return T("Not permitted");
	case EROFS:
		return T("Read-only");
	case ENOENT:
		return T("Not found");
	case EEXIST:
		return T("Already there");
	case EIO:
		return T("Read or write error");
	default:
		return strerror(e);
	}
}

/* a message with one name and the reason */
static void say_error(const char *name, int e)
{
	char shown[96], text[512];

	fit_end(shown, sizeof(shown), 15, 400, name);
	snprintf(text, sizeof(text), "%s\n%s", shown, err_text(e));
	say(T("Error"), text, NULL);
}

/* ------------------------------------------------------------- the PIN */

/* a wrong try that could not be written to the card (it went read-only, or
 * full) was only counted in memory: a start of this program would give the
 * tries back. From then on this run does not ask for the PIN again */
static int tries_lost;
static int pin_unsaved;		/* the pad closed on such a try */

static void nosave_message(void)
{
	say(T("System files"),
	    T("The security settings cannot be saved, so the PIN is "
	      "not asked here."), NULL);
}

static int pin_wait_s(void *ctx)
{
	(void)ctx;
	return sec_wait_s();
}

static int pin_tries_left(void *ctx)
{
	(void)ctx;
	return sec_tries_left();
}

/* the wheel's enter: security.c checks the digits and counts the try (its
 * five tries and doubling cool-down, unchanged). A match closes the pad
 * with X7UI_OK; a wrong one leaves it up with the tries left / cool-down
 * line under the wheel. A try that could not be written to the card closes
 * the pad at once: the caller says why and does not ask again this run. */
static int pin_verify(void *ctx, const char *digits)
{
	int rc;

	(void)ctx;
	rc = sec_verify_pin(digits);
	if (rc == SEC_OK) {
		unlocked = 1;
		TRACE("unlocked");
		return X7UI_OK;
	}
	if (rc != SEC_WRONG && rc != SEC_WAIT) {
		TRACE("pin error %d", rc);
		return X7UI_CANCEL;
	}
	if (!sec_tries_saved()) {
		tries_lost = 1;
		pin_unsaved = 1;
		TRACE("tries lost");
		return X7UI_CANCEL;
	}
	if (rc == SEC_WAIT)
		TRACE("pin wait %d", sec_wait_s());
	else
		TRACE("pin wrong tries %d", sec_tries_left());
	return X7UI_PIN_WRONG;
}

/* The PIN, once per run: 1 when this run may go outside /share. With no PIN
 * set it never may (and says how to change that); a security file that could
 * not be read counts as a PIN that cannot be checked. The wheel is the
 * frontend's (x7ui_pinpad): the cool-down ticks on it while it runs. */
static int unlock(void)
{
	int len, ndig, r;

	if (unlocked)
		return 1;
	if (sec_unreadable()) {
		say(T("System files"),
			    T("Security settings could not be read"), NULL);
		return 0;
	}
	if (!sec_pin_set()) {
		say(T("System files"),
			    T("Set a PIN in Settings to open X7 Game's own files."),
			    NULL);
		return 0;
	}
	/* a security or playtime file that is damaged, or a /boot that did
	 * not mount: a wrong try cannot be written, so a start of this
	 * program would give the five tries back each time. Not asked then
	 * (closed, as without a PIN) */
	if (tries_lost || !sec_tries_saved()) {
		nosave_message();
		return 0;
	}
	/* the wheel's slots: the PIN's own length as the file says; when
	 * the file does not say (a damaged or missing pin_len line) the
	 * pad asks 4, 5 or 6 first, so a 6-digit PIN is not locked out by
	 * a guess of 4 */
	len = sec_pin_len();
	ndig = !sec_pin_len_known() || len < SEC_PIN_MIN ||
	       len > SEC_PIN_MAX ? 0 : len;
	pin_unsaved = 0;
	r = x7ui_pinpad(T("Enter PIN"), ndig, pin_verify, pin_wait_s,
			pin_tries_left, NULL);
	if (r == X7UI_OK)
		return 1;
	if (tries_lost && pin_unsaved) {
		pin_unsaved = 0;
		nosave_message();
	}
	return 0;
}

static int usb_busy(void)
{
	return access(usb_flag, F_OK) == 0;
}

static void usb_message(void)
{
	say(T("File Manager"),
		    T("A computer is using the card. Eject it there first."),
		    NULL);
}

static void system_message(void)
{
	say(T("System files"), err_text(FO_E_SYSFS), NULL);
}

/* may the operation start: both folders allowed (the PIN outside /share),
 * neither is the console's running system (/proc, /sys, /dev, /run: no
 * writes there, nothing copied or measured from there), no PC on the card
 * while it would write inside /share, and a write to the boot partition
 * only after a second, plain warning. a is the folder the names are in,
 * b the folder it goes to (or NULL); a_wr and b_wr say what is done to
 * each. */
static int op_ok(const char *a, int a_wr, const char *b, int b_wr,
		 const char **names, int n)
{
	const char *ps[2] = { a, b };
	int wr[2] = { a_wr, b_wr };
	int i, in_share = 0, boot_write = 0;

	for (i = 0; i < 2; i++) {
		char real[PATH_MAX];
		int kind, ro = 0;

		if (!ps[i])
			continue;
		if (!realpath(ps[i], real)) {
			say_error(ps[i], errno);
			return 0;
		}
		if (fo_within(root_dir, real, NULL, 0) == 1)
			in_share = 1;
		else if (!unlock())
			return 0;
		if (op_timed)
			dt_mark("path/PIN check");
		/* the mount table once for the kind and the read-only flags
		 * (the mount's ro option and the superblock's) */
		kind = fo_fs_kind_ro(real, wr[i] ? &ro : NULL);
		if (op_timed)
			dt_mark("kind/read-only check");
		if (kind == FO_FS_SYSTEM) {
			system_message();
			return 0;
		}
		/* a read-only file system (the root): said once, here, and
		 * not once for every file the operation would fail on */
		if (wr[i] && ro) {
			TRACE("readonly %s", real);
			say(T("File Manager"), err_text(FO_E_RDONLY), NULL);
			return 0;
		}
		if (kind == FO_FS_BOOT && wr[i])
			boot_write = 1;
	}
	/* a folder that is a mount point of the running system, inside a
	 * folder that is not (/run, in /): looked at together, the mount
	 * table read for the folder and for a mount point, never once per
	 * name */
	if (n > 0 && names && fo_fs_kind_names(a, names, n) == FO_FS_SYSTEM) {
		system_message();
		return 0;
	}
	if (op_timed)
		dt_mark("system-mount check");
	if ((a_wr || b_wr) && in_share && usb_busy()) {
		usb_message();
		return 0;
	}
	if (op_timed)
		dt_mark("USB check");
	if (boot_write)
		TRACE("bootwarn");
	if (boot_write &&
	    x7ui_yesno(T("System files"),
		       T("These files start the console. If you change them, "
			 "it might not start any more. Go on?"),
		       NULL, NULL, 1) != X7UI_OK)
		return 0;
	if (op_timed && boot_write)
		dt_mark("boot warning");
	return 1;
}

/* ------------------------------------------------------------ a folder */

static int ent_cmp(const void *pa, const void *pb)
{
	const struct ent *a = pa, *b = pb;
	int c;

	if (a->up != b->up)
		return a->up ? -1 : 1;
	if (a->dir != b->dir)
		return a->dir ? -1 : 1;
	c = strcasecmp(a->name, b->name);
	return c ? c : strcmp(a->name, b->name);
}

static void panel_free(struct panel *p)
{
	int i;

	for (i = 0; i < p->n; i++)
		free(p->e[i].name);
	free(p->e);
	p->e = NULL;
	p->n = 0;
}

/* ".." is listed unless it would lead nowhere: at the top of the tree, or at
 * /share with no PIN to open what is above it */
static int up_listed(const char *path)
{
	if (!strcmp(path, top_real))
		return 0;
	if (!strcmp(path, root_real) && !unlocked && !sec_pin_set())
		return 0;
	return 1;
}

/* Read path into p, keeping the highlight on keep when it is still there.
 * 0, or an errno (p is left as it was). */
static int panel_read(struct panel *p, const char *path, const char *keep)
{
	struct panel np;
	DIR *d;
	struct dirent *de;
	struct statvfs sv;
	int cap = 64, i;

	memset(&np, 0, sizeof(np));
	d = opendir(path);
	if (!d)
		return errno;
	snprintf(np.path, sizeof(np.path), "%s", path);
	np.e = calloc((size_t)cap, sizeof(*np.e));
	if (!np.e) {
		closedir(d);
		return ENOMEM;
	}
	if (up_listed(path)) {
		np.e[0].name = strdup("..");
		np.e[0].up = np.e[0].dir = 1;
		np.n = 1;
	}
	while ((de = readdir(d))) {
		struct stat sb, tb;
		struct ent *e;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (np.n >= MAX_ENTRIES) {
			np.truncated = 1;
			break;
		}
		if (np.n == cap) {
			struct ent *g = realloc(np.e,
					(size_t)cap * 2 * sizeof(*np.e));

			if (!g)
				break;
			memset(g + cap, 0, (size_t)cap * sizeof(*g));
			np.e = g;
			cap *= 2;
		}
		e = &np.e[np.n];
		if (fstatat(dirfd(d), de->d_name, &sb, AT_SYMLINK_NOFOLLOW)) {
			memset(&sb, 0, sizeof(sb));
		}
		e->name = strdup(de->d_name);
		if (!e->name)
			break;
		e->size = sb.st_size;
		if (S_ISLNK(sb.st_mode)) {
			e->link = 1;
			/* a link to a folder is a place to go to */
			if (!fstatat(dirfd(d), de->d_name, &tb, 0) &&
			    S_ISDIR(tb.st_mode))
				e->dir = 1;
		} else if (S_ISDIR(sb.st_mode)) {
			e->dir = 1;
		}
		np.n++;
	}
	closedir(d);
	qsort(np.e, (size_t)np.n, sizeof(*np.e), ent_cmp);
	np.sel = 0;
	if (keep)
		for (i = 0; i < np.n; i++)
			if (!strcmp(np.e[i].name, keep)) {
				np.sel = i;
				break;
			}
	if (!keep && np.n > 1 && np.e[0].up)
		np.sel = 0;
	if (!statvfs(path, &sv)) {
		np.have_space = 1;
		np.free_b = (unsigned long long)sv.f_bavail * sv.f_frsize;
		np.total_b = (unsigned long long)sv.f_blocks * sv.f_frsize;
	}
	panel_free(p);
	*p = np;
	TRACE("panel %d %s", (int)(p - P), np.path);
	return 0;
}

static void panel_scroll(struct panel *p)
{
	if (p->sel < p->top)
		p->top = p->sel;
	if (p->sel >= p->top + ROWS)
		p->top = p->sel - ROWS + 1;
	if (p->top > p->n - ROWS)
		p->top = p->n - ROWS;
	if (p->top < 0)
		p->top = 0;
}

/* Go to the folder at cand (a path): 1 when the panel moved. Outside /share
 * (by the resolved path) that needs the PIN. */
static int panel_goto(struct panel *p, const char *cand, const char *keep)
{
	char real[PATH_MAX];
	int e;

	if (!realpath(cand, real)) {
		say_error(cand, errno);
		return 0;
	}
	if (fo_within(root_dir, real, NULL, 0) != 1 && !unlock())
		return 0;
	e = panel_read(p, real, keep);
	if (e) {
		say_error(real, e);
		return 0;
	}
	panel_scroll(p);
	if (p->truncated) {
		char t[80];

		snprintf(t, sizeof(t), T("Only the first %d are shown"),
			 MAX_ENTRIES);
		toast(t, 2500);
	}
	return 1;
}

/* the folder above path: its name is kept as the highlight */
static int panel_up(struct panel *p)
{
	char parent[PATH_MAX], keep[NAME_MAX + 1];
	char *slash;

	if (!strcmp(p->path, top_real))
		return 0;
	snprintf(parent, sizeof(parent), "%s", p->path);
	slash = strrchr(parent, '/');
	if (!slash)
		return 0;
	snprintf(keep, sizeof(keep), "%s", slash + 1);
	if (slash == parent)
		parent[1] = 0;
	else
		*slash = 0;
	return panel_goto(p, parent, keep);
}

/* both panels again from the disk, the highlights where they were */
static void reread_all(void)
{
	int i;

#ifdef X7_HEADLESS
	{
		/* the test's card taken out in the middle of an operation */
		const char *gone = getenv("X7FILES_VANISH");
		char to[PATH_MAX];

		if (gone) {
			snprintf(to, sizeof(to), "%s.gone", gone);
			if (rename(gone, to))
				TRACE("vanish failed");
		}
	}
#endif
	for (i = 0; i < 2; i++) {
		char keep[NAME_MAX + 1] = "";
		struct panel *p = &P[i];
		int e;

		if (p->n && p->sel < p->n)
			snprintf(keep, sizeof(keep), "%s", p->e[p->sel].name);
		e = panel_read(p, p->path, keep[0] ? keep : NULL);
		if (e) {
			/* the folder is gone: the nearest one above it */
			char up[PATH_MAX];

			memcpy(up, p->path, sizeof(up));
			while (e && strcmp(up, top_real)) {
				char *s = strrchr(up, '/');

				if (!s)
					break;
				/* never above /share on this way: that is
				 * the PIN's to open (a card taken out in the
				 * middle of a copy must not show "/") */
				if (!unlocked && !strcmp(up, root_real))
					break;
				if (s == up)
					up[1] = 0;
				else
					*s = 0;
				e = panel_read(p, up, NULL);
			}
		}
		panel_scroll(p);
	}
}

static int marked_count(const struct panel *p)
{
	int i, n = 0;

	for (i = 0; i < p->n; i++)
		n += p->e[i].marked;
	return n;
}

/* ------------------------------------------------------------- drawing */

/* a folder or a file, 16 wide, from round rects */
static void glyph(int x, int y, int dir, int link, uint16_t c, uint16_t bg)
{
	if (dir) {
		rbox(x, y + 1, 7, 5, 2, c);	/* the tab */
		rbox(x, y + 3, 16, 12, 3, c);
	} else {
		rbox(x + 2, y, 12, 15, 2, c);
		/* the text lines on the page */
		box(x + 5, y + 4, 6, 1, bg);
		box(x + 5, y + 7, 6, 1, bg);
		box(x + 5, y + 10, 4, 1, bg);
	}
	if (link) {
		box(x + 9, y + 9, 7, 6, bg);
		box(x + 10, y + 10, 5, 4, x7ui_color(X7UI_C_ACCENT));
	}
}

static void draw_panel(int i)
{
	struct panel *p = &P[i];
	int x0 = i ? PANEL_X1 : PANEL_X0;
	int on = i == act, r, n;
	uint16_t panel_bg = x7ui_color(X7UI_C_PANEL);
	uint16_t ink = on ? x7ui_color(X7UI_C_INK) : x7ui_color(X7UI_C_INK2);
	uint16_t acc = x7ui_color(X7UI_C_ACCENT);
	char line[PATH_MAX + 8];

	rbox(x0, PANEL_Y, PANEL_W, PANEL_H, 12,
	     on ? x7ui_color(X7UI_C_FILL) : x7ui_color(X7UI_C_BORDER));
	rbox(x0 + 2, PANEL_Y + 2, PANEL_W - 4, PANEL_H - 4, 10, panel_bg);
	fit_start(line, sizeof(line), 12, PANEL_W - 28, p->path);
	text_start(x0 + 14, PANEL_Y + 9, 12, on ? x7ui_color(X7UI_C_INK) :
		   x7ui_color(X7UI_C_INK3), line);
	box(x0 + 12, PANEL_Y + 28, PANEL_W - 24, 1, x7ui_color(X7UI_C_BORDER));
	n = p->n - p->top < ROWS ? p->n - p->top : ROWS;
	for (r = 0; r < n; r++) {
		struct ent *e = &p->e[p->top + r];
		int y = ROWS_Y + r * ROW_H, sel = p->top + r == p->sel;
		uint16_t col = e->marked ? acc : ink;
		char sz[24] = "", nm[NAME_MAX + 8], shown[NAME_MAX + 8];
		int szw = 0, maxw;

		if (sel)
			rbox(x0 + 6, y, PANEL_W - 12, ROW_H - 2, 8,
			     on ? x7ui_color(X7UI_C_SEL) :
			     x7ui_color(X7UI_C_SURFACE));
		if (e->marked)
			box(x0 + 7, y + 4, 4, ROW_H - 10,
			    x7ui_color(X7UI_C_FILL));
		glyph(x0 + 16, y + 3, e->dir, e->link,
		      e->marked || e->dir ? acc : ink,
		      sel && on ? x7ui_color(X7UI_C_SEL) : panel_bg);
		if (!e->dir) {
			fmt_size(sz, sizeof(sz), (unsigned long long)e->size);
			szw = x7ui_text_width(12, sz) + 8;
		}
		snprintf(nm, sizeof(nm), "%s", e->name);
		maxw = PANEL_W - 16 - 34 - 14 - szw - 10;
		fit_end(shown, sizeof(shown), 15, maxw, nm);
		text_start(x0 + 40, y + 3, 15, col, shown);
		if (sz[0])
			text_end(x0 + PANEL_W - 16, y + 6, 12, on ? col :
				 x7ui_color(X7UI_C_INK3), sz);
	}
	/* where the window is in a long list */
	if (p->n > ROWS) {
		int th = ROWS * ROW_H * ROWS / p->n;
		int ty = ROWS_Y + (ROWS * ROW_H - th) * p->top / (p->n - ROWS);

		box(x0 + PANEL_W - 8, ROWS_Y, 3, ROWS * ROW_H,
		    x7ui_color(X7UI_C_SURFACE));
		box(x0 + PANEL_W - 8, ty, 3, th < 8 ? 8 : th,
		    x7ui_color(X7UI_C_INK3));
	}
}

static void draw_all(void)
{
	static const char *const hl[] = { "A", "B", "X", "Y", "SELECT" };
	static const char *const hn[] = { N_("OPEN"), N_("BACK"),
					  N_("ACTIONS"), N_("MENU"),
					  N_("MARK") };
	struct panel *p = &P[act];
	char t[96], sz[32];
	int m;

	x7ui_fill(0, 0, 640, 480, x7ui_color(X7UI_C_BG));
	text_start(24, 10, 20, x7ui_color(X7UI_C_INK), T("File Manager"));
	draw_panel(1 - act);
	draw_panel(act);
	if (p->have_space) {
		fmt_size(sz, sizeof(sz), p->free_b);
		snprintf(t, sizeof(t), "%s: %s", T("Free"), sz);
		text_start(24, PANEL_Y + PANEL_H + 8, 15,
			   x7ui_color(X7UI_C_INK2), t);
	}
	m = marked_count(p);
	if (m) {
		snprintf(t, sizeof(t), T("Marked: %d"), m);
		text_end(616, PANEL_Y + PANEL_H + 8, 15,
			 x7ui_color(X7UI_C_ACCENT), t);
	}
	x7ui_hints(hl, hn, 5);
}

/* --------------------------------------------------------- what is asked */

/* the shared state of one copy, move, delete or size run */
struct run {
	const char *title;
	long long last_ms;
	int cancelled;
	int all;		/* -1 none yet, else FO_REPLACE / FO_SKIP for all */
};

static int h_progress(void *ctx, const char *name, unsigned long long done,
		      unsigned long long total)
{
	struct run *r = ctx;
	long long now;

	if (x7ui_stopped())
		return 1;
	now = mono_ms();
	if (now - r->last_ms >= 80 || r->last_ms == 0) {
		char shown[160];
		int v = -1;

		fit_end(shown, sizeof(shown), 15, 440, name ? name : "");
		if (total)
			v = (int)(done > total ? 1000 :
				  (unsigned long long)(done * 1000 / total));
		x7ui_progress(r->title, shown, v, 1000);
		r->last_ms = now ? now : 1;
	}
	/* B is looked at on every step, not only when the bar is redrawn:
	 * a quick delete or copy stops at once */
	if (!r->cancelled && x7ui_progress_cancelled())
		r->cancelled = 1;
	return r->cancelled;
}

static int h_exists(void *ctx, const char *path, int is_dir)
{
	struct run *r = ctx;
	char title[160], shown[96];
	const char *items[5];
	int n = 0, ch = 0, rc;
	enum { A_REPLACE, A_SKIP, A_CANCEL, A_REPLACE_ALL, A_SKIP_ALL };
	int act_of[5];

	if (r->all >= 0)
		return r->all;
	if (x7ui_stopped())
		return FO_CANCEL;
	TRACE("exists %s %d", path, is_dir);
	fit_end(shown, sizeof(shown), 20, 380, path);
	if (is_dir)
		snprintf(title, sizeof(title), T("%s is a folder there already"),
			 shown);
	else
		snprintf(title, sizeof(title), T("%s is there already"), shown);
	items[n] = is_dir ? T("Merge") : T("Overwrite");
	act_of[n++] = A_REPLACE;
	items[n] = T("Skip");
	act_of[n++] = A_SKIP;
	items[n] = T("Cancel");
	act_of[n++] = A_CANCEL;
	if (!is_dir) {
		items[n] = T("Overwrite all");
		act_of[n++] = A_REPLACE_ALL;
		items[n] = T("Skip all");
		act_of[n++] = A_SKIP_ALL;
	}
	rc = x7ui_menu(title, items, n, &ch);
	if (rc != X7UI_OK)
		return FO_CANCEL;
	switch (act_of[ch]) {
	case A_REPLACE:
		return FO_REPLACE;
	case A_SKIP:
		return FO_SKIP;
	case A_REPLACE_ALL:
		r->all = FO_REPLACE;
		return FO_REPLACE;
	case A_SKIP_ALL:
		r->all = FO_SKIP;
		return FO_SKIP;
	default:
		return FO_CANCEL;
	}
}

static int h_error(void *ctx, const char *path, int err)
{
	char shown[96], text[400];

	(void)ctx;
	if (x7ui_stopped())
		return FO_CANCEL;
	TRACE("error %s %d", path, err);
	fit_end(shown, sizeof(shown), 15, 400, path);
	snprintf(text, sizeof(text), "%s\n%s", shown, err_text(err));
	return x7ui_yesno(T("Error"), text, T("Skip"), T("Cancel"), 0) ==
	       X7UI_OK ? FO_SKIP : FO_CANCEL;
}

/* the names the action is for: the marked ones, else the highlighted one
 * (not ".."). Pointers into the panel; returns how many. */
static int targets(struct panel *p, const char **names, int max)
{
	int i, n = 0;

	for (i = 0; i < p->n && n < max; i++)
		if (p->e[i].marked && !p->e[i].up)
			names[n++] = p->e[i].name;
	if (!n && p->n && !p->e[p->sel].up)
		names[n++] = p->e[p->sel].name;
	return n;
}

static void summary(int res, const struct fo_stats *st)
{
	if (res == FO_CANCELLED)
		toast(T("Cancelled"), 1500);
	else if (res == FO_PARTLY || st->skipped || st->errors)
		toast(T("Done, but not everything"), 2500);
	else if (st->other_fs)
		toast(T("Done: other drives were left alone"), 2500);
	else
		toast(T("Done"), 1200);
}

static void copy_or_move(int move)
{
	struct panel *s = &P[act], *d = &P[1 - act];
	const char **names;
	int n, i, res = FO_DONE;
	struct run run = { NULL, 0, 0, -1 };
	struct fo_hooks h = { h_progress, h_exists, h_error, &run };
	struct fo_stats st, all;

	run.title = move ? T("Moving") : T("Copying");
	names = calloc((size_t)s->n + 1, sizeof(*names));
	if (!names)
		return;
	n = targets(s, names, s->n);
	if (!n) {
		toast(T("Nothing to do"), 1500);
		free(names);
		return;
	}
	if (!strcmp(s->path, d->path)) {
		say(T("File Manager"),
			    T("Both panels show the same folder."), NULL);
		free(names);
		return;
	}
	if (!op_ok(s->path, move, d->path, 1, names, n)) {
		free(names);
		return;
	}
	memset(&all, 0, sizeof(all));
	/* one destination for all the names: it is looked at for a dead
	 * copy's leftovers once, not once for every name */
	fo_batch(1);
	for (i = 0; i < n && res != FO_CANCELLED; i++) {
		int r;

		memset(&st, 0, sizeof(st));
		r = move ? fo_move(s->path, names[i], d->path, &h, &st) :
			   fo_copy(s->path, names[i], d->path, &h, &st);
		if (r > res)
			res = r;
		all.skipped += st.skipped;
		all.errors += st.errors;
		all.other_fs += st.other_fs;
	}
	fo_batch(0);
	TRACE("clean-scans %d", fo_clean_scans());
	free(names);
	reread_all();
	summary(res, &all);
}

static void do_delete(void)
{
	struct panel *s = &P[act];
	const char **names;
	int n, i, res = FO_DONE, any_dir = 0, ok, ans;
	struct run run = { NULL, 0, 0, -1 };
	struct fo_hooks h = { h_progress, h_exists, h_error, &run };
	struct fo_stats st, all;
	char text[600], shown[96], list[300] = "";

	dt0 = 0;
	dt_mark("chosen");
	run.title = T("Deleting");
	names = calloc((size_t)s->n + 1, sizeof(*names));
	if (!names)
		return;
	n = targets(s, names, s->n);
	dt_mark("targets");
	if (!n) {
		toast(T("Nothing to do"), 1500);
		free(names);
		return;
	}
	TRACE("delete %d frame %lld statfs %lu", n, vm_now,
	      x7_test_statfs_calls);
	op_timed = 1;
	ok = op_ok(s->path, 1, NULL, 0, names, n);
	op_timed = 0;
	dt_mark("checks done");
	if (!ok) {
		free(names);
		return;
	}
	for (i = 0; i < s->n; i++)
		if (s->e[i].dir && !s->e[i].link && !s->e[i].up &&
		    (s->e[i].marked || (n == 1 && !strcmp(s->e[i].name,
							  names[0]))))
			any_dir = 1;
	if (n == 1) {
		fit_end(shown, sizeof(shown), 15, 380, names[0]);
		snprintf(text, sizeof(text), T("Delete %s?"), shown);
	} else {
		snprintf(text, sizeof(text),
			 T("Delete the marked items (%d)?"), n);
		for (i = 0; i < n && i < 3; i++) {
			char one[40];

			fit_end(one, sizeof(one), 15, 130, names[i]);
			snprintf(list + strlen(list), sizeof(list) -
				 strlen(list), "%s%s", i ? ", " : "", one);
		}
		if (n > 3)
			snprintf(list + strlen(list), sizeof(list) -
				 /* i18n: no */
				 strlen(list), ", ...");
		snprintf(text + strlen(text), sizeof(text) - strlen(text),
			 "\n%s", list);
	}
	if (any_dir)
		snprintf(text + strlen(text), sizeof(text) - strlen(text),
			 "\n%s", T("A folder goes with everything in it."));
	TRACE("ask delete %d mount-scans %d frame %lld statfs %lu", n,
	      fo_mount_scans(), vm_now, x7_test_statfs_calls);
	x7ui_dialog_drawn(delete_drawn);
	ans = x7ui_yesno(T("Delete"), text, NULL, NULL, 1);
	x7ui_dialog_drawn(NULL);
	if (ans != X7UI_OK) {
		free(names);
		return;
	}
	memset(&all, 0, sizeof(all));
	for (i = 0; i < n && res != FO_CANCELLED; i++) {
		int r;

		memset(&st, 0, sizeof(st));
		r = fo_delete(s->path, names[i], &h, &st);
		if (r > res)
			res = r;
		all.skipped += st.skipped;
		all.errors += st.errors;
		all.other_fs += st.other_fs;
	}
	free(names);
	reread_all();
	summary(res, &all);
}

static void do_size(void)
{
	struct panel *s = &P[act];
	const char **names;
	int n, i, res = FO_DONE;
	struct run run = { NULL, 0, 0, -1 };
	struct fo_hooks h = { h_progress, NULL, h_error, &run };
	struct fo_stats st, all;
	char text[400], a[32], b[32], c[40];

	run.title = T("Size");
	names = calloc((size_t)s->n + 1, sizeof(*names));
	if (!names)
		return;
	n = targets(s, names, s->n);
	if (!n) {
		toast(T("Nothing to do"), 1500);
		free(names);
		return;
	}
	if (!op_ok(s->path, 0, NULL, 0, names, n)) {
		free(names);
		return;
	}
	memset(&all, 0, sizeof(all));
	for (i = 0; i < n && res != FO_CANCELLED; i++) {
		int r;

		memset(&st, 0, sizeof(st));
		r = fo_size(s->path, names[i], &st, &h);
		if (r > res)
			res = r;
		all.bytes += st.bytes;
		all.used += st.used;
		all.files += st.files;
		all.dirs += st.dirs;
		all.links += st.links;
		all.other_fs += st.other_fs;
	}
	free(names);
	if (res == FO_CANCELLED) {
		toast(T("Cancelled"), 1500);
		return;
	}
	fmt_size(a, sizeof(a), all.bytes);
	fmt_exact(c, sizeof(c), all.bytes);
	fmt_size(b, sizeof(b), all.used);
	snprintf(text, sizeof(text), "%s: %s (%s B)\n%s: %s\n%s: %u\n%s: %u",
		 T("Size"), a, c, T("On disk"), b, T("Files"), all.files,
		 T("Folders"), all.dirs);
	if (all.other_fs)
		snprintf(text + strlen(text), sizeof(text) - strlen(text),
			 "\n%s", T("Other drives were not counted."));
	x7ui_text_view(T("Size"), text);
}

static void do_rename(void)
{
	struct panel *s = &P[act];
	struct ent *e;
	char name[NAME_MAX + 2], keep[NAME_MAX + 2];
	int why = 0, r;

	if (!s->n || s->e[s->sel].up) {
		toast(T("Nothing to do"), 1500);
		return;
	}
	e = &s->e[s->sel];
	{
		const char *one = e->name;

		if (!op_ok(s->path, 1, NULL, 0, &one, 1))
			return;
	}
	snprintf(name, sizeof(name), "%s", e->name);
	r = x7ui_input(T("Rename"), NULL, name, sizeof(name), 1, NAME_MAX, 0);
	if (r != X7UI_OK || !strcmp(name, e->name))
		return;
	if (!fo_name_ok(name, &why)) {
		say_error(name, why);
		return;
	}
	snprintf(keep, sizeof(keep), "%s", name);
	r = fo_rename(s->path, e->name, name);
	if (r == EEXIST) {
		char t[NAME_MAX + 64], shown[96];

		fit_end(shown, sizeof(shown), 15, 380, name);
		snprintf(t, sizeof(t), T("%s is there already"), shown);
		say(T("Rename"), t, NULL);
		return;
	}
	if (r) {
		say_error(e->name, r);
		return;
	}
	/* the highlight follows the new name */
	if (s->sel < s->n) {
		free(s->e[s->sel].name);
		s->e[s->sel].name = strdup(keep);
	}
	reread_all();
	{
		int i;

		for (i = 0; i < s->n; i++)
			if (!strcmp(s->e[i].name, keep)) {
				s->sel = i;
				break;
			}
		panel_scroll(s);
	}
}

static void do_mkdir(void)
{
	struct panel *s = &P[act];
	char name[NAME_MAX + 2];
	int why = 0, r, i;

	if (!op_ok(s->path, 1, NULL, 0, NULL, 0))
		return;
	name[0] = 0;
	r = x7ui_input(T("New folder"), NULL, name, sizeof(name), 1, NAME_MAX,
		       0);
	if (r != X7UI_OK)
		return;
	if (!fo_name_ok(name, &why)) {
		say_error(name, why);
		return;
	}
	r = fo_mkdir(s->path, name);
	if (r == EEXIST) {
		char t[NAME_MAX + 64], shown[96];

		fit_end(shown, sizeof(shown), 15, 380, name);
		snprintf(t, sizeof(t), T("%s is there already"), shown);
		say(T("New folder"), t, NULL);
		return;
	}
	if (r) {
		say_error(name, r);
		return;
	}
	for (i = 0; i < 2; i++) {
		char keep[NAME_MAX + 2] = "";

		if (i != act && P[i].n && P[i].sel < P[i].n)
			snprintf(keep, sizeof(keep), "%s", P[i].e[P[i].sel].name);
		else if (i == act)
			snprintf(keep, sizeof(keep), "%s", name);
		panel_read(&P[i], P[i].path, keep[0] ? keep : NULL);
		panel_scroll(&P[i]);
	}
}

static void mark_all(int on)
{
	struct panel *p = &P[act];
	int i;

	for (i = 0; i < p->n; i++)
		p->e[i].marked = p->e[i].up ? 0 : (unsigned char)on;
}

static void disk_info(void)
{
	struct panel *p = &P[act];
	struct statvfs sv;
	char text[300], a[32], b[32], c[32];

	if (statvfs(p->path, &sv)) {
		say_error(p->path, errno);
		return;
	}
	fmt_size(a, sizeof(a), (unsigned long long)sv.f_blocks * sv.f_frsize);
	fmt_size(b, sizeof(b), ((unsigned long long)sv.f_blocks -
				(unsigned long long)sv.f_bfree) * sv.f_frsize);
	fmt_size(c, sizeof(c), (unsigned long long)sv.f_bavail * sv.f_frsize);
	snprintf(text, sizeof(text), "%s: %s\n%s: %s\n%s: %s", T("Total"), a,
		 T("Used"), b, T("Free"), c);
	x7ui_text_view(T("Disk info"), text);
}

/* ------------------------------------------------------- a file's menu */

/* a text for the viewer: no NUL, the control characters out, bytes that
 * are not UTF-8 shown as "?". 0 when it is not text. */
static int clean_text(char *s, size_t n)
{
	size_t i = 0, o = 0, bad = 0;

	while (i < n) {
		unsigned char c = (unsigned char)s[i];

		if (c == 0)
			return 0;
		if (c == '\r') {
			i++;
			continue;
		}
		if (c < 32 && c != '\n' && c != '\t') {
			bad++;
			i++;
			continue;
		}
		if (c >= 0x80) {
			int k = u8len((const unsigned char *)s + i);

			if (k == 1 || i + (size_t)k > n) {
				s[o++] = '?';
				bad++;
				i++;
				continue;
			}
			memmove(s + o, s + i, (size_t)k);
			o += (size_t)k;
			i += (size_t)k;
			continue;
		}
		s[o++] = (char)c;
		i++;
	}
	s[o] = 0;
	/* more than a few percent of junk: a binary file */
	return bad * 20 <= (o ? o : 1);
}

static void view_file(const char *name)
{
	struct panel *p = &P[act];
	char path[PATH_MAX], real[PATH_MAX];
	struct stat sb, pre;
	char *buf;
	ssize_t got;
	int fd;

	if (join(path, sizeof(path), p->path, name) ||
	    !realpath(path, real)) {
		say_error(name, errno ? errno : ENAMETOOLONG);
		return;
	}
	/* a link in /share to a file outside it: the PIN's business */
	if (fo_within(root_dir, real, NULL, 0) != 1 && !unlock())
		return;
	/* look before opening: opening a device node or a pipe can do
	 * something (a tape rewinds, a pipe's other end is told). Only a
	 * regular file is ever opened */
	if (lstat(real, &pre)) {
		say_error(name, errno);
		return;
	}
	if (!S_ISREG(pre.st_mode)) {
		say(T("File Manager"), T("This is not a text file"), NULL);
		return;
	}
	fd = open(real, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK |
		  O_NOCTTY);
	if (fd < 0) {
		say_error(name, errno);
		return;
	}
	/* and the same file that was looked at (a name swapped for a link or
	 * a device in between is refused) */
	if (fstat(fd, &sb) || !S_ISREG(sb.st_mode) ||
	    sb.st_dev != pre.st_dev || sb.st_ino != pre.st_ino) {
		close(fd);
		say(T("File Manager"), T("This is not a text file"),
			    NULL);
		return;
	}
	if (sb.st_size > VIEW_MAX) {
		close(fd);
		say(T("File Manager"),
			    T("This file is too big to view"), NULL);
		return;
	}
	buf = malloc((size_t)sb.st_size + 2);
	if (!buf) {
		close(fd);
		say_error(name, ENOMEM);
		return;
	}
	got = read(fd, buf, (size_t)sb.st_size + 1);
	close(fd);
	if (got < 0) {
		say_error(name, errno);
		free(buf);
		return;
	}
	if (got > VIEW_MAX) {
		free(buf);
		say(T("File Manager"),
			    T("This file is too big to view"), NULL);
		return;
	}
	if (!clean_text(buf, (size_t)got)) {
		free(buf);
		say(T("File Manager"), T("This is not a text file"),
			    NULL);
		return;
	}
	if (!got)
		toast(T("The file is empty"), 1500);
	else
		x7ui_text_view(name, buf);
	free(buf);
}

static void details(const char *name)
{
	struct panel *p = &P[act];
	char path[PATH_MAX], text[512], sz[32], ex[40], when[64], perm[16];
	struct stat sb;
	struct tm tm;
	time_t t;
	static const char rwx[] = "rwxrwxrwx";
	int i;

	if (join(path, sizeof(path), p->path, name) || lstat(path, &sb)) {
		say_error(name, errno ? errno : ENAMETOOLONG);
		return;
	}
	t = sb.st_mtime;
	if (!localtime_r(&t, &tm))
		memset(&tm, 0, sizeof(tm));
	snprintf(when, sizeof(when), "%04d-%02d-%02d %02d:%02d",
		 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
		 tm.tm_min);
	for (i = 0; i < 9; i++)
		perm[i] = sb.st_mode & (1u << (8 - i)) ? rwx[i] : '-';
	perm[9] = 0;
	fmt_size(sz, sizeof(sz), (unsigned long long)sb.st_size);
	fmt_exact(ex, sizeof(ex), (unsigned long long)sb.st_size);
	snprintf(text, sizeof(text), "%s: %s (%s B)\n%s: %s\n%s: %s (%04o)\n"
		 "%s: %u:%u", T("Size"), sz, ex, T("Modified"), when,
		 T("Permissions"), perm, (unsigned)(sb.st_mode & 07777),
		 T("Owner"), (unsigned)sb.st_uid, (unsigned)sb.st_gid);
	x7ui_text_view(name, text);
}

static void file_menu(const char *name)
{
	const char *items[2];
	char shown[96];
	int ch = 0;

	items[0] = T("View");
	items[1] = T("Details");
	fit_end(shown, sizeof(shown), 20, 380, name);
	if (x7ui_menu(shown, items, 2, &ch) != X7UI_OK)
		return;
	if (ch == 0)
		view_file(name);
	else
		details(name);
}

/* ------------------------------------------------------------- the keys */

static void actions_menu(void)
{
	const char *items[5];
	int ch = 0, n = 0, which[5], one;
	struct panel *p = &P[act];

	one = p->n && !p->e[p->sel].up && marked_count(p) <= 1;
	items[n] = T("Copy to the other panel");
	which[n++] = 0;
	items[n] = T("Move to the other panel");
	which[n++] = 1;
	if (one) {
		items[n] = T("Rename");
		which[n++] = 2;
	}
	items[n] = T("Delete");
	which[n++] = 3;
	items[n] = T("Size");
	which[n++] = 4;
	if (x7ui_menu(T("Actions"), items, n, &ch) != X7UI_OK)
		return;
	switch (which[ch]) {
	case 0:
		copy_or_move(0);
		break;
	case 1:
		copy_or_move(1);
		break;
	case 2:
		/* with one marked item the marked one is the one renamed */
		if (marked_count(p) == 1) {
			int i;

			for (i = 0; i < p->n; i++)
				if (p->e[i].marked) {
					p->sel = i;
					break;
				}
		}
		do_rename();
		break;
	case 3:
		do_delete();
		break;
	default:
		do_size();
		break;
	}
}

static void system_menu(void)
{
	const char *items[5];
	int ch = 0;

	items[0] = T("Mark all");
	items[1] = T("Mark none");
	items[2] = T("New folder");
	items[3] = T("Disk info");
	items[4] = T("Quit");
	if (x7ui_menu(T("Menu"), items, 5, &ch) != X7UI_OK)
		return;
	switch (ch) {
	case 0:
		mark_all(1);
		break;
	case 1:
		mark_all(0);
		break;
	case 2:
		do_mkdir();
		break;
	case 3:
		disk_info();
		break;
	default:
		quit = 1;
		break;
	}
}

/* the entry A or START opens: the folder it names (".." the one above) */
static void open_entry(struct panel *p, struct ent *e)
{
	char path[PATH_MAX];

	if (e->up) {
		panel_up(p);
		return;
	}
	if (join(path, sizeof(path), p->path, e->name)) {
		say_error(e->name, ENAMETOOLONG);
		return;
	}
	panel_goto(p, path, NULL);
}

static void move_sel(struct panel *p, int by)
{
	p->sel += by;
	if (p->sel >= p->n)
		p->sel = p->n - 1;
	if (p->sel < 0)
		p->sel = 0;
	panel_scroll(p);
}

static void handle_key(int k)
{
	struct panel *p = &P[act], *o = &P[1 - act];
	struct ent *e = p->n ? &p->e[p->sel] : NULL;

	switch (k) {
	case X7UI_UP:
		move_sel(p, -1);
		break;
	case X7UI_DOWN:
		move_sel(p, 1);
		break;
	case X7UI_L1:
		move_sel(p, -(ROWS - 1));
		break;
	case X7UI_R1:
		move_sel(p, ROWS - 1);
		break;
	case X7UI_LEFT:
		/* the screen's left: the first panel, or the second when
		 * the screen is mirrored */
		act = rtl() ? 1 : 0;
		break;
	case X7UI_RIGHT:
		act = rtl() ? 0 : 1;
		break;
	case X7UI_A:
		if (!e)
			break;
		if (e->dir)
			open_entry(p, e);
		else
			file_menu(e->name);
		break;
	case X7UI_B:
		panel_up(p);
		break;
	case X7UI_X:
		actions_menu();
		break;
	case X7UI_Y:
		system_menu();
		break;
	case X7UI_SELECT:
		if (e && !e->up) {
			e->marked = !e->marked;
			move_sel(p, 1);
		} else {
			move_sel(p, 1);
		}
		break;
	case X7UI_START:
		/* the other panel: the highlighted folder, or this folder */
		if (e && e->dir && !e->up) {
			char path[PATH_MAX];

			if (join(path, sizeof(path), p->path, e->name))
				say_error(e->name, ENAMETOOLONG);
			else
				panel_goto(o, path, NULL);
		} else {
			panel_goto(o, p->path, NULL);
		}
		break;
	default:
		break;
	}
}

/* ---------------------------------------------------------------- start */

static int share_mounted(void)
{
	struct stat a, b;
	char up[PATH_MAX + 4];

#ifdef X7_HEADLESS
	const char *m = getenv("X7FILES_MOUNTED");

	if (m)
		return m[0] == '1';
#endif
	if (stat(root_dir, &a))
		return 0;
	/* i18n: no */
	snprintf(up, sizeof(up), "%s/..", root_dir);
	if (stat(up, &b))
		return 0;
	return a.st_dev != b.st_dev;
}

static void on_term(int sig)
{
	(void)sig;
	x7ui_stop();
}

static void on_crash(int sig)
{
	x7ui_crash_restore();
	signal(sig, SIG_DFL);
	raise(sig);
}

static void set_signals(void)
{
	struct sigaction sa;
	static const int crash[] = { SIGSEGV, SIGABRT, SIGBUS, SIGFPE,
				     SIGILL };
	unsigned i;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_term;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
	sa.sa_handler = SIG_IGN;
	sigaction(SIGPIPE, &sa, NULL);
	sa.sa_handler = on_crash;
	for (i = 0; i < sizeof(crash) / sizeof(crash[0]); i++)
		sigaction(crash[i], &sa, NULL);
}

/* where the panels start: /share, or "/" when the drive is not there and the
 * PIN says the system may be opened. NULL: nothing to show, quit. */
static const char *start_dir(void)
{
	int usb = usb_busy(), mounted = share_mounted();

	if (mounted && !usb)
		return root_real;
	say(T("File Manager"), usb ?
		    T("A computer is using the card. Eject it there first.") :
		    T("The game card is not mounted."), NULL);
	if (x7ui_stopped() || !sec_pin_set() || sec_unreadable())
		return NULL;
	if (x7ui_yesno(T("System files"),
		       T("Open the system's folders instead? This needs the PIN."),
		       NULL, NULL, 1) != X7UI_OK)
		return NULL;
	if (!unlock())
		return NULL;
	return top_real;
}

static int app_run(void)
{
	const char *dir = start_dir();
	int i, e;

	if (!dir)
		return 0;
	for (i = 0; i < 2; i++) {
		e = panel_read(&P[i], dir, NULL);
		if (e) {
			say_error(dir, e);
			return 1;
		}
	}
	while (!quit && !x7ui_stopped()) {
		int k;

		panel_scroll(&P[0]);
		panel_scroll(&P[1]);
		draw_all();
		x7ui_present();
		/* waits for a button; the volume pill and a stop (Exit App)
		 * are looked after inside */
		k = x7ui_key(-1);
		if (k >= 0)
			handle_key(k);
	}
	panel_free(&P[0]);
	panel_free(&P[1]);
	return 0;
}

#ifdef X7_HEADLESS
/* the test build's read-only file system: the folder X7FILES_RDONLY names
 * and all under it (what the descriptor's own path says) */
static char ro_test_dir[PATH_MAX];

static int ro_test(int fd)
{
	char self[48], here[PATH_MAX];
	ssize_t n;
	size_t l = strlen(ro_test_dir);

	snprintf(self, sizeof(self), "/proc/self/fd/%d", fd);
	n = readlink(self, here, sizeof(here) - 1);
	if (n < 0)
		return 0;
	here[n] = 0;
	return !strncmp(here, ro_test_dir, l) &&
	       (here[l] == 0 || here[l] == '/');
}
#endif

int main(void)
{
	int rc;

	set_signals();
	sec_init();
#ifdef X7_HEADLESS
	{
		const char *v;

		if ((v = getenv("X7FILES_ROOT")))
			root_dir = v;
		if ((v = getenv("X7FILES_TOP")))
			top_dir = v;
		if ((v = getenv("X7FILES_USB")))
			usb_flag = v;
		if ((v = getenv("X7FILES_MOUNTINFO")))
			fo_fs_mountinfo(v);
		/* a folder (and what is under it) that counts as mounted
		 * read-only */
		if ((v = getenv("X7FILES_RDONLY")) && realpath(v, ro_test_dir))
			fo_fs_readonly_hook(ro_test);
	}
#endif
	if (x7ui_open()) {
		fprintf(stderr, "x7-files: %s\n", x7ui_error());
		return X7UI_ERROR;
	}
	/* never in child mode. x7-launch refuses it first (it reads the
	 * security file and the save profile, then unsets X7_SAVE_PROFILE
	 * before the exec, so what arrives here is the security file's
	 * word). Started by hand, x7-files looks at both itself: the
	 * security file, and a save profile in the environment - any
	 * non-empty X7_SAVE_PROFILE counts, a bad name too */
	{
		const char *prof = getenv("X7_SAVE_PROFILE");

		if (sec_child_on() || (prof && prof[0])) {
			toast(T("Not available in child mode"), 2000);
			x7ui_close();
			return X7UI_DENIED;
		}
	}
	if (!realpath(root_dir, root_real))
		snprintf(root_real, sizeof(root_real), "%s", root_dir);
	if (!realpath(top_dir, top_real))
		snprintf(top_real, sizeof(top_real), "%s", top_dir);
	rc = app_run();
	x7ui_close();
	return rc;
}
