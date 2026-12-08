// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * main - the "Games" page: the states, the main loop, the transitions,
 * launching and the return animation.
 *
 * The frame pipeline: the dirty lo rows are the union of the 3D
 * items' bbox rows this and last frame (+1 margin), or all rows when the
 * whole UI changed; the UI is drawn clipped to the matching hi rows; the
 * presented hi rows are the union of this and the previous frame's rows
 * (the hidden page is two frames old).
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>		/* strcasecmp(): the search orders its
				   rows the way the game lists do */
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>		/* malloc_trim() */
#endif

#include "fb.h"
#include "games.h"
#include "gfx.h"
#include "input.h"
#include "kbd.h"
#include "r3d.h"
#include "scene.h"
#include "settings.h"

#define LAUNCH		"/usr/bin/x7-launch"
#define BROWSER		"/usr/bin/x7-browser"
#define DATA_REPAIR	"/usr/sbin/x7-datarepair"
#define STATE_FILE	"/share/system/frontend.state"
#define DIRTY_FILE	"/run/x7-data.dirty"
#define RAM_STATE	"/run/x7-ram.state"
#define CAPACITY	"/sys/class/power_supply/battery/capacity"
#define MODELS_DIR	"/usr/share/x7game/frontend/models"

#define C_WHITE	RGB(255, 255, 255)
#define C_BLACK	((uint16_t)0)
#define C_ACCENT	RGB(0x4F, 0x43, 0xAE)
#define C_TRIG	RGB(0xB5, 0xB6, 0xE4)
#define C_GREY	RGB(0xD9, 0xD9, 0xD9)
#define C_LGREY	RGB(0x9A, 0x9A, 0x9A)
#define C_MGREY	RGB(0x70, 0x70, 0x70)	/* the secondary text grey */

/* the states */
enum {
	ST_HOME,	/* the systems carousel */
	ST_TO_GAME,	/* consoles slide down, cartridges come down */
	ST_GAME,	/* the media carousel of one system */
	ST_TO_HOME,	/* cartridges up and out, consoles rise back */
	ST_LAUNCH,	/* the launch animation, then the game runs */
	ST_RETURN,	/* the return animation after the game */
	ST_SEARCH,	/* the Search / Rename page: the keyboard and the
			   results replace the carousel */
};

static volatile sig_atomic_t quit_sig;

static void on_term(int sig)
{
	(void)sig;
	quit_sig = 1;
}

/* SIGTERM/SIGHUP without SA_RESTART (glibc's signal() sets it): a
 * waitpid() for the game must return EINTR so the request can be passed
 * on to the emulator. poll() and usleep() in the loop cope with EINTR. */
static void catch_term(void)
{
	struct sigaction sa;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_term;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = 0;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
}

/* The screen or the memory can't be used: give the console back (KD_TEXT,
 * 32 bpp) and leave it to the text game list, which keeps it usable. */
static void __attribute__((noreturn)) to_browser(void)
{
	fb_close();
	input_close();
	execl(BROWSER, BROWSER, (char *)NULL);
	_exit(127);
}

/* ------------------------------------------------------------ the clock */

#ifdef X7_HEADLESS
/* the virtual clock: main() advances it 16 ms per loop iteration */
static long long vm_now;

static long long now_ms(void)
{
	return vm_now;
}
#else
static long long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}
#endif

/* ---------------------------------------------------------- easing etc. */

static float clampf(float v, float lo, float hi)
{
	return v < lo ? lo : v > hi ? hi : v;
}

static float clamp01(float f)
{
	return clampf(f, 0.0f, 1.0f);
}

/* smoothstep / ease-in / ease-out */
static float ease_in(float f)
{
	f = clamp01(f);
	return f * f;
}

static float ease_out(float f)
{
	f = clamp01(f);
	return 1.0f - (1.0f - f) * (1.0f - f);
}

/* scene.c's rot3: rot[0] about X, then Y, then Z, degrees */
static void rot3(float p[3], const float r[3])
{
	float a, c, s, t;

	a = r[0] * (float)M_PI / 180.0f;
	c = cosf(a); s = sinf(a);
	t = p[1]; p[1] = t * c - p[2] * s; p[2] = t * s + p[2] * c;
	a = r[1] * (float)M_PI / 180.0f;
	c = cosf(a); s = sinf(a);
	t = p[0]; p[0] = t * c + p[2] * s; p[2] = -t * s + p[2] * c;
	a = r[2] * (float)M_PI / 180.0f;
	c = cosf(a); s = sinf(a);
	t = p[0]; p[0] = t * c - p[1] * s; p[1] = t * s + p[1] * c;
}

/* the media pose applied to a point (console space) */
static void pose_point(const struct x7_pose *po, const float *p, float *out)
{
	float q[3];
	int k;

	for (k = 0; k < 3; k++)
		q[k] = p[k];
	rot3(q, po->rot);
	for (k = 0; k < 3; k++)
		out[k] = q[k] + po->pos[k];
}

/* ------------------------------------------------------------- the state */

static int state;			/* the enum above */
static double trans_t;		/* s since the transition started */
static int sel_sys;			/* the shown system selected on Home */
static float scroll, scroll_target;
static int cur_sys;			/* the system opened on the Game page */
static int sel_game;			/* the game selected */
static float gscroll, gscroll_target;
static float float_a;			/* the floating amplitude envelope */
static float float_T;			/* the floating time (s) */
static int repair_open;
static int panel;			/* 0 none, 1 the options panel,
					   2 the delete confirmation */
static int panel_home;		/* the options panel was opened on
					   Home (else on the Game page) */
static int opts_sel;			/* the selected options row */
static int del_sel;			/* the delete confirmation choice:
					   0 Cancel (selected first),
					   1 Delete */
static int emu_choice;		/* the options panel's emulator row:
					   0 the "System default" choice
					   (Game page only), 1..nemu the
					   installed emulators */
static int ui_seq;			/* bumped by every change of the
					   panels, of the search page or
					   of the keyboard: the full-frame
					   rule watches it */

/* the Search / Rename page (state ST_SEARCH) */
#define SRCH_LIMIT	100		/* the query */
#define REN_LIMIT	127		/* a name */
#define RES_MAX		500		/* results kept; the count line shows
					   the real total */
#define RES_ROWS	5		/* the rows on the page */

/* one search result: a game of a shown system */
struct sres {
	int sys;			/* the shown system's index */
	int game;			/* the game's index in its list */
};

static int search_all;			/* 1 every shown system, 0 the one
					   system srch_sys */
static int srch_sys;			/* the searched system when
					   !search_all */
static int srch_home;			/* Home opened the page: leaving
					   goes back there */
static int search_ren;			/* 1 the Rename page (no results) */
static int res_sel;			/* the selected result row */
static char srch_text[REN_LIMIT + 5];	/* the typed text */
static const struct ggame *srch_g[G_MAX_SYSTEMS];
					/* the game list of every searched
					   system (kept, as on the Game
					   page) */
static int srch_n[G_MAX_SYSTEMS];
static int srch_base[G_MAX_SYSTEMS];	/* the flat index of the system's
					   first game in srch_lowp */
static char *srch_low;			/* every lowercased name, NUL
					   separated, built once per
					   opened search */
static const char **srch_lowp;		/* one pointer per game */
static unsigned char *srch_rank;	/* per game: the match rank + 1,
					   0 when it does not match;
					   built once per query so the
					   count and the groups all read
					   the same ranks */
static int srch_tot;			/* games in the working set */
static struct sres *res_list;		/* the matching games, ranked */
static int res_n;			/* entries in res_list */
static int res_total;			/* the real total */
static int res_hasq;			/* 1 the query is not empty: the
					   count line says something */

static char remember_sys[32];		/* the state file's system */
static char remember_game[128];		/* the state file's game file name */
static int clock_reset;		/* a game or a repair took time: the
					   frame clock resyncs */
/* the rows the last frame presented, and a request for the next one to
 * be full: set by whatever draws on the screen outside draw_frame()
 * (see "the frame" below) */
static int prev_hy0, prev_hy1;
static int force_next_full;
static char toast[160];
static long long toast_until;
static char letter_badge;		/* the letter shown after an L2/R2 jump
					   on the Game page, 0 when off */
static long long badge_until;

static void set_toast(const char *msg)
{
	snprintf(toast, sizeof(toast), "%s", msg);
	toast_until = now_ms() + 4000;
	/* the page may be static (it redraws only on a change): bump the
	 * counter so the toast shows up at once, not at the next key */
	ui_seq++;
}

/* the games of the current system (built on first use, kept) */
static const struct ggame *cur_games;
static int cur_ngames;

static void open_system(int i)
{
	const struct gsystem *s = games_get(i);
	int k;

	cur_sys = i;
	cur_ngames = 0;
	cur_games = games_list(i, &cur_ngames);
	/* the card may have been changed while the game ran: try the
	 * labels of the missing files again */
	games_label_forget(i);
	sel_game = 0;
	gscroll = gscroll_target = 0;
	/* the game the state file remembers is preselected when that
	 * same system is opened */
	if (remember_sys[0] && s && !strcmp(s->folder, remember_sys) &&
	    remember_game[0]) {
		for (k = 0; k < cur_ngames; k++) {
			const char *base = strrchr(cur_games[k].file, '/');

			base = base ? base + 1 : cur_games[k].file;
			if (!strcmp(base, remember_game)) {
				sel_game = k;
				break;
			}
		}
		gscroll = gscroll_target = (float)sel_game;
	}
	remember_sys[0] = remember_game[0] = 0;	/* used once */
	letter_badge = 0;
	state = ST_TO_GAME;
	trans_t = 0;
	float_a = 0;
}

/* ------------------------------------------------------ the status clock */

static int cap_pct = -1;		/* the battery percent, -1 unreadable */
static long long cap_at;		/* when it was last read */
static int minute = -1;		/* the current minute, for the full rows */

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

static void status_tick(void)
{
	long long t = now_ms();

	if (t - cap_at >= 10000) {
		long long v = read_long(CAPACITY);

		cap_at = t;
		cap_pct = v >= 0 && v <= 100 ? (int)v : -1;
	}
}

/* "<h:mm><AM|PM>  <pct>%". There is no clock battery: before 2025 the
 * time is not set, so it is left out and only the battery is shown */
