// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * tftest - x7-tfdriver.so the way TreeFrogUI's native ports use it: dlopen,
 * video_drivers_init, video_driver_disp_frame, sound_driver_*, and the
 * buttons from the /tmp/joy_key shared memory word.
 *
 *   tftest --host DRIVER    (tests/ports/run-tests.sh) against the test build
 *                           of the driver: X7TF_FB (a 640x960x2 file),
 *                           X7TF_INPUT (a directory with the FIFO event0),
 *                           X7TF_JOYKEY, X7TF_PCM. Exit status 0 = pass.
 *   tftest --device [DRIVER]  on the console (default /usr/lib/x7-tfdriver.so):
 *                           colour bars and a square that moves with the
 *                           D-pad, a 440 Hz tone at each press of A, the
 *                           joy_key bits printed as they change; SELECT+START
 *                           ends it (or 60 s).
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int (*v_init)(void);
static void (*v_deinit)(void);
static int (*v_disp)(void *, int, int, int);
static int (*s_init)(void *, int, int);
static int (*s_play)(const void *, int);
static int (*s_deinit)(void);
static int (*shown_page)(void);

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL: " __VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

static void *load(const char *path)
{
	void *h = dlopen(path, RTLD_NOW | RTLD_GLOBAL);

	if (!h) {
		printf("FAIL: dlopen %s: %s\n", path, dlerror());
		exit(1);
	}
	*(void **)&v_init = dlsym(h, "video_drivers_init");
	*(void **)&v_deinit = dlsym(h, "video_driver_deinit");
	*(void **)&v_disp = dlsym(h, "video_driver_disp_frame");
	*(void **)&s_init = dlsym(h, "sound_driver_init");
	*(void **)&s_play = dlsym(h, "sound_driver_playframe");
	*(void **)&s_deinit = dlsym(h, "sound_driver_deinit");
	*(void **)&shown_page = dlsym(h, "x7tf_test_shown_page");
	if (!v_init || !v_deinit || !v_disp || !s_init || !s_play || !s_deinit) {
		printf("FAIL: %s lacks a driver function\n", path);
		exit(1);
	}
	return h;
}

/* the ports' joykey_init(): attach, read-only use */
static volatile uint32_t *joykey_attach(const char *path)
{
	key_t key = ftok(path, 'a');
	int id;
	void *m;

	if (key == (key_t)-1)
		return NULL;
	id = shmget(key, 4, 0666);
	if (id < 0)
		return NULL;
	m = shmat(id, NULL, 0);
	return m == (void *)-1 ? NULL : m;
}

static uint16_t pat(unsigned x, unsigned y)
{
	return (uint16_t)(0x8000u | ((x * 7u + y * 131u) & 0x7fffu));
}

static uint16_t *frame(unsigned w, unsigned h, unsigned pitch_px)
{
	uint16_t *f = calloc((size_t)pitch_px * h, 2);
	unsigned x, y;

	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++)
			f[y * pitch_px + x] = pat(x, y);
	return f;
}

/* ------------------------------------------------------------------ --host */

static int fbfd;			/* the fake framebuffer, read back */

static uint16_t px(unsigned page, unsigned x, unsigned y)
{
	uint16_t v;

	if (pread(fbfd, &v, 2, ((off_t)page * 480 + y) * 1280 + x * 2) != 2)
		return 0xdead;
	return v;
}

