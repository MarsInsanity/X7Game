// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hints - the button hints and the panel chrome, see hints.h. Both mirror
 * themselves right to left: the callers pass the design's coordinates.
 */
/* rtl: mirrored */
#ifdef X7_HEADLESS
#include <stdio.h>
#include <string.h>
#endif

#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "mirror.h"
#include "theme.h"

/* the hint groups, right-aligned ending at x=630, 10 px apart: each =
 * the button with its label 5 px into the group at top 453. A one
 * character button is drawn in a 20 px circle (#D9D9D9) as before; a
 * word (START, SELECT) goes in a pill (round rect, height 20, radius
 * 10, #D9D9D9) with the word at HINT_TEXT centred in it. The D-pad is a
 * circle like a letter's, a cross in it; its ◄► and ▲▼ are a 34 px pill
 * with two triangles */

#define DPAD_PILL_W	34	/* the ◄► and ▲▼ pills: 34 x 20 */

/* the D-pad pills ("\002", "\003": one character, not a letter) */
static int is_dpad_pill(const char *letter)
{
	return letter[0] == HINT_DPAD_H[0] || letter[0] == HINT_DPAD_V[0];
}

/* one hint group's width: the button (circle or pill) and its label */
static int hint_w(const char *letter, const char *label)
{
	int lw = gfx_text_width(HINT_TEXT, T(label));

	if (letter[0] == HINT_DPAD_LR[0])
		return 25 + lw;
	if (is_dpad_pill(letter))
		return DPAD_PILL_W + 5 + lw;
	return letter[1] ? gfx_text_width(HINT_TEXT, letter) + 16 + 5 + lw : 25 + lw;
}

/* The D-pad pills of the settings mock-ups (Battery, Storage): a 34 x 20
 * pill at x with two triangles, ◄► (a view to the left or the right) or
 * ▲▼ (up and down a list). Both are drawn the same way round in a
 * right-to-left UI: ◄► is its own mirror image, and ▲▼ names two
 * directions that do not turn (as the cross does not); only the place
 * moves. */
static void draw_dpad_pill(int x, int vertical)
{
	float fx = (float)x;

	/* rtl: placed - x is draw_hints()' M(); the glyph does not turn */
	gfx_round_rect(x, 450, DPAD_PILL_W, 20, 10, C_SURFACE);
	if (!vertical) {
		float l[6] = { fx + 13, 455, fx + 13, 465, fx + 7, 460 };
		float r[6] = { fx + 21, 455, fx + 21, 465, fx + 27, 460 };

		gfx_triangle(l, C_INK);
		gfx_triangle(r, C_INK);
	} else {
		float u[6] = { fx + 6, 463, fx + 16, 463, fx + 11, 456 };
		float d[6] = { fx + 18, 457, fx + 28, 457, fx + 23, 464 };

		gfx_triangle(u, C_INK);
		gfx_triangle(d, C_INK);
	}
}

/* what the test build's log calls a button */
#ifdef X7_HEADLESS
static const char *log_name(const char *letter)
{
	return letter[0] == HINT_DPAD_LR[0] ? "DPAD" :
	       letter[0] == HINT_DPAD_H[0] ? "DPAD-H" :
	       letter[0] == HINT_DPAD_V[0] ? "DPAD-V" : letter;
}
#endif

/* the owner's D-pad (its left and right): in the 20 px circle at x a
 * cross 16 px wide, two 6 x 16 bars, outlined; a dot in each of its
 * left and right arms */
static void draw_dpad_lr(int x)
{
	/* the outline 1 px inside the cross's edge (on pixel centres) */
	static const float o[2 * 13] = {
		7.5f, 2.5f, 12.5f, 2.5f, 12.5f, 7.5f, 17.5f, 7.5f,
		17.5f, 12.5f, 12.5f, 12.5f, 12.5f, 17.5f, 7.5f, 17.5f,
		7.5f, 12.5f, 2.5f, 12.5f, 2.5f, 7.5f, 7.5f, 7.5f, 7.5f, 2.5f,
	};
	float v[2 * 13];
	int i;

	/* rtl: placed - x is draw_hints()' M(); the cross is symmetric */
	gfx_circle((float)x + 10, 460, 10, C_SURFACE);
	for (i = 0; i < 13; i++) {
		v[2 * i] = (float)x + o[2 * i];
		v[2 * i + 1] = 450 + o[2 * i + 1];
	}
	gfx_stroke(v, 13, 1, C_INK);
	gfx_fill(x + 4, 459, 2, 2, C_INK);
	gfx_fill(x + 14, 459, 2, 2, C_INK);
}

