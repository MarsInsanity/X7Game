// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * emptyhome - the Games tab with no games, see emptyhome.h.
 *
 * Under the title, a file manager window of our own drawing (both
 * themes, no pictures): a title bar, a toolbar with the arrows and the
 * address X7DATA (SD card) › roms, a navigation pane (This PC, the card
 * highlighted, Downloads) and a details view (Name | Type) with the
 * system folders by their real names from systems.txt. A mouse pointer
 * drags game.gba (Downloads' item in the pane) onto the gba row, which
 * lights up as the
 * drop target; the file lands and the loop starts over (Reduce motion
 * Mild: slower and a shorter way; Max: one still moment, the file over
 * the lit row). The way stays well above the toast's place, and frame.c
 * draws only the rows the file moved in.
 *
 * Right to left the window stays as drawn (docs/RTL-PLAN.md D3): it is a
 * picture of a computer's screen, like a model, and is not mirrored; the
 * title and the subtitle above it are centred either way.
 */
/* rtl: screen */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "blend.h"
#include "emptyhome.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "frameclock.h"
#include "motion.h"
#include "theme.h"
#include "toast.h"
#include "usbxfer.h"

#define SYSTEMS_TXT	"/usr/share/x7game/systems.txt"
#define DATA_STATE	"/run/x7-data.state"

/* the window (screen pixels) */
#define WIN_X		24
#define WIN_Y		132
#define WIN_W		592
#define WIN_B		440			/* its bottom */
#define BAR_H		24			/* the title bar */
#define TOOL_H		32			/* the toolbar */
#define BODY_Y		(WIN_Y + BAR_H + TOOL_H)
#define PANE_W		210			/* the navigation pane */
#define DET_X		(WIN_X + PANE_W)	/* the details view */
#define HEAD_H		24			/* its column headers */
#define ROW_H		28			/* a row, of either */
#define ROW0_Y		(BODY_Y + HEAD_H)	/* the first folder row */
#define TYPE_X		(DET_X + 216)		/* the Type column */
#define PANE_Y		(BODY_Y + 6)		/* the first pane row */
/* the rows of the details view that fit above the window's bottom */
#define NROWS		((WIN_B - 4 - ROW0_Y) / ROW_H)
#define MAX_FOLDERS	G_MAX_SYSTEMS

/* systems.txt's folders, sorted as a file manager sorts them */
static char folders[MAX_FOLDERS][32];
static int nfolders, target;	/* target: the drop folder (gba) */
static int first;		/* the first one shown (the view's scroll) */
static int folders_read;

/* the frame's moment of the animation */
struct moment {
	float s;		/* along the way, 0 Downloads .. 1 the gba row */
	float size;		/* the file's scale (it shrinks as it lands) */
	int alpha;		/* the dragged file, 0..32 */
	int hover;		/* the drop target lit, 0..32 */
};

static struct moment now_m;
static int have_prev, prev_y0, prev_y1;
static long prev_key = -1;

/* SCAN AGAIN: 1 asked, its frame not up yet; 2 the frame is up */
static int busy;

/* ------------------------------------------------------------ folders */

static int by_name(const void *a, const void *b)
{
	return strcmp(a, b);
}

/* every folder of systems.txt, sorted by name; the file goes into gba
 * (the first one when there is no gba). The view is scrolled so gba sits
 * fourth from the top, as after a little scroll, which keeps the drag
 * well above the toast's place. */
static void read_folders(void)
{
	char full[600], line[512];
	FILE *f;
	int i, rows;

	if (folders_read)
		return;
	folders_read = 1;
	nfolders = 0;
	path_of(full, sizeof(full), SYSTEMS_TXT);
	f = fopen(full, "re");
	if (f) {
		while (nfolders < MAX_FOLDERS && fgets(line, sizeof(line), f)) {
			if (line[0] == '#' ||
			    sscanf(line, "%31s", folders[nfolders]) != 1)
				continue;
			nfolders++;
		}
		fclose(f);
	}
	if (!nfolders) {
		/* i18n: no */
		snprintf(folders[0], sizeof(folders[0]), "gba");
		nfolders = 1;
	}
	qsort(folders, (size_t)nfolders, sizeof(folders[0]), by_name);
	target = 0;
	for (i = 0; i < nfolders; i++)
		/* i18n: no */
		if (!strcmp(folders[i], "gba"))
			target = i;
	rows = NROWS;
	first = target - 3 > 0 ? target - 3 : 0;
	if (first + rows > nfolders)
		first = nfolders - rows > 0 ? nfolders - rows : 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: emptyhome folders %d, rows %d from %s, into %s "
		"(row %d)\n", nfolders, rows, folders[first], folders[target],
		target - first);
#endif
}

