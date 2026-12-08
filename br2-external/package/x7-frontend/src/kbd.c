// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * kbd - the on-screen keyboard shared by the Search and Rename pages:
 * five rows of round-rect keys (radius 8) over the bottom of the
 * screen. The keys are grey; the focused one is the soft purple with
 * its text in the accent colour. The D-pad moves the focus (it wraps
 * left and right within a row, and moves between rows keeping the
 * column as close as possible for the wide keys; it does not wrap
 * vertically - the input layer's auto-repeat applies as everywhere),
 * A presses the focused key, B deletes, Y types a space, START is
 * DONE.
 */
#define _GNU_SOURCE
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "input.h"
#include "kbd.h"

#define K_C_BLACK	((uint16_t)0)
#define K_C_ACCENT	RGB(0x4F, 0x43, 0xAE)
#define K_C_TRIG	RGB(0xB5, 0xB6, 0xE4)
#define K_C_GREY	RGB(0xD9, 0xD9, 0xD9)

#define KEY_W		56
#define KEY_H		24
#define GAP		4
#define PITCH		(KEY_W + GAP)	/* 60: one column */
#define ROW_PITCH	28
#define KBD_X		20
#define KBD_Y		312
#define N_KEYS		43		/* 4 rows of 10 + 3 wide keys */

/* the focus: 0..39 are the ten keys of a row (row = f / 10, column =
 * f % 10), 40..42 the wide keys SPACE, DELETE, DONE; focus_on says
 * whether the focus is on the keys or on the results above them */
static int focus;
static int focus_on = 1;
/* bumped by every kbd_key() the keyboard acted on (the focus moved, a
 * character was typed or deleted): the Search page watches it to know
 * whether it has to redraw */
static int seq;

static const char row_chars[4][11] = {
	"1234567890",
	"ABCDEFGHIJ",
	"KLMNOPQRST",
	"UVWXYZ-'&.",
};
static const char *const wide_labels[3] = { "SPACE", "DELETE", "DONE" };
/* the wide keys start at column 0, 4 and 7 and span 4, 3 and 3 columns */
static const int wide_col[3] = { 0, 4, 7 };
static const int wide_span[3] = { 4, 3, 3 };

void kbd_open(void)
{
	focus = 0;
	focus_on = 1;
}

void kbd_focus(int on)
{
	focus_on = on;
}

int kbd_focus_on(void)
{
	return focus_on;
}

int kbd_seq(void)
{
	return seq;
}

/* the box of the focused key: its x, y and width */
static void key_box(int f, int *x, int *y, int *w)
{
	if (f < 40) {
		*x = KBD_X + (f % 10) * PITCH;
		*y = KBD_Y + (f / 10) * ROW_PITCH;
		*w = KEY_W;
	} else {
		int i = f - 40;

		*x = KBD_X + wide_col[i] * PITCH;
		*y = KBD_Y + 4 * ROW_PITCH;
		*w = wide_span[i] * KEY_W + (wide_span[i] - 1) * GAP;
	}
}

/* the column a wide key sits over (its centre, the closest column; a
 * tie goes to the smaller column number): for Up from the wide row */
static int wide_column(int w)
{
	int cx, i, best = 0, bd = 1 << 30;
	int x, y, bw;

	key_box(40 + w, &x, &y, &bw);
	cx = x + bw / 2;
	for (i = 0; i < 10; i++) {
		int d = abs(cx - (KBD_X + i * PITCH + KEY_W / 2));

		if (d < bd) {
			bd = d;
			best = i;
		}
	}
	return best;
}

/* the focus the D-pad move lands on (the same focus when the move does
 * not apply: no vertical wrap) */
static int kbd_move(int f, int k)
{
	if (k == K_LEFT || k == K_RIGHT) {
		int d = k == K_RIGHT ? 1 : -1;

		if (f < 40) {
			int c = (f % 10 + d + 10) % 10;

			return f / 10 * 10 + c;
		}
		return 40 + (f - 40 + d + 3) % 3;
	}
	if (k == K_DOWN) {
		if (f < 30)
			return f + 10;
		if (f < 40) {
			/* the column of the key above decides which
			 * wide key the move lands on */
			int c = f % 10;

			return 40 + (c <= 3 ? 0 : c <= 6 ? 1 : 2);
		}
		return f;
	}
	if (k == K_UP) {
		if (f >= 40)
			return 30 + wide_column(f - 40);
		if (f >= 10)
			return f - 10;
		return f;
	}
	return f;
}

/* append c to text, at most limit bytes (the buffer holds more) */
static void kbd_type(char *text, size_t textn, size_t limit, char c)
{
	size_t l = strlen(text);

	if (l >= limit || l + 1 >= textn)
		return;
	text[l] = c;
	text[l + 1] = 0;
}

/* a letter follows the text: uppercase when the text is empty or ends
 * with a space (so "super mario" is typed as "Super Mario"), the rest
 * lowercase; the key caps show uppercase either way */
static char kbd_letter(char c, const char *text)
{
	size_t l = strlen(text);

	if (c >= 'A' && c <= 'Z') {
		if (l == 0 || text[l - 1] == ' ')
			return c;
		return (char)(c + 32);
	}
	return c;
}

/* remove the whole last code point: the continuation bytes (10xxxxxx)
 * go with their lead byte */
static void kbd_delete(char *text)
{
	size_t l = strlen(text);

	if (!l)
		return;
	l--;
	while (l > 0 && ((unsigned char)text[l] & 0xC0) == 0x80)
		l--;
	text[l] = 0;
}

int kbd_key(int k, char *text, size_t textn, size_t limit)
{
	size_t l0 = strlen(text);

	if (k == K_LEFT || k == K_RIGHT || k == K_UP || k == K_DOWN) {
		int f = kbd_move(focus, k);

		if (f != focus) {
			focus = f;
			seq++;
		}
		return 0;
	}
	if (k == K_A) {
		if (focus >= 40) {
			int w = focus - 40;

			if (w == 2)
				return 1;	/* DONE */
			if (w == 1)
				kbd_delete(text);
			else
				kbd_type(text, textn, limit, ' ');
			if (strlen(text) != l0)
				seq++;
			return 0;
		}
		kbd_type(text, textn, limit,
			 kbd_letter(row_chars[focus / 10][focus % 10],
				   text));
		if (strlen(text) != l0)
			seq++;
		return 0;
	}
	if (k == K_B) {
		kbd_delete(text);
		if (strlen(text) != l0)
			seq++;
		return 0;
	}
	if (k == K_Y) {
		kbd_type(text, textn, limit, ' ');
		if (strlen(text) != l0)
			seq++;
		return 0;
	}
	if (k == K_START)
		return 1;	/* START is DONE */
	return 0;
}

void kbd_draw(void)
{
	int f;

	for (f = 0; f < N_KEYS; f++) {
		int x, y, w, foc = focus_on && f == focus;
		char buf[2];
		const char *label;

		key_box(f, &x, &y, &w);
		gfx_round_rect(x, y, w, KEY_H, 8, foc ? K_C_TRIG : K_C_GREY);
		if (f < 40) {
			buf[0] = row_chars[f / 10][f % 10];
			buf[1] = 0;
			label = buf;
		} else {
			label = wide_labels[f - 40];
		}
		gfx_text_center(x + w / 2, y + (KEY_H - 16) / 2 - 1, 16,
			       foc ? K_C_ACCENT : K_C_BLACK, label);
	}
}