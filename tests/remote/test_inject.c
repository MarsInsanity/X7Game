// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * test_inject - inject.c, the "X7 Remote Pad" (REMOTE-PLAN 3), over the
 * X7R_FAKE_UINPUT stand-in (REMOTE-PLAN 7): the events x7-remoted would
 * write to /dev/uinput are read back from a plain file. What is checked is
 * what the consumers read: one report per press (EV_KEY/EV_ABS then
 * EV_SYN), the FN key as BTN_MODE, the D-pad as the hat and never as
 * BTN_DPAD_* keys, release_all leaving nothing held, and unknown names
 * refused.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "inject.h"

static int failed;

#define CHECK(c) do { if (!(c)) { \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
	failed = 1; } } while (0)

static const char *dir;
static const char *path;		/* the stand-in of the current case */

/* the events written since the case began, read back from the file */
static struct { int type, code, value; } evs[512];
static int nev;

static void load(void)
{
	struct input_event in[64];
	int fd = open(path, O_RDONLY), r, k;

	CHECK(fd >= 0);
	nev = 0;
	while ((r = read(fd, in, sizeof(in))) > 0)
		for (k = 0; k < r / (ssize_t)sizeof(in[0]) && nev < 512; k++) {
			evs[nev].type = in[k].type;
			evs[nev].code = in[k].code;
			evs[nev].value = in[k].value;
			nev++;
		}
	CHECK(r == 0);			/* the file was read to the end */
	close(fd);
}

static int count(int type, int code, int value)
{
	int i, n = 0;

	for (i = 0; i < nev; i++)
		n += evs[i].type == type && evs[i].code == code &&
		     evs[i].value == value;
	return n;
}

static int first(int type, int code, int value)
{
	int i;

	for (i = 0; i < nev; i++)
		if (evs[i].type == type && evs[i].code == code &&
		    evs[i].value == value)
			return i;
	return -1;
}

/* a fresh stand-in per case: the daemon's open must truncate nothing, so
 * the file name is what separates one case's stream from the next */
static void start(const char *name)
{
	static char buf[512];

	inject_close();
	snprintf(buf, sizeof(buf), "%s/%s.uinput", dir, name);
	unlink(buf);
	path = buf;
	setenv("X7R_FAKE_UINPUT", buf, 1);
	CHECK(inject_open() == 0);
	load();
	CHECK(nev == 0);		/* a new device starts silent */
}