static void status_text(char *buf, size_t n)
{
	struct timespec ts;
	struct tm tm;
	char hm[32];
	int pct_on = cap_pct >= 0;

	buf[0] = 0;
	clock_gettime(CLOCK_REALTIME, &ts);
	localtime_r(&ts.tv_sec, &tm);
	minute = tm.tm_min;
	if (tm.tm_year + 1900 >= 2025) {
		int h = tm.tm_hour % 12;

		if (!h)
			h = 12;
		snprintf(hm, sizeof(hm), "%d:%02d%s", h, tm.tm_min,
			 tm.tm_hour < 12 ? "AM" : "PM");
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

/* the header of both pages */
static void draw_header(void)
{
	char buf[64];
	int w;

	gfx_round_rect(10, 10, 30, 30, 10, C_TRIG);
	gfx_text_center(25, 13, 20, C_ACCENT, "L");
	gfx_text(50, 14, 20, C_ACCENT, "Games");
	w = gfx_text_width(20, "Games");
	gfx_text(50 + w, 14, 20, C_BLACK, "  Apps  Settings");
	gfx_round_rect(262, 10, 30, 30, 10, C_TRIG);
	gfx_text_center(277, 13, 20, C_ACCENT, "R");

	status_text(buf, sizeof(buf));
	gfx_text_right(590, 16, 16, C_BLACK, buf);
	gfx_fill(602, 16, 28, 18, C_GREY);
	gfx_fill(600, 21, 2, 8, C_GREY);
}

/* the hint groups, right-aligned ending at x=630, 10 px apart: each =
 * the button with its label 5 px into the group at top 453. A one
 * character button is drawn in a 20 px circle (#D9D9D9) as before; a
 * word (START, SELECT) goes in a pill (round rect, height 20, radius
 * 10, #D9D9D9) with the word at size 12 centred in it */
static void draw_hints(const char *const *letters,
		       const char *const *labels, int n)
{
	int cursor = 630, i;

	for (i = n - 1; i >= 0; i--) {
		int lw = gfx_text_width(12, labels[i]);
		int bw, gw, gx, tw;

		if (letters[i][1]) {	/* a word: the pill */
			tw = gfx_text_width(12, letters[i]);
			bw = tw + 16;
			gw = bw + 5 + lw;
			gx = cursor - gw;
			gfx_round_rect(gx, 450, bw, 20, 10, C_GREY);
			gfx_text_center(gx + bw / 2, 453, 12, C_BLACK,
					letters[i]);
		} else {		/* a letter: the circle */
			bw = 20;
			gw = 25 + lw;
			gx = cursor - gw;
			gfx_circle((float)gx + 10, 460, 10, C_GREY);
			gfx_text_center(gx + 10, 452, 12, C_BLACK,
					letters[i]);
		}
		gfx_text(gx + bw + 5, 453, 12, C_BLACK, labels[i]);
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
			gfx_circle(cx, 465, 4.5f, C_BLACK);
		else
			gfx_ring(cx, 465, 4.5f, 1.0f, C_BLACK);
	}
}

/* the toast, a round rect (#D9D9D9, r=10, padding 12x6) */
static void draw_toast(void)
{
	int tw = gfx_text_width(15, toast);
	int x = 320 - (tw + 24) / 2;

	gfx_round_rect(x, 419, tw + 24, 30, 10, C_GREY);
	gfx_text_center(320, 425, 15, C_BLACK, toast);
}

/* the letter badge after an L2/R2 jump on the Game page: a 64x64 round
 * rect (#B5B6E4) centred on the screen, the letter it jumped to in the
 * accent colour, up for 0.7 s */
static void draw_letter_badge(void)
{
	char s[2] = { letter_badge, 0 };

	gfx_round_rect(288, 208, 64, 64, 12, C_TRIG);
	gfx_text_center(320, 228, 20, C_ACCENT, s);
}

/* the panel geometry: the repair panel's, and the options panel's and
 * the delete confirmation's (the same size, a little higher) */
#define PANEL_X	90
#define PANEL_Y	145
#define PANEL_W	460
#define PANEL_H	210
#define OPT_X	90
#define OPT_Y	120
#define OPT_W	460
#define OPT_H	280

/* a panel: a round rect (radius 10) in C_TRIG with a 2 px white
 * border (the inner round rect is inset 2 px, radius 8) */
static void draw_panel_chrome(int x, int y, int w, int h)
{
	gfx_round_rect(x, y, w, h, 10, C_TRIG);
	gfx_round_rect(x + 2, y + 2, w - 4, h - 4, 8, C_WHITE);
}

/* the selected game's file size, read once when the options panel
 * opens (stat() on the SD card every frame would be I/O per frame) */
static char info_size[40];

static void update_info_size(void)
{
	const struct ggame *g = &cur_games[sel_game];
	struct stat st;

	if (stat(g->file, &st) == 0) {
		float mb = (float)st.st_size / 1048576.0f;

		if (mb >= 1.0f)
			snprintf(info_size, sizeof(info_size),
				 "Size: %.1f MB", mb);
		else
			snprintf(info_size, sizeof(info_size), "Size: %lld KB",
				 (long long)((st.st_size + 1023) / 1024));
	} else {
		snprintf(info_size, sizeof(info_size), "Size: ?");
	}
}

/* the emulator's display name, as the old INFO panel had it */
static void emu_label(const char *emu, char *dst, size_t n)
{
	if (!strcmp(emu, "pcsx4all"))
		snprintf(dst, n, "PCSX4All");
	else
		snprintf(dst, n, "RetroArch: %s", emu);
}

/* the options panel's rows. The Emulator row is row 0 and selectable
 * only when the system has more than one emulator installed (else the
 * emulator is an info line instead); the Game page adds Rename and
 * Delete. emu_choice: 0 is the "System default" choice (Game page
 * only), 1..nemu the installed emulators. */
static int opt_nrows(const struct gsystem *s)
{
	int n = 1;		/* Search this system */

	if (s->nemu > 1)
		n++;
	if (!panel_home)
		n += 2;
	return n;
}

/* the Emulator row's label: "< name >" around the choice so Left/
 * Right is self-explanatory (no extra hint for it) */
static void opt_emu_row(char *dst, size_t n, const struct gsystem *s)
{
	char elabel[80];
	const char *def;
	int i;

	if (!panel_home && emu_choice == 0) {
		/* the choice in brackets is what "System default"
		 * launches now: the saved system default when it is
		 * installed, else the first emulator */
		def = settings_get(s->folder, "*", "emulator");
		for (i = 0; def && i < s->nemu; i++)
			if (!strcmp(def, s->emu[i]))
				break;
		emu_label(i < s->nemu ? s->emu[i] : s->emu[0], elabel,
			  sizeof(elabel));
		snprintf(dst, n, "Emulator: < System default (%s) >",
			 elabel);
	} else {
		emu_label(s->emu[emu_choice - 1], elabel, sizeof(elabel));
		snprintf(dst, n, "Emulator: < %s >", elabel);
	}
}

/* the options panel (X on Home or on the Game page): the title, the
 * info lines, then the option rows; the selected row has a C_TRIG
 * round-rect background and C_ACCENT text. It replaced the INFO
 * panel, whose information (System, File, Size) is in the info lines
 * now. */
static void draw_options(void)
{
	const struct gsystem *s = games_get(panel_home ? sel_sys : cur_sys);
	char buf[160], line[560], elab[96], lab[4][128];
	const char *labels[4];
	int ninfo, nrows, h, T, y, ry, i, n;

	if (!s || (!panel_home && (cur_ngames <= 0 ||
				   sel_game >= cur_ngames))) {
		panel = 0;	/* the page it was opened on is gone */
		ui_seq++;
		return;
	}
	/* the panel fits its content and sits centred on the screen:
	 * the title 16 px below the top, the info lines from 48 px,
	 * the rows from 10 px below them, 16 px below the last row */
	ninfo = 1 + (s->nemu == 1 ? 1 : 0);
	if (!panel_home)
		ninfo += 2;
	nrows = opt_nrows(s);
	h = 70 + 22 * ninfo + 34 * nrows;
	T = (480 - h) / 2;
	draw_panel_chrome(OPT_X, T, OPT_W, h);
	gfx_text_fit(buf, sizeof(buf), 20, OPT_W - 40,
		     panel_home ? s->name : cur_games[sel_game].name);
	gfx_text(110, T + 16, 20, C_BLACK, buf);
	y = T + 48;
	if (panel_home) {
		snprintf(line, sizeof(line), "%d game%s", s->ngames,
			 s->ngames == 1 ? "" : "s");
		gfx_text_fit(buf, sizeof(buf), 15, OPT_W - 40, line);
		gfx_text(110, y, 15, C_BLACK, buf);
		y += 22;
		if (s->nemu == 1) {
			emu_label(s->emu[0], elab, sizeof(elab));
			snprintf(buf, sizeof(buf), "Emulator: %s", elab);
			gfx_text(110, y, 15, C_BLACK, buf);
			y += 22;
		}
	} else {
		const struct ggame *g = &cur_games[sel_game];
		const char *base = strrchr(g->file, '/');

		base = base ? base + 1 : g->file;
		snprintf(line, sizeof(line), "System: %s", s->name);
		gfx_text_fit(buf, sizeof(buf), 15, OPT_W - 40, line);
		gfx_text(110, y, 15, C_BLACK, buf);
		y += 22;
		snprintf(line, sizeof(line), "File: %s", base);
		gfx_text_fit(buf, sizeof(buf), 15, OPT_W - 40, line);
		gfx_text(110, y, 15, C_BLACK, buf);
		y += 22;
		gfx_text(110, y, 15, C_BLACK, info_size);
		y += 22;
		if (s->nemu == 1) {
			emu_label(s->emu[0], elab, sizeof(elab));
			snprintf(buf, sizeof(buf), "Emulator: %s", elab);
			gfx_text(110, y, 15, C_BLACK, buf);
			y += 22;
		}
	}
	/* the rows */
	n = 0;
	if (s->nemu > 1) {
		opt_emu_row(lab[n], sizeof(lab[n]), s);
		labels[n] = lab[n];
		n++;
	}
	if (!panel_home) {
		snprintf(lab[n], sizeof(lab[n]), "Rename");
		labels[n] = lab[n];
		n++;
	}
	snprintf(lab[n], sizeof(lab[n]), "Search this system");
	labels[n] = lab[n];
	n++;
	if (!panel_home) {
		snprintf(lab[n], sizeof(lab[n]), "Delete");
		labels[n] = lab[n];
		n++;
	}
	ry = y + 10;
	for (i = 0; i < n; i++) {
		if (i == opts_sel) {
			gfx_round_rect(100, ry, 440, 30, 10, C_TRIG);
			gfx_text(110, ry + 7, 16, C_ACCENT, labels[i]);
		} else {
			gfx_text(110, ry + 7, 16, C_BLACK, labels[i]);
		}
		ry += 34;
	}
}

/* the delete confirmation (inside the options panel): Cancel is
 * selected first */
static void draw_delete(void)
{
	const struct ggame *g = &cur_games[sel_game];
	static const char *const rows[] = { "Cancel", "Delete" };
	char buf[160], line[160];
	int h, T, y, i;

	if (cur_ngames <= 0 || sel_game >= cur_ngames) {
		panel = 1;	/* back to the options panel */
		ui_seq++;
		return;
	}
	/* like the options panel: the content (title, three info
	 * lines, two rows) sets the height and the panel sits
	 * centred on the screen */
	h = 70 + 22 * 3 + 34 * 2;
	T = (480 - h) / 2;
	draw_panel_chrome(OPT_X, T, OPT_W, h);
	gfx_text(110, T + 16, 20, C_BLACK, "Delete this game?");
	y = T + 48;
	snprintf(line, sizeof(line), "\"%s\"", g->name);
	gfx_text_fit(buf, sizeof(buf), 15, OPT_W - 40, line);
	gfx_text(110, y, 15, C_BLACK, buf);
	y += 22;
	gfx_text_fit(buf, sizeof(buf), 15, OPT_W - 40,
		     "The game file and its picture are removed from "
		     "X7DATA.");
	gfx_text(110, y, 15, C_BLACK, buf);
	y += 22;
	gfx_text(110, y, 15, C_BLACK, "Saves and save states are kept.");
	y = T + 124;		/* 48 + 3*22 + 10: rows after the info */
	for (i = 0; i < 2; i++) {
		if (i == del_sel) {
			gfx_round_rect(100, y, 440, 30, 10, C_TRIG);
			gfx_text(110, y + 7, 16, C_ACCENT, rows[i]);
		} else {
			gfx_text(110, y + 7, 16, C_BLACK, rows[i]);
		}
		y += 34;
	}
}

/* -------------------------------------------------- the search page */

/* lowercase an ASCII letter (the matching is case-insensitive ASCII;
 * every other byte stays as it is) */
static char low_char(char c)
{
	return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

/* the working set's game lists are kept (games_list() caches them, as
 * on the Game page); the lowercased names are built once here, so
 * every key press only compares. The lists stay cached when the page
 * closes (they are freed before a game, as always). */
static void search_run(void);

static void open_search(int all, int sys)
{
	int n = games_nshown(), i, g, k = 0, len = 0;

	search_all = all;
	srch_sys = sys;
	search_ren = 0;
	res_sel = 0;
	res_total = 0;
	res_hasq = 0;
	srch_text[0] = 0;
	srch_tot = 0;
	srch_low = NULL;
	srch_lowp = NULL;
	srch_rank = NULL;
	for (i = 0; i < G_MAX_SYSTEMS; i++) {
		srch_g[i] = NULL;
		srch_n[i] = 0;
		srch_base[i] = 0;
	}
	for (i = 0; i < n && i < G_MAX_SYSTEMS; i++) {
		if (all || i == sys)
			srch_g[i] = games_list(i, &srch_n[i]);
		else
			srch_n[i] = 0;
		srch_base[i] = k;
		for (g = 0; g < srch_n[i]; g++)
			len += (int)strlen(srch_g[i][g].name) + 1;
		k += srch_n[i];
	}
	srch_tot = k;
	res_list = malloc(RES_MAX * sizeof(*res_list));
	if (srch_tot) {
		char *p;

		srch_lowp = calloc((size_t)srch_tot, sizeof(*srch_lowp));
		srch_low = malloc((size_t)len + 1);
		srch_rank = calloc((size_t)srch_tot, sizeof(*srch_rank));
		if (!srch_lowp || !srch_low || !srch_rank) {
			/* no memory for the copies or the ranks: the
			 * matching then lowercases on the spot
			 * (res_name()) and walks the games three times
			 * (search_run()) */
			free(srch_lowp);
			free(srch_low);
			free(srch_rank);
			srch_lowp = NULL;
			srch_low = NULL;
			srch_rank = NULL;
		} else {
			p = srch_low;
			for (i = 0; i < G_MAX_SYSTEMS; i++) {
				for (g = 0; g < srch_n[i]; g++) {
					const char *nm = srch_g[i][g].name;

					srch_lowp[srch_base[i] + g] = p;
					while (*nm)
						*p++ = low_char(*nm++);
					*p++ = 0;
				}
			}
		}
	}
	search_run();
}

/* the search's own allocations go; the game lists stay cached */
static void search_free(void)
{
	free(srch_low);
	free(srch_lowp);
	free(srch_rank);
	free(res_list);
	srch_low = NULL;
	srch_lowp = NULL;
	srch_rank = NULL;
	res_list = NULL;
}

/* leave the page: back to where it was opened, the selection
 * unchanged */
static void close_search(void)
{
	search_free();
	state = srch_home ? ST_HOME : ST_GAME;
	trans_t = 0;
	float_a = 0;
	ui_seq++;
}

/* the lowercase name of a game: the precomputed copy when the search
 * opened, else lowercased on the spot (lowbuf) */
static char lowbuf[160];

static const char *res_name(int si, int g)
{
	const char *nm = srch_g[si][g].name;
	char *p;

	if (srch_low)
		return srch_lowp[srch_base[si] + g];
	p = lowbuf;
	while (*nm) {
		*p++ = low_char(*nm++);
	}
	*p = 0;
	return lowbuf;
}

/* the rank of the lowercased name: 0 it starts with the whole query,
 * 1 a word of it starts with the first query word, 2 it only contains
 * every query word somewhere; -1 when a query word is missing */
static int res_rank(const char *low, const char *q,
		    const char *const *words, int nwords)
{
	int i;
	const char *p;

	for (i = 0; i < nwords; i++)
		if (!memmem(low, strlen(low), words[i], strlen(words[i])))
			return -1;
	if (!strncmp(low, q, strlen(q)))
		return 0;
	p = low;
	while (p && *p) {
		if (!strncmp(p, words[0], strlen(words[0])))
			return 1;
		p = strchr(p, ' ');
		if (p)
			p++;
	}
	return 2;
}

/* does the game name a come before b in the lists' own order? As in
 * by_game() in games.c: names that do not start with an ASCII letter
 * form the '#' group and come first, within a group the comparison is
 * case-insensitive. Equal names: 0, the caller keeps the system order */
static int res_cmp(const char *a, const char *b)
{
	unsigned char ca = (unsigned char)a[0];
	unsigned char cb = (unsigned char)b[0];
	int la = (ca >= 'A' && ca <= 'Z') || (ca >= 'a' && ca <= 'z');
	int lb = (cb >= 'A' && cb <= 'Z') || (cb >= 'a' && cb <= 'z');

	if (la != lb)
		return la ? 1 : -1;
	return strcasecmp(a, b);
}

/* the first game at or after g in the system si with the rank, or the
 * system's count. The ranks come from the array; without it (no memory
 * for it) the name is matched again */
static int res_next(int si, int g, int rank, const char *q,
		    const char *const *words, int nwords)
{
	for (; g < srch_n[si]; g++) {
		if (srch_rank) {
			if (srch_rank[srch_base[si] + g] ==
			    (unsigned char)(rank + 1))
				break;
		} else if (res_rank(res_name(si, g), q, words,
				    nwords) == rank) {
			break;
		}
	}
	return g;
}

/* fill res_list, group by group (the whole-query group, the first-word
 * group, the rest). Every system's list is already sorted, so a group
 * is a merge of the lists: take the earliest of the systems' next
 * matches until the rows are full. No game is moved once it is placed,
 * so a short query over thousands of games stays quick */
static void res_fill(const char *q, const char *const *words, int nwords)
{
	int head[G_MAX_SYSTEMS];
	int rank, si;

	for (rank = 0; rank < 3 && res_n < RES_MAX; rank++) {
		for (si = 0; si < G_MAX_SYSTEMS; si++)
			head[si] = srch_g[si] ? res_next(si, 0, rank, q,
							 words, nwords) : 0;
		while (res_n < RES_MAX) {
			int best = -1;

			for (si = 0; si < G_MAX_SYSTEMS; si++) {
				if (!srch_g[si] || head[si] >= srch_n[si])
					continue;
				if (best < 0 ||
				    res_cmp(srch_g[si][head[si]].name,
					    srch_g[best][head[best]].name) < 0)
					best = si;
			}
			if (best < 0)
				break;		/* the group is done */
			res_list[res_n].sys = best;
			res_list[res_n].game = head[best];
			res_n++;
			head[best] = res_next(best, head[best] + 1, rank, q,
					      words, nwords);
		}
	}
}

/* run the query over the working set: every game is ranked and counted
 * once, then res_list gets at most RES_MAX of them in ranked order; the
 * selection restarts with every query change. */
static void search_run(void)
{
	char q[SRCH_LIMIT + 1];
	const char *words[64];
	int nwords = 0, si, g, qlen, rank;
	const char *p;

	res_n = 0;
	res_total = 0;
	if (search_ren) {
		res_hasq = 0;
		return;
	}
	/* the trimmed, lowercased query */
	p = srch_text;
	while (*p == ' ')
		p++;
	qlen = (int)strlen(p);
	while (qlen && p[qlen - 1] == ' ')
		qlen--;
	if (qlen > SRCH_LIMIT)
		qlen = SRCH_LIMIT;
	for (int i = 0; i < qlen; i++)
		q[i] = low_char(p[i]);
	q[qlen] = 0;
	res_hasq = qlen > 0;
	if (!res_hasq) {
		res_sel = 0;
		return;
	}
	/* the words */
	p = q;
	while (*p) {
		while (*p == ' ')
			p++;
		if (!*p)
			break;
		if (nwords < (int)(sizeof(words) / sizeof(words[0])))
			words[nwords++] = p;
		while (*p && *p != ' ')
			p++;
	}
	if (!nwords) {
		res_hasq = 0;
		res_sel = 0;
		return;
	}
	/* res_rank() matches one word at a time: end each at its space.
	 * The whole query keeps its spaces in a copy of its own */
	{
		char split[SRCH_LIMIT + 1];
		int i;

		memcpy(split, q, (size_t)qlen + 1);
		for (i = 0; i < nwords; i++) {
			char *w = split + (words[i] - q);

			words[i] = w;
			w += strcspn(w, " ");
			*w = 0;
		}
		for (si = 0; si < G_MAX_SYSTEMS; si++) {
			if (!srch_g[si])
				continue;
			for (g = 0; g < srch_n[si]; g++) {
				rank = res_rank(res_name(si, g), q, words,
						nwords);
				if (srch_rank)
					srch_rank[srch_base[si] + g] =
						(unsigned char)(rank + 1);
				if (rank >= 0)
					res_total++;
			}
		}
		if (res_list)
			res_fill(q, words, nwords);
	}
#ifdef X7_HEADLESS
	/* the test harness checks the drawn rows against this line */
	fprintf(stderr,
		"x7fe: search \"%s\": %d matches, %d rows kept\n",
		q, res_total, res_n);
#endif
	res_sel = 0;
}

/* reading the lists of every system takes a while the first time: say
 * so, as at boot, instead of leaving the page that was up looking
 * stuck */
static void show_search_loading(void)
{
	int i, n = games_nshown();

	for (i = 0; i < n && games_loaded(i); i++)
		;
	if (i == n)
		return;
	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, 0, 640, 480, C_WHITE);
	gfx_text_center(320, 232, 16, C_MGREY, "Loading games...");
	fb_present(gfx_hi[0], 0, 480);
	/* every row of the screen changed behind draw_frame()'s back */
	prev_hy0 = 0;
	prev_hy1 = 480;
	force_next_full = 1;
#ifdef X7_HEADLESS
	script_snapshot("loading");
#endif
}

/* open the Search page: all = every shown system, else the one sys;
 * home says whether leaving goes back to Home */
static void open_search_page(int all, int sys, int home)
{
	srch_home = home;
	if (all)
		show_search_loading();
	open_search(all, sys);
	kbd_open();
	state = ST_SEARCH;
	trans_t = 0;
	float_a = 0;
	ui_seq++;
}

/* open the Rename page for the selected game: the keyboard over its
 * current display name, no results */
static void open_rename(void)
{
	open_search(0, cur_sys);
	search_ren = 1;
	res_hasq = 0;
	snprintf(srch_text, sizeof(srch_text), "%s",
		 cur_games[sel_game].name);
	kbd_open();
	state = ST_SEARCH;
	trans_t = 0;
	float_a = 0;
	ui_seq++;
}

/* DONE/START on the Rename page: save the name (an empty one removes
 * the game's own name, the file name shows) and return to the Game
 * page with the same game selected (it may have moved in the sorted
 * list). On a failure the page stays, so the text can be fixed or
 * SELECT can cancel. */
static void rename_save(void)
{
	int ni = games_rename(cur_sys, sel_game, srch_text);

	if (ni < 0) {
		if (ni == -2)
			set_toast("gamelist.xml is damaged: rename not saved");
		else if (ni == -3)
			set_toast("Could not save the name: the card "
				  "refused the write.");
		else if (ni == -4)
			set_toast("gamelist.xml is too big to edit");
		else
			set_toast("Could not save the name.");
		return;
	}
	sel_game = ni;
	gscroll = gscroll_target = (float)sel_game;
	search_free();
	state = ST_GAME;
	trans_t = 0;
	float_a = 0;
	ui_seq++;
}

/* open the selected result: that system's Game page with the game
 * selected and centred at once (no scroll animation) */
static void open_result(void)
{
	struct sres r = res_list[res_sel];

	search_free();
	open_system(r.sys);
	/* Home should show the system the result belongs to when the
	 * Game page is left again: select it there and centre the
	 * carousel on it at once (the game scroll is set below, after
	 * the selection is clamped) */
	sel_sys = r.sys;
	scroll = scroll_target = (float)r.sys;
	sel_game = r.game;
	if (sel_game >= cur_ngames)
		sel_game = cur_ngames - 1;
	if (sel_game < 0)
		sel_game = 0;
	gscroll = gscroll_target = (float)sel_game;
}

/* the Search / Rename page: the title, the text field, the results
 * (Search only) and the keyboard. The page is static: it redraws only
 * when something changed (the full-frame rule watches ui_seq). */
static void draw_search(void)
{
	char title[160], buf[160], count[32];
	int i, win, y, titlew = 560;

	if (search_ren)
		snprintf(title, sizeof(title), "Rename");
	else if (search_all)
		snprintf(title, sizeof(title), "Search all games");
	else {
		const struct gsystem *s = games_get(srch_sys);

		snprintf(title, sizeof(title), "Search %s",
			 s ? s->name : "?");
	}
	/* the count line: nothing when there is no query. The title
	 * stops short of it */
	count[0] = 0;
	if (!search_ren && res_hasq) {
		if (!res_total)
			snprintf(count, sizeof(count), "No games found");
		else if (res_total == 1)
			snprintf(count, sizeof(count), "1 game");
		else
			snprintf(count, sizeof(count), "%d games",
				 res_total);
		titlew -= gfx_text_width(12, count) + 12;
	}
	gfx_text_fit(buf, sizeof(buf), 20, titlew, title);
	gfx_text(40, 62, 20, C_BLACK, buf);
	/* the text field: C_TRIG with a 2 px white border, like the
	 * panels; the query at size 20 with 12 px padding and the caret
	 * after it (no blinking, no redraws when nothing changes); the
	 * grey placeholder when empty. A query longer than the field
	 * scrolls so the caret stays at its right edge */
	gfx_round_rect(40, 96, 560, 40, 10, C_TRIG);
	gfx_round_rect(42, 98, 556, 36, 8, C_WHITE);
	if (srch_text[0]) {
		int tw = gfx_text_width(20, srch_text);
		int off = tw > 536 ? tw - 536 + 2 : 0;

		gfx_set_clip(42, 98, 598, 134);
		gfx_text(52 - off, 106, 20, C_BLACK, srch_text);
		gfx_fill(52 + tw - off + 2, 104, 2, 24, C_ACCENT);
		gfx_set_clip(0, 0, 640, 480);
	} else {
		gfx_text(52, 106, 20, C_MGREY, "Type a name");
	}
	if (!search_ren) {
		/* the rows: the window scrolls to keep the selected one
		 * visible; the selected row has the C_TRIG background
		 * and C_ACCENT text, as the options panel's rows */
		win = res_sel > RES_ROWS / 2 ? res_sel - RES_ROWS / 2 : 0;
		if (win > res_n - RES_ROWS)
			win = res_n - RES_ROWS;
		if (win < 0)
			win = 0;
		/* while the keyboard has the focus the rows stay
		 * plain (only one thing is highlighted at a time);
		 * the selected row is highlighted once the results
		 * have the focus */
		for (i = win; i < res_n && i < win + RES_ROWS; i++) {
			const struct sres *r = &res_list[i];
			const struct gsystem *rs = games_get(r->sys);
			int maxw = 536;

			y = 148 + (i - win) * 32;
			if (i == res_sel && !kbd_focus_on())
				gfx_round_rect(40, y, 560, 30, 8, C_TRIG);
			if (search_all && rs) {
				maxw = 536 - gfx_text_width(12, rs->name) -
				       12;
				if (maxw < 40)
					maxw = 40;
			}
			gfx_text_fit(buf, sizeof(buf), 16, maxw,
				     srch_g[r->sys][r->game].name);
			gfx_text(52, y + 7, 16,
				 i == res_sel && !kbd_focus_on() ?
				 C_ACCENT : C_BLACK, buf);
			if (search_all && rs)
				gfx_text_right(588, y + 9, 12, C_MGREY,
					       rs->name);
		}
		/* right-aligned beside the title, on its baseline */
		if (count[0])
			gfx_text_right(600, 69, 12, C_MGREY, count);
	}
	kbd_draw();
}

/* the X7DATA repair panel, x7-browser's repair_prompt() text */
static void draw_repair(void)
{
	static const char *const lines[] = {
		"X7DATA (your games and saves) was not closed cleanly last",
		"time, for example because the battery ran out or the",
		"console hung. It may be damaged, and games may then fail",
		"to save.",
		"",
		"Check and repair it now? It takes about a minute on a",
		"big card.",
	};
	int i;

	draw_panel_chrome(PANEL_X, PANEL_Y, PANEL_W, PANEL_H);
	for (i = 0; i < (int)(sizeof(lines) / sizeof(lines[0])); i++)
		gfx_text(110, 165 + i * 22, 15, C_BLACK, lines[i]);
}

/* the empty states */
static void draw_empty(void)
{
	const char *sub = games_share_ready() ?
		"Copy games to X7DATA/roms/<system> on a PC." :
		"The data partition (X7DATA) is not ready.";

	gfx_text_center(320, 220, 20, C_BLACK, "No games yet");
	gfx_text_center(320, 252, 15, C_BLACK, sub);
}
/* ------------------------------------------------------- the 3D scenes */

/* the cameras, fitted once per system per page */
static struct r3d_cam cam_home[G_MAX_SYSTEMS];
static int cam_home_ok[G_MAX_SYSTEMS];
static struct r3d_cam cam_game[G_MAX_SYSTEMS];
static int cam_game_ok[G_MAX_SYSTEMS];

/* the launch stage: console + media at path[0] + media at the last
 * waypoint, fitted once per system (the camera must
 * be per-system too, or a refit for another system leaks into this one) */
static struct r3d_cam cam_launch[G_MAX_SYSTEMS];
static int cam_launch_ok[G_MAX_SYSTEMS];

/* struct x7_vert has padding after p[3], so the points are gathered */
static float fit_pts[3 * 6144];

static int gather_mesh(const struct x7_mesh *m, const struct x7_pose *po,
		       float *dst, int cap)
{
	int i, n = 0;

	for (i = 0; i < m->nverts && n + 3 <= cap; i++) {
		if (po) {
			float p[3] = { m->v[i].p[0], m->v[i].p[1],
				       m->v[i].p[2] };

			pose_point(po, p, dst + n);
		} else {
			dst[n] = m->v[i].p[0];
			dst[n + 1] = m->v[i].p[1];
			dst[n + 2] = m->v[i].p[2];
		}
		n += 3;
	}
	return n / 3;
}

/* the Home carousel camera: yaw 35, pitch 22, the centre box in lo px.
 * The fit belongs to the system, not to its place on the page: the
 * arrays are keyed by the system's own index (games_sys_index()), so a
 * shifted page (a system was removed) does not show another system's
 * fit. */
static const struct r3d_cam *home_cam(int i)
{
	struct x7_system *s = games_model(i);
	int si;

	if (!s)
		return NULL;
	si = games_sys_index(i);
	if (si < 0)
		return NULL;
	if (!cam_home_ok[si]) {
		int n = gather_mesh(&s->console, NULL, fit_pts,
				    (int)(sizeof(fit_pts) / sizeof(fit_pts[0])));

		r3d_fit(&cam_home[si], 35, 22, fit_pts, n, 168, 101);
		cam_home_ok[si] = 1;
	}
	return &cam_home[si];
}

/* the Game carousel camera: yaw 18, pitch 8, the media model */
static const struct r3d_cam *game_cam(int i)
{
	struct x7_system *s = games_model(i);
	int si;

	if (!s)
		return NULL;
	si = games_sys_index(i);
	if (si < 0)
		return NULL;
	if (!cam_game_ok[si]) {
		int n = gather_mesh(&s->media, NULL, fit_pts,
				    (int)(sizeof(fit_pts) / sizeof(fit_pts[0])));

		r3d_fit(&cam_game[si], 18, 8, fit_pts, n, 133, 99);
		cam_game_ok[si] = 1;
	}
	return &cam_game[si];
}

/* the launch stage camera: the system file's view, over the console and
 * the media at path[0] and at the last waypoint, box 420x300 native */
static const struct r3d_cam *launch_cam(int i)
{
	struct x7_system *s = games_model(i);
	int si;
	int n = 0, cap = (int)(sizeof(fit_pts) / sizeof(fit_pts[0]));

	if (!s)
		return NULL;
	si = games_sys_index(i);
	if (si < 0)
		return NULL;
	if (!cam_launch_ok[si]) {
		/* gather_mesh() counts points; fit_pts holds 3 floats each */
		n = gather_mesh(&s->console, NULL, fit_pts, cap);
		if (s->npath) {
			n += gather_mesh(&s->media, &s->path[0], fit_pts + 3 * n,
					 cap - 3 * n);
			n += gather_mesh(&s->media, &s->path[s->npath - 1],
					 fit_pts + 3 * n, cap - 3 * n);
		} else {
			n += gather_mesh(&s->media, NULL, fit_pts + 3 * n,
					 cap - 3 * n);
		}
		/* 520x360 native: the box also holds the media's starting
		 * pose above the console, so it is larger than the console
		 * box of the Home page (336x202) */
		r3d_fit(&cam_launch[si], s->view_yaw, s->view_pitch, fit_pts,
			n, 260, 180);
		cam_launch_ok[si] = 1;
	}
	return &cam_launch[si];
}

/* the slot geometry of the two carousels (native px -> lo px, from the
 * mockups): x = 320 + step*o, size and centre-y interpolate centre ->
 * side by min(|o|,1) */
static void home_slot(float o, float *x, float *y, float *scale)
{
	float t = fabsf(o);
	float bw, bh, cy;

	if (t > 1)
		t = 1;
	bw = 336 + (250 - 336) * t;
	bh = 202 + (132 - 202) * t;
	cy = 249 + (240 - 249) * t;
	*x = (320.0f + 340.0f * o) * 0.5f;
	*y = cy * 0.5f;
	*scale = bw / 336.0f < bh / 202.0f ? bw / 336.0f : bh / 202.0f;
}

static void game_slot(float o, float *x, float *y, float *scale)
{
	float t = fabsf(o);
	float bw, bh, cy;

	if (t > 1)
		t = 1;
	bw = 266 + (168 - 266) * t;
	bh = 198 + (125 - 198) * t;
	cy = 247 + (240 - 247) * t;
	*x = (320.0f + 261.0f * o) * 0.5f;
	*y = cy * 0.5f;
	*scale = bw / 266.0f < bh / 198.0f ? bw / 266.0f : bh / 198.0f;
}

/* the floating of the centred item; the amplitude eases 0 -> 1
 * over 0.3 s once |o| < 0.05, drops to 0 at once when it leaves */
static void float_tick(double dt)
{
	float_T += (float)dt;
}

static int float_centred(float o)
{
	return fabsf(o) < 0.05f;
}

/* the tilt and the bob on top of an item's current y; the envelope may
 * be 0 (then this does nothing). The launch lift-off keeps the selected
 * cartridge floating while it leaves. */
static void float_bob(struct r3d_item *it, float o)
{
	float T = float_T;

	if (float_centred(o)) {
		it->tilt[0] = 3.0f * sinf(2.0f * (float)M_PI * T / 2.9f) *
			float_a;
		it->tilt[2] = 2.5f * sinf(2.0f * (float)M_PI * T / 3.7f +
					  0.8f) * float_a;
		it->tilt[1] = 4.0f * sinf(2.0f * (float)M_PI * T / 4.3f +
					  1.7f) * float_a;
		it->y += 1.5f * sinf(2.0f * (float)M_PI * T / 2.9f + 0.4f) *
			float_a;
	}
}

static void float_apply(struct r3d_item *it, float o, float y)
{
	it->y = y;
	float_bob(it, o);
}

static void item_init(struct r3d_item *it)
{
	memset(it, 0, sizeof(*it));
}
/* ------------------------------------------------------------ the frame */

/* the presented rows are the union of this and the previous frame's;
 * the hidden page is two frames old. The dirty lo rows are the
 * union of the items' bbox rows THIS and LAST frame (a moving
 * item would otherwise smear its old rows); force_next_full makes the
 * frame after a full-screen effect (CRT, black) full. */
static int prev_dy0 = 0, prev_dy1 = 240;
static int full_dirty;		/* X7FE_FULLDIRTY (test builds): every frame
				   full, to diff against the dirty-row
				   logic and prove nothing is clipped */
static int crt_begun;		/* gfx_crt_begin() ran for this effect */
static int ram_pending;		/* /run/x7-ram.state said "pending" */
static int black_done;		/* the black frame is up: launch now */

/* the UI-change flags of the previous frame, for the full-row rule */
static int pv_state = -1, pv_sel = -1, pv_selg = -1, pv_panel = -1;
static int pv_repair = -1, pv_toast = -1, pv_st = -1, pv_gt = -1;
static int pv_minute = -1, pv_textvis = -1, pv_cap = -1;
static int pv_uiseq = -1, pv_kbdseq = -1;
static int pv_badge = -1;

/* the launch timeline (s) */
#define L_TXT		0.35f	/* the cartridges slide/lift out */
#define L_RISE0		0.15f	/* the console starts rising */
#define L_RISE		0.45f
/* the media drop (DROP_CM, 90 cm) takes 0.45 s and ends exactly when the
 * steps start at L_STEPS0 (0.65), or the pose would jump when the steps
 * take over */
#define L_DROP0		0.20f	/* the media starts dropping */
#define L_DROP		0.45f
#define L_STEPS0	0.65f	/* the system's steps start */
#define L_HOLD		0.25f
#define L_CRT		0.40f

/* the return timeline (s) */
#define R_CRT		0.30f	/* the CRT turns on */
#define R_RISE		0.40f	/* the media rises, the console slides */
#define R_CAR		0.40f	/* the carousel comes back */

/* the offsets that take an item fully off the screen (lo px, 400 native):
 * every slide off/on uses them (an item must be fully outside 0..240 lo,
 * checked by its bbox, before it is dropped) */
#define OUT_Y		(-200.0f)	/* above the top */
#define OUT_X		200.0f	/* sideways and below the bottom */

/* the current system's step time (s), 1 when it has no model */
static float stage_total(void)
{
	struct x7_system *s = games_model(cur_sys);

	return s ? s->total : 1.0f;
}

/* at most one label is loaded per frame (SD-card I/O): the visible game
 * (|o| < 1.75) nearest the centre that is not cached yet. Runs before the
 * items are built, so the label shows up in the same frame; no full
 * redraw is forced - the carousel items are on screen in every frame
 * label_tick runs in, so their rows are dirty anyway.
 *
 * The stage states load the selected game's label first, because the
 * stage shows that one label and not the carousel's: on the return the
 * media card is up while the carousel is still away (and running the
 * game freed the cache), and on the launch the same card is up while
 * the console rises. A label that is missing is marked as missing as
 * usual, so it is loaded at most once per game.
 *
 * The carousel loop only runs while the carousel is up: the home page
 * has none, and the way out needs no loading. On the way in the
 * carousel has not slid in yet (it does at L_TXT), so loading before
 * that preloads it; on the launch the carousel is up and leaving, so
 * loading stops at L_TXT. On the return the carousel comes back once
 * the console has left (the moment build_stage() draws it again), and
 * the loading resumes then. */
static void label_tick(void)
{
	float best = 1.75f;
	float t = (float)trans_t;
	int i, pick = -1;

	if (state == ST_HOME || state == ST_TO_HOME ||
	    state == ST_SEARCH || !cur_ngames)
		return;
	if (state == ST_RETURN &&
	    t < R_CRT + stage_total() + 0.1f + R_RISE) {
		/* the stage card shows the selected game's label, and
		 * the cache was freed when the game ran */
		if (games_label_state(cur_sys, sel_game) == 0)
			games_label_load(cur_sys, sel_game);
		return;
	}
	if (state == ST_LAUNCH &&
	    games_label_state(cur_sys, sel_game) == 0) {
		/* the stage card shows the selected game's label */
		games_label_load(cur_sys, sel_game);
		return;
	}
	if ((state == ST_TO_GAME || state == ST_LAUNCH) && t >= L_TXT)
		return;
	for (i = 0; i < cur_ngames; i++) {
		float o = fabsf((float)i - gscroll);

		if (o < best && games_label_state(cur_sys, i) == 0) {
			best = o;
			pick = i;
		}
	}
	if (pick >= 0)
		games_label_load(cur_sys, pick);
}

/* the scene builders and the UI, defined below */
static int build_home(struct r3d_item *items, int cap);
static int build_game(struct r3d_item *items, int cap);
static int build_home_off(struct r3d_item *items, int cap, float t);
static int build_game_off(struct r3d_item *items, int cap, float t);
static int build_game_out(struct r3d_item *items, int cap, float t);
static int build_home_off2(struct r3d_item *items, int cap, float t);
static int build_stage(struct r3d_item *items, int cap, float t, int *crt);
static float crt_frac(float t, int st);
static void draw_ui(int textvis);

static void draw_frame(double dt)
{
	struct r3d_item items[12];
	int nit = 0, i, y;
	int dy0 = 240, dy1 = 0, hy0, hy1, py0, py1;
	int textvis, full, crt = 0, force_full = 0;
	float t = (float)trans_t;

	if (dt > 0.1)
		dt = 0.1;	/* a late frame must not jump the transitions
				  ; the loops also resync the
				   clock after a game or a repair */
	trans_t += dt;
	t = (float)trans_t;
	float_tick(dt);
	status_tick();
	{
		struct timespec ts;
		struct tm tm;

		clock_gettime(CLOCK_REALTIME, &ts);
		localtime_r(&ts.tv_sec, &tm);
		minute = tm.tm_min;
	}

	/* the smooth scrolling and the floating envelope */
	{
		float d = scroll_target - scroll;

		if (fabsf(d) < 0.002f)
			scroll = scroll_target;
		else
			scroll += d * (1.0f - expf(-(float)dt / 0.07f));
		d = gscroll_target - gscroll;
		if (fabsf(d) < 0.002f)
			gscroll = gscroll_target;
		else
			gscroll += d * (1.0f - expf(-(float)dt / 0.07f));
	}
	{
		int gamepage = state == ST_GAME || state == ST_TO_GAME ||
			(state == ST_LAUNCH && t < 0.35f);
		float o = gamepage ?
			(float)(sel_game - gscroll) :
			(float)(sel_sys - scroll);
		/* the floating only runs on the resting pages, and during
		 * the launch lift-off (the first 0.35 s, while the game
		 * carousel is still on screen): the other transitions must
		 * move the items cleanly into place */
		int centred = (state == ST_HOME || state == ST_GAME ||
			      (state == ST_LAUNCH && t < 0.35f)) &&
			fabsf(o) < 0.05f;

		if (centred) {
			float_a += (float)dt / 0.3f;
			if (float_a > 1.0f)
				float_a = 1.0f;
		} else {
			float_a = 0;
		}
	}

	/* is the page text on screen? (it decides the full-row rule and
	 * what draw_ui() shows) */
	switch (state) {
	case ST_HOME:
		textvis = 1;
		break;
	case ST_TO_GAME:
		textvis = t >= 0.75f;
		break;
	case ST_GAME:
		textvis = 1;
		break;
	case ST_TO_HOME:
		textvis = t >= 0.65f;
		break;
	case ST_SEARCH:
		textvis = 1;
		break;
	default:
		textvis = 0;
		break;
	}

	/* the whole UI changed: every row is dirty. The static pages
	 * (the Search page and the panels) bump ui_seq / kbd_seq on
	 * every change they act on, so watching the counters catches
	 * them without the page listing every piece of its state */
	full = state != pv_state || sel_sys != pv_sel ||
	       sel_game != pv_selg || panel != pv_panel ||
	       ui_seq != pv_uiseq || kbd_seq() != pv_kbdseq ||
	       repair_open != pv_repair ||
	       (toast[0] && now_ms() < toast_until) != pv_toast ||
	       /* the letter badge comes and goes like the toast: its
		first and last frame must be full */
	       (letter_badge && now_ms() < badge_until) != pv_badge ||
	       (int)scroll_target != pv_st || (int)gscroll_target != pv_gt ||
	       minute != pv_minute || textvis != pv_textvis ||
	       cap_pct != pv_cap;
	pv_state = state; pv_sel = sel_sys; pv_selg = sel_game;
	pv_panel = panel; pv_repair = repair_open;
	pv_uiseq = ui_seq; pv_kbdseq = kbd_seq();
	pv_toast = toast[0] && now_ms() < toast_until;
	pv_badge = letter_badge && now_ms() < badge_until;
	pv_st = (int)scroll_target; pv_gt = (int)gscroll_target;
	pv_minute = minute; pv_textvis = textvis; pv_cap = cap_pct;

	/* ------------------------------------------------ the black phase */
	if (state == ST_LAUNCH &&
	    t >= L_STEPS0 + L_HOLD + stage_total() + L_CRT) {
		/* the first black frame (with the "Preparing memory" line
		 * when /run/x7-ram.state says pending) goes to BOTH pages,
		 * so it stays up while x7-launch waits for the memory by
		 * itself; then the game starts at once (no 2 s hold) */
		if (!black_done) {
			gfx_set_clip(0, 0, 640, 480);
			gfx_fill(0, 0, 640, 480, C_BLACK);
			if (ram_pending)
				gfx_text_center(320, 231, 16, C_LGREY,
					"Preparing memory, the game starts in a few seconds...");
			fb_present(gfx_hi[0], 0, 480);
			fb_present(gfx_hi[0], 0, 480);
			prev_hy0 = 0;
			prev_hy1 = 480;
			black_done = 1;
			force_next_full = 1;
#ifdef X7_HEADLESS
			/* the black frame is up for exactly one iteration: the
			   script cannot time an s<name> token to it (the token
			   runs before draw_frame, the launch fires in the same
			   iteration as the black draw), so the test build
			   captures it here - deterministically */
			script_snapshot("black");
#endif
		}
		return;
	}

	label_tick();

	/* -------------------------------------------- build the 3D items */
	switch (state) {
	case ST_HOME:
		nit = build_home(items, 12);
		break;
	case ST_GAME:
		nit = build_game(items, 12);
		break;
	case ST_TO_GAME:
		/* the consoles slide down (centre first, sides 0.05 later),
		 * then the cartridges come down into their slots */
		nit = build_home_off(items, 12, t);
		if (t >= 0.35f)
			nit += build_game_off(items + nit, 12 - nit, t);
		break;
	case ST_TO_HOME: {
		int n1 = build_game_out(items, 12, t);

		nit = n1 + build_home_off2(items + n1, 12 - n1, t);
		break;
	}
	case ST_LAUNCH:
	case ST_RETURN:
		nit = build_stage(items, 12, t, &crt);
		if (crt)
			force_full = 1;
		break;
	case ST_SEARCH:
		/* the page is flat: no 3D items, the white page and the
		 * UI are all there is */
		break;
	}

	/* the dirty lo rows: the items' bbox rows (+1 margin) THIS frame
	 * unioned with LAST frame's (otherwise a moving item
	 * smears), or all rows when the UI changed or a full-screen
	 * effect just ran */
	{
		int idy0 = 240, idy1 = 0;

		for (i = 0; i < nit; i++) {
			int b0 = items[i].bbox[1] - 1,
			    b1 = items[i].bbox[3] + 1;

			if (b0 < 0)
				b0 = 0;
			if (b1 > 240)
				b1 = 240;
			if (b1 > b0) {
				if (b0 < idy0)
					idy0 = b0;
				if (b1 > idy1)
					idy1 = b1;
			}
		}
		/* the stage (launch/return): the lid or door swings outside
		 * the body box r3d_bbox() estimates, so its rows would be
		 * clipped by the scissor; the stage is the only thing on
		 * screen then, so dirty every row */
		if (full || force_full || force_next_full || full_dirty ||
		    state == ST_LAUNCH || state == ST_RETURN) {
			dy0 = 0;
			dy1 = 240;
		} else {
			dy0 = idy0 < prev_dy0 ? idy0 : prev_dy0;
			dy1 = idy1 > prev_dy1 ? idy1 : prev_dy1;
		}
		prev_dy0 = idy0;
		prev_dy1 = idy1;
		force_next_full = 0;
	}

	/* once the CRT effect has its copy, it overwrites every pixel from
	 * that copy: the stage need not be drawn underneath */
	if (!(crt && crt_begun)) {
		/* 1. clear the dirty lo rows, 2. draw the items (scissor) */
		for (y = dy0; y < dy1; y++) {
			memset(&gfx_lo[y][0], 0xff, 320 * sizeof(uint16_t));
			memset(&gfx_zb[y][0], 0, 320 * sizeof(float));
		}
		for (i = 0; i < nit; i++)
			r3d_draw(&items[i], dy0, dy1);
		/* 3. double the rows into hi */
		gfx_double_rows(dy0, dy1);
		/* 4. the UI, clipped to the matching hi rows */
		gfx_set_clip(0, 2 * dy0, 640, 2 * dy1);
		draw_ui(textvis);
		gfx_set_clip(0, 0, 640, 480);
	}
	/* the CRT effect runs on the whole frame (the copy is made once,
	 * at the effect's first frame, when hi is complete) */
	if (crt) {
		if (!crt_begun) {
			gfx_crt_begin();
			crt_begun = 1;
		}
		gfx_crt(crt_frac(t, state), state == ST_LAUNCH);
		force_full = 1;
		/* gfx_crt() writes its output into gfx_hi, which is mostly
		 * black outside the item rows: the frames after the effect
		 * must redraw and present in full, or the white background,
		 * header and footer outside the dirty rows stay black */
		force_next_full = 1;
		prev_hy0 = 0;
		prev_hy1 = 480;
	}

	/* 5. present the union of this and the previous frame's rows */
	hy0 = 2 * dy0;
	hy1 = 2 * dy1;
	if (hy0 < hy1) {
		py0 = hy0 < prev_hy0 ? hy0 : prev_hy0;
		py1 = hy1 > prev_hy1 ? hy1 : prev_hy1;
	} else {
		py0 = prev_hy0;
		py1 = prev_hy1;
	}
	if (force_full) {
		py0 = 0;
		py1 = 480;
	}
	fb_present(gfx_hi[0], py0, py1);
	if (!crt) {
		/* on a CRT frame prev_hy0/prev_hy1 stay 0/480 (set above),
		 * so the presents after the effect cover both pages */
		prev_hy0 = hy0;
		prev_hy1 = hy1;
	}
}
/* --------------------------------------------------- the scene builders */

/* Every build_* function calls r3d_bbox() per item: the bbox rows drive
 * the dirty-row union. */

/* the Home carousel: the consoles, closed, no label picture */
static int build_home(struct r3d_item *items, int cap)
{
	int nit = 0, i, n = games_nshown();

	for (i = 0; i < n && nit < cap; i++) {
		float o = (float)i - scroll, x, y, scale;
		struct x7_system *s;
		struct r3d_item *it;

		if (fabsf(o) >= 1.75f)
			continue;	/* off the carousel: do not load it */
		s = games_model(i);
		if (!s)
			continue;
		it = &items[nit++];
		item_init(it);
		it->mesh = &s->console;
		it->cam = home_cam(i);
		home_slot(o, &x, &y, &scale);
		it->x = x;
		it->y = y;
		it->scale = scale;
		float_apply(it, o, y);
		r3d_bbox(it);
	}
	return nit;
}

/* the Game carousel: the system's media, every game the same model with
 * its label picture (the built-in sunset when it is not cached yet) */
static int build_game(struct r3d_item *items, int cap)
{
	struct x7_system *s = games_model(cur_sys);
	int nit = 0, i;

	if (!s || cur_ngames <= 0)
		return 0;
	for (i = 0; i < cur_ngames && nit < cap; i++) {
		float o = (float)i - gscroll, x, y, scale;
		struct r3d_item *it;
		int tw, th;

		if (fabsf(o) >= 1.75f)
			continue;
		it = &items[nit++];
		item_init(it);
		it->mesh = &s->media;
		it->cam = game_cam(cur_sys);
		game_slot(o, &x, &y, &scale);
		it->x = x;
		it->y = y;
		it->scale = scale;
		it->tex = games_label(cur_sys, i, &tw, &th);
		if (!it->tex)
			it->tex = r3d_default_label(&tw, &th);
		it->tw = tw;
		it->th = th;
		float_apply(it, o, y);
		r3d_bbox(it);
	}
	return nit;
}

/* Home -> Game: the consoles slide DOWN off the screen, the
 * centre one first, the sides 0.05 s later per unit of |o|; y += 200 lo px
 * (400 native) with ease-in over 0.35 s. An item that has finished is
 * off the screen and is not drawn. */
static int build_home_off(struct r3d_item *items, int cap, float t)
{
	int nit = 0, i, n = games_nshown();

	for (i = 0; i < n && nit < cap; i++) {
		float o = (float)i - scroll, x, y, scale, p, yoff;
		struct x7_system *s;
		struct r3d_item *it;

		if (fabsf(o) >= 1.75f)
			continue;	/* off the carousel: do not load it */
		s = games_model(i);
		if (!s)
			continue;
		p = clamp01((t - 0.05f * fminf(fabsf(o), 1.0f)) / 0.35f);
		if (p >= 1.0f)
			continue;
		yoff = 200.0f * ease_in(p);
		it = &items[nit++];
		item_init(it);
		it->mesh = &s->console;
		it->cam = home_cam(i);
		home_slot(o, &x, &y, &scale);
		it->x = x;
		it->y = y + yoff;
		it->scale = scale;
		r3d_bbox(it);
	}
	return nit;
}

/* Home -> Game: then the cartridges come down from above into
 * their slots: y starts at -200 lo px (400 native, fully above the top
 * edge at the start) and eases out to the slot over 0.35 s,
 * starting at t = 0.35. */
static int build_game_off(struct r3d_item *items, int cap, float t)
{
	struct x7_system *s = games_model(cur_sys);
	int nit = 0, i;

	if (!s || cur_ngames <= 0)
		return 0;
	for (i = 0; i < cur_ngames && nit < cap; i++) {
		float o = (float)i - gscroll, x, y, scale, p, yoff;
		struct r3d_item *it;

		if (fabsf(o) >= 1.75f)
			continue;
		p = clamp01((t - 0.35f) / 0.35f);
		yoff = -200.0f * (1.0f - ease_out(p));
		it = &items[nit++];
		item_init(it);
		it->mesh = &s->media;
		it->cam = game_cam(cur_sys);
		game_slot(o, &x, &y, &scale);
		it->x = x;
		it->y = y + yoff;
		it->scale = scale;
		it->tex = games_label(cur_sys, i, &it->tw, &it->th);
		if (!it->tex)
			it->tex = r3d_default_label(&it->tw, &it->th);
		r3d_bbox(it);
	}
	return nit;
}
/* Game -> Home: the cartridges go up and out, ease-in over
 * 0.3 s (y -= 200 lo px, 400 native: fully above the top edge). */
static int build_game_out(struct r3d_item *items, int cap, float t)
{
	struct x7_system *s = games_model(cur_sys);
	int nit = 0, i;

	if (!s || cur_ngames <= 0)
		return 0;
	for (i = 0; i < cur_ngames && nit < cap; i++) {
		float o = (float)i - gscroll, x, y, scale, yoff;
		struct r3d_item *it;

		if (fabsf(o) >= 1.75f)
			continue;
		yoff = -200.0f * ease_in(clamp01(t / 0.3f));
		if (yoff <= -200.0f)
			continue;	/* fully off the top */
		it = &items[nit++];
		item_init(it);
		it->mesh = &s->media;
		it->cam = game_cam(cur_sys);
		game_slot(o, &x, &y, &scale);
		it->x = x;
		it->y = y + yoff;
		it->scale = scale;
		it->tex = games_label(cur_sys, i, &it->tw, &it->th);
		if (!it->tex)
			it->tex = r3d_default_label(&it->tw, &it->th);
		r3d_bbox(it);
	}
	return nit;
}

/* Game -> Home: then the consoles rise back from below, the
 * sides first and the centre last (the Home -> Game delay mirrored),
 * ease-out over 0.35 s starting at t = 0.3. */
static int build_home_off2(struct r3d_item *items, int cap, float t)
{
	int nit = 0, i, n = games_nshown();

	for (i = 0; i < n && nit < cap; i++) {
		float o = (float)i - scroll, x, y, scale, p, yoff;
		struct x7_system *s;
		struct r3d_item *it;

		if (fabsf(o) >= 1.75f)
			continue;	/* off the carousel: do not load it */
		s = games_model(i);
		if (!s)
			continue;
		p = clamp01((t - 0.3f -
			     0.05f * (1.0f - fminf(fabsf(o), 1.0f))) /
			    0.35f);
		if (p <= 0.0f)
			continue;	/* still below the screen */
		yoff = 200.0f * (1.0f - ease_out(p));
		it = &items[nit++];
		item_init(it);
		it->mesh = &s->console;
		it->cam = home_cam(i);
		home_slot(o, &x, &y, &scale);
		it->x = x;
		it->y = y + yoff;
		it->scale = scale;
		r3d_bbox(it);
	}
	return nit;
}

/* the launch stage: the console rises from below, the media
 * drops onto it from DROP_CM up (console space), the system's steps run,
 * then the CRT turns off; on the return everything runs backwards and the
 * game carousel comes back. */
#define STAGE_X		160.0f	/* the stage's centre, lo px */
#define STAGE_Y		125.0f
/* the media's height above path[0], cm: the SAME on the launch drop and
 * the return rise. The rise must clear the TOP of the screen on its own,
 * also for a model with a tall stack (the fit scale drops to ~3.75 lo/cm
 * there), hence 90 cm. */
#define DROP_CM		90.0f
#define RISE_PX		200.0f	/* the console's rise/slide, lo px */

static int build_stage(struct r3d_item *items, int cap, float t, int *crt)
{
	struct x7_system *s = games_model(cur_sys);
	/* static: the items keep these pointers until r3d_draw(), which
	 * runs after build_stage() has returned */
	static struct x7_pose pose;
	static float open[8];
	int nit = 0, i, console_vis = 1, media_vis = 1;
	float step_t = 0, yoff = 0;

	memset(open, 0, sizeof(open));	/* the console starts closed */
	*crt = 0;
	if (!s)
		return 0;

	if (state == ST_LAUNCH) {
		/* 1. the game carousel leaves: the sides slide out (x +-200
		 * lo px, 400 native), the selected one lifts up
		 * (OUT_Y), ease-in over L_TXT s */
		float p = ease_in(clamp01(t / L_TXT));

		if (t < L_TXT) {
			for (i = 0; i < cur_ngames && nit < cap; i++) {
				float o = (float)i - gscroll, x, y, scale;
				struct r3d_item *it;

				if (fabsf(o) >= 1.75f)
					continue;
				game_slot(o, &x, &y, &scale);
				it = &items[nit++];
				item_init(it);
				it->mesh = &s->media;
				it->cam = game_cam(cur_sys);
				it->x = x;
				it->y = y;
				if (i == sel_game) {
					it->y += OUT_Y * p;
					float_bob(it, o);	/* keeps floating */
				} else {
					it->x += (o > 0 ? OUT_X : -OUT_X) *
						p;
				}
				it->scale = scale;
				it->tex = games_label(cur_sys, i, &it->tw,
						     &it->th);
				if (!it->tex)
					it->tex = r3d_default_label(&it->tw,
								   &it->th);
				r3d_bbox(it);
			}
		}
		/* 2. the console rises from below into the stage: +200 -> 0
		 * lo px, ease-out, 0.15..0.60 */
		if (t < L_RISE0) {
			yoff = RISE_PX;
		} else if (t < L_RISE0 + L_RISE) {
			yoff = RISE_PX *
				(1.0f - ease_out((t - L_RISE0) / L_RISE));
		}
		if (yoff >= RISE_PX)
			console_vis = 0;
		/* 3. the media drops from path[0] + DROP_CM to path[0],
		 * ease-out, 0.20..0.65 (it ends when the steps start);
		 * hidden before that */
		if (t < L_DROP0) {
			media_vis = 0;
		} else {
			x7s_state(s, 0, &pose, open);
			if (t < L_DROP0 + L_DROP)
				pose.pos[1] += DROP_CM *
					(1.0f - ease_out((t - L_DROP0) / L_DROP));
		}
		/* 4. the steps run from 0.65 over the system's total time */
		if (t >= L_STEPS0) {
			step_t = clamp01((t - L_STEPS0) / stage_total());
			x7s_state(s, step_t, &pose, open);
		}
		/* 6. the CRT turns off over the last 0.40 s */
		if (t >= L_STEPS0 + L_HOLD + stage_total())
			*crt = 1;
	} else {
		/* ST_RETURN, in order: */
		float t1 = R_CRT + stage_total();	/* the steps end */

		/* 1. the CRT turns on over 0.30 s on the stage with the
		 * media seated (steps t = 1) */
		if (t < R_CRT)
			*crt = 1;
		/* 2. the steps run backwards, 1 -> 0, over the total time */
		step_t = 1.0f - clamp01((t - R_CRT) / stage_total());
		x7s_state(s, step_t, &pose, open);
		/* 3. the media rises off the top on its own (ease-out,
		 * 0.40, DROP_CM clears the screen for every model)
		 * while the console slides down off the bottom (starts
		 * 0.1 later, ease-in, 0.40) */
		if (t >= t1) {
			pose.pos[1] += DROP_CM *
				ease_out(clamp01((t - t1) / R_RISE));
		}
		if (t >= t1 + 0.1f)
			yoff = RISE_PX * ease_in(clamp01((t - t1 - 0.1f) /
							 R_RISE));
		if (yoff >= RISE_PX)
			console_vis = 0;
		/* 4. the game carousel comes back: the selected cartridge
		 * drops from the top into the centre slot, the sides slide in
		 * from the sides (ease-out, 0.40), once the console is gone */
		if (t >= t1 + 0.1f + R_RISE && nit + 4 <= cap) {
			float p = ease_out(clamp01((t - t1 - 0.1f - R_RISE) /
						   R_CAR));

			for (i = 0; i < cur_ngames && nit < cap; i++) {
				float o = (float)i - gscroll, x, y, scale;
				struct r3d_item *it;

				if (fabsf(o) >= 1.75f)
					continue;
				game_slot(o, &x, &y, &scale);
				it = &items[nit++];
				item_init(it);
				it->mesh = &s->media;
				it->cam = game_cam(cur_sys);
				it->x = x;
				it->y = y;
				if (i == sel_game)
					it->y += OUT_Y * (1.0f - p);
				else
					it->x += (o > 0 ? OUT_X : -OUT_X) *
						(1.0f - p);
				it->scale = scale;
				it->tex = games_label(cur_sys, i, &it->tw,
						     &it->th);
				if (!it->tex)
					it->tex = r3d_default_label(&it->tw,
								   &it->th);
				r3d_bbox(it);
			}
			console_vis = 0;	/* the carousel takes the screen */
			media_vis = 0;
		}
	}

	if (console_vis && nit < cap) {
		struct r3d_item *it = &items[nit++];

		item_init(it);
		it->mesh = &s->console;
		it->cam = launch_cam(cur_sys);
		it->x = STAGE_X;
		it->y = STAGE_Y + yoff;
		it->scale = 1.0f;
		it->parts = s->part;
		it->open = open;
		it->nparts = s->nparts;
		r3d_bbox(it);
	}
	if (media_vis && nit < cap) {
		struct r3d_item *it = &items[nit++];

		item_init(it);
		it->mesh = &s->media;
		it->cam = launch_cam(cur_sys);
		it->x = STAGE_X;
		/* on the launch the media rides the rising console; on the
		 * return it rises off the top on its own */
		it->y = STAGE_Y + (state == ST_LAUNCH ? yoff : 0);
		it->scale = 1.0f;
		it->tex = games_label(cur_sys, sel_game, &it->tw, &it->th);
		if (!it->tex)
			it->tex = r3d_default_label(&it->tw, &it->th);
		it->pose = &pose;
		r3d_bbox(it);
		if (it->bbox[1] >= it->bbox[3] || it->bbox[0] >= it->bbox[2])
			nit--;	/* fully off the screen: nothing to draw */
	}
	return nit;
}
/* ------------------------------------------------ the CRT effect timing */

/* on the launch the CRT turns off over the last L_CRT seconds
 * of the stage; on the return it turns on over the first R_CRT seconds
 * (gfx_crt() reverses the phases itself when off == 0) */
static float crt_frac(float t, int st)
{
	if (st == ST_LAUNCH)
		return clamp01((t - (L_STEPS0 + L_HOLD + stage_total())) /
			      L_CRT);
	return clamp01(t / R_CRT);
}

/* ------------------------------------------------------------- the UI */

/* the whole UI of one frame, clipped by the caller to
 * the dirty hi rows */
static void draw_ui(int textvis)
{
	static const char *const home_letters[] = { "START", "X", "A" };
	static const char *const home_labels[] = { "SEARCH", "OPTIONS",
		"CONFIRM" };
	static const char *const game_letters[] = { "START", "X", "B",
		"A" };
	static const char *const game_labels[] = { "SEARCH", "OPTIONS",
		"BACK", "CONFIRM" };
	static const char *const opt_letters[] = { "B", "A" };
	static const char *const opt_labels[] = { "CLOSE", "SELECT" };
	static const char *const del_letters[] = { "B", "A" };
	static const char *const del_labels[] = { "CANCEL", "SELECT" };
	static const char *const kbd_letters[] = { "Y", "B", "START",
		"A" };
	static const char *const res_letters[] = { "B", "A" };
	static const char *const res_labels[] = { "KEYBOARD", "OPEN" };
	static const char *const ren_letters[] = { "SELECT", "Y", "B",
		"START", "A" };
	static const char *const ren_labels[] = { "CANCEL", "SPACE",
		"DELETE", "SAVE", "TYPE" };
	static const char *const rep_letters[] = { "B", "A" };
	static const char *const rep_labels[] = { "NOT NOW", "REPAIR" };
	const struct gsystem *s;
	char buf[160];
	const char *kbd_labels[4];

	draw_header();

	/* the stage: only the header stays, until the CRT effect wipes the
	 * whole screen (it works on the composed frame, header included) */
	if (state == ST_LAUNCH || state == ST_RETURN)
		return;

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
				gfx_text_center(320, 367, 20, C_BLACK, buf);
				if (s->ngames == 1)
					snprintf(buf, sizeof(buf), "1 Game");
				else
					snprintf(buf, sizeof(buf),
						 "%d Games", s->ngames);
				gfx_text_center(320, 393, 15, C_BLACK, buf);
			}
			draw_rings();
		} else if (cur_ngames > 0 && !panel) {
			gfx_text_fit(buf, sizeof(buf), 20, 600,
				     cur_games[sel_game].name);
			gfx_text_center(320, 367, 20, C_BLACK, buf);
			snprintf(buf, sizeof(buf), "%d/%d", sel_game + 1,
				 cur_ngames);
			gfx_text(10, 457, 12, C_BLACK, buf);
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
		if (search_ren)
			draw_hints(ren_letters, ren_labels, 5);
		else if (kbd_focus_on()) {
			/* B closes the page while the query is
			 * truly empty (not even spaces), deletes a
			 * character otherwise */
			kbd_labels[0] = "SPACE";
			kbd_labels[1] = srch_text[0] ? "DELETE" : "CLOSE";
			kbd_labels[2] = "RESULTS";
			kbd_labels[3] = "TYPE";
			draw_hints(kbd_letters, kbd_labels, 4);
		} else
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

	/* the toast: up for 4 s */
	if (toast[0] && now_ms() < toast_until)
		draw_toast();

	/* the letter badge: up for 0.7 s after an L2/R2 jump */
	if (state == ST_GAME && letter_badge && now_ms() < badge_until)
		draw_letter_badge();
}
/* ------------------------------------------------------ starting a game */

/* Is an emulator already running (started from the USB shell with
 * x7-launch, which execs it, so it shows under its own name)?
 * (x7-browser's game_running()) */
static int game_running(void)
{
#ifdef X7_HEADLESS
	return 0;	/* no games to find in a test build */
#else
	DIR *d = opendir("/proc");
	struct dirent *e;
	int found = 0;

	if (!d)
		return 0;
	while (!found && (e = readdir(d))) {
		char path[288], comm[32];
		ssize_t r;
		int fd;

		if (e->d_name[0] < '0' || e->d_name[0] > '9')
			continue;
		snprintf(path, sizeof(path), "/proc/%s/comm", e->d_name);
		fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			continue;
		r = read(fd, comm, sizeof(comm) - 1);
		close(fd);
		if (r <= 0)
			continue;
		comm[r] = 0;
		comm[strcspn(comm, "\n")] = 0;
		found = !strcmp(comm, "retroarch") ||
			!strcmp(comm, "pcsx4all");
	}
	closedir(d);
	return found;
#endif
}

/* remember the selection: system=<folder>, game=<file
 * name>, via a temp file + rename; errors are ignored */
static void write_state_file(void)
{
	const struct gsystem *s = games_get(cur_sys);
	const char *base;
	char path[600], tmp[620];
	FILE *f;

	if (!s || cur_ngames <= 0 || sel_game >= cur_ngames)
		return;
	base = strrchr(cur_games[sel_game].file, '/');
	base = base ? base + 1 : cur_games[sel_game].file;
	path_of(path, sizeof(path), STATE_FILE);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "we");
	if (!f)
		return;
	fprintf(f, "system=%s\ngame=%s\n", s->folder, base);
	fclose(f);
	rename(tmp, path);
}

