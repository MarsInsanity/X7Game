// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ui - the flat parts of the frame: the header with the status clock,
 * the hints, the rings, the letter badge, the panel chrome,
 * the repair panel, the empty state, and draw_ui() which puts them
 * together.
 */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "battery.h"
#include "frametime.h"
#include "games.h"
#include "gfx.h"
#include "ginfo.h"
#include "i18n.h"
#include "main.h"
#include "nav.h"
#include "options.h"
#include "search.h"
#include "sysclock.h"
#include "ui.h"

#define CAPACITY	"/sys/class/power_supply/battery/capacity"
#define CHARGER		"/sys/class/power_supply/charger/online"
/* the same steps and colours as the settings page's 3D battery
 * (assets/models/settings/battery.json), so the two always agree */
#define BAT_LOW		10	/* at or below this, on battery: red */
#define BAT_MID		20	/* at or below this, on battery: amber */
#define C_BAT_LOW	RGB(0xEF, 0x41, 0x42)
#define C_BAT_MID	RGB(0xF7, 0xAE, 0x31)
#define C_BAT_CHG	RGB(0x3A, 0xA6, 0x52)

char letter_badge;		/* the letter shown after an L2/R2 jump
					   on the Game page, 0 when off */
long long badge_until;


/* ------------------------------------------------------ the status clock */

int cap_pct = -1;		/* the battery percent, -1 unreadable */
static long long cap_at;		/* when it was last read */
static int charging;		/* the charger is plugged in */
static long long chg_at;	/* when that was last read */
int minute = -1;		/* the current minute, for the full rows */

static long long read_long(const char *path)
{
	char path2[600], buf[64];
	FILE *f;
	long long v;

	path_of(path2, sizeof(path2), path);
	f = fopen(path2, "re");
	if (!f)
		return -1;
	if (!fgets(buf, sizeof(buf), f)) {
		fclose(f);
		return -1;
	}
	fclose(f);
	if (sscanf(buf, "%lld", &v) != 1)
		return -1;
	return v;
}

void status_tick(void)
{
	long long t = now_ms();
	int p, c, plugged;

	/* once a second. x7-hwmon's state file first: its percent is
	 * smoothed (the kernel's capacity is one noisy reading and jumps by
	 * a few points from one read to the next); it is read again only
	 * when it changed */
	if (chg_at && t - chg_at < 1000)
		return;
	chg_at = t;
	if (battery_from_state(&p, &c, &plugged)) {
		/* the icon is green while it charges; a file without
		 * charging= says it by the charger */
		if (c < 0)
			c = plugged >= 0 ? plugged : charging;
		if (c != charging) {
			charging = c;
			ui_seq++;	/* the icon's colour changed */
		}
		cap_pct = p;
		cap_at = 0;	/* without the file, sysfs at once */
		return;
	}
	/* no file (or no percent yet, just after boot): the kernel's. The
	 * charger every second, so plugging it in turns the icon green at
	 * once; the level changes slowly, every 10 s is enough, but it is
	 * read again when the charger comes or goes (the level jumps when
	 * the charging current starts or stops) */
	c = read_long(CHARGER) == 1;
	if (c != charging) {
		charging = c;
		cap_at = t - 10000;
		ui_seq++;	/* the icon's colour changed */
	}
	if (!cap_at || t - cap_at >= 10000) {	/* at once the first time */
		long long v = read_long(CAPACITY);

		cap_at = t;
		cap_pct = v >= 0 && v <= 100 ? (int)v : -1;
	}
}

/* "<h:mm><AM|PM>  <pct>%". There is no clock battery: before 2025 the
 * time is not set, so it is left out and only the battery is shown */
