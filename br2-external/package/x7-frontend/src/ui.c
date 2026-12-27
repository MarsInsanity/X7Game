// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ui - the flat parts of the frame: the header with the status clock,
 * the hints, the counters, the letter badge, the panel chrome,
 * the repair panel, the empty state, and draw_ui() which puts them
 * together.
 *
 * Right to left (docs/RTL-PLAN.md 1.2, 1.4) the header mirrors: the tab
 * group at the right (Games at the far right), the status text and the
 * battery at the left; the L and R badges keep their letters by physical
 * side, and the battery glyph moves without turning round.
 */
/* rtl: mirrored */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "batpage.h"
#include "dialog.h"
#include "battery.h"
#include "emptyhome.h"
#include "frametime.h"
#include "frame.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "ginfo.h"
#include "i18n.h"
#include "main.h"
#include "mirror.h"
#include "nav.h"
#include "options.h"
#include "search.h"
#include "stars.h"
#include "sysclock.h"
#include "sysconf.h"
#include "switcher.h"
#include "ui.h"
#include "usbxfer.h"
#include "views.h"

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
	batpage_warn_tick();	/* the low-battery toast, in the menus */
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

/* the time is in the status bar only when the user asked (Settings >
 * System > Time & date): there is no clock battery, so it is often wrong */
int ui_clock_shown(void)
{
	return sysconf_get_bool(SC_CLOCK_SHOW, 0);
}

/* The status text's two parts: the time "<h:mm><AM|PM>" (hm) and the
 * battery's "<pct>%" (pct), each "" when not shown. There is no clock
 * battery: the time shows only when it is switched on, and before 2025
 * (not set) not even then; the battery alone is the rest */
static void status_parts(char *hm, size_t hn, char *pct, size_t pn)
{
	struct tm tm;

	hm[0] = pct[0] = 0;
	minute = -1;
	/* the number can be switched off (Settings > Battery) */
	if (cap_pct >= 0 && sysconf_get_bool(SC_BATTERY_PCT, 1))
		snprintf(pct, pn, "%d%%", cap_pct);
	if (!ui_clock_shown())
		return;
	sysclock_now(&tm);
	minute = tm.tm_min;
	if (sysclock_is_set(&tm)) {
		int h = tm.tm_hour % 12;

		if (sysclock_24h()) {
			snprintf(hm, hn, "%02d:%02d", tm.tm_hour, tm.tm_min);
		} else {
			if (!h)
				h = 12;
			/* the whole time is the key: a language puts its
			 * mark before the hour */
			snprintf(hm, hn, tm.tm_hour < 12 ? T("%d:%02dAM") :
				 T("%d:%02dPM"), h, tm.tm_min);
		}
	}
}

#define STATUS_END	590	/* the status text ends here (the design) */
#define STATUS_GAP	"  "	/* between the time and the percent */

/* "<time>  <pct>%" ending at STATUS_END. Left to right it is one text, as
 * it always was. Right to left the group mirrors as boxes: the percent
 * next to the battery (at the left), the time after it - each its own
 * box, so the bidi engine reorders only what is inside one (a single run
 * would come out in a different order in Arabic than in a Latin
 * language: docs/RTL-PLAN.md 1.1) */
static void draw_status(void)
{
	/* the time is a whole translated string: Thai's 12-hour clock is
	 * 36 bytes; the joined line needs that, the gap and "100%" */
	char hm[64], pct[16], buf[96];
	int end = STATUS_END;

	status_parts(hm, sizeof(hm), pct, sizeof(pct));
	if (!rtl_on()) {
		snprintf(buf, sizeof(buf), "%s%s%s", hm,
			 hm[0] && pct[0] ? STATUS_GAP : "", pct);
		rtl_text_end(end, 16, 16, C_INK, buf);
		return;
	}
	if (pct[0]) {
		rtl_text_end(end, 16, 16, C_INK, pct);
		end -= gfx_text_width(16, pct) +
		       (hm[0] ? gfx_text_width(16, STATUS_GAP) : 0);
	}
	if (hm[0])
		rtl_text_end(end, 16, 16, C_INK, hm);
}

/* ------------------------------------------------------------- the UI */

