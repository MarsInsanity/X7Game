// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * apps - the Apps tab, see apps.h.
 *
 * The entries are files, not a table here: adding an app is adding its
 * .app file (and its icon), never changing this code. The format is
 * docs/APPS.md's: Key=Value lines, Name and Exec required, Icon and Order
 * optional, unknown keys and bad lines skipped.
 *
 * Right to left (docs/RTL-PLAN.md 2.4): the grid's first tile is at the
 * top right (the columns mirrored; a tile is drawn centred on its place,
 * its icon not flipped), the title and the drawer mark at the right, the
 * sort word and its bars at the left; Left/Right are screen directions
 * (D1). The panels are symmetric; their text is at the right.
 */
/* rtl: mirrored */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "app.h"
#include "apps.h"
#include "bugrep.h"
#include "ease.h"
#include "games.h"
#include "gfx.h"
#include "i18n.h"
#include "icons.h"
#include "input.h"
#include "launch.h"
#include "lift.h"
#include "mirror.h"
#include "motion.h"
#include "ripple.h"
#include "security.h"
#include "sysconf.h"
#include "ui.h"

#define APPS_DIR	"/usr/share/x7game/apps"
#define LAUNCHER	"/usr/bin/x7-launch"
#define APPS_MAX	32
#define FILE_MAX	4096	/* a .app is a few lines */
#define ORDER_NONE	1000
#define APP_MAX_ARGS	8	/* as many as launch.c passes on */
#define RESET_MS	30000	/* the RetroArch reset: a few file moves */

struct app {
	char name[48];
	char icon[24];
	char exec[96];
	char file[256];		/* the .app's own name (a tie-break) */
	int order;
};

static struct app apps[APPS_MAX];
static int napps;
static int by_name;		/* the sort: by name, else by Order */

/* the visible apps: the grid walks these positions - a position is an
 * apps[] index - rebuilt by apps_vis_changed() when child mode's rules or
 * the list change */
static int vis[APPS_MAX];
static int nvis;

/* ------------------------------------------------------------ the files */

static char *trim(char *s)
{
	char *e;

	while (*s == ' ' || *s == '\t' || *s == '\r')
		s++;
	e = s + strlen(s);
	while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' ||
			 e[-1] == '\n'))
		*--e = 0;
	return s;
}

/* the value into dst without cutting a UTF-8 character in half; 1 when
 * it was cut */
static int copy_value(char *dst, size_t n, const char *v)
{
	size_t m = 0;

	while (v[m]) {
		unsigned char c = (unsigned char)v[m];
		size_t k = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 :
			   c >= 0xC0 ? 2 : 1;

		if (m + k > n - 1)
			break;
		m += k;
	}
	memcpy(dst, v, m);
	dst[m] = 0;
	return v[m] != 0;
}

/* one .app file; 0 when it has a Name and an Exec */
static int read_app(const char *path, const char *file, struct app *a)
{
	char buf[FILE_MAX + 1], *line, *save;
	struct stat sb;
	FILE *f;
	size_t n;

	memset(a, 0, sizeof(*a));
	a->order = ORDER_NONE;
	if (stat(path, &sb) || !S_ISREG(sb.st_mode) || sb.st_size > FILE_MAX)
		return -1;
	f = fopen(path, "re");
	if (!f)
		return -1;
	n = fread(buf, 1, FILE_MAX, f);
	fclose(f);
	buf[n] = 0;
	for (line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char *k = trim(line), *v, *eq;

		if (!*k || *k == '#')
			continue;
		eq = strchr(k, '=');
		if (!eq)
			continue;	/* not a Key=Value line */
		*eq = 0;
		k = trim(k);
		v = trim(eq + 1);
		if (!strcmp(k, "Name")) {
			copy_value(a->name, sizeof(a->name), v);
		} else if (!strcmp(k, "Icon")) {
			copy_value(a->icon, sizeof(a->icon), v);
		} else if (!strcmp(k, "Exec")) {
			/* cut arguments would start something else: such
			 * a file is left out, and says so */
			if (copy_value(a->exec, sizeof(a->exec), v)) {
				fprintf(stderr, "x7-frontend: %s: Exec is too "
					"long, the app is left out\n", file);
				a->exec[0] = 0;
				break;
			}
		} else if (!strcmp(k, "Order")) {
			char *end;
			long o = strtol(v, &end, 10);

			a->order = *v && !*end && o > 0 && o < 1000000 ?
				   (int)o : ORDER_NONE;
		}
	}
	snprintf(a->file, sizeof(a->file), "%s", file);
	{
		/* more arguments than the launch passes: left out, and said */
		int nargs = 0;
		const char *s = a->exec;

		while (*s) {
			while (*s == ' ' || *s == '\t')
				s++;
			if (!*s)
				break;
			nargs++;
			while (*s && *s != ' ' && *s != '\t')
				s++;
		}
		if (nargs > APP_MAX_ARGS) {
			fprintf(stderr, "x7-frontend: %s: more than %d "
				"arguments in Exec, the app is left out\n",
				file, APP_MAX_ARGS);
			return -1;
		}
	}
	return a->name[0] && a->exec[0] ? 0 : -1;
}