static void status_text(char *buf, size_t n)
{
	struct tm tm;
	char hm[32];
	int pct_on = cap_pct >= 0;

	buf[0] = 0;
	sysclock_now(&tm);
	minute = tm.tm_min;
	if (sysclock_is_set(&tm)) {
		int h = tm.tm_hour % 12;

		if (sysclock_24h()) {
			snprintf(hm, sizeof(hm), "%02d:%02d", tm.tm_hour,
				 tm.tm_min);
		} else {
			if (!h)
				h = 12;
			/* the whole time is the key: a language puts its
			 * mark before the hour */
			snprintf(hm, sizeof(hm), tm.tm_hour < 12 ?
				 T("%d:%02dAM") : T("%d:%02dPM"), h,
				 tm.tm_min);
		}
		snprintf(buf, n, "%s%s", hm, pct_on ? "  " : "");
	}
	if (pct_on) {
		char pct[16];

		snprintf(pct, sizeof(pct), "%d%%", cap_pct);
		if (buf[0])
			strncat(buf, pct, n - strlen(buf) - 1);
		else
			snprintf(buf, n, "%s", pct);
	}
}

/* ------------------------------------------------------------- the UI */

/* The battery at (600, 16), 30x18 with the nub on the left, as before:
 * a grey outline and, inside it, a bar as long as the charge, anchored at
 * the end away from the nub. Black normally; on battery amber at 20 %
 * or less and red at 10 % or less; green while charging; an empty
 * outline when the level is unknown. */
static void draw_battery(void)
{
	const int x = 602, y = 16, w = 28, h = 18;	/* the body */
	const int bx = x + 3, by = y + 3, bw = w - 6, bh = h - 6;
	uint16_t c = C_INK;
	int len;

	gfx_fill(x, y, w, h, C_INK3);
	gfx_fill(x + 2, y + 2, w - 4, h - 4, C_BG);
	gfx_fill(x - 2, y + 5, 2, h - 10, C_INK3);	/* the nub */
	if (cap_pct < 0)
		return;
	if (charging)
		c = C_BAT_CHG;
	else if (cap_pct <= BAT_LOW)
		c = C_BAT_LOW;
	else if (cap_pct <= BAT_MID)
		c = C_BAT_MID;
	len = (bw * cap_pct + 50) / 100;
	if (cap_pct > 0 && len < 2)
		len = 2;	/* a sliver stays visible until it is empty */
	if (len > 0)
		gfx_fill(bx + bw - len, by, len, bh, c);
}

/* the header of every page: the tabs, the current one in the accent
 * colour, between the L and R shoulder buttons */
void draw_header(void)
{
	static const char *const tabs[] = { N_("Games"), N_("Apps"),
					    N_("Settings") };
	char buf[64];
	int x = 50, i, gap = gfx_text_width(20, "  ");

	gfx_round_rect(10, 10, 30, 30, 10, C_SEL);
	gfx_text_center(25, 13, 20, C_ACCENT, "L");
	for (i = 0; i < 3; i++) {
		gfx_text(x, 14, 20, i == nav_tab() ? C_ACCENT : C_INK,
			 T(tabs[i]));
		x += gfx_text_width(20, T(tabs[i])) + gap;
	}
	/* R 10 px after the tabs, where the English ones put it (262) or
	 * further right for longer names */
	x = x - gap + 10 > 262 ? x - gap + 10 : 262;
	gfx_round_rect(x, 10, 30, 30, 10, C_SEL);
	gfx_text_center(x + 15, 13, 20, C_ACCENT, "R");

	status_text(buf, sizeof(buf));
	gfx_text_right(590, 16, 16, C_INK, buf);
	draw_battery();
	frametime_draw();		/* a developer option, in the corner */
}

/* the hint groups, right-aligned ending at x=630, 10 px apart: each =
 * the button with its label 5 px into the group at top 453. A one
 * character button is drawn in a 20 px circle (#D9D9D9) as before; a
 * word (START, SELECT) goes in a pill (round rect, height 20, radius
 * 10, #D9D9D9) with the word at size 12 centred in it. The D-pad is a
 * circle like a letter's, a cross in it */

/* one hint group's width: the button (circle or pill) and its label */
static int hint_w(const char *letter, const char *label)
{
	int lw = gfx_text_width(12, T(label));

	if (letter[0] == HINT_DPAD_LR[0])
		return 25 + lw;
	return letter[1] ? gfx_text_width(12, letter) + 16 + 5 + lw : 25 + lw;
}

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
	int cursor, i, total;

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
					      letters[i][0] == HINT_DPAD_LR[0] ?
					      "DPAD" : letters[i], labels[i]);
		if (strcmp(line, last)) {
			snprintf(last, sizeof(last), "%s", line);
			fprintf(stderr, "x7fe: hints %s\n", line);
		}
	}
