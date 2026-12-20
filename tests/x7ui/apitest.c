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

/* ---- the fake world's files, read as the library sees them */
static const char *rootdir(void)
{
	const char *r = getenv("X7FE_ROOT");

	return r ? r : "";
}

/* the first line of a file of the fake world ("-" when it is not there) */
static const char *rd(const char *path)
{
	static char buf[4][128];
	static int n;
	char full[600];
	char *b = buf[n++ & 3];
	FILE *f;

	snprintf(full, sizeof(full), "%s%s", rootdir(), path);
	f = fopen(full, "r");
	if (!f || !fgets(b, 128, f)) {
		if (f)
			fclose(f);
		return "-";
	}
	fclose(f);
	b[strcspn(b, "\n")] = 0;
	return b;
}

/* a pixel of the fake screen's first page */
static int fbpix(int x, int y)
{
	char full[600];
	unsigned char b[2];
	FILE *f;
	int n;

	snprintf(full, sizeof(full), "%s/dev/fb0", rootdir());
	f = fopen(full, "rb");
	if (!f)
		return -1;
	fseek(f, ((long)y * 640 + x) * 2, SEEK_SET);
	n = (int)fread(b, 1, 2, f);
	fclose(f);
	return n == 2 ? b[0] | b[1] << 8 : -1;
}

#define SCALE "/sys/bus/platform/devices/1883a000.framebuffer/scale"

/* the hardware scaler is switched off while the app's screen is up and put
 * back by x7ui_close() */
static int c_scale(void)
{
	printf("before=%s\n", rd(SCALE));
	if (x7ui_open()) {
		printf("open failed: %s\n", x7ui_error());
		return 0;
	}
	printf("opened=%s\n", rd(SCALE));
	x7ui_present();
	printf("shown=%s\n", rd(SCALE));
	x7ui_close();
	printf("closed=%s\n", rd(SCALE));
	return 0;
}

/* ... and by x7ui_crash_restore() when the app dies with the screen up
 * (nothing else runs then) */
static int c_crash(void)
{
	if (x7ui_open())
		return 1;
	x7ui_present();
	printf("shown=%s\n", rd(SCALE));
	x7ui_crash_restore();
	printf("restored=%s\n", rd(SCALE));
	x7ui_crash_restore();
	printf("again=%s\n", rd(SCALE));
	x7ui_close();
	printf("closed=%s\n", rd(SCALE));
	return 0;
}

/* a scaler setting that cannot be read, or no pad: nothing is drawn, the
 * open fails and says why */
static int c_open(void)
{
	int r = x7ui_open();

	printf("open=%d\nerror=%s\n", r, x7ui_error());
	if (!r)
		x7ui_close();
	printf("key_after=%d\n", x7ui_key(0));
	return 0;
}

/* open, close, open again, close twice; open twice */
static int c_reopen(void)
{
	int k;

	x7ui_close();			/* never opened: nothing */
	printf("open1=%d\n", x7ui_open());
	printf("open1b=%d\n", x7ui_open());
	x7ui_close();
	x7ui_close();
	printf("open2=%d\n", x7ui_open());
	printf("msgbox=%d\n", x7ui_msgbox("Again", "Second time", NULL));
	k = fbpix(0, 0);
	x7ui_close();
	printf("screen_back=%d\n", fbpix(0, 0) == 0xf800 && k != 0xf800);
	return 0;
}

/* the buttons' names, both ways */
static int c_keys(void)
{
	int k, bad = 0;

	for (k = 0; k < X7UI_NKEYS; k++) {
		const char *n = x7ui_key_name(k);

		if (!n || x7ui_key_of(n) != k)
			bad++;
	}
	printf("names_roundtrip_bad=%d\n", bad);
	printf("names=%s %s %s %s %s\n", x7ui_key_name(X7UI_UP),
	       x7ui_key_name(X7UI_A), x7ui_key_name(X7UI_L1),
	       x7ui_key_name(X7UI_START), x7ui_key_name(X7UI_SELECT));
	printf("of=%d %d %d %d\n", x7ui_key_of("a"), x7ui_key_of("Start"),
	       x7ui_key_of("select"), x7ui_key_of("FN"));
	printf("none=%d %d %d\n", x7ui_key_of(""), x7ui_key_of(NULL),
	       x7ui_key_of("A "));
	printf("out_of_range=%s %s\n", x7ui_key_name(-1) ? "name" : "NULL",
	       x7ui_key_name(X7UI_NKEYS) ? "name" : "NULL");
	return 0;
}

