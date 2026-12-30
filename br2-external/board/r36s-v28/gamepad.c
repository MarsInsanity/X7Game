// SPDX-License-Identifier: GPL-3.0-or-later
/* R36S_V28: show the physical keys before relying on them for navigation.
 * A stuck pin can show as held at startup but isn't a test press. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "fb.h"
#include "frameclock.h"
#include "gfx.h"

#define MAX_DEV		16
#define POLL_MS		40
#define TICK_MS		200	/* redraw at least this often (clock, RAM) */
#define IDLE_EXIT_MS	60000
#define COMBO_MS	1000	/* START+SELECT held this long: exit */

#define LONG_BITS (8 * sizeof(long))
#define KTEST(bits, n) (((bits)[(n) / LONG_BITS] >> ((n) % LONG_BITS)) & 1)

enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y,
       B_L1, B_R1, B_L2, B_R2, B_START, B_SELECT, B_FN, B_VOLUP, B_VOLDN,
       B_COUNT };

/* the pad's buttons and the label drawn on each; KEY_POWER is not here
 * and no other code is ever handled */
static const struct {
	unsigned int code;
	const char *label;
} btn[B_COUNT] = {
	{ BTN_DPAD_UP,		"U" },
	{ BTN_DPAD_DOWN,	"D" },
	{ BTN_DPAD_LEFT,	"L" },
	{ BTN_DPAD_RIGHT,	"R" },
	{ BTN_EAST,		"A" },	/* east is A, south is B */
	{ BTN_SOUTH,		"B" },
	{ BTN_NORTH,		"X" },
	{ BTN_WEST,		"Y" },
	{ BTN_TL,		"L1" },
	{ BTN_TR,		"R1" },
	{ BTN_TL2,		"L2" },
	{ BTN_TR2,		"R2" },
	{ BTN_START,		"START" },
	{ BTN_SELECT,		"SELECT" },
	{ BTN_MODE,		"FN" },
	{ KEY_VOLUMEUP,		"VOL+" },
	{ KEY_VOLUMEDOWN,	"VOL-" },
};

/* where each button is drawn: SH_RECT x, y, w, h; SH_CIRC x, y = centre,
 * w = radius. Laid out so nothing overlaps at 640x480. */
enum { SH_RECT, SH_CIRC };
static const struct { unsigned char shape; short x, y, w, h; } geo[B_COUNT] = {
	[B_UP]		= { SH_RECT,  83, 171, 38, 38 },
	[B_DOWN]	= { SH_RECT,  83, 255, 38, 38 },
	[B_LEFT]	= { SH_RECT,  41, 213, 38, 38 },
	[B_RIGHT]	= { SH_RECT, 125, 213, 38, 38 },
	[B_A]		= { SH_CIRC, 368, 232, 21, 0 },	/* east */
	[B_B]		= { SH_CIRC, 322, 278, 21, 0 },	/* south */
	[B_X]		= { SH_CIRC, 322, 186, 21, 0 },	/* north */
	[B_Y]		= { SH_CIRC, 276, 232, 21, 0 },	/* west */
	[B_L1]		= { SH_RECT,  52,  58, 76, 28 },
	[B_R1]		= { SH_RECT, 308,  58, 76, 28 },
	[B_L2]		= { SH_RECT,  52,  94, 76, 22 },
	[B_R2]		= { SH_RECT, 308,  94, 76, 22 },
	[B_FN]		= { SH_RECT, 182, 196, 68, 26 },
	[B_SELECT]	= { SH_RECT, 182, 230, 68, 26 },
	[B_START]	= { SH_RECT, 182, 264, 68, 26 },
	[B_VOLUP]	= { SH_RECT, 316, 344, 56, 26 },
	[B_VOLDN]	= { SH_RECT,  44, 344, 56, 26 },
};

