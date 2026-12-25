// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-position - one game's saved position: the screen where it was left
 * and the emulator's own state, or clearing them (docs/GAME-SWITCHER.md).
 *
 *   x7-position save [--profile P] [--wait-ms N] [--banner] <folder> <entry> [--boot]
 *   x7-position clear [--profile P] <folder> <entry>
 *
 * P is main (the default: child mode off) or child: in child mode the
 * emulators keep their saves and states in the child profile, so a
 * position belongs to one profile. A position is named by <key>, 16
 * lower-case hex digits: FNV-1a 64 of the profile, a newline, the folder,
 * a newline and the entry. Its files live in X7DATA's
 * system/positions (/share on the console):
 *   <key>.pos    the record: profile=..., folder=..., entry=...,
 *                saved=<epoch seconds>
 *   <key>.x7th   the picture: "X7TH", u16 width, u16 height (little endian),
 *                then width * height RGB565 pixels (little endian), row by row
 *   <key>.stale  the position was loaded once (the frontend writes it);
 *                a save clears it
 *   <key>.emu    the emulator it was saved in (x7-launch names it in
 *                /run/x7-emu.core): it is loaded in that one again
 *   boot-resume  the key a start resumes into, written only by save --boot
 * Every file is written to a temporary name, fsynced and renamed, and the
 * record comes last: a record never names a state that was not saved. The
 * record, its key, the mark, .emu and boot-resume are common/x7pos.c's: the
 * frontend (positions.c) reads, marks and removes the same files with it.
 *
 * The state is the emulator's slot 99 (never one the FN menu lists), asked
 * for through its command FIFO (/run/x7-emu.cmd) and waited for, 10 s at
 * most (--wait-ms N shortens it: the power key gives it 3 s). A game whose
 * emulator cannot save states - no state= line in /run/x7-emu.info - fails
 * at once, without a command sent. RetroArch reports the save's result in /run/x7-emu.info
 * ("last=save 99 ok|fail"), and PCSX4All does too; the state file changing
 * is a fallback - its pattern is the info file's state= line.
 *
 * The picture keeps the game's aspect ratio, fitted inside 320x240 (the
 * longer side at the bound). With the hardware scaler on (kernel patch
 * 0019: the scale attribute says "W H ...") the game's frame is the
 * top-left W x H of the page and the picture has W:H; without it the whole
 * 640x480 page is the frame, 4:3, so 320x240. The page read is the one on
 * the screen (patch 0020 flips pages: the yoffset says which).
 *
 * Exit: 0 saved (or cleared); 1 no game running, or the save failed
 * (nothing written); 2 usage.
 *
 * --banner (the power key's save): once the state is saved the emulator
 * is stopped (SIGSTOP: nothing draws over the screen any more, and the
 * power-off's SIGTERM continues it) and a bar over the picture says "SAVING
 * YOUR PLACE...", then "TURNING OFF..." when the files are written - the
 * console must look like it is turning off, not like it went dark. It is
 * drawn after the picture was taken, so the picture never has it.
 *
 * Every failure says why on stderr AND in /share/system/logs/switcher.log
 * (the frontend's stderr is on tty1, under the picture, and x7-hwmon starts
 * this with none): one line each, the file cut to its last 32 KiB when it
 * passes 48 KiB, every error of the log itself ignored. A successful save
 * leaves one line too.
 *
 * The tests (built with -DX7P_TEST, which turns this on; the release binary
 * has no such thing) point the paths and the screen elsewhere: X7P_DATA,
 * X7P_FB, X7P_SCALE, X7P_EMU_CMD, X7P_EMU_INFO, X7P_EMU_CORE, X7P_YOFFSET and
 * X7P_WAIT_MS.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <linux/fb.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "x7emu.h"
#include "x7pos.h"

#define DATA_DEFAULT	"/share"
#define POS_DIR		"system/positions"
#define FB_DEV		"/dev/fb0"
#define SCALE_ATTR	"/sys/bus/platform/devices/1883a000.framebuffer/scale"
#define WAIT_MS		10000		/* the save's result, at most */

#define PAGE_W		640		/* the panel, RGB565 */
#define PAGE_H		480
#define PIC_W		320		/* the picture, the same shape as
					   the game's frame at most */
#define PIC_H		240
#define PIC_MIN		16		/* no side is thinner */

#define ARG_MAX_LEN	255		/* a folder or entry, as positions.h */
#define PATH_MAX_LEN	1024

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* The X7P_* overrides exist only in a test build (-DX7P_TEST): the release
 * binary runs as root from the power key and the frontend, and must not be
 * pointed at other paths by an environment variable of whoever started it. */
static const char *test_env(const char *name)
{
#ifdef X7P_TEST
	return getenv(name);
#else
	(void)name;
	return NULL;
#endif
}

/* A path, or one of the test overrides. */
static const char *path_env(const char *name, const char *fallback)
{
	const char *v = test_env(name);

	return v && *v ? v : fallback;
}

/* ------------------------------------------------------------------ log */

static int make_dir(const char *path);

#define LOG_REL		"system/logs/switcher.log"
#define LOG_MAX		(48 * 1024)
#define LOG_KEEP	(32 * 1024)

static void log_trim(const char *path)
{
	char tmp[PATH_MAX_LEN + 8], *buf;
	struct stat st;
	size_t skip;
	ssize_t n;
	int in, out;

	in = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (in < 0)
		return;
	if (fstat(in, &st) || st.st_size <= LOG_MAX || !(buf = malloc(LOG_KEEP))) {
		close(in);
		return;
	}
	n = pread(in, buf, LOG_KEEP, st.st_size - LOG_KEEP);
	close(in);
	if (n > 0 && strlen(path) + 5 <= sizeof(tmp)) {
		/* from the first whole line */
		for (skip = 0; skip < (size_t)n && buf[skip] != '\n'; skip++)
			;
		skip = skip < (size_t)n ? skip + 1 : 0;
		strcpy(tmp, path);
		strcat(tmp, ".tmp");
		unlink(tmp);
		out = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW |
			   O_CLOEXEC, 0644);
		if (out >= 0) {
			if (write(out, buf + skip, (size_t)n - skip) !=
			    (ssize_t)((size_t)n - skip) || rename(tmp, path))
				unlink(tmp);
			close(out);
		}
	}
	free(buf);
}

/* One line to stderr and to the switcher log. Nothing here may fail the
 * program: a read-only or full X7DATA just means no line. */
static void plog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void plog(const char *fmt, ...)
{
	char path[PATH_MAX_LEN], line[640], msg[480];
	struct timespec up;
	struct tm tm;
	time_t t = time(NULL);
	struct stat st;
	va_list ap;
	size_t d, l;
	int fd, n;

	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	fprintf(stderr, "x7-position: %s\n", msg);

	clock_gettime(CLOCK_MONOTONIC, &up);
	localtime_r(&t, &tm);
	n = snprintf(line, sizeof(line),
		     "%04d-%02d-%02d %02d:%02d:%02d up=%ld.%ld x7-position: %s\n",
		     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
		     tm.tm_min, tm.tm_sec, (long)up.tv_sec,
		     (long)(up.tv_nsec / 100000000), msg);
	if (n < 0)
		return;
	if ((size_t)n >= sizeof(line))
		n = (int)sizeof(line) - 1;
	d = strlen(path_env("X7P_DATA", DATA_DEFAULT));
	l = strlen(LOG_REL);
	if (d + 1 + l + 1 > sizeof(path))
		return;
	memcpy(path, path_env("X7P_DATA", DATA_DEFAULT), d);
	path[d] = '/';
	memcpy(path + d + 1, LOG_REL, l + 1);
	fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC,
		  0644);
	if (fd < 0 && errno == ENOENT) {
		char dir[PATH_MAX_LEN], *slash;

		strcpy(dir, path);
		slash = strrchr(dir, '/');
		if (slash) {
			*slash = 0;
			make_dir(dir);
		}
		fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW |
			  O_CLOEXEC, 0644);
	}
	if (fd < 0)
		return;
	if (write(fd, line, (size_t)n) < 0) {
		/* nothing to do */
	}
	if (fstat(fd, &st) == 0 && st.st_size > LOG_MAX)
		log_trim(path);
	close(fd);
}

