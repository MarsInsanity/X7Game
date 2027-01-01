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
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "hooktab.h"
#include "input.h"

static int failed;

/* input.c calls security.c's sec_press() through the table of hooks (the
 * play count's last press); this build has no security.c, so main() puts
 * the test's own there, which counts them */
static int presses;

static void sec_press(long long mono_ms)
{
	(void)mono_ms;
	presses++;
}

#define CHECK(c) do { if (!(c)) { \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
	failed = 1; } } while (0)

/* ------------------------------------------------------ the fake devices */

#define NDEV 4

struct fake {
	const char *name;
	int keys[8];		/* the KEY codes it has, 0 ended */
	int abs[6];		/* the ABS codes it has, 0 ended */
	int amin[6], amax[6], rest[6];	/* their range and where they rest */
	int present;		/* /dev/input/event<i> is there */
	int busy;		/* another process holds the grab */
	int grabbed;		/* we hold it */
	int eio;		/* the kernel answers its reads with EIO */
	int clock_id;		/* the event clock EVIOCSCLOCKID selected */
	int clock_fail;		/* EVIOCSCLOCKID answers EINVAL */
	int rfd, wfd;		/* the pipe: the frontend reads rfd */
} dev[NDEV];

static int next_entry;
static struct dirent ent[NDEV];
static char marker;
/* which fake a pipe fd belongs to: a rescan closes one device's fd and
 * opens another's, and the number is reused (by_fd must not hand the new
 * device the closed one's name and keys) */
static int owner[64];
/* how many of the fakes' fds were closed (the EIO test: a node the kernel
 * has given up on is closed, not polled again) */
static int closes;
static int realloc_fail_after = -1;

DIR *__real_opendir(const char *);
struct dirent *__real_readdir(DIR *);
int __real_closedir(DIR *);
int __real_open(const char *, int, ...);
ssize_t __real_read(int, void *, size_t);
int __real_close(int);
void *__real_realloc(void *, size_t);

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

/* a node the kernel has given up on (EIO) or that pushed an error: what a
 * dead evdev does, the data still in the pipe (poll() keeps saying POLLIN) */
static ssize_t fake_read(int fd, void *buf, size_t n)
{
	struct fake *d = by_fd(fd);

	if (d && d->eio) {
		errno = EIO;
		return -1;
	}
	return __real_read(fd, buf, n);
}

ssize_t __wrap_read(int fd, void *buf, size_t n)
{
	return fake_read(fd, buf, n);
}

/* a fortified gcc rewrites read() of a known buffer into __read_chk()
 * (Ubuntu's does), which --wrap=read does not see */
ssize_t __wrap___read_chk(int fd, void *buf, size_t n, size_t buflen)
{
	(void)buflen;
	return fake_read(fd, buf, n);
}

int __wrap_close(int fd)
{
	if (by_fd(fd))
		closes++;
	return __real_close(fd);
}

/* Fail a chosen backlog growth, leaving earlier allocations untouched. */
void *__wrap_realloc(void *p, size_t n)
{
	if (realloc_fail_after == 0) {
		errno = ENOMEM;
		return NULL;
	}
	if (realloc_fail_after > 0)
		realloc_fail_after--;
	return __real_realloc(p, n);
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
	case 0x20 + EV_ABS: {		/* EVIOCGBIT(EV_ABS) */
		unsigned long *bits = arg;
		int k;

		for (k = 0; d->abs[k]; k++)
			bits[d->abs[k] / (8 * sizeof(long))] |=
				1UL << (d->abs[k] % (8 * sizeof(long)));
		return 0;
	}
	case 0xa0:			/* EVIOCSCLOCKID */
		d->clock_id = *(int *)arg;
		if (d->clock_fail) {
			errno = EINVAL;
			return -1;
		}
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
	if (_IOC_NR(req) >= 0x40 && _IOC_NR(req) < 0x40 + ABS_CNT) {
		/* EVIOCGABS(code): the range and where it rests */
		struct input_absinfo *in = arg;
		int code = (int)_IOC_NR(req) - 0x40, k;

		for (k = 0; d->abs[k]; k++)
			if (d->abs[k] == code) {
				memset(in, 0, sizeof(*in));
				in->minimum = d->amin[k];
				in->maximum = d->amax[k];
				in->value = d->rest[k];
				return 0;
			}
		errno = EINVAL;
		return -1;
	}
	errno = ENOTTY;
	return -1;
}

