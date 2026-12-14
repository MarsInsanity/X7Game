// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * test_watch - the in-game menu's way to the buttons (input.c's watch_*,
 * the console's build, not the script's) over fake evdev devices: pipes
 * behind wrapped open(), ioctl() and opendir() (the link flags of run-tests.sh).
 * What the kernel does that matters: a device grabbed by another process
 * (EVIOCGRAB) refuses a second grab with EBUSY and gives the others none
 * of its events. A port in its box may grab the virtual pad it reads (SF2):
 * the menu then reads, and grabs, the raw buttons.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "input.h"

static int failed;

#define CHECK(c) do { if (!(c)) { \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
	failed = 1; } } while (0)

/* ------------------------------------------------------ the fake devices */

#define NDEV 4

struct fake {
	const char *name;
	int keys[8];		/* the KEY codes it has, 0 ended */
	int present;		/* /dev/input/event<i> is there */
	int busy;		/* another process holds the grab */
	int grabbed;		/* we hold it */
	int rfd, wfd;		/* the pipe: the frontend reads rfd */
} dev[NDEV];

static int next_entry;
static struct dirent ent[NDEV];
static char marker;
/* which fake a pipe fd belongs to: a rescan closes one device's fd and
 * opens another's, and the number is reused (by_fd must not hand the new
 * device the closed one's name and keys) */
static int owner[64];

DIR *__real_opendir(const char *);
struct dirent *__real_readdir(DIR *);
int __real_closedir(DIR *);
int __real_open(const char *, int, ...);

DIR *__wrap_opendir(const char *path)
{
	if (!strcmp(path, "/dev/input")) {
		next_entry = 0;
		return (DIR *)&marker;
	}
	return __real_opendir(path);
}

struct dirent *__wrap_readdir(DIR *d)
{
	if (d != (DIR *)&marker)
		return __real_readdir(d);
	while (next_entry < NDEV) {
		int i = next_entry++;

		if (dev[i].present) {
			memset(&ent[i], 0, sizeof(ent[i]));
			snprintf(ent[i].d_name, sizeof(ent[i].d_name),
				 "event%d", i);
			return &ent[i];
		}
	}
	return NULL;
}

int __wrap_closedir(DIR *d)
{
	return d == (DIR *)&marker ? 0 : __real_closedir(d);
}

int __wrap_open(const char *path, int flags, ...)
{
	int i, p[2];

	if (sscanf(path, "/dev/input/event%d", &i) == 1 && i >= 0 &&
	    i < NDEV && dev[i].present) {
		if (pipe2(p, O_NONBLOCK | O_CLOEXEC))
			return -1;
		dev[i].rfd = p[0];
		dev[i].wfd = p[1];
		if (p[0] >= 0 && p[0] < 64)
			owner[p[0]] = i;
		return p[0];
	}
	return __real_open(path, flags, 0);
}

static struct fake *by_fd(int fd)
{
	return fd >= 0 && fd < 64 && owner[fd] >= 0 ? &dev[owner[fd]] : NULL;
}

int __wrap_ioctl(int fd, unsigned long req, ...)
{
	struct fake *d = by_fd(fd);
	va_list ap;
	void *arg;

	va_start(ap, req);
	arg = va_arg(ap, void *);
	va_end(ap);
	if (!d || _IOC_TYPE(req) != 'E') {
		errno = ENOTTY;
		return -1;
	}
	switch (_IOC_NR(req)) {
	case 0x06:			/* EVIOCGNAME */
		snprintf(arg, _IOC_SIZE(req), "%s", d->name);
		return 0;
	case 0x20 + EV_KEY: {		/* EVIOCGBIT(EV_KEY) */
		unsigned long *bits = arg;
		int k;

		for (k = 0; d->keys[k]; k++)
			bits[d->keys[k] / (8 * sizeof(long))] |=
				1UL << (d->keys[k] % (8 * sizeof(long)));
		return 0;
	}
	case 0xa0:			/* EVIOCSCLOCKID */
		return 0;
	case 0x90:			/* EVIOCGRAB */
		if ((int)(long)arg) {
			if (d->busy || d->grabbed) {
				errno = EBUSY;
				return -1;
			}
			d->grabbed = 1;
		} else {
			if (!d->grabbed) {
				errno = EINVAL;
				return -1;
			}
			d->grabbed = 0;
		}
		return 0;
	}
	errno = ENOTTY;
	return -1;
}