/* out = dir "/" name: -1 when it does not fit, and nothing usable written.
 * Built by hand: a printf() form would make the compiler warn about a cut
 * that these checks prevent. */
static int path_join(char *out, size_t len, const char *dir, const char *name)
{
	size_t d = strlen(dir), n = strlen(name);

	if (d + 1 + n + 1 > len)
		return -1;
	memcpy(out, dir, d);
	out[d] = '/';
	memcpy(out + d + 1, name, n + 1);
	return 0;
}

/* mkdir -p: every part, 0755; 0 = it is there */
static int make_dir(const char *path)
{
	char tmp[PATH_MAX_LEN];
	char *p;

	if (strlen(path) >= sizeof(tmp))
		return -1;
	strcpy(tmp, path);
	for (p = tmp + 1; *p; p++) {
		if (*p != '/')
			continue;
		*p = 0;
		if (mkdir(tmp, 0755) && errno != EEXIST)
			return -1;
		*p = '/';
	}
	if (mkdir(tmp, 0755) && errno != EEXIST)
		return -1;
	return 0;
}

/* The positions folder under X7DATA. 0 = it is there (made if make). */
static int positions_dir(char *out, size_t len, int make)
{
	const char *data = path_env("X7P_DATA", DATA_DEFAULT);

	if (path_join(out, len, data, POS_DIR))
		return -1;
	if (!make)
		return 0;
	return make_dir(out);
}

/* A folder or entry that fits the record's lines and the files' sizes: not
 * empty, no control character (a newline would forge record lines), short.
 */
static int arg_ok(const char *s)
{
	size_t n = strlen(s);

	if (!n || n > ARG_MAX_LEN)
		return 0;
	for (; *s; s++)
		if ((unsigned char)*s < 0x20 || *s == 0x7f)
			return 0;
	return 1;
}

/* --------------------------------------------------------------- picture */

static int fb_errno;	/* why the last fb_row() failed */

static int fb_row(int fd, size_t page, size_t pitch, int y, uint16_t *row, int n)
{
	size_t want = (size_t)n * 2;
	ssize_t got = pread(fd, row, want, (off_t)(page + (size_t)y * pitch));

	if (got == (ssize_t)want)
		return 0;
	fb_errno = got < 0 ? errno : EIO;	/* a short read: past the end */
	return -1;
}

