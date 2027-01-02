// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * input - the pad: the "X7 Game Gamepad" virtual pad (x7-padd), falling
 * back to the raw button devices; copied from x7-browser.c, but
 * non-blocking: input_poll() waits at most a timeout.
 *
 * The virtual pad sends the D-pad only as ABS_HAT0X/ABS_HAT0Y, the raw
 * devices send BTN_DPAD_*: handle() takes both. key_of() maps
 * only the main pad's keys; the volume/power keys are ignored (x7-hwmon
 * handles those). BTN_MODE (FN) is no K_* key either: handle() only
 * follows whether it is held (input_fn_held(), the Game Switcher's hold
 * on Home; x7-hwmon has FN + VOL for the brightness) and records its
 * transitions for the gamepad tester.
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
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "hooktab.h"
#include "pathof.h"
#include "input.h"
#ifdef X7_HEADLESS
#include "frameclock.h"	/* now_ms(): the test build's virtual clock */
#include "overlay.h"
#include "toast.h"
#endif

/* security.c's press hook (hooktab.h). x7ui - the app's dialogs - is built
 * from this same input.o but links no security.c: there it is NULL */
static void press_note(long long mono_ms)
{
	if (x7ui__hooks.sec_press)
		x7ui__hooks.sec_press(mono_ms);
}

#define PAD_NAME	"X7 Game Gamepad"
#define MAX_IN		8

/* Transitions between one input poll and the next animation frame. The
 * gamepad tester takes these; everywhere else they saturate until the next
 * input_edges_clear(), which drops queued native presses after applying
 * pending events to held state without new edges. Press serials stay
 * monotonic across that clear, so deferred FN and ordinary presses can be
 * put back in order. */
static unsigned char released[K_COUNT], fn_presses, fn_releases;
static unsigned long long press_clock, press_seqs[K_COUNT], fn_press_seq;
#ifndef X7_HEADLESS
static int queue[16], qhead, qtail;
static struct input_event *backlog;
static size_t backlog_n, backlog_cap;
static int clearing_edges;
static void clear_backlog(void);
#endif

static void note_press_seq(int k)
{
	if (k == -1)
		fn_press_seq = ++press_clock;
	else if (k >= 0 && k < K_COUNT)
		press_seqs[k] = ++press_clock;
}

static void edge_count(unsigned char *n)
{
	if (*n < 255)
		(*n)++;
}

static int take_edge(unsigned char *n)
{
	int old = *n;

	*n = 0;
	return old;
}

void input_edges_clear(void)
{
#ifndef X7_HEADLESS
	clear_backlog();
#endif
	memset(released, 0, sizeof(released));
	fn_presses = fn_releases = 0;
#ifndef X7_HEADLESS
	qhead = qtail = 0;
#endif
}

int input_take_release(int k)
{
	return k >= 0 && k < K_COUNT ? take_edge(&released[k]) : 0;
}

int input_take_fn_press(void)
{
	return take_edge(&fn_presses);
}

int input_take_fn_release(void)
{
	return take_edge(&fn_releases);
}

int input_peek_release(int k)
{
	return k >= 0 && k < K_COUNT ? released[k] : 0;
}

unsigned long long input_press_seq(int k)
{
	if (k == -1)
		return fn_press_seq;
	return k >= 0 && k < K_COUNT ? press_seqs[k] : 0;
}

#ifndef X7_HEADLESS

static int in_fd[MAX_IN], nin;
static unsigned char clock_ok[MAX_IN];
static int held[K_COUNT];
static int fn_held;		/* FN (BTN_MODE) is down */
static int hat_x, hat_y;
static int rep_key = -1;
static long long rep_at;
static long long last_scan;	/* when the devices were last looked for */
static int raw_only;		/* never the virtual pad (input_open_raw) */

#define LONG_BITS (8 * sizeof(long))
#define TEST(bits, n) ((bits[(n) / LONG_BITS] >> ((n) % LONG_BITS)) & 1)

static int event_nodes;		/* /dev/input's event* nodes at the last
				   scan: a change says a device came (the
				   PC's remote pad makes one when it
				   connects) or went, with none opened */

/* the event* nodes of /dev/input, counted with one opendir and no
 * opens; event_nodes when the directory cannot be read (nothing new to
 * act on) */
static int event_count(void)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;
	int n = 0;

	if (!d)
		return event_nodes;
	while ((e = readdir(d)))
		if (!strncmp(e->d_name, "event", 5))
			n++;
	closedir(d);
	return n;
}