/* colours, RGB565 */
#define C_BG		RGB(0x0E, 0x10, 0x16)
#define C_PANEL		RGB(0x1A, 0x1E, 0x28)
#define C_PANEL_E	RGB(0x33, 0x3A, 0x48)
#define C_BODY		RGB(0x24, 0x2A, 0x36)
#define C_BODY_E	RGB(0x46, 0x50, 0x62)
#define C_GRIP		RGB(0x1E, 0x23, 0x2E)
#define C_IDLE		RGB(0x26, 0x2B, 0x35)
#define C_IDLE_E	RGB(0x66, 0x74, 0x8B)
#define C_IDLE_T	RGB(0xDA, 0xDE, 0xE8)
#define C_TEST		RGB(0x4A, 0x38, 0x10)
#define C_TEST_E	RGB(0xFF, 0xB0, 0x20)
#define C_TEST_T	RGB(0xFF, 0xC8, 0x50)
#define C_HELD		RGB(0x2E, 0xE0, 0x5E)
#define C_HELD_E	RGB(0xD8, 0xFF, 0xE0)
#define C_HELD_T	RGB(0x06, 0x2A, 0x12)
#define C_WHITE		RGB(0xF2, 0xF4, 0xF8)
#define C_GREY		RGB(0xBB, 0xC4, 0xD8)
#define C_AMBER		RGB(0xFF, 0xB0, 0x20)
#define C_BAR		RGB(0x2A, 0x30, 0x3C)

static unsigned char held[B_COUNT], tested[B_COUNT];
static struct {
	int fd, dropped;
	unsigned char held[B_COUNT];
} device[MAX_DEV];
static int n_fd, dirty;
static int last_btn = -1, last_down;
static int max_sim;			/* most buttons held at once */
static long long last_activity, combo_since;

static int btn_index(unsigned int code)
{
	int i;

	for (i = 0; i < B_COUNT; i++)
		if (btn[i].code == code)
			return i;
	return -1;
}

/* held[] = OR of every open device's state */
static void recompute(void)
{
	int f, i, n = 0;

	memset(held, 0, sizeof(held));
	for (f = 0; f < n_fd; f++)
		for (i = 0; i < B_COUNT; i++)
			if (device[f].held[i])
				held[i] = 1;
	for (i = 0; i < B_COUNT; i++)
		n += held[i];
	if (n > max_sim)
		max_sim = n;
	if (!held[B_START] || !held[B_SELECT])
		combo_since = 0;
	dirty = 1;
}

/* the device's current key state (the held state at open, stuck pins
 * included; after SYN_DROPPED, where the dropped events are unknown) */
static void sync_fd(int fi)
{
	unsigned long keys[(KEY_MAX + LONG_BITS) / LONG_BITS];
	int i;

	memset(device[fi].held, 0, sizeof(device[fi].held));
	memset(keys, 0, sizeof(keys));
	if (ioctl(device[fi].fd, EVIOCGKEY(sizeof(keys)), keys) < 0)
		return;		/* not an evdev node: nothing held */
	for (i = 0; i < B_COUNT; i++)
		device[fi].held[i] = KTEST(keys, btn[i].code);
}

/* Both devices are built in. The diagnostic has no USB or hotplug. */
static void scan(void)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;

	if (d) {
		while ((e = readdir(d))) {
			char path[288];
			int fd;

			if (strncmp(e->d_name, "event", 5) || n_fd >= MAX_DEV)
				continue;
			snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
			fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
			if (fd < 0)
				continue;
			device[n_fd].fd = fd;
			device[n_fd].dropped = 0;
			sync_fd(n_fd);
			n_fd++;
		}
		closedir(d);
	}
	recompute();
}

static void handle(int fi, const struct input_event *ev)
{
	int i;

	if (ev->type == EV_SYN && ev->code == SYN_DROPPED) {
		device[fi].dropped = 1;
		combo_since = 0;
		memset(device[fi].held, 0, sizeof(device[fi].held));
		recompute();
		return;
	}
	if (device[fi].dropped) {
		if (ev->type == EV_SYN && ev->code == SYN_REPORT) {
			device[fi].dropped = 0;
			sync_fd(fi);
			recompute();
		}
		return;
	}
	if (ev->type != EV_KEY)
		return;
	i = btn_index(ev->code);
	if (i < 0 || (ev->value != 0 && ev->value != 1) ||
	    device[fi].held[i] == ev->value)
		return;
	last_activity = now_ms();
	if (ev->value)
		tested[i] = 1;		/* tested needs a real press event */
	device[fi].held[i] = ev->value;
	recompute();
	last_btn = i;
	last_down = ev->value != 0;
}