/* The page shown and its pitch. The kernel's frame buffer says it (16 bpp,
 * 640x480; patch 0020 flips pages, so the yoffset is the page on screen);
 * the test overrides the screen with a plain file (X7P_YOFFSET: the page's
 * first row). 0 = ok. */
static int fb_geometry(int fd, size_t *page, size_t *pitch)
{
	const char *y = test_env("X7P_YOFFSET");
	struct fb_var_screeninfo v;
	struct fb_fix_screeninfo f;

	if (y) {
		*pitch = PAGE_W * 2;
		*page = (size_t)strtoul(y, NULL, 10) * *pitch;
		return 0;
	}
	if (ioctl(fd, FBIOGET_VSCREENINFO, &v) ||
	    ioctl(fd, FBIOGET_FSCREENINFO, &f)) {
		plog("screen: FBIOGET_V/FSCREENINFO failed: %s", strerror(errno));
		return -1;
	}
	if (v.bits_per_pixel != 16 || v.xres < PAGE_W || v.yres < PAGE_H ||
	    f.line_length < PAGE_W * 2) {
		plog("screen: %ux%u at %u bpp, line %u bytes: not the 640x480 "
		     "16-bit page it expects", v.xres, v.yres,
		     v.bits_per_pixel, f.line_length);
		return -1;
	}
	*page = (size_t)v.yoffset * f.line_length;
	*pitch = f.line_length;
	if (*page + (size_t)PAGE_H * *pitch > f.smem_len) {
		plog("screen: yoffset %u + 480 rows of %u bytes pass the %u "
		     "bytes of memory", v.yoffset, f.line_length, f.smem_len);
		return -1;
	}
	return 0;
}

/* The scaler's setting (kernel patch 0019): 1 = on, the game's frame is
 * the top-left W x H of the page; 0 = off (or an older kernel, or a setting
 * that cannot be read: then the whole page is the frame, which is never
 * wrong pixels, only more of them). */
static int scale_read(int *w, int *h)
{
	char line[128], mode[16];
	int ow, oh, ox, oy;
	FILE *f = fopen(path_env("X7P_SCALE", SCALE_ATTR), "re");

	if (!f)
		return 0;
	if (!fgets(line, sizeof(line), f)) {
		fclose(f);
		return 0;
	}
	fclose(f);
	/* "off", or "W H OW OH OX OY sharp|smooth" */
	if (!strncmp(line, "off", 3))
		return 0;
	if (sscanf(line, "%d %d %d %d %d %d %15s", w, h, &ow, &oh, &ox, &oy,
		   mode) < 2)
		return 0;
	if (*w <= 0 || *w > PAGE_W || *h <= 0 || *h > PAGE_H) {
		*w = *h = 0;
		return 0;
	}
	return 1;
}

/* The picture's size: the frame's shape fitted in 320x240, its longer side
 * at the bound. The other side is cut down to a whole number, as the
 * examples in the doc are (a 160x144 Game Boy frame is 266x240, not 267;
 * a 240x160 GBA frame 320x213). */
static void picture_size(int sw, int sh, int *w, int *h)
{
	if ((long)sw * PIC_H >= (long)sh * PIC_W) {
		*w = PIC_W;
		*h = (int)((long)sh * PIC_W / sw);
	} else {
		*h = PIC_H;
		*w = (int)((long)sw * PIC_H / sh);
	}
	if (*w < PIC_MIN)
		*w = PIC_MIN;
	if (*h < PIC_MIN)
		*h = PIC_MIN;
}

/* Scale the top-left sw x sh of the page to dw x dh, nearest pixel, into
 * pix (dw * dh). */
static int capture(int fd, size_t page, size_t pitch, int sw, int sh,
		   int dw, int dh, uint16_t *pix)
{
	uint16_t *row = malloc((size_t)sw * 2);
	int x, y;

	if (!row)
		return -1;
	for (y = 0; y < dh; y++) {
		int sy = (int)((long)y * sh / dh);

		if (fb_row(fd, page, pitch, sy, row, sw)) {
			free(row);
			return -1;
		}
		for (x = 0; x < dw; x++)
			pix[(size_t)y * dw + x] = row[(size_t)x * sw / dw];
	}
	free(row);
	return 0;
}

static int save_picture(const char *dir, const char *key, const uint16_t *pix,
			int w, int h)
{
	char path[PATH_MAX_LEN];
	unsigned char *buf;
	size_t len = 8 + (size_t)w * (size_t)h * 2, i, o;
	int ret;

	if (x7pos_path(path, sizeof(path), dir, key, X7POS_PICTURE))
		return -1;
	buf = malloc(len);
	if (!buf)
		return -1;
	memcpy(buf, "X7TH", 4);
	/* little endian written out: the 74Kc is one too, but the format is
	 * the format, and the tests run on a PC */
	buf[4] = (unsigned char)(w & 0xff);
	buf[5] = (unsigned char)(w >> 8);
	buf[6] = (unsigned char)(h & 0xff);
	buf[7] = (unsigned char)(h >> 8);
	for (i = 0, o = 8; i < (size_t)w * (size_t)h; i++, o += 2) {
		buf[o] = (unsigned char)(pix[i] & 0xff);
		buf[o + 1] = (unsigned char)(pix[i] >> 8);
	}
	/* nothing is forced to the card: the power-off and the next write do
	 * it, and a record whose picture did not make it is skipped by the
	 * switcher. Each forced write costs the card's latency, which the
	 * power key waits for */
	ret = x7pos_put(path, buf, len, 0);
	free(buf);
	return ret;
}

