// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * fb - the screen: /dev/fb0 in RGB565 with two pages and page flipping,
 * exactly like the x7fb driver in the retroarch package (FBIOPAN_DISPLAY +
 * FBIO_WAITFORVSYNC), or, in a headless build (X7_HEADLESS), two pages in
 * RAM and snapshots to PPM files.
 *
 * The framebuffer is mapped uncached, never write-combined (see
 * map_uncached()): present() writes whole rows with memcpy, in order, and
 * never reads the fb. A full 640x480 16-bit copy costs ~4.2 ms that way,
 * so only the rows that changed are copied.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "fb.h"
#include "gfx.h"

#define SCALE_SYSFS \
	"/sys/bus/platform/devices/1883a000.framebuffer/scale"
#define MMAP_WC_PARAM	"/sys/module/hc16xx_gma_fb/parameters/mmap_wc"
#define CONSOLE_BPP	32		/* the depth the screen console boots in */

#ifndef X7_HEADLESS

static int fb_fd = -1, tty_fd = -1;
static volatile uint8_t *fb_mem;
static size_t fb_len;
static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;
static int npages;
static int back, pending;	/* the hidden page; a pan awaits its vsync */
static int npresents;		/* since fb_open: the first two presents
				   are forced whole (both pages start with
				   garbage) */

/* an emulator that crashed may have left hardware scaling on: off */
static void scale_off(void)
{
	int fd = open(SCALE_SYSFS, O_WRONLY | O_CLOEXEC);

	if (fd >= 0) {
		ssize_t r = write(fd, "off", 3);

		(void)r;
		close(fd);
	}
}

/* Set the driver's mmap_wc switch (kernel patch 0018) on or off; returns
 * 1 if it was on before, 0 if it was off or there is no switch. (A bool
 * parameter reads back as "Y"/"N" and takes "1"/"0".) */
static int set_mmap_wc(int on)
{
	char old = 0;
	int fd = open(MMAP_WC_PARAM, O_RDWR | O_CLOEXEC);

	if (fd < 0)
		return 0;
	if (read(fd, &old, 1) != 1)
		old = 0;
	if (pwrite(fd, on ? "1" : "0", 1, 0) != 1) {
		/* not root, or no such switch: nothing changed */
	}
	close(fd);
	return old == 'Y' || old == 'y' || old == '1';
}

/*
 * Map the pixels uncached. On the R36SX the write-combined mapping
 * (fb_writecombine=1, "uncached accelerated") loses some stores: the
 * emulators redraw every frame, so a lost pixel is replaced 16 ms later,
 * but the frontend draws its text once, and the lost strokes stayed
 * missing (confirmed on the console: clean with mmap_wc=0, broken with 1).
 * The switch is only read when a mapping is made, so it is turned off for
 * this mmap() alone and put back for the emulators, which map the screen
 * later (never at the same time: the frontend maps it with no game
 * running).
 */
static void *map_uncached(size_t len)
{
	int was_on = set_mmap_wc(0);
	void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);

	if (was_on)
		set_mmap_wc(1);
	return p;
}

static int set_mode(int bpp, int virt)
{
	var.bits_per_pixel = bpp;
	var.xres_virtual = var.xres;
	var.yres_virtual = var.yres * virt;
	var.yoffset = 0;
	var.activate = FB_ACTIVATE_NOW;
	if (ioctl(fb_fd, FBIOPUT_VSCREENINFO, &var))
		return -1;
	if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &var))
		return -1;
	return ioctl(fb_fd, FBIOGET_FSCREENINFO, &fix);
}

int fb_open(void)
{
	scale_off();
	fb_fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
	if (fb_fd < 0)
		goto fail;
	if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &var) ||
	    ioctl(fb_fd, FBIOGET_FSCREENINFO, &fix))
		goto fail;
	/* KD_GRAPHICS first, then 16 bpp, like RetroArch's x7fb and the
	 * PCSX4All port: a mode set in KD_TEXT becomes fbcon's own and
	 * comes back at every later KD_TEXT (the text console then shows
	 * its 32-bit colours in 16 bits). fb_close() does the reverse:
	 * KD_TEXT first, then 32 bpp. Opened first, so that the fail path
	 * (fb_close) gives the console back. */
	tty_fd = open("/dev/tty0", O_RDWR | O_CLOEXEC);
	if (tty_fd >= 0 && ioctl(tty_fd, KDSETMODE, KD_GRAPHICS)) {
		/* no console to grab: the screen may still work */
	}
	if (set_mode(16, 2) == 0 && var.yres_virtual >= 2 * var.yres) {
		npages = 2;
	} else if (set_mode(16, 1) == 0) {
		npages = 1;
	} else {
		goto fail;
	}
	if (var.bits_per_pixel != 16 || var.xres < 640 || var.yres < 480)
		goto fail;
	fb_len = (size_t)fix.line_length * var.yres_virtual;
	fb_mem = map_uncached(fb_len);
	if (fb_mem == MAP_FAILED) {
		fb_mem = NULL;
		goto fail;
	}
	back = npages == 2 ? 1 : 0;	/* the hidden page: page 0 is on screen */
	pending = 0;
	npresents = 0;
	return 0;
fail:
	fb_close();
	return -1;
}