/* ------------------------------------------------------------- the tests */

static long ev_sec = 1000, ev_usec;

/* an event on a device's pipe, as the kernel would queue it (what a device
 * someone else grabbed never gets: the test writes nothing there) */
static void send(int i, int type, int code, int value)
{
	struct input_event e;

	memset(&e, 0, sizeof(e));
	e.input_event_sec = ev_sec;
	e.input_event_usec = ev_usec;
	e.type = type;
	e.code = code;
	e.value = value;
	CHECK(write(dev[i].wfd, &e, sizeof(e)) == (ssize_t)sizeof(e));
}

static void reset(void)
{
	int i;

	for (i = 0; i < NDEV; i++) {
		if (dev[i].present) {
			close(dev[i].rfd);
			close(dev[i].wfd);
		}
	}
	memset(dev, 0, sizeof(dev));
}

enum { PAD, RAW, FN, NEW };

/* the console's devices: the virtual pad, the raw buttons, the FN key */
static void make(int pad_busy, int with_pad, int with_raw)
{
	reset();
	dev[PAD] = (struct fake){ .name = "X7 Game Gamepad",
		.keys = { BTN_EAST, BTN_SOUTH, BTN_NORTH, BTN_WEST, BTN_MODE },
		.present = with_pad, .busy = pad_busy };
	dev[RAW] = (struct fake){ .name = "gpio-keys",
		.keys = { BTN_EAST, BTN_SOUTH, BTN_DPAD_UP, BTN_DPAD_DOWN },
		.present = with_raw };
	dev[FN] = (struct fake){ .name = "serializer-keys",
		.keys = { BTN_MODE }, .present = 1 };
}

static void drain(void)
{
	watch_read();
	while (watch_key() >= 0)
		;
}

/* the menu is up: which device it reads and grabs, and what a press does */
static void menu_up(int pad_busy, int with_pad, int with_raw)
{
	make(pad_busy, with_pad, with_raw);
	watch_open();
	watch_menu(1);
}

static void test_pad_free(void)
{
	menu_up(0, 1, 1);
	CHECK(dev[PAD].grabbed && !dev[RAW].grabbed);
	CHECK(!watch_raw_grab());
	send(PAD, EV_KEY, BTN_EAST, 1);		/* the pad: A */
	send(PAD, EV_SYN, SYN_REPORT, 0);
	send(RAW, EV_KEY, BTN_SOUTH, 1);	/* not the menu's device */
	watch_read();
	CHECK(watch_key() == K_A);
	CHECK(watch_key() == -1);
	watch_menu(0);
	CHECK(!dev[PAD].grabbed && !dev[RAW].grabbed);
	watch_close();
}

/* SF2: a port holds the pad. The menu used to read nothing at all */
static void test_pad_held_by_a_port(void)
{
	menu_up(1, 1, 1);
	CHECK(!dev[PAD].grabbed);		/* EBUSY: not ours */
	CHECK(dev[RAW].grabbed);		/* the raw buttons are */
	CHECK(watch_raw_grab());		/* x7-hwmon is told */
	send(RAW, EV_KEY, BTN_EAST, 1);		/* raw: BTN_EAST is A */
	send(RAW, EV_KEY, BTN_DPAD_DOWN, 1);
	/* (the port holds the pad: the kernel gives the menu nothing from it
	 * - and were something to come, it is not the menu's device) */
	send(PAD, EV_KEY, BTN_NORTH, 1);
	watch_read();
	CHECK(watch_key() == K_A);
	CHECK(watch_key() == K_DOWN);
	CHECK(watch_key() == -1);
	/* back to the game: what we grabbed is let go, not the port's */
	watch_menu(0);
	CHECK(!dev[RAW].grabbed && !dev[PAD].grabbed && dev[PAD].busy);
	CHECK(!watch_raw_grab());
	/* the next menu asks again (the port may have let go) */
	dev[PAD].busy = 0;
	watch_menu(1);
	CHECK(dev[PAD].grabbed && !dev[RAW].grabbed && !watch_raw_grab());
	watch_menu(0);
	watch_close();
}