/* the drop target's row on the screen */
static int target_y(void)
{
	return ROW0_Y + (target - first) * ROW_H;
}

/* ---------------------------------------------------------- the moment */

/* where the file lies: Downloads' item, the fourth row of the pane */
#define ITEM_Y		(PANE_Y + 3 * ROW_H)

/* the pointer's way: from the item under Downloads, up through the pane,
 * onto the gba row just past its name */
static void way(float s, float *x, float *y)
{
	float x0 = WIN_X + 40, y0 = ITEM_Y + 8;
	float cx = DET_X - 40, cy = (float)target_y() + 8;
	float x1 = DET_X + 84, y1 = (float)target_y() + 8;
	float u = 1 - s;

	*x = u * u * x0 + 2 * u * s * cx + s * s * x1;
	*y = u * u * y0 + 2 * u * s * cy + s * s * y1;
}

static float smooth(float t)
{
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	return t * t * (3 - 2 * t);
}

/* where the way starts (Mild: a shorter way) */
static float way_start(void)
{
	return motion_level() == MOTION_MILD ? 0.45f : 0;
}

static void moment_at(long long ms, struct moment *m)
{
	int level = motion_level();
	float period = level == MOTION_MILD ? 3600 : 2600, p, s0 = way_start();

	m->size = 1;
	m->alpha = 32;
	m->hover = 0;
	if (level == MOTION_MAX) {
		/* one still moment: the file over the lit gba row */
		m->s = 1;
		m->hover = 32;
		return;
	}
	p = (float)(ms % (long long)period) / period;
	if (p < 0.10f) {		/* picked up */
		m->s = s0;
		m->alpha = (int)(32 * p / 0.10f);
	} else if (p < 0.62f) {		/* dragged */
		m->s = s0 + (1 - s0) * smooth((p - 0.10f) / 0.52f);
		m->hover = p > 0.55f ? (int)(32 * (p - 0.55f) / 0.07f) : 0;
	} else if (p < 0.78f) {		/* over the drop target */
		m->s = 1;
		m->hover = 32;
	} else if (p < 0.90f) {		/* it lands */
		float q = (p - 0.78f) / 0.12f;

		m->s = 1;
		m->size = 1 - 0.6f * q;
		m->alpha = (int)(32 * (1 - q));
		m->hover = 32;
	} else {			/* the row lets go */
		m->s = 1;
		m->alpha = 0;
		m->hover = (int)(32 * (1 - (p - 0.90f) / 0.10f));
	}
}

/* the dragged file's box beside the pointer's tip (x, y), on its row */
#define DRAG_DX		16
#define DRAG_DY		(-4)
#define DRAG_H		22

/* the hi rows the moment covers: the dragged file with its pointer, and
 * the drop target's row */
static void moment_rows(const struct moment *m, int *y0, int *y1)
{
	float x, y;

	way(m->s, &x, &y);
	*y0 = (int)y + DRAG_DY - 3;
	*y1 = (int)y + 24;		/* the pointer's foot */
	/* the drop target's row, and the item it came from (it dims) */
	if (*y0 > target_y())
		*y0 = target_y();
	if (*y1 < target_y() + ROW_H)
		*y1 = target_y() + ROW_H;
	if (*y0 > ITEM_Y)
		*y0 = ITEM_Y;
	if (*y1 < ITEM_Y + ROW_H)
		*y1 = ITEM_Y + ROW_H;
}

static int page_up(void)
{
	return state == ST_HOME && games_nshown() == 0 && !panel &&
	       !repair_open && games_share_ready();
}