/* The battery at (600, 16), 30x18 with the nub on the left, as before:
 * a grey outline and, inside it, a bar as long as the charge, anchored at
 * the end away from the nub. Black normally; on battery amber at 20 %
 * or less and red at 10 % or less; green while charging; an empty
 * outline when the level is unknown. x0 is the glyph's left edge (the
 * nub's), BAT_X0 in the design. */
#define BAT_X0	600
#define BAT_W	30	/* the nub and the body */
static void draw_battery(int x0)
{
	/* rtl: placed - x0 is draw_header()'s rtl_x(): the glyph pictures
	 * the battery, so right to left it moves whole and is not flipped
	 * (docs/RTL-PLAN.md 1.3) */
	const int x = x0 + 2, y = 16, w = 28, h = 18;	/* the body */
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
	int x = 50, en = 50, i, gap, cx0, cy0, cx1, cy1;

	/* the header lives in rows 0..50 (the frame time's corner
	 * included): a frame that draws only rows below them (the floating
	 * carousel's) does not even lay its tabs out */
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	if (cy0 >= 50 || cy1 <= cy0)
		return;
	gap = gfx_text_width(20, "  ");
	/* the badges name the shoulder buttons: the one at the group's
	 * left end says L either way (right to left that is the badge the
	 * design has after the last tab); the tabs run from the start side */
	gfx_round_rect(rtl_x(10, 30), 10, 30, 30, 10, C_SEL);
	gfx_text_center(rtl_px(25), 13, 20, C_ACCENT, rtl_on() ? "R" : "L");
	for (i = 0; i < 3; i++) {
		rtl_text_start(x, 14, 20, i == nav_tab() ? C_ACCENT : C_INK,
			       T(tabs[i]));
		x += gfx_text_width(20, T(tabs[i])) + gap;
		en += gfx_text_width(20, tabs[i]) + gap;
	}
	/* R keeps the distance from the last tab that the design gives it in
	 * English (R at 262), whether the names are longer (German) or much
	 * shorter (Chinese, Japanese) */
	x += 262 - en;
	gfx_round_rect(rtl_x(x, 30), 10, 30, 30, 10, C_SEL);
	gfx_text_center(rtl_px(x + 15), 13, 20, C_ACCENT, rtl_on() ? "L" : "R");

	/* the status text and the battery at the end side (Android's RTL
	 * status bar has its system icons at the left) */
	draw_status();
	draw_battery(rtl_x(BAT_X0, BAT_W));
	frametime_draw();		/* a developer option, in the corner */
	remote_dot_draw();		/* a PC is connected (frame.c), the
					   other corner */
}

/* the letter badge after an L2/R2 jump on the Game page: a 64x64 round
 * rect (#B5B6E4) centred on the screen, the letter it jumped to in the
 * accent colour, up for 0.7 s */
static void draw_letter_badge(void)
{
	char s[2] = { letter_badge, 0 };

	gfx_round_rect(288, 208, 64, 64, 12, C_SEL);
	if (letter_badge == VIEWS_FAV_LETTER) {
		/* the favourites group: a star, the font has no glyph */
		star_draw(310, 230, 20, C_ACCENT);
		return;
	}
	gfx_text_center(320, 228, 20, C_ACCENT, s);
}

/* the repair panel's geometry */
/* the X7DATA repair question, x7-browser's repair_prompt() text: an Android
 * dialog (dialog.h) with NOT NOW and REPAIR, REPAIR focused first (a check
 * deletes nothing the user made); A repairs, B is not now */
static struct dlg rep_dlg;
static char rep_msg[900];
static int rep_ready;

static void rep_make(void)
{
	if (rep_ready)
		return;
	snprintf(rep_msg, sizeof(rep_msg), "%s\n%s",
		 T("X7DATA (your games and saves) was not closed cleanly last "
		   "time, for example because the battery ran out or the "
		   "console hung. It may be damaged, and games may then fail "
		   "to save."),
		 T("Check and repair it now? It takes about a minute on a big "
		   "card."));
	/* whole at once: at the start it is the first picture there is */
	dlg_begin(&rep_dlg, NULL, rep_msg, DLG_NOANIM);
	dlg_button(&rep_dlg, T("NOT NOW"));
	dlg_button(&rep_dlg, T("REPAIR"));
	dlg_default_focus(&rep_dlg);
	rep_ready = 1;
}

