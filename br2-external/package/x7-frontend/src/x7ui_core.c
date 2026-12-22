// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7ui_core - the dialogs of libx7ui.a, see x7ui.h.
 *
 * Built from the frontend's own drawing files (gfx, the fonts, the theme,
 * the keyboard, the toast, the pill, the hints), so an app's dialog is
 * drawn by the same code as the console's pages. Every dialog is drawn
 * whole into the canvas (gfx_hi) when something changed, and the canvas
 * is put on the page that was on the screen; nothing is drawn while
 * nothing changes.
 *
 * Right to left (docs/RTL-PLAN.md 1.2) every dialog mirrors itself as the
 * console's pages do: titles and rows from the right, values, ticks and
 * chevrons at the left, the slider and the progress bar from the right,
 * scroll bars at the left; a paragraph aligns by its own direction. What an
 * app draws itself (x7ui_fill, x7ui_text ...) is at the app's coordinates:
 * x7ui_rtl() tells it to mirror them.
 */
/* rtl: mirrored */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <linux/fb.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "cjkfont.h"
#include "dialog.h"
#include "ease.h"
#include "fb.h"
#include "pathof.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "icons.h"
#include "input.h"
#include "kbd.h"
#include "lift.h"
#include "frameclock.h"
#include "mirror.h"
#include "motion.h"
#include "overlay.h"
#include "pinwheel.h"
#include "ripple.h"
#include "sysconf.h"
#include "theme.h"
#include "toast.h"
#include "wlist.h"
#include "x7ui.h"

_Static_assert((int)X7UI_UP == (int)K_UP && (int)X7UI_A == (int)K_A &&
	       (int)X7UI_B == (int)K_B && (int)X7UI_START == (int)K_START &&
	       (int)X7UI_SELECT == (int)K_SELECT &&
	       (int)X7UI_NKEYS == (int)K_COUNT, "x7ui's buttons are input.h's");

#define SETTINGS	"/share/system/x7-settings.cfg"
#define PAD		20		/* the text's left and right margin */
#define TOP		56		/* under the title */
#define BOTTOM		450		/* above the hints */
#define LH		23		/* a 16 px line of text */

/* ---------------------------------------------- what the frontend has */

/* the frontend's (games.c), for the files these drawing files read: every
 * absolute path under $X7FE_ROOT in a test build */
void path_of(char *dst, size_t n, const char *path)
{
#ifdef X7_HEADLESS
	const char *root = getenv("X7FE_ROOT");

	if (root && root[0]) {
		snprintf(dst, n, "%s%s", root, path);
		return;
	}
#endif
	snprintf(dst, n, "%s", path);
}

#ifdef X7_HEADLESS
/* the test build's clock: 16 ms per look at the pad, as the frontend's */
long long vm_now;

long long now_ms(void)
{
	return vm_now;
}

/* the script's s<name>: the canvas as it was last shown */
void script_snapshot(const char *name)
{
	fb_snapshot(name);
	fprintf(stderr, "x7ui: snapshot %s missing=%d\n", name, gfx_missing);
	gfx_missing = 0;
}

void script_game(const char *token)
{
	(void)token;	/* no game runs under a dialog */
}
#else
long long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}
#endif

/* ------------------------------------------------------------ session */

static struct {
	int open;
	int over;		/* drawing over the page that was shown (else
				   the screen was taken as the frontend does) */
	long long last;		/* the last frame, for the motion's dt */
} ui;

static volatile sig_atomic_t stop_flag;
static void (*drawn_hook)(void);

void x7ui_dialog_drawn(void (*fn)(void))
{
	drawn_hook = fn;
}

/* The look the console shows: its boot copies first (what the frontend
 * draws its loading screen with), then the settings when they can be
 * read. Inside an app's sandbox neither may be there; the sandbox then
 * says it in X7_THEME and X7_LANG, which win. Nothing is written. */
static void load_look(void)
{
	char path[600];
	const char *e;
	int i;

	theme_boot();
	cjk_open();
	i18n_boot();
	path_of(path, sizeof(path), SETTINGS);
	if (!access(path, R_OK)) {
		sysconf_init();
		if (sysconf_loaded()) {
			theme_set_silent(!strcmp(sysconf_get(SC_THEME, "light"),
						 "dark"));
			i = i18n_find(sysconf_get(SC_LANGUAGE, "en"));
			i18n_set_silent(i < 0 ? 0 : i);
		}
	}
	motion_init();
	e = getenv("X7_THEME");
	if (e && e[0])
		theme_set_silent(!strcmp(e, "dark"));
	e = getenv("X7_LANG");
	if (e && e[0] && (i = i18n_find(e)) >= 0)
		i18n_set_silent(i);
}

/* the screen is in the console's text mode (not 16 bits a pixel): there
 * is no page of an app or of the frontend on it to keep */
static int text_console(void)
{
#ifdef X7_HEADLESS
	return 1;	/* no stand-in screen: the test build's own pages */
#else
	struct fb_var_screeninfo v;
	int fd = open("/dev/fb0", O_RDONLY | O_CLOEXEC), text;

	if (fd < 0)
		return 0;
	text = !ioctl(fd, FBIOGET_VSCREENINFO, &v) && v.bits_per_pixel != 16;
	close(fd);
	return text;
#endif
}

/* why the last x7ui_open() failed, for a log */
static const char *open_error = "";

const char *x7ui_error(void)
{
	return open_error;
}

int x7ui_open(void)
{
	if (ui.open)
		return X7UI_OK;
	ease_init();
	if (gfx_alloc()) {
		open_error = "no memory for the screen's picture";
		return X7UI_ERROR;
	}
	load_look();
	/* No buttons (an app without the input permission): a dialog would
	 * wait for ever, and the user could only leave from the FN menu.
	 * Said before the screen is touched. */
	input_open_raw();
	if (!input_ndev()) {
		input_close();
		gfx_release();
		open_error = "no buttons: no pad device in /dev/input (an app "
			     "needs the input permission)";
		return X7UI_ERROR;
	}
	/* The page on the screen, kept to be put back. Only a text console
	 * (x7ui run by hand over a serial line) is taken over as the
	 * frontend does: a screen in our mode that cannot be read back (the
	 * scaler's state hidden) is left alone, or its mode and pan would
	 * change under the app and the console's FN menu */
	if (!fb_overlay_open()) {
		ui.over = 1;
	} else if (text_console() && !fb_open()) {
		ui.over = 0;
	} else {
		input_close();
		gfx_release();
		open_error = "no screen: /dev/fb0 cannot be used (an app needs "
			     "the display permission)";
		return X7UI_ERROR;
	}
	open_error = "";
	/* what the pill's file says now is an old step */
	overlay_menu_open();
	gfx_set_clip(0, 0, 640, 480);
	/* The canvas starts as the page that is on the screen (the background,
	 * when the screen was taken over), never as whatever memory held: an
	 * app that presents a screen it has drawn only part of, or toasts
	 * before it draws, shows the page it came from. */
	if (ui.over && fb_overlay_page())
		memcpy(gfx_hi[0], fb_overlay_page(), (size_t)640 * 480 * 2);
	else
		gfx_fill(0, 0, 640, 480, C_BG);
	ui.last = now_ms();
	ui.open = 1;
	return X7UI_OK;
}

void x7ui_crash_restore(void)
{
	/* only an open, a write and a close: a crash handler may call it */
	fb_overlay_scale_back();
}

void x7ui_close(void)
{
	if (!ui.open)
		return;
	overlay_menu_close();
	if (ui.over) {
		fb_overlay_close(1, 1);
	} else {
		/* the black the frontend leaves, then the console */
		gfx_set_clip(0, 0, 640, 480);
		gfx_fill(0, 0, 640, 480, COLOR_BLACK);
		fb_present(gfx_hi[0], 0, 480);
		fb_close();
	}
	input_close();
	gfx_release();
	ui.open = 0;
}

void x7ui_stop(void)
{
	stop_flag = 1;
}

int x7ui_stopped(void)
{
	return stop_flag != 0;
}

/* idle: the caller would wait for a button for ever. A test script that
 * has run out then ends the dialog, as a signal would. With X7FE_BLOCK in
 * the environment the test build waits instead (sleeping, as the device
 * does), and only x7ui_stop() ends it: that is how a real signal is tested. */
static int key_in(int timeout_ms, int idle)
{
	int k;

	if (stop_flag)
		return -1;
#ifdef X7_HEADLESS
	vm_now += 16;
	k = input_poll(0);
	if (k < 0 && script_done() && idle) {
		if (getenv("X7FE_BLOCK")) {
			if (timeout_ms > 0)
				usleep((useconds_t)timeout_ms * 1000);
			return -1;
		}
		fprintf(stderr, "x7ui: the script ended\n");
		stop_flag = 1;
	}
#else
	(void)idle;
	k = input_poll(timeout_ms);
#endif
	return k;
}

/* how long x7ui_key() waits in one go: a signal that lands between the
 * stop_flag test and the wait (or one that only interrupts the wait, which
 * the pad's read starts again) is noticed within this */
#define KEY_SLICE_MS	100

int x7ui_key(int timeout_ms)
{
	long long end = timeout_ms < 0 ? -1 : now_ms() + timeout_ms;

	for (;;) {
		int slice = KEY_SLICE_MS, w = INT_MAX, k;

		if (stop_flag)
			return -1;
		/* the pill (volume, brightness) over the app's screen: shown
		 * again when it changes, and its own wake-up taken */
		if (ui.open && x7ui_pill_tick(&w))
			x7ui_present();
		if (w < slice)
			slice = w;
		if (end >= 0) {
			long long left = end - now_ms();

			if (left < slice)
				slice = left < 0 ? 0 : (int)left;
		}
		k = key_in(slice, timeout_ms < 0);
		if (k >= 0)
			return k;
		if (stop_flag || (end >= 0 && now_ms() >= end))
			return -1;
	}
}