void draw_hints(const char *const *letters, const char *const *labels,
		int n)
{
	int cursor, i, total, rtl = i18n_rtl();
	int cx0, cy0, cx1, cy1;

	/* the hint row (450..470) is not being drawn (the floating carousel's
	 * frames draw only its rows): nothing to lay out */
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	if (cy1 <= 448 || cy0 >= 472)
		return;
	/* a line wider than the screen (a longer language): the group at
	 * the left goes, then the next; the main action, A at the right,
	 * stays */
	for (;;) {
		total = 10 * (n - 1);
		for (i = 0; i < n; i++)
			total += hint_w(letters[i], labels[i]);
		if (total <= 620 || n <= 1)
			break;
		letters++;
		labels++;
		n--;
	}
#ifdef X7_HEADLESS
	{
		/* the test build says what the hint line holds, when it
		 * changes */
		static char last[256];
		char line[256];
		size_t o = 0;

		line[0] = 0;
		for (i = 0; i < n && o < sizeof(line); i++)
			o += (size_t)snprintf(line + o, sizeof(line) - o, "%s[%s %s]",
					      i ? " " : "",
					      log_name(letters[i]), labels[i]);
		if (strcmp(line, last)) {
			snprintf(last, sizeof(last), "%s", line);
			fprintf(stderr, "x7fe: hints %s\n", line);
		}
	}
#endif
	/* Right to left, the whole line is the mirror image: it ends at
	 * x 10, the main action at the far left, each label before (left
	 * of) its button. M() mirrors a box's left edge. */
#define M(x, w)	(rtl ? 640 - (x) - (w) : (x))
	cursor = 630;
	for (i = n - 1; i >= 0; i--) {
		/* the labels are English keys (N_): translated here */
		const char *label = T(labels[i]);
		int lw = gfx_text_width(HINT_TEXT, label);
		int bw, gw, gx, tw;

		if (letters[i][0] == HINT_DPAD_LR[0]) {
			bw = 20;
			gw = 25 + lw;
			gx = cursor - gw;
			/* the cross is symmetric: only its place moves */
			draw_dpad_lr(M(gx, 20));
		} else if (is_dpad_pill(letters[i])) {
			bw = DPAD_PILL_W;
			gw = bw + 5 + lw;
			gx = cursor - gw;
			draw_dpad_pill(M(gx, bw),
				       letters[i][0] == HINT_DPAD_V[0]);
		} else if (letters[i][1]) {	/* a word: the pill */
			tw = gfx_text_width(HINT_TEXT, letters[i]);
			bw = tw + 16;
			gw = bw + 5 + lw;
			gx = cursor - gw;
			gfx_round_rect(M(gx, bw), 450, bw, 20, 10, C_SURFACE);
			gfx_text_center(M(gx, bw) + bw / 2, HINT_TOP, HINT_TEXT, C_INK,
					letters[i]);
		} else {		/* a letter: the circle */
			bw = 20;
			gw = 25 + lw;
			gx = cursor - gw;
			gfx_circle((float)M(gx, 20) + 10, 460, 10, C_SURFACE);
			gfx_text_center(M(gx, 20) + 10, HINT_TOP, HINT_TEXT, C_INK,
					letters[i]);
		}
		gfx_text(M(gx + bw + 5, lw), HINT_TOP, HINT_TEXT, C_INK, label);
		cursor = gx - 10;
	}
#undef M
}

/* the panel at the design's box, mirrored as a box right to left (the
 * panels are symmetric about x 320, but for the in-game menu's) */
void draw_panel_chrome(int x, int y, int w, int h)
{
	gfx_round_rect(rtl_x(x, w), y, w, h, 10, C_BORDER);
	gfx_round_rect(rtl_x(x + 2, w - 4), y + 2, w - 4, h - 4, 8, C_PANEL);
}