/* ------------------------------------------------------------- the tests */

/* Zero is CLOCK_MONOTONIC's epoch: always past, whatever the host uptime. */
static long ev_sec, ev_usec;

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

/* One press of FN of this many ms: was it a tap? */
static int fn_press(int ms)
{
	int tapped;

	send(FN, EV_KEY, BTN_MODE, 1);
	ev_usec += (long long)ms * 1000;
	send(FN, EV_KEY, BTN_MODE, 0);
	tapped = watch_read();
	ev_usec += 50000;
	return tapped;
}

/* The Game Switcher's hold time (a setting, 0.5..5 s) and the tap that
 * opens the FN menu live side by side: a tap ends before the hold begins,
 * so a press is never both. The window is 700 ms, shortened to just under
 * the hold when that is shorter. */
static void test_tap_vs_hold(void)
{
	int down, other, code;
	long long since;
	const char *devname;

	make(1, 1, 1);
	watch_open();
	CHECK(fn_press(300) == 1);
	CHECK(fn_press(650) == 1);	/* the default window: 700 ms */
	CHECK(fn_press(800) == 0);
	watch_set_tap_ms(3000);		/* the default hold: the same */
	CHECK(fn_press(650) == 1);
	CHECK(fn_press(800) == 0);
	watch_set_tap_ms(500);		/* the shortest hold: 450 ms */
	CHECK(fn_press(300) == 1);	/* a quick tap still opens the menu */
	CHECK(fn_press(440) == 1);
	CHECK(fn_press(520) == 0);	/* the hold had begun: no menu */
	watch_set_tap_ms(1000);		/* 1 s: the full 700 ms again */
	CHECK(fn_press(650) == 1);
	CHECK(fn_press(750) == 0);

	/* what the events say about FN, for the hold: down, alone, then with
	 * another key (and which one, on which device) */
	watch_set_tap_ms(3000);
	send(FN, EV_KEY, BTN_MODE, 1);
	watch_read();
	watch_fn_info(&down, &other, &since, &code, &devname);
	CHECK(down == 1 && other == 0);
	send(RAW, EV_KEY, BTN_SOUTH, 1);
	watch_read();
	watch_fn_info(&down, &other, &since, &code, &devname);
	CHECK(down == 1 && other == 1 && code == BTN_SOUTH);
	send(RAW, EV_KEY, BTN_SOUTH, 0);
	send(FN, EV_KEY, BTN_MODE, 0);
	watch_read();
	watch_fn_info(&down, &other, &since, &code, &devname);
	CHECK(down == 0 && other == 0);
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

/* The diagnostic tester samples held state once per frame. Releases and FN
 * transitions must survive several events read in one poll, while duplicate
 * events and autorepeat add nothing. input_release_all() forgets them;
 * closing the devices records the releases of buttons still held. */
static void test_launcher_edges(void)
{
	make(0, 0, 0);
	input_open_raw();
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_SOUTH, BTN_MODE }, .present = 1 };
	CHECK(input_poll(1000) == -1);
	CHECK(input_ndev() == 1);
	input_edges_clear();

	send(NEW, EV_KEY, BTN_SOUTH, 1);
	CHECK(input_poll(0) == K_B);
	send(NEW, EV_KEY, BTN_SOUTH, 0);
	send(NEW, EV_KEY, BTN_SOUTH, 1);
	CHECK(input_poll(0) == K_B);
	CHECK(input_take_release(K_B) == 1);
	CHECK(input_take_release(K_B) == 0);

	send(NEW, EV_KEY, BTN_SOUTH, 0);
	send(NEW, EV_KEY, BTN_SOUTH, 0);	/* a duplicate release */
	CHECK(input_poll(0) == -1);
	CHECK(input_take_release(K_B) == 1);
	CHECK(input_take_release(K_B) == 0);

	send(NEW, EV_KEY, BTN_MODE, 1);
	send(NEW, EV_KEY, BTN_MODE, 0);
	CHECK(input_poll(0) == -1);
	CHECK(input_fn_held() == 0);
	CHECK(input_take_fn_press() == 1);
	CHECK(input_take_fn_release() == 1);
	CHECK(input_take_fn_press() == 0);
	CHECK(input_take_fn_release() == 0);

	send(NEW, EV_KEY, BTN_MODE, 1);
	send(NEW, EV_KEY, BTN_MODE, 1);	/* a duplicate press */
	send(NEW, EV_KEY, BTN_MODE, 2);	/* autorepeat */
	CHECK(input_poll(0) == -1);
	CHECK(input_fn_held() == 1);
	CHECK(input_take_fn_press() == 1);
	CHECK(input_take_fn_release() == 0);
	send(NEW, EV_KEY, BTN_MODE, 0);
	CHECK(input_poll(0) == -1);
	CHECK(input_take_fn_release() == 1);

	send(NEW, EV_KEY, BTN_SOUTH, 1);
	CHECK(input_poll(0) == K_B);
	send(NEW, EV_KEY, BTN_SOUTH, 0);
	CHECK(input_poll(0) == -1);
	send(NEW, EV_KEY, BTN_MODE, 1);
	CHECK(input_poll(0) == -1);
	input_release_all();
	CHECK(input_take_release(K_B) == 0);
	CHECK(input_take_fn_press() == 0);
	CHECK(input_held(K_B) == 0);
	CHECK(input_fn_held() == 0);
	send(NEW, EV_KEY, BTN_SOUTH, 1);
	CHECK(input_poll(0) == K_B);
	send(NEW, EV_KEY, BTN_MODE, 1);
	CHECK(input_poll(0) == -1);
	input_close();
	CHECK(input_take_release(K_B) == 1);
	CHECK(input_take_fn_press() == 1);
	CHECK(input_take_fn_release() == 1);
}