/* the buttons' names, as printed on the console */
static const char *const key_names[X7UI_NKEYS] = {
	/* i18n: no */
	"UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y", "L1", "R1", "L2",
	"R2", "START", "SELECT",
};

const char *x7ui_key_name(int k)
{
	return k >= 0 && k < X7UI_NKEYS ? key_names[k] : NULL;
}

int x7ui_key_of(const char *name)
{
	int i;

	for (i = 0; name && i < X7UI_NKEYS; i++)
		if (!strcasecmp(name, key_names[i]))
			return i;
	return -1;
}

const char *x7ui_tr(const char *english)
{
	return i18n_tr(english);
}

const char *x7ui_lang(void)
{
	return i18n_id(i18n_current());
}

int x7ui_dark(void)
{
	return theme_is_dark();
}

int x7ui_rtl(void)
{
	return rtl_on();
}

/* ------------------------------------------------------------- canvas */

uint16_t *x7ui_canvas(void)
{
	return ui.open && gfx_hi ? gfx_hi[0] : NULL;
}

uint16_t x7ui_color(int id)
{
	switch (id) {
	case X7UI_C_BG:		return C_BG;
	case X7UI_C_INK:	return C_INK;
	case X7UI_C_INK2:	return C_INK2;
	case X7UI_C_INK3:	return C_INK3;
	case X7UI_C_SURFACE:	return C_SURFACE;
	case X7UI_C_ACCENT:	return C_ACCENT;
	case X7UI_C_FILL:	return C_FILL;
	case X7UI_C_ONACC:	return C_ONACC;
	case X7UI_C_SEL:	return C_SEL;
	case X7UI_C_PANEL:	return C_PANEL;
	case X7UI_C_BORDER:	return C_BORDER;
	}
	return C_INK;
}

/* the app's own drawing: at its coordinates, which it mirrors itself when
 * x7ui_rtl() says so (x7ui.h) */
/* The app's numbers are anything an int holds, and x + w or a glyph's
 * position at the end of an int must not overflow inside the drawing code:
 * the span p..p+len is cut to what is near the canvas (nothing is seen
 * further out: the canvas is 640x480); 0 says it is empty. */
#define FAR	2048
static int near_span(int *p, int *len)
{
	long long a = *p, b = a + (long long)*len;

	if (*len <= 0)
		return 0;
	if (a < -FAR)
		a = -FAR;
	if (b > FAR)
		b = FAR;
	if (b <= a)
		return 0;
	*p = (int)a;
	*len = (int)(b - a);
	return 1;
}

/* a position far off the canvas, brought to just off it */
static int near_pos(int p)
{
	return p < -100000 ? -100000 : p > 100000 ? 100000 : p;
}

void x7ui_fill(int x, int y, int w, int h, uint16_t c)
{
	if (!ui.open || !near_span(&x, &w) || !near_span(&y, &h))
		return;
	gfx_fill(x, y, w, h, c);	/* rtl: same - the app's x */
}

void x7ui_round_rect(int x, int y, int w, int h, int r, uint16_t c)
{
	if (!ui.open || !near_span(&x, &w) || !near_span(&y, &h))
		return;
	/* rtl: same - the app's x */
	gfx_round_rect(x, y, w, h, r < 0 ? 0 : r > FAR ? FAR : r, c);
}

void x7ui_text(int x, int top, int size, uint16_t c, const char *utf8)
{
	if (!ui.open || !utf8)
		return;
	/* rtl: same - the app's x */
	gfx_text(near_pos(x), near_pos(top), size, c, utf8);
}

void x7ui_text_center(int cx, int top, int size, uint16_t c,
		      const char *utf8)
{
	if (!ui.open || !utf8)
		return;
	/* rtl: same - the app's x */
	gfx_text_center(near_pos(cx), near_pos(top), size, c, utf8);
}

int x7ui_text_width(int size, const char *utf8)
{
	if (!ui.open || !utf8)
		return 0;
	return gfx_text_width(size, utf8);
}

void x7ui_hints(const char *const *letters, const char *const *labels,
		int n)
{
	if (!ui.open || !letters || !labels || n <= 0)
		return;
	draw_hints(letters, labels, n);
}

/* the canvas onto the screen as it is */
static void show(void)
{
	if (ui.over)
		fb_overlay_show(gfx_hi[0]);
	else
		fb_present(gfx_hi[0], 0, 480);
}

void x7ui_present(void)
{
	if (!ui.open)
		return;
	gfx_set_clip(0, 0, 640, 480);
	overlay_draw_if_up();
	show();
}

int x7ui_pill_tick(int *wait_ms)
{
	int none = INT_MAX;

	if (!wait_ms)
		wait_ms = &none;
	/* no limit means: look at the pill's file at its own pace */
	if (*wait_ms < 0)
		*wait_ms = INT_MAX;
	if (!ui.open)
		return 0;
	return overlay_menu_tick(wait_ms);
}

/* ------------------------------------------------------------ helpers */

/* a page: the background and its title at the top left (right, right to
 * left). Every dialog's frame starts here, whole */
static void page_bg(const char *title)
{
	char buf[256];

#ifdef X7_HEADLESS
	gfx_drawlog_frame();
#endif
	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, 0, 640, 480, C_BG);
	if (title && title[0]) {
		gfx_text_fit(buf, sizeof(buf), 20, 640 - 2 * PAD, title);
		rtl_text_start(PAD, 16, 20, C_INK, buf);
	}
}

static void hints2(const char *b, const char *a)
{
	static const char *const l[] = { "B", "A" };
	const char *n[2] = { b, a };

	if (a)
		draw_hints(l, n, 2);
	else
		draw_hints(l, n, 1);
}

/* Lines of text as they are drawn: a paragraph per '\n', wrapped to maxw
 * at size. The lines point into a copy of the text, cleaned of tabs and
 * control characters. */
struct lines {
	char *buf;
	const char **s;
	int *len;
	int n, cap;
};

static void lines_free(struct lines *ls)
{
	free(ls->buf);
	free(ls->s);
	free(ls->len);
	memset(ls, 0, sizeof(*ls));
}

static int lines_add(struct lines *ls, const char *s, int len)
{
	if (ls->n == ls->cap) {
		int cap = ls->cap ? ls->cap * 2 : 64;
		const char **ns = realloc(ls->s, (size_t)cap * sizeof(*ns));
		int *nl;

		if (!ns)
			return -1;
		ls->s = ns;
		nl = realloc(ls->len, (size_t)cap * sizeof(*nl));
		if (!nl)
			return -1;
		ls->len = nl;
		ls->cap = cap;
	}
	ls->s[ls->n] = s;
	ls->len[ls->n++] = len;
	return 0;
}

static int lines_make(struct lines *ls, const char *text, int size, int maxw)
{
	size_t n = strlen(text), i;
	char *p;

	memset(ls, 0, sizeof(*ls));
	ls->buf = malloc(n + 1);
	if (!ls->buf)
		return -1;
	for (i = 0; i <= n; i++) {
		unsigned char c = (unsigned char)text[i];

		ls->buf[i] = c == '\t' || (c < 32 && c && c != '\n') ?
			     ' ' : (char)c;
	}
	for (p = ls->buf; ; ) {
		char *nl = strchr(p, '\n');
		const char *s = p;

		if (nl)
			*nl = 0;
		if (!*s && lines_add(ls, s, 0))
			return -1;
		while (*s) {
			const char *next;
			size_t len = gfx_text_line(size, maxw, s, &next);

			if (lines_add(ls, s, (int)len))
				return -1;
			s = next;
		}
		if (!nl)
			break;
		p = nl + 1;
	}
	return 0;
}

/* line i in the box x..x + w (the lines were wrapped to w): a paragraph's
 * line, aligned by its own direction (gfx_text_para: a right-to-left line
 * ends at the box's right edge, a left-to-right one starts at x) */
static void line_draw(const struct lines *ls, int i, int x, int w, int y,
		      int size, uint16_t c)
{
	char buf[1024];
	int len = ls->len[i] < (int)sizeof(buf) - 1 ? ls->len[i] :
		  (int)sizeof(buf) - 1;

	/* rtl: placed - the box is the caller's, symmetric or mirrored */
	memcpy(buf, ls->s[i], (size_t)len);
	buf[len] = 0;
	gfx_text_para(x, y, size, size, w, c, buf);
}

/* ------------------------------------------------------ the dialog loop */

struct uloop {
	void (*draw)(struct uloop *d);
	/* a button: an X7UI_* result to end with, or -1 to go on */
	int (*key)(struct uloop *d, int k);
	/* 1 while something on it moves (frames at 60 Hz) */
	int (*tick)(struct uloop *d, double dt);
	void *ctx;
	int timeout_ms;		/* > 0: X7UI_CANCEL after it */
	int dirty;
};

static void frame(struct uloop *d)
{
	gfx_set_clip(0, 0, 640, 480);
	d->draw(d);
	gfx_set_clip(0, 0, 640, 480);
	ripple_draw();
	overlay_draw_if_up();
	show();
}

