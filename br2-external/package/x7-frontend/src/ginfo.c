// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ginfo - the game's metadata on screen, see ginfo.h.
 *
 * Right to left (docs/RTL-PLAN.md 2.4): the stars and the text of the line
 * under the name swap sides (a centred group); on the Game info page the
 * heading, the title and the rows' keys are at the right, the values at
 * the left, the scroll bar at the left; the description is paragraph
 * text and aligns by its own direction inside its (symmetric) box.
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "app.h"
#include "ease.h"
#include "games.h"
#include "ginfo.h"
#include "gfx.h"
#include "gmeta.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "mirror.h"
#include "motion.h"
#include "ports.h"
#include "stars.h"
#include "thumb.h"
#include "toast.h"

#define DOT		" \xC2\xB7 "	/* " · " between the fields */

/* ---------------------------------------------- the line under the name */

#define LINE_Y		395	/* under the name (367, size 20) */
#define LINE_SIZE	15
#define LINE_STAR	13
#define LINE_MAX_W	560

static struct {
	int ok, sys, game;
	int rating, year;
	char genre[GMETA_GENRE_MAX + 1];
	char text[96];		/* " · 1992 · Beat'em Up", fitted */
	int sw, tw;		/* the stars' and the text's widths */
} lc;

static void make_line(const struct gmeta *m)
{
	char t[96] = "";
	int sw = m->rating >= 0 ? stars_width(LINE_STAR) : 0;
	size_t n = 0;

	/* " · " after the stars, and between the year and the genre (the
	 * year is at most 4 digits, the genre GMETA_GENRE_MAX bytes: it
	 * fits) */
	if (sw && (m->year || m->genre[0]))
		n += (size_t)snprintf(t + n, sizeof(t) - n, "%s", DOT);
	if (m->year)
		n += (size_t)snprintf(t + n, sizeof(t) - n, "%u", m->year);
	if (m->genre[0])
		snprintf(t + n, sizeof(t) - n, "%s%.*s", m->year ? DOT : "",
			 GMETA_GENRE_MAX, m->genre);
	gfx_text_fit(lc.text, sizeof(lc.text), LINE_SIZE, LINE_MAX_W - sw, t);
	lc.sw = sw;
	lc.tw = lc.text[0] ? gfx_text_width(LINE_SIZE, lc.text) : 0;
#ifdef X7_HEADLESS
	/* the test build says what the line holds */
	fprintf(stderr, "x7fe: line rating=%d text=%s\n", m->rating, lc.text);
#endif
}

void ginfo_draw_line(int sys, int game)
{
	const struct gmeta *m = gmeta_get(sys, game);
	int x;

	if (!m)
		return;
	/* the text is made when the selection (or what it holds) changes,
	 * not every frame */
	if (!lc.ok || lc.sys != sys || lc.game != game ||
	    lc.rating != m->rating || lc.year != m->year ||
	    strcmp(lc.genre, m->genre)) {
		lc.ok = 1;
		lc.sys = sys;
		lc.game = game;
		lc.rating = m->rating;
		lc.year = m->year;
		snprintf(lc.genre, sizeof(lc.genre), "%s", m->genre);
		make_line(m);
	}
	if (!lc.sw && !lc.tw)
		return;		/* nothing known: no line at all */
	/* laid out left to right; stars_draw() mirrors itself, the text
	 * follows it at the start side */
	x = 320 - (lc.sw + lc.tw) / 2;
	if (lc.sw)
		stars_draw(x, LINE_Y + 3, LINE_STAR, lc.rating, C_ACCENT,
			   C_INK3);
	if (lc.tw)
		rtl_text_start(x + lc.sw, LINE_Y, LINE_SIZE, C_INK2, lc.text);
}

/* ---------------------------------------------------- the Game info page */

#define TOP		50	/* under the header */
#define VIEW_Y0		88	/* the content scrolls between these */
#define VIEW_Y1		446
#define TEXT_X		40
#define TEXT_W		560
#define DESC_MAX	4096
#define LINES_MAX	320
#define ROWS_MAX	6
#define ROW_H		38

/* L_KEY: a label of the "Needs game files" page (Set 1, Setup guide);
 * L_FILE: a file of a set, a little in from the start side */
enum { L_TITLE, L_DESC, L_NONE, L_KEY, L_FILE };
#define FILE_IN		20