static void test_no_pad(void)
{
	menu_up(0, 0, 1);			/* no x7-padd: as before */
	CHECK(dev[RAW].grabbed && watch_raw_grab());
	send(RAW, EV_KEY, BTN_EAST, 1);
	watch_read();
	CHECK(watch_key() == K_A);
	watch_menu(0);
	CHECK(!dev[RAW].grabbed && !watch_raw_grab());
	watch_close();
}

/* a held pad and nothing to fall back on: no crash, nothing grabbed */
static void test_held_and_no_raw(void)
{
	menu_up(1, 1, 0);
	CHECK(!dev[PAD].grabbed);
	send(PAD, EV_KEY, BTN_EAST, 1);
	watch_read();
	CHECK(watch_key() == -1);
	watch_menu(0);
	watch_close();
}

/* FN, the tap that opens the menu, is the raw key's: a held pad does not
 * hide it (the pad's copy of it, when there is one, is not counted) */
static void test_fn_tap(void)
{
	int tapped;

	make(1, 1, 1);
	watch_open();
	send(FN, EV_KEY, BTN_MODE, 1);
	ev_usec += 100000;		/* 100 ms later: a tap (under 700 ms) */
	send(FN, EV_KEY, BTN_MODE, 0);
	tapped = watch_read();
	CHECK(tapped == 1);
	CHECK(watch_read() == 0);
	watch_close();
}

/* A device that appears after the last scan (the PC's remote pad makes
 * one when it connects, mid-game): the count of event nodes says so with
 * none opened, the next scan finds it (nothing was read before), its FN
 * tap opens the menu, and with the menu up it is grabbed and read */
static void test_device_appears(void)
{
	make(0, 0, 1);			/* no x7-padd: the raw buttons */
	watch_open();
	usleep(1100000);		/* the scan check runs once a second */
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_SOUTH, BTN_MODE, BTN_NORTH },
		.present = 1 };
	CHECK(watch_read() == 0);
	CHECK(dev[NEW].rfd != 0);	/* found on the count's rescan */
	send(NEW, EV_KEY, BTN_MODE, 1);
	ev_usec += 100000;		/* 100 ms: a tap (under 700 ms) */
	send(NEW, EV_KEY, BTN_MODE, 0);
	CHECK(watch_read() == 1);	/* its FN opens the menu */
	watch_menu(1);
	CHECK(dev[RAW].grabbed && dev[NEW].grabbed);
	send(NEW, EV_KEY, BTN_SOUTH, 1);
	watch_read();
	CHECK(watch_key() == K_B);	/* the menu reads it too */
	watch_menu(0);
	CHECK(!dev[RAW].grabbed && !dev[NEW].grabbed);
	watch_close();
}

/* The launcher's side: with nothing open yet, a device that appears is
 * found by the slow branch's count-gated rescan, and its first press is
 * returned (the count check runs at most every 500 ms) */
static void test_launcher_appears(void)
{
	make(0, 0, 0);			/* x7-padd not up, no raw devices */
	input_open_raw();
	CHECK(input_ndev() == 0);
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_SOUTH, BTN_MODE },
		.present = 1 };
	CHECK(input_poll(1000) == -1);	/* still nothing pressed */
	CHECK(input_ndev() == 1);	/* the new device is open now */
	send(NEW, EV_KEY, BTN_SOUTH, 1);
	CHECK(input_poll(300) == K_B);
	input_close();
}

int main(void)
{
	test_pad_free();
	test_pad_held_by_a_port();
	test_no_pad();
	test_held_and_no_raw();
	test_fn_tap();
	test_device_appears();
	test_launcher_appears();
	reset();
	drain();
	puts(failed ? "FAILED" : "all checks passed");
	return failed;
}
