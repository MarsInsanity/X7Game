/* LD_PRELOAD: /dev/fb0 as a 640x480 memory file, for a host RetroArch.
 * And a card that gives up: with X7T_CUT=<part of a path>, a file opened for
 * writing whose path has it is truncated as usual and then
 *   X7T_HOW=full  every write fails as on a full card
 *   X7T_HOW=die   1000 bytes reach it and the process is killed */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static int fb_fd = -1;
static struct fb_var_screeninfo var = {
	.xres = 640, .yres = 480, .xres_virtual = 640, .yres_virtual = 960,
	.bits_per_pixel = 32,
};

static int do_open(const char *path, int flags, mode_t mode)
{
	static int (*real)(const char *, int, ...);

	if (!real)
		real = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open");
	if (!strcmp(path, "/dev/fb0")) {
		fb_fd = memfd_create("fb0", MFD_CLOEXEC);
		if (ftruncate(fb_fd, 640 * 960 * 4))
			return -1;
		return fb_fd;
	}
	return real(path, flags, mode);
}

int open(const char *path, int flags, ...)
{
	va_list ap;
	mode_t mode;

	va_start(ap, flags);
	mode = va_arg(ap, mode_t);
	va_end(ap);
	return do_open(path, flags, mode);
}
int open64(const char *path, int flags, ...)
{
	va_list ap;
	mode_t mode;

	va_start(ap, flags);
	mode = va_arg(ap, mode_t);
	va_end(ap);
	return do_open(path, flags | O_LARGEFILE, mode);
}

static ssize_t die_write(void *c, const char *buf, size_t n)
{
	if (write((int)(intptr_t)c, buf, n < 1000 ? n : 1000) < 0)
		n = 0;
	raise(SIGKILL);
	return n;
}

static FILE *do_fopen(const char *name, const char *path, const char *mode)
{
	FILE *(*real)(const char *, const char *) =
		(FILE *(*)(const char *, const char *))dlsym(RTLD_NEXT, name);
	const char *cut = getenv("X7T_CUT"), *how = getenv("X7T_HOW");
	cookie_io_functions_t io = { .write = die_write };
	FILE *f;

	if (mode[0] != 'w' || !cut || !how || !strstr(path, cut))
		return real(path, mode);
	if (!(f = real(path, mode)))
		return NULL;
	if (!strcmp(how, "die"))
		return fopencookie((void *)(intptr_t)dup(fileno(f)), "w", io);
	fclose(f);
	return real("/dev/full", mode);
}

FILE *fopen(const char *path, const char *mode)
{
	return do_fopen("fopen", path, mode);
}
FILE *fopen64(const char *path, const char *mode)
{
	return do_fopen("fopen64", path, mode);
}

int ioctl(int fd, unsigned long req, ...)
{
	static int (*real)(int, unsigned long, ...);
	va_list ap;
	void *arg;

	va_start(ap, req);
	arg = va_arg(ap, void *);
	va_end(ap);
	if (!real)
		real = (int (*)(int, unsigned long, ...))dlsym(RTLD_NEXT, "ioctl");
	if (fd >= 0 && fd == fb_fd) {
		if (req == FBIOGET_VSCREENINFO)
			*(struct fb_var_screeninfo *)arg = var;
		else if (req == FBIOPUT_VSCREENINFO)
			var = *(struct fb_var_screeninfo *)arg;
		else if (req == FBIOGET_FSCREENINFO) {
			struct fb_fix_screeninfo *f = arg;

			memset(f, 0, sizeof(*f));
			f->line_length = 640 * var.bits_per_pixel / 8;
			f->smem_len = 640 * 960 * 4;
		}
		return 0;
	}
	return real(fd, req, arg);
}
