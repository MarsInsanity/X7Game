// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * dialog - Android style dialogs, see dialog.h.
 *
 * Right to left (docs/RTL-PLAN.md): the card is symmetric and mirrors
 * itself; the title, the message, the rows and the buttons are laid out
 * as in the left-to-right design and placed with rtl_x() / rtl_text_start():
 * the buttons end at the bottom left, the text starts at the right.
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "blend.h"
#include "dialog.h"
#include "gfx.h"
#include "hints.h"
#include "icons.h"
#include "i18n.h"
#include "input.h"
#include "frameclock.h"
#include "mirror.h"
#include "motion.h"
#include "theme.h"

#define IW		(DLG_W - 2 * DLG_PAD)	/* the inside's width */
#define TITLE_SIZE	20
#define TITLE_LH	26
#define TITLE_LINES	3	/* the most lines of a title */
#define MSG_SIZE	16
#define MSG_LH		22
#define PARA_GAP	6
#define ROW_H		40
#define ROW_MIN_H	34	/* the lowest DLG_COMPACT makes it */
#define ROW_SUB_H	54
#define ROW_SIZE	16
#define SUB_SIZE	15
#define BTN_SIZE	15
#define BTN_H		36
#define BTN_GAP		8
#define BTN_PADX	16
#define CARD_R		16
#define MAX_H		416		/* the most of the screen the card takes */
#define MIN_VIEW	48		/* the message's least visible height */
#define SCRIM		10		/* of 32: 31 % black */
#define SHADOW		7
#define OPEN_MS		150

/* ---------------------------------------------------------- the strings */

/* Lowercase to uppercase for the non-ASCII letters of the UI languages
 * beyond Latin-1: Latin Extended-A, Cyrillic and the Vietnamese
 * precomposed vowels (whose case alternates). Pairs of single-codepoint
 * mappings from Unicode's uppercase table (Python str.upper()), sorted by
 * the lowercase code point; multi-character mappings are left alone. */
