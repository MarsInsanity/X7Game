/*
 * Host test for x7-position (run by tests/hwmon/run-tests.sh, which builds
 * the real program first): it runs the program against a fake frame buffer
 * (a plain file, two pages), a fake scale attribute and a fake emulator
 * command FIFO, and checks the files it writes byte for byte, its exit
 * codes, and what a failure leaves behind.
 *
 *   position_test <x7-position> <scratch dir>
 *
 * The paths come from the test overrides the program documents (X7P_*).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define FB_W		640
#define FB_H		480
#define FB_PITCH	(FB_W * 2)
#define PIC_MAX_BYTES	(8 + 320 * 240 * 2)

static const char *pos_bin;	/* the built x7-position */
static int fails;

static char root[200];
static char fb_file[400], scale_file[400], fifo_file[400], info_file[400];
static char data_dir[400], saves_dir[400];
static char state_file[600];	/* the state file the save should write */
/* the profile save_with() asks for; NULL = no --profile at all (main) */
static const char *test_profile;
/* --wait-ms for save_with(); NULL = none */
static const char *test_wait_ms;
/* --banner for save_with() */
static int test_banner;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

static double now_s(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* ---------------------------------------------------------------- files */

static int write_bytes(const char *path, const void *data, size_t len)
{
	const char *p = data;
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);

	if (fd < 0)
		return -1;
	while (len) {
		ssize_t n = write(fd, p, len);

		if (n <= 0) {
			close(fd);
			return -1;
		}
		p += n;
		len -= (size_t)n;
	}
	return close(fd);
}

static void write_text(const char *path, const char *text)
{
	write_bytes(path, text, strlen(text));
}

/* the whole file, up to len bytes; (size_t)-1 when it is not there */
static size_t read_bytes(const char *path, void *data, size_t len)
{
	ssize_t n;
	int fd = open(path, O_RDONLY);

	if (fd < 0)
		return (size_t)-1;
	n = read(fd, data, len);
	close(fd);
	return n < 0 ? (size_t)-1 : (size_t)n;
}

static int file_eq(const char *path, const char *text)
{
	char buf[1024];
	size_t n = read_bytes(path, buf, sizeof(buf));

	return n == strlen(text) && !memcmp(buf, text, n);
}

static int file_has(const char *path, const char *needle)
{
	char buf[4096];
	size_t n = read_bytes(path, buf, sizeof(buf) - 1);

	if (n == (size_t)-1)
		return 0;
	buf[n] = 0;
	return strstr(buf, needle) != NULL;
}

static int file_there(const char *path)
{
	return access(path, F_OK) == 0;
}

/* no position of any kind was written (the log may be: it is not one) */
static int nothing_saved(void)
{
	char path[600];

	snprintf(path, sizeof(path), "%s/system/positions", data_dir);
	return !file_there(path);
}

static void clean(void)
{
	char cmd[1200];

	/* everything but the FIFO, the screen file and the saves folder */
	snprintf(cmd, sizeof(cmd),
		 "find '%s' -mindepth 1 -maxdepth 1 ! -name emu.cmd ! -name fb "
		 "! -name saves -exec rm -rf {} +", root);
	if (system(cmd))
		printf("could not clean the scratch files\n");
	if (state_file[0])
		unlink(state_file);
	state_file[0] = 0;
	test_profile = NULL;
	test_wait_ms = NULL;
	test_banner = 0;
	setenv("X7P_WAIT_MS", "2000", 1);
	/* the fake screen is a plain file: no vscreeninfo ioctl, page 0 */
	setenv("X7P_YOFFSET", "0", 1);
}

/* ------------------------------------------------------------- the key */

/* an independent FNV-1a 64 */
static uint64_t fnv_str(const char *s)
{
	uint64_t h = 0xcbf29ce484222325ULL;
	const unsigned char *p = (const unsigned char *)s;

	for (; *p; p++)
		h = (h ^ *p) * 0x100000001b3ULL;
	return h;
}

/* the key: FNV-1a 64 of profile, a newline, folder, a newline and entry */
static uint64_t fnv(const char *profile, const char *folder, const char *entry)
{
	char text[900];

	snprintf(text, sizeof(text), "%s\n%s\n%s", profile, folder, entry);
	return fnv_str(text);
}

static void key_ofp(const char *profile, const char *folder, const char *entry,
		    char out[17])
{
	snprintf(out, 17, "%016llx",
		 (unsigned long long)fnv(profile, folder, entry));
}

/* the main profile's key, the default */
static void key_of(const char *folder, const char *entry, char out[17])
{
	key_ofp("main", folder, entry, out);
}

/* ------------------------------------------------------- the fake screen */

static void fb_fill(uint16_t page0, uint16_t page1)
{
	size_t len = (size_t)FB_PITCH * FB_H * 2;
	uint16_t *buf = malloc(len);
	int p, x, y;

	CHECK(buf != NULL);
	if (!buf)
		return;
	for (p = 0; p < 2; p++)
		for (y = 0; y < FB_H; y++)
			for (x = 0; x < FB_W; x++)
				buf[((size_t)p * FB_H + y) * FB_W + x] =
					p ? page1 : page0;
	CHECK(write_bytes(fb_file, buf, len) == 0);
	free(buf);
}

/* the top-left w x h of page 0 a value, everything else 0: a picture that
 * samples outside it would show a 0 */
static void fb_window(uint16_t v, int w, int h)
{
	size_t len = (size_t)FB_PITCH * FB_H * 2;
	uint16_t *buf = calloc(1, len);
	int x, y;

	CHECK(buf != NULL);
	if (!buf)
		return;
	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++)
			buf[(size_t)y * FB_W + x] = v;
	CHECK(write_bytes(fb_file, buf, len) == 0);
	free(buf);
}

/* ------------------------------------------------------ the fake emulator */