static long long now_us(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

static long long now_ms(void)
{
	return now_us() / 1000;
}

static void close_inputs(void)
{
	int k;

	while (nin > 0)
		close(in_fd[--nin]);
	/* Every device is closing: a held button is let go, even if the next
	 * scan opens one that presses it again before the next frame. */
	for (k = 0; k < K_COUNT; k++)
		if (held[k])
			edge_count(&released[k]);
	if (fn_held)
		edge_count(&fn_releases);
	memset(held, 0, sizeof(held));
	fn_held = 0;
	hat_x = hat_y = 0;
	qhead = qtail = 0;
	rep_key = -1;
	backlog_n = 0;
	free(backlog);
	backlog = NULL;
	backlog_cap = 0;
	last_scan = now_ms();	/* open_inputs() scans right after */
}

void input_release_all(void)
{
	backlog_n = 0;
	memset(held, 0, sizeof(held));
	fn_held = 0;
	input_edges_clear();
	hat_x = hat_y = 0;
	qhead = qtail = 0;
	rep_key = -1;
}

/* want_pad: open only the virtual pad; else every device with buttons */
static int scan_inputs(int want_pad)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;
	int left = 0;

	if (!d)
		return 0;
	while ((e = readdir(d))) {
		unsigned long keys[(KEY_MAX + LONG_BITS) / LONG_BITS];
		char path[288], name[96] = "";
		int fd, ok, clk = CLOCK_MONOTONIC;

		if (strncmp(e->d_name, "event", 5))
			continue;
		if (nin >= MAX_IN) {
			/* the extra pads are never opened; say so once or
			 * the 9th pad is silently missing from the menu */
			left++;
			continue;
		}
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
		if (ok) {
			clock_ok[nin] = ioctl(fd, EVIOCSCLOCKID, &clk) == 0;
			in_fd[nin++] = fd;
		} else {
			close(fd);
		}
	}
	closedir(d);
	event_nodes = event_count();
	if (left)
		fprintf(stderr, "x7fe: input: %d input devices ignored, only "
			"%d can be opened\n", left, MAX_IN);
	return nin;
}

/* the virtual pad (x7-padd) if it comes up within wait_ms, else the raw
 * button devices */
static void open_inputs(int wait_ms)
{
	long long end = now_ms() + wait_ms;

	close_inputs();
	for (;;) {
		if (raw_only)
			break;
		if (scan_inputs(1))
			return;
		if (now_ms() >= end)
			break;
		usleep(10000);	/* x7-padd starts beside the menu */
	}
	scan_inputs(0);
}