#endif
	cursor = 630;
	for (i = n - 1; i >= 0; i--) {
		/* the labels are English keys (N_): translated here */
		const char *label = T(labels[i]);
		int lw = gfx_text_width(12, label);
		int bw, gw, gx, tw;

		if (letters[i][0] == HINT_DPAD_LR[0]) {
			bw = 20;
			gw = 25 + lw;
			gx = cursor - gw;
			draw_dpad_lr(gx);
		} else if (letters[i][1]) {	/* a word: the pill */
			tw = gfx_text_width(12, letters[i]);
			bw = tw + 16;
			gw = bw + 5 + lw;
			gx = cursor - gw;
			gfx_round_rect(gx, 450, bw, 20, 10, C_SURFACE);
			gfx_text_center(gx + bw / 2, 453, 12, C_INK,
					letters[i]);
		} else {		/* a letter: the circle */
			bw = 20;
			gw = 25 + lw;
			gx = cursor - gw;
			gfx_circle((float)gx + 10, 460, 10, C_SURFACE);
			gfx_text_center(gx + 10, 452, 12, C_INK,
					letters[i]);
		}
		gfx_text(gx + bw + 5, 453, 12, C_INK, label);
		cursor = gx - 10;
	}
}

/* one 10x10 ring per shown system, the current one filled */
static void draw_rings(void)
{
	int n = games_nshown(), i;

	for (i = 0; i < n; i++) {
		float cx = 15.0f + 12.0f * i;

		if (i == sel_sys)
			gfx_circle(cx, 465, 4.5f, C_INK);
		else
			gfx_ring(cx, 465, 4.5f, 1.0f, C_INK);
	}
}


/* the letter badge after an L2/R2 jump on the Game page: a 64x64 round
 * rect (#B5B6E4) centred on the screen, the letter it jumped to in the
 * accent colour, up for 0.7 s */
static void draw_letter_badge(void)
{
	char s[2] = { letter_badge, 0 };

	gfx_round_rect(288, 208, 64, 64, 12, C_SEL);
	gfx_text_center(320, 228, 20, C_ACCENT, s);
}

/* the repair panel's geometry */
#define PANEL_X	90
#define PANEL_Y	145
#define PANEL_W	460
#define PANEL_H	210

/* a panel: a round rect (radius 10) in the border colour with the panel
 * colour inside, inset 2 px (radius 8) */
void draw_panel_chrome(int x, int y, int w, int h)
{
	gfx_round_rect(x, y, w, h, 10, C_BORDER);
	gfx_round_rect(x + 2, y + 2, w - 4, h - 4, 8, C_PANEL);
}

/* the X7DATA repair panel, x7-browser's repair_prompt() text: two
 * paragraphs, wrapped to the panel; it grows down for a longer language */
#define REPAIR_W	420
static void draw_repair(void)
{
	const char *p1 = T("X7DATA (your games and saves) was not closed "
			   "cleanly last time, for example because the battery "
			   "ran out or the console hung. It may be damaged, "
			   "and games may then fail to save.");
	const char *p2 = T("Check and repair it now? It takes about a minute "
			   "on a big card.");
	int n = gfx_text_nlines(15, REPAIR_W, p1) +
		gfx_text_nlines(15, REPAIR_W, p2) + 1;
	int h = 20 + 22 * n + 24, y;

	draw_panel_chrome(PANEL_X, PANEL_Y, PANEL_W, h > PANEL_H ? h : PANEL_H);
	y = gfx_text_para(110, 165, 15, 22, REPAIR_W, C_INK, p1);
	gfx_text_para(110, y + 22, 15, 22, REPAIR_W, C_INK, p2);
}

/* the empty states */
static void draw_empty(void)
{
	const char *sub = games_share_ready() ?
		T("Copy games to X7DATA/roms/<system> on a PC.") :
		T("The data partition (X7DATA) is not ready.");

	gfx_text_center(320, 220, 20, C_INK, T("No games yet"));
	gfx_text_center(320, 252, 15, C_INK, sub);
}

/* the whole UI of one frame, clipped by the caller to
 * the dirty hi rows */
