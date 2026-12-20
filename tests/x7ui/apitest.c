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

/* the arguments after the case's name */
static char **args;
static int nargs;

static const char *arg(int i)
{
	return i < nargs ? args[i] : "";
}

/* x7ui_area: every argument fault, a buffer that is too small, the grants */
static int c_area(void)
{
	char r[64], tiny[8] = "";
	int w = 7;

	setenv("X7_APP_AREAS", "games:ro,saves:rw", 1);
	setenv("X7_APP_ID", "demo", 1);
	printf("no_root=%d\n", x7ui_area("games", NULL, 64, &w));
	printf("n0=%d\n", x7ui_area("games", r, 0, &w));
	printf("no_area=%d\n", x7ui_area(NULL, r, sizeof(r), &w));
	printf("empty_area=%d\n", x7ui_area("", r, sizeof(r), &w));
	printf("w_after_errors=%d\n", w);
	printf("games=%d", x7ui_area("games", r, sizeof(r), &w));
	printf(" %s w=%d\n", r, w);
	printf("saves=%d", x7ui_area("saves", r, sizeof(r), &w));
	printf(" %s w=%d\n", r, w);
	w = 7;
	printf("games_tiny=%d w=%d\n", x7ui_area("games", tiny, sizeof(tiny), &w), w);
	printf("appdata_tiny=%d w=%d\n", x7ui_area("appdata", tiny, sizeof(tiny), &w), w);
	printf("appdata=%d", x7ui_area("appdata", r, sizeof(r), NULL));
	printf(" %s\n", r);
	printf("appdata_w=%d", x7ui_area("appdata", r, sizeof(r), &w));
	printf(" w=%d\n", w);
	w = 7;
	printf("music=%d w=%d\n", x7ui_area("music", r, sizeof(r), &w), w);
	printf("bogus=%d\n", x7ui_area("bogus", r, sizeof(r), &w));
	return 0;
}

/* x7ui_pick ROOT START OUTN ("-": NULL start): what it answered, and the path */
static int c_pick(void)
{
	char out[256] = "unset";
	size_t n = (size_t)atoi(arg(2));
	int r = x7ui_pick("Pick", arg(0), strcmp(arg(1), "-") ? arg(1) : NULL,
			  NULL, 0, out, n && n < sizeof(out) ? n : sizeof(out));

	printf("rc=%d\nout=%s\n", r, out);
	return 0;
}

/* x7ui_input MIN MAX SIZE TEXT FLAGS */
static int c_input(void)
{
	size_t size = (size_t)atoi(arg(2));
	char *text = calloc(size ? size : 1, 1);
	int r;

	if (!text)
		return 1;
	snprintf(text, size, "%s", arg(3));
	r = x7ui_input("In", NULL, text, size, atoi(arg(0)), atoi(arg(1)),
		       atoi(arg(4)));
	printf("rc=%d\ntext=%s\n", r, text);
	free(text);
	return 0;
}

/* x7ui_slider MIN MAX STEP VALUE */
static int c_slider(void)
{
	int v = atoi(arg(3));
	int r = x7ui_slider("Sl", "Value", atoi(arg(0)), atoi(arg(1)),
			    atoi(arg(2)), &v);

	printf("rc=%d\nvalue=%d\n", r, v);
	return 0;
}

/* a text of 30 lines: only 12 are drawn, centred, with the line under */
static int c_waitlong(void)
{
	char text[1024] = "";
	int i, got = -2, r;

	for (i = 1; i <= 30; i++)
		snprintf(text + strlen(text), sizeof(text) - strlen(text),
			 "line %d\n", i);
	r = x7ui_wait(text, -1, 0, &got);
	printf("rc=%d\n", r);
	return 0;
}

/* a stop (a SIGTERM) is not a B: progress_cancelled() says 0 */
static int c_progstop(void)
{
	signal(SIGTERM, on_term);
	x7ui_progress("Work", "text", 5, 10);
	raise(SIGTERM);
	printf("cancelled=%d\nstopped=%d\n", x7ui_progress_cancelled(),
	       x7ui_stopped());
	return 0;
}

/* a title of 150 words: the buttons are still on the screen */
static int c_longtitle(void)
{
	char t[2048] = "";
	int i, r;

	for (i = 0; i < 150; i++)
		strcat(t, "Wordy title ");
	r = x7ui_msgbox(t, "Message", NULL);
	printf("rc=%d\n", r);
	return 0;
}

struct acase {	const char *name;
	int (*fn)(void);
	int needs_open;
};

static const struct acase cases[] = {
	{ "keystop", c_keystop, 1 },
	{ "toastscreen", c_toastscreen, 1 },
	{ "toastkeys", c_toastkeys, 1 },
	{ "closed", c_closed_wrap, 0 },
	{ "seed", c_seed, 1 },
	{ "area", c_area, 0 },
	{ "pick", c_pick, 1 },
	{ "input", c_input, 1 },
	{ "slider", c_slider, 1 },
	{ "waitlong", c_waitlong, 1 },
	{ "progstop", c_progstop, 1 },
	{ "longtitle", c_longtitle, 1 },
};

int main(int argc, char **argv)
{
	unsigned i;
	int r;

	if (argc < 2)
		return 2;
	args = argv + 2;
	nargs = argc - 2;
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