/* a frame of w x h shown at (ox, oy) size ow x oh, nearest pixel */
static void check_frame(const char *what, unsigned w, unsigned h, unsigned ox,
			unsigned oy, unsigned ow, unsigned oh)
{
	unsigned page = shown_page ? (unsigned)shown_page() : 0;
	unsigned x, y, bad = 0, first_x = 0, first_y = 0;

	for (y = 0; y < 480; y++)
		for (x = 0; x < 640; x++) {
			uint16_t want = 0;
			if (x >= ox && x < ox + ow && y >= oy && y < oy + oh)
				want = pat((unsigned)((uint64_t)(x - ox) * w / ow),
					   (unsigned)((uint64_t)(y - oy) * h / oh));
			if (px(page, x, y) != want && !bad++) {
				first_x = x;
				first_y = y;
			}
		}
	CHECK(!bad, "%s: %u pixels wrong on page %u, first at %u,%u (0x%04x, want 0x%04x)",
	      what, bad, page, first_x, first_y, px(page, first_x, first_y),
	      first_x >= ox && first_y >= oy && first_x < ox + ow && first_y < oy + oh ?
	      pat((unsigned)((uint64_t)(first_x - ox) * w / ow),
		  (unsigned)((uint64_t)(first_y - oy) * h / oh)) : 0);
	if (!bad)
		printf("ok: %s\n", what);
}

static void show(const char *what, unsigned w, unsigned h, unsigned pitch_px,
		 unsigned ox, unsigned oy, unsigned ow, unsigned oh)
{
	uint16_t *f = frame(w, h, pitch_px);
	int before = shown_page ? shown_page() : 0;
	int r = v_disp(f, (int)w, (int)h, (int)(pitch_px * 2));

	CHECK(r == 0, "%s: disp_frame returned %d", what, r);
	CHECK(!shown_page || shown_page() != before, "%s: no page flip", what);
	check_frame(what, w, h, ox, oy, ow, oh);
	free(f);
}

static void ev(int fd, unsigned type, unsigned code, int value)
{
	struct input_event e[2];

	memset(e, 0, sizeof(e));
	e[0].type = (uint16_t)type;
	e[0].code = (uint16_t)code;
	e[0].value = value;
	e[1].type = EV_SYN;
	if (write(fd, e, sizeof(e)) != (ssize_t)sizeof(e))
		printf("FAIL: write to the fake event device: %s\n", strerror(errno));
}

/* the shared word, once it settles on want (1 s at most) */
static uint32_t wait_word(volatile uint32_t *w, uint32_t want)
{
	int i;

	for (i = 0; i < 200 && *w != want; i++)
		usleep(5000);
	return *w;
}

static void check_keys(volatile uint32_t *w, int fd, const char *what, unsigned type,
		       unsigned code, int value, uint32_t want)
{
	uint32_t got;

	ev(fd, type, code, value);
	got = wait_word(w, want);
	CHECK(got == want, "buttons: %s: 0x%04x, want 0x%04x", what, got, want);
	if (got == want)
		printf("ok: buttons: %s -> 0x%04x\n", what, got);
}

