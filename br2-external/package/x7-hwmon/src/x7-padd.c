// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-padd - one virtual gamepad for every emulator.
 *
 * The console's buttons come from two kernel input devices: the shift
 * register (D-pad, A, B, X, Y, L1, R1, SELECT, START) and the directly wired
 * keys (L2, R2, FN, VOL+, VOL-). Emulators want ONE gamepad, so this daemon
 * reads both and feeds a uinput device "X7 Game Gamepad":
 *
 *   buttons  BTN_SOUTH (B)  BTN_EAST (A)  BTN_NORTH (X)  BTN_WEST (Y)
 *            BTN_TL (L1)  BTN_TR (R1)  BTN_TL2 (L2)  BTN_TR2 (R2)
 *            BTN_SELECT  BTN_START  BTN_MODE (FN)
 *   D-pad    ABS_HAT0X / ABS_HAT0Y (-1, 0, 1)
 *   sticks   ABS_X / ABS_Y, always centred: with an axis present,
 *            libudev(-zero) and SDL treat the device as a joystick, while
 *            the two raw devices (no axes) are ignored by them.
 *
 * Volume and power keys are not forwarded (x7-hwmon handles them). The raw
 * devices are not grabbed, so x7-hwmon still sees every press.
 *
 * The D-pad of a source can be BTN_DPAD_* keys (the console, many USB pads)
 * or ABS_HAT0X/Y (the Remote Pad of x7-remoted, others): both merge into
 * the same held bits, and the virtual pad keeps sending the hat. The last
 * event on an axis wins it, so a source whose hat centres clears the two
 * directions of that axis even if a key of another source held one - a
 * device that reports a direction both ways is a contradiction anyway.
 *
 * The virtual pad shows what all sources hold together: a button (or D-pad
 * direction) is up only when no source holds it, so a USB pad and the
 * console's own buttons can be used at once.
 *
 * A source device that goes away (a USB pad unplugged, a driver unbound) is
 * dropped and the buttons it held are released; the virtual pad stays, since
 * a running emulator holds it. One that appears later (a USB pad plugged in)
 * is read from then on. Only when no source is left does x7-padd exit, so
 * init starts it again and it looks for devices anew.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#define PAD_NAME	"X7 Game Gamepad"
#define MAX_SRC		8

static const unsigned short buttons[] = {
	BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_TL2, BTN_TR2,
	BTN_SELECT, BTN_START, BTN_MODE,
};

#define NBUTTONS	(sizeof(buttons) / sizeof(buttons[0]))
#define BIT_UP		(1u << NBUTTONS)
#define BIT_DOWN	(1u << (NBUTTONS + 1))
#define BIT_LEFT	(1u << (NBUTTONS + 2))
#define BIT_RIGHT	(1u << (NBUTTONS + 3))

static int src_fd[MAX_SRC], nsrc, ufd = -1;
static struct stat src_st[MAX_SRC];	/* which node each one is */
/* fds[i] polls src_fd[i]; one more for the /dev/input watch */
static struct pollfd fds[MAX_SRC + 1];
/* per source: what it holds down, bit n = buttons[n], then bits NBUTTONS..+3
 * = D-pad up, down, left, right (released if the device goes away) */
static unsigned int held[MAX_SRC];
static unsigned int sent;	/* what the virtual pad shows: every held[] together */

#define LONG_BITS (8 * sizeof(long))
#define TEST(bits, n) ((bits[(n) / LONG_BITS] >> ((n) % LONG_BITS)) & 1)

/* bit for a forwarded button in held[], or -1 for any other key */
static int held_bit(unsigned int code)
{
	unsigned int i;

	if (code >= BTN_DPAD_UP && code <= BTN_DPAD_RIGHT)
		return (int)(NBUTTONS + (code - BTN_DPAD_UP));
	for (i = 0; i < NBUTTONS; i++)
		if (buttons[i] == code)
			return (int)i;
	return -1;
}

static int is_forwarded(unsigned int code)
{
	return held_bit(code) >= 0;
}

/* that node is read already (a rescan after a device appeared) */
static int is_source(const struct stat *st)
{
	int i;

	for (i = 0; i < nsrc; i++)
		if (src_st[i].st_dev == st->st_dev && src_st[i].st_ino == st->st_ino)
			return 1;
	return 0;
}

/* open every input device that has at least one of our buttons and is not
 * read yet */