/* wait up to wait ms for events and take them in */
static void pump(int wait)
{
	struct pollfd fds[MAX_DEV];
	int i;

	for (i = 0; i < n_fd; i++) {
		fds[i].fd = device[i].fd;
		fds[i].events = POLLIN;
	}
	if (poll(fds, n_fd, wait) <= 0)
		return;
	for (i = 0; i < n_fd; i++) {
		struct input_event ev[32];
		ssize_t r;
		int k;

		if (!fds[i].revents)
			continue;
		r = read(device[i].fd, ev, sizeof(ev));
		if (r <= 0) {
			if (r < 0 && (errno == EAGAIN || errno == EINTR))
				continue;
			close(device[i].fd);
			device[i] = device[--n_fd];
			recompute();
			break;
		}
		for (k = 0; k < (int)(r / (ssize_t)sizeof(ev[0])); k++)
			handle(i, &ev[k]);
	}
}

/* MemAvailable from /proc/meminfo, kB (-1: unreadable) */
static long memavail_kb(void)
{
	FILE *f = fopen("/proc/meminfo", "r");
	char line[160];
	long kb = -1;

	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f))
		if (sscanf(line, "MemAvailable: %ld kB", &kb) == 1)
			break;
	fclose(f);
	return kb;
}

static void draw_btn(int i)
{
	uint16_t fill, edge, ink;
	int size;

	if (held[i]) {
		fill = C_HELD; edge = C_HELD_E; ink = C_HELD_T;
	} else if (tested[i]) {
		fill = C_TEST; edge = C_TEST_E; ink = C_TEST_T;
	} else {
		fill = C_IDLE; edge = C_IDLE_E; ink = C_IDLE_T;
	}
	size = geo[i].shape == SH_CIRC || geo[i].w == 38 ? 20 : 15;
	if (geo[i].shape == SH_RECT) {
		gfx_round_rect(geo[i].x, geo[i].y, geo[i].w, geo[i].h, 6, edge);
		gfx_round_rect(geo[i].x + 2, geo[i].y + 2, geo[i].w - 4,
			       geo[i].h - 4, 5, fill);
		gfx_text_center(geo[i].x + geo[i].w / 2,
				geo[i].y + (geo[i].h - size) / 2, size, ink,
				btn[i].label);
	} else {
		gfx_circle(geo[i].x, geo[i].y, geo[i].w, edge);
		gfx_circle(geo[i].x, geo[i].y, geo[i].w - 2, fill);
		gfx_text_center(geo[i].x, geo[i].y - size / 2, size, ink,
				btn[i].label);
	}
}