static int host(const char *driver)
{
	const char *fbpath = getenv("X7TF_FB"), *joy = getenv("X7TF_JOYKEY");
	const char *pcm = getenv("X7TF_PCM"), *indir = getenv("X7TF_INPUT");
	char evpath[512];
	volatile uint32_t *word;
	int evfd, pre, i;
	void *h;
	struct stat st;
	int16_t snd[480 * 2];

	if (!fbpath || !joy || !pcm || !indir) {
		printf("FAIL: X7TF_FB, X7TF_JOYKEY, X7TF_PCM and X7TF_INPUT must be set\n");
		return 1;
	}
	fbfd = open(fbpath, O_RDONLY);
	snprintf(evpath, sizeof(evpath), "%s/event0", indir);
	/* read-write: a writer stays, opening never blocks */
	evfd = open(evpath, O_RDWR);
	if (fbfd < 0 || evfd < 0) {
		printf("FAIL: open %s / %s\n", fbpath, evpath);
		return 1;
	}

	/* a segment left by a port that died (no one attached): taken over */
	{
		int fd = open(joy, O_RDONLY | O_CREAT, 0644);
		close(fd);
	}
	pre = shmget(ftok(joy, 'a'), 4, IPC_CREAT | IPC_EXCL | 0600);
	CHECK(pre >= 0, "could not leave a stale joy_key segment: %s", strerror(errno));

	h = load(driver);
	word = joykey_attach(joy);
	CHECK(word != NULL, "joy_key: no segment to attach after loading the driver");
	if (!word)
		return 1;

	/* --- the screen */
	CHECK(v_init() > 0, "video_drivers_init failed");
	CHECK(v_init() > 0, "video_drivers_init a second time failed");
	show("320x240 -> 2x", 320, 240, 320, 0, 0, 640, 480);
	show("320x240 again (the other page)", 320, 240, 320, 0, 0, 640, 480);
	show("640x480 -> 1:1, pitch 1300 px", 640, 480, 650, 0, 0, 640, 480);
	show("640x360 (16:9) -> letterbox", 640, 360, 640, 0, 60, 640, 360);
	show("256x224 -> 548x480 pillarbox", 256, 224, 256, 46, 0, 548, 480);
	show("400x300 -> fit 640x480", 400, 300, 400, 0, 0, 640, 480);
	show("160x144 -> fit 532x480", 160, 144, 160, 54, 0, 532, 480);
	{
		uint16_t *f = frame(700, 400, 700);
		CHECK(v_disp(f, 700, 400, 1400) < 0, "a 700x400 frame was not refused");
		CHECK(v_disp(NULL, 320, 240, 640) < 0, "a NULL frame was not refused");
		CHECK(v_disp(f, 320, 240, 100) < 0, "a pitch shorter than a row was not refused");
		CHECK(v_disp(f, 320, 240, 641) < 0, "an odd pitch was not refused");
		CHECK(v_disp((uint8_t *)f + 1, 320, 240, 640) < 0,
		      "a frame at an odd address was not refused");
		free(f);
	}
	v_deinit();
	{
		unsigned x, y, p, lit = 0;
		for (p = 0; p < 2; p++)
			for (y = 0; y < 480; y += 7)
				for (x = 0; x < 640; x += 5)
					lit += px(p, x, y) != 0;
		CHECK(!lit, "video_driver_deinit left %u pixels lit", lit);
		CHECK(!shown_page || shown_page() == 0, "video_driver_deinit left page %d shown",
		      shown_page ? shown_page() : 0);
	}
	CHECK(v_disp(snd, 2, 2, 4) < 0, "disp_frame after deinit was not refused");
	CHECK(v_init() > 0, "video_drivers_init after deinit failed");
	show("320x240 after a new init", 320, 240, 320, 0, 0, 640, 480);
	v_deinit();

	/* --- the sound: hwaudio's init, deinit, init cycle, 10 ms chunks */
	for (i = 0; i < 480 * 2; i++)
		snd[i] = (int16_t)(i * 37);
	CHECK(s_init(NULL, 48000, 2) >= 0, "sound_driver_init failed");
	CHECK(s_deinit() == 0, "sound_driver_deinit failed");
	CHECK(s_init(NULL, 48000, 2) >= 0, "sound_driver_init (again) failed");
	CHECK(s_play(snd, 480) == 480, "sound_driver_playframe did not take 480 frames");
	CHECK(s_play(snd, 480) == 480, "sound_driver_playframe (2nd) did not take 480 frames");
	s_deinit();
	CHECK(s_play(snd, 480) < 0, "playframe after deinit was not refused");
	CHECK(stat(pcm, &st) == 0 && st.st_size == 2 * 480 * 4,
	      "sound: %lld bytes written, want %d", (long long)st.st_size, 2 * 480 * 4);
	{
		int16_t back[480 * 2];
		FILE *f = fopen(pcm, "rb");
		CHECK(f && fread(back, 4, 480, f) == 480 && !memcmp(back, snd, sizeof(snd)),
		      "sound: the samples came out changed");
		if (f)
			fclose(f);
	}
	printf("ok: sound\n");

	/* --- the buttons, in TreeFrogUI's joy_key bits */
	CHECK(wait_word(word, 0) == 0, "buttons: not 0 at the start");
	check_keys(word, evfd, "A (BTN_EAST)", EV_KEY, BTN_EAST, 1, 1u << 13);
	check_keys(word, evfd, "+B (BTN_SOUTH)", EV_KEY, BTN_SOUTH, 1, 1u << 13 | 1u << 14);
	check_keys(word, evfd, "-A", EV_KEY, BTN_EAST, 0, 1u << 14);
	check_keys(word, evfd, "-B", EV_KEY, BTN_SOUTH, 0, 0);
	check_keys(word, evfd, "hat left", EV_ABS, ABS_HAT0X, -1, 1u << 7);
	check_keys(word, evfd, "hat right", EV_ABS, ABS_HAT0X, 1, 1u << 5);
	check_keys(word, evfd, "+hat up", EV_ABS, ABS_HAT0Y, -1, 1u << 5 | 1u << 2);
	check_keys(word, evfd, "hat centre", EV_ABS, ABS_HAT0X, 0, 1u << 2);
	check_keys(word, evfd, "hat down", EV_ABS, ABS_HAT0Y, 1, 1u << 3);
	check_keys(word, evfd, "hat y centre", EV_ABS, ABS_HAT0Y, 0, 0);
	check_keys(word, evfd, "D-pad left key", EV_KEY, BTN_DPAD_LEFT, 1, 1u << 7);
	check_keys(word, evfd, "-D-pad left key", EV_KEY, BTN_DPAD_LEFT, 0, 0);
	check_keys(word, evfd, "X (BTN_NORTH)", EV_KEY, BTN_NORTH, 1, 1u << 12);
	check_keys(word, evfd, "Y (BTN_WEST)", EV_KEY, BTN_WEST, 1, 1u << 12 | 1u << 15);
	check_keys(word, evfd, "-X -Y", EV_KEY, BTN_NORTH, 0, 1u << 15);
	check_keys(word, evfd, "-Y", EV_KEY, BTN_WEST, 0, 0);
	check_keys(word, evfd, "L1", EV_KEY, BTN_TL, 1, 1u << 10);
	check_keys(word, evfd, "R1", EV_KEY, BTN_TR, 1, 1u << 10 | 1u << 11);
	check_keys(word, evfd, "L2", EV_KEY, BTN_TL2, 1, 0xc00u | 1u << 8);
	check_keys(word, evfd, "R2", EV_KEY, BTN_TR2, 1, 0xf00u);
	check_keys(word, evfd, "SELECT", EV_KEY, BTN_SELECT, 1, 0xf01u);
	check_keys(word, evfd, "START (held: repeat)", EV_KEY, BTN_START, 2, 0xf03u);
	check_keys(word, evfd, "FN: not passed on", EV_KEY, BTN_MODE, 1, 0xf03u);
	check_keys(word, evfd, "VOL+: not passed on", EV_KEY, KEY_VOLUMEUP, 1, 0xf03u);
	check_keys(word, evfd, "POWER: not passed on", EV_KEY, KEY_POWER, 1, 0xf03u);
	check_keys(word, evfd, "-START", EV_KEY, BTN_START, 0, 0xf01u);
	/* a child that exits without exec leaves the parent's segment alone */
	{
		pid_t pid;
		int status = -1;

		fflush(stdout);
		pid = fork();

		if (pid == 0)
			exit(0);	/* destructors run */
		waitpid(pid, &status, 0);
		CHECK(status == 0, "the forked child failed");
		check_keys(word, evfd, "-SELECT after a child exited", EV_KEY, BTN_SELECT, 0,
			   0xf00u);
		CHECK(shmget(ftok(joy, 'a'), 4, 0600) >= 0,
		      "a child's exit removed the joy_key segment");
	}
	/* the device goes away: what it held is released */
	close(evfd);
	CHECK(wait_word(word, 0) == 0, "buttons: still 0x%04x after the device went away", *word);
	if (*word == 0)
		printf("ok: buttons: released when the device went away\n");

	/* unloaded: the segment is gone */
	shmdt((const void *)word);
	dlclose(h);
	CHECK(shmget(ftok(joy, 'a'), 4, 0600) < 0 && errno == ENOENT,
	      "the joy_key segment outlived the driver");
	return failures ? 1 : 0;
}