static const struct {
	uint16_t lo, up;
} dlg_up_map[] = {
	/* Latin Extended-A U+0100..017F */
	{ 0x0101, 0x0100 }, { 0x0103, 0x0102 }, { 0x0105, 0x0104 }, { 0x0107, 0x0106 },
	{ 0x0109, 0x0108 }, { 0x010B, 0x010A }, { 0x010D, 0x010C }, { 0x010F, 0x010E },
	{ 0x0111, 0x0110 }, { 0x0113, 0x0112 }, { 0x0115, 0x0114 }, { 0x0117, 0x0116 },
	{ 0x0119, 0x0118 }, { 0x011B, 0x011A }, { 0x011D, 0x011C }, { 0x011F, 0x011E },
	{ 0x0121, 0x0120 }, { 0x0123, 0x0122 }, { 0x0125, 0x0124 }, { 0x0127, 0x0126 },
	{ 0x0129, 0x0128 }, { 0x012B, 0x012A }, { 0x012D, 0x012C }, { 0x012F, 0x012E },
	{ 0x0131, 0x0049 }, { 0x0133, 0x0132 }, { 0x0135, 0x0134 }, { 0x0137, 0x0136 },
	{ 0x013A, 0x0139 }, { 0x013C, 0x013B }, { 0x013E, 0x013D }, { 0x0140, 0x013F },
	{ 0x0142, 0x0141 }, { 0x0144, 0x0143 }, { 0x0146, 0x0145 }, { 0x0148, 0x0147 },
	{ 0x014B, 0x014A }, { 0x014D, 0x014C }, { 0x014F, 0x014E }, { 0x0151, 0x0150 },
	{ 0x0153, 0x0152 }, { 0x0155, 0x0154 }, { 0x0157, 0x0156 }, { 0x0159, 0x0158 },
	{ 0x015B, 0x015A }, { 0x015D, 0x015C }, { 0x015F, 0x015E }, { 0x0161, 0x0160 },
	{ 0x0163, 0x0162 }, { 0x0165, 0x0164 }, { 0x0167, 0x0166 }, { 0x0169, 0x0168 },
	{ 0x016B, 0x016A }, { 0x016D, 0x016C }, { 0x016F, 0x016E }, { 0x0171, 0x0170 },
	{ 0x0173, 0x0172 }, { 0x0175, 0x0174 }, { 0x0177, 0x0176 }, { 0x017A, 0x0179 },
	{ 0x017C, 0x017B }, { 0x017E, 0x017D }, { 0x017F, 0x0053 },
	/* Cyrillic U+0400..04FF */
	{ 0x0430, 0x0410 }, { 0x0431, 0x0411 }, { 0x0432, 0x0412 }, { 0x0433, 0x0413 },
	{ 0x0434, 0x0414 }, { 0x0435, 0x0415 }, { 0x0436, 0x0416 }, { 0x0437, 0x0417 },
	{ 0x0438, 0x0418 }, { 0x0439, 0x0419 }, { 0x043A, 0x041A }, { 0x043B, 0x041B },
	{ 0x043C, 0x041C }, { 0x043D, 0x041D }, { 0x043E, 0x041E }, { 0x043F, 0x041F },
	{ 0x0440, 0x0420 }, { 0x0441, 0x0421 }, { 0x0442, 0x0422 }, { 0x0443, 0x0423 },
	{ 0x0444, 0x0424 }, { 0x0445, 0x0425 }, { 0x0446, 0x0426 }, { 0x0447, 0x0427 },
	{ 0x0448, 0x0428 }, { 0x0449, 0x0429 }, { 0x044A, 0x042A }, { 0x044B, 0x042B },
	{ 0x044C, 0x042C }, { 0x044D, 0x042D }, { 0x044E, 0x042E }, { 0x044F, 0x042F },
	{ 0x0450, 0x0400 }, { 0x0451, 0x0401 }, { 0x0452, 0x0402 }, { 0x0453, 0x0403 },
	{ 0x0454, 0x0404 }, { 0x0455, 0x0405 }, { 0x0456, 0x0406 }, { 0x0457, 0x0407 },
	{ 0x0458, 0x0408 }, { 0x0459, 0x0409 }, { 0x045A, 0x040A }, { 0x045B, 0x040B },
	{ 0x045C, 0x040C }, { 0x045D, 0x040D }, { 0x045E, 0x040E }, { 0x045F, 0x040F },
	{ 0x0461, 0x0460 }, { 0x0463, 0x0462 }, { 0x0465, 0x0464 }, { 0x0467, 0x0466 },
	{ 0x0469, 0x0468 }, { 0x046B, 0x046A }, { 0x046D, 0x046C }, { 0x046F, 0x046E },
	{ 0x0471, 0x0470 }, { 0x0473, 0x0472 }, { 0x0475, 0x0474 }, { 0x0477, 0x0476 },
	{ 0x0479, 0x0478 }, { 0x047B, 0x047A }, { 0x047D, 0x047C }, { 0x047F, 0x047E },
	{ 0x0481, 0x0480 }, { 0x048B, 0x048A }, { 0x048D, 0x048C }, { 0x048F, 0x048E },
	{ 0x0491, 0x0490 }, { 0x0493, 0x0492 }, { 0x0495, 0x0494 }, { 0x0497, 0x0496 },
	{ 0x0499, 0x0498 }, { 0x049B, 0x049A }, { 0x049D, 0x049C }, { 0x049F, 0x049E },
	{ 0x04A1, 0x04A0 }, { 0x04A3, 0x04A2 }, { 0x04A5, 0x04A4 }, { 0x04A7, 0x04A6 },
	{ 0x04A9, 0x04A8 }, { 0x04AB, 0x04AA }, { 0x04AD, 0x04AC }, { 0x04AF, 0x04AE },
	{ 0x04B1, 0x04B0 }, { 0x04B3, 0x04B2 }, { 0x04B5, 0x04B4 }, { 0x04B7, 0x04B6 },
	{ 0x04B9, 0x04B8 }, { 0x04BB, 0x04BA }, { 0x04BD, 0x04BC }, { 0x04BF, 0x04BE },
	{ 0x04C2, 0x04C1 }, { 0x04C4, 0x04C3 }, { 0x04C6, 0x04C5 }, { 0x04C8, 0x04C7 },
	{ 0x04CA, 0x04C9 }, { 0x04CC, 0x04CB }, { 0x04CE, 0x04CD }, { 0x04CF, 0x04C0 },
	{ 0x04D1, 0x04D0 }, { 0x04D3, 0x04D2 }, { 0x04D5, 0x04D4 }, { 0x04D7, 0x04D6 },
	{ 0x04D9, 0x04D8 }, { 0x04DB, 0x04DA }, { 0x04DD, 0x04DC }, { 0x04DF, 0x04DE },
	{ 0x04E1, 0x04E0 }, { 0x04E3, 0x04E2 }, { 0x04E5, 0x04E4 }, { 0x04E7, 0x04E6 },
	{ 0x04E9, 0x04E8 }, { 0x04EB, 0x04EA }, { 0x04ED, 0x04EC }, { 0x04EF, 0x04EE },
	{ 0x04F1, 0x04F0 }, { 0x04F3, 0x04F2 }, { 0x04F5, 0x04F4 }, { 0x04F7, 0x04F6 },
	{ 0x04F9, 0x04F8 }, { 0x04FB, 0x04FA }, { 0x04FD, 0x04FC }, { 0x04FF, 0x04FE },
	/* Vietnamese precomposed U+1EA0..1EF9 */
	{ 0x1EA1, 0x1EA0 }, { 0x1EA3, 0x1EA2 }, { 0x1EA5, 0x1EA4 }, { 0x1EA7, 0x1EA6 },
	{ 0x1EA9, 0x1EA8 }, { 0x1EAB, 0x1EAA }, { 0x1EAD, 0x1EAC }, { 0x1EAF, 0x1EAE },
	{ 0x1EB1, 0x1EB0 }, { 0x1EB3, 0x1EB2 }, { 0x1EB5, 0x1EB4 }, { 0x1EB7, 0x1EB6 },
	{ 0x1EB9, 0x1EB8 }, { 0x1EBB, 0x1EBA }, { 0x1EBD, 0x1EBC }, { 0x1EBF, 0x1EBE },
	{ 0x1EC1, 0x1EC0 }, { 0x1EC3, 0x1EC2 }, { 0x1EC5, 0x1EC4 }, { 0x1EC7, 0x1EC6 },
	{ 0x1EC9, 0x1EC8 }, { 0x1ECB, 0x1ECA }, { 0x1ECD, 0x1ECC }, { 0x1ECF, 0x1ECE },
	{ 0x1ED1, 0x1ED0 }, { 0x1ED3, 0x1ED2 }, { 0x1ED5, 0x1ED4 }, { 0x1ED7, 0x1ED6 },
	{ 0x1ED9, 0x1ED8 }, { 0x1EDB, 0x1EDA }, { 0x1EDD, 0x1EDC }, { 0x1EDF, 0x1EDE },
	{ 0x1EE1, 0x1EE0 }, { 0x1EE3, 0x1EE2 }, { 0x1EE5, 0x1EE4 }, { 0x1EE7, 0x1EE6 },
	{ 0x1EE9, 0x1EE8 }, { 0x1EEB, 0x1EEA }, { 0x1EED, 0x1EEC }, { 0x1EEF, 0x1EEE },
	{ 0x1EF1, 0x1EF0 }, { 0x1EF3, 0x1EF2 }, { 0x1EF5, 0x1EF4 }, { 0x1EF7, 0x1EF6 },
	{ 0x1EF9, 0x1EF8 },
};

