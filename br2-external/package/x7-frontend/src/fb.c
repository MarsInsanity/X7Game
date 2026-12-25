// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * fb - the screen: /dev/fb0 in RGB565 with two pages and page flipping,
 * exactly like the x7fb driver in the retroarch package (FBIOPAN_DISPLAY +
 * FBIO_WAITFORVSYNC), or, in a headless build (X7_HEADLESS), two pages in
 * RAM and snapshots to PPM files.
 *
 * The framebuffer is mapped the way the system says (write-combined by
 * default, fb_writecombine): present() writes whole rows with plain 32-bit
 * stores (put_row(), never memcpy), in order, and never reads the fb. Only
 * the rows that changed are copied.
 *
 * The overlay at the end is for the in-game menu: it draws over a stopped
 * emulator's screen as it finds it, and puts it all back.
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "fb.h"
#include "pathof.h"
#include "gfx.h"
#include "movelog.h"
#include "perf.h"

#define SCALE_SYSFS \
	"/sys/bus/platform/devices/1883a000.framebuffer/scale"
#define WC_SYSFS \
	"/sys/module/hc16xx_gma_fb/parameters/mmap_wc"
#define RUN_CONF	"/run/x7game.conf"
#define CONSOLE_BPP	32		/* the depth the screen console boots in */

void fb_wc_restore(void)
{
	char path[600], line[256];
	int fd, on = -1, e;
	ssize_t r;
	FILE *f;

	path_of(path, sizeof(path), RUN_CONF);
	f = fopen(path, "re");
	if (!f) {
		if (errno != ENOENT)
			fprintf(stderr, "x7-frontend: cannot read %s for "
				"fb_writecombine: %s\n", path, strerror(errno));
		return;
	}
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!strncmp(line, "fb_writecombine=", 16))
			on = !strcmp(line + 16, "1");
	}
	fclose(f);
	if (on < 0)
		return;
	path_of(path, sizeof(path), WC_SYSFS);
	fd = open(path, O_WRONLY | O_CLOEXEC);
	if (fd < 0) {
		if (errno != ENOENT)
			fprintf(stderr, "x7-frontend: cannot open %s to set "
				"mmap_wc=%d: %s\n", path, on, strerror(errno));
		return;
	}
	r = write(fd, on ? "1" : "0", 1);
	e = errno;
	close(fd);
	if (r != 1)
		fprintf(stderr, "x7-frontend: cannot restore mmap_wc=%d: %s\n",
			on, (r < 0) ? strerror(e) : "short write");
}

/*
 * One 640-pixel row into the screen with plain 32-bit stores, 8 at a time.
 * Never memcpy into the screen: into the write-combined mapping
 * (fb_writecombine=1, the 74K's "uncached accelerated"), glibc's memcpy
 * leaves runs of words holding the data of the word before them, which
 * smears every anti-aliased edge (measured on the R36SX by reading the
 * page back: ~5,500 wrong pixels per frame with memcpy, none with plain
 * 32-bit or 16-bit stores, with or without a sync). The emulators write
 * the screen this way too (x7fb_put_row, x7_fb_write_words).
 */