int emptyhome_tick(int *y0, int *y1)
{
	struct moment m;
	long key;
	int a0, a1;

	if (!page_up() || busy) {
		have_prev = 0;
		prev_key = -1;
		return 0;
	}
	read_folders();
	moment_at(now_ms(), &m);
	now_m = m;
	key = (long)(m.s * 400) * 1000000L + (long)(m.size * 40) * 10000L +
	      m.alpha * 100L + m.hover / 2;
	if (key == prev_key)
		return 0;
	prev_key = key;
	moment_rows(&m, &a0, &a1);
	*y0 = a0;
	*y1 = a1;
	if (have_prev) {
		if (prev_y0 < *y0)
			*y0 = prev_y0;
		if (prev_y1 > *y1)
			*y1 = prev_y1;
	}
#ifdef X7_HEADLESS
	{
		/* the test build: how low the moving file ever goes (the
		 * toast's place is far below) */
		static int lowest;

		if (a1 > lowest) {
			lowest = a1;
			fprintf(stderr, "x7fe: emptyhome moving rows to %d\n",
				lowest);
		}
	}
#endif
	have_prev = 1;
	prev_y0 = a0;
	prev_y1 = a1;
	if (*y0 < 0)
		*y0 = 0;
	if (*y1 > 480)
		*y1 = 480;
	return 1;
}

/* ------------------------------------------------------------ colours */

static int dark(void)
{
	return theme_is_dark();
}

static uint16_t win_bg(void)		/* the details view */
{
	return dark() ? RGB(0x1C, 0x1C, 0x21) : RGB(0xFF, 0xFF, 0xFF);
}

static uint16_t bar_bg(void)		/* title bar and toolbar */
{
	return dark() ? RGB(0x2A, 0x2A, 0x32) : RGB(0xEE, 0xEF, 0xF4);
}

static uint16_t pane_bg(void)
{
	return dark() ? RGB(0x22, 0x22, 0x29) : RGB(0xF6, 0xF7, 0xFA);
}

static uint16_t line_col(void)
{
	return dark() ? RGB(0x3A, 0x3A, 0x44) : RGB(0xD8, 0xDA, 0xE2);
}

static uint16_t folder_body(void)
{
	return dark() ? RGB(0xD9, 0xA4, 0x3A) : RGB(0xF5, 0xC1, 0x4E);
}

static uint16_t folder_tab(void)
{
	return dark() ? RGB(0xB0, 0x82, 0x26) : RGB(0xDE, 0xA0, 0x2C);
}

/* -------------------------------------------------------------- icons */

/* a folder w x h at (x, y): its tab, then its body */
static void folder(int x, int y, int w, int h)
{
	int r = h / 8 > 2 ? h / 8 : 2;

	gfx_round_rect(x, y, w * 2 / 5, h / 3, r, folder_tab());
	gfx_round_rect(x, y + h / 6, w, h - h / 6, r, folder_body());
}

/* a line through points (x, y pairs, n of them) */
static void line(const float *p, int n, float w, uint16_t c)
{
	gfx_stroke(p, n, w, c);
}

/* the screen of a computer: This PC */
static void icon_pc(int x, int y)
{
	float st[4] = { (float)x + 9, (float)y + 13, (float)x + 9,
			(float)y + 16 };
	float ft[4] = { (float)x + 5, (float)y + 16.5f, (float)x + 13,
			(float)y + 16.5f };

	gfx_round_rect(x, y + 1, 18, 12, 2, C_INK2);
	gfx_fill(x + 2, y + 3, 14, 8, dark() ? RGB(0x5F, 0x8F, 0xE0) :
		 RGB(0x8F, 0xBB, 0xF5));
	line(st, 2, 1.6f, C_INK2);
	line(ft, 2, 1.6f, C_INK2);
}

/* a card drive: a flat box with a light */
static void icon_drive(int x, int y)
{
	gfx_round_rect(x, y + 4, 18, 11, 3, C_INK2);
	gfx_fill(x + 2, y + 6, 14, 3, dark() ? RGB(0x55, 0x55, 0x60) :
		 RGB(0xC8, 0xCA, 0xD2));
	gfx_circle((float)x + 14.5f, (float)y + 12, 1.3f, RGB(0x42, 0xD3, 0x7B));
}