static int run(struct uloop *d)
{
	long long start;
	int first = 1;

	/* every dialog starts here: before x7ui_open() or after x7ui_close()
	 * there is no canvas to draw on */
	if (!ui.open)
		return X7UI_ERROR;
	start = now_ms();
	ui.last = start;
	d->dirty = 1;
	for (;;) {
		long long t = now_ms();
		double dt = (double)(t - ui.last) / 1000.0;
		int moving = 0, wait, k, r, idle;

		ui.last = t;
		if (stop_flag)
			return X7UI_STOPPED;
		/* Reduce motion Max: a move is over in its first frame */
		if (d->tick)
			moving = d->tick(d, dt * motion_speed());
		ripple_tick();
		moving |= lift_tick(dt) | ripple_animating();
		wait = moving ? 16 : -1;
		idle = !moving && d->timeout_ms <= 0;
		if (d->timeout_ms > 0) {
			long long left = start + d->timeout_ms - t;

			if (left <= 0)
				return X7UI_CANCEL;
			if (wait < 0 || left < wait)
				wait = (int)left;
		}
		if (x7ui_pill_tick(&wait))
			d->dirty = 1;
		if (d->dirty || moving) {
			frame(d);
			d->dirty = 0;
			if (first) {
				first = 0;
				if (drawn_hook)
					drawn_hook();
			}
			/* a dialog starting its opening animation: its first
			 * frame set it going, so the next frame comes at the
			 * 60 Hz pace, not after the pill's 100 ms poll */
			if (d->tick && !moving && d->tick(d, 0)) {
				idle = 0;
				if (wait < 0 || wait > 16)
					wait = 16;
			}
		}
		k = key_in(wait, idle);
		if (k < 0)
			continue;
		r = d->key(d, k);
		if (r >= 0)
			return r;
		d->dirty = 1;
	}
}

/* ----------------------------------------------------------- the rows */

#define RF_CHEVRON	1	/* a folder: A opens it */
#define RF_TICK		2	/* a tick at the right when on */

struct rows {
	const struct x7ui_item *it;
	const unsigned char *fl;	/* RF_* per row, or NULL */
	int n, focus, rh, top;
	float scroll, target;
	struct glide glide;
};

static int rows_view(const struct rows *l)
{
	return BOTTOM - l->top;
}

static int rows_max(const struct rows *l)
{
	int m = l->n * l->rh - rows_view(l);

	return m > 0 ? m : 0;
}

/* the scroll aims at the focus: whole on the screen */
static void rows_follow(struct rows *l)
{
	int t = (int)l->target, top = l->focus * l->rh, vh = rows_view(l);

	if (top < t)
		t = top;
	if (top + l->rh > t + vh)
		t = top + l->rh - vh;
	if (t > rows_max(l))
		t = rows_max(l);
	if (t < 0)
		t = 0;
	l->target = (float)t;
}

static void rows_init(struct rows *l, const struct x7ui_item *it,
		      const unsigned char *fl, int n, int focus, int top)
{
	int i;

	memset(l, 0, sizeof(*l));
	l->it = it;
	l->fl = fl;
	l->n = n;
	l->top = top;
	/* one height for all, the settings rows': a line under any title
	 * makes them all as tall */
	l->rh = 52;
	for (i = 0; i < n; i++)
		if (it[i].sub && it[i].sub[0])
			l->rh = 68;
	l->focus = focus < 0 ? 0 : focus >= n ? n - 1 : focus;
	if (l->focus < 0)
		l->focus = 0;
	rows_follow(l);
	l->scroll = l->target;
}

/* the D-pad on the rows: 1 when the focus moved. Left/Right and L1/R1
 * jump up and down here, not sideways: they stay as they are right to
 * left (docs/RTL-PLAN.md 1.4, as wl_key's page jumps) */
static int rows_key(struct rows *l, int k)
{
	int f = l->focus, page = rows_view(l) / l->rh;

	if (l->n <= 0)
		return 0;
	switch (k) {
	case X7UI_UP:
		f--;
		break;
	case X7UI_DOWN:
		f++;
		break;
	/* five rows on the shoulders: L1/R1, the ones an app has (the
	 * box never passes L2/R2 on) */
	case X7UI_L1:
		f -= 5;
		break;
	case X7UI_R1:
		f += 5;
		break;
	case X7UI_LEFT:
		f -= page;
		break;
	case X7UI_RIGHT:
		f += page;
		break;
	default:
		return 0;
	}
	if (f < 0)
		f = 0;
	if (f >= l->n)
		f = l->n - 1;
	if (f == l->focus)
		return 0;
	l->focus = f;
	rows_follow(l);
	return 1;
}

static int rows_tick(struct rows *l, double dt)
{
	return glide_step(&l->glide, &l->scroll, l->target, dt, EASE_SCROLL);
}

/* the focused row's top on the screen */
static int rows_focus_y(const struct rows *l)
{
	return l->top - (int)(l->scroll + 0.5f) + l->focus * l->rh;
}

/* one row in the settings rows' look (wlist.c): the focused one on C_SEL
 * with its text in the accent colour. Laid out left to right; right to
 * left the title is at the right, the value, tick and chevron (turned) at
 * the left */
static void row_draw(const struct x7ui_item *it, int fl, int y, int h,
		     int sel)
{
	uint16_t ink = sel ? C_ACCENT : C_INK, subc = sel ? C_ACCENT : C_INK2;
	int right = 640 - PAD, cy = y + h / 2, iw;
	char buf[256], sb[256];

	if (sel)
		gfx_fill(0, y, 640, h, C_SEL);
	if ((fl & RF_TICK) && it->on) {
		iw = icon_width(ICON_CHECK, 16);
		rtl_icon(ICON_CHECK, right - iw, cy - 8, 16, ink, 0);
		right -= iw + 12;
	}
	if (fl & RF_CHEVRON) {
		iw = icon_width(ICON_CHEVRON, 16);
		rtl_icon(ICON_CHEVRON, right - iw, cy - 8, 16, ink, 1);
		right -= iw + 8;
	}
	if (it->value && it->value[0]) {
		gfx_text_fit(buf, sizeof(buf), 16, 240, it->value);
		rtl_text_end(right, cy - 10, 16, sel ? C_ACCENT : C_INK2, buf);
		right -= gfx_text_width(16, buf) + 16;
	}
	gfx_text_fit(buf, sizeof(buf), 20, right - PAD, it->title ?
		     it->title : "");
	if (it->sub && it->sub[0]) {
		rtl_text_start(PAD, y + 10, 20, ink, buf);
		gfx_text_fit(sb, sizeof(sb), 15, 640 - 2 * PAD, it->sub);
		rtl_text_start(PAD, y + 36, 15, subc, sb);
	} else {
		rtl_text_start(PAD, y + (h - 23) / 2, 20, ink, buf);
	}
}

/* the thin bar at the right of a list taller than its room (the left,
 * right to left, as Android puts it) */
static void scrollbar(int top, int total, float scroll)
{
	int vh = BOTTOM - top, th, ty;

	if (total <= vh)
		return;
	th = vh * vh / total;
	if (th < 24)
		th = 24;
	ty = top + (int)((float)(vh - th) * scroll / (float)(total - vh) +
			 0.5f);
	if (ty < top)
		ty = top;
	if (ty + th > BOTTOM)
		ty = BOTTOM - th;
	gfx_round_rect(rtl_x(640 - 5, 3), ty, 3, th, 1, C_INK3);
}

static void rows_draw(const struct rows *l, const char *empty)
{
	int y0 = l->top - (int)(l->scroll + 0.5f), i;

	gfx_set_clip(0, l->top, 640, BOTTOM);
	if (!l->n && empty)
		gfx_text_center(320, 220, 20, C_INK, empty);
	for (i = (int)l->scroll / l->rh; i >= 0 && i < l->n; i++) {
		int y = y0 + i * l->rh;

		if (y >= BOTTOM)
			break;
		row_draw(&l->it[i], l->fl ? l->fl[i] : 0, y, l->rh,
			 i == l->focus);
	}
	scrollbar(l->top, l->n * l->rh, l->scroll);
	gfx_set_clip(0, 0, 640, 480);
}

/* the press on the focused row, where it is */
static void rows_press(const struct rows *l)
{
	ripple_press(0, rows_focus_y(l), 640, l->rh, 0, C_INK, l->top, BOTTOM);
}

/* ------------------------------------------------- msgbox and yesno */

/* A message box and a yes/no question are Android dialogs (dialog.h): the
 * same card, scrim and buttons as the console's own. The result codes are
 * the API's (docs/MAKING-APPS.md): OK or CANCEL. */
struct panel {
	struct dlg dlg;
	int ok_only;
};

static int panel_tick(struct uloop *d, double dt)
{
	(void)d;
	(void)dt;
	return dialog_animating();
}

static void panel_draw(struct uloop *d)
{
	struct panel *p = d->ctx;
	const char *const *l, *const *n;
	int k;

	page_bg(NULL);
	dlg_draw(&p->dlg);
	if (p->ok_only) {
		hints2(N_("CLOSE"), N_("SELECT"));
		return;
	}
	k = dlg_hints(&p->dlg, &l, &n);
	draw_hints(l, n, k);
}

static int panel_key(struct uloop *d, int k)
{
	struct panel *p = d->ctx;

	switch (dlg_key(&p->dlg, k)) {
	case DLG_CANCEL:
		return p->ok_only ? X7UI_OK : X7UI_CANCEL;
	case DLG_PRESS:
		/* the negative button is first: No */
		return p->ok_only || p->dlg.pick == 1 ? X7UI_OK : X7UI_CANCEL;
	}
	return -1;
}

static int panel_run(struct panel *p)
{
	struct uloop d = { panel_draw, panel_key, panel_tick, p, 0, 0 };

	return run(&d);
}