static int upper_of(unsigned int cp, unsigned int *up)
{
	int lo = 0, hi = (int)(sizeof(dlg_up_map) / sizeof(dlg_up_map[0])) - 1;

	while (lo <= hi) {
		int mid = (lo + hi) / 2;

		if (dlg_up_map[mid].lo == cp) {
			*up = dlg_up_map[mid].up;
			return 1;
		}
		if (dlg_up_map[mid].lo < cp)
			lo = mid + 1;
		else
			hi = mid - 1;
	}
	return 0;
}

void dlg_upper(char *dst, int n, const char *src)
{
	int o = 0;

	while (*src && o + 3 < n) {
		unsigned char c = (unsigned char)*src;
		unsigned int cp = c, up;
		int len = 1;

		if (c >= 'a' && c <= 'z') {
			dst[o++] = (char)(c - 32);
			src++;
		} else if (c == 0xC3 && (unsigned char)src[1] >= 0xA0 &&
			   (unsigned char)src[1] <= 0xBE &&
			   (unsigned char)src[1] != 0xB7) {
			/* Latin-1: a grave .. thorn */
			dst[o++] = (char)0xC3;
			dst[o++] = (char)((unsigned char)src[1] - 0x20);
			src += 2;
		} else {
			/* a 2- or 3-byte letter in the uppercase table */
			if (c >= 0xC2 && c <= 0xDF && (unsigned char)src[1]) {
				cp = (unsigned int)(c & 0x1F) << 6 |
				     ((unsigned char)src[1] & 0x3F);
				len = 2;
			} else if (c >= 0xE0 && c <= 0xEF &&
				   (unsigned char)src[1] &&
				   (unsigned char)src[2]) {
				cp = (unsigned int)(c & 0x0F) << 12 |
				     ((unsigned int)((unsigned char)src[1] &
						     0x3F) << 6) |
				     ((unsigned char)src[2] & 0x3F);
				len = 3;
			}
			if (len > 1 && upper_of(cp, &up)) {
				if (up < 0x80) {
					dst[o++] = (char)up;
				} else if (up < 0x800) {
					dst[o++] = (char)(0xC0 | (up >> 6));
					dst[o++] = (char)(0x80 | (up & 0x3F));
				} else {
					dst[o++] = (char)(0xE0 | (up >> 12));
					dst[o++] = (char)(0x80 |
							 ((up >> 6) & 0x3F));
					dst[o++] = (char)(0x80 | (up & 0x3F));
				}
				src += len;
			} else {
				dst[o++] = *src++;
			}
		}
	}
	dst[o] = 0;
}

/* --------------------------------------------------------------- state */

void dlg_begin(struct dlg *d, const char *title, const char *msg, int flags)
{
	memset(d, 0, sizeof(*d));
	d->title = title;
	d->msg = msg;
	d->flags = flags;
	d->t0 = now_ms();
}

void dlg_button(struct dlg *d, const char *label)
{
	if (d->nbtn < DLG_BTN_MAX)
		d->btn[d->nbtn++] = label;
}

void dlg_row(struct dlg *d, const char *text, const char *sub, int off)
{
	if (d->nrows < DLG_ROW_MAX) {
		d->rows[d->nrows].text = text;
		d->rows[d->nrows].sub = sub;
		d->rows[d->nrows].off = off;
		d->rows[d->nrows].on = NULL;
		d->nrows++;
	}
}

void dlg_check(struct dlg *d, const char *text, const char *sub, int *on)
{
	if (d->nrows < DLG_ROW_MAX) {
		d->rows[d->nrows].text = text;
		d->rows[d->nrows].sub = sub;
		d->rows[d->nrows].off = 0;
		d->rows[d->nrows].on = on;
		d->nrows++;
	}
}