/* language, theme, direction and colours, as the environment says */
static int c_look(void)
{
	const char *no = "No such text in any table";

	printf("lang=%s dark=%d rtl=%d\n", x7ui_lang(), x7ui_dark(),
	       x7ui_rtl());
	printf("tr_same=%d\n", !strcmp(x7ui_tr(no), no));
	printf("tr_null=%s\n", x7ui_tr(NULL) ? "text" : "NULL");
	printf("cancel=%s\n", x7ui_tr("Cancel"));
	printf("bg=%04x ink=%04x fill=%04x panel=%04x\n",
	       x7ui_color(X7UI_C_BG), x7ui_color(X7UI_C_INK),
	       x7ui_color(X7UI_C_FILL), x7ui_color(X7UI_C_PANEL));
	printf("color_bad=%04x %04x\n", x7ui_color(-1), x7ui_color(99));
	return 0;
}

/* drawing at the edges and far outside: clipped, nothing outside the
 * canvas is touched (ASan watches), the pixels inside are as asked */
static int c_draw(void)
{
	uint16_t *cv = x7ui_canvas();
	char big[4096];
	int x, y, n = 0, w;
	static const char *const l[] = { "A", "B", "X", "Y", "START", "SELECT" };
	static const char *const nm[] = { "OK", "BACK", "MORE", "LESS", "GO",
					  "MARK" };

	x7ui_fill(0, 0, 640, 480, 0x0000);
	x7ui_fill(-5, -5, 10, 10, 0xf800);
	x7ui_fill(635, 475, 50, 50, 0x07e0);
	x7ui_fill(100, 100, 0, 10, 0x001f);
	x7ui_fill(100, 100, -3, 10, 0x001f);
	x7ui_fill(1000000, 1000000, 5, 5, 0x001f);
	x7ui_fill(-1000000, 0, 2000000, 1, 0xffff);
	x7ui_fill(2147483000, 0, 2147483000, 5, 0x001f);	/* x + w overflows */
	x7ui_round_rect(300, 200, 40, 40, 100, 0xf81f);	/* r above half */
	x7ui_round_rect(300, 300, 40, 40, -4, 0xf81f);
	x7ui_round_rect(-10, 300, 30, 30, 8, 0x07ff);
	x7ui_round_rect(620, 300, 30, 30, 8, 0x07ff);
	x7ui_round_rect(2147483000, 5, 2147483000, 5, 3, 0x07ff);
	x7ui_round_rect(5, 5, 20, 20, 2147483000, 0x07ff);
	printf("fill_corner=%04x %04x %04x\n", cv[0], cv[4 * 640 + 4],
	       cv[5 * 640 + 5]);
	printf("fill_far=%04x %04x\n", cv[479 * 640 + 639], cv[475 * 640 + 635]);
	printf("zero_width=%04x\n", cv[100 * 640 + 100]);
	printf("round=%04x\n", cv[220 * 640 + 320]);
	printf("round_edges=%04x %04x\n", cv[315 * 640 + 0], cv[315 * 640 + 639]);
	/* text */
	memset(big, 'W', sizeof(big) - 1);
	big[sizeof(big) - 1] = 0;
	x7ui_text(-50, 10, 16, 0xffff, "Clipped at the left");
	x7ui_text(600, 10, 16, 0xffff, "Clipped at the right");
	x7ui_text(10, -8, 16, 0xffff, "Clipped at the top");
	x7ui_text(10, 470, 16, 0xffff, "Clipped at the bottom");
	x7ui_text(10, 100, 13, 0xffff, "an odd size");
	x7ui_text(10, 100, 0, 0xffff, "size 0");
	x7ui_text(10, 100, -1, 0xffff, "size -1");
	x7ui_text(10, 120, 16, 0xffff, "");
	x7ui_text(10, 140, 16, 0xffff, big);
	x7ui_text_center(320, 160, 24, 0xffff, "centred \xe2\x82\xac \xc3\xa9");
	x7ui_text_center(0, 160, 24, 0xffff, "centred at the edge");
	x7ui_text_center(640, 160, 24, 0xffff, big);
	x7ui_text(10, 200, 16, 0xffff, "bad utf8: \xff\xc3 and a cut \xe2\x82");
	x7ui_text(INT_MAX, INT_MAX, 16, 0xffff, "far");
	x7ui_text(INT_MIN, INT_MIN, 16, 0xffff, "far");
	x7ui_text_center(INT_MAX, 10, 16, 0xffff, "far");
	x7ui_text_center(INT_MIN, 10, 16, 0xffff, "far");
	for (y = 150; y < 190; y++)
		for (x = 0; x < 640; x++)
			n += cv[y * 640 + x] != 0;
	printf("text_drawn=%d\n", n > 100);
	printf("width_empty=%d\n", x7ui_text_width(16, ""));
	w = x7ui_text_width(16, "iiii");
	printf("width_grows=%d\n", x7ui_text_width(16, "iiiiiiii") > w && w > 0);
	printf("width_size=%d\n", x7ui_text_width(24, "Hello") >
	       x7ui_text_width(12, "Hello"));
	printf("width_big=%d\n", x7ui_text_width(16, big) > 640);
	x7ui_hints(l, nm, 6);
	x7ui_hints(l, nm, 0);
	x7ui_hints(l, nm, 1);
	x7ui_hints(NULL, NULL, 3);
	x7ui_present();
	printf("screen=%04x %04x\n", fbpix(0, 0), fbpix(639, 479));
	printf("canvas_kept=%d\n", x7ui_canvas() == cv);
	return 0;
}