/* Press serials retain the order of FN and ordinary keys read together;
 * the release peek used before pad_key() must not consume the edge. */
static void test_press_order(void)
{
	unsigned long long fn_seq, x_seq;

	make(0, 0, 0);
	input_open_raw();
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_NORTH, BTN_SOUTH, BTN_MODE }, .present = 1 };
	CHECK(input_poll(1000) == -1);
	CHECK(input_ndev() == 1);
	input_edges_clear();

	send(NEW, EV_KEY, BTN_MODE, 1);
	send(NEW, EV_KEY, BTN_MODE, 0);
	send(NEW, EV_KEY, BTN_NORTH, 1);
	send(NEW, EV_KEY, BTN_NORTH, 0);
	CHECK(input_poll(0) == K_X);
	fn_seq = input_press_seq(-1);
	x_seq = input_press_seq(K_X);
	CHECK(fn_seq != 0 && x_seq > fn_seq);
	CHECK(input_peek_release(K_X) == 1);
	CHECK(input_peek_release(K_X) == 1);
	CHECK(input_take_release(K_X) == 1);
	CHECK(input_peek_release(K_X) == 0);

	send(NEW, EV_KEY, BTN_NORTH, 1);
	CHECK(input_poll(0) == K_X);
	x_seq = input_press_seq(K_X);
	CHECK(x_seq > fn_seq);
	send(NEW, EV_KEY, BTN_MODE, 1);
	CHECK(input_poll(0) == -1);
	CHECK(input_press_seq(-1) > x_seq);
	send(NEW, EV_KEY, BTN_MODE, 0);
	send(NEW, EV_KEY, BTN_NORTH, 0);
	CHECK(input_poll(0) == -1);
	input_close();
	input_edges_clear();
}