/* does /run/x7-ram.state say "pending" (the AVP memory is on its way)?
 * x7-launch waits for it by itself; the black frame says so */
static void read_ram_state(void)
{
	char path[600], buf[32];
	FILE *f;

	ram_pending = 0;
	path_of(path, sizeof(path), RAM_STATE);
	f = fopen(path, "re");
	if (!f)
		return;
	if (fgets(buf, sizeof(buf), f)) {
		buf[strcspn(buf, "\r\n")] = 0;
		ram_pending = !strcmp(buf, "pending");
	}
	fclose(f);
}

/* copy at most n-1 chars and NUL-terminate (snprintf("%s") into a smaller
 * buffer would warn about the possible truncation) */
static void copy_str(char *dst, size_t n, const char *src)
{
	size_t m = strlen(src);

	if (m >= n)
		m = n - 1;
	memcpy(dst, src, m);
	dst[m] = 0;
}

/* remember what was launched last: at power-on the
 * user lands on Home with the remembered system selected, and the game
 * file name is remembered for when that system is opened */
static void read_state_file(void)
{
	char path[600], line[700];
	char folder[32], gname[128];
	FILE *f;
	int i, n, found = -1;

	folder[0] = gname[0] = 0;
	path_of(path, sizeof(path), STATE_FILE);
	f = fopen(path, "re");
	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!strncmp(line, "system=", 7))
			copy_str(folder, sizeof(folder), line + 7);
		else if (!strncmp(line, "game=", 5))
			copy_str(gname, sizeof(gname), line + 5);
	}
	fclose(f);
	if (!folder[0])
		return;
	n = games_nshown();
	for (i = 0; i < n; i++) {
		const struct gsystem *s = games_get(i);

		if (s && !strcmp(s->folder, folder)) {
			found = i;
			break;
		}
	}
	if (found < 0)
		return;
	sel_sys = found;
	scroll = scroll_target = (float)found;
	copy_str(remember_sys, sizeof(remember_sys), folder);
	copy_str(remember_game, sizeof(remember_game), gname);
}

