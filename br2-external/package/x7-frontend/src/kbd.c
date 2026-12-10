// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * kbd - the on-screen keyboard shared by the Search and Rename pages:
 * a QWERTY layout of five rows on a soft panel at the bottom of the
 * screen. The rows are offset like a real keyboard (the digits, then
 * q-p a quarter of a key to the right, a-' half a key, Shift and the
 * bottom row fill the width). Keys are rounded, grey, with a darker
 * bottom edge; the focused key is the accent colour.
 *
 * The D-pad moves the focus (it wraps left and right within a row; up
 * and down go to the key of the next row whose middle is closest to the
 * middle of the focused one, so the wide keys land where they look to
 * be; no vertical wrap - the input layer's auto-repeat applies as
 * everywhere). A presses the focused key, B deletes, Y types a space, X
 * is the Shift key, START is Done.
 *
 * Shift: one press lights it for the next key only (a letter in capitals
 * or the symbol of a number key), a second press in a row locks it for
 * the letters (Caps Lock), a third turns it off. The key caps always
 * show what the next key will type.
 */
#define _GNU_SOURCE
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "kbd.h"
#include "lift.h"
#include "ripple.h"
#include "theme.h"

/* the keyboard's colours are the theme's: the face and the lower edge of
 * the keys, of Shift and Delete (the "special" ones), of a lit Shift and
 * of the accent keys */
#define K_C_PANEL	(pal->kb_panel)
#define K_C_KEY		(pal->kb_key)
#define K_C_KEY_SH	(pal->kb_key_sh)
#define K_C_SPEC	(pal->kb_spec)
#define K_C_SPEC_SH	(pal->kb_spec_sh)
#define K_C_ACC_SH	(pal->kb_acc_sh)
#define K_C_TRIG_SH	(pal->kb_sel_sh)

/* the geometry: keys sit on a grid of quarter keys (Q px), so the
 * staggered rows and the wide keys line up exactly; the row of ten
 * keys plus the half key of the offset is 42 quarters = 584 px */
#define Q		14
#define GAP		4
#define KEY_H		24		/* with the 2 px edge below the face */
#define FACE_H		22
#define ROW_PITCH	27
#define PANEL_X		20
#define PANEL_Y		298
#define PANEL_W		600
#define PANEL_H		144
#define KBD_X		28		/* the first key: panel + 8 */
#define KBD_Y		304		/* the first row: panel + 6 */
#define N_ROWS		5
#define N_KEYS		47

enum { KT_CH, KT_SHIFT, KT_SPACE, KT_DEL, KT_DONE };
enum { SH_OFF, SH_ONE, SH_AUTO, SH_CAPS };

struct key {
	unsigned char x, w;	/* position and width, in quarter keys */
	unsigned char kind;
	char c, s;		/* a character key: plain and shifted */
};

#define CH(x, c, s)	{ x, 4, KT_CH, c, s }
#define LT(x, c)	{ x, 4, KT_CH, c, (char)(c - 32) }

static const struct key keys[N_KEYS] = {
	/* row 0: the digits, Shift gives the US symbols */
	CH(0, '1', '!'), CH(4, '2', '@'), CH(8, '3', '#'), CH(12, '4', '$'),
	CH(16, '5', '%'), CH(20, '6', '^'), CH(24, '7', '&'),
	CH(28, '8', '*'), CH(32, '9', '('), CH(36, '0', ')'),
	/* row 1 */
	LT(1, 'q'), LT(5, 'w'), LT(9, 'e'), LT(13, 'r'), LT(17, 't'),
	LT(21, 'y'), LT(25, 'u'), LT(29, 'i'), LT(33, 'o'), LT(37, 'p'),
	/* row 2 */
	LT(2, 'a'), LT(6, 's'), LT(10, 'd'), LT(14, 'f'), LT(18, 'g'),
	LT(22, 'h'), LT(26, 'j'), LT(30, 'k'), LT(34, 'l'),
	CH(38, '\'', '"'),
	/* row 3 */
	{ 0, 6, KT_SHIFT, 0, 0 },
	LT(6, 'z'), LT(10, 'x'), LT(14, 'c'), LT(18, 'v'), LT(22, 'b'),
	LT(26, 'n'), LT(30, 'm'), CH(34, '-', '_'), CH(38, '.', ':'),
	/* row 4: four marks, Space, Delete, Done */
	CH(0, ',', ','), CH(4, '&', '&'), CH(8, '!', '!'), CH(12, '?', '?'),
	{ 16, 12, KT_SPACE, ' ', ' ' },
	{ 28, 7, KT_DEL, 0, 0 },
	{ 35, 7, KT_DONE, 0, 0 },
};
/* the first key of each row (and the end) */
static const int row_first[N_ROWS + 1] = { 0, 10, 20, 30, 40, N_KEYS };