/* Entry clears queued ordinary presses, not held state or press serials. */
static void test_entry_queue_clear(void)
{
	unsigned long long x_seq, y_seq;

	make(0, 0, 0);
	input_open_raw();
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_EAST, BTN_NORTH, BTN_WEST, BTN_SOUTH, BTN_MODE },
		.present = 1 };
	CHECK(input_poll(1000) == -1);
	CHECK(input_ndev() == 1);
	input_edges_clear();

	send(NEW, EV_KEY, BTN_EAST, 1);
	send(NEW, EV_KEY, BTN_EAST, 0);
	send(NEW, EV_KEY, BTN_NORTH, 1);
	send(NEW, EV_KEY, BTN_NORTH, 0);
	send(NEW, EV_KEY, BTN_WEST, 1);
	CHECK(input_poll(0) == K_A);
	x_seq = input_press_seq(K_X);
	y_seq = input_press_seq(K_Y);
	CHECK(input_held(K_Y) == 1);
	input_edges_clear();
	CHECK(input_held(K_Y) == 1);
	CHECK(input_press_seq(K_X) == x_seq);
	CHECK(input_press_seq(K_Y) == y_seq);
	CHECK(input_peek_release(K_X) == 0);
	CHECK(input_poll(0) == -1);
	send(NEW, EV_KEY, BTN_WEST, 0);
	CHECK(input_poll(0) == -1);
	input_close();
	input_edges_clear();
}

/* Entry applies retained transitions without making fresh press edges. */
static void test_entry_backlog_clear(void)
{
	struct timespec ts;
	unsigned long long x_seq, fn_seq;

	make(0, 0, 0);
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_NORTH, BTN_SOUTH, BTN_MODE }, .present = 1 };
	input_open_raw();
	CHECK(input_ndev() == 1);
	clock_gettime(CLOCK_MONOTONIC, &ts);
	ev_sec = ts.tv_sec - 1;
	ev_usec = 0;
	send(NEW, EV_KEY, BTN_NORTH, 1);
	CHECK(input_poll(0) == K_X);
	CHECK(input_held(K_X) == 1);
	x_seq = input_press_seq(K_X);

	/* A release read just after the dispatch watermark stays pending. */
	clock_gettime(CLOCK_MONOTONIC, &ts);
	ev_sec = ts.tv_sec + 30;
	send(NEW, EV_KEY, BTN_NORTH, 0);
	CHECK(input_poll(0) == -1);
	CHECK(input_held(K_X) == 1);
	input_edges_clear();
	CHECK(input_held(K_X) == 0);
	CHECK(input_press_seq(K_X) == x_seq);
	CHECK(input_peek_release(K_X) == 0);
	CHECK(input_poll(0) == -1);

	/* A pending press becomes held state, but no key or new serial. */
	send(NEW, EV_KEY, BTN_NORTH, 1);
	CHECK(input_poll(0) == -1);
	CHECK(input_held(K_X) == 0);
	input_edges_clear();
	CHECK(input_held(K_X) == 1);
	CHECK(input_press_seq(K_X) == x_seq);
	CHECK(input_poll(0) == -1);

	/* release_all drops pending events instead of applying their state. */
	input_release_all();
	CHECK(input_held(K_X) == 0);
	send(NEW, EV_KEY, BTN_NORTH, 1);
	CHECK(input_poll(0) == -1);
	input_release_all();
	CHECK(input_held(K_X) == 0);
	CHECK(input_press_seq(K_X) == x_seq);
	CHECK(input_poll(0) == -1);

	clock_gettime(CLOCK_MONOTONIC, &ts);
	ev_sec = ts.tv_sec - 1;
	send(NEW, EV_KEY, BTN_MODE, 1);
	CHECK(input_poll(0) == -1);
	CHECK(input_fn_held() == 1);
	fn_seq = input_press_seq(-1);
	CHECK(input_take_fn_press() == 1);
	clock_gettime(CLOCK_MONOTONIC, &ts);
	ev_sec = ts.tv_sec + 30;
	send(NEW, EV_KEY, BTN_MODE, 0);
	CHECK(input_poll(0) == -1);
	CHECK(input_fn_held() == 1);
	input_edges_clear();
	CHECK(input_fn_held() == 0);
	CHECK(input_press_seq(-1) == fn_seq);
	CHECK(input_take_fn_press() == 0);
	CHECK(input_take_fn_release() == 0);

	send(NEW, EV_KEY, BTN_MODE, 1);
	CHECK(input_poll(0) == -1);
	CHECK(input_fn_held() == 0);
	input_edges_clear();
	CHECK(input_fn_held() == 1);
	CHECK(input_press_seq(-1) == fn_seq);
	CHECK(input_take_fn_press() == 0);
	CHECK(input_poll(0) == -1);
	input_release_all();
	CHECK(input_fn_held() == 0);
	input_close();
	input_edges_clear();
	ev_sec = 0;
	ev_usec = 0;
}