/* the failure message of the last game, shown as a toast when the
 * return animation ends */
static char launch_msg[160];

/* read X7DATA: the systems and their game counts, the frontend's own
 * choices, the last selection, and whether saves would fail (only
 * after the repair question, if any) */
static void load_games(void)
{
	const char *warn;

	games_init();
	settings_init();
	read_state_file();
	warn = games_share_problem();
	if (warn)
		set_toast(warn);
}

/* A on a game: check the pad, remember the selection,
 * and start the launch animation */
static void start_game(void)
{
	if (cur_ngames <= 0 || sel_game >= cur_ngames)
		return;
	if (game_running()) {
		set_toast("A game is already running (started from the USB shell?)");
		return;
	}
	write_state_file();
	read_ram_state();
	launch_msg[0] = 0;
	state = ST_LAUNCH;
	trans_t = 0;
	black_done = 0;
	crt_begun = 0;
}

/* the game runs now (the black frame is up): free the memory the
 * emulators need, hand over the screen, wait for the game, and come
 * back */
static void run_game(void)
{
	const struct gsystem *s = games_get(cur_sys);
	/* the entry buffer is as wide as the stored keys can get
	 * (G_ENTRY_MAX): a long name must not cut the lookup short */
	char emu_name[32], game_path[600], msg[160], entry[G_ENTRY_MAX];
	const char *emu, *saved;
	pid_t pid;
	int status = 0;

	black_done = 0;
	/* the emulator to launch: the game's own choice, else the
	 * system's default, else the first installed one; a saved name
	 * that is not installed any more is ignored. The system default
	 * is looked up even when the entry cannot be read: the game's
	 * own choice then simply does not exist */
	emu = NULL;
	if (s && s->nemu) {
		int i;
		int have_entry =
			!games_entry(cur_sys, sel_game, entry,
				     sizeof(entry));

		saved = have_entry ?
			settings_get_own(s->folder, entry, "emulator") :
			NULL;
		if (!saved)
			saved = settings_get(s->folder, "*",
					    "emulator");
		if (saved)
			for (i = 0; i < s->nemu; i++)
				if (!strcmp(saved, s->emu[i]))
					emu = s->emu[i];
		if (!emu)
			emu = s->emu[0];
	}
	if (!emu) {
		/* cannot happen: a shown system always has an emulator */
		state = ST_GAME;
		trans_t = 0;
		return;
	}
	/* x7-browser checks right before the fork: a game started from the
	 * USB shell during the launch animation would make x7-launch refuse
	 * (exit 4); say so instead and stay on the Game page */
	if (game_running()) {
		set_toast("A game is already running (started from the USB shell?)");
		state = ST_GAME;
		trans_t = 0;
		force_next_full = 1;
		return;
	}
	/* copy what the fork needs before the memory goes */
	snprintf(emu_name, sizeof(emu_name), "%s", emu);
	snprintf(game_path, sizeof(game_path), "%s",
		 cur_games[sel_game].file);

	/* the emulators need nearly all of the ~114 MiB:
	 * free the other models, the other game lists, the gfx buffers,
	 * the label picture and the label cache, then give the freed
	 * memory back */
	games_models_free(cur_sys);
	games_lists_free(cur_sys);
	gfx_release();
	r3d_release();
	games_label_free();
#ifdef __GLIBC__
	malloc_trim(0);
#endif

#ifndef X7_HEADLESS
	fb_release();		/* keep KD_GRAPHICS, the mode and the black
				   frame on screen: the text
				   console must not flash up before the
				   emulator takes over */
	input_close();
	pad_poll(8);		/* the game samples the pad at 8 ms */
	pid = fork();
	if (pid == 0) {
		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGQUIT, SIG_DFL);
		/* not our flag-only handler: S90x7games and init stop the
		 * emulator with SIGTERM, which makes it write its saves */
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		execl(LAUNCH, LAUNCH, emu_name, game_path, (char *)NULL);
		_exit(127);
	}
	if (pid > 0) {
		int passed = 0;

		/* a request that came just before the fork */
		if (quit_sig) {
			kill(pid, SIGTERM);
			passed = 1;
		}
		while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
			/* asked to stop while the game runs: pass it on
			 * once, so the emulator saves and quits */
			if (quit_sig && !passed) {
				kill(pid, SIGTERM);
				passed = 1;
			}
		}
	}
	pad_poll(16);
	/* the emulator has just written its saves and its config: get
	 * them onto the card now, not at the next writeback ~30 s later
	 * (x7-browser) */
	sync();
	if (fb_open())
		to_browser();	/* no usable screen any more */