int repair_key(int k)
{
	int r;

	rep_make();
	r = dlg_key(&rep_dlg, k);
	ui_seq++;
	if (r == DLG_CANCEL || (r == DLG_PRESS && rep_dlg.pick == 0)) {
		rep_ready = 0;
		return 2;
	}
	if (r == DLG_PRESS) {
		rep_ready = 0;
		return 1;
	}
	return 0;
}

static void draw_repair(void)
{
	const char *const *l, *const *n;
	int k;

	rep_make();
	dlg_draw(&rep_dlg);
	k = dlg_hints(&rep_dlg, &l, &n);
	draw_hints(l, n, k);
}

/* the empty states: where the games go (emptyhome.c) */
static void draw_empty(void)
{
	emptyhome_draw();
}

/* the whole UI of one frame, clipped by the caller to
 * the dirty hi rows */
void draw_ui(int textvis)
{
	/* Home (the carousel and the Systems list view): A opens the
	 * system, so OPEN; CONFIRM is for real confirmations only */
	static const char *const home_letters[] = { "START", "X", "A" };
	static const char *const home_labels[] = { N_("SEARCH"), N_("OPTIONS"),
		N_("OPEN") };
	/* the Game page (the carousel and the Games list view): A starts
	 * the game, PLAY */
	static const char *const game_letters[] = { "START", "X", "B",
		"A" };
	static const char *const game_labels[] = { N_("SEARCH"), N_("OPTIONS"),
		N_("BACK"), N_("PLAY") };
	static const char *const res_letters[] = { "B", "A" };
	static const char *const res_labels[] = { N_("KEYBOARD"), N_("OPEN") };
	const struct gsystem *s;
	char buf[160];

	/* the computer has X7DATA: this screen has all of it, no header, no
	 * page, nothing that reads /share */
	if (usbx_full()) {
		usbx_draw();
		return;
	}
	draw_header();

	/* the stage: only the header stays, until the CRT effect wipes the
	 * whole screen (it works on the composed frame, header included) */
	if (state == ST_LAUNCH || state == ST_RETURN)
		return;

	/* the Game Switcher stands over Home: its flat part (the framed
	 * pictures are frame.c's, into lo in place of Home's 3D) */
	if (switcher_is_open()) {
		switcher_draw();
		return;
	}

	/* the Apps and Settings tabs draw their own page */
	if (state == ST_PAGE) {
		nav_draw_page();
		/* the USB question and the repair panel can be up over it
		 * (a transfer started from Settings' Transfer files row) */
		if (usbx_open())
			usbx_draw();
		else if (repair_open)
			draw_repair();
		return;
	}

	/* the page text; textvis says whether it is on
	 * screen yet (it appears when the items land, vanishes at once) */
	if (textvis) {
		/* in a folder that sorts games: where, under the tabs, left of
		 * the page's own text (B goes up) */
		if ((state == ST_GAME || state == ST_FOLDER_IN ||
		     state == ST_FOLDER_OUT) && !panel && cur_ngames > 0 &&
		    games_dir_depth(cur_sys) > 0) {
			const char *p = games_dir_path(cur_sys);
			char crumb[G_KEY_MAX * 3 + 8];
			size_t o = 0;

			/* "Cat/Sub" as "Cat / Sub" */
			for (; *p && o + 4 < sizeof(crumb); p++) {
				if (*p == '/') {
					crumb[o++] = ' ';
					crumb[o++] = '/';
					crumb[o++] = ' ';
				} else {
					crumb[o++] = *p;
				}
			}
			crumb[o] = 0;
			gfx_text_fit(buf, sizeof(buf), 15, 560, crumb);
			rtl_text_start(10, 54, 15, C_INK2, buf);
		}
		if (state == ST_SEARCH) {
			/* the search page draws its own text */
		} else if (views_draw()) {
			/* the chosen view drew the page (a list) */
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
				/* where the pick is, as on the Game page */
				snprintf(buf, sizeof(buf), "%d/%d", sel_sys + 1,
					 games_nshown());
				rtl_text_start(10, HINT_TOP, HINT_TEXT, C_INK,
					       buf);
			}
		} else if (cur_ngames > 0 && !panel) {
			/* a set no core here runs: greyed, and why */
			int un = views_game_unsupported(cur_sys, sel_game);
			int isdir = cur_games[sel_game].dir;
			int fav = cur_games[sel_game].fav;
			int tw;

			gfx_text_fit(buf, sizeof(buf), 20, fav ? 580 : 600,
				     cur_games[sel_game].name);
			tw = gfx_text_width(20, buf);
			if (fav) {
				/* the star at the name's start side (mirrored) */
				int total = tw + 20;
				int sx = rtl_on() ? 320 + total / 2 - 14 :
						    320 - total / 2;

				gfx_text_center(rtl_on() ? 310 : 330, 367, 20,
						un ? C_INK3 : C_INK, buf);
				star_draw(sx, 370, 14, C_ACCENT);
			} else {
				gfx_text_center(320, 367, 20,
						un ? C_INK3 : C_INK, buf);
			}
			/* the rating, year and genre: a line of its own under
			 * the name, only when the game has them (the name
			 * stays where it is either way); a folder: how many
			 * games are in it; Favorites: the game's console */
			if (isdir) {
				snprintf(buf, sizeof(buf),
					 i18n_ntr("%d Games",
						  cur_games[sel_game].nsub),
					 cur_games[sel_game].nsub);
				gfx_text_center(320, 395, 15, C_INK2, buf);
			} else if (games_is_favorites(cur_sys)) {
				int ms = games_game_sys(cur_sys, sel_game);
				const struct gsystem *cs =
					ms >= 0 ? games_get(ms) : NULL;

				gfx_text_fit(buf, sizeof(buf), 15, 600,
					     cs ? cs->name : "");
				gfx_text_center(320, 395, 15, C_INK2, buf);
			} else if (un || cur_games[sel_game].port == GPORT_FILES) {
				gfx_text_center(320, 395, 15, C_INK2,
					views_game_note(&cur_games[sel_game]));
			} else {
				ginfo_draw_line(cur_sys, sel_game);
			}
			/* at the start side: right to left the hints are
			 * at the left, so it moves out of their way */
			snprintf(buf, sizeof(buf), "%d/%d", sel_game + 1,
				 cur_ngames);
			rtl_text_start(10, HINT_TOP, HINT_TEXT, C_INK, buf);
		}
	}

	/* the hint groups: the panels and the static pages replace them */
	/* (the dialogs draw their own hints, over their scrim) */
	if (panel == 1 || panel == 2 || repair_open || usbx_open()) {
		/* none here */
	} else if (state == ST_SEARCH) {
		const char *const *kl, *const *kn;
		int nk = search_hints(&kl, &kn);

		if (nk)
			draw_hints(kl, kn, nk);
		else
			draw_hints(res_letters, res_labels, 2);
	} else if (textvis) {
		if (state == ST_HOME || state == ST_TO_HOME) {
			if (games_nshown() > 0) {
				draw_hints(home_letters, home_labels, 3);
			} else {	/* A looks at the card again */
				const char *const *el, *const *en;
				int ne = emptyhome_hints(&el, &en);

				draw_hints(el, en, ne);
			}
		}
		/* not under the colour page or Game info: they draw their
		 * own hints over these rows (frame.c), and the ones below
		 * would only be painted over */
		else if ((state == ST_GAME || state == ST_FOLDER_IN ||
			  state == ST_FOLDER_OUT) && !color_page_open() &&
			 !ginfo_is_open()) {
			/* A opens a folder that sorts games, B goes up in one */
			const char *gl[4] = { game_labels[0], game_labels[1],
					      game_labels[2], game_labels[3] };

			if (games_is_dir(cur_sys, sel_game))
				gl[3] = N_("OPEN");
			draw_hints(game_letters, gl, 4);
		}
	}

	/* the panels and the empty state */
	if (panel == 1)
		draw_options();
	else if (panel == 2)
		draw_delete();
	else if (repair_open)
		draw_repair();
	else if (usbx_open())
		usbx_draw();	/* "Use USB to" */
	else if (state == ST_SEARCH)
		draw_search();
	else if (games_nshown() == 0)
		draw_empty();

	/* the toast and the volume / brightness pill go over everything,
	 * the colour page too: frame.c draws them last */

	/* the letter badge: up for 0.7 s after an L2/R2 jump */
	if ((state == ST_GAME || state == ST_FOLDER_IN ||
	     state == ST_FOLDER_OUT) && letter_badge && now_ms() < badge_until)
		draw_letter_badge();
}
