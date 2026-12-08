// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * input - the pad: the "X7 Game Gamepad" virtual pad (x7-padd), falling
 * back to the raw button devices; copied from x7-browser.c, but
 * non-blocking: input_poll() waits at most a timeout.
 *
 * The virtual pad sends the D-pad only as ABS_HAT0X/ABS_HAT0Y, the raw
 * devices send BTN_DPAD_*: handle() takes both. key_of() maps
 * only the main pad's keys, so BTN_MODE (FN) and the volume/power keys
 * are ignored (x7-hwmon handles those).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "input.h"

#define PAD_NAME	"X7 Game Gamepad"
#define MAX_IN		8

#ifndef X7_HEADLESS

static int in_fd[MAX_IN], nin;
static int held[K_COUNT];
static int hat_x, hat_y;
static int queue[16], qhead, qtail;
static int rep_key = -1;
static long long rep_at;
static long long last_scan;	/* when the devices were last looked for */

#define LONG_BITS (8 * sizeof(long))
#define TEST(bits, n) ((bits[(n) / LONG_BITS] >> ((n) % LONG_BITS)) & 1)

static long long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

static void close_inputs(void)
{
	while (nin > 0)
		close(in_fd[--nin]);
	memset(held, 0, sizeof(held));
	hat_x = hat_y = 0;
	qhead = qtail = 0;
	rep_key = -1;
	last_scan = now_ms();	/* open_inputs() scans right after */
}

/* want_pad: open only the virtual pad; else every device with buttons */
static int scan_inputs(int want_pad)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;

	if (!d)
		return 0;
	while ((e = readdir(d)) && nin < MAX_IN) {
		unsigned long keys[(KEY_MAX + LONG_BITS) / LONG_BITS];
		char path[288], name[96] = "";
		int fd, ok;

		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
		fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0)
			continue;
		ioctl(fd, EVIOCGNAME(sizeof(name)), name);
		memset(keys, 0, sizeof(keys));
		ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys);
		if (want_pad)
			ok = !strcmp(name, PAD_NAME);
		else
			ok = strcmp(name, PAD_NAME) &&
			     (TEST(keys, BTN_SOUTH) || TEST(keys, BTN_DPAD_UP));
		if (ok)
			in_fd[nin++] = fd;
		else
			close(fd);
	}
	closedir(d);
	return nin;
}

/* the virtual pad (x7-padd) if it comes up within wait_ms, else the raw
 * button devices */
static void open_inputs(int wait_ms)
{
	long long end = now_ms() + wait_ms;

	close_inputs();
	for (;;) {
		if (scan_inputs(1))
			return;
		if (now_ms() >= end)
			break;
		usleep(100000);
	}
	scan_inputs(0);
}

static void key_change(int k, int down)
{
	if (k < 0 || held[k] == down)
		return;
	held[k] = down;
	if (down) {
		if ((qtail + 1) % 16 != qhead) {
			queue[qtail] = k;
			qtail = (qtail + 1) % 16;
		}
		/* auto-repeat for the movement keys (the D-pad and L2/R2,
		 * which jump by several entries): 300 ms, then every
		 * 90 ms */
		if (k <= K_RIGHT || k == K_L2 || k == K_R2) {
			rep_key = k;
			rep_at = now_ms() + 300;
		}
	} else if (rep_key == k) {
		rep_key = -1;
	}
}

static int key_of(unsigned int code)
{
	switch (code) {
	case BTN_DPAD_UP:	return K_UP;
	case BTN_DPAD_DOWN:	return K_DOWN;
	case BTN_DPAD_LEFT:	return K_LEFT;
	case BTN_DPAD_RIGHT:	return K_RIGHT;
	case BTN_EAST:		return K_A;
	case BTN_SOUTH:		return K_B;
	case BTN_NORTH:		return K_X;
	case BTN_WEST:		return K_Y;
	case BTN_TL:		return K_L1;
	case BTN_TR:		return K_R1;
	case BTN_TL2:		return K_L2;
	case BTN_TR2:		return K_R2;
	case BTN_START:		return K_START;
	case BTN_SELECT:	return K_SELECT;
	}
	return -1;
}