/* Devices are read in descriptor order, but their events are dispatched in
 * timestamp order on one clock, even within the same millisecond. */
static void test_cross_device_order(void)
{
	unsigned long long fn_seq, x_seq;

	make(0, 0, 0);
	dev[RAW] = (struct fake){ .name = "gpio-keys",
		.keys = { BTN_NORTH, BTN_SOUTH, BTN_MODE }, .present = 1 };
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_NORTH, BTN_SOUTH, BTN_MODE }, .present = 1 };
	input_open_raw();
	CHECK(input_ndev() == 2);
	CHECK(dev[RAW].clock_id == CLOCK_MONOTONIC);
	CHECK(dev[NEW].clock_id == CLOCK_MONOTONIC);

	ev_sec = 0;
	ev_usec = 100;
	send(NEW, EV_KEY, BTN_MODE, 1);
	send(NEW, EV_KEY, BTN_MODE, 0);
	ev_usec = 200;
	send(RAW, EV_KEY, BTN_NORTH, 1);
	send(RAW, EV_KEY, BTN_NORTH, 0);
	CHECK(input_poll(0) == K_X);
	fn_seq = input_press_seq(-1);
	x_seq = input_press_seq(K_X);
	CHECK(fn_seq != 0 && x_seq > fn_seq);

	/* Equal timestamps keep descriptor order, not write order. */
	ev_usec = 300;
	send(NEW, EV_KEY, BTN_MODE, 1);
	send(NEW, EV_KEY, BTN_MODE, 0);
	send(RAW, EV_KEY, BTN_NORTH, 1);
	send(RAW, EV_KEY, BTN_NORTH, 0);
	CHECK(input_poll(0) == K_X);
	CHECK(input_press_seq(K_X) > x_seq);
	CHECK(input_press_seq(-1) > fn_seq);
	CHECK(input_press_seq(-1) > input_press_seq(K_X));
	input_close();
	input_edges_clear();
	ev_sec = 0;
	ev_usec = 0;
}

/* A capped read must not leave an older event to be dispatched after a
 * newer event from another device. */
static void test_capped_batch_order(void)
{
	struct timespec ts;
	unsigned long long fn1, x1, fn2, x2;
	int i, k1, k2;

	make(0, 0, 0);
	dev[RAW] = (struct fake){ .name = "gpio-keys",
		.keys = { BTN_MODE, BTN_SOUTH }, .present = 1 };
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_NORTH, BTN_SOUTH }, .present = 1 };
	input_open_raw();
	CHECK(input_ndev() == 2);
	clock_gettime(CLOCK_MONOTONIC, &ts);
	ev_sec = ts.tv_sec - 1;
	for (i = 1; i <= 33; i++) {
		ev_usec = i;
		send(RAW, EV_KEY, BTN_MODE, (i & 1) ? 1 : 0);
	}
	ev_usec = 100;
	send(NEW, EV_KEY, BTN_NORTH, 1);
	ev_usec = 101;
	send(NEW, EV_KEY, BTN_NORTH, 0);

	k1 = input_poll(0);
	fn1 = input_press_seq(-1);
	x1 = input_press_seq(K_X);
	k2 = input_poll(0);
	fn2 = input_press_seq(-1);
	x2 = input_press_seq(K_X);
	CHECK(k1 == K_X);
	CHECK(k2 == -1);
	CHECK(fn1 != 0 && x1 > fn1);
	CHECK(fn2 != 0 && x2 > fn2);
	input_close();
	input_edges_clear();
	ev_sec = 0;
	ev_usec = 0;
}