static void put_row(volatile uint8_t *dst, const uint16_t *src)
{
	volatile uint32_t *d = (volatile uint32_t *)dst;
	const uint32_t *s = (const uint32_t *)src;
	int i;

	for (i = 0; i < 640 / 2; i += 8) {
		uint32_t a = s[i], b = s[i + 1], c = s[i + 2], e = s[i + 3];
		uint32_t f = s[i + 4], g = s[i + 5], h = s[i + 6], k = s[i + 7];

		d[i] = a;
		d[i + 1] = b;
		d[i + 2] = c;
		d[i + 3] = e;
		d[i + 4] = f;
		d[i + 5] = g;
		d[i + 6] = h;
		d[i + 7] = k;
	}
}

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
	/* O_NONBLOCK: the console write below must never hold the start
	 * up (the ioctls do not care) */
	tty_fd = open("/dev/tty0", O_RDWR | O_NONBLOCK | O_CLOEXEC);
	if (tty_fd >= 0 && ioctl(tty_fd, KDSETMODE, KD_GRAPHICS) == 0) {
		/* the boot page's palette and cursor (x7-bootpage): the
		 * console's own again, for text after us (shutdown,
		 * x7-browser) - the palette reset, plain attributes and no
		 * cursor, as vt.global_cursor_default=0 has it. In
		 * KD_GRAPHICS nothing of it shows */
		static const char reset[] = "\033]R\033[0m\033[?25l";

		if (write(tty_fd, reset, sizeof(reset) - 1) < 0) {
			/* nothing to do: the screen is ours either way */
		}
	}
	/* else no console to grab: the screen may still work */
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
	fb_mem = mmap(NULL, fb_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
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
	/* no row to write: no flip either. The last present that wrote
	 * rows was followed by one that wrote them again into the other
	 * page (frame.c presents the union of this and the last frame's
	 * rows), so both pages hold the same picture: a flip would change
	 * nothing but cost a pan and a wait for the vsync, 30 times a
	 * second on a page at rest */
	if (y0 >= y1)
		return;
	if (pending) {
		/* the last pan may not have scanned out yet: wait for the
		 * vsync, then the page we are about to write is hidden */
		long long t = mv_us();

		ioctl(fb_fd, FBIO_WAITFORVSYNC, &v);
		if (x7mv.on)
			x7mv.vsync_us += (long)(mv_us() - t);
		pending = 0;
	}
	for (i = y0; i < y1; i++) {
		uint8_t *dst = base + (size_t)back * var.yres * stride +
			     (size_t)i * stride;

		put_row(dst, &hi[(size_t)i * 640]);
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
int fb_presents, fb_flips;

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
	fb_presents++;
	if (y0 >= y1)
		return;		/* as on the console: no rows, no flip */
	PF(present_rows, y1 - y0);
	for (i = y0; i < y1; i++)
		memcpy(dst + (size_t)i * stride, &hi[(size_t)i * 640], stride);
	page = !page;
	fb_flips++;
}

#endif

#ifdef X7_HEADLESS
/* 640x480 RGB565 -> $X7FE_OUT/<name>.ppm */
static void write_ppm(const char *name, const uint16_t *pix)
{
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
			uint16_t c = pix[(size_t)y * 640 + x];
			int r = (c >> 11) & 0x1f, g = (c >> 5) & 0x3f,
			    b = c & 0x1f;

			row[x * 3 + 0] = (uint8_t)((r << 3) | (r >> 2));
			row[x * 3 + 1] = (uint8_t)((g << 2) | (g >> 4));
			row[x * 3 + 2] = (uint8_t)((b << 3) | (b >> 2));
		}
		fwrite(row, 1, sizeof(row), f);
	}
	fclose(f);
}
#endif

void fb_snapshot(const char *name)
{
#ifdef X7_HEADLESS
	const char *out = getenv("X7FE_OUT");
	char path[512];

	write_ppm(name, gfx_hi[0]);
	/* X7FE_DRAWLOG: what the frame drew, beside it (rtlcheck.py) */
	if (out && out[0] && gfx_drawlog_on()) {
		snprintf(path, sizeof(path), "%s/%s.draw", out, name);
		gfx_drawlog_write(path);
	}
#else
	(void)name;
#endif
}

/* ---------------------------------------------- over a stopped game */

#define FB_DEV	"/dev/fb0"

static struct {
	int fd;
	uint8_t *map;
	size_t len;
	size_t stride;
	uint8_t *page;		/* the page that is on the screen */
	uint16_t *saved;	/* its 640x480 pixels as they were */
	struct fb_scale scale;	/* the scaler as it was */
	int scale_off;		/* we switched it off */
} ov = { .fd = -1 };