static void handle(const struct input_event *ev)
{
	if (ev->type == EV_KEY && ev->value != 2) {
		key_change(key_of(ev->code), ev->value != 0);
	} else if (ev->type == EV_ABS && ev->code == ABS_HAT0X) {
		hat_x = ev->value;
		key_change(K_LEFT, hat_x < 0);
		key_change(K_RIGHT, hat_x > 0);
	} else if (ev->type == EV_ABS && ev->code == ABS_HAT0Y) {
		hat_y = ev->value;
		key_change(K_UP, hat_y < 0);
		key_change(K_DOWN, hat_y > 0);
	}
}

/* wait up to wait ms (-1: no limit) for button events and take them in */
static void read_events(int wait)
{
	struct pollfd fds[MAX_IN];
	int i;

	for (i = 0; i < nin; i++) {
		fds[i].fd = in_fd[i];
		fds[i].events = POLLIN;
	}
	if (poll(fds, nin, wait) <= 0)
		return;
	for (i = 0; i < nin; i++) {
		struct input_event ev[32];
		ssize_t r;
		int k;

		if (!(fds[i].revents & (POLLIN | POLLERR | POLLHUP)))
			continue;
		r = read(in_fd[i], ev, sizeof(ev));
		if (r < 0 && errno == ENODEV) {
			open_inputs(0);
			break;
		}
		for (k = 0; r > 0 && k < r / (ssize_t)sizeof(ev[0]); k++)
			handle(&ev[k]);
	}
}

/* the next button press (with auto-repeat), or -1 after timeout_ms */
static int get_key(int timeout_ms)
{
	long long end = timeout_ms < 0 ? -1 : now_ms() + timeout_ms;
	int fresh = 0;

	for (;;) {
		long long t = now_ms();
		int wait;

		if (qhead != qtail) {
			int k = queue[qhead];

			qhead = (qhead + 1) % 16;
			return k;
		}
		if (rep_key >= 0 && t >= rep_at) {
			/* a redraw slower than the repeat leaves the button's
			 * release unread: take in what is pending first, or a
			 * released key keeps moving the selection by itself */
			if (!fresh && nin > 0) {
				fresh = 1;
				read_events(0);
				continue;
			}
			rep_at = t + 90;
			return rep_key;
		}
		if (end >= 0 && t >= end) {
			/* out of time (a late frame asks with 0): still take
			 * in what the pad has sent, once, or the buttons are
			 * not read at all while frames run late, and a tap
			 * during a slide only lands after it */
			if (!fresh && nin > 0) {
				fresh = 1;
				read_events(0);
				continue;
			}
			return -1;
		}
		wait = -1;
		if (rep_key >= 0)
			wait = (int)(rep_at - t);
		if (end >= 0 && (wait < 0 || end - t < wait))
			wait = (int)(end - t);
		if (nin == 0) {
			/* no buttons yet: sleep at most the time left (the
			 * frames go on while x7-padd starts), and look for
			 * devices at most every 500 ms */
			long long sl = wait < 0 ? 500 : wait;

			if (sl > 500)
				sl = 500;
			if (end >= 0 && end - t < sl)
				sl = end - t;
			if (sl > 0)
				usleep((useconds_t)(sl * 1000));
			t = now_ms();
			if (t - last_scan >= 500) {
				last_scan = t;
				if (!scan_inputs(1))
					scan_inputs(0);
			}
			if (end >= 0 && t >= end)
				return -1;
			continue;
		}
		read_events(wait);
		fresh = 1;
	}
}

void pad_poll(int ms)
{
	DIR *d = opendir("/sys/class/input");
	struct dirent *e;

	if (!d)
		return;
	while ((e = readdir(d))) {
		char path[300], name[64] = "";
		FILE *f;

		if (strncmp(e->d_name, "input", 5))
			continue;
		snprintf(path, sizeof(path), "/sys/class/input/%s/name", e->d_name);
		f = fopen(path, "re");
		if (!f)
			continue;
		if (!fgets(name, sizeof(name), f))
			name[0] = 0;
		fclose(f);
		name[strcspn(name, "\n")] = 0;
		if (strcmp(name, "serializer-keys"))
			continue;
		snprintf(path, sizeof(path), "/sys/class/input/%s/poll", e->d_name);
		f = fopen(path, "we");
		if (f) {
			fprintf(f, "%d\n", ms);
			fclose(f);
		}
	}
	closedir(d);
}