void dlg_radio(struct dlg *d, const char *text, const char *sub, int lit)
{
	if (d->nrows < DLG_ROW_MAX) {
		d->rows[d->nrows].text = text;
		d->rows[d->nrows].sub = sub;
		d->rows[d->nrows].off = 0;
		d->rows[d->nrows].on = NULL;
		d->rows[d->nrows].radio = 1;
		d->rows[d->nrows].radio_on = lit != 0;
		d->nrows++;
	}
}

static int first_on(const struct dlg *d)
{
	int i;

	for (i = 0; i < d->nrows; i++)
		if (!d->rows[i].off)
			return i;
	return -1;
}

void dlg_default_focus(struct dlg *d)
{
	int r = first_on(d);

	d->bdef = d->nbtn ? ((d->flags & DLG_DESTRUCTIVE) ? 0 : d->nbtn - 1) : 0;
	if (r >= 0)
		d->focus = r;
	else
		d->focus = d->nrows + d->bdef;
	if (d->nrows && r < 0 && !d->nbtn)
		d->focus = 0;
}

void dlg_focus(struct dlg *d, int focus)
{
	d->focus = focus;
	if (focus >= d->nrows && d->nbtn)
		d->bdef = focus - d->nrows;
}

/* ------------------------------------------------------------- layout */

struct geo {
	int x, y, w, h;		/* the card (design) */
	int title_y, title_n;
	int msg_y, msg_view, msg_total;	/* the message's box and its text */
	int rows_y;
	int row_h;		/* a row without a note */
	int btn_y;
	int scroll_max;
};

/* the paragraph at p (up to a "\n"): its length */
static size_t para_len(const char *p)
{
	const char *e = strchr(p, '\n');

	return e ? (size_t)(e - p) : strlen(p);
}

static int msg_height(const char *msg)
{
	char buf[1024];
	int h = 0, np = 0;

	while (msg && *msg) {
		size_t n = para_len(msg);

		if (n >= sizeof(buf))
			n = sizeof(buf) - 1;
		memcpy(buf, msg, n);
		buf[n] = 0;
		if (n) {
			h += gfx_text_nlines(MSG_SIZE, IW, buf) * MSG_LH;
		} else {
			h += MSG_LH / 2;	/* a blank line: half a line */
		}
		np++;
		msg += n;
		if (*msg == '\n')
			msg++;
		else
			break;
		if (*msg)
			h += PARA_GAP;
	}
	(void)np;
	return h;
}

static void layout(const struct dlg *d, struct geo *g)
{
	int h = DLG_PAD, i, rows_h = 0, fixed, plain = 0;

	memset(g, 0, sizeof(*g));
	g->w = DLG_W;
	g->x = (640 - DLG_W) / 2;
	if (d->title && d->title[0]) {
		/* a long title takes at most TITLE_LINES lines: the rest is
		 * cut, so that the message and the buttons keep their room
		 * (the card is never taller than the screen) */
		g->title_n = gfx_text_nlines(TITLE_SIZE, IW, d->title);
		if (g->title_n > TITLE_LINES)
			g->title_n = TITLE_LINES;
		g->title_y = h;
		h += g->title_n * TITLE_LH;
	}
	g->msg_total = d->msg && d->msg[0] ? msg_height(d->msg) : 0;
	for (i = 0; i < d->nrows; i++) {
		rows_h += d->rows[i].sub ? ROW_SUB_H : ROW_H;
		plain += !d->rows[i].sub;
	}
	/* what is not the message */
	fixed = h + (g->msg_total ? 16 : 0) + (rows_h ? rows_h + 8 : 0) +
		(d->nbtn ? 16 + BTN_H + 12 : DLG_PAD);
	if (g->title_n && !g->msg_total && rows_h)
		fixed += 8;
	g->row_h = ROW_H;
	if ((d->flags & DLG_COMPACT) && plain &&
	    fixed + g->msg_total > MAX_H) {
		int less = (fixed + g->msg_total - MAX_H + plain - 1) / plain;

		if (less > ROW_H - ROW_MIN_H)
			less = ROW_H - ROW_MIN_H;
		g->row_h -= less;
		rows_h -= less * plain;
		fixed -= less * plain;
	}
	g->msg_view = g->msg_total;
	if (fixed + g->msg_view > MAX_H) {
		g->msg_view = MAX_H - fixed;
		if (g->msg_view < MIN_VIEW)
			g->msg_view = MIN_VIEW;
	}
	g->scroll_max = g->msg_total > g->msg_view ?
			g->msg_total - g->msg_view : 0;
	g->msg_y = h + (g->msg_total ? 16 : 0);
	h = g->msg_y + g->msg_view;
	if (rows_h) {
		g->rows_y = h + 8;
		h = g->rows_y + rows_h;
	}
	if (d->nbtn) {
		g->btn_y = h + 16;
		h = g->btn_y + BTN_H + 12;
	} else {
		h += DLG_PAD - (g->msg_total || rows_h ? 0 : 0);
	}
	g->h = h;
	g->y = (448 - h) / 2;
	if (g->y < 8)
		g->y = 8;
	/* the positions above are inside the card: made absolute */
	g->title_y += g->y;
	g->msg_y += g->y;
	if (rows_h)
		g->rows_y += g->y;
	if (d->nbtn)
		g->btn_y += g->y;
}