/* Downloads: an arrow down onto a tray */
static void icon_down(int x, int y)
{
	float a[4] = { (float)x + 9, (float)y + 2, (float)x + 9,
		       (float)y + 11 };
	float h[6] = { (float)x + 5, (float)y + 8, (float)x + 9,
		       (float)y + 12, (float)x + 13, (float)y + 8 };
	float t[8] = { (float)x + 3, (float)y + 12, (float)x + 3,
		       (float)y + 16, (float)x + 15, (float)y + 16,
		       (float)x + 15, (float)y + 12 };

	line(a, 2, 2, C_ACCENT);
	line(h, 3, 2, C_ACCENT);
	line(t, 4, 1.6f, C_INK2);
}

/* a page with its corner folded */
static void icon_file(int x, int y, uint16_t ink, uint16_t fill)
{
	float p[2 * 6] = {
		(float)x + 1, (float)y + 1, (float)x + 8, (float)y + 1,
		(float)x + 12, (float)y + 5, (float)x + 12, (float)y + 16,
		(float)x + 1, (float)y + 16, (float)x + 1, (float)y + 1,
	};
	float c[2 * 3] = {
		(float)x + 8, (float)y + 1, (float)x + 8, (float)y + 5,
		(float)x + 12, (float)y + 5,
	};

	gfx_fill(x + 2, y + 2, 10, 14, fill);
	line(p, 6, 1.3f, ink);
	line(c, 3, 1.1f, ink);
}

/* the arrows of the toolbar: back, forward (not now), up */
static void icon_arrow(int cx, int cy, int dir, uint16_t c)
{
	float a[4], h[6];

	if (dir == 2) {		/* up */
		a[0] = a[2] = (float)cx;
		a[1] = (float)cy + 6;
		a[3] = (float)cy - 6;
		h[0] = (float)cx - 5;
		h[1] = (float)cy - 1;
		h[2] = (float)cx;
		h[3] = (float)cy - 6;
		h[4] = (float)cx + 5;
		h[5] = (float)cy - 1;
	} else {
		float d = dir ? 1.0f : -1.0f;

		a[0] = (float)cx - 6 * d;
		a[2] = (float)cx + 6 * d;
		a[1] = a[3] = (float)cy;
		h[0] = (float)cx + 1 * d;
		h[1] = (float)cy - 5;
		h[2] = (float)cx + 6 * d;
		h[3] = (float)cy;
		h[4] = (float)cx + 1 * d;
		h[5] = (float)cy + 5;
	}
	line(a, 2, 1.8f, c);
	line(h, 3, 1.8f, c);
}

/* the mouse pointer, its tip at (x, y) */
static void draw_pointer(float x, float y, float k)
{
	static const float o[2 * 8] = {
		0, 0, 0, 17, 4, 13, 7, 20, 10, 19, 7, 12, 12, 12, 0, 0,
	};
	/* the fill as triangles: the head, then the stem */
	static const int tri[5][3] = {
		{ 0, 1, 2 }, { 0, 2, 5 }, { 0, 5, 6 }, { 2, 3, 4 }, { 2, 4, 5 },
	};
	float v[2 * 8], t[6];
	int i, j;

	for (i = 0; i < 8; i++) {
		v[2 * i] = x + o[2 * i] * k;
		v[2 * i + 1] = y + o[2 * i + 1] * k;
	}
	for (i = 0; i < 5; i++) {
		for (j = 0; j < 3; j++) {
			t[2 * j] = v[2 * tri[i][j]];
			t[2 * j + 1] = v[2 * tri[i][j] + 1];
		}
		gfx_triangle(t, C_BG);
	}
	gfx_stroke(v, 8, 1.4f, C_INK);
}

/* ------------------------------------------------------------- window */

/* text fit into w px, drawn at (x, y) */
static void text_fit(int x, int y, int size, int w, uint16_t c,
		     const char *s)
{
	char buf[160];

	gfx_text_fit(buf, sizeof(buf), size, w, s);
	gfx_text(x, y, size, c, buf);
}