int main(void)
{
	static const struct { const char *name; int code; } faces[] = {
		{ "b", BTN_SOUTH }, { "a", BTN_EAST }, { "x", BTN_NORTH },
		{ "y", BTN_WEST }, { "l1", BTN_TL }, { "l2", BTN_TL2 },
		{ "r1", BTN_TR }, { "r2", BTN_TR2 }, { "start", BTN_START },
		{ "select", BTN_SELECT }, { "fn", BTN_MODE },
	};
	unsigned int i;
	char tmp[256];

	dir = getenv("X7R_TEST_DIR");
	if (!dir || !*dir)
		dir = getenv("TMPDIR");
	if (!dir || !*dir)
		dir = ".";
	snprintf(tmp, sizeof(tmp), "%s/nosuchdir/inject-fail", dir);

	/* an unwritable stand-in (the directory is not there): open fails,
	 * and nothing can be injected through a device that never came up */
	inject_close();
	setenv("X7R_FAKE_UINPUT", tmp, 1);
	errno = 0;
	CHECK(inject_open() == -1);
	CHECK(inject_btn("b", 1) == -1);
	inject_release_all();		/* and release_all stays quiet */
	inject_close();

	/* every button of the protocol, one report each: the key, then SYN */
	for (i = 0; i < sizeof(faces) / sizeof(faces[0]); i++) {
		char name[32];

		snprintf(name, sizeof(name), "face%u", i);
		start(name);
		CHECK(inject_btn(faces[i].name, 1) == 0);
		load();
		CHECK(nev == 2);
		CHECK(evs[0].type == EV_KEY && evs[0].code == faces[i].code &&
		      evs[0].value == 1);
		CHECK(evs[1].type == EV_SYN);
		CHECK(inject_btn(faces[i].name, 0) == 0);
		load();
		CHECK(count(EV_KEY, faces[i].code, 0) == 1);
		CHECK(count(EV_SYN, SYN_REPORT, 0) == 2);
	}

	/* the D-pad is the hat, and never BTN_DPAD_* keys (the plan's
	 * device has the hat only; the frontend and x7-padd take both
	 * shapes, so the consumers must not see a key that is not there) */
	start("hat");
	CHECK(inject_btn("up", 1) == 0);
	load();
	CHECK(first(EV_ABS, ABS_HAT0Y, -1) >= 0);
	CHECK(first(EV_KEY, BTN_DPAD_UP, 1) < 0);
	CHECK(inject_btn("left", 1) == 0);	/* up still held */
	load();
	CHECK(first(EV_ABS, ABS_HAT0X, -1) >= 0);
	CHECK(count(EV_ABS, ABS_HAT0Y, -1) == 2);	/* re-reported once */
	CHECK(first(EV_KEY, BTN_DPAD_LEFT, 1) < 0);
	CHECK(inject_btn("up", 0) == 0);
	CHECK(inject_btn("left", 0) == 0);
	load();
	CHECK(first(EV_ABS, ABS_HAT0X, 0) >= 0);
	CHECK(first(EV_ABS, ABS_HAT0Y, 0) >= 0);

	/* FN + X, the in-game menu's combo: each step its own report, FN as
	 * BTN_MODE first, the button between, FN up last */
	start("fncombo");
	CHECK(inject_btn("fn", 1) == 0);
	CHECK(inject_btn("x", 1) == 0);
	CHECK(inject_btn("x", 0) == 0);
	CHECK(inject_btn("fn", 0) == 0);
	load();
	CHECK(first(EV_KEY, BTN_MODE, 1) < first(EV_KEY, BTN_NORTH, 1));
	CHECK(first(EV_KEY, BTN_NORTH, 1) < first(EV_KEY, BTN_NORTH, 0));
	CHECK(first(EV_KEY, BTN_NORTH, 0) < first(EV_KEY, BTN_MODE, 0));

	/* release_all on disconnect: three held at once, one report, and
	 * nothing left to release */
	start("releaseall");
	CHECK(inject_btn("b", 1) == 0);
	CHECK(inject_btn("fn", 1) == 0);
	CHECK(inject_btn("right", 1) == 0);
	CHECK(inject_btn("up", 1) == 0);
	load();
	CHECK(count(EV_SYN, SYN_REPORT, 0) == 4);
	inject_release_all();
	load();
	CHECK(count(EV_KEY, BTN_SOUTH, 0) == 1);
	CHECK(count(EV_KEY, BTN_MODE, 0) == 1);
	CHECK(count(EV_ABS, ABS_HAT0X, 0) == 1);
	CHECK(count(EV_ABS, ABS_HAT0Y, 0) == 2);	/* the release, and the
							 * shape's own report of
							 * Y when right went
							 * down */
	CHECK(count(EV_SYN, SYN_REPORT, 0) == 5);
	CHECK(nev == 15);	/* the four presses + the release report, and
				 * nothing else (a stray event would show) */
	inject_release_all();			/* nothing held: no report */
	load();
	CHECK(count(EV_SYN, SYN_REPORT, 0) == 5);

	/* unknown names are refused and write nothing */
	start("unknown");
	CHECK(inject_btn("vol+", 1) == -1);
	CHECK(inject_btn("power", 1) == -1);
	CHECK(inject_btn("", 1) == -1);
	CHECK(inject_btn(NULL, 1) == -1);
	load();
	CHECK(nev == 0);

	/* a reopen after close (the gate cycled) works, and close is safe
	 * twice */
	start("reopen");
	inject_close();
	inject_close();
	CHECK(inject_open() == 0);
	CHECK(inject_btn("start", 1) == 0);
	load();
	CHECK(count(EV_KEY, BTN_START, 1) == 1);
	inject_close();
	inject_close();

	inject_close();
	remove(path);
	printf("test_inject: %s\n", failed ? "FAIL" : "ok");
	return failed;
}