/* -------------------------------------------------------------- keys */

static int next_on(const struct dlg *d, int from, int dir)
{
	int i;

	for (i = from + dir; i >= 0 && i < d->nrows; i += dir)
		if (!d->rows[i].off)
			return i;
	return -1;
}

int dlg_key(struct dlg *d, int k)
{
	struct geo g;
	int sk = rtl_key(k), onrow = d->focus < d->nrows, r;

	switch (k) {
	case K_B:
		return DLG_CANCEL;
	case K_A:
		if (onrow) {
			if (d->focus < 0 || d->rows[d->focus].off)
				return DLG_NONE;
			d->pick = d->focus;
			if (d->rows[d->focus].on) {
				*d->rows[d->focus].on =
					!*d->rows[d->focus].on;
				return DLG_CHECK;
			}
			return DLG_SELECT;
		}
		if (!d->nbtn)
			return DLG_NONE;
		d->pick = d->focus - d->nrows;
		return DLG_PRESS;
	case K_UP:
	case K_DOWN: {
		int dir = k == K_DOWN ? 1 : -1;

		if (onrow) {
			r = next_on(d, d->focus, dir);
			if (r >= 0) {
				d->focus = r;
				return DLG_MOVED;
			}
			if (dir > 0 && d->nbtn) {
				d->focus = d->nrows + d->bdef;
				return DLG_MOVED;
			}
			return DLG_NONE;
		}
		/* on the buttons: up goes back to the rows; with no rows the
		 * keys scroll a long message */
		if (d->nrows && dir < 0) {
			r = next_on(d, d->nrows, -1);
			if (r >= 0) {
				d->focus = r;
				return DLG_MOVED;
			}
			return DLG_NONE;
		}
		layout(d, &g);
		if (g.scroll_max) {
			int s = d->scroll + dir * MSG_LH;

			if (s < 0)
				s = 0;
			if (s > g.scroll_max)
				s = g.scroll_max;
			if (s != d->scroll) {
				d->scroll = s;
				return DLG_MOVED;
			}
		}
		return DLG_NONE;
	}
	case K_LEFT:
	case K_RIGHT:
		if (onrow || !d->nbtn)
			return DLG_NONE;
		/* the screen's directions: mirrored, the button on the
		 * right is the first */
		r = d->focus - d->nrows + (sk == K_RIGHT ? 1 : -1);
		if (r < 0 || r >= d->nbtn)
			return DLG_NONE;
		d->focus = d->nrows + r;
		d->bdef = r;
		return DLG_MOVED;
	case K_L2:
	case K_R2:
		layout(d, &g);
		if (!g.scroll_max)
			return DLG_NONE;
		r = d->scroll + (k == K_R2 ? 1 : -1) * (g.msg_view - MSG_LH);
		if (r < 0)
			r = 0;
		if (r > g.scroll_max)
			r = g.scroll_max;
		if (r == d->scroll)
			return DLG_NONE;
		d->scroll = r;
		return DLG_MOVED;
	}
	return DLG_NONE;
}

int dlg_hints(const struct dlg *d, const char *const **letters,
	      const char *const **labels)
{
	static const char *const l2[] = { "B", "A" };
	static const char *const n2[] = { N_("CANCEL"), N_("SELECT") };
	static const char *const l3[] = { HINT_DPAD_V, "B", "A" };
	static const char *const n3[] = { N_("MOVE"), N_("CANCEL"),
					  N_("SELECT") };
	struct geo g;

	layout(d, &g);
	if (g.scroll_max && !d->nrows) {
		*letters = l3;
		*labels = n3;
		return 3;
	}
	*letters = l2;
	*labels = n2;
	return 2;
}

/* ------------------------------------------------------------ drawing */

/* The last drawing was of an opening, not of its end. A mark and not a time:
 * the frame after it may come late (the second half of the console's start
 * takes the core just then), and an opening that nobody draws on stays as its
 * first frame has it, unseen, while the dialog owns the buttons */
static int opening;

int dialog_animating(void)
{
	return opening;
}

int dialog_frame(void)
{
	int r = opening;

	opening = 0;
	return r;
}

/* the opening, 0..1 (1: up) */
static float progress(const struct dlg *d)
{
	long long dur = OPEN_MS, el;
	float t;

	if ((d->flags & DLG_NOANIM) || motion_level() == MOTION_MAX)
		return 1.0f;
	if (motion_level() == MOTION_MILD)
		dur /= 2;
	el = now_ms() - d->t0;
	if (el >= dur)
		return 1.0f;
	if (el < 0)
		el = 0;
	t = (float)el / (float)dur;
	/* decelerate */
	return 1.0f - (1.0f - t) * (1.0f - t);
}

