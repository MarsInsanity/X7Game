// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * apitest - libx7ui's C API, function by function, through x7ui.h alone
 * (the way an app uses it), in the test build. One case per run, named by
 * the first argument; what it saw is printed as "key=value" lines on
 * stdout, which run-tests.sh compares. Cases drive the buttons with
 * X7FE_SCRIPT like the other tests.
 */
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "x7ui.h"

static long long mono_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static volatile long long sig_at;

static void on_term(int sig)
{
	(void)sig;
	sig_at = mono_ms();	/* (clock_gettime is async-signal-safe) */
	x7ui_stop();
}

/* a real SIGTERM while the app waits for a button for ever: x7ui_key(-1)
 * must come back at once (the FN menu's Exit App is exactly this) */
static int c_keystop(void)
{
	long long back;
	int k;

	signal(SIGTERM, on_term);
	printf("ready\n");
	fflush(stdout);
	k = x7ui_key(-1);
	back = mono_ms();
	printf("key=%d\nstopped=%d\nlate_ms=%lld\n", k, x7ui_stopped(),
	       sig_at ? back - sig_at : -1);
	return 0;
}

/* the app's screen A, a toast over it, and A again: on the canvas, on the
 * screen, and for the next present. The screen is left as the app had it
 * (no x7ui_close) so that the test can read it from the fake framebuffer. */
static int c_toastscreen(void)
{
	uint16_t *cv = x7ui_canvas();
	int x, y;

	for (y = 0; y < 480; y++)
		for (x = 0; x < 640; x++)
			cv[y * 640 + x] = 0x07E0;
	x7ui_present();
	if (x7ui_toast("A toast over the app's screen", 300, 0))
		return 1;
	printf("canvas=%04x\n", cv[100 * 640 + 100]);
	x7ui_present();
	fflush(stdout);
	_exit(0);
}

/* a toast without wait takes none of the app's buttons */
static int c_toastkeys(void)
{
	int r = x7ui_toast("Saved", 300, 0);
	int k = x7ui_key(-1);

	printf("toast=%d\nkey=%s\n", r, k < 0 ? "none" : x7ui_key_name(k));
	return 0;
}

/* drawing, a dialog and the rest before x7ui_open() and after x7ui_close():
 * nothing to draw on, nothing to crash on */
static int c_closed(void)
{
	static const char *const l[] = { "A" }, *const n[] = { "OK" };
	char buf[8] = "x";
	int v = 1, ch = 0, w = 100;

	x7ui_fill(0, 0, 640, 480, 0);
	x7ui_round_rect(10, 10, 100, 100, 8, 1);
	x7ui_text(10, 10, 16, 1, "text");
	x7ui_text_center(100, 10, 16, 1, "text");
	x7ui_hints(l, n, 1);
	x7ui_present();
	x7ui_progress("t", "x", 1, 2);
	printf("canvas=%s\n", x7ui_canvas() ? "set" : "null");
	printf("width=%d\n", x7ui_text_width(16, "text"));
	printf("msgbox=%d\n", x7ui_msgbox("t", "x", NULL));
	printf("yesno=%d\n", x7ui_yesno("t", "x", NULL, NULL, 0));
	printf("menu=%d\n", x7ui_menu("t", l, 1, &ch));
	printf("input=%d\n", x7ui_input("t", NULL, buf, sizeof(buf), 0, 0, 0));
	printf("slider=%d\n", x7ui_slider("t", "l", 0, 10, 1, &v));
	printf("toast=%d\n", x7ui_toast("x", 100, 0));
	printf("text_view=%d\n", x7ui_text_view("t", "x"));
	printf("pill=%d\n", x7ui_pill_tick(&w));
	printf("pill_null=%d\n", x7ui_pill_tick(NULL));
	printf("key=%d\n", x7ui_key(0));
	return 0;
}

static int c_closed_wrap(void)
{
	/* before open, then open, then close, then again */
	c_closed();
	if (x7ui_open())
		return 1;
	x7ui_close();
	printf("-- after close\n");
	c_closed();
	return 0;
}

/* the canvas starts as the page that was on the screen */
static int c_seed(void)
{
	uint16_t *cv = x7ui_canvas();

	printf("seed=%04x %04x\n", cv[0], cv[479 * 640 + 639]);
	return 0;
}

struct acase {
	const char *name;
	int (*fn)(void);
	int needs_open;
};

static const struct acase cases[] = {
	{ "keystop", c_keystop, 1 },
	{ "toastscreen", c_toastscreen, 1 },
	{ "toastkeys", c_toastkeys, 1 },
	{ "closed", c_closed_wrap, 0 },
	{ "seed", c_seed, 1 },
};

int main(int argc, char **argv)
{
	unsigned i;
	int r;

	if (argc < 2)
		return 2;
	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		if (strcmp(argv[1], cases[i].name))
			continue;
		if (cases[i].needs_open && x7ui_open()) {
			fprintf(stderr, "apitest: %s\n", x7ui_error());
			return X7UI_ERROR;
		}
		r = cases[i].fn();
		if (cases[i].needs_open)
			x7ui_close();
		return r;
	}
	fprintf(stderr, "apitest: no case %s\n", argv[1]);
	return 2;
}