/* A failed growth consumes nothing; the next poll drains every event. */
static void test_backlog_allocation_failure(void)
{
	struct timespec ts;
	unsigned long long fn_before, x_before, fn_seq, x_seq;
	int i;

	make(0, 0, 0);
	dev[RAW] = (struct fake){ .name = "gpio-keys",
		.keys = { BTN_MODE, BTN_SOUTH }, .present = 1 };
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_NORTH, BTN_SOUTH }, .present = 1 };
	input_open_raw();
	CHECK(input_ndev() == 2);
	input_edges_clear();
	fn_before = input_press_seq(-1);
	x_before = input_press_seq(K_X);
	clock_gettime(CLOCK_MONOTONIC, &ts);
	ev_sec = ts.tv_sec - 1;
	for (i = 1; i <= 33; i++) {
		ev_usec = i;
		send(RAW, EV_KEY, BTN_MODE, (i & 1) ? 1 : 0);
	}
	ev_usec = 100;
	send(NEW, EV_KEY, BTN_NORTH, 1);
	ev_usec = 101;
	send(NEW, EV_KEY, BTN_NORTH, 0);

	/* The first growth allocates 32 records; the second one fails. */
	realloc_fail_after = 1;
	CHECK(input_poll(0) == -1);
	realloc_fail_after = -1;
	CHECK(input_press_seq(-1) == fn_before);
	CHECK(input_press_seq(K_X) == x_before);
	CHECK(input_take_fn_press() == 0);
	CHECK(input_poll(0) == K_X);
	fn_seq = input_press_seq(-1);
	x_seq = input_press_seq(K_X);
	CHECK(fn_seq != fn_before);
	CHECK(x_seq > fn_seq);
	CHECK(input_fn_held() == 1);
	CHECK(input_take_fn_press() == 17);
	CHECK(input_take_fn_release() == 16);
	CHECK(input_poll(0) == -1);
	input_close();
	input_edges_clear();
	ev_sec = 0;
	ev_usec = 0;
}

/* Close drops a retained backlog instead of delivering it after reopen. */
static void test_close_backlog_clear(void)
{
	struct timespec ts;
	unsigned long long fn_seq;
	int i;

	make(0, 0, 0);
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_NORTH, BTN_SOUTH, BTN_MODE }, .present = 1 };
	input_open_raw();
	CHECK(input_ndev() == 1);
	input_edges_clear();
	fn_seq = input_press_seq(-1);
	clock_gettime(CLOCK_MONOTONIC, &ts);
	ev_sec = ts.tv_sec - 1;
	for (i = 1; i <= 33; i++) {
		ev_usec = i;
		send(NEW, EV_KEY, BTN_MODE, (i & 1) ? 1 : 0);
	}
	realloc_fail_after = 1;
	CHECK(input_poll(0) == -1);
	realloc_fail_after = -1;
	CHECK(input_press_seq(-1) == fn_seq);
	input_close();
	input_edges_clear();

	make(0, 0, 0);
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_NORTH, BTN_SOUTH, BTN_MODE }, .present = 1 };
	input_open_raw();
	CHECK(input_ndev() == 1);
	CHECK(input_poll(0) == -1);
	CHECK(input_press_seq(-1) == fn_seq);
	CHECK(input_take_fn_press() == 0);
	CHECK(input_fn_held() == 0);
	input_close();
	input_edges_clear();
	ev_sec = 0;
	ev_usec = 0;
}

/* Without a common event clock, arrival order is the only safe fallback. */
static void test_clock_fallback(void)
{
	unsigned long long fn_seq, x_seq;

	make(0, 0, 0);
	dev[RAW] = (struct fake){ .name = "gpio-keys",
		.keys = { BTN_NORTH, BTN_SOUTH }, .present = 1, .clock_fail = 1 };
	dev[NEW] = (struct fake){ .name = "X7 Remote Pad",
		.keys = { BTN_MODE, BTN_SOUTH }, .present = 1 };
	input_open_raw();
	CHECK(input_ndev() == 2);
	ev_sec = 0;
	ev_usec = 200;
	send(RAW, EV_KEY, BTN_NORTH, 1);
	send(RAW, EV_KEY, BTN_NORTH, 0);
	ev_usec = 100;
	send(NEW, EV_KEY, BTN_MODE, 1);
	send(NEW, EV_KEY, BTN_MODE, 0);
	CHECK(input_poll(0) == K_X);
	x_seq = input_press_seq(K_X);
	fn_seq = input_press_seq(-1);
	CHECK(x_seq != 0 && x_seq < fn_seq);
	CHECK(input_poll(0) == -1);
	input_close();
	input_edges_clear();
	ev_sec = 0;
	ev_usec = 0;
}

