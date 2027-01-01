// SPDX-License-Identifier: GPL-3.0-or-later
/* gamepad - Developer options > Gamepad tester. */
#include <stdio.h>
#include <string.h>

#include "gamepad.h"
#include "frameclock.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "mirror.h"
#include "theme.h"

struct pad_btn {
	int key;
	const char *label;
	int x, y, w, h;
	int circle;
};

static const struct pad_btn btn[] = {
	{ K_L1, "L1", 64, 80, 80, 26, 0 },
	{ K_R1, "R1", 196, 80, 80, 26, 0 },
	{ K_L2, "L2", 64, 110, 80, 22, 0 },
	{ K_R2, "R2", 196, 110, 80, 22, 0 },
	{ K_UP, "U", 84, 227, 28, 28, 0 },
	{ K_LEFT, "L", 56, 255, 28, 28, 0 },
	{ K_RIGHT, "R", 112, 255, 28, 28, 0 },
	{ K_DOWN, "D", 84, 283, 28, 28, 0 },
	{ K_X, "X", 232, 215, 36, 36, 1 },
	{ K_Y, "Y", 197, 255, 36, 36, 1 },
	{ K_A, "A", 267, 255, 36, 36, 1 },
	{ K_B, "B", 232, 295, 36, 36, 1 },
	{ K_START, "START", 143, 233, 50, 22, 0 },
	{ K_SELECT, "SELECT", 143, 263, 50, 22, 0 },
	{ -1, "FN", 143, 293, 50, 22, 0 },
};
#define BTN_N	((int)(sizeof(btn) / sizeof(btn[0])))
#define LAST_NONE	-2
_Static_assert(BTN_N == K_COUNT + 1, "gamepad button map");

static unsigned char tested[K_COUNT], blocked[K_COUNT], shown[K_COUNT];
static int fn_tested, fn_blocked, fn_shown;
static int page_up, dirty, last_key = LAST_NONE, b_exit, shown_ndev = -1;
static long long b_since;
static unsigned long long last_seq;

static const char *label_of(int key)
{
	int i;

	for (i = 0; i < BTN_N; i++)
		if (btn[i].key == key)
			return btn[i].label;
	return "?";
}

static int tested_n(void)
{
	int i, n = fn_tested;

	for (i = 0; i < K_COUNT; i++)
		n += tested[i] != 0;
	return n;
}

static void note_key(int k)
{
	unsigned long long seq;

	if (k < 0 || k >= K_COUNT || blocked[k])
		return;
	seq = input_press_seq(k);
	if (seq > last_seq) {
		last_key = k;
		last_seq = seq;
	}
	dirty = 1;
	if (!tested[k]) {
		tested[k] = 1;
		fprintf(stderr, "x7fe: gamepad tested %s %d/%d\n",
			label_of(k), tested_n(), K_COUNT + 1);
	}
}

static void note_fn(void)
{
	unsigned long long seq;

	if (fn_blocked)
		return;
	seq = input_press_seq(-1);
	if (seq > last_seq) {
		last_key = -1;
		last_seq = seq;
	}
	dirty = 1;
	if (!fn_tested) {
		fn_tested = 1;
		fprintf(stderr, "x7fe: gamepad tested FN %d/%d\n",
			tested_n(), K_COUNT + 1);
	}
}

static void pad_build(struct page *p)
{
	int k;

	if (page_up)
		return;
	page_up = 1;
	input_edges_clear();
	b_since = -1;
	b_exit = 0;
	for (k = 0; k < K_COUNT; k++)
		blocked[k] = shown[k] = (unsigned char)input_held(k);
	fn_blocked = fn_shown = input_fn_held();
	shown_ndev = input_ndev();
	dirty = 1;
	fprintf(stderr, "x7fe: gamepad open devices %d tested %d/%d\n",
		shown_ndev, tested_n(), K_COUNT + 1);
}

static void pad_leave(struct page *p)
{
	page_up = 0;
}

static int pad_key(struct page *p, int k)
{
	if (k < 0 || k >= K_COUNT)
		return 0;
	/* A fresh tap may be queued before the frame that takes its release. */
	if (blocked[k] && input_peek_release(k))
		blocked[k] = 0;
	note_key(k);
	return 1;
}

static int pad_anim(struct page *p, double dt)
{
	int change = dirty;
	int k, down, ndev, fn_press, fn_release;
	int released[K_COUNT] = {0};

	dirty = 0;
	ndev = input_ndev();
	if (ndev != shown_ndev) {
		shown_ndev = ndev;
		change = 1;
	}
	for (k = 0; k < K_COUNT; k++) {
		released[k] = input_take_release(k);
		down = input_held(k);
		if (released[k] && blocked[k]) {
			blocked[k] = 0;
			change = 1;
		}
		if (down != shown[k]) {
			shown[k] = (unsigned char)down;
			change = 1;
		}
		if (!down) {
			if (blocked[k]) {
				blocked[k] = 0;
				change = 1;
			}
		} else if (!blocked[k] && !tested[k]) {
			note_key(k);
			change = 1;
		}
	}
	/* B is tested on the press; only a one-second hold leaves the page. A
	 * release edge restarts the hold even when B is already down again. */
	down = input_held(K_B);
	if (released[K_B])
		b_since = -1;
	if (!down || blocked[K_B])
		b_since = -1;
	else {
		long long now = now_ms();

		if (b_since < 0)
			b_since = now;
		if (!b_exit && now - b_since >= 1000) {
			b_exit = 1;
			fprintf(stderr, "x7fe: gamepad exit after hold B\n");
			nav_pop();
			return 1;
		}
	}
	/* FN has no key event: press edges catch taps between frames. The newest
	 * press updates the last button; only the first FN press adds to the count. */
	fn_press = input_take_fn_press();
	fn_release = input_take_fn_release();
	down = input_fn_held();
	if (fn_release && fn_blocked) {
		fn_blocked = 0;
		change = 1;
	}
	if (down != fn_shown) {
		fn_shown = down;
		change = 1;
	}
	if (!down) {
		if (fn_blocked) {
			fn_blocked = 0;
			change = 1;
		}
	}
	if (fn_press && !fn_blocked) {
		for (; fn_press > 0; fn_press--)
			note_fn();
		change = 1;
	}
	return change;
}