static int cmp_order(const void *x, const void *y)
{
	const struct app *a = x, *b = y;
	int c;

	if (a->order != b->order)
		return a->order < b->order ? -1 : 1;
	c = strcasecmp(a->name, b->name);
	return c ? c : strcmp(a->file, b->file);
}

static int cmp_name(const void *x, const void *y)
{
	const struct app *a = x, *b = y;
	int c = strcasecmp(a->name, b->name);

	return c ? c : cmp_order(x, y);
}

void apps_resort(void)
{
	by_name = !strcmp(sysconf_get(SC_APPS_SORT, "order"), "alpha");
	qsort(apps, (size_t)napps, sizeof(apps[0]),
	      by_name ? cmp_name : cmp_order);
#ifdef X7_HEADLESS
	{
		/* the test build says the order */
		int i;

		fprintf(stderr, "x7fe: apps (%s):", by_name ? "alpha" :
			"order");
		for (i = 0; i < napps; i++)
			fprintf(stderr, "%s%s", i ? "|" : " ", apps[i].name);
		fprintf(stderr, "\n");
	}
#endif
	apps_vis_changed();
}

static int focus, panel_on, confirm_on, psel;
static float scr, target;

void apps_init(void)
{
	char dir[600], path[900];
	struct dirent *de;
	DIR *d;

	napps = 0;
	path_of(dir, sizeof(dir), APPS_DIR);
	d = opendir(dir);
	if (d) {
		while ((de = readdir(d)) && napps < APPS_MAX) {
			size_t l = strlen(de->d_name);

			if (l < 5 || strcmp(de->d_name + l - 4, ".app"))
				continue;
			snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
			if (!read_app(path, de->d_name, &apps[napps]))
				napps++;
		}
		closedir(d);
	}
	apps_resort();
	if (focus >= napps)
		focus = napps ? napps - 1 : 0;
}

int apps_count(void)
{
	return napps;
}

/* the app's own name in "--app <id>" (the options it offers go by it) */
static const char *app_id(const struct app *a, char *dst, size_t n)
{
	dst[0] = 0;
	if (!strncmp(a->exec, "--app ", 6))
		sscanf(a->exec + 6, "%31s", dst);
	(void)n;
	return dst;
}

/* the id the app is started with, as child mode's rules know it: the
 * "--app <id>" token, else the .app file's name without its extension */
static void app_id_full(const struct app *a, char *dst, size_t n)
{
	char id[33];
	size_t l;

	app_id(a, id, sizeof(id));
	if (!id[0]) {
		l = strlen(a->file);
		if (l > 4 && !strcmp(a->file + l - 4, ".app"))
			l -= 4;
		if (l >= sizeof(id))
			l = sizeof(id) - 1;
		memcpy(id, a->file, l);
		id[l] = 0;
	}
	snprintf(dst, n, "%s", id);
}