struct tline {
	const char *s;		/* into title[] or desc[] */
	short len, y, style;
	/* a description paragraph's first line: its length and lines (it
	 * is drawn whole, gfx_text_para(), aligned by its direction); 0 on
	 * the other lines */
	short plen, pn;
};

static int is_open, moving;
static int g_sys, g_game;
static char title[128];
static char desc[DESC_MAX];	/* the page's own copy, read when it opens */
static struct tline lines[LINES_MAX];
static int nlines, rows_y, total_h;
static struct {
	const char *key;
	char value[48];
	int stars;		/* the rating row: half-stars, else -1 */
} rows[ROWS_MAX];
static int nrows;
static float scr, target;

/* the "Needs game files" page of a port (docs/PORTS-PLAN.md rule 4): the
 * same page with the port's files in place of a description. A opens it
 * on a port without its game files (launch.c), B goes back to the Game
 * page. The QR of the setup guide, frogui/port-help/<id>.png, is a picture
 * from the card: x7-thumb decodes it (thumb.h) */
#define QR_BOX		THUMB_H		/* room kept while it decodes */
#define HELP_DIR	"/share/frogui/port-help"
static int port_mode;		/* the page is the port's */
static int back_panel = 1;	/* B: the Options panel, or (0) the Game
				   page the port's page opened on */
static struct portinfo *pinfo;	/* x7-portcfg's word on it, at open */
static struct thumb *qr;
static unsigned qr_job;		/* thumb_job() of the QR's decoder */
static int qr_state;		/* 0 none, 1 decoding, 2 there */
static int pic_y;		/* the QR's top in the page */

static int size_of(int style)
{
	return style == L_TITLE ? 20 : 15;
}

static int height_of(int style)
{
	return style == L_TITLE ? 28 : 22;
}

static void add_line(const char *s, int len, int style, int *y)
{
	if (nlines < LINES_MAX) {
		lines[nlines].s = s;
		lines[nlines].len = (short)len;
		lines[nlines].y = (short)*y;
		lines[nlines].style = (short)style;
		lines[nlines].plen = lines[nlines].pn = 0;
		nlines++;
	}
	*y += height_of(style);
}

/* one paragraph (s, len; the page's own text) as lines that fit TEXT_W:
 * whole words, or between CJK characters; a word longer than a line is
 * cut between characters (gfx_text_line()) */
static void wrap(char *s, int len, int style, int *y)
{
	int size = size_of(style), first = nlines;
	char *end = s + len, keep = *end;

	*end = 0;		/* the paragraph alone, for the measure */
	while (*s) {
		const char *next;
		size_t n = gfx_text_line(size, TEXT_W, s, &next);

		add_line(s, (int)n, style, y);
		s += next - s;
	}
	*end = keep;
	if (first < nlines) {
		lines[first].plen = (short)len;
		lines[first].pn = (short)(nlines - first);
	}
}

static void add_row(const char *key, const char *value, int stars)
{
	if (nrows >= ROWS_MAX)
		return;
	rows[nrows].key = key;
	snprintf(rows[nrows].value, sizeof(rows[nrows].value), "%s", value);
	rows[nrows].stars = stars;
	nrows++;
}

static void layout(void)
{
	const struct gmeta *m = gmeta_get(g_sys, g_game);
	char *p, v[48];
	int y = 0;

	nlines = nrows = 0;
	wrap(title, (int)strlen(title), L_TITLE, &y);
	y += 10;
	if (!desc[0]) {
		add_line(T("No description"), (int)strlen(T("No description")),
			 L_NONE, &y);
	} else {
		for (p = desc; *p; ) {
			char *e = strchr(p, '\n');
			int len = e ? (int)(e - p) : (int)strlen(p);

			if (len)
				wrap(p, len, L_DESC, &y);
			else
				y += 11;	/* a blank line: half a line */
			p += len;
			if (*p == '\n')
				p++;
		}
	}
	y += 16;
	rows_y = y;
	if (m) {
		if (m->rating >= 0) {
			snprintf(v, sizeof(v), T("%d.%d / 5"), m->rating / 2,
				 m->rating % 2 ? 5 : 0);
			add_row(T("Rating"), v, m->rating);
		}
		if (m->year) {
			snprintf(v, sizeof(v), "%u", m->year);
			add_row(T("Released"), v, -1);
		}
		if (m->genre[0])
			add_row(T("Genre"), m->genre, -1);
		if (m->players[0])
			add_row(T("Players"), m->players, -1);
		if (m->developer[0])
			add_row(T("Developer"), m->developer, -1);
		if (m->publisher[0])
			add_row(T("Publisher"), m->publisher, -1);
	}
	total_h = rows_y + nrows * ROW_H;
}