void draw_ui(int textvis)
{
	static const char *const home_letters[] = { "START", "X", "A" };
	static const char *const home_labels[] = { N_("SEARCH"), N_("OPTIONS"),
		N_("CONFIRM") };
	static const char *const game_letters[] = { "START", "X", "B",
		"A" };
	static const char *const game_labels[] = { N_("SEARCH"), N_("OPTIONS"),
		N_("BACK"), N_("CONFIRM") };
	static const char *const opt_letters[] = { "B", "A" };
	static const char *const opt_labels[] = { N_("CLOSE"), N_("SELECT") };
	static const char *const del_letters[] = { "B", "A" };
	static const char *const del_labels[] = { N_("CANCEL"), N_("SELECT") };
	static const char *const res_letters[] = { "B", "A" };
	static const char *const res_labels[] = { N_("KEYBOARD"), N_("OPEN") };
	static const char *const rep_letters[] = { "B", "A" };
	static const char *const rep_labels[] = { N_("NOT NOW"), N_("REPAIR") };
	const struct gsystem *s;
	char buf[160];

	draw_header();

	/* the stage: only the header stays, until the CRT effect wipes the
	 * whole screen (it works on the composed frame, header included) */
	if (state == ST_LAUNCH || state == ST_RETURN)
		return;

	/* the Apps and Settings tabs draw their own page */
	if (state == ST_PAGE) {
		nav_draw_page();
		return;
	}

	/* the page text; textvis says whether it is on
	 * screen yet (it appears when the items land, vanishes at once) */
	if (textvis) {
		if (state == ST_SEARCH) {
			/* the search page draws its own text */
		} else if (state == ST_HOME || state == ST_TO_HOME) {
			s = games_get(sel_sys);

			/* an open panel covers the page's own text:
			 * drawing it too would show through below the
			 * panel's bottom border */
			if (s && !panel) {
				gfx_text_fit(buf, sizeof(buf), 20, 600,
					     s->name);
				gfx_text_center(320, 367, 20, C_INK, buf);
				snprintf(buf, sizeof(buf),
					 i18n_ntr("%d Games", s->ngames),
					 s->ngames);
				gfx_text_center(320, 393, 15, C_INK, buf);
			}
			draw_rings();
		} else if (cur_ngames > 0 && !panel) {
			gfx_text_fit(buf, sizeof(buf), 20, 600,
				     cur_games[sel_game].name);
			gfx_text_center(320, 367, 20, C_INK, buf);
			/* the rating, year and genre: a line of its own under
			 * the name, only when the game has them (the name
			 * stays where it is either way) */
			ginfo_draw_line(cur_sys, sel_game);
			snprintf(buf, sizeof(buf), "%d/%d", sel_game + 1,
				 cur_ngames);
			gfx_text(10, 457, 12, C_INK, buf);
		}
	}

	/* the hint groups: the panels and the static pages replace them */
	if (panel == 1)
		draw_hints(opt_letters, opt_labels, 2);
	else if (panel == 2)
		draw_hints(del_letters, del_labels, 2);
	else if (repair_open)
		draw_hints(rep_letters, rep_labels, 2);
	else if (state == ST_SEARCH) {
		const char *const *kl, *const *kn;
		int nk = search_hints(&kl, &kn);

		if (nk)
			draw_hints(kl, kn, nk);
		else
			draw_hints(res_letters, res_labels, 2);
	} else if (textvis) {
		if (state == ST_HOME || state == ST_TO_HOME) {
			if (games_nshown() > 0)	/* nothing to confirm */
				draw_hints(home_letters, home_labels, 3);
		}
		else if (state == ST_GAME)
			draw_hints(game_letters, game_labels, 4);
	}

	/* the panels and the empty state */
	if (panel == 1)
		draw_options();
	else if (panel == 2)
		draw_delete();
	else if (repair_open)
		draw_repair();
	else if (state == ST_SEARCH)
		draw_search();
	else if (games_nshown() == 0)
		draw_empty();

	/* the toast and the volume / brightness pill go over everything,
	 * the colour page too: frame.c draws them last */

	/* the letter badge: up for 0.7 s after an L2/R2 jump */
	if (state == ST_GAME && letter_badge && now_ms() < badge_until)
		draw_letter_badge();
}
