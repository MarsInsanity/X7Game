/* SPDX-License-Identifier: Zlib */
/*
 * x7-joykey.h - the X7 pad as TreeFrogUI's joy_key word.
 *
 * TreeFrogUI's ports read their buttons from one 32-bit word in a System V
 * shared memory segment (ftok("/tmp/joy_key", 'a')) that a daemon on the
 * console keeps up to date. Two programs of this package keep it: x7-tfdriver.so,
 * from inside the port's own process (the native ports it is preloaded
 * into), and cubevol, the daemon itself (the launcher scripts, which run
 * programs a preload cannot reach). Both do it with the code below, so the
 * buttons are the same whoever serves them: the bit table, the devices read
 * (the pad's event devices in /dev/input, rescanned every second while
 * there are none) and the buttons kept out (FN, volume and power belong to
 * the console).
 *
 * It is a header and not a third source file because each program is built
 * from one file on its own (the package's Makefile, the tests): both
 * include it once and use PAD, the state, and pump(), the thread that keeps
 * PAD.word up to date, which needs only PAD.word set and PAD.stop to end.
 *
 * Built with -DX7TF_TEST (tests/ports) the device and segment paths come
 * from the environment (X7TF_INPUT, X7TF_JOYKEY).
 */
#ifndef X7_JOYKEY_H
#define X7_JOYKEY_H

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#ifdef X7TF_TEST
static const char *env_or(const char *name, const char *def)
{
	const char *v = getenv(name);
	return v && *v ? v : def;
}
#define INPUT_DIR	env_or("X7TF_INPUT", "/dev/input")
#define JOYKEY_PATH	env_or("X7TF_JOYKEY", "/tmp/joy_key")
#else
#define INPUT_DIR	"/dev/input"
#define JOYKEY_PATH	"/tmp/joy_key"
#endif

/* TreeFrogUI's joy_key bits (cubevol; picoarch's plat_sdl.c; the ports'
 * default table, overridden only by /mnt/sdcard/frogui/keymap.txt): SELECT 0,
 * START 3, UP 4, RIGHT 5, DOWN 6, LEFT 7, L2 8, R2 9, L1 10, R1 11, X 12,
 * A 13, B 14, Y 15. Bits 1 and 2 are not buttons. */
enum {
	JB_SELECT = 0, JB_START = 3, JB_UP = 4, JB_DOWN = 6, JB_RIGHT = 5,
	JB_LEFT = 7, JB_L2 = 8, JB_R2 = 9, JB_L1 = 10, JB_R1 = 11, JB_X = 12,
	JB_A = 13, JB_B = 14, JB_Y = 15,
};

/* the X7 pad's buttons (x7-padd, docs/MAKING-APPS.md): A is BTN_EAST */
static int key_bit(unsigned code)
{
	switch (code) {
	case BTN_EAST:		return JB_A;
	case BTN_SOUTH:		return JB_B;
	case BTN_NORTH:		return JB_X;
	case BTN_WEST:		return JB_Y;
	case BTN_TL:		return JB_L1;
	case BTN_TR:		return JB_R1;
	case BTN_TL2:		return JB_L2;
	case BTN_TR2:		return JB_R2;
	case BTN_SELECT:	return JB_SELECT;
	case BTN_START:		return JB_START;
	case BTN_DPAD_UP:	return JB_UP;
	case BTN_DPAD_DOWN:	return JB_DOWN;
	case BTN_DPAD_LEFT:	return JB_LEFT;
	case BTN_DPAD_RIGHT:	return JB_RIGHT;
	default:		return -1;	/* FN, volume, power: the console's */
	}
}

#define MAX_DEV	8
#define HAT_X	((1u << JB_LEFT) | (1u << JB_RIGHT))
#define HAT_Y	((1u << JB_UP) | (1u << JB_DOWN))

static struct {
	volatile uint32_t *word;	/* the shared word */
	int fd[MAX_DEV];
	uint32_t held[MAX_DEV];		/* what each device holds */
	int ndev;
	volatile int stop;
} PAD;