#else
	/* the test build: the game "ran" and went well */
	pid = 0;
	fprintf(stderr, "x7fe: t=%lld ms: launching %s on %s (headless)\n",
		vm_now, game_path, emu_name);
#endif

	msg[0] = 0;
	if (pid < 0)
		snprintf(msg, sizeof(msg), "Could not start the emulator.");
	else if (WIFSIGNALED(status))
		snprintf(msg, sizeof(msg),
			 "The emulator crashed (signal %d). Log: "
			 "/share/system/logs/last-game.log",
			 WTERMSIG(status));
	else if (WIFEXITED(status) && WEXITSTATUS(status))
		snprintf(msg, sizeof(msg),
			 "The emulator stopped with error %d. Log: "
			 "/share/system/logs/last-game.log",
			 WEXITSTATUS(status));
	else {
		/* the exFAT driver turns X7DATA read-only after an error,
		 * e.g. during the game: say so on the way back, as
		 * x7-browser did on every redraw */
		const char *warn = games_share_problem();

		if (warn)
			snprintf(msg, sizeof(msg), "%s", warn);
	}
	snprintf(launch_msg, sizeof(launch_msg), "%s", msg);

	/* back: the buffers (if they do not fit any more,
	 * the text list), the buttons, then the return animation */
	if (gfx_alloc())
		to_browser();
	input_open(1000);
	state = ST_RETURN;
	trans_t = 0;
	crt_begun = 0;
	force_next_full = 1;
	clock_reset = 1;	/* the game took time: the frame clock
				   resyncs */
}