/* x7ui_list: one choice, many, none; B */
static int c_list(void)
{
	struct x7ui_item it[3] = {
		{ "One", "the first", "1", 0 }, { "Two", NULL, NULL, 0 },
		{ "Three", NULL, "3", 1 },
	};
	int ch = -1, r;

	r = x7ui_list("Single", it, 3, 0, &ch);
	printf("single=%d chosen=%d\n", r, ch);
	ch = -1;
	r = x7ui_list("Multi", it, 3, 1, &ch);
	printf("multi=%d on=%d%d%d\n", r, it[0].on, it[1].on, it[2].on);
	ch = -1;
	r = x7ui_list("None", it, 0, 0, &ch);
	printf("empty=%d chosen=%d\n", r, ch);
	r = x7ui_list("Null", NULL, 3, 0, &ch);
	printf("null=%d\n", r);
	r = x7ui_list("Back", it, 3, 0, &ch);
	printf("back=%d\n", r);
	return 0;
}

/* x7ui_image PATH */
static int c_image(void)
{
	printf("image=%d\n", x7ui_image("Pic", arg(0)));
	printf("null=%d\n", x7ui_image("Pic", NULL));
	return 0;
}

/* after x7ui_stop() every dialog ends with STOPPED, at once */
static int c_stopall(void)
{
	char t[8] = "";
	int v = 5, ch = 0, got = 0;
	struct x7ui_item it[1] = { { "One", NULL, NULL, 0 } };
	char out[64];
	const char *const m[] = { "a", "b" };

	x7ui_stop();
	printf("stopped=%d\n", x7ui_stopped());
	printf("key=%d\n", x7ui_key(-1));
	printf("msgbox=%d\n", x7ui_msgbox("t", "x", NULL));
	printf("yesno=%d\n", x7ui_yesno("t", "x", NULL, NULL, 0));
	printf("menu=%d\n", x7ui_menu("t", m, 2, &ch));
	printf("list=%d\n", x7ui_list("t", it, 1, 0, &ch));
	printf("input=%d\n", x7ui_input("t", NULL, t, sizeof(t), 0, 0, 0));
	printf("slider=%d\n", x7ui_slider("t", "l", 0, 10, 1, &v));
	printf("pick=%d\n", x7ui_pick("t", "/share/roms", NULL, NULL, 0, out,
				      sizeof(out)));
	printf("toast=%d\n", x7ui_toast("x", 100, 0));
	printf("toast_wait=%d\n", x7ui_toast("x", 100, 1));
	printf("text_view=%d\n", x7ui_text_view("t", "x"));
	printf("image=%d\n", x7ui_image("t", arg(0)));
	printf("wait=%d\n", x7ui_wait("x", -1, 0, &got));
	printf("progress_cancelled=%d\n", x7ui_progress_cancelled());
	return 0;
}

/* the volume pill, from the file x7-hwmon writes: x7ui_pill_tick() says
 * when it changes, x7ui_key() presents it over the app's screen */