static int focus;
static int focus_on = 1;
static int shift;		/* SH_OFF, SH_ONE (one key, pressed), SH_AUTO
				   (one key, by itself), SH_CAPS */
static int auto_caps;		/* Shift turns itself on at a word start */
/* bumped by every kbd_key() the keyboard acted on (the focus moved,
 * Shift changed, a character was typed or deleted): the Search page
 * watches it to know whether it has to redraw */
static int seq;

/* the Shift state for the text as it stands: on by itself, for one
 * letter, when the text is empty or ends with a space. Caps Lock and a
 * Shift that was pressed are left alone */
static void auto_shift(const char *text)
{
	size_t l = strlen(text);

	if (!auto_caps || shift == SH_CAPS || shift == SH_ONE)
		return;
	shift = (!l || text[l - 1] == ' ') ? SH_AUTO : SH_OFF;
}

void kbd_open(int caps_at_word_start, const char *text)
{
	focus = 0;
	focus_on = 1;
	shift = SH_OFF;
	auto_caps = caps_at_word_start;
	auto_shift(text);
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

/* the box of a key: its x, y and width */
static void key_box(int f, int *x, int *y, int *w)
{
	int r = 0;

	while (f >= row_first[r + 1])
		r++;
	*x = KBD_X + keys[f].x * Q;
	*y = KBD_Y + r * ROW_PITCH;
	*w = keys[f].w * Q - GAP;
}

/* what the key types now: a letter follows any lit Shift (the one the
 * page lights by itself and Caps Lock too), a number key or a mark only
 * a Shift that was pressed for one key - at the start of a word the
 * page's own Shift must not turn a 2 into an @ */
static char key_char(const struct key *k)
{
	if (k->c >= 'a' && k->c <= 'z')
		return shift != SH_OFF ? k->s : k->c;
	return shift == SH_ONE ? k->s : k->c;
}

/* the focus a D-pad move lands on (the same focus when the move does
 * not apply: no vertical wrap) */
static int kbd_move(int f, int k)
{
	int r = 0, i, best, bd;
	int cx;

	while (f >= row_first[r + 1])
		r++;
	if (k == K_LEFT || k == K_RIGHT) {
		int n = row_first[r + 1] - row_first[r];
		int c = f - row_first[r] + (k == K_RIGHT ? 1 : n - 1);

		return row_first[r] + c % n;
	}
	if (k == K_UP)
		r--;
	else if (k == K_DOWN)
		r++;
	else
		return f;
	if (r < 0 || r >= N_ROWS)
		return f;
	/* the middle of the focused key (doubled, to stay whole) against
	 * the middles of the next row's keys; a tie goes to the left */
	cx = 2 * keys[f].x + keys[f].w;
	best = row_first[r];
	bd = 1 << 30;
	for (i = row_first[r]; i < row_first[r + 1]; i++) {
		int d = abs(cx - (2 * keys[i].x + keys[i].w));

		if (d < bd) {
			bd = d;
			best = i;
		}
	}
	return best;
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

/* the Shift key: off, one key, Caps Lock, off. A Shift that came on by
 * itself goes off at the first press (the name then starts in small
 * letters) */
static void shift_press(const char *text)
{
	if (shift == SH_OFF) {
		shift = SH_ONE;
	} else if (shift == SH_ONE) {
		shift = SH_CAPS;
	} else {
		int was_caps = shift == SH_CAPS;

		shift = SH_OFF;
		/* the lock gave way at the start of a word: the capital
		 * the page wants for it comes back */
		if (was_caps)
			auto_shift(text);
	}
	seq++;
}

/* a key whose face is coloured already (Shift lit, Done): focused, it is
 * the accent colour as an outline round a light face */
static int coloured(const struct key *k)
{
	if (k->kind == KT_SHIFT)
		return shift != SH_OFF;
	return k->kind == KT_DONE;
}
int kbd_key(int k, char *text, size_t textn, size_t limit)
{
	size_t l0 = strlen(text);
	const struct key *kp = &keys[focus];

	if (k == K_LEFT || k == K_RIGHT || k == K_UP || k == K_DOWN) {
		int f = kbd_move(focus, k);

		if (f != focus) {
			focus = f;
			seq++;
		}
		return 0;
	}
	if (k == K_START)
		return 1;	/* START is Done */
	if (k == K_A && focus_on) {
		/* the press on the key, where it is (risen), in its ink */
		int x, y, w;

		key_box(focus, &x, &y, &w);
		y -= lift_dy(lift_amount(LIFT_KEY(focus)));
		ripple_press(x, y, w, KEY_H, 6,
			     coloured(kp) ? C_INK : C_ONACC, 0, 480);
	}
	if (k == K_X || (k == K_A && kp->kind == KT_SHIFT)) {
		shift_press(text);
		return 0;
	}
	if (k == K_A && kp->kind == KT_DONE)
		return 1;
	if (k == K_B || (k == K_A && kp->kind == KT_DEL)) {
		kbd_delete(text);
		if (strlen(text) != l0) {
			/* a Shift that is lit for one key stays lit */
			auto_shift(text);
			seq++;
		}
		return 0;
	}
	if (k == K_Y || k == K_A) {
		char c = ' ';

		if (k == K_A && kp->kind == KT_CH)
			c = key_char(kp);
		kbd_type(text, textn, limit, c);
		if (strlen(text) != l0) {
			/* the key used up the Shift that was lit for it */
			if (shift == SH_ONE || shift == SH_AUTO)
				shift = SH_OFF;
			auto_shift(text);
			seq++;
		}
	}
	return 0;
}

/* a key: rounded, a face over a 2 px edge in a darker shade. With
 * ring set (a focused key that is already coloured) it is the accent
 * colour as an outline round a light face instead */
static void draw_key(int x, int y, int w, uint16_t face, uint16_t edge,
		     int ring)
{
	if (ring) {
		gfx_round_rect(x, y, w, KEY_H, 6, C_FILL);
		gfx_round_rect(x + 2, y + 2, w - 4, KEY_H - 4, 4, C_SEL);
		return;
	}
	gfx_round_rect(x, y, w, KEY_H, 6, edge);
	gfx_round_rect(x, y, w, FACE_H, 6, face);
}


/* key f, focused or not, dy px higher than its place */
static void draw_one(int f, int foc, int dy)
{
	const struct key *k = &keys[f];
	int x, y, w, size = 16, ring = foc && coloured(k);
	uint16_t face = K_C_KEY, edge = K_C_KEY_SH, ink = C_INK;
	char buf[2] = { 0, 0 };
	const char *label = buf;

	key_box(f, &x, &y, &w);
	y -= dy;
	switch (k->kind) {
	case KT_CH:
		buf[0] = key_char(k);
		break;
	case KT_SHIFT:
		label = T("Shift");
		size = 15;
		face = K_C_SPEC;
		edge = K_C_SPEC_SH;
		if (shift != SH_OFF) {
			face = C_SEL;
			edge = K_C_TRIG_SH;
			ink = C_ACCENT;
		}
		break;
	case KT_SPACE:
		label = T("Space");
		size = 15;
		break;
	case KT_DEL:
		label = T("Delete");
		size = 15;
		face = K_C_SPEC;
		edge = K_C_SPEC_SH;
		break;
	default:
		label = T("Done");
		size = 15;
		face = C_FILL;
		edge = K_C_ACC_SH;
		ink = C_ONACC;
		break;
	}
	if (foc && !ring) {
		face = C_FILL;
		edge = K_C_ACC_SH;
		ink = C_ONACC;
	}
	if (ring)
		ink = C_ACCENT;
	draw_key(x, y, w, face, edge, ring);
	gfx_text_center(x + w / 2, y + (FACE_H - size) / 2 - 1, size, ink,
			label);
	/* Caps Lock: a small bar at the foot of the key, clear of the
	 * word */
	if (k->kind == KT_SHIFT && shift == SH_CAPS)
		gfx_fill(x + w / 2 - 8, y + 18, 16, 2, ink);
}

void kbd_draw(void)
{
	int f;

	gfx_round_rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 12, K_C_PANEL);
	for (f = 0; f < N_KEYS; f++)
		if (!focus_on || f != focus)
			draw_one(f, 0, 0);
	if (focus_on) {
		/* the focused key stands up from the panel: its shadow over
		 * the keys round it, then the key on top */
		float a = lift_amount(LIFT_KEY(focus));
		int x, y, w;

		key_box(focus, &x, &y, &w);
		lift_shadow(x, y, w, KEY_H, 6, a);
		draw_one(focus, 1, lift_dy(a));
	} else {
		lift_amount(LIFT_NONE);	/* the results have the focus */
	}
}