/* ---------------------------------------------------------------- --device */

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static int device(const char *driver)
{
	static uint16_t fb[240][320];
	int16_t tone[480 * 2];
	volatile uint32_t *word;
	uint32_t last = ~0u, k;
	int sx = 150, sy = 110, snd, t, frames = 0;
	double t0 = now(), tl = t0;
	unsigned x, y;

	load(driver);
	word = joykey_attach("/tmp/joy_key");
	printf("joy_key: %s\n", word ? "attached" : "NOT attached (no buttons)");
	if (v_init() <= 0) {
		printf("FAIL: video_drivers_init\n");
		return 1;
	}
	snd = s_init(NULL, 48000, 2) >= 0;
	printf("sound: %s\n", snd ? "ready" : "FAILED");
	for (t = 0; t < 480; t++)
		tone[2 * t] = tone[2 * t + 1] = (int16_t)(8000 * sin(2 * M_PI * 440 * t / 48000));

	while (now() - t0 < 60) {
		k = word ? *word : 0;
		if (k != last) {
			printf("joy_key 0x%04x:%s%s%s%s%s%s%s%s%s%s%s%s%s%s\n", k,
			       k & 1 ? " SELECT" : "", k & 2 ? " START" : "", k & 4 ? " UP" : "",
			       k & 8 ? " DOWN" : "", k & 32 ? " RIGHT" : "", k & 128 ? " LEFT" : "",
			       k & 256 ? " L2" : "", k & 512 ? " R2" : "", k & 1024 ? " L1" : "",
			       k & 2048 ? " R1" : "", k & 4096 ? " X" : "", k & 8192 ? " A" : "",
			       k & 16384 ? " B" : "", k & 32768 ? " Y" : "");
			last = k;
		}
		if ((k & 3) == 3)
			break;
		sx += (k & 32 ? 4 : 0) - (k & 128 ? 4 : 0);
		sy += (k & 8 ? 4 : 0) - (k & 4 ? 4 : 0);
		sx = sx < 0 ? 0 : sx > 300 ? 300 : sx;
		sy = sy < 0 ? 0 : sy > 220 ? 220 : sy;
		for (y = 0; y < 240; y++)
			for (x = 0; x < 320; x++) {
				static const uint16_t bars[8] = { 0xffff, 0xffe0, 0x07ff, 0x07e0,
								  0xf81f, 0xf800, 0x001f, 0x0000 };
				fb[y][x] = bars[x / 40];
			}
		for (y = (unsigned)sy; y < (unsigned)sy + 20; y++)
			for (x = (unsigned)sx; x < (unsigned)sx + 20; x++)
				fb[y][x] = (k & 8192) ? 0xf800 : 0x8410;
		v_disp(fb, 320, 240, 640);
		if (snd && (k & 8192))
			s_play(tone, 480);
		frames++;
		if (now() - tl >= 5) {
			printf("%.1f frames a second\n", frames / (now() - tl));
			frames = 0;
			tl = now();
		}
		if (!(k & 8192))
			usleep(15000);
	}
	if (snd)
		s_deinit();
	v_deinit();
	printf("done\n");
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "--host"))
		return host(argv[2]);
	if (argc >= 2 && !strcmp(argv[1], "--device"))
		return device(argc >= 3 ? argv[2] : "/usr/lib/x7-tfdriver.so");
	fprintf(stderr, "usage: tftest --host DRIVER | --device [DRIVER]\n");
	return 2;
}
