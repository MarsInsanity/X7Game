/* LD_PRELOAD: /dev/fb0 as a 640x480 memory file, for a host RetroArch */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdarg.h>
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