static void key_change(int k, int down)
{
	if (k < 0 || held[k] == down)
		return;
	held[k] = down;
	if (!down) {
		if (!clearing_edges)
			edge_count(&released[k]);
	}
	if (down) {
		if (!clearing_edges) {
			note_press_seq(k);
			if ((qtail + 1) % 16 != qhead) {
				queue[qtail] = k;
				qtail = (qtail + 1) % 16;
			}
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
	if (ev->type == EV_KEY && ev->code == BTN_MODE) {
		/* FN: no K_* key, only the hold (input_fn_held). An
		 * autorepeat (value 2: a raw key device may send them; x7-padd
		 * sets no EV_REP) says nothing new, and must not arm the hold
		 * again after input_release_all() let it go */
		if (ev->value != 2) {
			int down = ev->value != 0;

			if (down != fn_held) {
				if (!clearing_edges) {
					edge_count(down ? &fn_presses : &fn_releases);
					if (down)
						note_press_seq(-1);
				}
				fn_held = down;
			}
		}
		return;
	}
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

static int event_before(const struct input_event *a,
			 const struct input_event *b)
{
	return a->input_event_sec < b->input_event_sec ||
	       (a->input_event_sec == b->input_event_sec &&
		a->input_event_usec < b->input_event_usec);
}

static long long event_us(const struct input_event *ev)
{
	return ev->input_event_sec * 1000000LL + ev->input_event_usec;
}

static int backlog_reserve(size_t extra)
{
	size_t cap = backlog_cap ? backlog_cap : 32;
	struct input_event *new_backlog;

	if (extra <= backlog_cap - backlog_n)
		return 1;
	while (cap - backlog_n < extra) {
		if (cap > (size_t)-1 / 2)
			return 0;
		cap *= 2;
	}
	if (cap > (size_t)-1 / sizeof(*backlog))
		return 0;
	new_backlog = realloc(backlog, cap * sizeof(*new_backlog));
	if (!new_backlog)
		return 0;
	backlog = new_backlog;
	backlog_cap = cap;
	return 1;
}

static void backlog_append(const struct input_event *ev)
{
	backlog[backlog_n++] = *ev;
}

static void backlog_sort(void)
{
	struct input_event tmp;
	size_t i, j;

	/* Stable for equal timestamps, so descriptor order breaks ties. */
	for (i = 1; i < backlog_n; i++) {
		tmp = backlog[i];
		for (j = i; j > 0 && event_before(&tmp, &backlog[j - 1]); j--)
			backlog[j] = backlog[j - 1];
		backlog[j] = tmp;
	}
}

static void backlog_dispatch(long long watermark, int all, int ordered)
{
	size_t i = 0;

	if (ordered)
		backlog_sort();
	while (i < backlog_n &&
	       (all || !ordered || event_us(&backlog[i]) <= watermark))
		handle(&backlog[i++]);
	if (!i)
		return;
	backlog_n -= i;
	if (backlog_n)
		memmove(backlog, backlog + i, backlog_n * sizeof(*backlog));
}

/* Entry forgets pending presses, not the state their events describe. */
static void clear_backlog(void)
{
	int i, ordered = 1;

	if (!backlog_n)
		return;
	for (i = 0; i < nin; i++)
		if (!clock_ok[i])
			ordered = 0;
	clearing_edges = 1;
	backlog_dispatch(0, 1, ordered);
	clearing_edges = 0;
}

/* wait up to wait ms (-1: no limit) for button events and take them in */
static void read_events(int wait)
{
	struct pollfd fds[MAX_IN];
	long long watermark;
	int i, gone = 0, drained = 1, ordered = 1;

	for (i = 0; i < nin; i++) {
		fds[i].fd = in_fd[i];
		fds[i].events = POLLIN;
		if (!clock_ok[i])
			ordered = 0;
	}
	if (poll(fds, nin, backlog_n ? 0 : wait) <= 0 && !backlog_n)
		return;
	watermark = now_us();
	for (i = 0; i < nin; i++) {
		struct input_event ev[32];

		for (;;) {
			ssize_t r;
			int k;

			if (!backlog_reserve(32)) {
				drained = 0;
				break;
			}
			r = read(in_fd[i], ev, sizeof(ev));
			if (r < 0 && (errno == ENODEV || errno == EIO)) {
				/* the device is gone (evdev usually says ENODEV,
				 * a USB pad's hangup can say EIO): close what is
				 * watched and rescan, or poll keeps reporting the
				 * dead fd at once and the read fails on every
				 * turn, burning the whole wait with it */
				gone = 1;
				break;
			}
			if (r <= 0)
				break;
			for (k = 0; k < r / (ssize_t)sizeof(ev[0]); k++)
				backlog_append(&ev[k]);
		}
		if (gone || !drained)
			break;
	}
	if (gone) {
		backlog_dispatch(0, 1, ordered);
		open_inputs(0);
		return;
	}
	if (!drained)
		return;	/* allocation failed: retain and retry next poll */
	if (ordered)
		backlog_dispatch(watermark, 0, 1);
	else
		backlog_dispatch(0, 1, 0);	/* no common clock: arrival order */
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
				/* a device came or went since the last
				 * scan (the PC's remote pad connects):
				 * the node count says so with none
				 * opened, and only then a rescan; a
				 * device that died in place is caught
				 * by its ENODEV in read_events() */
				if (event_nodes != event_count())
					open_inputs(0);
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

/* For x7ui, run by an app: the virtual pad is a uinput device, and what
 * may write to one could press buttons in a dialog, so only the pad's own
 * nodes. The sampling interval stays what the app or game set. */
void input_open_raw(void)
{
	raw_only = 1;
	open_inputs(0);
}

int input_ndev(void)
{
	return nin;
}

int input_held(int k)
{
	return k >= 0 && k < K_COUNT ? held[k] : 0;
}

void input_close(void)
{
	close_inputs();
}

int input_poll(int timeout_ms)
{
	return get_key(timeout_ms);
}

int input_fn_held(void)
{
	return fn_held;
}

/* ---------------------------------------------------- while a game runs */

#define TAP_MS		700	/* held longer, FN is not a tap */
#define WATCH_EVENTS	256	/* taken in at once */

static struct watched {
	int fd;
	char name[48];		/* its name, for the FN hold's log */
	int pad;		/* the virtual pad */
	int buttons;		/* a raw device with game buttons */
	int has_fn;
	int grabbed;		/* we hold its EVIOCGRAB (the menu is up) */
	/* the sticks and triggers it has (watch_axes order): the rest
	 * value and range read when the device was watched, and the last
	 * value seen (axis_moved) */
	int abs_seen[6];
	int abs_rest[6], abs_min[6], abs_max[6], abs_last[6];
} watched[WATCH_MAX];
static int nwatched;
static int watch_pad;		/* the virtual pad is among them */
static int pad_busy;		/* ... but another process holds it (a port
				   grabs the pad it reads): the menu reads and
				   grabs the raw buttons instead */
static int watch_grabbed;	/* the menu is up */
static int watch_lost;		/* a device went away: look again */
static long long watch_scan_at;

static int tap_ms = TAP_MS;	/* the longest FN press that is a tap */
static int fn_down;
static int other_pressed;	/* something else since FN went down */
static int other_code;		/* ...which key (the first), and on which
				   device: for the switcher log's FN hold */
static char other_dev[48];
static long long fn_since;	/* by the event's own clock, ms */
static int tapped;

/* the axes that mean "the user moved something": the sticks and triggers
 * of a pad (x7-hwmon counts these six plus the hat for activity; the hat
 * is watch_event's own value check, as it was) */
static const unsigned int watch_axes[6] = {
	ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ
};

/* The emulator reads the virtual pad, so that is what the menu takes from
 * it and reads; without x7-padd it reads the raw button devices. A port in
 * its box may grab the pad for itself (EVIOCGRAB): the kernel then gives
 * nobody else its events, and ours fails. The menu is not deaf then: it
 * reads the raw buttons (and grabs them, so that x7-padd does not pass the
 * presses on to the pad the stopped port will read again) */
static int menu_device(const struct watched *w)
{
	return watch_pad && !pad_busy ? w->pad : w->buttons;
}

static void watch_grab(int on)
{
	int i;

	if (on) {
		pad_busy = 0;
		for (i = 0; i < nwatched; i++)
			if (watched[i].pad) {
				/* (any refusal, EBUSY the usual one: the menu
				 * would get nothing from it) */
				if (ioctl(watched[i].fd, EVIOCGRAB, 1))
					pad_busy = 1;
				else
					watched[i].grabbed = 1;
			}
		for (i = 0; i < nwatched; i++)
			if (watched[i].buttons && (!watch_pad || pad_busy) &&
			    !ioctl(watched[i].fd, EVIOCGRAB, 1))
				watched[i].grabbed = 1;
		return;
	}
	for (i = 0; i < nwatched; i++)
		if (watched[i].grabbed) {
			ioctl(watched[i].fd, EVIOCGRAB, 0);
			watched[i].grabbed = 0;
		}
	pad_busy = 0;
}

static void watch_scan(void)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;

	nwatched = 0;
	watch_pad = 0;
	watch_scan_at = now_ms();
	if (!d)
		return;
	while ((e = readdir(d)) && nwatched < WATCH_MAX) {
		unsigned long keys[(KEY_MAX + LONG_BITS) / LONG_BITS];
		unsigned long absbits[(ABS_CNT + LONG_BITS) / LONG_BITS];
		char path[288], name[96] = "";
		struct watched *w = &watched[nwatched];
		int fd, clk = CLOCK_MONOTONIC, any = 0, axes = 0, j;
		size_t i;

		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
		fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0)
			continue;
		ioctl(fd, EVIOCGNAME(sizeof(name)), name);
		memset(keys, 0, sizeof(keys));
		ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys);
		memset(absbits, 0, sizeof(absbits));
		ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absbits)), absbits);
		for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
			any |= keys[i] != 0;
		for (j = 0; j < 6; j++) {
			struct input_absinfo info;

			w->abs_seen[j] = 0;
			if (!TEST(absbits, watch_axes[j]))
				continue;
			w->abs_seen[j] = 1;
			axes = 1;
			/* the rest value and the range as the device says
			 * them, read now before any event can have moved
			 * the stick (x7-hwmon does the same); one that
			 * will not say: a stick in the middle, a trigger
			 * at its minimum */
			if (ioctl(fd, EVIOCGABS(watch_axes[j]), &info) == 0) {
				w->abs_min[j] = info.minimum;
				w->abs_max[j] = info.maximum;
				w->abs_rest[j] = info.value;
			} else {
				w->abs_min[j] = -32768;
				w->abs_max[j] = 32767;
				w->abs_rest[j] = 0;
			}
			/* the last value seen is where it rests, or an axis
			 * pressed to the far end before its first event is
			 * read would arrive as "no change" and be lost
			 * (axis_moved() ignores a repeat) */
			w->abs_last[j] = w->abs_rest[j];
		}
		if (!any && !axes) {
			close(fd);
			continue;
		}
		/* one clock for all devices, so their events can be put in
		 * order, and one that setting the time does not move */
		ioctl(fd, EVIOCSCLOCKID, &clk);
		w->fd = fd;
		snprintf(w->name, sizeof(w->name), "%s", name);
		w->grabbed = 0;
		w->pad = !strcmp(name, PAD_NAME);
		w->buttons = !w->pad &&
			(TEST(keys, BTN_SOUTH) || TEST(keys, BTN_DPAD_UP));
		w->has_fn = TEST(keys, BTN_MODE);
		watch_pad |= w->pad;
		nwatched++;
	}
	closedir(d);
	event_nodes = event_count();
}

