// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * pinwheel - the console's PIN digit wheel and its status line, shared by
 * the frontend's PIN pages (pinpick.c) and libx7ui's x7ui_pinpad().
 * docs/SECURITY.md 3.4 describes the shape; the drawing and the keys are
 * here once, in the frontend's style (a row of slots, the focused one lit,
 * the length cards of a new PIN, and the cool-down / tries-left line).
 *
 * Right to left (docs/RTL-PLAN.md 1.3): the digit wheel stays left to
 * right - a PIN is a number, typed and read left to right like the digits
 * on the slots - so its slots keep their places and Left/Right stay the
 * screen's (which they are anyway on an unmirrored row). The length cards
 * are a choice, not a number: their order mirrors (4 digits at the right)
 * and Left/Right go through rtl_key().
 */
/* rtl: mirrored */
#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "mirror.h"
#include "pinwheel.h"
#include "theme.h"

void pw_start(struct pw_state *s, int ndig)
{
	int i;

	memset(s, 0, sizeof(*s));
	s->ndig = ndig;
	for (i = 0; i < PW_MAX; i++) {
		s->dig[i] = -1;
		s->first[i] = -1;
	}
	s->field = 0;
	s->len_sel = 0;
}

void pw_clear(struct pw_state *s)
{
	int i;

	for (i = 0; i < PW_MAX; i++)
		s->dig[i] = -1;
	s->field = 0;
}

int pw_move(struct pw_state *s, int k)
{
	/* rtl: screen */
	switch (k) {
	case K_LEFT:
		if (s->field > 0)
			s->field--;
		return 1;
	case K_RIGHT:
		if (s->field < s->ndig - 1)
			s->field++;
		return 1;
	case K_UP:
		s->dig[s->field] = s->dig[s->field] < 0 ? 0 :
				    (s->dig[s->field] + 1) % 10;
		return 1;
	case K_DOWN:
		s->dig[s->field] = s->dig[s->field] < 0 ? 9 :
				    (s->dig[s->field] + 9) % 10;
		return 1;
	}
	return 0;
}

int pw_full(const struct pw_state *s)
{
	int i;

	for (i = 0; i < s->ndig; i++)
		if (s->dig[i] < 0)
			return 0;
	return 1;
}

void pw_digits(const struct pw_state *s, char *out)
{
	int i;

	for (i = 0; i < s->ndig; i++)
		out[i] = (char)('0' + s->dig[i]);
	out[s->ndig] = '\0';
}

void pw_keep_first(struct pw_state *s)
{
	memcpy(s->first, s->dig, sizeof(s->first));
}

int pw_match_first(const struct pw_state *s)
{
	int i;

	for (i = 0; i < s->ndig; i++)
		if (s->dig[i] != s->first[i])
			return 0;
	return 1;
}

enum pw_take pw_take_digit(struct pw_state *s, int k, int wait_s)
{
	if (wait_s > 0 && (k == K_A || k == K_START))
		return PW_TAKE_USED;
	if (pw_move(s, k))
		return PW_TAKE_USED;
	switch (k) {
	case K_B:
		if (s->field > 0) {
			s->field--;
			return PW_TAKE_USED;
		}
		return PW_TAKE_CANCEL;
	case K_A:
		if (s->field < s->ndig - 1) {
			s->field++;
			return PW_TAKE_USED;
		}
		return pw_full(s) ? PW_TAKE_ENTERED : PW_TAKE_USED;
	case K_START:
		return pw_full(s) ? PW_TAKE_ENTERED : PW_TAKE_USED;
	}
	return PW_TAKE_NONE;
}

enum pw_take pw_take_length(struct pw_state *s, int k)
{
	switch (rtl_key(k)) {
	case K_LEFT:
	case K_UP:
		if (s->len_sel > 0)
			s->len_sel--;
		return PW_TAKE_USED;
	case K_RIGHT:
	case K_DOWN:
		if (s->len_sel < 2)
			s->len_sel++;
		return PW_TAKE_USED;
	case K_A:
	case K_START:
		s->ndig = PW_MIN + s->len_sel;
		pw_clear(s);
		return PW_TAKE_ENTERED;
	case K_B:
		return PW_TAKE_CANCEL;
	}
	return PW_TAKE_NONE;
}

/* ------------------------------------------------------- the drawing */

