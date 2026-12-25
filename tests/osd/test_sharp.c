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
	bool bilinear_only;		/* x7fb_filter_type: no prescale */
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

/* the same, with the filter type from x7fb_filter_type set */
static void setup_type(x7fb_video_t *vid, unsigned sw, unsigned sh,
		unsigned src_w, unsigned src_h, bool scale_integer, bool smooth,
		bool bilinear)
{
	setup(vid, sw, sh, src_w, src_h, scale_integer, smooth);
	vid->bilinear_only = bilinear;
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

/* Every pixel of the screen: inside the hw_w x hw_h source rectangle the
 * s x s nearest block of the frame (s = vid.hw_s, rows at the frame's own
 * pitch), everywhere else the sentinel. This checks every full row and
 * column outside the source too, not only the corners. */
static void check_blocks565(const char *what, const uint16_t *frame,
		unsigned pitch, unsigned s, unsigned hw_w, unsigned hw_h,
		uint16_t sentinel)
{
	unsigned x, y;

	for (y = 0; y < 480; y++)
		for (x = 0; x < 640; x++) {
			uint16_t want = sentinel;

			if (x < hw_w && y < hw_h)
				want = ((const uint16_t*)((const uint8_t*)frame +
					(size_t)(y / s) * pitch))[x / s];
			if (fb[y * 640 + x] != want) {
				printf("FAIL %s at %u,%u: %04x want %04x\n",
					what, x, y, fb[y * 640 + x], want);
				fails++;
				return;
			}
		}
}

static void check_blocks32(const char *what, const uint32_t *frame,
		unsigned pitch, unsigned s, unsigned hw_w, unsigned hw_h,
		uint16_t sentinel)
{
	unsigned x, y;

	for (y = 0; y < 480; y++)
		for (x = 0; x < 640; x++) {
			uint16_t want = sentinel;

			if (x < hw_w && y < hw_h) {
				uint32_t p = ((const uint32_t*)((const uint8_t*)frame +
					(size_t)(y / s) * pitch))[x / s];

				want = (uint16_t)(((p >> 8) & 0xF800) |
					((p >> 5) & 0x07E0) | ((p >> 3) & 0x001F));
			}
			if (fb[y * 640 + x] != want) {
				printf("FAIL %s at %u,%u: %04x want %04x\n",
					what, x, y, fb[y * 640 + x], want);
				fails++;
				return;
			}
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

	/* an integer width whose 3x is 2 mod 4: the hw plan must get the
	 * exact 306, not a 304 masked for the CPU's 32-bit stores. The GMA
	 * scales into the top-left, so the odd centre (out_x 167) is fine. */
	setup(&vid, 640, 480, 102, 160, true, false);
	want_line("102x160 integer", "102 160 306 480 sharp");
	CHECK(vid.hw && vid.hw_w == 102 && vid.hw_h == 160 && vid.hw_s == 1);
	CHECK(vid.out_w == 306 && vid.out_h == 480 &&
		vid.out_x == 167 && vid.out_y == 0);

	/* whole-number steps off, filter off: fractional nearest, untouched */
	setup(&vid, 640, 480, 240, 160, false, false);
	want_line("GBA nearest", "240 160 640 426 sharp");
	CHECK(vid.hw && vid.hw_w == 240 && vid.hw_h == 160 && vid.hw_s == 1);
	CHECK(vid.out_w == 640 && vid.out_h == 426 &&
		vid.out_x == 0 && vid.out_y == 27);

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

	/* the GMA has one mode for both axes and its filter is not identity
	 * at 1:1: a factor that matches one axis exactly must not be used
	 * with it. 160x90 at 1.6 would be 4x -> 640x400 with width at 1:1:
	 * the factor drops to 3 (480x270) and both axes are filtered. */
	test_aspect = 1.6f;
	setup(&vid, 640, 480, 160, 90, false, true);
	want_line("one axis exact (4x -> 3x)", "480 270 640 400 smooth");
	CHECK(vid.hw && vid.hw_w == 480 && vid.hw_h == 270 && vid.hw_s == 3);
	CHECK(vid.out_w == 640 && vid.out_h == 400);

	/* 256x240 at 8:7 (NES PAR): 2x would be 512x480 with height at
	 * 1:1 in a 548x480 window: no prescale is left, both axes filtered */
	test_aspect = 8.0f / 7.0f;
	setup(&vid, 640, 480, 256, 240, false, true);
	want_line("one axis exact (2x -> filter)", "256 240 548 480 smooth");
	CHECK(vid.hw && vid.hw_w == 256 && vid.hw_h == 240 && vid.hw_s == 1);

	/* a whole multiple on both axes is exact in the duplicate mode: no
	 * prescale and no filter (160x120 at 4:3 is 4x -> 640x480) */
	test_aspect = 4.0f / 3.0f;
	setup(&vid, 640, 480, 160, 120, false, true);
	want_line("both axes exact", "160 120 640 480 sharp");
	CHECK(vid.hw && vid.hw_w == 160 && vid.hw_h == 120 && vid.hw_s == 1);

	/* an axis already equal to the window (640x360 at 1.6 -> 640x400)
	 * and no factor >= 2 to enlarge both: duplicate, not a filter at
	 * 1:1; both axes 1:1 (640x480 at 4:3) is the same */
	test_aspect = 1.6f;
	setup(&vid, 640, 480, 640, 360, false, true);
	want_line("one axis 1:1 native", "640 360 640 400 sharp");
	CHECK(vid.hw && vid.hw_w == 640 && vid.hw_h == 360 && vid.hw_s == 1);
	test_aspect = 4.0f / 3.0f;
	setup(&vid, 640, 480, 640, 480, false, true);
	want_line("both axes 1:1 native", "640 480 640 480 sharp");
	CHECK(vid.hw && vid.hw_w == 640 && vid.hw_h == 480 && vid.hw_s == 1);

	/* the GMA writes at x=0 and scales into its own window, so the hw
	 * path keeps the exact width and an odd centre is fine: 1.055 gives
	 * 506 and out_x 67, where the kernel places it. The ~3 mask is only
	 * for the CPU path's 32-bit stores (checked further down). */
	test_aspect = 1.055f;
	setup(&vid, 640, 480, 252, 240, false, true);
	want_line("out_x parity (hw)", "252 240 506 480 smooth");
	CHECK(vid.hw && vid.out_w == 506 && vid.out_h == 480 &&
		vid.out_x == 67 && vid.out_y == 0);

	/* the RGUI menu (320x240) stays sharp with the filter on */
	test_aspect = 1.5f;
	setup(&vid, 640, 480, 240, 160, false, true);
	writes = 0;
	written[0] = 0;
	x7fb_set_output(&vid, 320, 240, false, true);
	want_line("menu", "320 240 640 480 sharp");
	CHECK(vid.hw && vid.hw_s == 1 && vid.out_w == 640 && vid.out_h == 480);
	/* also with Integer Scale on, where the filter would reach it */
	setup(&vid, 640, 480, 240, 160, true, true);
	writes = 0;
	written[0] = 0;
	x7fb_set_output(&vid, 320, 240, false, true);
	want_line("menu integer+smooth", "320 240 640 480 sharp");

	/* too small for the hardware scaler: off, CPU path (the CPU path
	 * keeps its odd height and the aligned out_x, as before) */
	test_aspect = 1.5f;
	setup(&vid, 640, 480, 12, 12, false, true);
	CHECK(!vid.hw);
	want_line("12x12", "off");
	CHECK(vid.out_w == 640 && vid.out_h == 427 && vid.out_y == 26);

	/* no scale attribute: no hardware scaling, nothing written */
	setup(&vid, 640, 480, 240, 160, false, true);
	vid.scale_fd = -1;
	vid.hw = true;
	writes = 0;
	x7fb_set_output(&vid, 240, 160, false, false);
	CHECK(!vid.hw && writes == 0);
	CHECK(vid.out_w == 640 && vid.out_h == 427 && vid.out_y == 26);
	/* the CPU path's out_x is even too (a 506 -> 504 window, 1.055) */
	test_aspect = 1.055f;
	setup(&vid, 640, 480, 12, 12, false, true);
	CHECK(!vid.hw && vid.out_w == 504 && vid.out_x == 68);

	/* --- pixel checks: GBA 240x160, 2x nearest into 480x320 --- */
	{
		static uint16_t frame[240 * 160];
		for (y = 0; y < 160; y++)
			for (x = 0; x < 240; x++)
				frame[y * 240 + x] = (uint16_t)
					(((x & 31) << 11) | (((y * 5 + x) & 63) << 5) |
					 ((x * 7 + y) & 31));
		test_aspect = 3.0f / 2.0f;
		setup(&vid, 640, 480, 240, 160, false, true);
		want_line("GBA blit setup", "480 320 640 426 smooth");
		memset(fb, 0xA5, sizeof(fb));
		x7fb_blit(&vid, frame, 240, 160, 240 * 2, false);
		check_blocks565("GBA 2x", frame, 240 * 2, 2, 480, 320, 0xA5A5);
		CHECK(fb[319 * 640 + 479] == frame[159 * 240 + 239]);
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
		check_blocks565("GB 3x", frame, 160 * 2, 3, 480, 432, 0x5A5A);
		CHECK(fb[431 * 640 + 479] == frame[143 * 160 + 159]);
	}

	/* --- odd source size and a padded pitch: 239x159 at 3:2 gives
	 * 476x316 (2x) of the even-clipped 238x158; the odd last column and
	 * row and the pitch padding (490 bytes, not 478) are never read as
	 * pixels and nothing outside the rectangle is written --- */
	{
		static uint8_t frame[159 * 490];
		static const unsigned pitch = 490;

		memset(frame, 0xEE, sizeof(frame));
		for (y = 0; y < 159; y++)
			for (x = 0; x < 239; x++)
				*((uint16_t*)(frame + y * pitch + x * 2)) =
					(uint16_t)(x == 238 || y == 158 ? 0xBEEF :
						0x1000 + x * 3 + y * 7);
		test_aspect = 3.0f / 2.0f;
		setup(&vid, 640, 480, 239, 159, false, true);
		want_line("odd 239x159", "476 316 640 426 smooth");
		CHECK(vid.hw && vid.hw_w == 476 && vid.hw_h == 316 &&
			vid.hw_s == 2);
		memset(fb, 0xBB, sizeof(fb));
		x7fb_blit(&vid, frame, 239, 159, pitch, false);
		check_blocks565("odd 239x159 2x", (const uint16_t*)frame, pitch, 2,
			476, 316, 0xBBBB);
		CHECK(vid.out_w == 640 && vid.out_h == 426 && vid.out_y == 27);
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
		check_blocks565("RGB565 3x", frame, 16 * 2, 3, 48, 48, 0xDDDD);
		CHECK(fb[47 * 640 + 47] == frame[15 * 16 + 15]);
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
		check_blocks32("XRGB8888 2x", frame32, 16 * 4, 2, 32, 16, 0xCCCC);
	}

	/* --- XRGB8888 with a 3x prescale (16x16 -> 48x48, padded pitch) --- */
	{
		static uint8_t frame32[16 * 72];
		unsigned pitch = 72;	/* 16 * 4 + 8 */

		memset(frame32, 0x77, sizeof(frame32));
		for (y = 0; y < 16; y++)
			for (x = 0; x < 16; x++)
				*((uint32_t*)(frame32 + y * pitch + x * 4)) =
					0xFF000000u | ((x * 4096u + y * 131u) & 0xFFFFFFu);
		memset(&vid, 0, sizeof(vid));
		vid.screen_w = 640;
		vid.screen_h = 480;
		vid.line_length = 640 * 2;
		vid.draw = (uint8_t*)fb;
		vid.hw = true;
		vid.hw_w = 48;
		vid.hw_h = 48;
		vid.hw_s = 3;
		memset(fb, 0x99, sizeof(fb));
		x7fb_blit(&vid, (const uint32_t*)frame32, 16, 16, pitch, true);
		check_blocks32("XRGB8888 3x", (const uint32_t*)frame32, pitch, 3,
			48, 48, 0x9999);
	}

	/* --- XRGB8888 at 1:1 (hw_s = 1, padded pitch) --- */
	{
		static uint8_t frame32[8 * 72];
		unsigned pitch = 72;	/* 16 * 4 + 8 */

		memset(frame32, 0x66, sizeof(frame32));
		for (y = 0; y < 8; y++)
			for (x = 0; x < 16; x++)
				*((uint32_t*)(frame32 + y * pitch + x * 4)) =
					0xFF000000u | ((x * 99991u + y * 17u) & 0xFFFFFFu);
		memset(&vid, 0, sizeof(vid));
		vid.screen_w = 640;
		vid.screen_h = 480;
		vid.line_length = 640 * 2;
		vid.draw = (uint8_t*)fb;
		vid.hw = true;
		vid.hw_w = 16;
		vid.hw_h = 8;
		vid.hw_s = 1;
		memset(fb, 0x44, sizeof(fb));
		x7fb_blit(&vid, (const uint32_t*)frame32, 16, 8, pitch, true);
		check_blocks32("XRGB8888 1:1", (const uint32_t*)frame32, pitch, 1,
			16, 8, 0x4444);
	}

	/* --- RGB565 at 1:1 (16x16) --- */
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
		memset(fb, 0x33, sizeof(fb));
		x7fb_blit(&vid, frame, 16, 16, 16 * 2, false);
		check_blocks565("RGB565 1:1", frame, 16 * 2, 1, 16, 16, 0x3333);
	}

	/* --- every width up to two cache lines and the widest one, in both
	 * formats and with every prescale: the rows are written in blocks of
	 * 8 words, the rest one by one. The RGB565 frame also begins at an
	 * odd pixel, as a cropped picture can --- */
	{
		static uint32_t buf[(640 + 4) * 6 + 1];
		unsigned w, s, i, odd;

		for (i = 0; i < sizeof(buf) / sizeof(buf[0]); i++)
			buf[i] = i * 2654435761u;
		for (s = 1; s <= 3; s++)
			for (w = 2; w <= 640 / s; w = w == 66 ? 640 / s & ~1u : w + 2) {
				memset(&vid, 0, sizeof(vid));
				vid.screen_w = 640;
				vid.screen_h = 480;
				vid.line_length = 640 * 2;
				vid.draw = (uint8_t*)fb;
				vid.hw = true;
				vid.hw_w = w * s;
				vid.hw_h = 6 * s;
				vid.hw_s = s;
				memset(fb, 0x22, sizeof(fb));
				x7fb_blit(&vid, buf, w, 6, (w + 4) * 4, true);
				check_blocks32("XRGB8888 widths", buf, (w + 4) * 4, s,
					w * s, 6 * s, 0x2222);
				for (odd = 0; odd <= 1; odd++) {
					const uint16_t *f = (const uint16_t*)buf + odd;

					memset(fb, 0x11, sizeof(fb));
					x7fb_blit(&vid, f, w, 6, (w + 4) * 2, false);
					check_blocks565("RGB565 widths", f, (w + 4) * 2,
						s, w * s, 6 * s, 0x1111);
				}
			}
	}

	/* --- a mid-game resolution change: the GBA 2x frame, then the same
	 * vid set to 160x144 at 3x, then integer 256x224 (1:1 to the GMA),
	 * each with its new scale line and pixels --- */
	{
		static uint16_t gba[240 * 160], gb[160 * 144], snes[256 * 224];
		for (y = 0; y < 160; y++)
			for (x = 0; x < 240; x++)
				gba[y * 240 + x] = (uint16_t)(0x1234 + x * 91 + y * 13);
		for (y = 0; y < 144; y++)
			for (x = 0; x < 160; x++)
				gb[y * 160 + x] = (uint16_t)(0x4321 + x * 7 + y * 29);
		for (y = 0; y < 224; y++)
			for (x = 0; x < 256; x++)
				snes[y * 256 + x] = (uint16_t)(0x0F0F * ((x + y) & 15));

		test_aspect = 3.0f / 2.0f;
		setup(&vid, 640, 480, 240, 160, false, true);
		want_line("mid-game first (GBA)", "480 320 640 426 smooth");
		memset(fb, 0xAA, sizeof(fb));
		x7fb_blit(&vid, gba, 240, 160, 240 * 2, false);
		check_blocks565("mid-game GBA", gba, 240 * 2, 2, 480, 320, 0xAAAA);

		test_aspect = 160.0f / 144.0f;
		writes = 0;
		written[0] = 0;
		x7fb_set_output(&vid, 160, 144, false, false);
		want_line("mid-game change to GB", "480 432 532 480 smooth");
		CHECK(vid.hw && vid.hw_w == 480 && vid.hw_h == 432 &&
			vid.hw_s == 3);
		CHECK(vid.out_w == 532 && vid.out_h == 480 &&
			vid.out_x == 54 && vid.out_y == 0);
		memset(fb, 0xBB, sizeof(fb));
		x7fb_blit(&vid, gb, 160, 144, 160 * 2, false);
		check_blocks565("mid-game GB", gb, 160 * 2, 3, 480, 432, 0xBBBB);

		/* the core switches to whole-number steps at 256x224: 512x448 */
		test_aspect = 4.0f / 3.0f;
		vid.scale_integer = true;
		vid.smooth = false;
		writes = 0;
		written[0] = 0;
		x7fb_set_output(&vid, 256, 224, false, false);
		want_line("mid-game change to integer", "256 224 512 448 sharp");
		CHECK(vid.hw && vid.hw_w == 256 && vid.hw_h == 224 &&
			vid.hw_s == 1);
		CHECK(vid.out_w == 512 && vid.out_h == 448 &&
			vid.out_x == 64 && vid.out_y == 16);
		memset(fb, 0xCC, sizeof(fb));
		x7fb_blit(&vid, snes, 256, 224, 256 * 2, false);
		check_blocks565("mid-game integer", snes, 256 * 2, 1, 256, 224,
			0xCCCC);
	}

	/* a refused scale write drops hardware scaling, CPU path then */
	test_aspect = 1.5f;
	setup(&vid, 640, 480, 240, 160, false, true);
	fail_write = 1;
	writes = 0;
	x7fb_set_output(&vid, 240, 160, false, false);
	fail_write = 0;
	CHECK(!vid.hw && vid.scale_fd == -1);

	/* --- filter type: a missing key is sharp-bilinear (factor >= 1
	 * nearest prescale, then the GMA filter); Bilinear keeps the same
	 * window and aspect but uses factor 1, so the filter does it all --- */
	{
		static const struct {
			const char *name;
			unsigned w, h;
			float aspect;
			const char *sharp, *bilinear;
			unsigned sharp_s, ow, oh;
		} t[] = {
			{ "GBA", 240, 160, 3.0f / 2.0f,
				"480 320 640 426 smooth", "240 160 640 426 smooth", 2, 640, 426 },
			{ "GB", 160, 144, 160.0f / 144.0f,
				"480 432 532 480 smooth", "160 144 532 480 smooth", 3, 532, 480 },
			{ "SNES", 256, 224, 4.0f / 3.0f,
				"512 448 640 480 smooth", "256 224 640 480 smooth", 2, 640, 480 },
			{ "Mega Drive", 320, 224, 320.0f / 224.0f,
				"320 224 640 448 sharp", "320 224 640 448 smooth", 1, 640, 448 },
		};
		unsigned k;

		for (k = 0; k < sizeof(t) / sizeof(t[0]); k++) {
			test_aspect = t[k].aspect;
			setup(&vid, 640, 480, t[k].w, t[k].h, false, true);
			want_line(t[k].name, t[k].sharp);
			CHECK(vid.hw && vid.hw_s == t[k].sharp_s &&
				vid.out_w == t[k].ow && vid.out_h == t[k].oh);
			setup_type(&vid, 640, 480, t[k].w, t[k].h, false, true, true);
			want_line(t[k].name, t[k].bilinear);
			CHECK(vid.hw && vid.hw_s == 1 && vid.hw_w == (t[k].w & ~1u) &&
				vid.hw_h == (t[k].h & ~1u) &&
				vid.out_w == t[k].ow && vid.out_h == t[k].oh);
		}

		/* Bilinear has no effect with Integer Scale on or the filter off */
		test_aspect = 3.0f / 2.0f;
		setup_type(&vid, 640, 480, 240, 160, true, false, true);
		want_line("integer + Bilinear", "240 160 480 320 sharp");
		CHECK(vid.hw && vid.hw_s == 1 && vid.out_w == 480);
		setup_type(&vid, 640, 480, 240, 160, false, false, true);
		want_line("nearest + Bilinear", "240 160 640 426 sharp");
		CHECK(vid.hw && vid.hw_s == 1 && vid.out_w == 640);

		/* no GMA at all: the CPU path keeps its own window either way */
		setup_type(&vid, 640, 480, 240, 160, false, true, true);
		vid.scale_fd = -1;
		writes = 0;
		written[0] = 0;
		x7fb_set_output(&vid, 240, 160, false, false);
		CHECK(!vid.hw && writes == 0 &&
			vid.out_w == 640 && vid.out_h == 427);
	}

	if (fails)
		printf("test_sharp: %d failure(s)\n", fails);
	else
		printf("ok: sharp-bilinear plans its prescale and window, and "
			"writes clean s x s pixels (1x/2x/3x, odd size, padded "
			"pitch, mid-game change, every row/column outside the "
			"source untouched)\n");
	return fails != 0;
}
#endif