static void watch_shut(void)
{
	/* closing a grabbed device also releases it */
	while (nwatched > 0)
		close(watched[--nwatched].fd);
}

static void reset_keys(void)
{
	memset(held, 0, sizeof(held));
	hat_x = hat_y = 0;
	qhead = qtail = 0;
	rep_key = -1;
}

void watch_open(void)
{
	watch_shut();
	watch_scan();
	watch_grabbed = 0;
	pad_busy = 0;
	watch_lost = 0;
	fn_down = 0;
	fn_held = 0;
	tapped = 0;
	reset_keys();
}

void watch_close(void)
{
	watch_shut();
	watch_grabbed = 0;
	pad_busy = 0;
	fn_held = 0;
}

int watch_fds(struct pollfd *fds, int max)
{
	int i;

	for (i = 0; i < nwatched && i < max; i++) {
		fds[i].fd = watched[i].fd;
		fds[i].events = POLLIN;
		fds[i].revents = 0;
	}
	return i;
}

/* FN is forwarded to the virtual pad, so it arrives twice, and the copy can
 * be read long after the original: count only the original, the raw key,
 * when there is one */
static int fn_counts(const struct watched *w)
{
	int i;

	if (!w->pad)
		return 1;
	for (i = 0; i < nwatched; i++)
		if (!watched[i].pad && watched[i].has_fn)
			return 0;
	return 1;
}

static long long event_ms(const struct input_event *ev)
{
	return ev->input_event_sec * 1000LL + ev->input_event_usec / 1000;
}

/* A stick or trigger move past about a quarter of its range from where it
 * rests counts as a press (the idle pause of the play count opens from it,
 * as x7-hwmon counts activity): the rest value and the range were read when
 * the device was watched, so the value cannot have moved yet; a repeat of
 * the last value is ignored, so a resting axis cannot keep the window open
 * by itself. 1: a press, 0: not (or not one of the six axes). The last
 * value is kept whether or not the move counts */