int x7ui_msgbox(const char *title, const char *text, const char *ok)
{
	struct panel p;

	memset(&p, 0, sizeof(p));
	p.ok_only = 1;
	dlg_begin(&p.dlg, title && title[0] ? title : NULL,
		  text && text[0] ? text : NULL, 0);
	dlg_button(&p.dlg, ok && ok[0] ? ok : T("OK"));
	dlg_default_focus(&p.dlg);
	return panel_run(&p);
}

int x7ui_yesno(const char *title, const char *text, const char *yes,
	       const char *no, int def_no)
{
	struct panel p;

	memset(&p, 0, sizeof(p));
	/* Android's order: the negative button first, then the positive */
	dlg_begin(&p.dlg, title && title[0] ? title : NULL,
		  text && text[0] ? text : NULL, 0);
	dlg_button(&p.dlg, no && no[0] ? no : T("No"));
	dlg_button(&p.dlg, yes && yes[0] ? yes : T("Yes"));
	dlg_focus(&p.dlg, def_no ? 0 : 1);
	return panel_run(&p);
}

/* ------------------------------------------------------ menu and list */

struct listdlg {
	const char *title;
	struct rows rows;
	struct x7ui_item *items;
	unsigned char *fl;
	int multi;
};

static void list_draw(struct uloop *d)
{
	static const char *const ml[] = { "B", "START", "A" };
	static const char *const mn[] = { N_("CANCEL"), N_("DONE"),
					  N_("TOGGLE") };
	struct listdlg *L = d->ctx;

	page_bg(L->title);
	rows_draw(&L->rows, T("Nothing here"));
	if (L->multi)
		draw_hints(ml, mn, 3);
	else
		hints2(N_("CANCEL"), L->rows.n ? N_("SELECT") : NULL);
}

static int list_key(struct uloop *d, int k)
{
	struct listdlg *L = d->ctx;

	if (rows_key(&L->rows, k))
		return -1;
	if (k == X7UI_B)
		return X7UI_CANCEL;
	if (L->multi && k == X7UI_START)
		return X7UI_OK;
	if (k == X7UI_A && L->rows.n > 0) {
		if (!L->multi)
			return X7UI_OK;
		rows_press(&L->rows);
		L->items[L->rows.focus].on = !L->items[L->rows.focus].on;
	}
	return -1;
}

static int list_tick(struct uloop *d, double dt)
{
	struct listdlg *L = d->ctx;

	return rows_tick(&L->rows, dt);
}

static int list_run(struct listdlg *L, int *chosen)
{
	struct uloop d = { list_draw, list_key, list_tick, L, 0, 0 };
	int r = run(&d);

	if (r == X7UI_OK && chosen)
		*chosen = L->rows.focus;
	return r;
}

int x7ui_list(const char *title, struct x7ui_item *items, int n, int multi,
	      int *chosen)
{
	struct listdlg L;
	unsigned char *fl = calloc((size_t)(n > 0 ? n : 1), 1);
	int i, r;

	if (!fl || n < 0 || (n > 0 && !items)) {
		free(fl);
		return X7UI_ERROR;
	}
	memset(&L, 0, sizeof(L));
	L.title = title;
	L.items = items;
	L.multi = multi;
	for (i = 0; i < n; i++)
		fl[i] = multi ? RF_TICK : 0;
	rows_init(&L.rows, items, fl, n, chosen ? *chosen : 0, TOP);
	r = list_run(&L, chosen);
	free(fl);
	return r;
}

int x7ui_menu(const char *title, const char *const *items, int n,
	      int *chosen)
{
	struct x7ui_item *it = calloc((size_t)(n > 0 ? n : 1), sizeof(*it));
	int i, r;

	if (!it || n < 0 || (n > 0 && !items)) {
		free(it);
		return X7UI_ERROR;
	}
	for (i = 0; i < n; i++)
		it[i].title = items[i];
	r = x7ui_list(title, it, n, 0, chosen);
	free(it);
	return r;
}

/* ------------------------------------------------- the keyboard input */

struct inputdlg {
	const char *title, *placeholder;
	char *text;
	size_t size, limit;
	int min, flags;
	int err;		/* the text is too short: say so */
};

static int chars(const char *s)
{
	int n = 0;

	for (; *s; s++)
		n += ((unsigned char)*s & 0xC0) != 0x80;
	return n;
}

static void input_draw(struct uloop *d)
{
	static const char *const l[] = { "SELECT", "X", "Y", "B", "START",
					 "A" };
	static const char *const n[] = { N_("CANCEL"), N_("SHIFT"),
		N_("SPACE"), N_("DELETE"), N_("DONE"), N_("TYPE") };
	struct inputdlg *in = d->ctx;
	char msg[128];
	const char *s = in->text;
	int c[4];

	page_bg(in->title);
	/* the field of the Search and Rename pages */
	gfx_round_rect(40, 96, 560, 40, 10, C_BORDER);
	gfx_round_rect(42, 98, 556, 36, 8, C_PANEL);
	if ((in->flags & X7UI_SECRET) && s[0]) {
		/* a dot a character, as big as a digit, the caret after the
		 * last; as many as fit. Left to right in either direction:
		 * a PIN or a password is typed so (docs/RTL-PLAN.md 1.3) */
		int i, k = chars(in->text), x = 52;

		for (i = 0; i < k && x + 14 < 590; i++, x += 18)
			gfx_circle((float)x + 7, 116.5f, 5.5f, C_INK);	/* rtl: same - typed left to right */
		gfx_fill(x + 2, 104, 2, 24, C_ACCENT);	/* rtl: same - its caret */
	} else if (s[0]) {
		/* the text by its own direction (Android's EditText): a
		 * Latin name stays at the left with the caret after it, a
		 * right-to-left one reads from the right, its caret at its
		 * left end; a long one scrolls to keep its end in view */
		int tw = gfx_text_width(20, s);
		int off = tw > 536 ? tw - 536 + 2 : 0;

		gfx_get_clip(&c[0], &c[1], &c[2], &c[3]);
		gfx_set_clip(42, 98, 598, 134);
		if (gfx_text_is_rtl(s)) {
			gfx_text_right(588 + off, 106, 20, C_INK, s);	/* rtl: same - the text's own direction */
			gfx_fill(584 - tw + off, 104, 2, 24, C_ACCENT);	/* rtl: same - its caret */
		} else {
			gfx_text(52 - off, 106, 20, C_INK, s);	/* rtl: same - the text's own direction */
			gfx_fill(52 + tw - off + 2, 104, 2, 24, C_ACCENT);	/* rtl: same - its caret */
		}
		gfx_set_clip(c[0], c[1], c[2], c[3]);	/* rtl: same - the clip as it was */
	} else {
		rtl_text_start(52, 106, 20, C_INK2, in->placeholder &&
			       in->placeholder[0] ? in->placeholder :
			       T("Type a name"));
	}
	if (in->err) {
		snprintf(msg, sizeof(msg), T("Too short (at least %d)"),
			 in->min);
		rtl_text_start(52, 148, 15, C_ACCENT, msg);
	}
	kbd_draw();
	draw_hints(l, n, 6);
}

static int input_key(struct uloop *d, int k)
{
	struct inputdlg *in = d->ctx;
	char before[1024];
	size_t lb;

	if (k == X7UI_SELECT)
		return X7UI_CANCEL;
	if (k == X7UI_B && !in->text[0])
		return X7UI_CANCEL;
	snprintf(before, sizeof(before), "%s", in->text);
	lb = strlen(before);
	if (kbd_key(k, in->text, in->size, in->limit)) {
		if (chars(in->text) >= in->min)
			return X7UI_OK;
		in->err = 1;
		return -1;
	}
	/* digits only: anything else typed is taken back */
	if ((in->flags & X7UI_DIGITS) && strlen(in->text) > lb &&
	    strspn(in->text + lb, "0123456789") != strlen(in->text + lb))
		snprintf(in->text, in->size, "%s", before);
	if (strcmp(before, in->text))
		in->err = 0;
	return -1;
}

int x7ui_input(const char *title, const char *placeholder, char *text,
	       size_t size, int min, int max, int flags)
{
	struct inputdlg in;
	struct uloop d = { input_draw, input_key, NULL, &in, 0, 0 };

	if (!text || size < 2 || size > 1024)
		return X7UI_ERROR;
	text[size - 1] = 0;
	memset(&in, 0, sizeof(in));
	in.title = title;
	in.placeholder = placeholder;
	in.text = text;
	in.size = size;
	in.limit = max > 0 && (size_t)max < size ? (size_t)max : size - 1;
	if (min > 0 && (size_t)min > in.limit)
		return X7UI_ERROR;	/* it could never be done */
	in.min = min;
	in.flags = flags;
	if ((flags & X7UI_DIGITS) && strspn(text, "0123456789") != strlen(text))
		text[0] = 0;
	kbd_open(0, text);
	return run(&d);
}

/* --------------------------------------------------------------- PIN */

struct pindlg {
	const char *title;
	struct pw_state w;		/* the wheel's slots and digits */
	int len_phase;			/* the 4/5/6 length cards first */
	int wrong_seen;			/* a wrong try on this pad */
	x7ui_pin_verify verify;
	x7ui_pin_state wait_s, tries_left;
	void *ctx;
	int last_wait;			/* the cool-down's seconds then */
#ifdef X7_HEADLESS
	char last_status[64];		/* the status line last drawn */
#endif
};

static int pin_wait(struct pindlg *P)
{
	return P->wait_s ? P->wait_s(P->ctx) : 0;
}

