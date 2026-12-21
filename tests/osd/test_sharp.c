/* x7fb's sharp-bilinear scaling, taken out of the patched RetroArch driver
 * by run-tests.sh: the hardware plan and scale line x7fb_set_output writes
 * for each system's frame size and aspect, and the nearest prescale that
 * x7fb_blit writes into the top-left of the framebuffer for the GMA to
 * filter up to the window. Pixel checks on the prescaled output (RGB565 and
 * XRGB8888, 2x and 3x) make sure the source maps 1:1 to s x s blocks and
 * nothing outside the source rectangle is written. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#ifdef BENCH_SHARP
#include <time.h>
#endif

#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#define INLINE
#define likely(x)   __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

/* glibc only gained strlcpy in 2.38, and musl has none: provide the one the
 * driver uses when the C library does not have it. */
#if !defined(NO_LIBC_STRLCPY) && defined(__GLIBC__) && defined(__GLIBC_PREREQ)
#if __GLIBC_PREREQ(2, 38)
#define HAVE_LIBC_STRLCPY 1
#endif
#endif
#ifndef HAVE_LIBC_STRLCPY
static size_t strlcpy(char *dst, const char *src, size_t n)
{
	size_t l = strlen(src);

	if (n)
		memcpy(dst, src, l >= n ? n - 1 : l),
		dst[l >= n ? n - 1 : l] = '\0';
	return l;
}
#endif

typedef struct x7fb_video {
	unsigned screen_w, screen_h;
	unsigned line_length;
	/* current output rectangle and source size */
	unsigned src_w, src_h;
	unsigned out_x, out_y, out_w, out_h;
	bool src_rgb32;
	bool scale_integer;
	bool keep_aspect;
	bool smooth;
	int scale_fd;
	bool hw;
	unsigned hw_w, hw_h;
	unsigned hw_s;
	char scale_now[48];
	unsigned need_clear;
	unsigned pages;
	uint8_t *draw;
	uint16_t xmap[640];
	uint16_t ymap[480];
	uint32_t line[320];
} x7fb_video_t;

static float test_aspect = 1.5f;
float video_driver_get_aspect_ratio(void)
{
	return test_aspect;
}

static char written[64];
static int writes, fail_write;

#define RARCH_WARN(...) ((void)0)
ssize_t pwrite(int fd, const void *buf, size_t n, off_t off)
{
	(void)fd; (void)off;
	if (fail_write)
		return -1;
	writes++;
	snprintf(written, sizeof(written), "%.*s", (int)n, (const char*)buf);
	return (ssize_t)n;
}
void close(int fd)
{
	(void)fd;
}

#include "ra_sharp.h"

static uint16_t fb[640 * 480];

static int fails;
#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s (written %d: '%s')\n", \
			__LINE__, #cond, writes, written); \
		fails++; \
	} \
} while (0)

/* set the driver to one configuration and run x7fb_set_output */
static void setup(x7fb_video_t *vid, unsigned sw, unsigned sh,
		unsigned src_w, unsigned src_h, bool scale_integer, bool smooth)
{
	memset(vid, 0, sizeof(*vid));
	vid->screen_w = sw;
	vid->screen_h = sh;
	vid->line_length = 640 * 2;
	vid->pages = 2;
	vid->scale_fd = 3;
	vid->scale_integer = scale_integer;
	vid->smooth = smooth;
	vid->keep_aspect = true;
	vid->src_rgb32 = false;
	vid->draw = (uint8_t*)fb;
	writes = 0;
	written[0] = 0;
	x7fb_set_output(vid, src_w, src_h, false, false);
}

static void want_line(const char *what, const char *want)
{
	if (strcmp(written, want)) {
		printf("FAIL %s: scale line '%s', want '%s'\n",
			what, written, want);
		fails++;
	}
}

#ifdef BENCH_SHARP
/* Host timing of x7fb's hardware-scaling blit per frame (the driver's own
 * x7fb_blit, extracted from the patch): the sharp-bilinear prescale (RGB565
 * 2x for GBA, XRGB8888 3x for Game Boy, the format gambatte uses here) and,
 * for comparison, the 1:1 frame copy the console did before (hw_s = 1).
 * The host framebuffer is normal cached memory: this is the CPU pixel work,
 * not the console's write-combined bus cost (see docs/HARDWARE.md). */