/* ---------------------------------------------------------------- state */

struct emu_info {
	char emu[X7EMU_LINE_MAX];
	char state[X7EMU_LINE_MAX];	/* the savestate pattern, %d the slot */
	char last[X7EMU_LINE_MAX];	/* the last= line's value, "" none */
	char core[X7EMU_LINE_MAX];	/* the core's own name, "" unknown */
};

#define INFO_MAX	4095	/* bytes: our emulators write a few hundred */
#define INFO_DAMAGED	(-2)

/* Read the info file the running emulator keeps, once: all of it is of one
 * moment. What it does not say is "". Of two last= lines the last one counts,
 * not the first as for the other keys: a "fail" after an "ok" must not pass
 * for a save. For the same reason a file with something in it that x7emu.c's
 * reader passes over (a NUL byte, a line that is too long), or that is too
 * large, says nothing at all. 0 = read, -1 = no file, or INFO_DAMAGED */
static int info_read(struct emu_info *e)
{
	char buf[INFO_MAX + 1], line[X7EMU_LINE_MAX], *p;
	size_t n, i, start = 0, left = X7EMU_INFO_BYTES;
	FILE *f = fopen(path_env("X7P_EMU_INFO", X7EMU_INFO), "re");

	memset(e, 0, sizeof(*e));
	if (!f)
		return -1;
	n = fread(buf, 1, sizeof(buf), f);
	fclose(f);
	if (n > INFO_MAX || memchr(buf, 0, n))
		return INFO_DAMAGED;
	for (i = 0; i < n; i++) {
		if (buf[i] == '\n')
			start = i + 1;
		else if (i - start >= X7EMU_LINE_MAX - 2)
			return INFO_DAMAGED;
	}
	if (!n)
		return 0;
	f = fmemopen(buf, n, "r");
	if (!f)
		return -1;
	x7emu_info_find(f, "emu=", e->emu, sizeof(e->emu));
	rewind(f);
	x7emu_info_find(f, "state=", e->state, sizeof(e->state));
	rewind(f);
	/* RetroArch's cheat file is <cheats>/<the core's name>/<game>.cht */
	line[0] = 0;
	x7emu_info_find(f, "cheats=", line, sizeof(line));
	rewind(f);
	if ((p = strrchr(line, '/'))) {
		*p = 0;
		p = strrchr(line, '/');
		snprintf(e->core, sizeof(e->core), "%s", p ? p + 1 : "");
	}
	while (x7emu_next_line(line, sizeof(line), f, &left))
		if (!strncmp(line, "last=", 5))
			snprintf(e->last, sizeof(e->last), "%s", line + 5);
	fclose(f);
	return 0;
}

/* One line to the running emulator's command FIFO; a full one is tried
 * again for a second. 0 = sent. */
static int emu_send(const char *line)
{
	return x7emu_send(path_env("X7P_EMU_CMD", X7EMU_CMD), line, 1000) ==
	       X7EMU_SENT ? 0 : -1;
}

/* The state file as it was before the save. FAT keeps a coarse time, so
 * the size and the inode count too. */
struct state_watch {
	char path[PATH_MAX_LEN];
	int exists;
	struct stat st;
};

static int state_held = -1;	/* the old state, open while we wait */