void fb_close(void)
{
	if (fb_mem) {
		munmap((void *)fb_mem, fb_len);
		fb_mem = NULL;
	}
	if (tty_fd >= 0) {
		ioctl(tty_fd, KDSETMODE, KD_TEXT);
		close(tty_fd);
		tty_fd = -1;
	}
	if (fb_fd >= 0) {
		/* back to the console's mode (x7-browser's console_depth):
		 * one page shown from the top, at the console's depth */
		if (!ioctl(fb_fd, FBIOGET_VSCREENINFO, &var) &&
		    (var.bits_per_pixel != CONSOLE_BPP || var.yoffset ||
		     var.yres_virtual != var.yres)) {
			var.bits_per_pixel = CONSOLE_BPP;
			var.yres_virtual = var.yres;
			var.yoffset = 0;
			var.activate = FB_ACTIVATE_NOW;
			ioctl(fb_fd, FBIOPUT_VSCREENINFO, &var);
		}
		close(fb_fd);
		fb_fd = -1;
	}
	npages = 0;
}

/* Hand the screen to a game: drop the mapping and the fds, but
 * keep KD_GRAPHICS, the mode and the last (black) frame on screen, or the
 * text console (the boot log) would flash up before the emulator takes
 * over. The emulators set their own mode and switch back to KD_TEXT when
 * they quit; fb_open() takes the screen again afterwards. */
void fb_release(void)
{
	if (fb_mem) {
		munmap((void *)fb_mem, fb_len);
		fb_mem = NULL;
	}
	if (tty_fd >= 0) {
		close(tty_fd);		/* no KD_TEXT: the mode stays */
		tty_fd = -1;
	}
	if (fb_fd >= 0) {
		close(fb_fd);
		fb_fd = -1;
	}
	npages = 0;
	back = pending = 0;
}

void fb_present(const uint16_t *hi, int y0, int y1)
{
	uint32_t v = 0;
	uint8_t *base = (uint8_t *)fb_mem;
	size_t stride = (size_t)fix.line_length;
	int i;

	if (!fb_mem)
		return;
	/* both pages start with garbage: the first two frames are whole */
	if (npresents < 2) {
		y0 = 0;
		y1 = 480;
		npresents++;
	}
	if (y0 < 0)
		y0 = 0;
	if (y1 > 480)
		y1 = 480;
	if (pending) {
		/* the last pan may not have scanned out yet: wait for the
		 * vsync, then the page we are about to write is hidden */
		ioctl(fb_fd, FBIO_WAITFORVSYNC, &v);
		pending = 0;
	}
	for (i = y0; i < y1; i++) {
		uint8_t *dst = base + (size_t)back * var.yres * stride +
			     (size_t)i * stride;

		memcpy(dst, &hi[(size_t)i * 640], 640 * sizeof(uint16_t));
	}
	if (npages == 2) {
		struct fb_var_screeninfo vinfo = var;

		vinfo.yoffset = back * var.yres;
		if (ioctl(fb_fd, FBIOPAN_DISPLAY, &vinfo) == 0) {
			var.yoffset = vinfo.yoffset;
			back ^= 1;
			pending = 1;
		} else {
			/* the pan was refused: one page from now on, drawn
			 * in place into the page that is on screen (as
			 * x7fb_flip does), never panned again */
			npages = 1;
			/* var.yoffset only changes on our own successful
			 * pans: it is the page on screen. That page is two
			 * frames old, so the next presents are whole. */
			back = var.yoffset ? 1 : 0;
			pending = 0;
			npresents = 0;
		}
	}
}

#else /* X7_HEADLESS */

static uint16_t *pages;		/* two pages in RAM, no ioctls */
static size_t page_len;
static int page;

int fb_open(void)
{
	if (!pages) {
		page_len = (size_t)480 * 640 * 2;
		pages = malloc(page_len * 2);
		if (!pages)
			return -1;
	}
	page = 0;
	return 0;
}

void fb_close(void)
{
	/* the test build keeps its pages: the process is about to exit */
}

void fb_release(void)
{
	/* nothing to hand over in a test build */
}

void fb_present(const uint16_t *hi, int y0, int y1)
{
	uint8_t *dst = (uint8_t *)&pages[(size_t)page * 480 * 640];
	size_t stride = 640 * sizeof(uint16_t);
	int i;

	if (y0 < 0)
		y0 = 0;
	if (y1 > 480)
		y1 = 480;
	for (i = y0; i < y1; i++)
		memcpy(dst + (size_t)i * stride, &hi[(size_t)i * 640], stride);
	page = !page;
}

#endif

void fb_snapshot(const char *name)
{
#ifdef X7_HEADLESS
	const char *out = getenv("X7FE_OUT");
	char path[512];
	FILE *f;
	int x, y;

	if (!out || !out[0])
		return;
	snprintf(path, sizeof(path), "%s/%s.ppm", out, name);
	f = fopen(path, "wb");
	if (!f)
		return;
	fprintf(f, "P6\n640 480\n255\n");
	for (y = 0; y < 480; y++) {
		static uint8_t row[640 * 3];

		for (x = 0; x < 640; x++) {
			uint16_t c = gfx_hi[y][x];
			int r = (c >> 11) & 0x1f, g = (c >> 5) & 0x3f,
			    b = c & 0x1f;

			row[x * 3 + 0] = (uint8_t)((r << 3) | (r >> 2));
			row[x * 3 + 1] = (uint8_t)((g << 2) | (g >> 4));
			row[x * 3 + 2] = (uint8_t)((b << 3) | (b >> 2));
		}
		fwrite(row, 1, sizeof(row), f);
	}
	fclose(f);
#else
	(void)name;
#endif
}