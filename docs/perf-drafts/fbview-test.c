// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * fbview-test: time 640x480 RGB565 frames written through each view of the
 * hc16xx-gma framebuffer, and check that what the cached view wrote is what
 * the display hardware reads.
 *
 *   offset 0            the normal view: uncached, or write-combined when
 *                       /sys/module/hc16xx_gma_fb/parameters/mmap_wc is 1
 *                       at mmap time
 *   offset VIEW_OFF     the cached view (draft patch 0022, 16 KB pages only);
 *                       mmap fails on kernels without it
 *
 * The check: after each cached frame is shown (FBIOPAN_DISPLAY, which writes
 * the page back), the page is read back with read() on /dev/fb0. That goes
 * through the kernel's own uncached mapping, so it sees the memory exactly as
 * the GMA does. Any difference means the write-back missed lines.
 *
 * Stop the frontend first (it owns the screen); the screen mode is restored
 * at the end. Build: mipsel-...-gcc -O2 -o fbview-test fbview-test.c
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define W 640
#define H 480
#define PAGE_BYTES (W * H * 2)		/* one RGB565 page */
#define BUF_BYTES (W * H * 4)		/* the driver's buffer: two pages */
#define VIEW_OFF BUF_BYTES		/* PAGE_ALIGN(BUF_BYTES), 4 KB or 16 KB */
#define FRAMES 120

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static inline uint32_t px2(int x, int y, int seed)
{
	uint32_t a = (uint16_t)(x * 31 + y * 7 + seed * 131);
	uint32_t b = (uint16_t)((x + 1) * 31 + y * 7 + seed * 131);

	return a | b << 16;
}

/* one frame into page `page` of `base`; pf: prepare each 32-byte line for
 * store (MIPS PREF 30) so that a write miss does not read the line first */
static void draw(uint8_t *base, int page, int seed, int pf)
{
	for (int y = 0; y < H; y++) {
		uint32_t *row = (uint32_t *)(base + page * PAGE_BYTES + y * W * 2);

		for (int x = 0; x < W; x += 16) {
#ifdef __mips__
			if (pf)
				__asm__ volatile("pref 30, 0(%0)" :: "r"(row + x / 2) : "memory");
#else
			(void)pf;
#endif
			for (int i = 0; i < 16; i += 2)
				row[(x + i) / 2] = px2(x + i, y, seed);
		}
	}
}

static int show(int fd, struct fb_var_screeninfo *v, int page)
{
	v->yoffset = page * H;
	v->activate = FB_ACTIVATE_NOW;
	return ioctl(fd, FBIOPAN_DISPLAY, v);
}

static long check(int fd, int page, int seed)
{
	static uint32_t buf[W * H / 2];
	long bad = 0;

	if (pread(fd, buf, PAGE_BYTES, (off_t)page * PAGE_BYTES) != PAGE_BYTES) {
		perror("pread /dev/fb0");
		return -1;
	}
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x += 2)
			bad += buf[(y * W + x) / 2] != px2(x, y, seed);
	return bad;
}

static void run(const char *name, int fd, struct fb_var_screeninfo *v,
		uint8_t *base, int pf, int verify)
{
	double t_draw = 0, t_show = 0;
	long bad = 0, checked = 0;

	for (int f = 0; f < FRAMES; f++) {
		int page = (f & 1) ^ 1;		/* draw the page not shown */
		double t0 = now();

		draw(base, page, f, pf);
		double t1 = now();
		if (show(fd, v, page))
			perror("FBIOPAN_DISPLAY");
		t_show += now() - t1;
		t_draw += t1 - t0;
		if (verify && (f % 10 == 9)) {
			long b = check(fd, page, f);

			if (b < 0)
				return;
			bad += b;
			checked++;
		}
	}
	printf("%-28s draw %6.2f ms/frame  show %5.2f ms/frame",
	       name, t_draw * 1e3 / FRAMES, t_show * 1e3 / FRAMES);
	if (verify)
		printf("  check: %ld bad words in %ld frames%s", bad, checked,
		       bad ? "  <-- FAIL" : "  ok");
	printf("\n");
}

int main(void)
{
	struct fb_var_screeninfo old, v;
	uint8_t *view0, *cview;
	int fd = open("/dev/fb0", O_RDWR);

	if (fd < 0 || ioctl(fd, FBIOGET_VSCREENINFO, &old)) {
		perror("/dev/fb0");
		return 1;
	}
	v = old;
	v.bits_per_pixel = 16;
	v.xres_virtual = W;
	v.yres_virtual = 2 * H;
	v.yoffset = 0;
	v.activate = FB_ACTIVATE_NOW;
	if (ioctl(fd, FBIOPUT_VSCREENINFO, &v)) {
		perror("FBIOPUT_VSCREENINFO (16 bpp, two pages)");
		return 1;
	}
	printf("page size %ld, %d frames each\n", sysconf(_SC_PAGESIZE), FRAMES);

	view0 = mmap(NULL, BUF_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (view0 == MAP_FAILED) {
		perror("mmap offset 0");
	} else {
		run("offset 0 (uncached or wc)", fd, &v, view0, 0, 0);
		munmap(view0, BUF_BYTES);
	}

	cview = mmap(NULL, BUF_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, VIEW_OFF);
	if (cview == MAP_FAILED) {
		printf("cached view: not available (%s)\n", strerror(errno));
	} else {
		run("cached view", fd, &v, cview, 0, 1);
		run("cached view + PREF 30", fd, &v, cview, 1, 1);
		munmap(cview, BUF_BYTES);
	}

	old.activate = FB_ACTIVATE_NOW;
	ioctl(fd, FBIOPUT_VSCREENINFO, &old);
	close(fd);
	return 0;
}