/* the visible position of an apps[] index, -1 when it is hidden */
static int vis_of(int i)
{
	int v;

	for (v = 0; v < nvis; v++)
		if (vis[v] == i)
			return v;
	return -1;
}

/* the focus sits on a visible app: when the rules hide it, the nearest
 * visible app takes it */
static void focus_fix(void)
{
	int i, v = vis_of(focus);

	if (v >= 0)
		return;
	if (!nvis) {
		focus = 0;
		return;
	}
	v = 0;
	for (i = 1; i < nvis; i++)
		if (abs(vis[i] - focus) < abs(vis[v] - focus))
			v = i;
	focus = vis[v];
}

void apps_vis_changed(void)
{
	int i;

	nvis = 0;
	for (i = 0; i < napps; i++) {
		char id[36];

		app_id_full(&apps[i], id, sizeof(id));
		if (sec_app_visible(id))
			vis[nvis++] = i;
	}
	focus_fix();
}

/* the app at full-list index i (0..apps_count()-1, hidden or not) */
int apps_id(int i, char *dst, size_t n)
{
	if (i < 0 || i >= napps) {
		dst[0] = 0;
		return -1;
	}
	app_id_full(&apps[i], dst, n);
	return 0;
}

const char *apps_name(int i)
{
	return i >= 0 && i < napps ? apps[i].name : NULL;
}

int apps_any_visible(void)
{
	return nvis > 0;
}

/* ---------------------------------------------------------- the drawer */

#define COLS		4
#define TITLE_Y		60
#define DIVIDER_Y	96
#define GRID_Y0		100
#define GRID_Y1		446
#define ROW_H		130
#define COL_W		150
#define GRID_X		20
#define TILE		64
#define TILE_R		14
#define GLYPH		46

static const struct {
	const char *stem;
	int icon;
} known_icons[] = {
	{ "retroarch", ICON_APP_RETROARCH },
	{ "pcsx4all", ICON_APP_PCSX4ALL },
};

static int icon_of(const struct app *a)
{
	size_t i;

	for (i = 0; i < sizeof(known_icons) / sizeof(known_icons[0]); i++)
		if (!strcmp(a->icon, known_icons[i].stem))
			return known_icons[i].icon;
	return -1;
}

/* the drawer's own mark: a 2 x 2 grid of rounded squares (19 px wide),
 * its left edge at x */
#define MARK_W	19
static void drawer_mark(int x, int y)
{
	int i;

	/* rtl: placed - x is apps_draw()'s rtl_x(); the mark is symmetric */
	for (i = 0; i < 4; i++)
		gfx_round_rect(x + (i % 2) * 11, y + (i / 2) * 11, 8, 8, 3,
			       C_ACCENT);
}

/* the sort: three lines, each shorter, then the word, at the end side
 * (mirrored as a group right to left: the word at the left edge, the
 * lines after it) */
static void draw_sort(void)
{
	const char *w = by_name ? T("ALPHABETIC") : T("DEFAULT ORDER");
	int x = 620 - gfx_text_width(15, w), i;

	rtl_text_end(620, TITLE_Y + 8, 15, C_ACCENT, w);
	for (i = 0; i < 3; i++)
		gfx_fill(rtl_x(x - 20, 12 - 4 * i), TITLE_Y + 11 + i * 5,
			 12 - 4 * i, 2, C_ACCENT);
}