static void pin_draw(struct uloop *d)
{
	static const char *const lw[] = { "B", "A" };
	static const char *const nw[] = { N_("BACK"), N_("CONFIRM") };
	static const char *const ll[] = { HINT_DPAD_LR, "A" };
	static const char *const nl[] = { N_("CHANGE"), N_("SET") };
	struct pindlg *P = d->ctx;
	int wait, tries, wrong;

	/* the frontend's PIN page (pinpick.c's pp_draw): its heading at
	 * (10, 80), the wheel at 140, the status at 270 */
	page_bg(NULL);
	rtl_text_start(10, 80, 20, C_INK,
		       P->len_phase ? T("4, 5 or 6 digits?") : P->title);
	if (P->len_phase) {
		pw_draw_lengths(&P->w, 150);
		draw_hints(ll, nl, 2);
		return;
	}
	pw_draw_wheel(&P->w, 140);
	wait = pin_wait(P);
	P->last_wait = wait;	/* the second drawn; the tick compares to it */
	wrong = P->wrong_seen && P->tries_left != NULL;
	tries = wait <= 0 && wrong ? P->tries_left(P->ctx) : 0;
	pw_draw_status(270, wait, tries, wrong);
#ifdef X7_HEADLESS
	{
		char line[48];

		if (pw_status_text(line, sizeof(line), wait, tries, wrong) &&
		    strcmp(line, P->last_status)) {
			snprintf(P->last_status, sizeof(P->last_status), "%s",
				 line);
			fprintf(stderr, "x7ui: pinpad status %s\n", line);
		}
	}
#endif
	draw_hints(lw, nw, 2);
}

static int pin_key(struct uloop *d, int k)
{
	struct pindlg *P = d->ctx;
	enum pw_take a;
	char digits[PW_MAX + 1];
	int r;

	if (P->len_phase) {
		a = pw_take_length(&P->w, k);
		if (a == PW_TAKE_ENTERED) {
			P->len_phase = 0;
#ifdef X7_HEADLESS
			fprintf(stderr, "x7ui: pinpad wheel %d\n",
				P->w.ndig);
#endif
		} else if (a == PW_TAKE_CANCEL) {
			return X7UI_CANCEL;
		}
		return -1;
	}
	a = pw_take_digit(&P->w, k, k == K_A || k == K_START ?
			  pin_wait(P) : 0);
	if (a == PW_TAKE_CANCEL)
		return X7UI_CANCEL;
	if (a != PW_TAKE_ENTERED)
		return -1;
	pw_digits(&P->w, digits);
	r = P->verify(P->ctx, digits);
	explicit_bzero(digits, sizeof(digits));
	if (r == X7UI_PIN_WRONG) {
		P->wrong_seen = 1;
		return -1;
	}
	return r;	/* X7UI_OK, or the result the caller closed with */
}

/* the cool-down counts down: a new second redraws the status line; the
 * drawn second is recorded by pin_draw(), so the tick keeps asking until
 * the frame is drawn */
static int pin_tick(struct uloop *d, double dt)
{
	struct pindlg *P = d->ctx;

	(void)dt;
	return !P->len_phase && pin_wait(P) != P->last_wait;
}

int x7ui_pinpad(const char *title, int ndig, x7ui_pin_verify verify,
		x7ui_pin_state wait_s, x7ui_pin_state tries_left, void *ctx)
{
	struct pindlg P;
	struct uloop d = { pin_draw, pin_key, pin_tick, &P, 0, 0 };
	int r;

	if (!verify || ndig < 0 || ndig > PW_MAX ||
	    (ndig > 0 && ndig < PW_MIN))
		return X7UI_ERROR;
	memset(&P, 0, sizeof(P));
	P.title = title && title[0] ? title : T("Enter PIN");
	P.len_phase = ndig == 0;
	P.verify = verify;
	P.wait_s = wait_s;
	P.tries_left = tries_left;
	P.ctx = ctx;
	P.last_wait = -1;
	pw_start(&P.w, P.len_phase ? PW_MIN : ndig);
#ifdef X7_HEADLESS
	if (P.len_phase)
		fprintf(stderr, "x7ui: pinpad length cards\n");
	else
		fprintf(stderr, "x7ui: pinpad wheel %d\n", P.w.ndig);
#endif
	r = run(&d);
	explicit_bzero(&P.w, sizeof(P.w));
	return r;
}

/* ------------------------------------------------------------ slider */

struct sliderdlg {
	const char *title, *label;
	int min, max, step, val;
	struct wlist wl;
};

static void slider_draw(struct uloop *d)
{
	/* ten steps at a time on the shoulders: said, as it is not seen
	 * (the letters are the buttons' printed names) */
	/* i18n: no */
	static const char *const l[] = { "L1/R1", HINT_DPAD_LR, "B", "A" };
	static const char *const n[] = { N_("FASTER"), N_("CHANGE"),
					 N_("CANCEL"), N_("CONFIRM") };
	struct sliderdlg *s = d->ctx;

	page_bg(s->title);
	/* the settings pages' slider row, focused */
	wl_begin(&s->wl, TOP);
	wl_slider(&s->wl, 1, s->label ? s->label : "", WL_NOICON, s->min,
		  s->max, s->step, s->val);
	wl_end(&s->wl);
	s->wl.scroll = s->wl.target;
	wl_draw(&s->wl);
	draw_hints(l, n, 4);
}

static int slider_key(struct uloop *d, int k)
{
	struct sliderdlg *s = d->ctx;
	/* (long long: ten steps of a step near INT_MAX do not fit an int) */
	long long v = s->val;
	int sk = rtl_key(k);

	if (k == X7UI_B)
		return X7UI_CANCEL;
	if (k == X7UI_A)
		return X7UI_OK;
	/* screen directions (docs/RTL-PLAN.md 1.4): the knob moves toward
	 * the side pressed, so right to left (min at the right) Right and
	 * R1 lower the value */
	if (sk == K_LEFT || sk == K_RIGHT)
		v += (sk == K_LEFT ? -1LL : 1LL) * s->step;
	else if (k == X7UI_L1 || k == X7UI_R1)
		v += (long long)rtl_dir(k == X7UI_R1) * 10 * s->step;
	s->val = v < s->min ? s->min : v > s->max ? s->max : (int)v;
	return -1;
}

int x7ui_slider(const char *title, const char *label, int min, int max,
		int step, int *value)
{
	struct sliderdlg s;
	struct uloop d = { slider_draw, slider_key, NULL, &s, 0, 0 };
	int r;

	if (!value || max <= min)
		return X7UI_ERROR;
	memset(&s, 0, sizeof(s));
	s.title = title;
	s.label = label;
	s.min = min;
	s.max = max;
	s.step = step > 0 ? step : 1;
	s.val = *value < min ? min : *value > max ? max : *value;
	r = run(&d);
	if (r == X7UI_OK)
		*value = s.val;
	return r;
}

/* ----------------------------------------------------------- progress */

void x7ui_progress(const char *title, const char *text, int value, int max)
{
	static const char *const l[] = { "B" };
	static const char *const n[] = { N_("CANCEL") };
	const int bx = 60, bw = 520, by = 250, bh = 8;
	char buf[32];

	if (!ui.open)
		return;
	page_bg(title);
	if (text && text[0]) {
		struct lines ls;
		int i;

		/* the box bx..bx + bw is symmetric */
		if (!lines_make(&ls, text, 16, bw)) {
			for (i = 0; i < ls.n && i < 3; i++)
				line_draw(&ls, i, bx, bw, 200 - 23 * (ls.n < 3 ?
					  ls.n - 1 - i : 2 - i), 16, C_INK);
		}
		lines_free(&ls);
	}
	gfx_round_rect(bx, by, bw, bh, bh / 2, C_SURFACE);	/* rtl: same - 60..580, symmetric */
	/* right to left the bar fills from the right, the sweep runs the
	 * other way and the percent is at the left */
	if (value >= 0 && max > 0) {
		int v = value > max ? max : value;
		int fw = (int)((long long)bw * v / max);
		int len = fw < bh ? bh : fw;	/* never thinner than round */

		if (fw > 0)
			gfx_round_rect(rtl_x(bx, len), by, len, bh, bh / 2,
				       C_FILL);
		snprintf(buf, sizeof(buf), "%d%%", (int)(100LL * v / max));
		rtl_text_end(bx + bw, by + 18, 16, C_INK2, buf);
	} else {
		/* no measure: a piece that goes to and fro */
		long long t = now_ms() % 1600;
		float p = t < 800 ? t / 800.0f : (1600 - t) / 800.0f;
		int sw = bw / 4;

		gfx_round_rect(rtl_x(bx + (int)((bw - sw) * ease_fosi(p)), sw),
			       by, sw, bh, bh / 2, C_FILL);
	}
	draw_hints(l, n, 1);
	x7ui_present();
}

int x7ui_progress_cancelled(void)
{
	int k;

	/* B only, as the header says; a stop (x7ui_stopped()) is for the
	 * caller to ask about */
	while ((k = x7ui_key(0)) >= 0)
		if (k == X7UI_B)
			return 1;
	return 0;
}

/* ------------------------------------------------------------- areas */

/* The folders an app may be granted, by the name the picker takes, and
 * the grant that opens each: x7-sandbox's storage areas, as it writes
 * them into X7_APP_AREAS (one grant can open two folders: photos and
 * screenshots, or downloads and userscripts) */