static int axis_moved(struct watched *w, unsigned int code, int value)
{
	long long range, dead;
	int i;

	for (i = 0; i < 6; i++)
		if (code == watch_axes[i])
			break;
	if (i == 6 || !w->abs_seen[i])
		return 0;
	if (value == w->abs_last[i])
		return 0;
	w->abs_last[i] = value;
	/* full 32-bit ranges do not fit in an int */
	range = (long long)w->abs_max[i] - w->abs_min[i];
	dead = range / 4;
	return llabs((long long)value - w->abs_rest[i]) > dead;
}

/* A tap is FN down and up again soon, with nothing else pressed in between:
 * FN + a button (the emulator's hotkeys) and FN + VOL (brightness) are not */
static void watch_event(const struct input_event *ev,
			struct watched *w)
{
	if (ev->type == EV_SYN && ev->code == SYN_DROPPED) {
		fn_down = 0;	/* what happened in between is unknown */
		return;
	}
	/* every press is a press: the idle pause of the play count runs
	 * from the last one (security.c's sec_press). Keys - FN, VOL and
	 * POWER included - the D-pad's hat moves, and the sticks' and
	 * triggers' moves past their deadzone (a pad without game
	 * buttons is watched for them alone); a repeat is no new press,
	 * so a held button counts from the one that held it (the
	 * kernel's autorepeat is value 2, and watch_key's held repeats
	 * are not fed in). This runs before the FN branch, which
	 * returns, and the event's own stamp is the press's time */
	if (ev->type == EV_ABS && axis_moved(w, ev->code, ev->value))
		press_note(event_ms(ev));
	else if ((ev->type == EV_KEY && ev->value == 1) ||
		 (ev->type == EV_ABS && ev->value &&
		  (ev->code == ABS_HAT0X || ev->code == ABS_HAT0Y)))
		press_note(event_ms(ev));
	if (ev->type == EV_KEY && ev->code == BTN_MODE) {
		if (!fn_counts(w))
			return;
		if (ev->value == 1) {
			fn_down = 1;
			other_pressed = 0;
			fn_since = event_ms(ev);
		} else if (ev->value == 0 && fn_down) {
			fn_down = 0;
			if (!other_pressed &&
			    event_ms(ev) - fn_since <= tap_ms)
				tapped = 1;
		}
		return;
	}
	/* the virtual pad sends the D-pad as a hat, not as keys */
	if ((ev->type == EV_KEY && ev->value == 1) ||
	    (ev->type == EV_ABS && ev->value &&
	     (ev->code == ABS_HAT0X || ev->code == ABS_HAT0Y))) {
		if (fn_down && !other_pressed) {
			other_code = ev->type == EV_KEY ? (int)ev->code :
				     0x10000 + (int)ev->code;
			snprintf(other_dev, sizeof(other_dev), "%s", w->name);
		}
		other_pressed = 1;
	}
	if (watch_grabbed && menu_device(w))
		handle(ev);
}

int watch_read(void)
{
	static struct {
		struct input_event ev;
		struct watched *w;
	} got[WATCH_EVENTS], tmp;
	int i, j, n = 0, r;

	for (i = 0; i < nwatched; i++) {
		struct input_event ev[32];
		ssize_t len;
		int k;

		while (watched[i].fd >= 0 && n + 32 <= WATCH_EVENTS) {
			len = read(watched[i].fd, ev, sizeof(ev));
			if (len <= 0) {
				/* Gone: the kernel's answer to a device that
				 * was unplugged (ENODEV), or one it has
				 * given up on (EIO, a pad that died under
				 * a read). Closed at once and out of the
				 * poll set (fd -1), or poll() would report
				 * it again and again and the in-game loop
				 * would spin at 100 % for the whole game.
				 * It comes back only with the node count's
				 * next change - not by reopening a node
				 * the kernel still refuses */
				if (len < 0 && (errno == ENODEV ||
						errno == EIO)) {
					close(watched[i].fd);
					watched[i].fd = -1;
				}
				break;
			}
			for (k = 0; k < len / (ssize_t)sizeof(ev[0]); k++) {
				got[n].ev = ev[k];
				got[n++].w = &watched[i];
			}
		}
	}
	/* One device after the other was read, but "in between" is about
	 * time: sort by it (each device's events are in order already, and
	 * there are only a few) */
	for (i = 1; i < n; i++) {
		tmp = got[i];
		for (j = i; j > 0 &&
		     event_ms(&got[j - 1].ev) > event_ms(&tmp.ev); j--)
			got[j] = got[j - 1];
		got[j] = tmp;
	}
	for (i = 0; i < n; i++)
		watch_event(&got[i].ev, got[i].w);

	/* x7-padd restarted, a USB pad unplugged, or a device the last
	 * scan did not see (the PC's remote pad makes one when it
	 * connects, mid-game): find the devices again. The node count
	 * says a device came or went with none opened; the check runs
	 * at most once a second, as the rescan does */
	if (now_ms() - watch_scan_at >= 1000 &&
	    (watch_lost || event_nodes != event_count())) {
		int had_pad = watch_pad;

		watch_shut();
		watch_scan();
		watch_lost = had_pad && !watch_pad;
		fn_down = 0;
		if (watch_grabbed)
			watch_grab(1);
	}
	r = tapped;
	tapped = 0;
	return r;
}