static void draw_tile(const struct app *a, int cx, int top, int focused,
		      float lift)
{
	char name[64];
	int id, tx, ty;

	/* rtl: placed - cx is apps_draw()'s rtl_px(): the tile is drawn
	 * centred on it, its icon and letter not flipped */
	if (focused) {
		/* the focused tile stands up from the page */
		lift_shadow(cx - 68, top + 4, 136, 122, 16, lift);
		top -= lift_dy(lift);
		gfx_round_rect(cx - 68, top + 4, 136, 122, 16, C_SEL);
	}
	id = icon_of(a);
	tx = cx - TILE / 2;
	ty = top + 14;
	/* the app's glyph on a tinted rounded square, or its first letter
	 * when it has no icon */
	gfx_round_rect(tx, ty, TILE, TILE, TILE_R, C_SURFACE);
	if (id >= 0) {
		int iw = icon_width(id, GLYPH);

		icon_draw(id, cx - iw / 2, ty + (TILE - GLYPH) / 2, GLYPH,
			  C_ACCENT);
	} else {
		/* the whole first character, whatever its length in
		 * UTF-8 */
		unsigned char c = (unsigned char)a->name[0];
		size_t k = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 :
			   c >= 0xC0 ? 2 : 1;
		char l[5];

		memcpy(l, a->name, k);
		l[k] = 0;
		gfx_text_center(cx, ty + 18, 24, C_ACCENT, l);
	}
	gfx_text_fit(name, sizeof(name), 16, 132, a->name);
	gfx_text_center(cx, top + 92, 16, focused ? C_ACCENT : C_INK, name);
}

static void draw_panel(void);

/* the app's own number for the lift, from its file: the same app keeps
 * it when Y sorts the grid again (FNV-1a) */
static unsigned app_key(const struct app *a)
{
	unsigned h = 2166136261u;
	const char *s;

	for (s = a->file; *s; s++)
		h = (h ^ (unsigned char)*s) * 16777619u;
	return h;
}

int apps_draw(void)
{
	static const char *const l[] = { "Y", "X", "A" };
	static const char *const n[] = { N_("SORT"), N_("OPTIONS"),
					 N_("OPEN") };
	int i, vf, off = (int)(scr + 0.5f);

	if (!nvis)
		return 0;
	drawer_mark(rtl_x(22, MARK_W), TITLE_Y + 8);
	rtl_text_start(52, TITLE_Y + 4, 20, C_INK, T("Applications"));
	draw_sort();
	gfx_fill(GRID_X, DIVIDER_Y, 640 - 2 * GRID_X, 1, C_SURFACE);
	gfx_set_clip(0, GRID_Y0, 640, GRID_Y1);
	vf = vis_of(focus);
	for (i = 0; i < nvis; i++) {
		const struct app *a = &apps[vis[i]];
		int top = GRID_Y0 + (i / COLS) * ROW_H - off;

		if (top + ROW_H <= GRID_Y0 || top >= GRID_Y1)
			continue;
		/* the column mirrored: the first tile at the top right */
		draw_tile(a, rtl_px(GRID_X + COL_W / 2 + (i % COLS) * COL_W),
			  top, i == vf,
			  i == vf ? lift_amount(LIFT_APP(app_key(a))) :
				   0.0f);
	}
	gfx_set_clip(0, 0, 640, 480);
	if (panel_on)
		draw_panel();
	else
		draw_hints(l, n, 3);
	return 1;
}

/* the focused row in view: the scroll heads there */
static void follow(void)
{
	int v = vis_of(focus);
	float top, vh = (float)(GRID_Y1 - GRID_Y0);

	if (v < 0)
		return;
	top = (float)((v / COLS) * ROW_H);
	if (top < target)
		target = top;
	if (top + ROW_H > target + vh)
		target = top + ROW_H - vh;
	if (target < 0)
		target = 0;
}

int apps_tick(double dt)
{
	static struct glide g;

	if (motion_level() == MOTION_MAX) {
		if (scr != target) {
			scr = target;
			return 1;
		}
		return 0;
	}
	return glide_step(&g, &scr, target, dt, EASE_SCROLL);
}

/* ------------------------------------------------- the options panel */

#define PX		90
#define PW		460

enum { P_OPEN, P_RESET };

static int panel_rows(int *rows)
{
	char id[32];
	int n = 0;

	rows[n++] = P_OPEN;
	if (!strcmp(app_id(&apps[focus], id, sizeof(id)), "retroarch"))
		rows[n++] = P_RESET;
	return n;
}

/* the confirmation's text, and its lines */
#define CONFIRM_W	420
static const char *confirm_text(void)
{
	return T("RetroArch's settings go back to the ones the console came "
		 "with: the controls, the hotkeys, the menu's options. The "
		 "old file is kept as retroarch.cfg.old. Games, saves and "
		 "core options are not touched.");
}