static void draw_btn(const struct pad_btn *b)
{
	int down = b->key < 0 ? input_fn_held() : input_held(b->key);
	int was = b->key < 0 ? fn_tested : tested[b->key];
	uint16_t edge = down || was ? C_ACCENT : C_BORDER;
	uint16_t fill = down ? C_FILL : was ? C_SURFACE : C_PANEL;
	uint16_t ink = down ? C_ONACC : was ? C_ACCENT : C_INK2;
	int cx = b->x + b->w / 2;
	int size = b->circle ? 16 : b->w >= 70 ? 13 : 12;
	int r = b->w < 40 ? 4 : 8;

	if (b->circle) {
		gfx_circle(cx, b->y + b->h / 2, b->w / 2, edge);
		gfx_circle(cx, b->y + b->h / 2, b->w / 2 - 3, fill);
	} else {
		gfx_round_rect(b->x, b->y, b->w, b->h, r, edge);
		gfx_round_rect(b->x + 2, b->y + 2, b->w - 4, b->h - 4, r - 2, fill);
	}
	gfx_text_center(cx, b->y + (b->h - size) / 2, size, ink, b->label);
}

static void draw_body(void)
{
	int i, j;

	gfx_round_rect(35, 78, 276, 352, 28, C_BORDER);
	gfx_round_rect(37, 80, 272, 348, 26, C_SURFACE);
	gfx_round_rect(330, 78, 280, 352, 18, C_BORDER);
	gfx_round_rect(332, 80, 276, 348, 16, C_PANEL);
	gfx_round_rect(55, 143, 230, 60, 8, C_BORDER);
	gfx_round_rect(57, 145, 226, 56, 6, C_PANEL);
	gfx_text_center(170, 161, 20, C_INK2, T("R36S"));
	for (i = 0; i < 3; i++)
		for (j = 0; j < 4; j++)
			gfx_fill(146 + j * 12, 214 + i * 6, 8, 2, C_INK2);
	gfx_round_rect(84, 255, 28, 28, 4, C_BORDER);
	gfx_round_rect(86, 257, 24, 24, 3, C_SURFACE);
	for (i = 0; i < 2; i++) {
		int cx = i ? 240 : 100;

		gfx_circle(cx, 393, 34, C_BORDER);
		gfx_circle(cx, 393, 30, C_SURFACE);
		gfx_circle(cx, 393, 19, C_BORDER);
		gfx_circle(cx, 393, 16, C_PANEL);
	}
	gfx_text_center(173, 434, 11, C_INK2, T("Analog sticks not tested"));
}

static void pad_draw(struct page *p)
{
	char buf[96], fit[96];
	int i, n = tested_n();

	gfx_set_clip(0, 0, 640, 480);
	draw_body();
	for (i = 0; i < BTN_N; i++)
		draw_btn(&btn[i]);
	snprintf(buf, sizeof(buf), T("Tested: %d/%d"), n, K_COUNT + 1);
	gfx_text_fit(fit, sizeof(fit), 24, 240, buf);
	gfx_text_center(470, 170, 24, n == K_COUNT + 1 ? C_ACCENT : C_INK, fit);
	gfx_round_rect(350, 215, 240, 8, 4, C_BORDER);
	if (n) {
		int w = 240 * n / (K_COUNT + 1);
		int x = rtl_on() ? 590 - w : 350;

		gfx_round_rect(x, 215, w, 8, 4, C_ACCENT);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: gamepad progress %d %d\n", x, w);
#endif
	}
	if (last_key == LAST_NONE)
		snprintf(buf, sizeof(buf), "%s", T("Press each button to test it"));
	else
		snprintf(buf, sizeof(buf), T("Last button: %s"), label_of(last_key));
	gfx_text_fit(fit, sizeof(fit), 17, 240, buf);
	gfx_text_center(470, 255, 17, C_INK2, fit);
	snprintf(buf, sizeof(buf), T("Input devices: %d"), input_ndev());
	gfx_text_fit(fit, sizeof(fit), 16, 240, buf);
	gfx_text_center(470, 300, 16, C_INK2, fit);
}

static int pad_hints(struct page *p, const char *const **letters,
		     const char *const **labels)
{
	static const char *const l[] = { "B" };
	static const char *const n[] = { N_("HOLD TO EXIT") };

	*letters = l;
	*labels = n;
	return 1;
}

const struct page_def pd_gamepad = {
	.name = N_("Gamepad tester"),
	.build = pad_build,
	.key = pad_key,
	.draw = pad_draw,
	.hints = pad_hints,
	.anim = pad_anim,
	.leave = pad_leave,
	.flags = PF_SHOULDERS,
};