/* the title bar: the folder, its name, the window's three buttons */
static void draw_bar(void)
{
	float mn[4] = { WIN_X + WIN_W - 82, WIN_Y + 12, WIN_X + WIN_W - 72,
			WIN_Y + 12 };
	float x1[4] = { WIN_X + WIN_W - 22, WIN_Y + 7, WIN_X + WIN_W - 13,
			WIN_Y + 16 };
	float x2[4] = { WIN_X + WIN_W - 22, WIN_Y + 16, WIN_X + WIN_W - 13,
			WIN_Y + 7 };
	float sq[10] = { WIN_X + WIN_W - 51, WIN_Y + 7, WIN_X + WIN_W - 42,
			 WIN_Y + 7, WIN_X + WIN_W - 42, WIN_Y + 16,
			 WIN_X + WIN_W - 51, WIN_Y + 16, WIN_X + WIN_W - 51,
			 WIN_Y + 7 };

	folder(WIN_X + 10, WIN_Y + 5, 18, 14);
	/* i18n: no */
	gfx_text(WIN_X + 34, WIN_Y + 4, 15, C_INK, "roms");
	line(mn, 2, 1.4f, C_INK2);
	line(sq, 5, 1.4f, C_INK2);
	line(x1, 2, 1.4f, C_INK2);
	line(x2, 2, 1.4f, C_INK2);
}

/* the toolbar: the arrows and the address */
static void draw_toolbar(void)
{
	int y = WIN_Y + BAR_H, ax = WIN_X + 98, aw = WIN_W - 98 - 10;
	char addr[160];
	int x;

	icon_arrow(WIN_X + 18, y + TOOL_H / 2, 0, C_INK2);
	icon_arrow(WIN_X + 46, y + TOOL_H / 2, 1, C_INK3);
	icon_arrow(WIN_X + 74, y + TOOL_H / 2, 2, C_INK2);
	gfx_round_rect(ax, y + 4, aw, TOOL_H - 8, 6, win_bg());
	icon_drive(ax + 8, y + 6);
	/* i18n: no */
	snprintf(addr, sizeof(addr), "%s \xE2\x80\xBA roms",
		 T("X7DATA (SD card)"));
	x = ax + 32;
	text_fit(x, y + 8, 15, aw - 40, C_INK, addr);
}

/* the navigation pane: This PC, the card (lit), Downloads */
static void draw_pane(int dragged)
{
	int y = PANE_Y, w = PANE_W - 12;
	char name[48];
	uint16_t ink, ink2;

	icon_pc(WIN_X + 10, y + 5);
	text_fit(WIN_X + 34, y + 6, 15, w - 34, C_INK, T("This PC"));
	y += ROW_H;
	gfx_round_rect(WIN_X + 6, y + 1, PANE_W - 12, ROW_H - 2, 5, C_SEL);
	icon_drive(WIN_X + 22, y + 5);
	text_fit(WIN_X + 46, y + 6, 15, w - 46, C_ACCENT,
		 T("X7DATA (SD card)"));
	y += ROW_H;
	icon_down(WIN_X + 10, y + 5);
	text_fit(WIN_X + 34, y + 6, 15, w - 34, C_INK, T("Downloads"));
	/* its file, dimmed while a copy of it is dragged */
	y += ROW_H;
	ink = mix565(C_INK, pane_bg(), (uint32_t)dragged / 2);
	ink2 = mix565(C_INK2, pane_bg(), (uint32_t)dragged / 2);
	icon_file(WIN_X + 24, y + 5, ink2, mix565(C_BG, pane_bg(),
						 (uint32_t)dragged / 2));
	/* i18n: no */
	snprintf(name, sizeof(name), "game.%s", folders[target]);
	gfx_text(WIN_X + 44, y + 6, 15, ink, name);
}

/* the details: Name | Type, the folders shown, the drop target lit, a
 * "..." row when more remain below, and the scrollbar */