static int confirm_lines(void)
{
	return gfx_text_nlines(15, CONFIRM_W, confirm_text());
}

static int confirm_h(void)
{
	return 70 + 22 * confirm_lines() + 10 + 34 * 2 + 6;
}

/* where draw_panel() puts row i: of the n options, or of the
 * confirmation's two */
static int panel_row_y(int n, int i)
{
	if (confirm_on)
		return (480 - confirm_h()) / 2 + 52 + 22 * confirm_lines() +
		       10 + 34 * i;
	return (480 - (70 + 34 * n)) / 2 + 56 + 34 * i;
}

static void draw_panel(void)
{
	static const char *const names[] = { N_("Open"),
					     N_("Reset RetroArch settings") };
	static const char *const cl[] = { "B", "A" };
	static const char *const cn[] = { N_("CANCEL"), N_("SELECT") };
	int rows[2], n = panel_rows(rows), h, t, i, y;

	if (confirm_on) {
		static const char *const opts[] = {
			N_("Cancel"), N_("Reset RetroArch settings") };

		h = confirm_h();
		t = (480 - h) / 2;
		draw_panel_chrome(PX, t, PW, h);
		rtl_text_start(110, t + 16, 20, C_INK,
			       T("Reset RetroArch settings?"));
		gfx_text_para(110, t + 52, 15, 22, CONFIRM_W, C_INK,
			      confirm_text());
		y = panel_row_y(2, 0);
		for (i = 0; i < 2; i++, y += 34) {
			if (i == psel) {
				gfx_round_rect(100, y, 440, 30, 10, C_SEL);
				rtl_text_start(110, y + 7, 16, C_ACCENT, T(opts[i]));
			} else {
				rtl_text_start(110, y + 7, 16, C_INK, T(opts[i]));
			}
		}
		draw_hints(cl, cn, 2);
		return;
	}
	h = 70 + 34 * n;
	t = (480 - h) / 2;
	draw_panel_chrome(PX, t, PW, h);
	rtl_text_start(110, t + 16, 20, C_INK, apps[focus].name);
	y = panel_row_y(n, 0);
	for (i = 0; i < n; i++, y += 34) {
		if (i == psel) {
			gfx_round_rect(100, y, 440, 30, 10, C_SEL);
			rtl_text_start(110, y + 7, 16, C_ACCENT, T(names[rows[i]]));
		} else {
			rtl_text_start(110, y + 7, 16, C_INK, T(names[rows[i]]));
		}
	}
	{
		static const char *const pl[] = { "B", "A" };
		static const char *const pn[] = { N_("CLOSE"), N_("SELECT") };

		draw_hints(pl, pn, 2);
	}
}

/* the child gets the signals' usual handling back, as a game does */
static void child_signals(void)
{
	signal(SIGPIPE, SIG_DFL);
	signal(SIGINT, SIG_DFL);
	signal(SIGQUIT, SIG_DFL);
	signal(SIGTERM, SIG_DFL);
	signal(SIGHUP, SIG_DFL);
}

/* x7-launch --reset-config retroarch, waited for (30 s at most: then it
 * is stopped); its exit status, -1 when it could not run or hung */
static int run_reset(void)
{
	pid_t pid;

#ifdef X7_HEADLESS
	const char *fake = getenv("X7FE_FAKE_RESET");

	fprintf(stderr, "x7fe: reset command: %s --reset-config retroarch\n",
		LAUNCHER);
	if (!fake)
		return 0;
	pid = fork();
	if (pid == 0) {
		child_signals();
		setpgid(0, 0);
		execl("/bin/sh", "sh", "-c", fake, "x7-launch",
		      "--reset-config", "retroarch", (char *)NULL);
		_exit(127);
	}
#else
	pid = fork();
	if (pid == 0) {
		child_signals();
		setpgid(0, 0);
		execl(LAUNCHER, LAUNCHER, "--reset-config", "retroarch",
		      (char *)NULL);
		_exit(127);
	}
#endif
	if (pid < 0)
		return -1;
	setpgid(pid, pid);
	return child_wait(pid, RESET_MS);
}