enum answer {
	ANS_RA_OK,	/* RetroArch: "last=save 99 ok" in the info file */
	ANS_RA_FAIL,	/* RetroArch: "last=save 99 fail" */
	ANS_PCSX_OK,	/* PCSX4All: only the state file changes */
	ANS_PCSX_LAST_OK,/* PCSX4All: last=save 99 ok, the result it now reports */
	ANS_PCSX_FAIL,	/* PCSX4All: nothing */
	ANS_IGNORE,	/* reads the command and says nothing */
	ANS_GONE,	/* PCSX4All: the state file is removed */
	ANS_PCSX_NEW	/* a new state file renamed over the old one */
};

/* some process has the state file open (only x7-position would, here) */
static int state_held(void)
{
	struct stat want, st;
	char path[600];
	DIR *proc, *fds;
	struct dirent *p, *f;
	int held = 0;

	if (stat(state_file, &want) || !(proc = opendir("/proc")))
		return 0;
	while (!held && (p = readdir(proc))) {
		if (p->d_name[0] < '1' || p->d_name[0] > '9')
			continue;
		snprintf(path, sizeof(path), "/proc/%s/fd", p->d_name);
		if (!(fds = opendir(path)))
			continue;
		while (!held && (f = readdir(fds))) {
			snprintf(path, sizeof(path), "/proc/%s/fd/%s",
				 p->d_name, f->d_name);
			held = !stat(path, &st) && S_ISREG(st.st_mode) &&
			       st.st_dev == want.st_dev &&
			       st.st_ino == want.st_ino;
		}
		closedir(fds);
	}
	closedir(proc);
	return held;
}

/* Start the fake emulator and wait until it has the FIFO open (the save
 * opens it for writing without blocking, which needs a reader). */
static pid_t emu_start(enum answer a)
{
	int ready[2];
	pid_t pid;

	CHECK(pipe(ready) == 0);
	pid = fork();
	if (pid == 0) {
		char buf[64];
		size_t len = 0;
		int fd;

		close(ready[0]);
		fd = open(fifo_file, O_RDONLY | O_NONBLOCK);
		if (write(ready[1], "x", 1) < 0)
			_exit(2);
		close(ready[1]);
		if (fd < 0)
			_exit(2);
		buf[0] = 0;
		while (len < sizeof(buf) - 1) {
			ssize_t n = read(fd, buf + len, sizeof(buf) - 1 - len);
			static int rounds;

			if (n > 0) {
				len += (size_t)n;
				buf[len] = 0;
				if (strchr(buf, '\n'))
					break;
			} else if ((n == 0 || errno == EAGAIN ||
				    errno == EINTR) && ++rounds < 1000) {
				usleep(10000);
			} else {
				break;	/* nobody wrote: the test fails on it */
			}
		}
		buf[len] = 0;
		fprintf(stderr, "emu %d got \"%s\"\n", (int)a, buf);
		/* exactly the one command x7-position sends */
		if (strcmp(buf, "SAVE_STATE_SLOT 99\n")) {
			printf("the command was \"%s\"\n", buf);
			_exit(3);
		}
		/* x7-position holds the old state while it waits: an inode
		 * with an open file keeps its number (FAT and exFAT make the
		 * numbers up, and a changed one reads as a new state) */
		if (a == ANS_PCSX_OK && !state_held()) {
			fprintf(stderr, "FAIL: the old state is not held open\n");
			_exit(6);
		}
		if (a == ANS_RA_OK || a == ANS_RA_FAIL ||
		    a == ANS_PCSX_LAST_OK) {
			const char *line = (a == ANS_RA_OK ||
					    a == ANS_PCSX_LAST_OK)
				? "last=save 99 ok\n" : "last=save 99 fail\n";
			int w = open(info_file, O_WRONLY | O_APPEND);

			if (w < 0)
				_exit(4);
			if (write(w, line, strlen(line)) < 0)
				_exit(4);
			close(w);
		}
		if (a == ANS_PCSX_NEW) {
			char tmp[620];
			int w;

			snprintf(tmp, sizeof(tmp), "%s.new", state_file);
			w = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
			if (w < 0 || write(w, "a new state", 11) < 0 ||
			    close(w) || rename(tmp, state_file))
				_exit(7);
		}
		if (a == ANS_GONE)
			unlink(state_file);
		if (a == ANS_RA_OK || a == ANS_PCSX_OK) {
			int w = open(state_file, O_WRONLY | O_APPEND);

			if (w < 0)
				_exit(5);
			if (write(w, "a new state", 11) < 0)
				_exit(5);
			close(w);
		}
		_exit(0);
	}
	close(ready[1]);
	{
		char c;

		if (read(ready[0], &c, 1) != 1)
			printf("the fake emulator did not start\n");
	}
	close(ready[0]);
	return pid;
}

static void emu_reap(pid_t pid)
{
	int st;

	waitpid(pid, &st, 0);
}

/* -------------------------------------------------------------- running */