#define LONG_BITS (8 * sizeof(long))
#define TESTBIT(a, n) (((a)[(n) / LONG_BITS] >> ((n) % LONG_BITS)) & 1)

/* a device with the pad's buttons (not a keyboard, not the power key) */
static int is_pad(int fd)
{
	unsigned long keys[(KEY_MAX + LONG_BITS) / LONG_BITS];

	memset(keys, 0, sizeof(keys));
	if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0) {
#ifdef X7TF_TEST
		return 1;		/* a FIFO standing in for one */
#else
		return 0;
#endif
	}
	return TESTBIT(keys, BTN_START) || TESTBIT(keys, BTN_SOUTH) ||
	       TESTBIT(keys, BTN_DPAD_UP) || TESTBIT(keys, BTN_TL2);
}

static void scan_devices(void)
{
	DIR *d = opendir(INPUT_DIR);
	struct dirent *e;
	char path[300];

	if (!d)
		return;
	while ((e = readdir(d)) && PAD.ndev < MAX_DEV) {
		int fd;

		if (strncmp(e->d_name, "event", 5) != 0)
			continue;
		snprintf(path, sizeof(path), "%s/%s", INPUT_DIR, e->d_name);
		fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0)
			continue;
		if (!is_pad(fd)) {
			close(fd);
			continue;
		}
		PAD.fd[PAD.ndev] = fd;
		PAD.held[PAD.ndev] = 0;
		PAD.ndev++;
	}
	closedir(d);
}

static void drop_device(int i)
{
	close(PAD.fd[i]);
	PAD.ndev--;
	PAD.fd[i] = PAD.fd[PAD.ndev];
	PAD.held[i] = PAD.held[PAD.ndev];
}

static void publish(void)
{
	uint32_t all = 0;
	int i;

	for (i = 0; i < PAD.ndev; i++)
		all |= PAD.held[i];
	*PAD.word = all;
}

static void handle(int i, const struct input_event *ev)
{
	uint32_t *h = &PAD.held[i];

	if (ev->type == EV_KEY) {
		int b = key_bit(ev->code);
		if (b < 0)
			return;
		if (ev->value)
			*h |= 1u << b;
		else
			*h &= ~(1u << b);
	} else if (ev->type == EV_ABS && ev->code == ABS_HAT0X) {
		*h &= ~HAT_X;
		if (ev->value < 0)
			*h |= 1u << JB_LEFT;
		else if (ev->value > 0)
			*h |= 1u << JB_RIGHT;
	} else if (ev->type == EV_ABS && ev->code == ABS_HAT0Y) {
		*h &= ~HAT_Y;
		if (ev->value < 0)
			*h |= 1u << JB_UP;
		else if (ev->value > 0)
			*h |= 1u << JB_DOWN;
	}
}

static void *pump(void *arg)
{
	struct pollfd pfd[MAX_DEV];
	struct input_event ev[16];
	time_t last_scan = 0;
	int i;

	(void)arg;
	while (!PAD.stop) {
		if (PAD.ndev == 0 && time(NULL) != last_scan) {
			/* (again every second while there is none) */
			last_scan = time(NULL);
			scan_devices();
		}
		for (i = 0; i < PAD.ndev; i++) {
			pfd[i].fd = PAD.fd[i];
			pfd[i].events = POLLIN;
			pfd[i].revents = 0;
		}
		if (poll(pfd, (nfds_t)PAD.ndev, 100) <= 0)
			continue;
		for (i = PAD.ndev - 1; i >= 0; i--) {
			ssize_t n, k;

			if (!pfd[i].revents)
				continue;
			n = read(PAD.fd[i], ev, sizeof(ev));
			if (n < 0 && (errno == EAGAIN || errno == EINTR))
				continue;
			if (n <= 0 || (pfd[i].revents & (POLLERR | POLLHUP | POLLNVAL) &&
				       !(pfd[i].revents & POLLIN))) {
				drop_device(i);	/* gone: what it held is released */
				continue;
			}
			for (k = 0; k < n / (ssize_t)sizeof(ev[0]); k++)
				handle(i, &ev[k]);
		}
		publish();
	}
	return NULL;
}

#endif /* X7_JOYKEY_H */