/* What puts the scaler back, made ready before it is switched off, so that a
 * crash handler only has to open, write and close */
static char back_path[600], back_line[64];
static volatile sig_atomic_t back_len;	/* 0: nothing to put back */

static void write_scale(const char *line)
{
	char path[600];
	int fd;

	path_of(path, sizeof(path), SCALE_SYSFS);
	fd = open(path, O_WRONLY | O_TRUNC | O_CLOEXEC);
	if (fd >= 0) {
		ssize_t r = write(fd, line, strlen(line));

		(void)r;
		close(fd);
	}
}

/* The kernel shows "W H OW OH OX OY sharp|smooth", or "off". -1: it is on,
 * or may be, with a setting that cannot be read, so it could not be put
 * back: nothing must be drawn. The attribute is world-readable on purpose:
 * x7ui runs in an app's sandbox as uid "apps" and has to read it, only
 * root writes it */
static int read_scale(struct fb_scale *s)
{
	char path[600], line[96], mode[8];
	int ret = -1;
	FILE *f;

	memset(s, 0, sizeof(*s));
	path_of(path, sizeof(path), SCALE_SYSFS);
	f = fopen(path, "re");
	if (!f)
		return errno == ENOENT ? 0 : -1;  /* an older kernel: none */
	if (!fgets(line, sizeof(line), f)) {
		/* nothing to go by */
	} else if (!strncmp(line, "off", 3)) {
		ret = 0;
	} else if (sscanf(line, "%d %d %d %d %d %d %7s", &s->src_w, &s->src_h,
		   &s->out_w, &s->out_h, &s->out_x, &s->out_y, mode) == 7 &&
	    s->src_w > 0 && s->src_w <= 640 &&
	    s->src_h > 0 && s->src_h <= 480 &&
	    s->out_w > 0 && s->out_x >= 0 && s->out_w <= 640 - s->out_x &&
	    s->out_h > 0 && s->out_y >= 0 && s->out_h <= 480 - s->out_y) {
		s->sharp = !strcmp(mode, "sharp");
		s->on = 1;
		ret = 0;
	}
	fclose(f);
	return ret;
}

/* Which page is on the screen, and where. The mode, the console's KD mode
 * and the pan offset stay the emulator's: nothing of them is set here */
static int shown_page(size_t *offset)
{
#ifdef X7_HEADLESS
	/* a file stands in for the screen: two pages; the test says which
	 * one is shown */
	struct stat st;

	ov.stride = 640 * 2;
	ov.len = ov.stride * 960;
	*offset = getenv("X7FE_FB_PAGE") ? ov.stride * 480 : 0;
	return fstat(ov.fd, &st) || st.st_size < (off_t)ov.len ? -1 : 0;
#else
	struct fb_var_screeninfo v;
	struct fb_fix_screeninfo x;
	uint32_t crtc = 0;

	if (ioctl(ov.fd, FBIOGET_VSCREENINFO, &v) ||
	    ioctl(ov.fd, FBIOGET_FSCREENINFO, &x))
		return -1;
	if (v.bits_per_pixel != 16 || v.xres < 640 || v.yres < 480 ||
	    x.line_length < 640 * 2 ||
	    (size_t)x.line_length * (v.yoffset + 480) > x.smem_len)
		return -1;
	/* a flip asked for just before the emulator stopped: let it happen,
	 * so that the page written is the page seen */
	ioctl(ov.fd, FBIO_WAITFORVSYNC, &crtc);
	ov.stride = x.line_length;
	ov.len = x.smem_len;
	*offset = (size_t)v.yoffset * x.line_length;
	return 0;
#endif
}