/* the X7DATA repair, x7-browser's repair_prompt() */
static void run_repair(void)
{
	pid_t pid;
	int status = 0;

	repair_open = 0;
#ifndef X7_HEADLESS
	fb_close();
	/* let x7-datarepair print on the console as it goes */
	printf("\033[0m\033[2J\033[H\033[?7h");
	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGQUIT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		execl(DATA_REPAIR, DATA_REPAIR, (char *)NULL);
		_exit(127);
	}
	if (pid > 0)
		while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
			;
	printf("\nPress A to continue.\n");
	fflush(stdout);
	/* buttons pressed during the check are stale */
	input_open(1000);
	while (input_poll(-1) != K_A)
		;
#else
	/* the test build does not run the tool: pretend it went well */
	pid = 0;
#endif
	if (pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status) >= 2)
		set_toast("X7DATA still has problems: check the card on a PC.");
#ifndef X7_HEADLESS
	if (fb_open())
		to_browser();
#endif
	clock_reset = 1;	/* the repair took time */
}

/* ---------------------------------------------------------- the loop */

/* is something moving? the frame pacing: 60 fps while
 * sliding, 30 fps when only floating; the static pages
 * (Home, the Game page, the Search page) pace at 30 */
static int sliding(void)
{
	return (state != ST_HOME && state != ST_GAME &&
		state != ST_SEARCH) ||
		fabsf(scroll_target - scroll) > 0.002f ||
		fabsf(gscroll_target - gscroll) > 0.002f;
}