/*
 * The D-pad and face buttons come from a shift register the kernel samples
 * (16 ms by default): a quick tap can fall between two samples and is never
 * seen. Measured on the R36SX: of about 20 quick taps on Right, 14 were
 * seen at 16 ms and 19 at 4 ms. The frontend redraws 30-60 times a second
 * anyway, so sampling every 4 ms while it is up costs little. It is set here
 * because input_open() runs at the start and again after every game, whose
 * launch sets its own interval.
 */
#define PAD_POLL_MENU	4

void input_open(int wait_ms)
{
	pad_poll(PAD_POLL_MENU);
	open_inputs(wait_ms);
}

void input_close(void)
{
	close_inputs();
}

int input_poll(int timeout_ms)
{
	return get_key(timeout_ms);
}

#else /* X7_HEADLESS */

/*
 * The test script (X7FE_SCRIPT) drives the program instead of the pad:
 * comma-separated tokens run in order, one per loop iteration. w<ms>
 * waits that long in 16 ms steps (the virtual clock of main.c advances
 * 16 ms per iteration too), s<name> snapshots, q quits.
 */
static char *script[64];
static int nscript, sidx;
static int wait_left, done, script_ready;

static void script_init(void)
{
	const char *s = getenv("X7FE_SCRIPT");
	static char buf[1024];
	char *tok, *save;

	/* input_open() runs again after a game or a repair: parse the
	 * script only once, or the tokens would run twice */
	if (script_ready)
		return;
	script_ready = 1;
	if (!s)
		s = "";
	snprintf(buf, sizeof(buf), "%s", s);
	for (tok = strtok_r(buf, ",", &save); tok && nscript < 64;
	     tok = strtok_r(NULL, ",", &save))
		script[nscript++] = strdup(tok);
}

static int script_key(const char *t)
{
	if (!strcmp(t, "L"))
		return K_LEFT;
	if (!strcmp(t, "R"))
		return K_RIGHT;
	if (!strcmp(t, "U"))
		return K_UP;
	if (!strcmp(t, "D"))
		return K_DOWN;
	if (!strcmp(t, "A"))
		return K_A;
	if (!strcmp(t, "B"))
		return K_B;
	if (!strcmp(t, "X"))
		return K_X;
	if (!strcmp(t, "Y"))
		return K_Y;
	if (!strcmp(t, "L1"))
		return K_L1;
	if (!strcmp(t, "R1"))
		return K_R1;
	if (!strcmp(t, "L2"))
		return K_L2;
	if (!strcmp(t, "R2"))
		return K_R2;
	if (!strcmp(t, "ST"))
		return K_START;
	if (!strcmp(t, "SE"))
		return K_SELECT;
	return -1;
}

static int script_poll(void)
{
	if (done)
		return -1;
	if (wait_left > 0) {
		wait_left -= 16;
		if (wait_left < 0)
			wait_left = 0;
		return -1;
	}
	while (sidx < nscript) {
		char *t = script[sidx];

		sidx++;
		if (t[0] == 'w') {
			wait_left = atoi(t + 1);
			if (wait_left > 0)
				return -1;
			continue;
		}
		if (t[0] == 's') {
			script_snapshot(t + 1);
			continue;
		}
		if (!strcmp(t, "q")) {
			done = 1;
			return -1;
		}
		{
			int k = script_key(t);

			if (k >= 0)
				return k;
		}
	}
	done = 1;
	return -1;
}

void input_open(int wait_ms)
{
	(void)wait_ms;
	script_init();
}

void input_close(void)
{
}

int input_poll(int timeout_ms)
{
	(void)timeout_ms;
	return script_poll();
}

int script_done(void)
{
	return done;
}

#endif