static const struct {
	const char *area, *dir, *grant;
} areas[] = {
	{ "games", "/share/roms", "games" },
	{ "saves", "/share/saves", "saves" },
	{ "photos", "/share/photos", "photos" },
	{ "screenshots", "/share/screenshots", "photos" },
	{ "music", "/share/music", "music" },
	{ "video", "/share/videos", "video" },
	{ "videos", "/share/videos", "video" },
	{ "books", "/share/books", "books" },
	{ "downloads", "/share/downloads", "other" },
	{ "userscripts", "/share/userscripts", "other" },
};

/* an app id as the platform allows it: [a-z][a-z0-9._-]{0,30} */
static int id_ok(const char *id)
{
	size_t i, n = id ? strlen(id) : 0;

	if (n < 1 || n > 31 || id[0] < 'a' || id[0] > 'z' || strstr(id, ".."))
		return 0;
	for (i = 1; i < n; i++)
		if (!strchr("abcdefghijklmnopqrstuvwxyz0123456789._-", id[i]))
			return 0;
	return 1;
}

/* root, n: the folder's path (a and b); X7UI_ERROR when it does not fit */
static int put_root(char *root, size_t n, const char *a, const char *b)
{
	int k = snprintf(root, n, "%s%s", a, b);

	if (k < 0 || (size_t)k >= n) {
		root[0] = 0;	/* never a path cut short */
		return X7UI_ERROR;
	}
	return X7UI_OK;
}

int x7ui_area(const char *area, char *root, size_t n, int *writable)
{
	const char *grants = getenv("X7_APP_AREAS"), *p, *grant;
	size_t i, al;

	if (!area || !area[0] || !root || !n)
		return X7UI_ERROR;
	if (!strcmp(area, "appdata")) {
		const char *id = getenv("X7_APP_ID");

		if (!id_ok(id))
			return X7UI_DENIED;
		/* *writable only says something when X7UI_OK comes back */
		if (put_root(root, n, "/share/appdata/", id))
			return X7UI_ERROR;
		if (writable)
			*writable = 1;
		return X7UI_OK;
	}
	for (i = 0; i < sizeof(areas) / sizeof(areas[0]); i++)
		if (!strcmp(area, areas[i].area))
			break;
	if (i == sizeof(areas) / sizeof(areas[0]) || !grants)
		return X7UI_DENIED;
	/* "games:ro,saves:rw": the grant as a whole entry, never a prefix
	 * of another */
	grant = areas[i].grant;
	al = strlen(grant);
	for (p = grants; *p; ) {
		size_t len = strcspn(p, ",");

		if (len >= al && !strncmp(p, grant, al) &&
		    (len == al || p[al] == ':')) {
			if (put_root(root, n, "", areas[i].dir))
				return X7UI_ERROR;
			if (writable)
				*writable = len == al + 3 &&
					    !strncmp(p + al, ":rw", 3);
			return X7UI_OK;
		}
		p += len;
		if (*p)
			p++;
	}
	return X7UI_DENIED;
}

/* -------------------------------------------------------- file picker */

struct entry {
	char *name;
	int dir;
};

struct picker {
	const char *title, *root, *filter;
	int save;
	char rootbuf[PATH_MAX];		/* root without a trailing "/": "" for
					   the whole file system */
	char real_root[PATH_MAX];	/* the root as the system sees it */
	size_t rrl;			/* its length; 0 for "/" itself, so that
					   "/" + "etc" is under it */
	char rel[PATH_MAX];		/* the folder shown, under root ("" the
					   root itself) */
	struct entry *e;
	int ne;
	struct x7ui_item *items;
	unsigned char *fl;
	struct rows rows;
	int first;			/* 1 in save mode: "Save here" */
	char *out;
	size_t outn;
};

static int by_kind_name(const void *a, const void *b)
{
	const struct entry *x = a, *y = b;

	if (x->dir != y->dir)
		return y->dir - x->dir;
	return strcasecmp(x->name, y->name);
}

static int match(const char *filter, const char *name)
{
	char pat[256];
	const char *p = filter;

	if (!filter || !filter[0])
		return 1;
	/* "*.nes;*.zip" or "*.nes,*.zip": any of them */
	while (*p) {
		size_t len = strcspn(p, ";,");

		if (len && len < sizeof(pat)) {
			memcpy(pat, p, len);
			pat[len] = 0;
			if (!fnmatch(pat, name, FNM_CASEFOLD))
				return 1;
		}
		p += len;
		if (*p)
			p++;
	}
	return 0;
}

/* the path as this process opens it (the test build's root before it) */
static void fs_path(const struct picker *pk, const char *rel,
		    const char *name, char *dst, size_t n)
{
	char logical[PATH_MAX * 2];

	snprintf(logical, sizeof(logical), "%s%s%s%s%s", pk->root,
		 rel[0] ? "/" : "", rel, name ? "/" : "", name ? name : "");
	path_of(dst, n, logical[0] ? logical : "/");
}

/* the real path is the root or under it */
static int under(const struct picker *pk, const char *real)
{
	return !strncmp(real, pk->real_root, pk->rrl) &&
	       (real[pk->rrl] == 0 || real[pk->rrl] == '/');
}

/* rel (and name, if any) stays under the root, links followed: 1 */
static int inside(const struct picker *pk, const char *rel, const char *name)
{
	char path[PATH_MAX * 2 + 64], real[PATH_MAX];

	fs_path(pk, rel, name, path, sizeof(path));
	if (!realpath(path, real))
		return 0;
	return under(pk, real);
}

/* The folder to start in (pk->rel, as given): under the root, links
 * followed, never above it. 0: it is there, and pk->rel is now its own name
 * under the root ("a/../b" is "b"); 1: it is not there (or not a folder),
 * so the root is shown; -1: it is, or would be, outside the root. */
static int pick_start(struct picker *pk)
{
	char tmp[PATH_MAX * 2], real[PATH_MAX], *sl;
	struct stat st;
	int depth = 0;
	const char *p;

	fs_path(pk, pk->rel, NULL, tmp, sizeof(tmp));
	if (realpath(tmp, real)) {
		if (!under(pk, real))
			return -1;
		if (stat(real, &st) || !S_ISDIR(st.st_mode)) {
			pk->rel[0] = 0;
			return 1;
		}
		snprintf(pk->rel, sizeof(pk->rel), "%s",
			 real[pk->rrl] == '/' ? real + pk->rrl + 1 : "");
		return 0;
	}
	/* Not there. Where it would be still has to be under the root: no
	 * ".." may climb out of it, and what part of it exists must not lead
	 * out through a link. */
	for (p = pk->rel; *p; ) {
		size_t len = strcspn(p, "/");

		if (len == 2 && p[0] == '.' && p[1] == '.') {
			if (--depth < 0)
				return -1;
		} else if (len && !(len == 1 && p[0] == '.')) {
			depth++;
		}
		p += len;
		if (*p)
			p++;
	}
	while ((sl = strrchr(tmp, '/')) && sl != tmp) {
		*sl = 0;
		if (realpath(tmp, real))
			return under(pk, real) ? 1 : -1;
	}
	return 1;
}

static void pick_clear(struct picker *pk)
{
	int i;

	for (i = 0; i < pk->ne; i++)
		free(pk->e[i].name);
	free(pk->e);
	free(pk->items);
	free(pk->fl);
	pk->e = NULL;
	pk->items = NULL;
	pk->fl = NULL;
	pk->ne = 0;
}

#define PICK_MAX	4000	/* entries of one folder shown */

/* read the folder rel: its folders and the files that match */
static int pick_load(struct picker *pk, int focus)
{
	char path[PATH_MAX * 2 + 64];
	struct dirent *de;
	DIR *dir;
	int cap = 0, i, k;

	pick_clear(pk);
	fs_path(pk, pk->rel, NULL, path, sizeof(path));
	dir = opendir(path);
	while (dir && (de = readdir(dir)) && pk->ne < PICK_MAX) {
		char full[PATH_MAX * 3];
		struct stat st;
		int isdir;

		if (de->d_name[0] == '.')
			continue;	/* ".", "..", and the hidden ones */
		snprintf(full, sizeof(full), "%s/%s", path, de->d_name);
		if (stat(full, &st))
			continue;
		isdir = S_ISDIR(st.st_mode);
		if (!isdir && (!S_ISREG(st.st_mode) ||
			       !match(pk->filter, de->d_name)))
			continue;
		if (pk->ne == cap) {
			int nc = cap ? cap * 2 : 64;
			struct entry *ne = realloc(pk->e,
						   (size_t)nc * sizeof(*ne));

			if (!ne)
				break;
			pk->e = ne;
			cap = nc;
		}
		pk->e[pk->ne].name = strdup(de->d_name);
		if (!pk->e[pk->ne].name)
			break;
		pk->e[pk->ne++].dir = isdir;
	}
	if (dir)
		closedir(dir);
	if (pk->ne)
		qsort(pk->e, (size_t)pk->ne, sizeof(*pk->e), by_kind_name);
	pk->first = pk->save ? 1 : 0;
	k = pk->ne + pk->first;
	pk->items = calloc((size_t)(k ? k : 1), sizeof(*pk->items));
	pk->fl = calloc((size_t)(k ? k : 1), 1);
	if (!pk->items || !pk->fl)
		return -1;
	if (pk->save)
		pk->items[0].title = T("Save here");
	for (i = 0; i < pk->ne; i++) {
		pk->items[pk->first + i].title = pk->e[i].name;
		pk->fl[pk->first + i] = pk->e[i].dir ? RF_CHEVRON : 0;
	}
	rows_init(&pk->rows, pk->items, pk->fl, k, focus, TOP + 18);
	return 0;
}