static void open_sources(void)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;

	if (!d)
		return;
	while ((e = readdir(d)) && nsrc < MAX_SRC) {
		unsigned long keys[(KEY_MAX + LONG_BITS) / LONG_BITS];
		char path[sizeof("/dev/input/") + sizeof(e->d_name)], name[96] = "";
		struct stat st;
		unsigned int c;
		int fd, useful = 0;

		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
		fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0)
			continue;
		if (fstat(fd, &st) || is_source(&st)) {
			close(fd);
			continue;
		}
		ioctl(fd, EVIOCGNAME(sizeof(name)), name);
		memset(keys, 0, sizeof(keys));
		if (strcmp(name, PAD_NAME) && ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0)
			for (c = BTN_MISC; c <= BTN_DPAD_RIGHT && !useful; c++)
				useful = TEST(keys, c) && is_forwarded(c);
		if (useful) {
			src_st[nsrc] = st;
			held[nsrc] = 0;
			fds[nsrc].fd = fd;
			fds[nsrc].events = POLLIN;
			src_fd[nsrc++] = fd;
			fprintf(stderr, "x7-padd: reading %s (%s)\n", path, name);
		} else {
			close(fd);
		}
	}
	closedir(d);
}

static int setup_abs(int code, int min, int max)
{
	struct uinput_abs_setup a;

	memset(&a, 0, sizeof(a));
	a.code = code;
	a.absinfo.minimum = min;
	a.absinfo.maximum = max;
	return ioctl(ufd, UI_ABS_SETUP, &a);
}

static int create_pad(void)
{
	struct uinput_setup s;
	unsigned int i;

	ufd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (ufd < 0) {
		perror("x7-padd: /dev/uinput");
		return -1;
	}
	ioctl(ufd, UI_SET_EVBIT, EV_KEY);
	ioctl(ufd, UI_SET_EVBIT, EV_ABS);
	ioctl(ufd, UI_SET_EVBIT, EV_SYN);
	for (i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++)
		ioctl(ufd, UI_SET_KEYBIT, buttons[i]);
	ioctl(ufd, UI_SET_ABSBIT, ABS_X);
	ioctl(ufd, UI_SET_ABSBIT, ABS_Y);
	ioctl(ufd, UI_SET_ABSBIT, ABS_HAT0X);
	ioctl(ufd, UI_SET_ABSBIT, ABS_HAT0Y);
	if (setup_abs(ABS_X, -32768, 32767) || setup_abs(ABS_Y, -32768, 32767) ||
	    setup_abs(ABS_HAT0X, -1, 1) || setup_abs(ABS_HAT0Y, -1, 1)) {
		perror("x7-padd: UI_ABS_SETUP");
		return -1;
	}
	memset(&s, 0, sizeof(s));
	s.id.bustype = BUS_VIRTUAL;
	s.id.vendor = 0x7767;		/* "wg" */
	s.id.product = 0x0001;
	s.id.version = 1;
	snprintf(s.name, sizeof(s.name), PAD_NAME);
	if (ioctl(ufd, UI_DEV_SETUP, &s) || ioctl(ufd, UI_DEV_CREATE)) {
		perror("x7-padd: UI_DEV_CREATE");
		return -1;
	}
	return 0;
}

static void emit(unsigned short type, unsigned short code, int value)
{
	struct input_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = type;
	ev.code = code;
	ev.value = value;
	if (write(ufd, &ev, sizeof(ev)) < 0 && errno != EAGAIN)
		perror("x7-padd: write");
}

/* show what all sources hold together: only what changed, then one report */
static void sync_pad(void)
{
	unsigned int now = 0, diff;
	int j;

	for (j = 0; j < nsrc; j++)
		now |= held[j];
	diff = now ^ sent;
	if (!diff)
		return;
	for (j = 0; j < (int)NBUTTONS; j++)
		if (diff & (1u << j))
			emit(EV_KEY, buttons[j], !!(now & (1u << j)));
	if (diff & (BIT_UP | BIT_DOWN | BIT_LEFT | BIT_RIGHT)) {
		emit(EV_ABS, ABS_HAT0X, !!(now & BIT_RIGHT) - !!(now & BIT_LEFT));
		emit(EV_ABS, ABS_HAT0Y, !!(now & BIT_DOWN) - !!(now & BIT_UP));
	}
	emit(EV_SYN, SYN_REPORT, 0);
	sent = now;
}