static void draw(long long now, long long start, long long combo_ms)
{
	char buf[96];
	long kb;
	int held_n = 0, test_n = 0, i, idle_left, w;

	for (i = 0; i < B_COUNT; i++) {
		held_n += held[i];
		test_n += tested[i];
	}
	idle_left = (int)(IDLE_EXIT_MS - (now - last_activity));
	if (idle_left < 0)
		idle_left = 0;
	kb = memavail_kb();

	gfx_fill(0, 0, 640, 480, C_BG);

	/* The colour order and running clock help diagnose a tinted or frozen LCD. */
	gfx_text(16, 12, 24, C_WHITE, "GAMEPAD TESTER");
	gfx_text(16, 39, 15, C_GREY, "X7 Game  /  R36S_V28  /  Test 02B");
	snprintf(buf, sizeof(buf), "LIVE   %lld s", (now - start) / 1000);
	gfx_text_right(624, 12, 20, C_WHITE, buf);
	if (kb >= 0)
		snprintf(buf, sizeof(buf), "RAM available %.1f MiB", kb / 1024.0);
	else
		snprintf(buf, sizeof(buf), "RAM unavailable");
	gfx_text_right(624, 39, 15, C_GREY, buf);

	/* the controller's body */
	gfx_round_rect(14, 62, 404, 386, 38, C_BODY_E);
	gfx_round_rect(16, 64, 400, 382, 36, C_BODY);
	gfx_text_center(216, 348, 15, C_GREY, "Buttons only");
	gfx_round_rect(44, 396, 104, 28, 6, RGB(255, 0, 0));
	gfx_round_rect(164, 396, 104, 28, 6, RGB(0, 255, 0));
	gfx_round_rect(284, 396, 104, 28, 6, RGB(0, 0, 255));
	gfx_round_rect(87, 217, 30, 30, 6, C_BODY_E);	/* D-pad centre */
	gfx_round_rect(89, 219, 26, 26, 5, C_GRIP);

	for (i = 0; i < B_COUNT; i++)
		draw_btn(i);

	/* the status panel */
	gfx_round_rect(430, 62, 196, 386, 14, C_PANEL_E);
	gfx_round_rect(432, 64, 192, 382, 12, C_PANEL);

	gfx_text(448, 78, 15, C_GREY, "DEVICES");
	snprintf(buf, sizeof(buf), "%d", n_fd);
	gfx_text(448, 96, 20, n_fd ? C_WHITE : C_AMBER, n_fd ? buf : "NONE");

	gfx_text(448, 130, 15, C_GREY, "HELD NOW");
	snprintf(buf, sizeof(buf), "max %d", max_sim);
	gfx_text_right(608, 130, 15, C_GREY, buf);
	snprintf(buf, sizeof(buf), "%d", held_n);
	gfx_text(448, 150, 28, held_n ? C_HELD : C_GREY, buf);

	gfx_text(448, 190, 15, C_GREY, "TESTED");
	snprintf(buf, sizeof(buf), "%d/%d", test_n, B_COUNT);
	gfx_text(448, 208, 28, test_n == B_COUNT ? C_HELD : C_TEST_T, buf);
	gfx_round_rect(448, 246, 160, 8, 3, C_BAR);
	w = test_n * 160 / B_COUNT;
	if (w > 0)
		gfx_round_rect(448, 246, w, 8, 3,
			       test_n == B_COUNT ? C_HELD : C_TEST_E);

	gfx_text(448, 264, 15, C_GREY, "LAST EVENT");
	if (last_btn >= 0) {
		gfx_text(448, 286, 18, C_WHITE, btn[last_btn].label);
		snprintf(buf, sizeof(buf), "code 0x%x %s", btn[last_btn].code,
			 last_down ? "down" : "up");
		gfx_text(448, 306, 15, C_GREY, buf);
	} else {
		gfx_text(448, 286, 18, C_GREY, "-");
		gfx_text(448, 306, 15, C_GREY, "No events yet");
	}

	gfx_text(448, 335, 15, C_GREY, "IDLE EXIT IN");
	snprintf(buf, sizeof(buf), "%d s", (idle_left + 999) / 1000);
	gfx_text_right(608, 335, 15, idle_left < 10000 ? C_AMBER : C_WHITE, buf);
	gfx_round_rect(448, 357, 160, 4, 2, C_BAR);
	w = idle_left * 160 / IDLE_EXIT_MS;
	if (w > 0)
		gfx_round_rect(448, 357, w, 4, 2, C_TEST_E);

	/* legend: what each button colour means */
	gfx_round_rect(448, 378, 12, 12, 3, C_HELD);
	gfx_text(468, 377, 15, C_GREY, "Held now");
	gfx_round_rect(448, 400, 12, 12, 3, C_TEST_E);
	gfx_text(468, 399, 15, C_GREY, "Press seen");
	gfx_round_rect(448, 422, 12, 12, 3, C_IDLE_E);
	gfx_text(468, 421, 15, C_GREY, "Not tested");

	/* the exit hint, and the hold's progress while START+SELECT are down */
	gfx_text_center(320, 453, 16, C_AMBER, "Hold START + SELECT for 1 second to exit");
	if (combo_ms > 0) {
		w = (int)(combo_ms * 160 / COMBO_MS);
		if (w > 160)
			w = 160;
		gfx_round_rect(240, 472, 160, 5, 2, C_BAR);
		if (w > 0)
			gfx_round_rect(240, 472, w, 5, 2, C_HELD);
	}

	fb_present(gfx_hi[0], 0, 480);
}

void v28_gamepad_test(void)
{
	int cx0, cy0, cx1, cy1;
	long long start, next_tick = 0;

	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	gfx_set_clip(0, 0, 640, 480);

	memset(tested, 0, sizeof(tested));
	max_sim = 0;
	combo_since = 0;
	last_btn = -1;
	scan();
	start = last_activity = now_ms();

	for (;;) {
		long long t;
		long long combo_ms = 0;

		pump(dirty ? 0 : POLL_MS);
		t = now_ms();
		if (tested[B_START] && tested[B_SELECT] && held[B_START] && held[B_SELECT]) {
			if (!combo_since)
				combo_since = t;
			else if (t - combo_since >= COMBO_MS)
				break;
			combo_ms = t - combo_since;
		} else {
			combo_since = 0;
		}
		if (t - last_activity >= IDLE_EXIT_MS)
			break;
		if (dirty || t >= next_tick) {
			draw(t, start, combo_ms);
			dirty = 0;
			next_tick = t + TICK_MS;
		}
	}

	while (n_fd > 0)
		close(device[--n_fd].fd);
	gfx_set_clip(cx0, cy0, cx1, cy1);
}