static void pick_draw(struct uloop *d)
{
	struct picker *pk = d->ctx;
	const struct x7ui_item *it = pk->rows.n ?
		&pk->items[pk->rows.focus] : NULL;
	char where[PATH_MAX + 64], buf[256];

	page_bg(pk->title);
	/* where it is, as the app knows the place: the root's name and the
	 * folders under it */
	snprintf(where, sizeof(where), "%s%s%s", pk->root, pk->rel[0] ?
		 "/" : "", pk->rel);
	if (!where[0])
		snprintf(where, sizeof(where), "/");
	gfx_text_fit(buf, sizeof(buf), 15, 600, where);
	rtl_text_start(PAD, 48, 15, C_INK2, buf);	/* the crumb's line and size */
	rows_draw(&pk->rows, T("Nothing here"));
	hints2(pk->rel[0] ? N_("BACK") : N_("CANCEL"),
	       !it ? NULL : (pk->fl[pk->rows.focus] & RF_CHEVRON) ?
	       N_("OPEN") : N_("SELECT"));
}

/* the chosen file's path for the app: root, folders, name */
static int pick_out(struct picker *pk, const char *name)
{
	int n = snprintf(pk->out, pk->outn, "%s%s%s/%s", pk->root,
			 pk->rel[0] ? "/" : "", pk->rel, name);

	if (n < 0 || (size_t)n >= pk->outn) {
		pk->out[0] = 0;	/* never a path cut short */
		return X7UI_ERROR;
	}
	return X7UI_OK;
}

static int name_ok(const char *s)
{
	return s[0] && s[0] != '.' && !strchr(s, '/') &&
	       strlen(s) <= NAME_MAX;
}

/* an existing file asked for in save mode: replace it? */
static int pick_replace(struct picker *pk, const char *name)
{
	char q[512];

	snprintf(q, sizeof(q), T("\"%s\" is there already. Replace it?"),
		 name);
	return x7ui_yesno(pk->title, q, NULL, NULL, 1);
}

static int pick_key(struct uloop *d, int k)
{
	struct picker *pk = d->ctx;
	int f = pk->rows.focus;

	if (rows_key(&pk->rows, k))
		return -1;
	if (k == X7UI_B) {
		char *sl = strrchr(pk->rel, '/');
		char was[PATH_MAX];
		int i, at = 0;

		if (!pk->rel[0])
			return X7UI_CANCEL;
		/* up one folder, the focus on the one it came from */
		snprintf(was, sizeof(was), "%s", sl ? sl + 1 : pk->rel);
		if (sl)
			*sl = 0;
		else
			pk->rel[0] = 0;
		if (pick_load(pk, 0))
			return X7UI_ERROR;
		for (i = 0; i < pk->ne; i++)
			if (pk->e[i].dir && !strcmp(pk->e[i].name, was))
				at = pk->first + i;
		pk->rows.focus = at;
		rows_follow(&pk->rows);
		pk->rows.scroll = pk->rows.target;
		return -1;
	}
	if (k != X7UI_A || !pk->rows.n)
		return -1;
	if (f < pk->first) {
		/* "Save here": a name for the new file */
		char name[NAME_MAX + 1] = "";
		char path[PATH_MAX * 3];
		struct stat st;
		int r;

		for (;;) {
			r = x7ui_input(T("File name"), T("File name"), name,
				       sizeof(name), 1, NAME_MAX, 0);
			if (r != X7UI_OK)
				return r == X7UI_STOPPED ? r : -1;
			if (name_ok(name))
				break;
			x7ui_msgbox(pk->title, T("That name cannot be used"),
				    NULL);
		}
		fs_path(pk, pk->rel, name, path, sizeof(path));
		if (!stat(path, &st)) {
			if (S_ISDIR(st.st_mode)) {
				x7ui_msgbox(pk->title,
					    T("That name cannot be used"), NULL);
				return -1;
			}
			r = pick_replace(pk, name);
			if (r == X7UI_STOPPED)
				return r;
			if (r != X7UI_OK)
				return -1;
		}
		return pick_out(pk, name);
	}
	f -= pk->first;
	if (!inside(pk, pk->rel, pk->e[f].name))
		return -1;	/* a link out of the area: not followed */
	if (pk->e[f].dir) {
		size_t l = strlen(pk->rel);

		if (l + 1 + strlen(pk->e[f].name) >= sizeof(pk->rel))
			return -1;
		snprintf(pk->rel + l, sizeof(pk->rel) - l, "%s%s",
			 l ? "/" : "", pk->e[f].name);
		ripple_cancel();
		return pick_load(pk, 0) ? X7UI_ERROR : -1;
	}
	if (pk->save) {
		int r = pick_replace(pk, pk->e[f].name);

		if (r != X7UI_OK)
			return r == X7UI_STOPPED ? r : -1;
	}
	return pick_out(pk, pk->e[f].name);
}

static int pick_tick(struct uloop *d, double dt)
{
	struct picker *pk = d->ctx;

	return rows_tick(&pk->rows, dt);
}

int x7ui_pick(const char *title, const char *root, const char *start,
	      const char *filter, int save, char *out, size_t n)
{
	struct picker *pk;
	struct uloop d = { pick_draw, pick_key, pick_tick, NULL, 0, 0 };
	char path[PATH_MAX * 2];
	size_t rl;
	int r;

	if (!root || root[0] != '/' || !out || !n)
		return X7UI_ERROR;
	pk = calloc(1, sizeof(*pk));
	if (!pk)
		return X7UI_ERROR;
	pk->title = title;
	/* the root without its trailing "/" ("/" itself becomes "") */
	if (snprintf(pk->rootbuf, sizeof(pk->rootbuf), "%s", root) >=
	    (int)sizeof(pk->rootbuf)) {
		free(pk);
		return X7UI_ERROR;
	}
	rl = strlen(pk->rootbuf);
	while (rl && pk->rootbuf[rl - 1] == '/')
		pk->rootbuf[--rl] = 0;
	pk->root = pk->rootbuf;
	pk->filter = filter;
	pk->save = save;
	pk->out = out;
	pk->outn = n;
	path_of(path, sizeof(path), pk->root[0] ? pk->root : "/");
	if (!realpath(path, pk->real_root)) {
		free(pk);
		return X7UI_DENIED;
	}
	pk->rrl = strlen(pk->real_root);
	if (pk->rrl == 1)
		pk->rrl = 0;
	if (start && start[0]) {
		while (*start == '/')
			start++;
		if (snprintf(pk->rel, sizeof(pk->rel), "%s", start) >=
		    (int)sizeof(pk->rel)) {
			free(pk);
			return X7UI_DENIED;
		}
		rl = strlen(pk->rel);
		while (rl && pk->rel[rl - 1] == '/')
			pk->rel[--rl] = 0;
		if (pk->rel[0]) {
			int s = pick_start(pk);

			if (s < 0) {
				free(pk);
				return X7UI_DENIED;
			}
			if (s > 0)
				pk->rel[0] = 0;	/* not there: the root */
		}
	}
	d.ctx = pk;
	r = pick_load(pk, 0) ? X7UI_ERROR : run(&d);
	pick_clear(pk);
	free(pk);
	return r;
}

/* -------------------------------------------------------------- toast */

/* a pause that reads no button (the test build's clock moves by it) */
static void nap(int ms)
{
	if (ms < 1)
		ms = 1;
#ifdef X7_HEADLESS
	/* one step of the clock, as a button wait takes; the script goes on
	 * (waits, snapshots), the buttons stay in it */
	(void)ms;
	vm_now += 16;
	input_script_tick();
#else
	usleep((useconds_t)ms * 1000);
#endif
}

/* The toast goes over what the app has on its canvas now (a copy of it is
 * kept), and the canvas is the app's own again when it ends: the next
 * x7ui_present() shows the app's screen, not the toast and not the page the
 * app was started from. Without wait it takes none of the app's buttons
 * (they stay for its next x7ui_key()); with wait the one that ends it is
 * taken. */
int x7ui_toast(const char *text, int ms, int wait)
{
	uint16_t *under;
	long long from, until;
	int last_a = -1, r = X7UI_OK;

	if (!ui.open || !text)
		return X7UI_ERROR;
	under = malloc((size_t)640 * 480 * 2);
	if (!under)
		return X7UI_ERROR;
	memcpy(under, gfx_hi[0], (size_t)640 * 480 * 2);
	if (ms <= 0)
		ms = 2000;
	from = now_ms();
	until = wait ? LLONG_MAX / 2 : from + ms;
	for (;;) {
		long long t = now_ms();
		int a, w, k;

		if (stop_flag) {
			r = X7UI_STOPPED;
			break;
		}
		if (t >= until)
			break;
		a = toast_alpha_at(from, until);
		/* fading: every frame; shown: a look now and then at the
		 * pill, every frame again once the fade-out is near */
		w = a < 32 || until - t < 400 ? 16 : 100;
		if (x7ui_pill_tick(&w) || a != last_a) {
			gfx_set_clip(0, 0, 640, 480);
			memcpy(gfx_hi[0], under, (size_t)640 * 480 * 2);
			toast_draw_at(text, a, C_SURFACE, C_INK);
			overlay_draw_if_up();
			show();
			last_a = a;
		}
		if (!wait) {
			nap(w);
			continue;
		}
		k = key_in(w, 0);
		if (k >= 0 && until > t + 200) {
			/* a button: it fades out from now */
			until = now_ms() + 200;
			from = now_ms() - 1000;
		}
#ifdef X7_HEADLESS
		/* a test that has run out of buttons ends the wait */
		if (script_done() && until > now_ms() + 200)
			until = now_ms() + 200;
#endif
	}
	/* the app's screen back, on the canvas and on the screen */
	gfx_set_clip(0, 0, 640, 480);
	memcpy(gfx_hi[0], under, (size_t)640 * 480 * 2);
	free(under);
	x7ui_present();
	return r;
}