static void watch_take(struct state_watch *w)
{
	/* The old state stays open while we wait: with that its inode stays in
	 * memory and keeps its number, which FAT and exFAT make up - a number
	 * that changed would pass for a new state */
	state_held = w->path[0] ?
		     open(w->path, O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
	/* one that does not open is still there */
	w->exists = w->path[0] && stat(w->path, &w->st) == 0;
}

/* 1 = a new state file is there, 0 = nothing yet, -1 = the file that was
 * there is gone: a state that vanished is no saved state, and no change to
 * wait for */
static int watch_changed(const struct state_watch *w)
{
	struct stat st;

	if (!w->path[0])
		return 0;
	if (stat(w->path, &st))
		return w->exists ? -1 : 0;
	if (!w->exists)
		return 1;		/* it was not there and now is */
	return st.st_mtim.tv_sec != w->st.st_mtim.tv_sec ||
	       st.st_mtim.tv_nsec != w->st.st_mtim.tv_nsec ||
	       st.st_size != w->st.st_size ||
	       st.st_ino != w->st.st_ino;
}

static int wait_opt_ms;		/* --wait-ms; 0 = not given */

/* How long to wait for the state: --wait-ms, else (tests) X7P_WAIT_MS,
 * else WAIT_MS. Never more than WAIT_MS from the command line. */
static int wait_ms(void)
{
	const char *v = test_env("X7P_WAIT_MS");
	char *end;
	long ms;

	if (wait_opt_ms)
		return wait_opt_ms;
	if (!v || !*v)
		return WAIT_MS;
	errno = 0;
	ms = strtol(v, &end, 10);
	if (errno || *end || ms <= 0 || ms > 60000)
		return WAIT_MS;
	return (int)ms;
}

/* What a last= line says about our slot: 1 saved, 0 failed, -1 another
 * slot's or no save at all. Only the emulator's exact line is a save; a
 * failure is one in a damaged line too. */
static int last_result(const char *last)
{
	char what[16];
	int slot, ok;

	if (sscanf(last, "save %d %15s", &slot, what) == 2 &&
	    slot == X7EMU_POS_SLOT && !strcmp(what, "fail"))
		return 0;
	if (!x7emu_last_save(last, &slot, &ok) && slot == X7EMU_POS_SLOT && ok)
		return 1;
	return -1;
}

#define CORES_DIR	"/.cores/"	/* saves/.cores/<emulator>/... */
#define FOLDERS_DIR	"/.folders/"	/* .../.folders/<system>/<folder>/... */

static char state_emu[X7POS_EMU_LEN];	/* the emulator the state is of */
static int state_second;		/* it has a folder of its own */
static char state_first[PATH_MAX_LEN];	/* then: the first emulator's slot 99
					   of this game, which it replaces */
static int state_first_core;		/* it is in a folder with a core's name */

/* Whose state it is, from the state= pattern: an emulator with a folder of
 * its own has its name there; for a game's first one x7-launch says it. ""
 * when neither does: then the place gets no .emu file, as before there was
 * one */
static void state_owner(const char *pattern)
{
	char buf[X7POS_EMU_LEN + 1] = "";
	const char *p = strstr(pattern, CORES_DIR);
	FILE *f;

	state_second = p != NULL;
	if (p) {
		p += strlen(CORES_DIR);
		snprintf(buf, sizeof(buf), "%.*s", (int)strcspn(p, "/"), p);
	} else if ((f = fopen(path_env("X7P_EMU_CORE", X7EMU_CORE), "re"))) {
		if (!fgets(buf, sizeof(buf), f))
			buf[0] = 0;
		buf[strcspn(buf, "\n")] = 0;
		fclose(f);
	}
	if (x7pos_emu_ok(buf))
		strcpy(state_emu, buf);
}

/* The slot's file without .cores/<emulator>/: where the first emulator has
 * its own. Only for a path below a folder saves or saves-<profile>. RetroArch
 * keeps each core's files in a folder with the core's name, the last one of
 * the path, unless the user turned that off (core: that name): then the first
 * one's is in a folder beside it (first_state_drop()) */
static void first_state(const char *slot, const char *core)
{
	const char *p = strstr(slot, CORES_DIR), *root, *rest, *name;
	size_t l = strlen(core);

	state_first[0] = 0;
	if (!p)
		return;
	for (root = p; root > slot && root[-1] != '/'; root--)
		;
	rest = strchr(p + strlen(CORES_DIR), '/');
	if (rest && !strncmp(root, "saves", 5))
		snprintf(state_first, sizeof(state_first), "%.*s%s",
			 (int)(p - slot), slot, rest);
	name = strrchr(slot, '/');
	state_first_core = l && name && (size_t)(name - slot) > l &&
			   name[-(long)l - 1] == '/' &&
			   !strncmp(name - l, core, l);
	/* .folders/<system>/<folder>/<game>.state99: the folder is the
	 * games' own, whatever its name is */
	p = strstr(slot, FOLDERS_DIR);
	if (p && (p = strchr(p + sizeof(FOLDERS_DIR) - 1, '/')) &&
	    (p = strchr(p + 1, '/')) && p == name)
		state_first_core = 0;
}

/* A game has one automatic state, in whichever emulator it was left last.
 * The system before (v0.5.0-rc2) knows only the first one: from its Game
 * Switcher it would load that one's old state here, and an old battery save
 * with it. */
static void first_state_drop(void)
{
	char dir[PATH_MAX_LEN], path[PATH_MAX_LEN];
	const char *name = strrchr(state_first, '/');
	struct dirent *e;
	char *up;
	DIR *d;

	if (!name)
		return;
	if (!state_first_core) {
		if (!unlink(state_first))
			plog("removed the older %s", state_first);
		return;
	}
	/* saves/<system>/<a core's name>/<game>.state99: every core's there
	 * (the first one had another name in an older system, maybe) */
	snprintf(dir, sizeof(dir), "%.*s", (int)(name - state_first),
		 state_first);
	up = strrchr(dir, '/');
	if (!up)
		return;
	*up = 0;
	if (!(d = opendir(dir)))
		return;
	while ((e = readdir(d)))
		if (e->d_name[0] != '.' &&
		    (size_t)snprintf(path, sizeof(path), "%s/%s%s", dir,
				     e->d_name, name) < sizeof(path) &&
		    !unlink(path))
			plog("removed the older %s", path);
	closedir(d);
}

/* why save_state() failed, for the log */
static char state_why[240];

static int why(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int why(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(state_why, sizeof(state_why), fmt, ap);
	va_end(ap);
	return -1;
}

/* Ask the emulator for slot 99 and wait for the result. RetroArch says it in
 * the info file; PCSX4All says nothing, so there the state file's change is
 * the save. 0 = saved; else state_why says why. */
static int save_state(void)
{
	struct emu_info before, now_info;
	struct state_watch watch;
	char cmd[32];
	double until;
	int rc = info_read(&before);

	memset(&now_info, 0, sizeof(now_info));
	if (rc == INFO_DAMAGED)
		return why("%s is damaged: nothing is asked for",
			   path_env("X7P_EMU_INFO", X7EMU_INFO));
	if (rc)
		return why("cannot read %s (the game quit?): %s",
			   path_env("X7P_EMU_INFO", X7EMU_INFO),
			   strerror(errno));
	/* No state= line: the emulator cannot save states for this game (a
	 * core without serialization). Say so at once instead of asking and
	 * waiting for an answer that never comes - the power key relies on it. */
	if (!before.state[0])
		return why("%s has no state= line (emulator '%s': it cannot "
			   "save states for this game)",
			   path_env("X7P_EMU_INFO", X7EMU_INFO), before.emu);
	if (x7emu_state_path_lenient(watch.path, sizeof(watch.path),
				     before.state, X7EMU_POS_SLOT))
		return why("the state= pattern does not fit: %.100s", before.state);
	state_owner(before.state);
	first_state(watch.path, before.core);
	watch_take(&watch);
	/* (watch_take() ends with the stat()) an old state that cannot be seen
	 * now would pass for a new one later */
	if (!watch.exists && errno != ENOENT)
		return why("cannot look at %s: %s", watch.path, strerror(errno));
	snprintf(cmd, sizeof(cmd), "SAVE_STATE_SLOT %d\n", X7EMU_POS_SLOT);
	if (emu_send(cmd))
		return why("could not send SAVE_STATE_SLOT %d to %s: %s",
			   X7EMU_POS_SLOT, path_env("X7P_EMU_CMD", X7EMU_CMD),
			   strerror(errno));
	until = now() + wait_ms() / 1000.0;
	for (;;) {
		int r;

		if (now() >= until)
			return why("no answer in %d ms (last='%s', state file "
				   "%s %s)", wait_ms(), now_info.last,
				   watch.path, watch.exists ? "unchanged" :
				   "not there");
		usleep(20000);	/* the result is read soon after it is there */
		rc = info_read(&now_info);
		if (rc == INFO_DAMAGED)
			return why("the info file is damaged now: whether the "
				   "state was saved cannot be told");
		if (rc)
			return why("cannot read the info file any more (the game "
				   "quit?)");
		if (strcmp(now_info.last, before.last)) {
			r = last_result(now_info.last);
			if (r >= 0)
				return r ? 0 : why("the emulator says '%s'",
						   now_info.last);
		}
		r = watch_changed(&watch);
		if (r)
			return r > 0 ? 0 : why("the state file %s vanished",
					       watch.path);
	}
}

/* ---------------------------------------------------------------- banner */

/* A 5x7 face for the few letters the two lines need (one row per byte, the
 * five low bits, the left pixel the highest) */
static const struct { char c; unsigned char row[7]; } glyphs[] = {
	{ 'A', { 0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11 } },
	{ 'C', { 0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e } },
	{ 'E', { 0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f } },
	{ 'F', { 0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10 } },
	{ 'G', { 0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0f } },
	{ 'I', { 0x0e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0e } },
	{ 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f } },
	{ 'N', { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 } },
	{ 'O', { 0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e } },
	{ 'P', { 0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10 } },
	{ 'R', { 0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11 } },
	{ 'S', { 0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e } },
	{ 'T', { 0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
	{ 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e } },
	{ 'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0a, 0x04 } },
	{ 'Y', { 0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04 } },
	{ '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0x0c } },
};

static const unsigned char *glyph(char c)
{
	size_t i;

	for (i = 0; i < sizeof(glyphs) / sizeof(glyphs[0]); i++)
		if (glyphs[i].c == c)
			return glyphs[i].row;
	return NULL;		/* a space, or a letter this face lacks */
}

static int banner_fd = -1;		/* the screen, for writing (--banner) */
static int banner_on;

/* the state letter of a process ('T' = stopped), 0 = gone */
static char proc_state(const char *pid)
{
	char p[PATH_MAX_LEN], buf[256], *s;
	ssize_t r;
	int fd;

	snprintf(p, sizeof(p), "%s/%s/stat", path_env("X7P_PROC", "/proc"), pid);
	fd = open(p, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return 0;
	r = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (r <= 0)
		return 0;
	buf[r] = 0;
	s = strrchr(buf, ')');		/* "pid (name) S ..." */
	return s && s[1] == ' ' ? s[2] : 0;
}

/* SIGSTOP the emulators: they stop drawing, so the bar stays; the
 * power-off's own SIGTERM + SIGCONT (S90x7games) ends them as for a game
 * stopped by the in-game menu. The kill only queues the signal: each one is
 * waited for until it reads 'T' (at most ~100 ms), so that no frame - and
 * no page flip - comes after the bar's page was chosen. 0 = none found.
 * (A test build can name its own stand-in: X7P_EMU_COMM, so that running
 * the tests never stops a RetroArch that is open on the same machine.) */
static int stop_emulators(void)
{
	DIR *d = opendir(path_env("X7P_PROC", "/proc"));
	const char *own = test_env("X7P_EMU_COMM");
	struct dirent *e;
	pid_t pids[8];
	int n = 0, i, tries;

	if (!d)
		return 0;
	while ((e = readdir(d))) {
		char p[PATH_MAX_LEN], comm[32];
		ssize_t r;
		int fd;

		if (e->d_name[0] < '1' || e->d_name[0] > '9')
			continue;
		snprintf(p, sizeof(p), "%s/%s/comm",
			 path_env("X7P_PROC", "/proc"), e->d_name);
		fd = open(p, O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			continue;
		r = read(fd, comm, sizeof(comm) - 1);
		close(fd);
		if (r <= 0)
			continue;
		comm[r] = 0;
		comm[strcspn(comm, "\n")] = 0;
		if (own && *own ? strcmp(comm, own) :
		    (strcmp(comm, "retroarch") && strcmp(comm, "pcsx4all")))
			continue;
		if (n < 8 && !kill((pid_t)atoi(e->d_name), SIGSTOP))
			pids[n++] = (pid_t)atoi(e->d_name);
	}
	closedir(d);
	for (i = 0; i < n; i++)
		for (tries = 0; tries < 20; tries++) {
			char num[16], st;

			snprintf(num, sizeof(num), "%d", (int)pids[i]);
			st = proc_state(num);

			if (st == 'T' || st == 't' || !st)
				break;
			usleep(5000);
		}
	return n;
}

/* One bar across the middle of the game's frame (the top-left sw x sh of
 * the page shown, scaled up by the hardware when the scaler is on) with the
 * text in it, big enough to read at 2.5x scale. */
static void banner_draw(const char *text, int sw, int sh)
{
	size_t page, pitch;
	int k, len = (int)strlen(text), w, h, x0, y0, y, i, c;
	uint16_t *row;

	if (!banner_on || banner_fd < 0)
		return;
	if (fb_geometry(banner_fd, &page, &pitch))
		return;
	k = sh / 100;
	if (k < 1)
		k = 1;
	while (k > 1 && len * 6 * k > sw - 8)
		k--;
	w = len * 6 * k - k;
	h = 7 * k + 8 * k;			/* the face and a margin */
	x0 = (sw - w) / 2;
	y0 = (sh - h) / 2;
	if (x0 < 0 || y0 < 0)
		return;
	row = malloc((size_t)sw * 2);
	if (!row)
		return;
	for (y = 0; y < h; y++) {
		for (i = 0; i < sw; i++)
			row[i] = 0x0000;	/* the bar */
		/* a light rule above and below */
		if (y == 0 || y == h - 1)
			for (i = 0; i < sw; i++)
				row[i] = 0xffff;
		else if (y >= 4 * k && y < 11 * k)
			for (c = 0; c < len; c++) {
				const unsigned char *g = glyph(text[c]);
				int gy = (y - 4 * k) / k, gx, px;

				if (!g)
					continue;
				for (gx = 0; gx < 5; gx++) {
					if (!(g[gy] & (0x10 >> gx)))
						continue;
					for (px = 0; px < k; px++) {
						int x = x0 + c * 6 * k + gx * k + px;

						if (x >= 0 && x < sw)
							row[x] = 0xffff;
					}
				}
			}
		if (pwrite(banner_fd, row, (size_t)sw * 2,
			   (off_t)(page + (size_t)(y0 + y) * pitch)) < 0)
			break;
	}
	free(row);
}

/* --------------------------------------------------------------- commands */

static int save_inner(const char *profile, const char *folder,
		      const char *entry, int boot, int *fw, int *fh);

static int save(const char *profile, const char *folder, const char *entry,
		int boot)
{
	int sw = PAGE_W, sh = PAGE_H;
	int r = save_inner(profile, folder, entry, boot, &sw, &sh);

	/* whatever happened, the console is going off: the screen says so
	 * (the game is stopped by now when the state was saved) */
	if (banner_on) {
		if (r)
			stop_emulators();
		banner_draw("TURNING OFF...", sw, sh);
	}
	if (banner_fd >= 0)
		close(banner_fd);
	return r;
}

static int save_inner(const char *profile, const char *folder,
		      const char *entry, int boot, int *fw, int *fh)
{
	char dir[PATH_MAX_LEN], key[X7POS_KEY_LEN + 1], path[PATH_MAX_LEN];
	uint16_t *pix;
	size_t page, pitch;
	int fd, sw, sh, dw, dh, ret;
	long long saved;

	double t0 = now();

	x7pos_key(profile, folder, entry, key);
	plog("save %s/%s profile=%s%s", folder, entry, profile,
	     boot ? " --boot" : "");
	if (access(path_env("X7P_EMU_INFO", X7EMU_INFO), F_OK)) {
		plog("FAILED: no game is running (no %s)",
		     path_env("X7P_EMU_INFO", X7EMU_INFO));
		return 1;
	}
	fd = open(path_env("X7P_FB", FB_DEV),
		  (banner_on ? O_RDWR : O_RDONLY) | O_CLOEXEC);
	if (fd < 0) {
		plog("FAILED: cannot open the screen %s: %s",
		     path_env("X7P_FB", FB_DEV), strerror(errno));
		return 1;
	}
	if (fb_geometry(fd, &page, &pitch)) {
		plog("FAILED: the screen cannot be read as a 640x480 page");
		close(fd);
		return 1;
	}
	if (!scale_read(&sw, &sh)) {
		sw = PAGE_W;
		sh = PAGE_H;
	}
	picture_size(sw, sh, &dw, &dh);
	*fw = sw;
	*fh = sh;
	pix = malloc((size_t)dw * (size_t)dh * 2);
	if (!pix) {
		close(fd);
		return 1;
	}
	if (capture(fd, page, pitch, sw, sh, dw, dh, pix)) {
		plog("FAILED: could not read the screen (page at byte %zu, "
		     "pitch %zu): %s", page, pitch, strerror(fb_errno));
		close(fd);
		free(pix);
		return 1;
	}
	/* the picture is taken: nothing drawn from here on can be in it */
	if (banner_on)
		banner_fd = fd;
	else
		close(fd);

	ret = save_state();
	/* a replaced state gives its space back only once it is closed, and on
	 * a nearly full card the picture and the record need it */
	if (state_held >= 0)
		close(state_held);
	if (ret) {
		plog("FAILED: the game did not save its state: %s", state_why);
		free(pix);
		return 1;
	}
	if (banner_on) {
		int n = stop_emulators();

		banner_draw("SAVING YOUR PLACE...", sw, sh);
		plog("banner: %d emulator(s) stopped, bar drawn (%.0f ms)", n,
		     (now() - t0) * 1000.0);
	}
	if (positions_dir(dir, sizeof(dir), 1)) {
		plog("FAILED: no %s folder: %s", POS_DIR, strerror(errno));
		free(pix);
		return 1;
	}
	ret = save_picture(dir, key, pix, dw, dh);
	free(pix);
	/* the emulator before the record (x7pos_emu_save()), and the record
	 * last of all: it must not name a state, a picture or an emulator that
	 * failed */
	saved = (long long)time(NULL);
	if (!ret && state_emu[0])
		ret = x7pos_emu_save(dir, profile, folder, entry, saved,
				     state_emu);
	/* (when it cannot be written the place is still a good one: only the
	 * system before would miss it) */
	if (!ret && state_second && !x7pos_may_be_marked(dir, key))
		x7pos_mark_second(dir, key);
	if (!ret)
		ret = x7pos_record_save(dir, profile, folder, entry, saved,
					X7POS_SYNC);
	if (ret) {
		plog("FAILED: could not write the position: %s", strerror(errno));
		/* A picture with no record helps nobody. With an older one
		 * the place is still there, and the game switcher shows none
		 * without its picture */
		if (x7pos_no_record(dir, key) &&
		    !x7pos_path(path, sizeof(path), dir, key, X7POS_PICTURE))
			unlink(path);
		return 1;
	}
	first_state_drop();
	/* a fresh save is newer than anything the game did after its last
	 * position: clear the older mark a self-exit or a crash left */
	if ((!state_second || (x7pos_may_be_marked(dir, key) &&
			       x7pos_mark_second(dir, key))) &&
	    x7pos_mark_clear(dir, key))
		plog("the older mark was left: %s", strerror(errno));
	/* the marker's folder too: it must outlive the power cut */
	if (boot && x7pos_note_save(dir, key, X7POS_SYNC | X7POS_SYNC_DIR)) {
		plog("FAILED: could not write boot-resume: %s", strerror(errno));
		return 1;
	}
	plog("saved: picture %dx%d (frame %dx%d%s), state in %.0f ms",
	     dw, dh, sw, sh, sw == PAGE_W && sh == PAGE_H ? ", no scaler" :
	     ", scaler on", (now() - t0) * 1000.0);
	return 0;
}

static int clear(const char *profile, const char *folder, const char *entry)
{
	char dir[PATH_MAX_LEN], key[X7POS_KEY_LEN + 1];

	x7pos_key(profile, folder, entry, key);
	if (positions_dir(dir, sizeof(dir), 0))
		return 0;	/* nowhere to keep one */
	return x7pos_clear_line(dir, key) ? 1 : 0;
}

static int usage(void)
{
	fprintf(stderr,
		"usage: x7-position save [--profile main|child] [--wait-ms N] [--banner] <folder> <entry> [--boot]\n"
		"       x7-position clear [--profile main|child] <folder> <entry>\n");
	return 2;
}

/* The options before the folder: --profile P (both commands), --wait-ms N
 * (save: the state's wait, 100..10000 ms). The index of the folder, or -1
 * for a usage error. */
static int options(int argc, char **argv, int is_save, const char **profile)
{
	int i = 2;

	while (i < argc && !strncmp(argv[i], "--", 2)) {
		if (!strcmp(argv[i], "--profile") && i + 1 < argc) {
			*profile = argv[i + 1];
			if (strcmp(*profile, "main") && strcmp(*profile, "child"))
				return -1;
		} else if (is_save && !strcmp(argv[i], "--banner")) {
			banner_on = 1;
			i++;
			continue;
		} else if (is_save && !strcmp(argv[i], "--wait-ms") &&
			   i + 1 < argc) {
			char *end;
			long ms;

			errno = 0;
			ms = strtol(argv[i + 1], &end, 10);
			if (errno || *end || ms < 100 || ms > WAIT_MS)
				return -1;
			wait_opt_ms = (int)ms;
		} else {
			return -1;
		}
		i += 2;
	}
	return i;
}

int main(int argc, char **argv)
{
	const char *profile = "main";
	int is_save, i;

	if (argc < 2)
		return usage();
	is_save = !strcmp(argv[1], "save");
	if (!is_save && strcmp(argv[1], "clear"))
		return usage();
	i = options(argc, argv, is_save, &profile);
	if (i < 0 || argc < i + 2 || !arg_ok(argv[i]) || !arg_ok(argv[i + 1]))
		return usage();
	if (is_save) {
		if (argc == i + 2)
			return save(profile, argv[i], argv[i + 1], 0);
		if (argc == i + 3 && !strcmp(argv[i + 2], "--boot"))
			return save(profile, argv[i], argv[i + 1], 1);
		return usage();
	}
	if (argc != i + 2)
		return usage();
	return clear(profile, argv[i], argv[i + 1]);
}