int watch_raw_grab(void)
{
	return watch_grabbed && (!watch_pad || pad_busy);
}

/* A tap is FN let go within TAP_MS, but the FN hold of the Game Switcher
 * acts at hold_ms: a press longer than that is no tap, or the menu would
 * open over a game that is being saved and ended. The window ends a little
 * before the hold when the hold is short. */
void watch_set_tap_ms(int hold_ms)
{
	tap_ms = hold_ms < TAP_MS + 50 ? hold_ms - 50 : TAP_MS;
	if (tap_ms < 100)
		tap_ms = 100;
}

void watch_fn_info(int *down, int *other, long long *since_ms, int *code,
		   const char **dev)
{
	*down = fn_down;
	*other = fn_down && other_pressed;
	*since_ms = fn_since;
	*code = other_code;
	*dev = other_dev;
}

void watch_menu(int on)
{
	if (on) {
		watch_grab(1);
		watch_read();	/* what came before the menu is not for it */
		reset_keys();
		watch_grabbed = 1;
	} else {
		watch_grabbed = 0;
		watch_grab(0);
		reset_keys();
	}
}

int watch_key(void)
{
	if (qhead != qtail) {
		int k = queue[qhead];

		qhead = (qhead + 1) % 16;
		return k;
	}
	if (rep_key >= 0 && now_ms() >= rep_at) {
		rep_at = now_ms() + 90;
		return rep_key;
	}
	return -1;
}

int watch_wait_ms(void)
{
	long long left;

	if (rep_key < 0)
		return -1;
	left = rep_at - now_ms();
	return left > 0 ? (int)left : 0;
}

#else /* X7_HEADLESS */

/*
 * The test script (X7FE_SCRIPT) drives the program instead of the pad:
 * comma-separated tokens run in order, one per loop iteration. w<ms>
 * waits that long in 16 ms steps (the virtual clock of main.c advances
 * 16 ms per iteration too), z<ms> lets the frame come that much later (as
 * when something else has the core), s<name> snapshots, q quits. +<key>
 * presses a key and holds it (a movement key then repeats as on the console:
 * after 300 ms, every 90 ms), -<key> lets it go. +FN and -FN hold and let go
 * FN (no K_* key: the Game Switcher's hold on Home watches it).
 */
#define SCRIPT_MAX	512
static char *script[SCRIPT_MAX];
static int nscript, sidx;
static int wait_left, done, script_ready;
static int rep_key = -1, rep_left;	/* the key held, and its repeat */
static int script_fn;			/* FN held: +FN .. -FN */
static int script_held[K_COUNT];

void input_release_all(void)
{
	if (rep_key >= 0)
		fprintf(stderr, "x7fe: input released (held %d)\n", rep_key);
	memset(script_held, 0, sizeof(script_held));
	rep_key = -1;
	script_fn = 0;
	input_edges_clear();
}

/* the held key's repeat this iteration, or -1 */
static int repeat_due(void)
{
	if (rep_key < 0)
		return -1;
	rep_left -= 16;
	if (rep_left > 0)
		return -1;
	rep_left += 90;
	fprintf(stderr, "x7fe: key repeat %d\n", rep_key);
	/* no press_note: a held key's repeat is no new press, as on the
	 * device (the kernel's autorepeat is value 2, and watch_event
	 * counts the value-1 press alone) */
	return rep_key;
}