/* ---------------------------------------------------- the text viewer */

struct textdlg {
	const char *title;
	struct lines ls;
	float scroll, target;
	struct glide glide;
};

#define TV_TOP		TOP
#define TV_BOTTOM	440
#define TV_W		(640 - 2 * PAD - 8)	/* the text's box: PAD from
						   the start side, room for
						   the scroll bar at the end */

static int tv_max(const struct textdlg *t)
{
	int m = t->ls.n * LH - (TV_BOTTOM - TV_TOP);

	return m > 0 ? m : 0;
}

static void text_draw(struct uloop *d)
{
	static const char *const l[] = { "B" };
	static const char *const n[] = { N_("CLOSE") };
	struct textdlg *t = d->ctx;
	int y0 = TV_TOP - (int)(t->scroll + 0.5f), i;

	page_bg(t->title);
	gfx_set_clip(0, TV_TOP, 640, TV_BOTTOM);
	for (i = (int)t->scroll / LH; i >= 0 && i < t->ls.n; i++) {
		int y = y0 + i * LH;

		if (y >= TV_BOTTOM)
			break;
		line_draw(&t->ls, i, rtl_x(PAD, TV_W), TV_W, y, 16, C_INK);
	}
	gfx_set_clip(0, 0, 640, 480);
	if (t->ls.n * LH > TV_BOTTOM - TV_TOP) {
		int vh = TV_BOTTOM - TV_TOP, total = t->ls.n * LH;
		int th = vh * vh / total < 24 ? 24 : vh * vh / total;
		int ty = TV_TOP + (int)((float)(vh - th) * t->scroll /
					(float)(total - vh) + 0.5f);

		gfx_round_rect(rtl_x(640 - 5, 3), ty, 3, th, 1, C_INK3);
	}
	draw_hints(l, n, 1);
}

static int text_key(struct uloop *d, int k)
{
	struct textdlg *t = d->ctx;
	/* (Left/Right and L1/R1 page up and down: not sides, so the same
	 * right to left) */
	int page = (TV_BOTTOM - TV_TOP) / LH - 1;
	float v = t->target;

	if (k == X7UI_B || k == X7UI_A)
		return X7UI_OK;
	if (k == X7UI_UP || k == X7UI_DOWN)
		v += (k == X7UI_UP ? -3 : 3) * LH;
	else if (k == X7UI_LEFT || k == X7UI_L1)
		v -= page * LH;
	else if (k == X7UI_RIGHT || k == X7UI_R1)
		v += page * LH;
	if (v > tv_max(t))
		v = (float)tv_max(t);
	if (v < 0)
		v = 0;
	t->target = v;
	return -1;
}

static int text_tick(struct uloop *d, double dt)
{
	struct textdlg *t = d->ctx;

	return glide_step(&t->glide, &t->scroll, t->target, dt, EASE_SCROLL);
}

int x7ui_text_view(const char *title, const char *text)
{
	struct textdlg t;
	struct uloop d = { text_draw, text_key, text_tick, &t, 0, 0 };
	int r;

	memset(&t, 0, sizeof(t));
	t.title = title;
	if (lines_make(&t.ls, text ? text : "", 16, TV_W)) {
		lines_free(&t.ls);
		return X7UI_ERROR;
	}
	r = run(&d);
	lines_free(&t.ls);
	return r;
}

/* -------------------------------------------------------------- image */

struct imgdlg {
	const char *title;
	int w, h, colour;	/* colour: .x7c, else an .x7i mask */
	uint8_t *data;		/* w*h coverage bytes, or w*h RGB565 LE */
};

/* "X7I1"/"X7C1", u16 w, u16 h (little-endian), then the pixels. 0 */
static int img_read(const char *path, struct imgdlg *im)
{
	unsigned char hd[8];
	size_t px, need;
	FILE *f = fopen(path, "rbe");
	int ok = 0;

	if (!f)
		return -1;
	if (fread(hd, 1, 8, f) == 8 &&
	    (!memcmp(hd, "X7I1", 4) || !memcmp(hd, "X7C1", 4))) {
		im->colour = hd[2] == 'C';
		im->w = hd[4] | hd[5] << 8;
		im->h = hd[6] | hd[7] << 8;
		px = (size_t)im->w * (size_t)im->h;
		need = px * (im->colour ? 2 : 1);
		if (im->w > 0 && im->h > 0 && im->w <= 640 && im->h <= 480 &&
		    (im->data = malloc(need)) &&
		    fread(im->data, 1, need, f) == need)
			ok = 1;
	}
	fclose(f);
	if (!ok) {
		free(im->data);
		im->data = NULL;
	}
	return ok ? 0 : -1;
}

static void img_draw(struct uloop *d)
{
	static const char *const l[] = { "B" };
	static const char *const n[] = { N_("CLOSE") };
	struct imgdlg *im = d->ctx;
	/* nearest-neighbour, the whole picture in 600 x 370; a small icon
	 * grows by whole steps so its pixels stay square */
	float sx = 600.0f / im->w, sy = 370.0f / im->h;
	float s = sx < sy ? sx : sy;
	int dw, dh, x0, y0, x, y;

	if (s >= 1.0f)
		s = (float)(int)s > 8 ? 8 : (float)(int)s;
	dw = (int)(im->w * s);
	dh = (int)(im->h * s);
	if (dw < 1)
		dw = 1;
	if (dh < 1)
		dh = 1;
	x0 = 320 - dw / 2;
	y0 = TOP + (440 - TOP - dh) / 2;
	page_bg(im->title);
	if (!im->colour) {
		/* the themed icon's look: the accent on a surface square */
		uint8_t *m = malloc((size_t)dw * (size_t)dh);

		gfx_round_rect(x0 - 12, y0 - 12, dw + 24, dh + 24, 16,	/* rtl: same - centred */
			       C_SURFACE);
		if (m) {
			for (y = 0; y < dh; y++)
				for (x = 0; x < dw; x++)
					m[(size_t)y * dw + x] = im->data[
						(size_t)(y * im->h / dh) * im->w +
						(size_t)(x * im->w / dw)];
			gfx_mask(x0, y0, dw, dh, C_ACCENT, m);	/* rtl: same - centred, a picture */
			free(m);
		}
	} else {
		for (y = 0; y < dh; y++) {
			const uint8_t *row = im->data +
				(size_t)(y * im->h / dh) * im->w * 2;

			for (x = 0; x < dw; x++) {
				size_t o = (size_t)(x * im->w / dw) * 2;

				gfx_hi[y0 + y][x0 + x] =
					(uint16_t)(row[o] | row[o + 1] << 8);
			}
		}
	}
	draw_hints(l, n, 1);
}

static int img_key(struct uloop *d, int k)
{
	(void)d;
	return k == X7UI_A || k == X7UI_B ? X7UI_OK : -1;
}

int x7ui_image(const char *title, const char *path)
{
	struct imgdlg im;
	struct uloop d = { img_draw, img_key, NULL, &im, 0, 0 };
	int r;

	memset(&im, 0, sizeof(im));
	im.title = title;
	if (!path || img_read(path, &im))
		return X7UI_DENIED;
	r = run(&d);
	free(im.data);
	return r;
}

/* --------------------------------------------------------------- wait */

struct waitdlg {
	const char *text;
	struct lines ls;
	int key, got;
};

static void wait_draw(struct uloop *d)
{
	static const char *const n[] = { N_("CONTINUE") };
	struct waitdlg *w = d->ctx;
	const char *l[1];
	int i, shown = w->ls.n < 12 ? w->ls.n : 12;
	int y = 220 - shown * 26 / 2;	/* centred on the lines drawn */

	page_bg(NULL);
	for (i = 0; i < w->ls.n && i < 12; i++) {
		char buf[1024];
		int len = w->ls.len[i] < 1023 ? w->ls.len[i] : 1023;

		memcpy(buf, w->ls.s[i], (size_t)len);
		buf[len] = 0;
		gfx_text_center(320, y + 26 * i, 20, C_INK, buf);
	}
	if (w->key < 0) {
		gfx_text_center(320, y + 26 * i + 16, 15, C_INK2,
				T("Press any button"));
	} else {
		l[0] = x7ui_key_name(w->key);
		draw_hints(l, n, 1);
	}
}

static int wait_key(struct uloop *d, int k)
{
	struct waitdlg *w = d->ctx;

	if (w->key >= 0 && k != w->key)
		return k == X7UI_B ? X7UI_CANCEL : -1;
	w->got = k;
	return X7UI_OK;
}

int x7ui_wait(const char *text, int key, int ms, int *got)
{
	struct waitdlg w;
	struct uloop d = { wait_draw, wait_key, NULL, &w, ms > 0 ? ms : 0, 0 };
	int r;

	/* L2 and R2 never reach an app (docs/APP-PLATFORM.md): a wait for one
	 * would never end */
	if (key == X7UI_L2 || key == X7UI_R2)
		return X7UI_ERROR;
	memset(&w, 0, sizeof(w));
	w.text = text;
	w.key = key >= 0 && key < X7UI_NKEYS ? key : -1;
	w.got = -1;
	if (lines_make(&w.ls, text ? text : "", 20, 560)) {
		lines_free(&w.ls);
		return X7UI_ERROR;
	}
	if (!text || !text[0])
		w.ls.n = 0;
	r = run(&d);
	lines_free(&w.ls);
	if (got)
		*got = w.got;
	return r;
}