static void forward(int src, const struct input_event *ev)
{
	int bit;

	/* a hat direction is a held bit like a key's (the header comment
	 * says whose hats arrive here): value 0 centres the axis, so both
	 * of its directions go */
	if (ev->type == EV_ABS &&
	    (ev->code == ABS_HAT0X || ev->code == ABS_HAT0Y)) {
		unsigned int lo = ev->code == ABS_HAT0X ? BIT_LEFT : BIT_UP;
		unsigned int hi = ev->code == ABS_HAT0X ? BIT_RIGHT : BIT_DOWN;

		held[src] = (held[src] & ~(lo | hi)) |
			    (ev->value < 0 ? lo : ev->value > 0 ? hi : 0);
		sync_pad();
		return;
	}
	if (ev->type != EV_KEY || ev->value == 2 || (bit = held_bit(ev->code)) < 0)
		return;
	if (ev->value)
		held[src] |= 1u << bit;
	else
		held[src] &= ~(1u << bit);
	sync_pad();
}

/* source i went away: close it and release what only it was holding, so no
 * button or D-pad direction stays stuck in a running game */
static void drop_source(int i)
{
	int j;

	close(src_fd[i]);
	for (j = i; j < nsrc - 1; j++) {
		src_fd[j] = src_fd[j + 1];
		src_st[j] = src_st[j + 1];
		fds[j] = fds[j + 1];
		held[j] = held[j + 1];
	}
	nsrc--;
	sync_pad();
	fprintf(stderr, "x7-padd: a button device went away (%d left)\n", nsrc);
}

/* 1 = one of the inotify events read into buf names an eventN node */
static int names_event_node(const char *buf, ssize_t len)
{
	const char *p = buf;

	while (p + sizeof(struct inotify_event) <= buf + len) {
		const struct inotify_event *e = (const struct inotify_event *)p;

		if (e->len && !strncmp(e->name, "event", 5))
			return 1;
		p += sizeof(struct inotify_event) + e->len;
	}
	return 0;
}

static void on_term(int sig)
{
	(void)sig;
	if (ufd >= 0)
		ioctl(ufd, UI_DEV_DESTROY);
	_exit(0);
}

int main(void)
{
	int i, tries, ino;

	signal(SIGTERM, on_term);
	signal(SIGINT, on_term);
	/* the button devices exist from boot; wait a little in case */
	for (tries = 0; tries < 20 && nsrc == 0; tries++) {
		open_sources();
		if (!nsrc)
			sleep(1);
	}
	if (!nsrc) {
		fprintf(stderr, "x7-padd: no button devices found\n");
		return 1;
	}
	if (create_pad())
		return 1;
	fprintf(stderr, "x7-padd: \"%s\" ready\n", PAD_NAME);

	/* a device plugged in later: its node appears here */
	ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (ino >= 0 && inotify_add_watch(ino, "/dev/input", IN_CREATE) < 0) {
		close(ino);
		ino = -1;
	}
	for (;;) {
		int n = nsrc;

		if (ino >= 0) {
			fds[n].fd = ino;
			fds[n++].events = POLLIN;
		}
		if (poll(fds, n, -1) < 0) {
			if (errno == EINTR)
				continue;
			perror("x7-padd: poll");
			return 1;
		}
		/* backwards: dropping source i moves only the ones already done */
		for (i = nsrc - 1; i >= 0; i--) {
			struct input_event ev[32];
			short gone = fds[i].revents & (POLLERR | POLLHUP | POLLNVAL);
			ssize_t r;
			int k;

			if (!(fds[i].revents & POLLIN) && !gone)
				continue;
			/* a vanished device keeps reporting POLLHUP/POLLERR at once on
			 * every poll(): take what is still buffered, then drop it */
			r = read(fds[i].fd, ev, sizeof(ev));
			for (k = 0; r > 0 && k < r / (ssize_t)sizeof(ev[0]); k++)
				forward(i, &ev[k]);
			if ((r < 0 && errno != EAGAIN && errno != EINTR) || (gone && r <= 0))
				drop_source(i);
		}
		/* the watch's slot was after the sources as they were */
		if (ino >= 0 && (fds[n - 1].revents & POLLIN)) {
			char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
			ssize_t r;
			int ev = 0;

			while ((r = read(ino, buf, sizeof(buf))) > 0)
				ev |= names_event_node(buf, r);
			if (ev) {	/* not for js*, mouse*... */
				usleep(100000);	/* let the device node settle */
				open_sources();
			}
		}
		if (!nsrc) {
			fprintf(stderr, "x7-padd: no button devices left\n");
			ioctl(ufd, UI_DEV_DESTROY);
			return 1;
		}
	}
}