/* A node whose reads the kernel answers with EIO (a pad that died under a
 * read): closed like one that was unplugged, and out of the poll set at
 * once - poll() would else say POLLIN for ever (the data is still in the
 * pipe) and the in-game loop would spin at 100 % for the whole game. It is
 * not reopened by the next scan either: only a change in the node count
 * looks at the devices again (a dead node that stays is not a new one).
 * The other device keeps working */
static void test_read_eio(void)
{
	struct pollfd fds[WATCH_MAX];
	int n, c0;

	menu_up(0, 0, 1);		/* no x7-padd: the raw buttons */
	dev[RAW].eio = 1;
	send(RAW, EV_KEY, BTN_EAST, 1);	/* data it will never read: POLLIN */
	c0 = closes;
	CHECK(watch_read() == 0);
	CHECK(closes > c0);		/* closed, not left to fail */
	n = watch_fds(fds, WATCH_MAX);
	CHECK(n == 2);			/* the entry is there, without an fd */
	CHECK((fds[0].fd == -1) != (fds[1].fd == -1));
	CHECK(poll(fds, n, 0) == 0);	/* no fd left to report it */
	/* the FN key is still read: the dead node took nothing else */
	send(FN, EV_KEY, BTN_MODE, 1);
	ev_usec += 100000;
	send(FN, EV_KEY, BTN_MODE, 0);
	CHECK(watch_read() == 1);
	/* and the much later rescan finds no change to act on */
	usleep(1100000);
	watch_read();
	CHECK(dev[RAW].eio == 1 && watch_fds(fds, WATCH_MAX) == 2);
	CHECK((fds[0].fd == -1) != (fds[1].fd == -1));
	watch_close();
}

/* An axis pressed to the far end before its first event is read: the last
 * value seen starts at where the axis rests (the range and the rest value
 * were read when the device was watched), not at 0 - an inverted axis
 * resting at its maximum, pressed to 0, is a press */
static void test_axis_first_press(void)
{
	make(0, 0, 0);			/* no keys: the axes are what it has */
	dev[RAW] = (struct fake){ .name = "X7 Game Gamepad",
		.abs = { ABS_Y }, .amin = { 0 }, .amax = { 32767 },
		.rest = { 32767 }, .present = 1 };
	watch_open();
	presses = 0;
	send(RAW, EV_ABS, ABS_Y, 0);	/* pressed: the axis' other end */
	watch_read();
	CHECK(presses == 1);
	send(RAW, EV_ABS, ABS_Y, 0);	/* a repeat is no new press */
	watch_read();
	CHECK(presses == 1);
	send(RAW, EV_ABS, ABS_Y, 26000);	/* inside the dead zone */
	watch_read();
	CHECK(presses == 1);
	watch_close();
}

int main(void)
{
	x7ui__hooks.sec_press = sec_press;
	test_pad_free();
	test_pad_held_by_a_port();
	test_no_pad();
	test_held_and_no_raw();
	test_fn_tap();
	test_tap_vs_hold();
	test_device_appears();
	test_launcher_appears();
	test_launcher_edges();
	test_press_order();
	test_entry_queue_clear();
	test_entry_backlog_clear();
	test_cross_device_order();
	test_capped_batch_order();
	test_backlog_allocation_failure();
	test_close_backlog_clear();
	test_clock_fallback();
	test_read_eio();
	test_axis_first_press();
	reset();
	drain();
	puts(failed ? "FAILED" : "all checks passed");
	return failed;
}