static void do_reset(void)
{
	int rc = run_reset();

	if (rc == 0)
		set_toast(T("RetroArch settings reset"));
	else if (rc == 4)
		set_toast(T("An emulator is running: RetroArch settings not "
			    "reset"));
	else if (rc == 1)
		set_toast(T("Could not reset the RetroArch settings"));
	else {
		char m[64];

		snprintf(m, sizeof(m), T("Could not reset the RetroArch "
			 "settings (error %d)"), rc);
		set_toast(m);
	}
}

static void launch_focused(void)
{
	char id[32];

	app_id(&apps[focus], id, sizeof(id));
	start_app(apps[focus].exec, id[0] ? id : apps[focus].name);
}

static int panel_key(int k)
{
	int rows[2], n = panel_rows(rows);

	/* A: the press shows on the row (it goes with the panel when the
	 * panel closes or turns into the confirmation) */
	if (k == K_A)
		ripple_press(100, panel_row_y(n, psel), 440, 30, 10, C_INK, 0,
			     480);
	if (confirm_on) {
		if (k == K_UP || k == K_DOWN) {
			psel = k == K_DOWN;
		} else if (k == K_A && psel) {
			confirm_on = panel_on = 0;
			do_reset();
		} else if (k == K_A || k == K_B) {
			/* Cancel, like B: back to the options panel */
			confirm_on = 0;	/* back to the panel */
			psel = 1;
		}
		ui_seq++;
		return 1;
	}
	if (k == K_UP && psel > 0)
		psel--;
	else if (k == K_DOWN && psel < n - 1)
		psel++;
	else if (k == K_B || k == K_X)
		panel_on = 0;
	else if (k == K_A && rows[psel] == P_OPEN) {
		panel_on = 0;
		launch_focused();
	} else if (k == K_A && rows[psel] == P_RESET) {
		confirm_on = 1;
		psel = 0;	/* Cancel first */
	}
	ui_seq++;
	return 1;
}

int apps_modal(void)
{
	return panel_on;
}

int apps_mode(void)
{
	return !panel_on ? 0 : confirm_on ? 2 : 1;
}

int apps_key(int k)
{
	int v = vis_of(focus);

	if (!nvis)
		return 0;
	if (panel_on)
		return panel_key(k);
	if (v < 0)
		v = 0;
	/* screen directions (D1): right to left the grid's columns are
	 * mirrored, so Left goes to the next tile in the row */
	switch (rtl_key(k)) {
	case K_LEFT:
		if (v % COLS)
			v--;
		break;
	case K_RIGHT:
		if (v % COLS < COLS - 1 && v + 1 < nvis)
			v++;
		break;
	case K_UP:
		if (v >= COLS)
			v -= COLS;
		break;
	case K_DOWN:
		if (v + COLS < nvis)
			v += COLS;
		else if (v / COLS < (nvis - 1) / COLS)
			v = nvis - 1;	/* the last row is shorter */
		break;
	case K_A:
		launch_focused();
		return 1;
	case K_X:
		panel_on = 1;
		confirm_on = 0;
		psel = 0;
		ui_seq++;
		return 1;
	case K_Y:
		by_name = !by_name;
		if (sysconf_set(SC_APPS_SORT, by_name ? "alpha" : "order"))
			set_toast(T("Could not save the setting"));
		{
			char keep[256];
			int i;

			/* the focus stays on the same app */
			snprintf(keep, sizeof(keep), "%s", apps[focus].file);
			apps_resort();
			for (i = 0; i < napps; i++)
				if (!strcmp(apps[i].file, keep)) {
					focus = i;
					break;
				}
			focus_fix();
		}
		follow();
		ui_seq++;
		return 1;
	default:
		return 0;
	}
	if (focus != vis[v]) {
		focus = vis[v];
		follow();
		ui_seq++;
	}
	return 1;
}