/* the rounded rectangle's span on row y: [*l, *r) */
static int span(int x, int y0, int w, int h, int r, int y, int *l, int *rr)
{
	float dy, inset = 0;

	if (y < y0 || y >= y0 + h)
		return 0;
	if (y < y0 + r)
		dy = (float)(y0 + r - y) - 0.5f;
	else if (y >= y0 + h - r)
		dy = (float)(y - (y0 + h - r)) + 0.5f;
	else
		dy = 0;
	if (dy > 0) {
		float q = (float)r * (float)r - dy * dy;

		inset = (float)r - (q > 0 ? sqrtf(q) : 0.0f);
	}
	*l = x + (int)(inset + 0.5f);
	*rr = x + w - (int)(inset + 0.5f);
	return *rr > *l;
}

static void shade(int y, int x0, int x1, int a, int cx0, int cx1)
{
	int x;

	if (x0 < cx0)
		x0 = cx0;
	if (x1 > cx1)
		x1 = cx1;
	for (x = x0; x < x1; x++)
		gfx_hi[y][x] = mix565(gfx_hi[y][x], 0, (uint32_t)a);
}

/* the scrim over the clip, then the card's soft shadow: rings of black
 * from the card out, fainter with the distance */
static void scrim_and_shadow(int cx, int cy, int w, int h, int scrim)
{
	int c0, r0, c1, r1, x, y, k;

	gfx_get_clip(&c0, &r0, &c1, &r1);
	if (scrim > 0)
		for (y = r0; y < r1; y++)
			for (x = c0; x < c1; x++)
				gfx_hi[y][x] = mix565(gfx_hi[y][x], 0,
						      (uint32_t)scrim);
	if (scrim <= 0)
		return;
	/* ring k lies between the card grown k - 1 and k px, a little
	 * lower (the light is above) */
	for (k = SHADOW; k >= 1; k--) {
		int a = (SHADOW + 1 - k) * scrim / SHADOW / 2;
		int oy = 3;

		if (a < 1)
			continue;
		for (y = cy - k + oy; y < cy + h + k + oy; y++) {
			int ol, orr, il, ir;
			int has_o, has_i;

			if (y < r0 || y >= r1)
				continue;
			has_o = span(cx - k, cy - k + oy, w + 2 * k, h + 2 * k,
				     CARD_R + k, y, &ol, &orr);
			has_i = span(cx - k + 1, cy - k + 1 + oy, w + 2 * k - 2,
				     h + 2 * k - 2, CARD_R + k - 1, y, &il,
				     &ir);
			if (!has_o)
				continue;
			if (!has_i) {
				shade(y, ol, orr, a, c0, c1);
			} else {
				shade(y, ol, il, a, c0, c1);
				shade(y, ir, orr, a, c0, c1);
			}
		}
	}
}

/* text drawn heavier by one pixel: the medium weight the font does not
 * have */
static void para_medium(int x, int y, int size, int lh, int w, uint16_t c,
			const char *s)
{
	/* the second copy a pixel on, toward the end of the line: mirrored,
	 * toward the left */
	gfx_text_para(rtl_x(x, w), y, size, lh, w, c, s);
	gfx_text_para(rtl_x(x, w) + (rtl_on() ? -1 : 1), y, size, lh, w, c, s);
}

static void draw_message(const struct dlg *d, const struct geo *g)
{
	char buf[1024];
	int y = g->msg_y - d->scroll, c0, r0, c1, r1;
	const char *m = d->msg;

	gfx_get_clip(&c0, &r0, &c1, &r1);
	/* the message's rows only: the columns stay as they are */
	gfx_set_clip(c0, g->msg_y > r0 ? g->msg_y : r0, c1, /* rtl: same - rows */
		     g->msg_y + g->msg_view < r1 ? g->msg_y + g->msg_view : r1);
	while (m && *m) {
		size_t n = para_len(m);

		if (n >= sizeof(buf))
			n = sizeof(buf) - 1;
		memcpy(buf, m, n);
		buf[n] = 0;
		if (n) {
			y = gfx_text_para(rtl_x(g->x + DLG_PAD, IW), y,
					  MSG_SIZE, MSG_LH, IW, C_INK2, buf);
		} else {
			y += MSG_LH / 2;
		}
		m += n;
		if (*m == '\n')
			m++;
		else
			break;
		if (*m)
			y += PARA_GAP;
	}
	gfx_set_clip(c0, r0, c1, r1); /* rtl: same - the clip as it was */
	/* the scroll bar, inside the card's end */
	if (g->scroll_max) {
		int th = g->msg_view * g->msg_view / g->msg_total, ty;

		if (th < 20)
			th = 20;
		ty = g->msg_y + (g->msg_view - th) * d->scroll / g->scroll_max;
		gfx_round_rect(rtl_x(g->x + DLG_W - 10, 3), ty, 3, th, 1,
			       C_INK3);
	}
}

/* an Android checkbox: a 18 px square at the row's start, a tick in it
 * when on, the text after it. rtl: placed - the square's box is mirrored,
 * the tick is a placed icon that keeps its own order. */