static int c_pill(void)
{
	char path[600];
	FILE *f;
	int w = 1000, changed = 0, i;
	uint16_t *cv = x7ui_canvas();

	for (i = 0; i < 640 * 480; i++)
		cv[i] = 0x07e0;
	x7ui_present();
	printf("quiet=%d\n", x7ui_pill_tick(&w));
	printf("quiet_wait=%d\n", w <= 100);
	snprintf(path, sizeof(path), "%s/run/x7-overlay.state", rootdir());
	f = fopen(path, "w");
	if (!f)
		return 1;
	fprintf(f, "seq=7\nkind=volume\npercent=40\n");
	fclose(f);
	for (i = 0; i < 40 && !changed; i++) {
		w = INT_MAX;
		changed = x7ui_pill_tick(&w);
		if (!changed)
			x7ui_key(16);
	}
	printf("changed=%d\n", changed);
	printf("wait_short=%d\n", w <= 100);
	/* x7ui_key presents it by itself */
	x7ui_key(300);
	printf("pill_over_screen=%d\n", fbpix(602, 160) != 0x07e0 &&
	       fbpix(100, 100) == 0x07e0);
	printf("null_ok=%d\n", x7ui_pill_tick(NULL) >= 0);
	return 0;
}


/* a NULL where a text or an array may be: no crash, the answer a caller
 * can use. B ends each dialog. */
static int c_nulls(void)
{
	const char *const mi[] = { NULL, "b" };
	struct x7ui_item it[2] = { { NULL, NULL, NULL, 0 },
				   { "two", NULL, NULL, 0 } };
	char t[8] = "", out[64] = "";
	int ch = 0, v = 3;

	printf("msgbox=%d\n", x7ui_msgbox(NULL, NULL, NULL));
	printf("yesno=%d\n", x7ui_yesno(NULL, NULL, NULL, NULL, 0));
	printf("menu_null_item=%d\n", x7ui_menu(NULL, mi, 2, &ch));
	printf("menu_no_items=%d\n", x7ui_menu("t", NULL, 2, &ch));
	printf("menu_no_chosen=%d\n", x7ui_menu("t", mi + 1, 1, NULL));
	printf("list_null_title=%d\n", x7ui_list(NULL, it, 2, 0, NULL));
	printf("list_no_items=%d\n", x7ui_list("t", NULL, 2, 0, &ch));
	printf("list_none=%d\n", x7ui_list("t", NULL, 0, 0, &ch));
	printf("list_negative=%d\n", x7ui_list("t", it, -1, 0, &ch));
	printf("text_view=%d\n", x7ui_text_view(NULL, NULL));
	printf("input=%d\n", x7ui_input(NULL, NULL, t, sizeof(t), 0, 0, 0));
	printf("input_no_text=%d\n", x7ui_input("t", NULL, NULL, 8, 0, 0, 0));
	printf("slider=%d\n", x7ui_slider(NULL, NULL, 0, 10, 1, &v));
	printf("slider_no_value=%d\n", x7ui_slider("t", "l", 0, 10, 1, NULL));
	printf("wait=%d\n", x7ui_wait(NULL, -1, 0, NULL));
	printf("pick_no_root=%d\n", x7ui_pick("t", NULL, NULL, NULL, 0, out,
					      sizeof(out)));
	printf("pick_no_out=%d\n", x7ui_pick("t", "/share/roms", NULL, NULL, 0,
					     NULL, 0));
	printf("pick_relative_root=%d\n", x7ui_pick("t", "share", NULL, NULL,
						    0, out, sizeof(out)));
	printf("pick_null_title=%d\n", x7ui_pick(NULL, "/share/roms", NULL,
						 NULL, 0, out, sizeof(out)));
	printf("toast=%d\n", x7ui_toast(NULL, 100, 0));
	x7ui_progress(NULL, NULL, 5, 10);
	x7ui_progress("t", "x", 5, 0);
	x7ui_progress("t", "x", 50, 10);
	x7ui_progress("t", "x", -7, 10);
	x7ui_progress("t", "x", 5, -3);
	printf("progress=drawn\n");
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
	{ "scale", c_scale, 0 },
	{ "crash", c_crash, 0 },
	{ "open", c_open, 0 },
	{ "reopen", c_reopen, 0 },
	{ "keys", c_keys, 0 },
	{ "look", c_look, 1 },
	{ "draw", c_draw, 1 },
	{ "list", c_list, 1 },
	{ "image", c_image, 1 },
	{ "stopall", c_stopall, 1 },
	{ "pill", c_pill, 1 },
	{ "nulls", c_nulls, 1 },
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