/* x7-position with these arguments, ended by NULL; its exit code */
static int run_argv(char **argv)
{
	int st;
	pid_t pid = fork();

	if (pid == 0) {
		int null = open("/dev/null", O_WRONLY);

		if (null >= 0)
			dup2(null, 1);	/* its own words on stderr stay */
		execv(pos_bin, argv);
		_exit(127);
	}
	if (waitpid(pid, &st, 0) != pid)
		return -1;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int run_pos(const char *a1, ...)
{
	char *argv[16];
	int n = 0;
	const char *a;
	va_list ap;

	argv[n++] = (char *)pos_bin;
	va_start(ap, a1);
	for (a = a1; a && n < 15; a = va_arg(ap, const char *))
		argv[n++] = (char *)a;
	va_end(ap);
	argv[n] = NULL;
	return run_argv(argv);
}

/* a bounded copy, for paths of unknown length */
static void copy_path(char *dst, size_t len, const char *src)
{
	size_t n = strlen(src);

	if (n >= len)
		n = len - 1;
	memcpy(dst, src, n);
	dst[n] = 0;
}

/* The info file of a game: the emulator's name, the state pattern (as the
 * emulator writes it: %% for a percent, %d for the slot) and the file that
 * slot 99 then is. slot_path NULL: no state= line at all. */
static void info_make(const char *emu, const char *pattern, const char *slot_path)
{
	char text[1200];

	if (slot_path) {
		snprintf(text, sizeof(text), "emu=%s\nstate=%s\ncheats=\n",
			 emu, pattern);
		copy_path(state_file, sizeof(state_file), slot_path);
	} else {
		snprintf(text, sizeof(text), "emu=%s\ncheats=\n", emu);
		state_file[0] = 0;
	}
	write_text(info_file, text);
}

/* One save the fake emulator answers with `a`: run_pos's exit code */
static int save_with(enum answer a, const char *folder, const char *entry,
		     const char *extra)
{
	pid_t emu = emu_start(a);
	/* the list ends at a NULL: extra itself may be one, or "--boot" and
	 * then the end must follow it */
	char *argv[16];
	int n = 0, st;

	argv[n++] = (char *)pos_bin;
	argv[n++] = (char *)"save";
	if (test_profile) {
		argv[n++] = (char *)"--profile";
		argv[n++] = (char *)test_profile;
	}
	if (test_wait_ms) {
		argv[n++] = (char *)"--wait-ms";
		argv[n++] = (char *)test_wait_ms;
	}
	if (test_banner)
		argv[n++] = (char *)"--banner";
	argv[n++] = (char *)folder;
	argv[n++] = (char *)entry;
	/* the list ends at a NULL: extra itself may be one, or "--boot" and
	 * then the end must follow it */
	if (extra)
		argv[n++] = (char *)extra;
	argv[n] = NULL;
	st = run_argv(argv);

	emu_reap(emu);
	return st;
}

/* the usual game: RetroArch, a state file for slot 99 */
static void game_retroarch(void)
{
	char pattern[600], slot[600];

	snprintf(pattern, sizeof(pattern), "%s/Game.state%%d", saves_dir);
	snprintf(slot, sizeof(slot), "%s/Game.state99", saves_dir);
	info_make("retroarch", pattern, slot);
	write_text(slot, "an old state");
}

static void game_pcsx4all(void)
{
	char pattern[600], slot[600];

	snprintf(pattern, sizeof(pattern), "%s/SLUS.00000.%%d.sav", saves_dir);
	snprintf(slot, sizeof(slot), "%s/SLUS.00000.99.sav", saves_dir);
	info_make("pcsx4all", pattern, slot);
	write_text(slot, "an old state");
}

/* ----------------------------------------------------- the picture format */

struct pic {
	unsigned char raw[PIC_MAX_BYTES];
	size_t len;
	int w, h;
};

static int pic_load(struct pic *p, const char *folder, const char *entry)
{
	char key[17], path[600];

	key_of(folder, entry, key);
	snprintf(path, sizeof(path), "%s/system/positions/%s.x7th",
		 data_dir, key);
	p->len = read_bytes(path, p->raw, sizeof(p->raw));
	if (p->len == (size_t)-1 || p->len < 8 || memcmp(p->raw, "X7TH", 4))
		return -1;
	p->w = p->raw[4] | p->raw[5] << 8;
	p->h = p->raw[6] | p->raw[7] << 8;
	if (p->w <= 0 || p->h <= 0 ||
	    p->len != 8 + (size_t)p->w * (size_t)p->h * 2)
		return -1;
	return 0;
}

static uint16_t pic_at(const struct pic *p, int x, int y)
{
	size_t o = 8 + ((size_t)y * p->w + x) * 2;

	return (uint16_t)(p->raw[o] | p->raw[o + 1] << 8);
}

static int pic_uniform(const struct pic *p, uint16_t v)
{
	int x, y;

	for (y = 0; y < p->h; y++)
		for (x = 0; x < p->w; x++)
			if (pic_at(p, x, y) != v)
				return 0;
	return 1;
}

/* one picture fixture: the scaler's line (or "off") and the size the doc
 * gives for it; fb_window() has put a mark in the top-left frame */
static void picture_case(const char *scale, int want_w, int want_h,
			 int src_w, int src_h)
{
	struct pic p;

	clean();
	game_retroarch();
	write_text(scale_file, scale);
	fb_window(0xabcd, src_w, src_h);
	CHECK(save_with(ANS_RA_OK, "roms/gba", "Game.gba", NULL) == 0);
	if (pic_load(&p, "roms/gba", "Game.gba")) {
		CHECK(0);
		return;
	}
	CHECK(p.w == want_w);
	CHECK(p.h == want_h);
	CHECK(pic_uniform(&p, 0xabcd));
}

/* ---------------------------------------------------------------- tests */

static void test_usage(void)
{
	clean();
	CHECK(run_pos(NULL, NULL, NULL, NULL) == 2);
	CHECK(run_pos("save", NULL, NULL, NULL) == 2);
	CHECK(run_pos("save", "a", NULL, NULL) == 2);
	CHECK(run_pos("bogus", "a", "b", NULL) == 2);
	CHECK(run_pos("clear", "a", "b", "extra", NULL) == 2);
	CHECK(run_pos("save", "a", "b", "--boot", "extra", NULL) == 2);
	CHECK(run_pos("save", "a", "b", "--nope", NULL) == 2);
	/* a folder that would forge a record line, or is empty */
	CHECK(run_pos("save", "", "b", NULL) == 2);
	CHECK(run_pos("save", "a\nb", "c", NULL) == 2);
	CHECK(run_pos("save", "a", "b\tc", NULL) == 2);
	/* the profile: main or child, before the folder, a value it needs */
	CHECK(run_pos("save", "--profile", "other", "a", "b", NULL) == 2);
	CHECK(run_pos("save", "--profile", NULL) == 2);
	CHECK(run_pos("clear", "--profile", "x", "a", "b", NULL) == 2);
	CHECK(run_pos("save", "a", "b", "--profile", "child", NULL) == 2);
	/* --wait-ms: save only, 100..10000 */
	CHECK(run_pos("save", "--wait-ms", "50", "a", "b", NULL) == 2);
	CHECK(run_pos("save", "--wait-ms", "20000", "a", "b", NULL) == 2);
	CHECK(run_pos("save", "--wait-ms", "abc", "a", "b", NULL) == 2);
	CHECK(run_pos("clear", "--wait-ms", "500", "a", "b", NULL) == 2);
}

static void test_no_game(void)
{
	clean();
	unlink(info_file);
	CHECK(run_pos("save", "a", "b", NULL) == 1);
	CHECK(nothing_saved());
}

static void test_picture_page(void)
{
	struct pic p;

	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(0x1234, 0x5678);

	CHECK(save_with(ANS_RA_OK, "roms/nes", "Game.nes", NULL) == 0);
	if (!pic_load(&p, "roms/nes", "Game.nes")) {
		CHECK(p.w == 320);
		CHECK(p.h == 240);
		CHECK(pic_uniform(&p, 0x1234));
	}

	/* the page patch 0020 flipped to */
	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(0x1234, 0x5678);
	setenv("X7P_YOFFSET", "480", 1);
	CHECK(save_with(ANS_RA_OK, "roms/nes", "Game.nes", NULL) == 0);
	if (!pic_load(&p, "roms/nes", "Game.nes"))
		CHECK(pic_uniform(&p, 0x5678));
}

static void test_picture_scale(void)
{
	/* the doc's examples: the frame keeps its shape in 320x240 */
	picture_case("240 160 640 480 0 0 smooth\n", 320, 213, 240, 160);
	picture_case("160 144 640 480 0 0 sharp\n", 266, 240, 160, 144);
	picture_case("256 224 548 480 46 0 smooth\n", 274, 240, 256, 224);
	/* 4:3 fills it exactly */
	picture_case("320 240 640 480 0 0 smooth\n", 320, 240, 320, 240);
	/* no scaler line at all: the whole page */
	clean();
	game_retroarch();
	unlink(scale_file);
	fb_fill(0x1111, 0x2222);
	{
		struct pic p;

		CHECK(save_with(ANS_RA_OK, "roms/nes", "Game.nes", NULL) == 0);
		if (!pic_load(&p, "roms/nes", "Game.nes")) {
			CHECK(p.w == 320 && p.h == 240);
			CHECK(pic_uniform(&p, 0x1111));
		}
	}
}

static void test_record(void)
{
	char key[17], path[600], want[600], buf[600];
	long long saved, before, after;
	size_t n;

	CHECK(fnv_str("hello") == 0xa430d84680aabd0bULL);	/* FNV-1a 64's vector */

	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(0x1234, 0x5678);
	before = (long long)time(NULL);
	CHECK(save_with(ANS_RA_OK, "roms/nes", "Game.nes", NULL) == 0);
	after = (long long)time(NULL);

	key_of("roms/nes", "Game.nes", key);
	snprintf(path, sizeof(path), "%s/system/positions/%s.pos", data_dir, key);
	n = read_bytes(path, buf, sizeof(buf) - 1);
	CHECK(n != (size_t)-1);
	if (n == (size_t)-1)
		return;
	buf[n] = 0;
	snprintf(want, sizeof(want),
		 "profile=main\nfolder=roms/nes\nentry=Game.nes\nsaved=");
	CHECK(!strncmp(buf, want, strlen(want)));
	saved = atoll(buf + strlen(want));
	CHECK(saved >= before && saved <= after);
	/* the record is complete: one line per field, nothing after */
	CHECK(buf[n - 1] == '\n');
	{
		char *eol = strchr(buf + strlen(want), '\n');

		CHECK(eol != NULL && eol == buf + n - 1);
	}
	/* no temporary file is left */
	snprintf(path, sizeof(path), "%s/system/positions/%s.pos.tmp", data_dir, key);
	CHECK(!file_there(path));
}

/* A switcher pick's ".stale" is a frontend mark; the real x7-position
 * must remove it on any fresh save (including POWER's --boot) and clear. */
static void test_stale_marker(void)
{
	char key[17], path[600];

	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(9, 9);
	key_of("a", "b", key);
	snprintf(path, sizeof(path), "%s/system/positions/%s.stale", data_dir, key);

	/* a save first: clean() removed the positions folder */
	CHECK(save_with(ANS_RA_OK, "a", "b", NULL) == 0);
	write_text(path, "1\n");
	CHECK(file_there(path));
	CHECK(save_with(ANS_RA_OK, "a", "b", NULL) == 0);
	CHECK(!file_there(path));	/* a fresh save clears the mark */

	write_text(path, "1\n");
	CHECK(save_with(ANS_RA_OK, "a", "b", "--boot") == 0);
	CHECK(!file_there(path));	/* POWER's boot save clears it too */

	write_text(path, "1\n");
	CHECK(run_pos("clear", "a", "b", NULL) == 0);
	CHECK(!file_there(path));	/* and so does a clear */
}

static void test_retroarch_result(void)
{
	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(1, 1);
	/* a failed save writes nothing, not even a picture */
	CHECK(save_with(ANS_RA_FAIL, "a", "b", NULL) == 1);
	{
		char key[17], path[600];

		key_of("a", "b", key);
		snprintf(path, sizeof(path), "%s/system/positions/%s.pos", data_dir, key);
		CHECK(!file_there(path));
		snprintf(path, sizeof(path), "%s/system/positions/%s.x7th", data_dir, key);
		CHECK(!file_there(path));
	}
	/* the same save, but the info file already said ok: only the state
	 * file changing can be the result then */
	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(2, 2);
	{
		int fd = open(info_file, O_WRONLY | O_APPEND);

		if (fd >= 0) {
			if (write(fd, "last=save 99 ok\n", 16) < 0)
				printf("could not seed the info\n");
			close(fd);
		}
	}
	CHECK(save_with(ANS_RA_OK, "a", "b", NULL) == 0);
	/* ...and a fail after it is seen */
	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(3, 3);
	{
		int fd = open(info_file, O_WRONLY | O_APPEND);

		if (fd >= 0) {
			if (write(fd, "last=save 99 ok\n", 16) < 0)
				printf("could not seed the info\n");
			close(fd);
		}
	}
	CHECK(save_with(ANS_RA_FAIL, "a", "b", NULL) == 1);
}

static void test_pcsx4all(void)
{
	clean();
	game_pcsx4all();
	write_text(scale_file, "off\n");
	fb_fill(4, 4);
	/* no result line: the state file changing is the save */
	CHECK(save_with(ANS_PCSX_OK, "a", "b", NULL) == 0);
	CHECK(save_with(ANS_PCSX_FAIL, "a", "b", NULL) == 1);
}

/* the POWER save of a PCSX4All game: last=save 99 ok is its answer, the
 * state file does not change (it was written before), but the position
 * and the boot marker must still be written for the next start */
static void test_pcsx4all_last(void)
{
	char key[17], path[600];

	clean();
	game_pcsx4all();
	write_text(scale_file, "off\n");
	fb_fill(9, 9);
	CHECK(save_with(ANS_PCSX_LAST_OK, "a", "b", "--boot") == 0);
	key_of("a", "b", key);
	snprintf(path, sizeof(path), "%s/system/positions/%s.pos", data_dir, key);
	CHECK(file_there(path));
	snprintf(path, sizeof(path), "%s/system/positions/boot-resume", data_dir);
	CHECK(file_there(path));
}

static void test_pattern_percent(void)
{
	char dir[400], pattern[400], slot[400];

	/* a % in a path is %% in the info file: the watched file is the
	 * expanded one */
	clean();
	snprintf(dir, sizeof(dir), "%s/sa%%ves", root);
	mkdir(dir, 0755);
	snprintf(pattern, sizeof(pattern), "%s/sa%%%%ves/Game.state%%d", root);
	snprintf(slot, sizeof(slot), "%s/sa%%ves/Game.state99", root);
	info_make("pcsx4all", pattern, slot);
	write_text(slot, "old");
	write_text(scale_file, "off\n");
	fb_fill(5, 5);
	CHECK(save_with(ANS_PCSX_OK, "a", "b", NULL) == 0);
}

static void test_hang(void)
{
	double t0, t;
	int st;

	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(6, 6);
	setenv("X7P_WAIT_MS", "300", 1);
	t0 = now_s();
	st = save_with(ANS_IGNORE, "a", "b", NULL);
	t = now_s() - t0;
	CHECK(st == 1);
	CHECK(t >= 0.3 && t < 5.0);
	if (t < 0.3)
		printf("  it gave up after %.2f s\n", t);
}

static void test_boot_and_clear(void)
{
	char key_a[17], key_b[17], path[600], buf[64];
	size_t n;

	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(7, 7);
	CHECK(save_with(ANS_RA_OK, "a", "b", "--boot") == 0);
	key_of("a", "b", key_a);
	snprintf(path, sizeof(path), "%s/system/positions/boot-resume", data_dir);
	n = read_bytes(path, buf, sizeof(buf) - 1);
	CHECK(n != (size_t)-1);
	if (n != (size_t)-1) {
		buf[n] = 0;
		/* one line: the key and its newline, nothing else */
		CHECK(n == 17 && !memcmp(buf, key_a, 16) && buf[16] == '\n');
	}

	/* a clear of another game leaves the marker */
	key_of("c", "d", key_b);
	CHECK(run_pos("clear", "c", "d", NULL) == 0);
	CHECK(file_there(path));
	/* this game's clear removes record, picture and marker */
	snprintf(path, sizeof(path), "%s/system/positions/%s.pos", data_dir, key_a);
	CHECK(file_there(path));
	CHECK(run_pos("clear", "a", "b", NULL) == 0);
	CHECK(!file_there(path));
	snprintf(path, sizeof(path), "%s/system/positions/%s.x7th", data_dir, key_a);
	CHECK(!file_there(path));
	snprintf(path, sizeof(path), "%s/system/positions/boot-resume", data_dir);
	CHECK(!file_there(path));

	/* a save without --boot writes no marker */
	game_retroarch();
	fb_fill(8, 8);
	CHECK(save_with(ANS_RA_OK, "a", "b", NULL) == 0);
	CHECK(!file_there(path));
}

/* The profile is part of the key and of the record: the same game saved in
 * the main and the child profile are two positions, and a clear takes only
 * its own. */
static void test_profiles(void)
{
	char key_m[17], key_c[17], path[600], buf[600];
	size_t n;

	/* the keys, from an independent computation of the FNV-1a 64 */
	key_ofp("main", "roms/nes", "Game.nes", key_m);
	key_ofp("child", "roms/nes", "Game.nes", key_c);
	CHECK(!strcmp(key_m, "86137fd89cd70f78"));
	CHECK(!strcmp(key_c, "e488500e8d497e41"));

	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(0x0a0a, 0x0b0b);
	test_profile = "child";
	CHECK(save_with(ANS_RA_OK, "roms/nes", "Game.nes", NULL) == 0);
	test_profile = NULL;
	snprintf(path, sizeof(path), "%s/system/positions/%s.pos", data_dir, key_c);
	n = read_bytes(path, buf, sizeof(buf) - 1);
	CHECK(n != (size_t)-1);
	if (n != (size_t)-1) {
		buf[n] = 0;
		static const char want[] =
			"profile=child\nfolder=roms/nes\nentry=Game.nes\nsaved=";

		CHECK(!strncmp(buf, want, sizeof(want) - 1));
	}
	snprintf(path, sizeof(path), "%s/system/positions/%s.pos", data_dir, key_m);
	CHECK(!file_there(path));		/* not the main profile's */

	/* the main one beside it */
	CHECK(save_with(ANS_RA_OK, "roms/nes", "Game.nes", NULL) == 0);
	CHECK(file_there(path));
	/* --profile main is the default spelled out: the same key */
	test_profile = "main";
	CHECK(save_with(ANS_RA_OK, "roms/nes", "Game.nes", NULL) == 0);
	test_profile = NULL;

	/* clear: only the profile asked for, and its boot marker */
	test_profile = "child";
	CHECK(save_with(ANS_RA_OK, "roms/nes", "Game.nes", "--boot") == 0);
	test_profile = NULL;
	snprintf(path, sizeof(path), "%s/system/positions/boot-resume", data_dir);
	CHECK(file_has(path, key_c));
	CHECK(run_pos("clear", "roms/nes", "Game.nes", NULL) == 0);	/* main */
	CHECK(file_has(path, key_c));		/* the child marker stays */
	snprintf(path, sizeof(path), "%s/system/positions/%s.pos", data_dir, key_c);
	CHECK(file_there(path));
	snprintf(path, sizeof(path), "%s/system/positions/%s.pos", data_dir, key_m);
	CHECK(!file_there(path));
	CHECK(run_pos("clear", "--profile", "child", "roms/nes", "Game.nes",
		      NULL) == 0);
	snprintf(path, sizeof(path), "%s/system/positions/%s.pos", data_dir, key_c);
	CHECK(!file_there(path));
	snprintf(path, sizeof(path), "%s/system/positions/%s.x7th", data_dir, key_c);
	CHECK(!file_there(path));
	snprintf(path, sizeof(path), "%s/system/positions/boot-resume", data_dir);
	CHECK(!file_there(path));
}

/* A core without states: no state= line. It fails at once, and nothing is
 * sent to the emulator - the power key must not wait for an answer that
 * cannot come. */
static void test_no_state_line(void)
{
	char buf[64];
	double t0, t;
	int rd, st;

	clean();
	game_retroarch();
	write_text(info_file, "emu=retroarch\ncheats=\n");
	write_text(scale_file, "off\n");
	fb_fill(9, 9);
	rd = open(fifo_file, O_RDONLY | O_NONBLOCK);
	CHECK(rd >= 0);
	t0 = now_s();
	st = run_pos("save", "a", "b", NULL);
	t = now_s() - t0;
	CHECK(st == 1);
	CHECK(t < 1.0);
	CHECK(rd >= 0 && read(rd, buf, sizeof(buf)) <= 0);	/* nothing sent */
	if (rd >= 0)
		close(rd);
	CHECK(nothing_saved());
	/* PCSX4All the same */
	write_text(info_file, "emu=pcsx4all\ncheats=\n");
	rd = open(fifo_file, O_RDONLY | O_NONBLOCK);
	CHECK(run_pos("save", "a", "b", NULL) == 1);
	CHECK(rd >= 0 && read(rd, buf, sizeof(buf)) <= 0);
	if (rd >= 0)
		close(rd);
	CHECK(nothing_saved());
}

/* The switcher log (the frontend's stderr is on tty1, under the picture): every
 * failure leaves one line saying why, a save one line too; the file is
 * bounded; and a data folder that cannot take it costs nothing. */
static void test_log(void)
{
	char path[600], big[2048], buf[70000], cmd[1400];
	size_t n;
	int i, fd;

	snprintf(path, sizeof(path), "%s/system/logs/switcher.log", data_dir);

	/* no state= line: the reason is in the log */
	clean();
	game_retroarch();
	write_text(info_file, "emu=retroarch\ncheats=\n");
	write_text(scale_file, "off\n");
	fb_fill(13, 13);
	CHECK(run_pos("save", "a", "b", NULL) == 1);
	CHECK(file_has(path, "x7-position: FAILED: the game did not save its state"));
	CHECK(file_has(path, "has no state= line"));
	CHECK(file_has(path, "save a/b profile=main"));

	/* no game at all */
	clean();
	unlink(info_file);
	CHECK(run_pos("save", "a", "b", NULL) == 1);
	CHECK(file_has(path, "no game is running"));

	/* no answer in time: the wait and the state file are named */
	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(14, 14);
	setenv("X7P_WAIT_MS", "300", 1);
	CHECK(save_with(ANS_IGNORE, "a", "b", NULL) == 1);
	CHECK(file_has(path, "no answer in 300 ms"));

	/* the fake screen cannot be opened */
	clean();
	game_retroarch();
	unlink(fb_file);
	CHECK(run_pos("save", "a", "b", NULL) == 1);
	CHECK(file_has(path, "cannot open the screen"));
	fb_fill(0, 0);

	/* a save leaves its line: the picture, the frame, the time */
	clean();
	game_retroarch();
	write_text(scale_file, "240 160 640 480 0 0 smooth\n");
	fb_window(0x1111, 240, 160);
	CHECK(save_with(ANS_RA_OK, "a", "b", NULL) == 0);
	CHECK(file_has(path, "saved: picture 320x213 (frame 240x160, scaler on)"));

	/* bounded: a log past 48 KiB is cut to its end, whole lines, the new
	 * line last */
	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(15, 15);
	snprintf(cmd, sizeof(cmd), "mkdir -p '%s/system/logs'", data_dir);
	if (system(cmd))
		printf("could not make the log folder\n");
	memset(big, 'x', sizeof(big) - 1);
	big[sizeof(big) - 1] = 0;
	fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	CHECK(fd >= 0);
	for (i = 0; fd >= 0 && i < 50; i++)	/* 100 KiB of lines */
		if (dprintf(fd, "old line %d %s\n", i, big) < 0)
			break;
	if (fd >= 0)
		close(fd);
	CHECK(run_pos("save", "a", "b", "extra", NULL) == 2);	/* no log line: usage */
	CHECK(save_with(ANS_RA_OK, "a", "b", NULL) == 0);
	n = read_bytes(path, buf, sizeof(buf) - 1);
	CHECK(n != (size_t)-1 && n <= 48 * 1024);
	if (n != (size_t)-1 && n > 0) {
		buf[n] = 0;
		CHECK(strstr(buf, "x7-position: saved:") != NULL);
		CHECK(!strncmp(buf, "old line", 8));	/* cut at a line start */
		CHECK(strstr(buf, "old line 49") != NULL);	/* the end kept */
		CHECK(strstr(buf, "old line 0 ") == NULL);	/* the start gone */
	}
	snprintf(cmd, sizeof(cmd), "%s.tmp", path);
	CHECK(!file_there(cmd));

	/* a data folder that cannot take a log (system is a file: also true
	 * as root): the same exit, nothing else changes, no crash */
	clean();
	game_retroarch();
	write_text(info_file, "emu=retroarch\ncheats=\n");
	mkdir(data_dir, 0755);
	snprintf(cmd, sizeof(cmd), "%s/system", data_dir);
	write_text(cmd, "not a folder");
	CHECK(run_pos("save", "a", "b", NULL) == 1);
	CHECK(!file_there(path));
}

/* a state file that is gone after the command is no saved state, and no
 * reason to wait out the bound */
static void test_state_gone(void)
{
	double t0, t;
	int st;

	clean();
	game_pcsx4all();
	write_text(scale_file, "off\n");
	fb_fill(10, 10);
	setenv("X7P_WAIT_MS", "5000", 1);
	t0 = now_s();
	st = save_with(ANS_GONE, "a", "b", NULL);
	t = now_s() - t0;
	CHECK(st == 1);
	CHECK(t < 3.0);			/* seen as it went, not at the bound */
	CHECK(nothing_saved());
}

/* a nearly full card: the replaced state's space is free again before the
 * picture and the record are written (position_wrap.c) */
static void test_near_full_card(void)
{
	clean();
	game_retroarch();
	setenv("X7P_NEAR_FULL", "1", 1);
	CHECK(save_with(ANS_PCSX_NEW, "a", "b", NULL) == 0);
	CHECK(!nothing_saved());
	unsetenv("X7P_NEAR_FULL");
}

/* --wait-ms: the bound is the option's */
static void test_wait_option(void)
{
	double t0, t;
	int st;

	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(11, 11);
	test_wait_ms = "400";
	setenv("X7P_WAIT_MS", "9000", 1);	/* the option wins */
	t0 = now_s();
	st = save_with(ANS_IGNORE, "a", "b", NULL);
	t = now_s() - t0;
	CHECK(st == 1);
	CHECK(t >= 0.4 && t < 3.0);
	CHECK(nothing_saved());

	/* an old state that cannot be opened (a damaged card) is still the
	 * old one: untouched, it is no new save */
	{
		char slot[600];

		clean();
		game_retroarch();
		snprintf(slot, sizeof(slot), "%s/Game.state99", saves_dir);
		CHECK(chmod(slot, 0200) == 0);
		CHECK(save_with(ANS_IGNORE, "a", "b", NULL) == 1);
		CHECK(nothing_saved());
		CHECK(chmod(slot, 0644) == 0);
	}
}

/* A stand-in game process: named like the emulators, so that --banner finds
 * and stops it */
static pid_t fake_game(void)
{
	pid_t pid = fork();

	if (pid == 0) {
		prctl(PR_SET_NAME, "x7ptest-emu", 0, 0, 0);
		for (;;)
			pause();
	}
	return pid;
}

/* 'S', 'T'... of a process: the field after its name in /proc/<pid>/stat */
static char proc_state(pid_t pid)
{
	char path[64], buf[256], *p;
	size_t n;

	snprintf(path, sizeof(path), "/proc/%d/stat", (int)pid);
	n = read_bytes(path, buf, sizeof(buf) - 1);
	if (n == (size_t)-1)
		return 0;
	buf[n] = 0;
	p = strrchr(buf, ')');
	return p && p[1] == ' ' ? p[2] : 0;
}

/* one row of the fake screen's first page */
static int fb_row0(int y, uint16_t *row)
{
	int fd = open(fb_file, O_RDONLY);
	ssize_t n = fd >= 0 ? pread(fd, row, FB_PITCH, (off_t)y * FB_PITCH) : -1;

	if (fd >= 0)
		close(fd);
	return n == FB_PITCH ? 0 : -1;
}

/* The picture is taken before the bar and has none; the bar is drawn on the
 * page shown, across the middle of the frame; the game is stopped (nothing
 * draws over the bar, the power-off continues it). Without --banner none of
 * it. A save that fails stops the game and draws the bar too. */
static void test_banner_run(void)
{
	struct pic p;
	uint16_t row[FB_W];
	pid_t game;
	int x, white = 0, black = 0, tries;

	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(0x1111, 0x2222);
	game = fake_game();
	usleep(100000);
	CHECK(save_with(ANS_RA_OK, "a", "b", NULL) == 0);	/* no --banner */
	usleep(50000);
	CHECK(proc_state(game) != 'T');				/* it runs on */
	CHECK(fb_row0(240, row) == 0);
	for (x = 0; x < FB_W; x++)
		CHECK(row[x] == 0x1111);			/* the page untouched */

	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(0x1111, 0x2222);
	test_banner = 1;
	CHECK(save_with(ANS_RA_OK, "a", "b", "--boot") == 0);
	test_banner = 0;
	for (tries = 0; tries < 20 && proc_state(game) != 'T'; tries++)
		usleep(20000);
	CHECK(proc_state(game) == 'T');
	if (!pic_load(&p, "a", "b"))
		CHECK(pic_uniform(&p, 0x1111));			/* no bar in the picture */
	else
		CHECK(0);
	CHECK(fb_row0(240, row) == 0);
	for (x = 0; x < FB_W; x++) {
		white += row[x] == 0xffff;
		black += row[x] == 0x0000;
	}
	CHECK(white > 20);				/* letters... */
	CHECK(black > 200);				/* ...in a dark bar */
	CHECK(white + black == FB_W);
	CHECK(fb_row0(5, row) == 0 && row[100] == 0x1111);	/* the rest is the game's */

	/* the bar goes on the page shown (yoffset 480) and in the scaler's
	 * frame: 240x160 of the top-left, nothing outside it. The game was
	 * stopped before the page was chosen, so no flip comes after */
	kill(game, SIGCONT);
	usleep(50000);
	clean();
	game_retroarch();
	write_text(scale_file, "240 160 640 480 0 0 smooth\n");
	fb_fill(0x1111, 0x2222);
	setenv("X7P_YOFFSET", "480", 1);
	test_banner = 1;
	CHECK(save_with(ANS_RA_OK, "a", "b", NULL) == 0);
	test_banner = 0;
	for (tries = 0; tries < 20 && proc_state(game) != 'T'; tries++)
		usleep(20000);
	CHECK(proc_state(game) == 'T');
	{
		int fd = open(fb_file, O_RDONLY), y2;
		uint16_t r2[FB_W];

		white = black = 0;
		for (y2 = 480 + 80; fd >= 0 && y2 == 480 + 80; y2++) {
			CHECK(pread(fd, r2, FB_PITCH, (off_t)y2 * FB_PITCH) == FB_PITCH);
			for (x = 0; x < 240; x++) {
				white += r2[x] == 0xffff;
				black += r2[x] == 0x0000;
			}
			CHECK(white + black == 240);	/* the bar spans the frame */
			CHECK(r2[300] == 0x2222);	/* ...and stops at it */
		}
		if (fd >= 0) {
			CHECK(pread(fd, r2, FB_PITCH, (off_t)240 * FB_PITCH) == FB_PITCH);
			CHECK(r2[100] == 0x1111);	/* the hidden page: not drawn on */
			close(fd);
		}
		CHECK(white > 10 && black > 100);
	}
	setenv("X7P_YOFFSET", "0", 1);

	/* a failed save: the game is stopped and the bar says it is going off */
	kill(game, SIGCONT);
	usleep(50000);
	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(0x1111, 0x2222);
	test_banner = 1;
	CHECK(save_with(ANS_RA_FAIL, "a", "b", NULL) == 1);
	test_banner = 0;
	for (tries = 0; tries < 20 && proc_state(game) != 'T'; tries++)
		usleep(20000);
	CHECK(proc_state(game) == 'T');
	CHECK(fb_row0(240, row) == 0 && (row[300] == 0xffff || row[300] == 0x0000));
	kill(game, SIGKILL);
	waitpid(game, NULL, 0);
}

/* a link planted where the temporary file goes is not followed */
static void test_tmp_link(void)
{
	char key[17], tmp[600], target[600], buf[64];
	size_t n;

	clean();
	game_retroarch();
	write_text(scale_file, "off\n");
	fb_fill(12, 12);
	key_of("a", "b", key);
	snprintf(tmp, sizeof(tmp), "%s/system/positions", data_dir);
	{
		char cmd[1400];

		snprintf(cmd, sizeof(cmd), "mkdir -p '%s'", tmp);
		if (system(cmd))
			printf("could not make the positions folder\n");
	}
	snprintf(target, sizeof(target), "%s/victim", root);
	write_text(target, "keep");
	snprintf(tmp, sizeof(tmp), "%s/system/positions/%s.pos.tmp", data_dir, key);
	CHECK(symlink(target, tmp) == 0);
	CHECK(save_with(ANS_RA_OK, "a", "b", NULL) == 0);
	n = read_bytes(target, buf, sizeof(buf));
	CHECK(n == 4 && !memcmp(buf, "keep", 4));	/* the link's target is untouched */
	snprintf(tmp, sizeof(tmp), "%s/system/positions/%s.pos", data_dir, key);
	CHECK(file_has(tmp, "profile=main"));
}

/* the picture keeps the frame's shape: one more, to see the header is the
 * real size and not the bound */
static void test_picture_shape(void)
{
	struct pic p;

	clean();
	game_retroarch();
	write_text(scale_file, "320 240 640 480 0 0 smooth\n");
	fb_window(0x2222, 320, 240);
	CHECK(save_with(ANS_RA_OK, "x", "y", NULL) == 0);
	if (!pic_load(&p, "x", "y")) {
		CHECK(p.w == 320 && p.h == 240);
		/* the top-left corner and the last pixel of the window */
		CHECK(pic_at(&p, 0, 0) == 0x2222);
		CHECK(pic_at(&p, p.w - 1, p.h - 1) == 0x2222);
	} else {
		CHECK(0);
	}
}

int main(int argc, char **argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: position_test <x7-position> <scratch dir>\n");
		return 2;
	}
	pos_bin = argv[1];
	snprintf(root, sizeof(root), "%s", argv[2]);
	snprintf(fb_file, sizeof(fb_file), "%s/fb", root);
	snprintf(scale_file, sizeof(scale_file), "%s/scale", root);
	snprintf(fifo_file, sizeof(fifo_file), "%s/emu.cmd", root);
	snprintf(info_file, sizeof(info_file), "%s/emu.info", root);
	snprintf(data_dir, sizeof(data_dir), "%s/data", root);
	snprintf(saves_dir, sizeof(saves_dir), "%s/saves", root);

	if (mkdir(root, 0755) && errno != EEXIST) {
		perror(root);
		return 1;
	}
	mkdir(saves_dir, 0755);
	if (mkfifo(fifo_file, 0600) && errno != EEXIST) {
		perror("mkfifo");
		return 1;
	}
	setenv("X7P_DATA", data_dir, 1);
	setenv("X7P_FB", fb_file, 1);
	setenv("X7P_SCALE", scale_file, 1);
	setenv("X7P_EMU_CMD", fifo_file, 1);
	setenv("X7P_EMU_INFO", info_file, 1);
	/* --banner stops processes of this name only, not a RetroArch that is
	 * open on the machine running the tests */
	setenv("X7P_EMU_COMM", "x7ptest-emu", 1);

	test_usage();
	test_no_game();
	test_picture_page();
	test_picture_scale();
	test_record();
	test_stale_marker();
	test_retroarch_result();
	test_pcsx4all();
	test_pcsx4all_last();
	test_pattern_percent();
	test_hang();
	test_boot_and_clear();
	test_profiles();
	test_no_state_line();
	test_state_gone();
	test_wait_option();
	test_near_full_card();
	test_tmp_link();
	test_banner_run();
	test_log();
	test_picture_shape();

	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}