static void script_init(void)
{
	const char *s = getenv("X7FE_SCRIPT");
	static char buf[8192];
	char *tok, *save;

	/* input_open() runs again after a game or a repair: parse the
	 * script only once, or the tokens would run twice */
	if (script_ready)
		return;
	script_ready = 1;
	if (!s)
		s = "";
	/* a script that does not fit would run cut short and look like a
	 * pass: say so and stop */
	if (strlen(s) >= sizeof(buf)) {
		fprintf(stderr, "x7fe: test script longer than %zu bytes\n",
			sizeof(buf) - 1);
		exit(2);
	}
	snprintf(buf, sizeof(buf), "%s", s);
	for (tok = strtok_r(buf, ",", &save); tok;
	     tok = strtok_r(NULL, ",", &save)) {
		if (nscript >= SCRIPT_MAX) {
			fprintf(stderr, "x7fe: test script has more than %d "
				"tokens\n", SCRIPT_MAX);
			exit(2);
		}
		script[nscript++] = strdup(tok);
	}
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

/* The script plays x7-hwmon for the display settings: W<what>
 *   Wstate=brightness=200;dim_after_s=30   writes /run/x7-display.state
 *                                          (";" is a line break)
 *   Wconsume                               deletes a waiting request
 *   Woverlay=seq=3;kind=volume;percent=40  writes /run/x7-overlay.state
 *   Wbattery=percent=63;charging=0         writes /run/x7-battery.state
 *   Wudc=configured                        writes the OTG cable's state
 *   Wxfer=ejected                          writes what the stand-in
 *                                          x7-usb-transfer says is "status"
 *   Wdevopts=<text>                        writes /boot/x7game/devopts
 *   Wsystems=<text>                      writes /usr/share/x7game/systems.txt
 *   Wloaderror=<n>                     makes systems reloads fail with errno n
 *   Wmanual                                calls usbx_manual() (the manual
 *                                          Transfer files row)
 *   Wsecreload                             reads the security file again
 *                                          (a test changes child mode)
 *   Wrepairlock=0|1                        removes / makes the repair lock
 *                                          folder (a held repair check)
 *   Wshare=0|1                             unmounts / mounts the fake
 *                                          /share: 0 moves it aside and
 *                                          leaves an empty folder on the
 *                                          root's device, 1 puts it back
 * all in the fake root. */
static void script_world(const char *tok)
{
	static const struct {
		const char *prefix, *file;
	} files[] = {
		{ "state=", "/run/x7-display.state" },
		{ "overlay=", "/run/x7-overlay.state" },
		{ "battery=", "/run/x7-battery.state" },
		{ "udc=", "/sys/class/udc/fake.usb/state" },
		{ "xfer=", "/run/x7-fake-usbxfer.status" },
		{ "devopts=", "/boot/x7game/devopts" },
		{ "systems=", "/usr/share/x7game/systems.txt" },
	};
	char path[600], tmp[620], text[256];
	FILE *f;
	size_t i, k, n = sizeof(files) / sizeof(files[0]);

	if (!strcmp(tok, "consume")) {
		path_of(path, sizeof(path), "/run/x7-display.req");
		unlink(path);
		return;
	}
	if (!strcmp(tok, "secreload")) {
		if (x7ui__hooks.sec_init)
			x7ui__hooks.sec_init();
		return;
	}
	if (!strncmp(tok, "loaderror=", 10)) {
		setenv("X7FE_SYSTEMS_LOAD_ERROR", tok + 10, 1);
		return;
	}
	if (!strncmp(tok, "repairlock=", 11)) {
		char pid[620];

		path_of(path, sizeof(path), "/run/x7-datarepair.lock");
		if (tok[11] == '0') {
			path_of(pid, sizeof(pid),
				"/run/x7-datarepair.lock/pid");
			unlink(pid);
			rmdir(path);
		} else {
			mkdir(path, 0755);
		}
		return;
	}
	if (!strcmp(tok, "manual")) {
		if (x7ui__hooks.usbx_manual)
			x7ui__hooks.usbx_manual();
		return;
	}
	if (!strncmp(tok, "share=", 6)) {
		path_of(path, sizeof(path), "/share");
		snprintf(tmp, sizeof(tmp), "%s.mounted", path);
		if (tok[6] == '0') {
			if (!rename(path, tmp))
				mkdir(path, 0755);
		} else {
			if (!rmdir(path))
				rename(tmp, path);
		}
		return;
	}
	for (k = 0; k < n; k++)
		if (!strncmp(tok, files[k].prefix, strlen(files[k].prefix)))
			break;
	if (k == n)
		return;
	snprintf(text, sizeof(text) - 1, "%s", tok + strlen(files[k].prefix));
	for (i = 0; text[i]; i++)
		if (text[i] == ';')
			text[i] = '\n';
	path_of(path, sizeof(path), files[k].file);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "we");
	if (!f)
		return;
	fprintf(f, "%s\n", text);
	fclose(f);
	rename(tmp, path);
	/* the page tells a new state by the file's time: two writes must not
	 * share one */
	usleep(10000);
	if (!strcmp(files[k].prefix, "overlay="))
		overlay_poll_now();
}

/* quiet: a button is not taken, it stays for the next call (a toast that
 * reads no button still lets the script's waits and snapshots run) */