int fb_overlay_open(void)
{
	char path[600];
	size_t offset = 0;
	int x, y;

	path_of(path, sizeof(path), FB_DEV);
	ov.scale_off = 0;
	ov.fd = open(path, O_RDWR | O_CLOEXEC);
	if (ov.fd < 0 || shown_page(&offset) || read_scale(&ov.scale))
		goto fail;
	ov.map = mmap(NULL, ov.len, PROT_READ | PROT_WRITE, MAP_SHARED,
		      ov.fd, 0);
	if (ov.map == MAP_FAILED) {
		ov.map = NULL;
		goto fail;
	}
	ov.saved = malloc((size_t)640 * 480 * 2);
	if (!ov.saved)
		goto fail;
	ov.page = ov.map + offset;
	for (y = 0; y < 480; y++) {
		/* 32-bit loads, as for the writing */
		const volatile uint32_t *s = (const volatile uint32_t *)
			(ov.page + (size_t)y * ov.stride);
		uint32_t *d = (uint32_t *)&ov.saved[(size_t)y * 640];

		for (x = 0; x < 640 / 2; x++)
			d[x] = s[x];
	}
	return 0;
fail:
	fb_overlay_close(0, 0);
	return -1;
}

const uint16_t *fb_overlay_page(void)
{
	return ov.saved;
}

const struct fb_scale *fb_overlay_scale(void)
{
	return &ov.scale;
}

static void put_page(const uint16_t *pix)
{
	int y;

	for (y = 0; y < 480; y++)
		put_row(ov.page + (size_t)y * ov.stride,
			&pix[(size_t)y * 640]);
}

void fb_overlay_show(const uint16_t *hi)
{
	if (!ov.page)
		return;
	put_page(hi);
	/* after the pixels: the other way round the game's small picture
	 * would show unscaled for a moment */
	if (ov.scale.on && !ov.scale_off) {
		path_of(back_path, sizeof(back_path), SCALE_SYSFS);
		snprintf(back_line, sizeof(back_line), "%d %d %d %d %s",
			 ov.scale.src_w, ov.scale.src_h, ov.scale.out_w,
			 ov.scale.out_h, ov.scale.sharp ? "sharp" : "smooth");
		back_len = (sig_atomic_t)strlen(back_line);
		write_scale("off");
		ov.scale_off = 1;
	}
}

void fb_overlay_scale_back(void)
{
	int fd;

	if (!back_len)
		return;
	fd = open(back_path, O_WRONLY | O_TRUNC | O_CLOEXEC);
	if (fd >= 0) {
		ssize_t r = write(fd, back_line, (size_t)back_len);

		(void)r;
		close(fd);
	}
}

void fb_overlay_close(int pixels, int scale)
{
	/* the pixels first, for the same reason as above */
	if (pixels && ov.page && ov.saved)
		put_page(ov.saved);
	if (scale && ov.scale_off)
		write_scale(back_line);
	back_len = 0;
	ov.scale_off = 0;
	if (ov.map)
		munmap(ov.map, ov.len);
	if (ov.fd >= 0)
		close(ov.fd);
	free(ov.saved);
	ov.fd = -1;
	ov.map = ov.page = NULL;
	ov.saved = NULL;
}

#ifdef X7_HEADLESS
/* what the stand-in screen shows now */
void fb_overlay_snapshot(const char *name)
{
	size_t n = (size_t)640 * 480;
	uint16_t *pix = malloc(n * 2);
	char path[600];
	FILE *f;

	path_of(path, sizeof(path), FB_DEV);
	f = fopen(path, "rbe");
	if (pix && f &&
	    !fseek(f, getenv("X7FE_FB_PAGE") ? (long)n * 2 : 0, SEEK_SET) &&
	    fread(pix, 2, n, f) == n)
		write_ppm(name, pix);
	if (f)
		fclose(f);
	free(pix);
	/* X7FE_DRAWLOG: what the FN menu's last frame drew (rtlcheck.py) */
	if (getenv("X7FE_OUT") && getenv("X7FE_OUT")[0] && gfx_drawlog_on()) {
		snprintf(path, sizeof(path), "%s/%s.draw", getenv("X7FE_OUT"),
			 name);
		gfx_drawlog_write(path);
	}
}
#endif