static float max_scroll(void)
{
	float m = (float)(total_h - (VIEW_Y1 - VIEW_Y0));

	return m > 0 ? m : 0;
}

static void qr_drop(void);

void ginfo_open(int sys, int game)
{
	const struct ggame *g;
	int n = 0;

	g = games_list(sys, &n);
	if (!g || game < 0 || game >= n)
		return;
	g_sys = sys;
	g_game = game;
	snprintf(title, sizeof(title), "%s", g[game].name);
	/* the description is read from the card now, once, into the page's
	 * own buffer; nothing of it is kept with the game */
	if (gmeta_desc(sys, game, desc, sizeof(desc)) < 0)
		desc[0] = 0;
#ifdef X7_HEADLESS
	{
		/* the test build says what it read (the line breaks as |) */
		char t[96];
		size_t i;

		snprintf(t, sizeof(t), "%.*s", (int)sizeof(t) - 1, desc);
		for (i = 0; t[i]; i++)
			if (t[i] == '\n')
				t[i] = '|';
		fprintf(stderr, "x7fe: ginfo desc=%s\n", t);
	}
#endif
	qr_drop();
	port_mode = 0;
	back_panel = 1;
	layout();
	scr = target = 0;
	moving = 0;
	is_open = 1;
	panel = 4;
	ui_seq++;
}

/* ------------------------------------------ a port's "Needs game files" */

static void qr_drop(void)
{
	if (qr_job && thumb_job() == qr_job)
		thumb_cancel();
	qr_job = 0;
	qr_state = 0;
}

static void layout_port(void)
{
	static const char more[] = "\xE2\x80\xA6";	/* "…" */
	size_t at;
	int y = 0, f;

	nlines = nrows = 0;
	wrap(title, (int)strlen(title), L_TITLE, &y);
	y += 10;
	/* desc holds the paragraph, then the address */
	at = strlen(desc);
	wrap(desc, (int)at, L_DESC, &y);
	y += 8;
	/* the files still missing of the most complete set (x7-portcfg's
	 * missing= lines), as paths in the port's folder */
	for (f = 0; f < pinfo->nmissing && f < PORTS_MISSING_MAX; f++)
		add_line(pinfo->missing[f], (int)strlen(pinfo->missing[f]),
			 L_FILE, &y);
	if (pinfo->nmissing > PORTS_MISSING_MAX)
		add_line(more, (int)strlen(more), L_FILE, &y);
	y += 8;
	if (at + 1 < sizeof(desc) && desc[at + 1]) {
		const char *k = T("Setup guide");

		y += 8;
		add_line(k, (int)strlen(k), L_KEY, &y);
		wrap(desc + at + 1, (int)strlen(desc + at + 1), L_DESC, &y);
	}
	pic_y = 0;
	if (qr_state) {
		y += 14;
		pic_y = y;
		y += qr_state == 2 ? qr->h : QR_BOX;
	}
	rows_y = total_h = y + 8;
	if (target > max_scroll())
		target = max_scroll();
}

/* our decoder's answer: 1 when the page changed */
static int qr_poll(void)
{
	int r;

	if (qr_state != 1)
		return 0;
	if (thumb_job() != qr_job) {
		qr_job = 0;
		qr_state = 0;	/* dropped: no picture */
		layout_port();
		return 1;
	}
	r = thumb_poll(qr);
#ifdef X7_HEADLESS
	if (getenv("X7FE_THUMB_WAIT"))
		while (r == THUMB_WAIT) {
			usleep(2000);
			r = thumb_poll(qr);
		}
#endif
	if (r == THUMB_WAIT)
		return 0;
	qr_job = 0;
	qr_state = r == THUMB_DONE ? 2 : 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: port help %s %dx%d\n",
		r == THUMB_DONE ? "done" : "none", qr_state ? qr->w : 0,
		qr_state ? qr->h : 0);
#endif
	layout_port();
	return 1;
}

