// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * inject - the "X7 Remote Pad" uinput device (REMOTE-PLAN 3); inject.h
 * says what it is for and who calls it.
 *
 * The device carries the forwarded buttons, BTN_MODE (FN) and the hat -
 * nothing else. No sticks: what a stick axis would tell libudev(-zero) and
 * SDL ("another joystick") would give an emulator two pads for one PC, and
 * the sticks are not in the protocol; the hat mirrors the virtual pad's
 * own shape, which x7-padd merges into the pad it already shows.
 *
 * X7R_FAKE_UINPUT (REMOTE-PLAN 7): when set, events are appended to that
 * file instead of /dev/uinput and the UI_* ioctls are skipped - the host
 * tests' stand-in, a plain file the test reads the written events back
 * from. The daemon needs no other hook: it writes only through here.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "inject.h"
#include "x7-remote.h"

/* the forwarded buttons, in the order the protocol names them (b a x y l1
 * l2 r1 r2 start select fn); the four names after them are the hat's
 * directions, not keys */
static const unsigned short buttons[] = {
	BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST,
	BTN_TL, BTN_TL2, BTN_TR, BTN_TR2,
	BTN_START, BTN_SELECT, BTN_MODE,
};

#define NBUTTONS	(sizeof(buttons) / sizeof(buttons[0]))
#define BIT_UP		(1u << NBUTTONS)
#define BIT_DOWN	(1u << (NBUTTONS + 1))
#define BIT_LEFT	(1u << (NBUTTONS + 2))
#define BIT_RIGHT	(1u << (NBUTTONS + 3))

static const char *const names[] = {
	"b", "a", "x", "y", "l1", "l2", "r1", "r2", "start", "select", "fn",
	"up", "down", "left", "right",
};

#define NNAMES	(sizeof(names) / sizeof(names[0]))

static int ufd = -1;
static int fake;		/* X7R_FAKE_UINPUT: a file, not the kernel */
/* what the pad holds: bit n = buttons[n], then the four hat directions
 * (in BIT_ order, which names[] continues) */
static unsigned int held;
static unsigned int sent;	/* what the last report showed */

static void emit(unsigned short type, unsigned short code, int value)
{
	struct input_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	ev.code = code;
	ev.value = value;
	if (write(ufd, &ev, sizeof(ev)) < 0 && errno != EAGAIN)
		perror("x7-remote: inject write");
}

/* one report of what is held now: only what changed, then one SYN - the
 * same shape x7-padd's virtual pad reports, so both ends look alike */
static void sync_pad(void)
{
	unsigned int diff = held ^ sent;
	unsigned int i;

	if (!diff)
		return;
	for (i = 0; i < NBUTTONS; i++)
		if (diff & (1u << i))
			emit(EV_KEY, buttons[i], !!(held & (1u << i)));
	if (diff & (BIT_UP | BIT_DOWN | BIT_LEFT | BIT_RIGHT)) {
		emit(EV_ABS, ABS_HAT0X, !!(held & BIT_RIGHT) - !!(held & BIT_LEFT));
		emit(EV_ABS, ABS_HAT0Y, !!(held & BIT_DOWN) - !!(held & BIT_UP));
	}
	emit(EV_SYN, SYN_REPORT, 0);
	sent = held;
}

int inject_open(void)
{
	const char *fakepath = getenv("X7R_FAKE_UINPUT");
	struct uinput_abs_setup a;
	struct uinput_setup s;
	unsigned int i;

	if (ufd >= 0)
		return 0;	/* already up (the gate cycling must not stack) */
	if (fakepath && *fakepath) {
		ufd = open(fakepath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC,
			   0644);
		if (ufd < 0) {
			perror("x7-remote: X7R_FAKE_UINPUT");
			return -1;
		}
		fake = 1;
		held = 0;
		sent = 0;
		return 0;
	}
	fake = 0;
	ufd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (ufd < 0) {
		perror("x7-remote: /dev/uinput");
		return -1;
	}
	ioctl(ufd, UI_SET_EVBIT, EV_KEY);
	ioctl(ufd, UI_SET_EVBIT, EV_ABS);
	ioctl(ufd, UI_SET_EVBIT, EV_SYN);
	for (i = 0; i < NBUTTONS; i++)
		ioctl(ufd, UI_SET_KEYBIT, buttons[i]);
	ioctl(ufd, UI_SET_ABSBIT, ABS_HAT0X);
	ioctl(ufd, UI_SET_ABSBIT, ABS_HAT0Y);
	memset(&a, 0, sizeof(a));
	a.code = ABS_HAT0X;
	a.absinfo.minimum = -1;
	a.absinfo.maximum = 1;
	if (ioctl(ufd, UI_ABS_SETUP, &a))
		goto fail;
	a.code = ABS_HAT0Y;
	if (ioctl(ufd, UI_ABS_SETUP, &a))
		goto fail;
	memset(&s, 0, sizeof(s));
	s.id.bustype = BUS_VIRTUAL;
	s.id.vendor = 0x7767;		/* "wg", x7-padd's vendor */
	s.id.product = 0x0002;		/* x7-padd's pad is 0x0001 */
	s.id.version = 1;
	snprintf(s.name, sizeof(s.name), X7R_REMOTE_NAME);
	if (ioctl(ufd, UI_DEV_SETUP, &s) || ioctl(ufd, UI_DEV_CREATE)) {
		perror("x7-remote: UI_DEV_CREATE");
		goto fail;
	}
	held = 0;
	sent = 0;
	fprintf(stderr, "x7-remote: \"%s\" ready\n", X7R_REMOTE_NAME);
	return 0;
fail:
	close(ufd);
	ufd = -1;
	return -1;
}

int inject_btn(const char *name, int down)
{
	unsigned int i;

	if (!name || ufd < 0)
		return -1;
	for (i = 0; i < NNAMES; i++)
		if (!strcmp(name, names[i]))
			break;
	if (i == NNAMES)
		return -1;
	/* the name table's order is the bit order: buttons first, then the
	 * four directions at exactly BIT_UP..BIT_RIGHT */
	if (down)
		held |= 1u << i;
	else
		held &= ~(1u << i);
	sync_pad();
	return 0;
}

/* the fail-closed path (a lost connection): every held button up, the hat
 * centred, one report - the device is destroyed right after */
void inject_release_all(void)
{
	unsigned int i;

	if (ufd < 0)
		return;
	if (!held)
		return;		/* nothing held, nothing to say (a second
				 * release_all after the first is quiet) */
	for (i = 0; i < NBUTTONS; i++)
		if (held & (1u << i))
			emit(EV_KEY, buttons[i], 0);
	if (held & (BIT_UP | BIT_DOWN | BIT_LEFT | BIT_RIGHT)) {
		emit(EV_ABS, ABS_HAT0X, 0);
		emit(EV_ABS, ABS_HAT0Y, 0);
	}
	emit(EV_SYN, SYN_REPORT, 0);
	held = 0;
	sent = 0;
}

void inject_close(void)
{
	if (ufd < 0)
		return;
	if (!fake && ioctl(ufd, UI_DEV_DESTROY))
		perror("x7-remote: UI_DEV_DESTROY");
	close(ufd);
	ufd = -1;
	held = 0;
	sent = 0;
}