static void draw_details(int hover)
{
	/* i18n: no */
	const char *more = "\xE2\x80\xA6";
	int y = BODY_Y, i, rows = NROWS, nw = TYPE_X - DET_X - 40;
	int tw = WIN_X + WIN_W - TYPE_X - 16;
	int shown = nfolders - first, th, ty, track = WIN_B - 8 - ROW0_Y;

	text_fit(DET_X + 40, y + 5, 15, nw, C_INK2, T("Name"));
	text_fit(TYPE_X, y + 5, 15, tw, C_INK2, T("Type"));
	gfx_fill(TYPE_X - 10, y + 4, 1, HEAD_H - 8, line_col());
	gfx_fill(DET_X + 8, y + HEAD_H - 1, WIN_X + WIN_W - DET_X - 16, 1,
		 line_col());
	if (shown > rows)
		shown = rows - 1;	/* the last row says there is more */
	y = ROW0_Y;
	for (i = 0; i < shown; i++, y += ROW_H) {
		int f = first + i;

		if (f == target && hover > 0) {
			/* the drop target */
			uint16_t c = mix565(win_bg(), C_SEL, (uint32_t)hover);

			gfx_round_rect(DET_X + 6, y + 1,
				       WIN_X + WIN_W - DET_X - 18, ROW_H - 2,
				       5, c);
		}
		folder(DET_X + 14, y + 7, 18, 14);
		gfx_text(DET_X + 40, y + 6, 16,
			 f == target && hover > 16 ? C_ACCENT : C_INK,
			 folders[f]);
		text_fit(TYPE_X, y + 7, 15, tw, C_INK2, T("File folder"));
	}
	if (first + shown < nfolders)
		gfx_text(DET_X + 40, y + 4, 16, C_INK2, more);
	/* the scrollbar: where the shown rows lie in the whole list */
	if (nfolders > rows) {
		th = track * rows / nfolders;
		ty = ROW0_Y + track * first / nfolders;
		gfx_round_rect(WIN_X + WIN_W - 8, ROW0_Y, 4, track, 2,
			       line_col());
		gfx_round_rect(WIN_X + WIN_W - 8, ty, 4, th, 2, C_INK3);
	}
}

static void draw_window(int hover, int dragged)
{
	/* a soft shadow, the frame, then its parts */
	gfx_round_rect(WIN_X + 2, WIN_Y + 4, WIN_W, WIN_B - WIN_Y, 10,
		       dark() ? RGB(0x08, 0x08, 0x0A) : RGB(0xE2, 0xE4, 0xEA));
	gfx_round_rect(WIN_X - 1, WIN_Y - 1, WIN_W + 2, WIN_B - WIN_Y + 2, 10,
		       line_col());
	gfx_round_rect(WIN_X, WIN_Y, WIN_W, WIN_B - WIN_Y, 9, bar_bg());
	gfx_fill(WIN_X, BODY_Y, PANE_W, WIN_B - BODY_Y - 9, pane_bg());
	gfx_round_rect(WIN_X, WIN_B - 20, PANE_W, 20, 9, pane_bg());
	gfx_fill(WIN_X + 10, WIN_B - 20, PANE_W - 10, 20, pane_bg());
	gfx_fill(DET_X, BODY_Y, WIN_W - PANE_W, WIN_B - BODY_Y - 9, win_bg());
	gfx_round_rect(DET_X, WIN_B - 20, WIN_W - PANE_W, 20, 9, win_bg());
	gfx_fill(DET_X, WIN_B - 20, WIN_W - PANE_W - 10, 20, win_bg());
	gfx_fill(WIN_X, BODY_Y, WIN_W, 1, line_col());
	gfx_fill(DET_X, BODY_Y, 1, WIN_B - BODY_Y, line_col());
	draw_bar();
	draw_toolbar();
	draw_pane(dragged);
	draw_details(hover);
}

/* the dragged file: a translucent ghost of its icon and name beside the
 * pointer */
static void draw_drag(const struct moment *m)
{
	char name[48];
	float x, y;
	int bx, by, w, h, a = m->alpha;
	uint16_t under = win_bg();

	if (a <= 0)
		return;
	way(m->s, &x, &y);
	/* i18n: no */
	snprintf(name, sizeof(name), "game.%s", folders[target]);
	w = (int)((float)(gfx_text_width(15, name) + 30) * m->size);
	h = (int)((float)DRAG_H * m->size);
	bx = (int)x + DRAG_DX;
	by = (int)y + DRAG_DY;
	if (w > 8 && h > 6) {
		/* the ghost: light, a little see-through */
		gfx_round_rect(bx, by, w, h, h / 3,
			       mix565(under, C_SURFACE, (uint32_t)(a * 3 / 4)));
		if (m->size > 0.8f) {
			icon_file(bx + 5, by + 3, mix565(under, C_INK2,
							 (uint32_t)a),
				  mix565(under, C_BG, (uint32_t)a));
			gfx_text(bx + 22, by + 4, 15,
				 mix565(under, C_INK, (uint32_t)(a * 7 / 8)),
				 name);
		}
	}
	if (a >= 16)
		draw_pointer(x, y, 1.1f);
}