void ginfo_open_port(int sys, int game)
{
	char id[72], tmp[300], base[600], where[96], helper[600], rel[80];
	const struct ggame *g;
	int n = 0;

	g = games_list(sys, &n);
	if (!g || game < 0 || game >= n || ports_id(&g[game], id, sizeof(id)))
		return;
	if (!pinfo && !(pinfo = malloc(sizeof(*pinfo))))
		return;
	/* checked again now: the card may have changed since the list */
	if (ports_check(id, pinfo))
		return;
	if (pinfo->state == GPORT_ARCH || pinfo->state == GPORT_BAD) {
		set_toast(pinfo->state == GPORT_ARCH ?
			  T("Not a port for this console") :
			  T("Damaged port"));
		return;
	}
	g_sys = sys;
	g_game = game;
	snprintf(title, sizeof(title), "%s", g[game].name);
	/* the folder as the card shows it on a PC */
	/* i18n: no */	/* a path, not text */
	snprintf(where, sizeof(where), "roms/%s/%s/", PORTS_FOLDER, id);
	snprintf(desc, sizeof(desc),
		 T("Copy these files into %s on the card:"), where);
	{
		size_t at = strlen(desc);

		if (at + 1 + strlen(pinfo->url) + 1 <= sizeof(desc)) {
			memcpy(desc + at + 1, pinfo->url,
			       strlen(pinfo->url) + 1);
		} else if (at + 1 < sizeof(desc)) {
			desc[at + 1] = 0;
		}
	}
	/* the QR, decoded apart (only a picture, never read here) */
	qr_drop();
	if (!qr)
		qr = malloc(sizeof(*qr));
	snprintf(tmp, sizeof(tmp), "%s", HELP_DIR);
	path_of(base, sizeof(base), tmp);
	path_of(helper, sizeof(helper), THUMB_HELPER);
	snprintf(rel, sizeof(rel), "%s.png", id);
	if (qr && thumb_start(helper, base, rel) == 0) {
		qr_job = thumb_job();
		qr_state = 1;
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: port files %s missing=%d url=%d qr=%d\n", id,
		pinfo->nmissing, pinfo->url[0] != 0, qr_state);
	{
		int f;

		for (f = 0; f < pinfo->nmissing && f < PORTS_MISSING_MAX; f++)
			fprintf(stderr, "x7fe: port file [%s]\n",
				pinfo->missing[f]);
	}
#endif
	port_mode = 1;
	back_panel = 0;
	scr = target = 0;
	layout_port();
	qr_poll();
	moving = 0;
	is_open = 1;
	panel = 4;
	ui_seq++;
}

int ginfo_is_open(void)
{
	if (is_open && panel != 4)
		is_open = 0;	/* the panel was closed another way */
	return is_open;
}

void ginfo_key(int k)
{
	float step = 0;

	switch (k) {
	case K_UP:
		step = -44;
		break;
	case K_DOWN:
		step = 44;
		break;
	case K_L2:
		step = -(float)(VIEW_Y1 - VIEW_Y0 - 44);
		break;
	case K_R2:
		step = (float)(VIEW_Y1 - VIEW_Y0 - 44);
		break;
	case K_B:
	case K_X:
		is_open = 0;
		/* back to the Options panel, or to the Game page the port's
		 * page opened on */
		panel = back_panel;
		qr_drop();
		ui_seq++;
		return;
	default:
		return;
	}
	target += step;
	if (target < 0)
		target = 0;
	if (target > max_scroll())
		target = max_scroll();
	ui_seq++;
}

int ginfo_tick(double dt)
{
	static struct glide g;

	moving = 0;
	if (!ginfo_is_open()) {
		qr_drop();	/* closed another way */
		return 0;
	}
	/* the QR came (or will not): drawn again */
	if (port_mode && qr_poll())
		return 1;
	if (motion_level() == MOTION_MAX) {
		if (scr != target) {
			scr = target;
			return 1;	/* one last redraw where it rests */
		}
		return 0;
	}
	/* the frame where it lands is drawn too */
	moving = glide_step(&g, &scr, target, dt * (double)motion_speed(),
			    EASE_SCROLL);
	return moving;
}

int ginfo_moving(void)
{
	return moving;
}