static double bench_one(const char *name, unsigned w, unsigned h,
		bool rgb32, float aspect, bool integer, bool smooth)
{
	static uint16_t frame16[320 * 240];
	static uint32_t frame32[320 * 240];
	x7fb_video_t vid;
	struct timespec t0, t1;
	const int frames = 2000;
	int i;
	double ms;

	for (i = 0; i < 320 * 240; i++) {
		frame16[i] = (uint16_t)(i * 37 + 11);
		frame32[i] = 0xFF000000u | (uint32_t)(i * 2654435761u);
	}
	test_aspect = aspect;
	setup(&vid, 640, 480, w, h, integer, smooth);
	for (i = 0; i < 20; i++)
		x7fb_blit(&vid, rgb32 ? (const void*)frame32 : (const void*)frame16,
			w, h, w * (rgb32 ? 4 : 2), rgb32);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (i = 0; i < frames; i++)
		x7fb_blit(&vid, rgb32 ? (const void*)frame32 : (const void*)frame16,
			w, h, w * (rgb32 ? 4 : 2), rgb32);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	ms = ((t1.tv_sec - t0.tv_sec) * 1e3 +
		(t1.tv_nsec - t0.tv_nsec) / 1e6) / frames;
	printf("%-34s %5.3f ms/frame  (hw %ux%u s=%u, written %s)\n",
		name, ms, vid.hw_w, vid.hw_h, vid.hw_s, written);
	return ms;
}