static void draw_busy(void)
{
	const char *s = T("Scanning for games...");
	int w = gfx_text_width(20, s) + 60;

	draw_panel_chrome(320 - w / 2, 205, w, 70);
	gfx_text_center(320, 228, 20, C_INK, s);
#ifdef X7_HEADLESS
	if (busy == 1)
		fprintf(stderr, "x7fe: emptyhome scanning frame\n");
#endif
	busy = 2;	/* on the screen with this frame */
}

/* the subtitle: one line, or lines of even length in a centred block
 * (no lone word or character at the end): the narrowest width that keeps
 * the same number of lines, worked out once per text */
static void draw_subtitle(int y, const char *sub)
{
	static const char *for_sub;
	static int for_lang = -1, bw, lines;

	if (for_sub != sub || for_lang != i18n_current()) {
		for_sub = sub;
		for_lang = i18n_current();
		lines = gfx_text_nlines(16, 560, sub);
		bw = 560;
		if (lines > 1)
			for (bw = gfx_text_width(16, sub) / lines; bw < 560;
			     bw += 4)
				if (gfx_text_nlines(16, bw, sub) == lines)
					break;
		if (bw > 560)
			bw = 560;
	}
	if (lines <= 1)
		gfx_text_center(320, y, 16, C_INK2, sub);
	else
		gfx_text_para(320 - bw / 2, y, 16, 20, bw, C_INK2, sub);
}

/* Why X7DATA is not there: the sentence the start scripts left (English, as
 * all they say), with a capital letter; "" for none, or for one of a card
 * that is mounted */
static void read_why(char *why, size_t n)
{
	char path[600];
	FILE *f;

	why[0] = 0;
	path_of(path, sizeof(path), DATA_STATE);
	f = fopen(path, "r");
	if (!f)
		return;
	if (!fgets(why, (int)n, f) || strstr(why, " mounted at "))
		why[0] = 0;
	fclose(f);
	why[strcspn(why, "\n")] = 0;
	why[0] = (char)toupper((unsigned char)why[0]);
}

void emptyhome_draw(void)
{
	gfx_text_center(320, 58, 20, C_INK, T("No games yet"));
	if (!games_share_ready()) {
		char why[320];

		draw_subtitle(88, T("The data partition (X7DATA) is not "
				    "ready."));
		read_why(why, sizeof(why));
		if (why[0])
			gfx_text_para(40, 144, 16, 20, 560, C_INK, why);
		if (busy)
			draw_busy();
		return;
	}
	draw_subtitle(88, T("Copy each game into the folder for its system "
			    "on the SD card."));
	read_folders();
	if (!page_up() || busy)
		moment_at(0, &now_m);	/* still, at the start */
	draw_window(now_m.hover, now_m.alpha);
	draw_drag(&now_m);
	if (busy)
		draw_busy();
}

int emptyhome_hints(const char *const **letters, const char *const **labels)
{
	static const char *const l[] = { "A" };
	static const char *const n[] = { N_("SCAN AGAIN") };

	*letters = l;
	*labels = n;
	return 1;
}

/* ------------------------------------------------------------ the rescan */

void emptyhome_look_again(void)
{
	if (busy)
		return;
	busy = 1;
	ui_seq++;		/* the frame that says so */
	/* a card that did not mount may now: not in five minutes */
	usbx_remount_now();
}

/* the systems and their counts read again, as at the start; what the
 * old reading kept (lists, models, labels) is given back first, it is
 * keyed by the old system indices */
static int rescan(void)
{
#ifdef X7_HEADLESS
	/* the test build: the card changes while the page is up (games
	 * copied on a PC meanwhile) */
	const char *sh = getenv("X7FE_SCAN_AGAIN_SH");

	if (sh && system(sh) != 0)
		fprintf(stderr, "x7fe: emptyhome scan-again hook failed\n");
#endif
	games_lists_free(-1);
	games_models_free(-1);
	games_label_free();
	games_init();
	return games_nshown() > 0;
}

int emptyhome_poll(void)
{
	int found;

	if (busy != 2)
		return 0;
	found = rescan();
	busy = 0;
	ui_seq++;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: emptyhome rescan found=%d systems=%d\n", found,
		games_nshown());
#endif
	if (!found)
		set_toast(T("Still no games on the card"));
	return found;
}