/* an RGB565 picture at x, y, inside the clip */
static void blit(int x, int y, const uint16_t *px, int w, int h)
{
	int cx0, cy0, cx1, cy1, r, c;

	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	for (r = 0; r < h; r++) {
		int yy = y + r;

		if (yy < cy0 || yy >= cy1)
			continue;
		for (c = 0; c < w; c++) {
			int xx = x + c;

			if (xx >= cx0 && xx < cx1)
				gfx_hi[yy][xx] = px[r * w + c];
		}
	}
}

void ginfo_draw(void)
{
	static const char *const bl[] = { "B" };
	static const char *const bn[] = { N_("BACK") };
	char buf[256];
	int i, off = (int)(scr + 0.5f), vh = VIEW_Y1 - VIEW_Y0;

	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, TOP, 640, 480 - TOP, C_BG);
	rtl_text_start(TEXT_X, 58, 15, C_ACCENT,
		       port_mode ? T("Needs game files") : T("Game info"));
	gfx_set_clip(0, VIEW_Y0, 640, VIEW_Y1);
	/* the QR in the middle (a picture: never mirrored) */
	if (port_mode && qr_state == 2)
		blit(320 - qr->w / 2, VIEW_Y0 + pic_y - off, qr->px, qr->w,
		     qr->h);
	for (i = 0; i < nlines; i++) {
		const struct tline *l = &lines[i];
		int y = VIEW_Y0 + l->y - off, len = l->len;

		if (l->style == L_DESC) {
			/* a description paragraph, whole, from its first
			 * line: gfx_text_para() wraps it as wrap() did and
			 * aligns it by its own direction in the box TEXT_X
			 * .. TEXT_X + TEXT_W (symmetric); the clip keeps
			 * the view */
			char *ps = desc + (l->s - desc), keep;

			if (!l->pn || y + l->pn * height_of(L_DESC) <= VIEW_Y0 ||
			    y >= VIEW_Y1)
				continue;
			keep = ps[l->plen];
			ps[l->plen] = 0;
			gfx_text_para(TEXT_X, y, size_of(L_DESC),
				      height_of(L_DESC), TEXT_W, C_INK, ps);
			ps[l->plen] = keep;
			continue;
		}
		if (y + height_of(l->style) <= VIEW_Y0 || y >= VIEW_Y1)
			continue;
		if (len >= (int)sizeof(buf))
			len = sizeof(buf) - 1;
		memcpy(buf, l->s, (size_t)len);
		buf[len] = 0;
		/* a port's file: in from the start side, cut to fit */
		if (l->style == L_FILE) {
			char fit[256];

			gfx_text_fit(fit, sizeof(fit), size_of(l->style),
				     TEXT_W - FILE_IN, buf);
			rtl_text_start(TEXT_X + FILE_IN, y, size_of(l->style),
				       C_INK, fit);
			continue;
		}
		/* the game's name and "No description": labels, at the
		 * start side */
		rtl_text_start(TEXT_X, y, size_of(l->style),
			       l->style == L_NONE ? C_INK3 :
			       l->style == L_KEY ? C_INK2 : C_INK, buf);
	}
	for (i = 0; i < nrows; i++) {
		int y = VIEW_Y0 + rows_y + i * ROW_H - off;
		int vw = gfx_text_width(15, rows[i].value);

		if (y + ROW_H <= VIEW_Y0 || y >= VIEW_Y1)
			continue;
		gfx_fill(TEXT_X, y, TEXT_W, 1, C_INK3);
		rtl_text_start(TEXT_X, y + 11, 15, C_INK2, rows[i].key);
		rtl_text_end(TEXT_X + TEXT_W, y + 11, 15, C_INK,
			     rows[i].value);
		/* (stars_draw() mirrors itself: the design's x) */
		if (rows[i].stars >= 0)
			stars_draw(TEXT_X + TEXT_W - vw - 12 - stars_width(14),
				   y + 12, 14, rows[i].stars, C_ACCENT, C_INK3);
	}
	gfx_set_clip(0, 0, 640, 480);
	/* a thin bar on the right when the page is taller than the view
	 * (the left, right to left) */
	if (max_scroll() > 0) {
		int th = vh * vh / total_h, ty;

		if (th < 24)
			th = 24;
		ty = VIEW_Y0 + (int)((float)(vh - th) * scr / max_scroll());
		gfx_round_rect(rtl_x(628, 4), ty, 4, th, 2, C_INK3);
	}
	draw_hints(bl, bn, 1);
}