/* the transitions end: called after draw_frame() */
static void tick_state(void)
{
	if (state == ST_TO_GAME && trans_t >= 0.75) {
		state = ST_GAME;
		trans_t = 0;
	} else if (state == ST_TO_HOME && trans_t >= 0.65) {
		state = ST_HOME;
		trans_t = 0;
	} else if (state == ST_RETURN &&
		   trans_t >= R_CRT + stage_total() + 0.1 + R_RISE +
			   R_CAR) {
		state = ST_GAME;
		trans_t = 0;
		force_next_full = 1;	/* the stage frames dirtied every
					   row: the first game-page frame
					   must redraw in full */
		if (launch_msg[0]) {
			set_toast(launch_msg);
			launch_msg[0] = 0;
		}
	}
}

/* the letter a game jumps by: the first character of its display name
 * uppercased, or '#' for anything that is not an ASCII letter. The '#'
 * group comes first: by_game() in games.c sorts the names that do not
 * start with an ASCII letter before the A-Z ones, so the groups are
 * contiguous and ordered */
static char game_letter(int i)
{
	unsigned char c = (unsigned char)cur_games[i].name[0];

	return isalpha(c) ? (char)toupper(c) : '#';
}

/* ------------------------------------------------- the options panel */

/* the choice number (1..nemu) of an installed emulator's name, 0 when
 * the name is not among them (a saved name that is not installed any
 * more is ignored) */
static int emu_index(const struct gsystem *s, const char *name)
{
	int i;

	if (!name)
		return 0;
	for (i = 0; i < s->nemu; i++)
		if (!strcmp(name, s->emu[i]))
			return i + 1;
	return 0;
}

/* open the options panel: home = on the Home page for the selected
 * system, else on the Game page for the selected game. The emulator
 * row starts on the saved choice (the system's default on Home, the
 * game's own on the Game page), else on the first emulator / "System
 * default" */
static void open_opts(int home)
{
	const struct gsystem *s;
	char entry[288];
	const char *saved = NULL;
	int idx;

	s = games_get(home ? sel_sys : cur_sys);
	if (!s || (!home && (cur_ngames <= 0 || sel_game >= cur_ngames)))
		return;
	if (home)
		saved = settings_get(s->folder, "*", "emulator");
	else if (!games_entry(cur_sys, sel_game, entry, sizeof(entry)))
		saved = settings_get_own(s->folder, entry, "emulator");
	idx = emu_index(s, saved);
	panel_home = home;
	opts_sel = 0;
	del_sel = 0;
	emu_choice = idx ? idx : (home ? 1 : 0);
	if (!home)
		update_info_size();
	panel = 1;
	ui_seq++;
}

/* Left/Right on the Emulator row: cycle the choice and save it at
 * once - the system's default on Home, the game's own on the Game
 * page ("System default" removes the game's own line). On a refused
 * write the choice stays as it was and a toast says so */
static void emu_cycle(int right)
{
	const struct gsystem *s = games_get(panel_home ? sel_sys :
					   cur_sys);
	char entry[288];
	int next;

	if (!s)
		return;
	if (panel_home) {
		next = emu_choice + (right ? 1 : s->nemu - 1);
		if (next > s->nemu)
			next = 1;
		if (settings_set(s->folder, "*", "emulator",
				 s->emu[next - 1])) {
			set_toast("Could not save the setting.");
			return;
		}
		emu_choice = next;
	} else {
		/* 0..nemu: 0 is the "System default" choice */
		next = emu_choice + (right ? 1 : s->nemu);
		if (next > s->nemu)
			next = 0;
		if (games_entry(cur_sys, sel_game, entry, sizeof(entry)))
			return;
		if (settings_set(s->folder, entry, "emulator",
				 next ? s->emu[next - 1] : NULL)) {
			set_toast("Could not save the setting.");
			return;
		}
		emu_choice = next;
	}
	ui_seq++;
}

/* the Delete confirmation's Delete: remove the game for good, close
 * the panel, keep the selection on the game that took its place (or
 * the new last one). A system that ran out of games is not shown any
 * more and the shown indices move: the system is found again by its
 * folder, and Home comes up with the selection clamped */
static void do_delete(void)
{
	const struct gsystem *s;
	/* the name stays short: every message adds a fixed part to it
	 * and both msg and the toast hold 160 bytes */
	char folder[32], entry[288], name[120], msg[160];
	int rc, n, j, k;

	s = games_get(cur_sys);
	if (!s || cur_ngames <= 0 || sel_game >= cur_ngames) {
		panel = 0;
		ui_seq++;
		return;
	}
	/* the copy takes at most sizeof(name) - 1 chars: a game name runs
	 * to 127, and every message adds a fixed part to it (the longest,
	 * "Deleted " + name + " (gamelist.xml not updated)", comes to 156
	 * with the whole 119 chars, inside the 160 of msg and toast) */
	snprintf(name, sizeof(name), "%.119s", cur_games[sel_game].name);
	snprintf(folder, sizeof(folder), "%s", s->folder);
	if (games_entry(cur_sys, sel_game, entry, sizeof(entry))) {
		panel = 1;
		ui_seq++;
		return;
	}
	rc = games_delete(cur_sys, sel_game);
	if (rc == -2) {
		/* the files could not be removed: nothing changed */
		set_toast("Could not delete the game.");
		panel = 1;
		ui_seq++;
		return;
	}
	/* the game's own settings go with it, except when the removal
	 * was only partial (rc -3): some of its files may still be
	 * there. A damaged gamelist inside games_delete() still counts
	 * as deleted (rc -1) */
	if (rc != -3)
		settings_drop_entry(folder, entry);
	panel = 0;
	/* the shown indices moved (the system may be gone): find the
	 * system again by its folder */
	n = games_nshown();
	k = -1;
	for (j = 0; j < n; j++) {
		const struct gsystem *gs = games_get(j);

		if (gs && !strcmp(gs->folder, folder)) {
			k = j;
			break;
		}
	}
	if (k < 0) {
		/* the system ran out of games: Home comes up with the
		 * selection clamped to what is shown */
		if (sel_sys > n - 1)
			sel_sys = n > 0 ? n - 1 : 0;
		scroll_target = sel_sys;
		cur_games = NULL;
		cur_ngames = 0;
		state = ST_HOME;
		trans_t = 0;
		float_a = 0;
	} else {
		cur_sys = k;
		s = games_get(k);
		if (sel_game >= s->ngames)
			sel_game = s->ngames - 1;
		if (sel_game < 0)
			sel_game = 0;
		cur_ngames = 0;
		cur_games = games_list(k, &cur_ngames);
		gscroll = gscroll_target = (float)sel_game;
	}
	if (rc == -1)
		snprintf(msg, sizeof(msg),
			 "Deleted %s (gamelist.xml not updated)", name);
	else if (rc == -3)
		snprintf(msg, sizeof(msg),
			 "Could not delete everything of %s", name);
	else
		snprintf(msg, sizeof(msg), "Deleted %s", name);
	set_toast(msg);
	ui_seq++;
}