#define SLOT_W		78	/* a digit slot: six of them with the gaps
				   fit the screen with room around */
#define SLOT_H		104
#define SLOT_GAP	12
#define ARROW_H		7	/* the little triangles above and below */
#define CARD_W		120	/* a length card (4, 5 or 6 digits) */
#define CARD_H		90
#define CARD_GAP	24

/* a small triangle, point up or down, centred on cx, top at y */
static void arrow(int cx, int y, int up, uint16_t c)
{
	int i;

	/* rtl: placed - on a wheel slot, which keeps its place */
	for (i = 0; i < ARROW_H; i++) {
		int w = up ? i : ARROW_H - 1 - i;

		gfx_fill(cx - w, y + i, 2 * w + 1, 1, c);
	}
}

/* the wheel: the digit slots in a row, the focused one lit, an untouched
 * slot a grey "_". top is the slots' top edge. */
void pw_draw_wheel(const struct pw_state *s, int top)
{
	int total = s->ndig * SLOT_W + (s->ndig - 1) * SLOT_GAP;
	int x = 320 - total / 2, i;

	for (i = 0; i < s->ndig; i++) {
		int foc = i == s->field, cx = x + SLOT_W / 2;
		char buf[2];

		/* rtl: same - the wheel's slots keep their order */
		gfx_round_rect(x, top, SLOT_W, SLOT_H, 12,
			       foc ? C_FILL : C_BORDER);
		/* rtl: same - the wheel's slots keep their order */
		gfx_round_rect(x + (foc ? 3 : 1), top + (foc ? 3 : 1),
			       SLOT_W - (foc ? 6 : 2),
			       SLOT_H - (foc ? 6 : 2), foc ? 9 : 11,
			       foc ? C_SEL : C_PANEL);
		arrow(cx, top + 10, 1, foc ? C_ACCENT : C_INK3);
		if (s->dig[i] < 0)
			buf[0] = '_', buf[1] = '\0';
		else {
			buf[0] = (char)('0' + s->dig[i]);
			buf[1] = '\0';
		}
		/* rtl: same - a digit on its slot */
		gfx_text_center(cx, top + 32, 48, foc ? C_ACCENT
						: s->dig[i] < 0 ? C_INK3
								: C_INK,
				buf);
		arrow(cx, top + SLOT_H - 10 - ARROW_H, 0,
		      foc ? C_ACCENT : C_INK3);
		x += SLOT_W + SLOT_GAP;
	}
}

/* the length cards of setting a PIN: 4, 5 or 6 digits, 4 the suggestion
 * (len_sel picks); the question is the page's heading. Laid out left to
 * right, each card mirrored as a box: right to left 4 is at the right */
void pw_draw_lengths(const struct pw_state *s, int top)
{
	int total = 3 * CARD_W + 2 * CARD_GAP;
	int x = 320 - total / 2, i;

	for (i = 0; i < 3; i++) {
		int foc = i == s->len_sel;
		int cx = rtl_x(x, CARD_W), in = foc ? 3 : 1;
		char buf[2];

		buf[0] = (char)('4' + i);
		buf[1] = '\0';
		gfx_round_rect(cx, top, CARD_W, CARD_H, 12,
			       foc ? C_FILL : C_BORDER);
		gfx_round_rect(rtl_x(x + in, CARD_W - 2 * in), top + in,
			       CARD_W - 2 * in, CARD_H - 2 * in, foc ? 9 : 11,
			       foc ? C_SEL : C_PANEL);
		gfx_text_center(rtl_px(x + CARD_W / 2), top + 20, 48,
				foc ? C_ACCENT : C_INK, buf);
		x += CARD_W + CARD_GAP;
	}
}

const char *pw_status_text(char *buf, size_t n, int wait_s, int tries_left,
			   int wrong_seen)
{
	if (wait_s > 0)
		snprintf(buf, n, T("Try again in %d:%02d"),
			 wait_s / 60, wait_s % 60);
	else if (wrong_seen)
		snprintf(buf, n, T("tries left: %d"), tries_left);
	else
		return NULL;
	return buf;
}

void pw_draw_status(int y, int wait_s, int tries_left, int wrong_seen)
{
	char buf[48];

	if (!pw_status_text(buf, sizeof(buf), wait_s, tries_left,
			    wrong_seen))
		return;
	gfx_text_center(320, y, 15, C_INK2, buf);
}