static int script_poll(int quiet)
{
	int rep;

	if (done)
		return -1;
	rep = quiet ? -1 : repeat_due();
	if (wait_left > 0) {
		wait_left -= 16;
		if (wait_left < 0)
			wait_left = 0;
		return rep;
	}
	while (sidx < nscript) {
		char *t = script[sidx];

		sidx++;
		if (t[0] == 'w') {
			wait_left = atoi(t + 1);
			if (wait_left > 0)
				return rep;
			continue;
		}
		if (t[0] == 'z') {
			vm_now += atoi(t + 1);
			continue;
		}
		if (t[0] == '+' || t[0] == '-') {
			int k;

			/* FN is held, not pressed: no K_* key, the
			 * switcher's hold watches it (input_fn_held) */
			if (!strcmp(t + 1, "FN")) {
				int down = t[0] == '+';

				if (down != script_fn) {
					edge_count(down ? &fn_presses : &fn_releases);
					if (down)
						note_press_seq(-1);
					script_fn = down;
				}
				continue;
			}
			k = script_key(t + 1);
			if (k < 0 || k >= K_COUNT)
				continue;
			if (quiet && t[0] == '+') {
				sidx--;
				return -1;
			}
			if (t[0] == '-') {
				if (script_held[k])
					edge_count(&released[k]);
				script_held[k] = 0;
				if (rep_key == k)
					rep_key = -1;
				continue;
			}
			if (!script_held[k])
				note_press_seq(k);
			script_held[k] = 1;
			if (k <= K_RIGHT || k == K_L2 || k == K_R2) {
				rep_key = k;
				rep_left = 300;
			}
			press_note(now_ms());	/* the press opens the window */
			return k;
		}
		if (t[0] == 's') {
			script_snapshot(t + 1);
			continue;
		}
		if (t[0] == 'J') {
			/* from here on the main loop waits for each picture
			 * where it takes the decoder's answer, in real time
			 * (X7FE_THUMB_WAIT): the script's own time is the same
			 * on a slow PC. Goes on once no picture was being
			 * decoded for 8 frames */
			static int idle, n;

			setenv("X7FE_THUMB_WAIT", "1", 1);
			if (x7ui__hooks.thumb_job &&
			    x7ui__hooks.thumb_job()) {
				idle = 0;
			} else if (++idle >= 8) {
				idle = n = 0;
				continue;
			}
			if (++n > 500) {
				fprintf(stderr, "FAIL: thumb wait timed out\n");
				exit(1);
			}
			sidx--;		/* asked again in the next frame */
			return rep;
		}
		if (t[0] == 'W') {
			script_world(t + 1);
			continue;
		}
		if (t[0] == 'T' && t[1] == '=') {
			/* T=some_text: a toast with that text ("_" a space),
			 * for the toast's own tests */
			char msg[160];
			size_t i;

			snprintf(msg, sizeof(msg), "%s", t + 2);
			for (i = 0; msg[i]; i++)
				if (msg[i] == '_')
					msg[i] = ' ';
			set_toast(msg);
			continue;
		}
		if (!strcmp(t, "q")) {
			done = 1;
			return -1;
		}
		{
			int k = script_key(t);

			if (k >= 0 && quiet) {
				sidx--;
				return -1;
			}
			if (k >= 0) {
				note_press_seq(k);
				press_note(now_ms());
				return k;
			}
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

void input_open_raw(void)
{
	script_init();
}

/* the test build has the script for buttons; X7FE_NOPAD plays a box
 * without the input permission */
int input_ndev(void)
{
	return getenv("X7FE_NOPAD") ? 0 : 1;
}

int input_held(int k)
{
	return k >= 0 && k < K_COUNT ? script_held[k] : 0;
}

void input_close(void)
{
}

int input_poll(int timeout_ms)
{
	(void)timeout_ms;
	return script_poll(0);
}

/* one step of the script that takes no button: its waits and snapshots */
void input_script_tick(void)
{
	script_poll(1);
}

int input_fn_held(void)
{
	return script_fn;
}

int script_done(void)
{
	return done;
}

/* the in-game side of the script: no devices, one token per call */
static int menu_on;
static int menu_press = -1;

void watch_open(void)
{
	menu_on = 0;
	menu_press = -1;
}

void watch_close(void)
{
	menu_on = 0;
}

int watch_fds(struct pollfd *fds, int max)
{
	(void)fds;
	(void)max;
	return 0;
}

int watch_raw_grab(void)
{
	return menu_on && getenv("X7FE_RAWPAD") != NULL;
}

/* the test build's FN press: "FN<ms>" lets go after that many ms, and is a
 * tap when it is within the window the real code gives (watch_set_tap_ms
 * above: 700 ms, just under the hold when that is shorter) */
static int hl_tap_ms = 700;

void watch_set_tap_ms(int hold_ms)
{
	hl_tap_ms = hold_ms < 700 + 50 ? hold_ms - 50 : 700;
	if (hl_tap_ms < 100)
		hl_tap_ms = 100;
}

void watch_fn_info(int *down, int *other, long long *since_ms, int *code,
		   const char **dev)
{
	*down = *other = *code = 0;
	*since_ms = 0;
	*dev = "";
}

void watch_menu(int on)
{
	menu_on = on;
	menu_press = -1;
}

int watch_read(void)
{
	if (done)
		return 0;
	if (wait_left > 0) {
		wait_left -= 16;
		if (wait_left < 0)
			wait_left = 0;
		return 0;
	}
	if (sidx >= nscript) {
		done = 1;
		return 0;
	}
	{
		const char *t = script[sidx++];

		if (t[0] == 'w')
			wait_left = atoi(t + 1);
		else if (t[0] == 's' || t[0] == '!')
			script_game(t);
		else if (t[0] == 'W')
			script_world(t + 1);
		else if (!strcmp(t, "q"))
			done = 1;
		else if (!strcmp(t, "FN")) {
			press_note(now_ms());
			return 1;
		} else if (!strncmp(t, "FN", 2) && t[2] >= '0' && t[2] <= '9') {
			press_note(now_ms());
			if (atoi(t + 2) <= hl_tap_ms)
				return 1;
		} else {
			int k = script_key(t);

			if (menu_on && k >= 0)
				menu_press = k;
			/* a plain game key is a press whatever the menu:
			 * the device path counts every EV_KEY value 1 */
			if (k >= 0)
				press_note(now_ms());
		}
	}
	return 0;
}

int watch_key(void)
{
	int k = menu_press;

	menu_press = -1;
	return k;
}

int watch_wait_ms(void)
{
	return -1;
}

#endif