/* the options panel and the delete confirmation own the buttons:
 * Up/Down move, A chooses, B (or X) closes; the Emulator row cycles
 * with Left/Right */
static void panel_key(int k)
{
	const struct gsystem *s = games_get(panel_home ? sel_sys :
					   cur_sys);
	int nrows;

	if (panel == 2) {
		if (k == K_UP || k == K_DOWN) {
			del_sel = !del_sel;
			ui_seq++;
		} else if (k == K_A) {
			if (del_sel)
				do_delete();
			else {
				panel = 1;
				ui_seq++;
			}
		} else if (k == K_B || k == K_X) {
			panel = 1;	/* Cancel */
			ui_seq++;
		}
		return;
	}
	if (!s || (!panel_home && (cur_ngames <= 0 ||
				   sel_game >= cur_ngames))) {
		/* the page it was opened on is gone */
		panel = 0;
		ui_seq++;
		return;
	}
	nrows = opt_nrows(s);
	if (k == K_UP) {
		if (opts_sel > 0)
			opts_sel--;
		ui_seq++;
	} else if (k == K_DOWN) {
		if (opts_sel < nrows - 1)
			opts_sel++;
		ui_seq++;
	} else if (k == K_B || k == K_X) {
		panel = 0;
		ui_seq++;
	} else if ((k == K_LEFT || k == K_RIGHT) && s->nemu > 1 &&
		   opts_sel == 0) {
		emu_cycle(k == K_RIGHT);
	} else if (k == K_A) {
		/* the rows in the order draw_options() builds them:
		 * Emulator (when it is selectable), Rename, Search
		 * this system, Delete */
		int i = 0;

		if (s->nemu > 1)
			i++;
		if (!panel_home) {
			if (opts_sel == i) {
				panel = 0;
				open_rename();
				return;
			}
			i++;
		}
		if (opts_sel == i) {
			/* Search this system: the page the panel was
			 * opened on is where the Search goes back to */
			panel = 0;
			open_search_page(0,
					 panel_home ? sel_sys : cur_sys,
					 panel_home);
			return;
		}
		if (!panel_home && opts_sel == i + 1) {
			panel = 2;
			del_sel = 0;
			ui_seq++;
		}
	}
}

/* the Search / Rename page owns the buttons. The keyboard types
 * (START/DONE is DONE); on the Search page START/DONE moves the
 * focus to the results, the results navigate and open, B goes back
 * to the keyboard. B on a truly empty query (not even spaces - a
 * query of spaces only deletes its last one) or on an empty Rename
 * field closes the page, selection unchanged */
static void search_key(int k)
{
	if (search_ren) {
		if (k == K_SELECT || (k == K_B && !srch_text[0])) {
			search_free();
			state = ST_GAME;
			trans_t = 0;
			float_a = 0;
			ui_seq++;
		} else if (kbd_key(k, srch_text, sizeof(srch_text),
				   REN_LIMIT))
			rename_save();
		return;
	}
	if (kbd_focus_on()) {
		int ks = kbd_seq();

		if (k == K_B && !srch_text[0]) {
			close_search();
			return;
		}
		if (kbd_key(k, srch_text, sizeof(srch_text),
			   SRCH_LIMIT)) {
			/* DONE/START: the results, when there are any */
			if (res_n > 0) {
				kbd_focus(0);
				ui_seq++;
			}
		} else if (kbd_seq() != ks)
			search_run();	/* the query changed */
		return;
	}
	/* the results have the focus */
	if (k == K_UP) {
		if (res_sel > 0) {
			res_sel--;
			ui_seq++;
		} else {
			kbd_focus(1);
			ui_seq++;
		}
	} else if (k == K_DOWN) {
		if (res_sel < res_n - 1) {
			res_sel++;
			ui_seq++;
		}
	} else if (k == K_L2) {
		res_sel -= 5;
		if (res_sel < 0)
			res_sel = 0;
		ui_seq++;
	} else if (k == K_R2) {
		res_sel += 5;
		if (res_sel > res_n - 1)
			res_sel = res_n - 1;
		ui_seq++;
	} else if (k == K_A) {
		open_result();
	} else if (k == K_B || k == K_START) {
		kbd_focus(1);	/* back to the keyboard */
		ui_seq++;
	}
}

/* the buttons: ignored during the transitions,
 * the launch and the return */
static void handle_key(int k)
{
	int n = games_nshown();

	if (k < 0)
		return;

	/* the X7DATA repair panel owns the buttons */
	if (repair_open) {
		if (k == K_A)
			run_repair();
		else if (k == K_B)
			repair_open = 0;
		if (!repair_open)
			load_games();	/* now X7DATA may be read */
		return;
	}

	/* the options panel and the delete confirmation own the
	 * buttons */
	if (panel) {
		panel_key(k);
		return;
	}

	/* the Search / Rename page owns the buttons */
	if (state == ST_SEARCH) {
		search_key(k);
		return;
	}

	switch (state) {
	case ST_HOME:
		if (k == K_LEFT) {
			if (sel_sys > 0)
				sel_sys--;
			scroll_target = sel_sys;
		} else if (k == K_RIGHT) {
			if (sel_sys < n - 1)
				sel_sys++;
			scroll_target = sel_sys;
		} else if (k == K_L2) {
			/* 5 systems back, clamped to the first */
			sel_sys -= 5;
			if (sel_sys < 0)
				sel_sys = 0;
			scroll_target = sel_sys;
		} else if (k == K_R2) {
			/* 5 systems forward, clamped to the last */
			sel_sys += 5;
			if (sel_sys > n - 1)
				sel_sys = n - 1;
			scroll_target = sel_sys;
		} else if (k == K_A && n > 0)
			open_system(sel_sys);
		else if (k == K_X && n > 0)
			open_opts(1);
		else if (k == K_START && n > 0)
			open_search_page(1, 0, 1);
		break;
	case ST_GAME:
		/* the folder emptied since the count (card pulled, out of
		 * memory): only B, never an index into an empty list */
		if (cur_ngames <= 0 && k != K_B)
			break;
		if (k == K_LEFT) {
			if (sel_game > 0)
				sel_game--;
			gscroll_target = sel_game;
		} else if (k == K_RIGHT) {
			if (sel_game < cur_ngames - 1)
				sel_game++;
			gscroll_target = sel_game;
		} else if (k == K_UP) {
			sel_game -= 10;
			if (sel_game < 0)
				sel_game = 0;
			gscroll_target = sel_game;
		} else if (k == K_DOWN) {
			sel_game += 10;
			if (sel_game >= cur_ngames)
				sel_game = cur_ngames - 1;
			gscroll_target = sel_game;
		} else if (k == K_L2 || k == K_R2) {
			/* jump by first letter: R2 to the first game of
			 * the next group (or the last game), L2 to the
			 * first game of the current group, or of the
			 * previous one (or the first game) */
			char cur = game_letter(sel_game);
			int i;

			if (k == K_R2) {
				for (i = sel_game + 1; i < cur_ngames &&
				     game_letter(i) == cur; i++)
					;
				sel_game = i < cur_ngames ? i :
							  cur_ngames - 1;
			} else if (sel_game > 0 &&
				   game_letter(sel_game - 1) == cur) {
				for (i = sel_game - 1; i > 0 &&
				     game_letter(i - 1) == cur; i--)
					;
				sel_game = i;
			} else if (sel_game > 0) {
				for (i = sel_game - 1; i > 0 &&
				     game_letter(i - 1) ==
				     game_letter(i); i--)
					;
				sel_game = i;
			} else {
				sel_game = 0;
			}
			gscroll_target = sel_game;
			/* say which letter the jump landed on */
			letter_badge = game_letter(sel_game);
			badge_until = now_ms() + 700;
		} else if (k == K_X) {
			open_opts(0);
		} else if (k == K_START && cur_ngames > 0) {
			open_search_page(0, cur_sys, 0);
		} else if (k == K_B) {
			state = ST_TO_HOME;
			trans_t = 0;
			float_a = 0;
		} else if (k == K_A) {
			start_game();
		}
		break;
	default:
		break;	/* transitions, launch and return: ignored */
	}
}

#ifdef X7_HEADLESS
/* the script's s<name> token (input.c): the composed frame -> PPM */
void script_snapshot(const char *name)
{

	fb_snapshot(name);
}
#endif

/* ---------------------------------------------------------------- main */

int main(void)
{
	signal(SIGCHLD, SIG_DFL);
	signal(SIGPIPE, SIG_IGN);
	signal(SIGINT, SIG_IGN);
	signal(SIGQUIT, SIG_IGN);
	catch_term();

	/* no usable screen, or no models: the text list keeps the
	 * console usable */
	if (fb_open())
		to_browser();
	{
		char path[600];

		path_of(path, sizeof(path), MODELS_DIR);
		if (access(path, R_OK))
			to_browser();
	}
	if (gfx_alloc())
		to_browser();
	/* a white screen at once: the boot log would otherwise stay frozen
	 * on screen while the card is read and the pad comes up. The
	 * loading line goes up with it: reading the card and the lists
	 * takes a moment on a big set, and the screen must not look
	 * stuck */
	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, 0, 640, 480, C_WHITE);
	gfx_text_center(320, 232, 16, C_MGREY, "Loading games...");
	fb_present(gfx_hi[0], 0, 480);
#ifdef X7_HEADLESS
	/* the test harness checks this frame: the loading line is up
	 * before the card is read */
	script_snapshot("boot");
#endif
	input_open(3000);
	{
		char path[600];

		/* X7DATA was not closed cleanly: ask before reading it (as
		 * x7-browser does); the games are read once it is answered */
		path_of(path, sizeof(path), DIRTY_FILE);
		if (!access(path, F_OK))
			repair_open = 1;
		else
			load_games();
	}

#ifdef X7_HEADLESS
	/* the test build: the virtual clock advances 16 ms per
	 * loop iteration, input_poll() runs one script token per
	 * iteration, and the frame pacing mirrors the device */
	full_dirty = getenv("X7FE_FULLDIRTY") != NULL;
	{
		long long next_frame = 0, last_frame = 0,
			    next_report = 1000;
		struct timespec c0;
		int nframes = 0;

		clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c0);
		for (;;) {
			long long now, wait_ms;
			int k;

			vm_now += 16;
			now = vm_now;
			if (!next_frame) {
				next_frame = now;
				last_frame = now;
			}
			k = input_poll(0);
			handle_key(k);
			if (script_done())
				break;
			if (clock_reset) {
				/* a game or a repair took "time": the next
				 * frame starts fresh */
				clock_reset = 0;
				last_frame = next_frame = now;
			}
			wait_ms = next_frame - now;
			if (wait_ms <= 0) {
				draw_frame((double)(now - last_frame) /
					  1000.0);
				last_frame = now;
				next_frame = now + (sliding() ? 16 : 33);
				tick_state();
				if (state == ST_LAUNCH && black_done) {
					run_game();
					if (clock_reset) {
						clock_reset = 0;
						last_frame = next_frame =
							now;
					}
				}
				nframes++;
			}
			if (vm_now >= next_report) {
				struct timespec c1;
				double ms;

				clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c1);
				ms = (double)(c1.tv_sec - c0.tv_sec) *
				     1000.0 +
				     (double)(c1.tv_nsec - c0.tv_nsec) /
				     1e6;
				fprintf(stderr,
					"x7fe: t=%lld s: %d frames, "
					"%.2f ms CPU per frame\n",
					vm_now / 1000, nframes,
					nframes ? ms / nframes : 0.0);
				c0 = c1;
				nframes = 0;
				next_report += 1000;
			}
		}
	}
#else
	/* the main loop: 60 fps while something slides, 30 fps when only
	 * floating; the pad is read in between frames */
	{
		long long next_frame = 0, last_frame = 0;

		for (;;) {
			long long now, wait_ms;
			int k;

			if (quit_sig)
				break;
			now = now_ms();
			if (!next_frame) {
				next_frame = now;
				last_frame = now;
			}
			/* read the pad every iteration, even when the
			 * frame is late: a slow frame must
			 * not swallow the buttons */
			wait_ms = next_frame - now;
			k = input_poll(wait_ms > 0 ? (int)wait_ms : 0);
			handle_key(k);
			if (clock_reset) {
				/* a game or a repair took time: the next
				 * frame starts fresh */
				clock_reset = 0;
				now = now_ms();
				last_frame = next_frame = now;
				continue;
			}
			now = now_ms();
			wait_ms = next_frame - now;
			if (wait_ms <= 0) {
				draw_frame((double)(now - last_frame) /
					  1000.0);
				last_frame = now;
				next_frame = now + (sliding() ? 16 : 33);
				tick_state();
				if (state == ST_LAUNCH && black_done) {
					run_game();
					if (clock_reset) {
						clock_reset = 0;
						now = now_ms();
						last_frame = next_frame =
							now;
					}
				}
			}
		}
	}
#endif

	fb_close();
	return 0;
}