int main(void)
{
	bench_one("GBA 240x160 RGB565 sharp-bilinear", 240, 160, false,
		3.0f / 2.0f, false, true);
	bench_one("GBA 240x160 RGB565 1:1 (integer)", 240, 160, false,
		3.0f / 2.0f, true, false);
	bench_one("GB 160x144 XRGB8888 sharp-bilinear", 160, 144, true,
		160.0f / 144.0f, false, true);
	bench_one("GB 160x144 XRGB8888 1:1 (integer)", 160, 144, true,
		160.0f / 144.0f, true, false);
	return 0;
}
#else
int main(void)
{
	x7fb_video_t vid;
	unsigned x, y;

	/* default for the small systems: integer steps off, smooth filter on
	 * (x7-launch's /run/x7-scale.cfg), aspect-correct window */
	test_aspect = 3.0f / 2.0f;
	setup(&vid, 640, 480, 240, 160, false, true);
	want_line("GBA", "480 320 640 426 smooth");
	CHECK(vid.hw && vid.hw_w == 480 && vid.hw_h == 320 && vid.hw_s == 2);
	CHECK(vid.out_w == 640 && vid.out_h == 426 &&
		vid.out_x == 0 && vid.out_y == 27);

	test_aspect = 160.0f / 144.0f;
	setup(&vid, 640, 480, 160, 144, false, true);
	want_line("GB/GBC/Game Gear", "480 432 532 480 smooth");
	CHECK(vid.hw && vid.hw_w == 480 && vid.hw_h == 432 && vid.hw_s == 3);
	CHECK(vid.out_w == 532 && vid.out_h == 480 &&
		vid.out_x == 54 && vid.out_y == 0);

	test_aspect = 1.05f;
	setup(&vid, 640, 480, 160, 152, false, true);
	want_line("NGP", "480 456 504 480 smooth");
	CHECK(vid.hw && vid.hw_w == 480 && vid.hw_h == 456 && vid.hw_s == 3);

	test_aspect = 14.0f / 9.0f;
	setup(&vid, 640, 480, 224, 144, false, true);
	want_line("WonderSwan", "448 288 640 410 smooth");
	CHECK(vid.hw && vid.hw_w == 448 && vid.hw_h == 288 && vid.hw_s == 2);
	CHECK(vid.out_w == 640 && vid.out_h == 410);

	test_aspect = 160.0f / 102.0f;
	setup(&vid, 640, 480, 160, 102, false, true);
	want_line("Lynx", "160 102 640 408 sharp");
	CHECK(vid.hw && vid.hw_w == 160 && vid.hw_h == 102 && vid.hw_s == 1);
	CHECK(vid.out_w == 640 && vid.out_h == 408);

	test_aspect = 1.0f;
	setup(&vid, 640, 480, 128, 128, false, true);
	want_line("PICO-8", "384 384 480 480 smooth");
	CHECK(vid.hw && vid.hw_w == 384 && vid.hw_h == 384 && vid.hw_s == 3);
	CHECK(vid.out_w == 480 && vid.out_h == 480 &&
		vid.out_x == 80 && vid.out_y == 0);

	/* the integer default (retroarch-fixed.cfg): untouched */
	test_aspect = 3.0f / 2.0f;
	setup(&vid, 640, 480, 240, 160, true, false);
	want_line("GBA integer", "240 160 480 320 sharp");
	CHECK(vid.hw && vid.hw_w == 240 && vid.hw_h == 160 && vid.hw_s == 1);
	CHECK(vid.out_w == 480 && vid.out_h == 320);

	/* whole-number steps off, filter off: fractional nearest, untouched */
	setup(&vid, 640, 480, 240, 160, false, false);
	want_line("GBA nearest", "240 160 640 426 sharp");
	CHECK(vid.hw && vid.hw_w == 240 && vid.hw_h == 160 && vid.hw_s == 1);

	/* integer steps with the filter: the GMA filters the integer frame */
	setup(&vid, 640, 480, 240, 160, true, true);
	want_line("GBA integer+smooth", "240 160 480 320 smooth");
	CHECK(vid.hw && vid.hw_s == 1);

	/* a window that is already a whole multiple: exact, no prescale */
	test_aspect = 4.0f / 3.0f;
	setup(&vid, 640, 480, 320, 240, false, true);
	want_line("320x240 4:3", "320 240 640 480 sharp");
	CHECK(vid.hw && vid.hw_w == 320 && vid.hw_h == 240 && vid.hw_s == 1);

	/* wide picture: the largest whole prescale is 1, so a plain filter */
	setup(&vid, 640, 480, 384, 224, false, true);
	want_line("384x224 4:3", "384 224 640 480 smooth");
	CHECK(vid.hw && vid.hw_w == 384 && vid.hw_h == 224 && vid.hw_s == 1);

	/* the RGUI menu (320x240) stays sharp with the filter on */
	test_aspect = 1.5f;
	setup(&vid, 640, 480, 240, 160, false, true);
	writes = 0;
	written[0] = 0;
	x7fb_set_output(&vid, 320, 240, false, true);
	want_line("menu", "320 240 640 480 sharp");
	CHECK(vid.hw && vid.hw_s == 1 && vid.out_w == 640 && vid.out_h == 480);

	/* too small for the hardware scaler: off, CPU path */
	setup(&vid, 640, 480, 12, 12, false, true);
	CHECK(!vid.hw);
	want_line("12x12", "off");

	/* no scale attribute: no hardware scaling, nothing written */
	setup(&vid, 640, 480, 240, 160, false, true);
	vid.scale_fd = -1;
	vid.hw = true;
	writes = 0;
	x7fb_set_output(&vid, 240, 160, false, false);
	CHECK(!vid.hw && writes == 0);

	/* --- pixel checks: GBA 240x160, 2x nearest into 480x320 --- */
	{
		static uint16_t frame[240 * 160];
		for (y = 0; y < 160; y++)
			for (x = 0; x < 240; x++)
				frame[y * 240 + x] = (uint16_t)
					(((x & 31) << 11) | (((y * 5 + x) & 63) << 5) |
					 ((x * 7 + y) & 31));
		setup(&vid, 640, 480, 240, 160, false, true);
		want_line("GBA blit setup", "480 320 640 426 smooth");
		memset(fb, 0xA5, sizeof(fb));
		x7fb_blit(&vid, frame, 240, 160, 240 * 2, false);
		for (y = 0; y < 320; y++)
			for (x = 0; x < 480; x++)
				if (fb[y * 640 + x] != frame[(y / 2) * 240 + (x / 2)]) {
					printf("FAIL GBA prescale at %u,%u: %04x want %04x\n",
						x, y, fb[y * 640 + x],
						frame[(y / 2) * 240 + (x / 2)]);
					fails++;
					y = 320;
					break;
				}
		CHECK(fb[0 * 640 + 480] == 0xA5A5);
		CHECK(fb[319 * 640 + 479] == frame[159 * 240 + 239]);
		CHECK(fb[320 * 640 + 0] == 0xA5A5);
		CHECK(vid.need_clear == 0);
	}

	/* --- pixel checks: GB 160x144, 3x nearest into 480x432 --- */
	{
		static uint16_t frame[160 * 144];
		for (y = 0; y < 144; y++)
			for (x = 0; x < 160; x++)
				frame[y * 160 + x] = (uint16_t)((x << 8) ^ y ^ 0x1234);
		test_aspect = 160.0f / 144.0f;
		setup(&vid, 640, 480, 160, 144, false, true);
		want_line("GB blit setup", "480 432 532 480 smooth");
		memset(fb, 0x5A, sizeof(fb));
		x7fb_blit(&vid, frame, 160, 144, 160 * 2, false);
		for (y = 0; y < 432; y++)
			for (x = 0; x < 480; x++)
				if (fb[y * 640 + x] != frame[(y / 3) * 160 + (x / 3)]) {
					printf("FAIL GB prescale at %u,%u: %04x want %04x\n",
						x, y, fb[y * 640 + x],
						frame[(y / 3) * 160 + (x / 3)]);
					fails++;
					y = 432;
					break;
				}
		CHECK(fb[431 * 640 + 479] == frame[143 * 160 + 159]);
		CHECK(fb[431 * 640 + 480] == 0x5A5A);
		CHECK(fb[432 * 640 + 0] == 0x5A5A);
	}

	/* --- RGB565 with a 3x prescale (16x16 -> 48x48; Game Gear, NGP,
	 * PICO-8 use this path) --- */
	{
		static uint16_t frame[16 * 16];
		for (y = 0; y < 16; y++)
			for (x = 0; x < 16; x++)
				frame[y * 16 + x] = (uint16_t)(0x8001u * (x + y * 16 + 1));
		memset(&vid, 0, sizeof(vid));
		vid.screen_w = 640;
		vid.screen_h = 480;
		vid.line_length = 640 * 2;
		vid.pages = 2;
		vid.draw = (uint8_t*)fb;
		vid.hw = true;
		vid.hw_w = 48;
		vid.hw_h = 48;
		vid.hw_s = 3;
		memset(fb, 0xDD, sizeof(fb));
		x7fb_blit(&vid, frame, 16, 16, 16 * 2, false);
		for (y = 0; y < 48; y++)
			for (x = 0; x < 48; x++)
				if (fb[y * 640 + x] != frame[(y / 3) * 16 + (x / 3)]) {
					printf("FAIL RGB565 3x at %u,%u: %04x want %04x\n",
						x, y, fb[y * 640 + x],
						frame[(y / 3) * 16 + (x / 3)]);
					fails++;
					y = 48;
					break;
				}
		CHECK(fb[47 * 640 + 47] == frame[15 * 16 + 15]);
		CHECK(fb[47 * 640 + 48] == 0xDDDD);
		CHECK(fb[48 * 640 + 0] == 0xDDDD);
	}

	/* --- XRGB8888 with a 2x prescale (16x8 -> 32x16) --- */
	{
		static uint32_t frame32[16 * 8];
		for (y = 0; y < 8; y++)
			for (x = 0; x < 16; x++)
				frame32[y * 16 + x] = 0x00112233u * ((x + y * 16) + 1u);
		memset(&vid, 0, sizeof(vid));
		vid.screen_w = 640;
		vid.screen_h = 480;
		vid.line_length = 640 * 2;
		vid.pages = 2;
		vid.draw = (uint8_t*)fb;
		vid.hw = true;
		vid.hw_w = 32;
		vid.hw_h = 16;
		vid.hw_s = 2;
		memset(fb, 0xCC, sizeof(fb));
		x7fb_blit(&vid, frame32, 16, 8, 16 * 4, true);
		for (y = 0; y < 16; y++)
			for (x = 0; x < 32; x++) {
				uint32_t p = frame32[(y / 2) * 16 + (x / 2)];
				uint16_t want = (uint16_t)(((p >> 8) & 0xF800) |
					((p >> 5) & 0x07E0) | ((p >> 3) & 0x001F));
				if (fb[y * 640 + x] != want) {
					printf("FAIL XRGB8888 2x at %u,%u: %04x want %04x\n",
						x, y, fb[y * 640 + x], want);
					fails++;
					y = 16;
					break;
				}
			}
		CHECK(fb[0 * 640 + 32] == 0xCCCC);
		CHECK(fb[16 * 640 + 0] == 0xCCCC);
	}

	/* --- no prescale (hw_s = 1) keeps the 1:1 frame path --- */
	{
		static uint16_t frame[16 * 16];
		for (y = 0; y < 16; y++)
			for (x = 0; x < 16; x++)
				frame[y * 16 + x] = (uint16_t)(x * 16 + y + 1);
		memset(&vid, 0, sizeof(vid));
		vid.screen_w = 640;
		vid.screen_h = 480;
		vid.line_length = 640 * 2;
		vid.draw = (uint8_t*)fb;
		vid.hw = true;
		vid.hw_w = 16;
		vid.hw_h = 16;
		vid.hw_s = 1;
		memset(fb, 0, sizeof(fb));
		x7fb_blit(&vid, frame, 16, 16, 16 * 2, false);
		for (y = 0; y < 16; y++)
			for (x = 0; x < 16; x++)
				if (fb[y * 640 + x] != frame[y * 16 + x]) {
					printf("FAIL 1:1 at %u,%u\n", x, y);
					fails++;
					y = 16;
					break;
				}
		CHECK(fb[16 * 640 + 0] == 0);
	}

	/* a refused scale write drops hardware scaling, CPU path then */
	test_aspect = 1.5f;
	setup(&vid, 640, 480, 240, 160, false, true);
	fail_write = 1;
	writes = 0;
	x7fb_set_output(&vid, 240, 160, false, false);
	fail_write = 0;
	CHECK(!vid.hw && vid.scale_fd == -1);

	if (fails)
		printf("test_sharp: %d failure(s)\n", fails);
	else
		printf("ok: sharp-bilinear plans its prescale and window, and "
			"writes clean s x s pixels (RGB565 2x/3x, XRGB8888 2x)\n");
	return fails != 0;
}
#endif