#define CHECK_SZ	18

static void draw_rows(const struct dlg *d, const struct geo *g)
{
	int i, y = g->rows_y;
	char fit[200];

	for (i = 0; i < d->nrows; i++) {
		const struct dlg_row *r = &d->rows[i];
		int rh = r->sub ? ROW_SUB_H : g->row_h, on = d->focus == i;
		uint16_t ink = r->off ? C_INK3 : on ? C_ACCENT : C_INK;
		int tx = g->x + DLG_PAD;

		if (on)
			gfx_round_rect(rtl_x(g->x + 8, DLG_W - 16), y,
				       DLG_W - 16, rh - 2, 12, C_SEL);
		if (r->on) {
			int bx = rtl_x(tx, CHECK_SZ), by = y + (rh - CHECK_SZ) / 2;

			gfx_round_rect(bx, by, CHECK_SZ, CHECK_SZ, 3,
				       *r->on ? C_ACCENT : C_INK3);
			/* the tick is white: C_FILL holds it at 4.5:1 or
			 * more in both themes, while C_PANEL is white in the
			 * light one (a white tick on white) */
			/* rtl: same - inset inside the already mirrored box */
			gfx_round_rect(bx + 2, by + 2, CHECK_SZ - 4,
				       CHECK_SZ - 4, 2,
				       *r->on ? C_FILL : C_PANEL);
			if (*r->on) {
				int iw = icon_width(ICON_CHECK, 16);

				rtl_icon(ICON_CHECK,
					 bx + (CHECK_SZ - iw) / 2,
					 y + rh / 2 - 8, 16, C_ONACC, 0);
			}
			tx += CHECK_SZ + 12;
		}
		if (r->radio) {
			/* a ring, and a dot in it when lit; the circle is
			 * the same whichever way it is read */
			/* rtl: placed - the box moves, the circle is round */
			float cx = (float)rtl_x(tx, CHECK_SZ) + CHECK_SZ / 2.0f;
			float cy = (float)y + rh / 2.0f;

			gfx_ring(cx, cy, 9.0f, 2.0f,
				 r->radio_on ? C_ACCENT : C_INK3);
			if (r->radio_on)
				gfx_circle(cx, cy, 5.0f, C_ACCENT);
			tx += CHECK_SZ + 12;
		}
		gfx_text_fit(fit, sizeof(fit), ROW_SIZE, g->x + DLG_W -
			     DLG_PAD - tx, r->text);
		rtl_text_start(tx, y + (r->sub ? 8 : 11 - (ROW_H - rh) / 2),
			       ROW_SIZE, ink, fit);
		if (r->sub) {
			gfx_text_fit(fit, sizeof(fit), SUB_SIZE, IW, r->sub);
			rtl_text_start(tx, y + 30, SUB_SIZE,
				       r->off ? C_INK3 : C_INK2, fit);
		}
		y += rh;
	}
}

static void draw_buttons(const struct dlg *d, const struct geo *g)
{
	int w[DLG_BTN_MAX], total = 0, i, x;
	char up[DLG_BTN_MAX][160];
	int maxw = (IW + 16 - BTN_GAP * (d->nbtn - 1)) / (d->nbtn ? d->nbtn : 1);

	for (i = 0; i < d->nbtn; i++) {
		char tmp[160];

		dlg_upper(tmp, sizeof(tmp), d->btn[i]);
		gfx_text_fit(up[i], sizeof(up[i]), BTN_SIZE,
			     maxw - 2 * BTN_PADX, tmp);
		w[i] = gfx_text_width(BTN_SIZE, up[i]) + 2 * BTN_PADX;
		total += w[i] + (i ? BTN_GAP : 0);
	}
	/* the end of the row, 8 px in from the card's edge ("NEGATIVE
	 * POSITIVE" at the right; mirrored, at the left) */
	x = g->x + DLG_W - 8 - total;
	for (i = 0; i < d->nbtn; i++) {
		int on = d->focus == d->nrows + i;

		if (on)
			gfx_round_rect(rtl_x(x, w[i]), g->btn_y, w[i], BTN_H,
				       BTN_H / 2, C_FILL);
		gfx_text_center(rtl_px(x + w[i] / 2), g->btn_y + 9, BTN_SIZE,
				on ? C_ONACC : C_ACCENT, up[i]);
		x += w[i] + BTN_GAP;
	}
}

static void draw_card(const struct dlg *d, const struct geo *g)
{
	gfx_round_rect(rtl_x(g->x, g->w), g->y, g->w, g->h, CARD_R, C_PANEL);
	if (g->title_n) {
		int c0, r0, c1, r1, b = g->title_y + g->title_n * TITLE_LH;

		/* only the lines that were given room (see layout()) */
		gfx_get_clip(&c0, &r0, &c1, &r1);
		gfx_set_clip(c0, g->title_y > r0 ? g->title_y : r0, c1,	/* rtl: same - rows */
			     b < r1 ? b : r1);
		para_medium(g->x + DLG_PAD, g->title_y, TITLE_SIZE, TITLE_LH,
			    IW, C_INK, d->title);
		gfx_set_clip(c0, r0, c1, r1);	/* rtl: same - the clip as it was */
	}
	if (g->msg_total)
		draw_message(d, g);
	if (d->nrows)
		draw_rows(d, g);
	if (d->nbtn)
		draw_buttons(d, g);
}

