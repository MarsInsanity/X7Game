// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * safemenu - x7-browser.c as it is, with the console's devices and commands
 * faked at link time (ld --wrap), to drive "x7-browser --safe":
 *
 *   safemenu <keys> [browser argument...]
 *
 * keys: D down, A. When they are used up the run is ended (exit 3). Every
 * file or folder the program opens, and every command it would run, is said
 * on stderr; the screen is stdout. /dev/fb0 is as a crashed game leaves it,
 * 16 bits on its second page, and a mode written to it is said (FBPUT).
 */
#define main browser_main
#include "../../br2-external/package/x7-hwmon/src/x7-browser.c"
#undef main

DIR *__real_opendir(const char *path);
FILE *__real_fopen(const char *path, const char *mode);
FILE *__real_popen(const char *cmd, const char *mode);
ssize_t __real_read(int fd, void *buf, size_t n);
int __real_open(const char *path, int flags, ...);

static int keys[2];
static int pad_fd = -1;

DIR *__wrap_opendir(const char *path)
{
	fprintf(stderr, "OPENDIR %s\n", path);
	/* one input device: the pad */
	if (!strcmp(path, "/dev/input"))
		return __real_opendir(getenv("SAFEMENU_INPUT"));
	return NULL;
}

FILE *__wrap_fopen(const char *path, const char *mode)
{
	(void)mode;
	fprintf(stderr, "FOPEN %s\n", path);
	return NULL;
}

int __wrap_open(const char *path, int flags, ...)
{
	fprintf(stderr, "OPEN %s\n", path);
	if (!strncmp(path, "/dev/input/", 11)) {
		pad_fd = dup(keys[0]);
		return pad_fd;
	}
	if (!strcmp(path, "/dev/fb0"))
		return dup(keys[0]);	/* only ioctl and close use it */
	return -1;
}

int __wrap_ioctl(int fd, unsigned long req, ...)
{
	va_list ap;
	void *p;

	va_start(ap, req);
	p = va_arg(ap, void *);
	va_end(ap);
	/* by request, not by fd: the pad may get the screen's old number */
	if (req == FBIOGET_VSCREENINFO) {
		struct fb_var_screeninfo *v = p;

		memset(v, 0, sizeof(*v));
		v->xres = v->xres_virtual = 640;
		v->yres = 480;
		v->yres_virtual = 960;
		v->yoffset = 480;
		v->bits_per_pixel = 16;
		return 0;
	}
	if (req == FBIOPUT_VSCREENINFO) {
		const struct fb_var_screeninfo *v = p;

		fprintf(stderr, "FBPUT bpp=%u yres_virtual=%u yoffset=%u\n",
			v->bits_per_pixel, v->yres_virtual, v->yoffset);
		return 0;
	}
	if (fd == pad_fd && req == EVIOCGNAME(96)) {
		strcpy(p, PAD_NAME);
		return 0;
	}
	return -1;
}

/* one event at a time: the menu drops what is queued after an action */
ssize_t __wrap_read(int fd, void *buf, size_t n)
{
	if (fd == pad_fd)
		n = sizeof(struct input_event);
	return __real_read(fd, buf, n);
}

FILE *__wrap_popen(const char *cmd, const char *mode)
{
	const char *fake = getenv("SAFEMENU_REPORT");

	fprintf(stderr, "POPEN %s\n", cmd);
	return __real_popen(fake ? fake : "false", mode);
}

int __wrap_execl(const char *path, const char *arg, ...)
{
	(void)arg;
	fprintf(stderr, "EXEC %s\n", path);
	_exit(0);
}

unsigned int __wrap_sleep(unsigned int s)
{
	fprintf(stderr, "SLEEP %u\n", s);
	return 0;
}

static void on_alarm(int sig)
{
	(void)sig;
	_exit(3);
}

int main(int argc, char **argv)
{
	char *av[8] = { "x7-browser" };
	const char *k;
	int i;

	if (argc < 2 || pipe(keys))
		return 2;
	for (k = argv[1]; *k; k++) {
		struct input_event ev;

		memset(&ev, 0, sizeof(ev));
		ev.type = EV_KEY;
		ev.code = *k == 'D' ? BTN_DPAD_DOWN : BTN_EAST;
		for (ev.value = 1; ev.value >= 0; ev.value--)
			if (write(keys[1], &ev, sizeof(ev)) != sizeof(ev))
				return 2;
	}
	for (i = 2; i < argc && i < 8; i++)
		av[i - 1] = argv[i];
	signal(SIGALRM, on_alarm);
	alarm(2);
	return browser_main(argc - 1, av);
}