#ifdef X7_HEADLESS
static void say(const struct dlg *d, const struct geo *g, float p)
{
	static char last[400];
	char line[400], b[DLG_BTN_MAX][160];
	int i, o;

	o = snprintf(line, sizeof(line), "title=[%s] rows=%d buttons=",
		     d->title ? d->title : "", d->nrows);
	for (i = 0; i < d->nbtn; i++) {
		dlg_upper(b[i], sizeof(b[i]), d->btn[i]);
		o += snprintf(line + o, sizeof(line) - (size_t)o, "[%s]",
			      b[i]);
	}
	o += snprintf(line + o, sizeof(line) - (size_t)o,
		      " focus=%d card=%d,%d,%d,%d scroll=%d/%d", d->focus,
		      g->x, g->y, g->w, g->h, d->scroll, g->scroll_max);
	if (o >= (int)sizeof(line))
		o = (int)sizeof(line) - 1;
	/* a checkbox's value is part of what the dialog says: the harness
	 * can tell a ticked row from an unticked one without reading pixels */
	{
		int ck = -1;

		for (i = 0; i < d->nrows; i++)
			if (d->rows[i].on) {
				ck = *d->rows[i].on;
				break;
			}
		if (ck >= 0)
			o += snprintf(line + o, sizeof(line) - (size_t)o,
				      " check=%d", ck);
		/* and the lit radio button, the same way */
		for (i = 0; i < d->nrows; i++)
			if (d->rows[i].radio && d->rows[i].radio_on) {
				if (o < (int)sizeof(line))
					snprintf(line + o,
						 sizeof(line) - (size_t)o,
						 " radio=%d", i);
				break;
			}
	}
	if (strcmp(line, last) && p >= 1.0f) {
		snprintf(last, sizeof(last), "%s", line);
		fprintf(stderr, "x7fe: dialog %s\n", line);
	}
}
#endif

void dlg_draw(struct dlg *d)
{
	struct geo g;
	float p = progress(d);
	int c0, r0, c1, r1, scrim = (int)((float)SCRIM * p + 0.5f);
	int rx, ry, rw, rh;

	layout(d, &g);
	if (d->scroll > g.scroll_max)
		d->scroll = g.scroll_max;
	opening = p < 1.0f;
	scrim_and_shadow(g.x, g.y, g.w, g.h, scrim);
	if (p >= 1.0f) {
		draw_card(d, &g);
#ifdef X7_HEADLESS
		say(d, &g, p);
#endif
		return;
	}
	/* opening: the card scaled up from 85 % and faded in over what is
	 * under it (the page with its scrim) */
	gfx_get_clip(&c0, &r0, &c1, &r1);
	rx = g.x - 12;
	ry = g.y - 12;
	rw = g.w + 24;
	rh = g.h + 28;
	if (rx < 0)
		rx = 0;
	if (ry < 0)
		ry = 0;
	if (rx + rw > 640)
		rw = 640 - rx;
	if (ry + rh > 480)
		rh = 480 - ry;
	{
		uint16_t *bg = malloc((size_t)rw * rh * sizeof(uint16_t));
		uint16_t *dr = malloc((size_t)rw * rh * sizeof(uint16_t));
		int y, x;

		if (!bg || !dr) {
			free(bg);
			free(dr);
			draw_card(d, &g);
			return;
		}
		for (y = 0; y < rh; y++)
			memcpy(bg + (size_t)y * rw, &gfx_hi[ry + y][rx],
			       (size_t)rw * sizeof(uint16_t));
		draw_card(d, &g);
		for (y = 0; y < rh; y++)
			memcpy(dr + (size_t)y * rw, &gfx_hi[ry + y][rx],
			       (size_t)rw * sizeof(uint16_t));
		{
			float s = 0.85f + 0.15f * p;
			int a = (int)(32.0f * p + 0.5f);
			float cxf = (float)(g.x + g.w / 2) - (float)rx;
			float cyf = (float)(g.y + g.h / 2) - (float)ry;

			for (y = 0; y < rh; y++) {
				int ay = ry + y;

				if (ay < r0 || ay >= r1)
					continue;
				for (x = 0; x < rw; x++) {
					int ax = rx + x, sx, sy;

					if (ax < c0 || ax >= c1)
						continue;
					sx = (int)(cxf + ((float)x - cxf) / s);
					sy = (int)(cyf + ((float)y - cyf) / s);
					if (sx < 0 || sy < 0 || sx >= rw ||
					    sy >= rh) {
						gfx_hi[ay][ax] = bg[(size_t)y * rw + x];
						continue;
					}
					gfx_hi[ay][ax] = mix565(
						bg[(size_t)y * rw + x],
						dr[(size_t)sy * rw + sx],
						(uint32_t)a);
				}
			}
		}
		free(bg);
		free(dr);
	}
}
