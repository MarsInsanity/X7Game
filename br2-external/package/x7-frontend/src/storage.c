// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * storage - the Storage pages, see storage.h. The layout follows the
 * mock-ups in docs/mockups/settings/ (docs/STORAGE-PAGE-HANDOFF.md); the
 * breadcrumb and the panels are the frontend's own (nav.c, options.c).
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "app.h"
#include "colors.h"
#include "ease.h"
#include "frame.h"
#include "games.h"
#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "main.h"
#include "nav.h"
#include "r3d.h"
#include "ripple.h"
#include "setmodel.h"
#include "setpages.h"
#include "settings.h"
#include "shelf.h"
#include "storage.h"
#include "storscan.h"
#include "sysinfo.h"
#include "theme.h"
#include "toast.h"
#include "ui.h"

#define MODEL_FILE	"/usr/share/x7game/frontend/models/settings/storage.x7m"
#define SCENE_Y		37	/* the shelf from screen row 74 down */
#define LEGEND_GAP	1.33f	/* bar to legend, shelf units */
#define DRAWER_DZ	1.1f	/* the picked stretch: forward, in U */
#define DRAWER_DY	0.3f	/* and up */
#define DRAWER_S	0.25f	/* the slide, s (Reduce motion speeds it) */
#define STEP_MS		4	/* the scan's share of a frame */
#define KEEP_STATES	3	/* "Delete old save states" keeps these */
#define PANEL_X		90	/* the panels: options.c's */
#define PANEL_W		460
#define LIST_Y		78	/* the lists: rows of 40 from here */
#define ROW_H		40
#define LIST_ROWS	9
#define GAME_X		202	/* the Games page's shelf column, frame px */
#define GAME_INSET	4	/* its ledge's end, frame px into the column */
#define FOOT_Y		442	/* the hint row's band starts here (hints.c:
				   450..470) */
#define GAME_PAD	8	/* the text's margin right of the ledge's end */
#define GAME_RIGHT	16	/* and left of the screen's edge */

/* the categories in the order the bar and the labels have them */
enum { C_GAMES, C_SAVES, C_MUSIC, C_VIDEO, C_PHOTOS, C_BOOKS, C_BIOS,
       C_OTHER, C_SYSTEM, C_FREE, NCAT };

static const struct {
	const char *id;		/* the storage model's category id */
	const char *name;	/* the label (English key) */
	int scan;		/* storscan's category, -1 for Free */
} cats[NCAT] = {
	{ "games", N_("Games"), STORS_GAMES },
	{ "saves", N_("Saves"), STORS_SAVES },
	{ "music", N_("Music"), STORS_MUSIC },
	{ "video", N_("Video"), STORS_VIDEO },
	{ "photos", N_("Photos"), STORS_PHOTOS },
	{ "ebooks", N_("Books"), STORS_BOOKS },
	{ "bios", N_("BIOS"), STORS_BIOS },
	{ "other", N_("Other"), STORS_OTHER },
	{ "system", N_("System"), STORS_SYSTEM },
	{ "free", N_("Free"), -1 },
};

/* ------------------------------------------------------------ memory */

static long st_held;		/* bytes this module holds (shelf.c counts
				   its own) */

static void *st_alloc(size_t n)
{
	size_t *p = calloc(1, n + sizeof(size_t));

	if (!p)
		return NULL;
	*p = n;
	st_held += (long)n;
	return p + 1;
}

static void st_free(void *q)
{
	size_t *p = q;

	if (!p)
		return;
	st_held -= (long)p[-1];
	free(p - 1);
}

/* ------------------------------------------------------------ the data */

/* what a delete took away, until the next scan says so itself */
#define GONE_MAX	16
#define GONE_GAME	4

static struct {
	struct storscan *ss;
	int have;		/* a result (the cache or a scan) */
	int scanning;
	int changed;		/* this scan swapped a new result in */
	int progress;		/* 0..1000, as last drawn */
	long long next_progress;
	int seq;		/* bumped when the numbers change */
	uint64_t bytes[NCAT];
	uint32_t files[NCAT];
	uint64_t total, used, freeb, card;
	uint64_t unseen;	/* used that the scan cannot explain: in no
				   category, said so on the page */
	struct {
		char file[192];
		int what;	/* GONE_GAME | STORS_DEL_SAVES | ..._STATES */
	} gone[GONE_MAX];
	int ngone;
} D;

/* what a page shows where its list (or its numbers) would be: see
 * list_state() */
enum { LS_ROWS, LS_CHECKING, LS_NOREAD, LS_EMPTY };
static int list_state(int rows);
static void state_text(char *buf, size_t n, int st, const char *empty);

#ifdef X7_HEADLESS
/* the test build reports what the scenes cost (CPU time, this PC's) */
static long cpu_us(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
	return (long)ts.tv_sec * 1000000L + ts.tv_nsec / 1000;
}
#endif

static int step_budget(void)
{
#ifdef X7_HEADLESS
	{
		/* the test build can make a scan slow (0: one entry a
		 * frame) to look at the pages while it runs */
		const char *e = getenv("X7FE_STOR_BUDGET");

		if (e)
			return atoi(e);
	}
#endif
	return STEP_MS;
}

/* the numbers of the result shown, the card's own from statvfs */
static void refresh(void)
{
	const struct stors_cat *c;
	struct sys_sd sd;
	uint64_t sum = 0;
	int i;

	memset(D.bytes, 0, sizeof(D.bytes));
	memset(D.files, 0, sizeof(D.files));
	D.total = D.used = D.freeb = 0;
	D.unseen = 0;
	if (!D.ss || storscan_card(D.ss, &D.total, &D.used, &D.freeb))
		D.total = D.used = D.freeb = 0;
#ifdef X7_HEADLESS
	{
		/* the test build's card: "total,free" bytes (the PC's disk
		 * is neither the size of a card nor still) */
		const char *e = getenv("X7FE_STOR_CARD");
		unsigned long long tot, fr;

		if (e && sscanf(e, "%llu,%llu", &tot, &fr) == 2 && fr <= tot) {
			D.total = tot;
			D.freeb = fr;
			D.used = tot - fr;
		}
	}
#endif
	c = D.ss ? storscan_cats(D.ss) : NULL;
	for (i = 0; i < C_FREE; i++)
		if (c && D.have) {
			D.bytes[i] = c[cats[i].scan].bytes;
			D.files[i] = c[cats[i].scan].files;
			sum += D.bytes[i];
		}
	/* what the file system keeps for itself is the console's too: the
	 * bar's used part is statvfs's used. Before a first result that is
	 * all there is to show. With a result, a large part the scan cannot
	 * explain is kept apart: shown as System it once hid a scan that
	 * had missed most of the games */
	if (D.have && D.ss) {
		uint64_t over;

		storscan_split(D.ss, D.total, D.used, &over, &D.unseen);
		D.bytes[C_SYSTEM] += over;
	} else if (D.used > sum) {
		D.bytes[C_SYSTEM] += D.used - sum;
	}
	D.bytes[C_FREE] = D.freeb;
	sysinfo_sd(&sd);
	D.card = sd.bytes ? sd.bytes : D.total;
	D.seq++;
}

static void data_open(void)
{
	int cache;

	if (D.ss)
		return;
	D.ss = storscan_open(NULL);
	if (!D.ss)
		return;
	cache = storscan_load_cache(D.ss);
	D.have = cache;
	D.ngone = 0;
	if (!cache || storscan_changed(D.ss))
		storscan_start(D.ss);
	D.scanning = storscan_scanning(D.ss);
	D.progress = 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage open cache=%d scanning=%d\n", cache,
		D.scanning);
#endif
	refresh();
}

/* after a clean-up or a delete: the numbers again, behind the page */
static void rescan(void)
{
	if (!D.ss)
		return;
	storscan_start(D.ss);
	D.scanning = storscan_scanning(D.ss);
	D.progress = 0;
	D.changed = 0;
}

/* a few milliseconds of the scan; 1 when what the pages show changed */
static int data_tick(void)
{
	long long now = now_ms();

	if (!D.ss || !storscan_scanning(D.ss)) {
		if (D.scanning) {
			D.scanning = 0;
			return 1;
		}
		return 0;
	}
	storscan_step(D.ss, step_budget());
	/* a new result is swapped in when the walk ends, a few frames
	 * before its cache is written: the pages follow it at once (their
	 * rows are indices into it) */
	if (storscan_take_changed(D.ss)) {
		D.changed = 1;
		D.have = 1;
		D.ngone = 0;
		refresh();
	}
	/* the walk is over: the result is complete, whatever is left of
	 * its cache write goes on behind the pages (D.scanning is "the
	 * card is being read", never "a file is being written") */
	if (D.scanning && (!storscan_scanning(D.ss) ||
			   storscan_saving(D.ss))) {
		D.scanning = 0;
		D.have = 1;
		D.ngone = 0;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage scan done changed=%d "
			"child=%u/%llu\n", D.changed,
			(unsigned)storscan_child_files(D.ss),
			(unsigned long long)storscan_child_bytes(D.ss));
#endif
		D.changed = 0;
		refresh();
		return 1;
	}
	/* the quiet progress: a step of 1 % at most twice a second (the
	 * lists show it while there is nothing else to show) */
	if (now >= D.next_progress &&
	    storscan_progress(D.ss) / 10 != D.progress / 10) {
		D.progress = storscan_progress(D.ss);
		D.next_progress = now + 500;
		return 1;
	}
	return 0;
}

static void gone_add(const char *file, int what)
{
	int i;

	for (i = 0; i < D.ngone; i++)
		if (!strcmp(D.gone[i].file, file)) {
			D.gone[i].what |= what;
			D.seq++;	/* the rows are made again: it shows */
			return;
		}
	if (D.ngone >= GONE_MAX)
		return;
	snprintf(D.gone[D.ngone].file, sizeof(D.gone[0].file), "%s", file);
	D.gone[D.ngone].what = what;
	D.ngone++;
	D.seq++;
}

/* a game as the pages show it: what a delete took is gone already */
static int game_view(int i, struct stors_game *g)
{
	const struct stors_game *s = storscan_game(D.ss, i);
	int k;

	if (!s)
		return -1;
	*g = *s;
	for (k = 0; k < D.ngone; k++)
		if (!strcmp(D.gone[k].file, s->file)) {
			if (D.gone[k].what & GONE_GAME)
				return -1;
			if (D.gone[k].what & STORS_DEL_SAVES) {
				g->save_bytes = 0;
				g->saves = 0;
			}
			if (D.gone[k].what & STORS_DEL_STATES) {
				g->state_bytes = 0;
				g->states = 0;
			}
		}
	return 0;
}

/* ------------------------------------------------------------ helpers */

/* the Storage page itself is the owner's frame: the theme's page */
static uint16_t main_bg(void)
{
	return C_BG;
}

static uint16_t page_bg(void)
{
	return theme_is_dark() ? C_BG : RGB(0xE6, 0xE8, 0xEE);
}

/* secondary text on the shelf's front and the page (C_INK2 is too light
 * on the light grey) */
static uint16_t ink_2nd(void)
{
	return theme_is_dark() ? C_INK2 : RGB(0x5C, 0x5E, 0x66);
}

/* the main page's front, as the owner's frame: black at 30 % over the
 * shelf's grey face (dark: the theme's secondary ink) */
static uint16_t frame_ink2(void)
{
	return theme_is_dark() ? C_INK2 : RGB(0x84, 0x85, 0x8A);
}

static void size_str(char *dst, size_t n, uint64_t bytes)
{
	sysinfo_size(dst, n, (unsigned long long)bytes);
}

/* the number and its unit apart, for the big figure */
static void size_split(char *num, size_t nn, const char **unit,
		       uint64_t bytes)
{
	sysinfo_size_split(num, nn, unit, (unsigned long long)bytes);
}

static const char *base_of(const char *path)
{
	const char *b = strrchr(path, '/');

	return b ? b + 1 : path;
}

/* the shown system and game a scanned game is, 0 found */
static int map_game(const struct stors_game *g, int *sys, int *game)
{
	char rel[220], want[600];
	size_t wl;
	int j, k, n;

	/* the Games lists hold the paths as games.c makes them */
	snprintf(rel, sizeof(rel), "/share/%s", g->file);
	path_of(want, sizeof(want), rel);
	wl = strlen(want);
	for (j = 0; j < games_nshown(); j++) {
		const struct gsystem *s = games_get(j);
		const struct ggame *l;

		if (!s || strcmp(s->folder, g->sys))
			continue;
		n = 0;
		l = games_list(j, &n);
		for (k = 0; l && k < n; k++)
			if (!strcmp(l[k].file, want) ||
			    (!strncmp(l[k].file, want, wl) &&
			     l[k].file[wl] == '/')) {
				*sys = j;
				*game = k;
				return 0;
			}
	}
	return -1;
}

/* the name systems.txt gives a roms/ folder */
static const char *sys_name(const char *folder)
{
	int j;

	for (j = 0; j < games_nshown(); j++) {
		const struct gsystem *s = games_get(j);

		if (s && !strcmp(s->folder, folder))
			return s->name;
	}
	return folder;
}

/* a panel row, picked or not, its note at the right */
static void panel_row(int y, int picked, int off, const char *label,
		      const char *note)
{
	uint16_t ink = off ? C_INK3 : picked ? C_ACCENT : C_INK;
	char buf[160];
	int nw = note ? gfx_text_width(16, note) : 0;

	if (picked)
		gfx_round_rect(PANEL_X + 10, y, PANEL_W - 20, 30, 10, C_SEL);
	gfx_text_fit(buf, sizeof(buf), 16, PANEL_W - 60 - nw, label);
	gfx_text(PANEL_X + 20, y + 7, 16, ink, buf);
	if (note)
		gfx_text_right(PANEL_X + PANEL_W - 20, y + 7, 16,
			       picked && !off ? C_ACCENT : C_INK2, note);
}

/* ------------------------------------------------------------ panels */

/* the options panels and the confirmations, over any Storage page */
enum { P_NONE, P_CLEAN, P_GAME, P_CONFIRM };
enum { A_CACHE, A_OLD_STATES, A_DEL_GAME, A_DEL_STATES, A_DEL_ALL };

/* work that reads or writes the card while the frame waits: the panel
 * says so in a frame of its own first, the work runs at the next tick */
enum { B_NONE, B_CLEAN_DRY, B_GAME_DRY, B_RUN };

static struct {
	int kind, sel;
	int action;			/* what the confirmation is for */
	struct stors_game g;		/* the game (a copy: the result can
					   change under the panel) */
	int g_sys, g_game;		/* its place on the Games page, -1 */
	int g_folder;			/* the game is a folder (its discs) */
	struct stors_free cache, old;	/* the clean-ups' dry runs */
	struct stors_free gdry;		/* the game's saves/states dry run */
	int busy, busy_drawn;		/* B_*: the "Counting..." frame is up */
} P;

static int panel_rows(void)
{
	return P.kind == P_CLEAN ? 2 : P.kind == P_GAME ? 3 :
	       P.kind == P_CONFIRM ? 2 : 0;
}

/* row i of the open panel can be chosen */
static int row_on(int i)
{
	if (P.kind == P_CLEAN)
		return i ? P.old.files > 0 : P.cache.files > 0;
	if (P.kind == P_GAME) {
		if (i == 1)
			return P.g.state_bytes > 0 || P.g.states > 0;
		return P.g_sys >= 0;
	}
	return 1;
}

static void open_clean(void)
{
	memset(&P, 0, sizeof(P));
	P.kind = P_CLEAN;
	/* what each would free is counted after a "Counting..." frame */
	P.busy = B_CLEAN_DRY;
}

static void open_game_panel(const struct stors_game *g)
{
	char rel[220], path[600];
	struct stat st;

	memset(&P, 0, sizeof(P));
	P.kind = P_GAME;
	P.g = *g;
	if (map_game(g, &P.g_sys, &P.g_game))
		P.g_sys = P.g_game = -1;
	/* a game kept in its own folder: all of it goes */
	snprintf(rel, sizeof(rel), "/share/%s", g->file);
	path_of(path, sizeof(path), rel);
	P.g_folder = !stat(path, &st) && S_ISDIR(st.st_mode);
	/* the safest choice that frees the most comes first */
	P.sel = row_on(0) ? 0 : row_on(1) ? 1 : 2;
}

/* the panel's top for a content of h px */
static int panel_top(int h)
{
	return (480 - h) / 2;
}

static void draw_clean(void)
{
	char a[64], b[64], ns[32];
	int h = 58 + 34 * 2 + 12, T0 = panel_top(h), y;

	draw_panel_chrome(PANEL_X, T0, PANEL_W, h);
	gfx_text(PANEL_X + 20, T0 + 16, 20, C_INK, T("Free up space"));
	y = T0 + 58;
	if (P.cache.files) {
		size_str(ns, sizeof(ns), P.cache.bytes);
		snprintf(a, sizeof(a), T("frees %s"), ns);
	} else {
		snprintf(a, sizeof(a), "%s", T("nothing to clear"));
	}
	if (P.old.files) {
		size_str(ns, sizeof(ns), P.old.bytes);
		snprintf(b, sizeof(b), T("frees %s"), ns);
	} else {
		snprintf(b, sizeof(b), "%s", T("nothing to delete"));
	}
	panel_row(y, P.sel == 0, !row_on(0), T("Clear the cache"), a);
	panel_row(y + 34, P.sel == 1, !row_on(1),
		  T("Delete old save states"), b);
}

static void draw_game_panel(void)
{
	static const char *const rows[3] = {
		N_("Delete the game, keep its saves"),
		N_("Delete its save states"),
		N_("Delete the game, saves and states"),
	};
	char line[200], buf[200], s1[32], s2[32], note[3][48];
	uint64_t frees[3];
	int h = 70 + 22 * 3 + 34 * 3, T0 = panel_top(h), y, i;

	frees[0] = P.g.game_bytes;
	frees[1] = P.g.state_bytes;
	frees[2] = P.g.game_bytes + P.g.save_bytes + P.g.state_bytes;
	draw_panel_chrome(PANEL_X, T0, PANEL_W, h);
	gfx_text_fit(buf, sizeof(buf), 20, PANEL_W - 40, P.g.name);
	gfx_text(PANEL_X + 20, T0 + 16, 20, C_INK, buf);
	y = T0 + 48;
	snprintf(line, sizeof(line), T("System: %s"), sys_name(P.g.sys));
	gfx_text_fit(buf, sizeof(buf), 15, PANEL_W - 40, line);
	gfx_text(PANEL_X + 20, y, 15, C_INK, buf);
	y += 22;
	snprintf(line, sizeof(line), T("File: %s"), base_of(P.g.file));
	gfx_text_fit(buf, sizeof(buf), 15, PANEL_W - 40, line);
	gfx_text(PANEL_X + 20, y, 15, C_INK, buf);
	y += 22;
	size_str(s1, sizeof(s1), P.g.save_bytes);
	size_str(s2, sizeof(s2), P.g.state_bytes);
	snprintf(line, sizeof(line), T("Saves: %u (%s)   Save states: %u (%s)"),
		 (unsigned)P.g.saves, s1, (unsigned)P.g.states, s2);
	gfx_text_fit(buf, sizeof(buf), 15, PANEL_W - 40, line);
	gfx_text(PANEL_X + 20, y, 15, C_INK, buf);
	y += 32;
	for (i = 0; i < 3; i++) {
		size_str(s1, sizeof(s1), frees[i]);
		snprintf(note[i], sizeof(note[i]), T("frees %s"), s1);
		panel_row(y + 34 * i, P.sel == i, !row_on(i), T(rows[i]),
			  row_on(i) ? note[i] : NULL);
	}
}

/* the confirmation's text says exactly what the choice does */
static void confirm_text(char *title, size_t tn, char *para, size_t pn,
			 const char **yes)
{
	char sz[32];

	/* the numbers are what the dry runs found on the card now */
	switch (P.action) {
	case A_CACHE:
		size_str(sz, sizeof(sz), P.cache.bytes);
		snprintf(title, tn, "%s", T("Clear the cache?"));
		snprintf(para, pn, i18n_ntr("RetroArch's cache and logs go: %d "
					    "file, %s. They are made again when "
					    "needed. Thumbnails, saves, save "
					    "states and settings stay.",
					    (long)P.cache.files),
			 (int)P.cache.files, sz);
		*yes = N_("Clear");
		break;
	case A_OLD_STATES:
		size_str(sz, sizeof(sz), P.old.bytes);
		snprintf(title, tn, "%s", T("Delete old save states?"));
		snprintf(para, pn, i18n_ntr("For every game the newest %d save "
					    "states stay and the older ones go: "
					    "%d file, %s. Saves and child mode's "
					    "saves stay.", (long)P.old.files),
			 KEEP_STATES, (int)P.old.files, sz);
		*yes = N_("Delete");
		break;
	case A_DEL_GAME:
		snprintf(title, tn, "%s", T("Delete this game?"));
		if (P.g_folder)
			snprintf(para, pn, T("\"%s\": the game's folder, with all "
					     "its discs and files, and its "
					     "picture are removed from X7DATA. "
					     "Its saves and save states stay, "
					     "and so do child mode's."),
				 P.g.name);
		else
			snprintf(para, pn, T("\"%s\": the game file and its "
					     "picture are removed from X7DATA. "
					     "Its saves and save states stay, "
					     "and so do child mode's."),
				 P.g.name);
		*yes = N_("Delete");
		break;
	case A_DEL_STATES:
		size_str(sz, sizeof(sz), P.gdry.bytes);
		snprintf(title, tn, "%s", T("Delete its save states?"));
		snprintf(para, pn, i18n_ntr("\"%s\": its %d save state goes "
					    "(%s). The game, its saves and child "
					    "mode's saves stay.",
					    (long)P.gdry.files),
			 P.g.name, (int)P.gdry.files, sz);
		*yes = N_("Delete");
		break;
	default:
		size_str(sz, sizeof(sz), P.gdry.bytes);
		snprintf(title, tn, "%s",
			 T("Delete the game, its saves and states?"));
		if (P.g_folder)
			snprintf(para, pn, i18n_ntr("\"%s\": the game's folder "
						    "with all its discs, its "
						    "picture and %d save file or "
						    "save state (%s) are removed "
						    "from X7DATA. Child mode's "
						    "saves stay. This cannot be "
						    "undone.", (long)P.gdry.files),
				 P.g.name, (int)P.gdry.files, sz);
		else
			snprintf(para, pn, i18n_ntr("\"%s\": the game file, its "
						    "picture and %d save file or "
						    "save state (%s) are removed "
						    "from X7DATA. Child mode's "
						    "saves stay. This cannot be "
						    "undone.", (long)P.gdry.files),
				 P.g.name, (int)P.gdry.files, sz);
		*yes = N_("Delete");
		break;
	}
}

static int confirm_h(int *lines)
{
	char title[96], para[600];
	const char *yes;

	confirm_text(title, sizeof(title), para, sizeof(para), &yes);
	*lines = gfx_text_nlines(15, PANEL_W - 40, para);
	return 70 + 22 * *lines + 34 * 2;
}

static int confirm_row_y(int i)
{
	int lines, h = confirm_h(&lines);

	return panel_top(h) + 48 + 22 * lines + 10 + 34 * i;
}

static void draw_confirm(void)
{
	char title[96], para[600];
	const char *yes;
	int lines, h = confirm_h(&lines), T0 = panel_top(h);

	confirm_text(title, sizeof(title), para, sizeof(para), &yes);
	draw_panel_chrome(PANEL_X, T0, PANEL_W, h);
	gfx_text(PANEL_X + 20, T0 + 16, 20, C_INK, title);
	gfx_text_para(PANEL_X + 20, T0 + 48, 15, 22, PANEL_W - 40, C_INK,
		      para);
	panel_row(confirm_row_y(0), P.sel == 0, 0, T("Cancel"), NULL);
	panel_row(confirm_row_y(1), P.sel == 1, 0, T(yes), NULL);
}

/* the card is being read or written: a small panel says so */
static void draw_busy(void)
{
	const char *s = P.busy == B_RUN ? T("Deleting...") : T("Counting...");
	int w = gfx_text_width(20, s) + 60;

	draw_panel_chrome(320 - w / 2, 205, w, 70);
	gfx_text_center(320, 228, 20, C_INK, s);
	P.busy_drawn = 1;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage busy %d\n", P.busy);
#endif
}

static void draw_panel(void)
{
	gfx_set_clip(0, 0, 640, 480);
	if (P.busy)
		draw_busy();
	else if (P.kind == P_CLEAN)
		draw_clean();
	else if (P.kind == P_GAME)
		draw_game_panel();
	else if (P.kind == P_CONFIRM)
		draw_confirm();
}

/* the Games page's own state after a game went: the system it shows may
 * have moved in the shown list, or gone with its last game */
static void games_page_fix(const char *cur_folder, const char *sel_folder)
{
	int n = games_nshown(), j, k = -1, s = -1;

	for (j = 0; j < n; j++) {
		const struct gsystem *gs = games_get(j);

		if (gs && cur_folder[0] && !strcmp(gs->folder, cur_folder))
			k = j;
		if (gs && sel_folder[0] && !strcmp(gs->folder, sel_folder))
			s = j;
	}
	sel_sys = s >= 0 ? s : sel_sys > n - 1 ? (n > 0 ? n - 1 : 0) : sel_sys;
	scroll = scroll_target = (float)sel_sys;
	if (k < 0) {
		cur_games = NULL;
		cur_ngames = 0;
		if (nav_games_state_get() == ST_GAME)
			nav_games_state(ST_HOME);
		return;
	}
	cur_sys = k;
	cur_ngames = 0;
	cur_games = games_list(k, &cur_ngames);
	if (sel_game >= cur_ngames)
		sel_game = cur_ngames - 1;
	if (sel_game < 0)
		sel_game = 0;
	gscroll = gscroll_target = (float)sel_game;
}

/* the game file (and its picture), as the Game page's Delete does it;
 * 0 done (a toast says how unless quiet), 1 done but gamelist.xml not
 * updated. -1 nothing removed; with whole, also -1 when only a part of
 * it went */
static int delete_game_files(int whole, int quiet)
{
	char folder[32], entry[G_ENTRY_MAX], name[120], msg[160];
	char cur_folder[32] = "", sel_folder[32] = "";
	const struct gsystem *s = games_get(P.g_sys);
	int rc;

	if (!s || games_entry(P.g_sys, P.g_game, entry, sizeof(entry))) {
		set_toast(T("Could not delete the game."));
		return -1;
	}
	snprintf(folder, sizeof(folder), "%s", s->folder);
	snprintf(name, sizeof(name), "%.119s", P.g.name);
	if (cur_games && games_get(cur_sys))
		snprintf(cur_folder, sizeof(cur_folder), "%s",
			 games_get(cur_sys)->folder);
	if (games_get(sel_sys))
		snprintf(sel_folder, sizeof(sel_folder), "%s",
			 games_get(sel_sys)->folder);
	rc = games_delete(P.g_sys, P.g_game);
	if (rc == -2) {
		set_toast(T("Could not delete the game."));
		return -1;
	}
	P.g_sys = -1;		/* the shown indices moved */
	if (rc != -3)
		settings_drop_entry(folder, entry);
	colors_invalidate();
	games_page_fix(cur_folder, sel_folder);
	if (rc == -1)
		snprintf(msg, sizeof(msg),
			 T("Deleted %s (gamelist.xml not updated)"), name);
	else if (rc == -3)
		snprintf(msg, sizeof(msg),
			 T("Could not delete everything of %s"), name);
	else
		snprintf(msg, sizeof(msg), T("Deleted %s"), name);
	if (rc == -3 || !quiet)
		set_toast(msg);
	if (rc == -3 && whole)
		return -1;
	return rc == -1;	/* 1: gone, gamelist.xml not updated */
}

static void run_action(void)
{
	struct stors_free f;
	char sz[32], msg[240];
	int rc, gl_rc;

	switch (P.action) {
	case A_CACHE:
		rc = storscan_clear_cache(D.ss, 0, &f);
		size_str(sz, sizeof(sz), f.bytes);
		snprintf(msg, sizeof(msg), rc ? T("Could not clear everything: "
						  "%s freed") :
			 T("Cache cleared: %s freed"), sz);
		set_toast(msg);
		break;
	case A_OLD_STATES:
		rc = storscan_delete_old_states(D.ss, KEEP_STATES, 0, &f);
		size_str(sz, sizeof(sz), f.bytes);
		if (rc)
			snprintf(msg, sizeof(msg), T("Could not delete every old "
						     "save state: %s freed"),
				 sz);
		else
			snprintf(msg, sizeof(msg),
				 i18n_ntr("%d old save state deleted: %s freed",
					  (long)f.files), (int)f.files, sz);
		set_toast(msg);
		break;
	case A_DEL_GAME:
		f.bytes = f.files = 0;
		if (delete_game_files(0, 0) >= 0) {
			gone_add(P.g.file, GONE_GAME);
			f.bytes = P.g.game_bytes;
			f.files = 1;
		}
		break;
	case A_DEL_STATES:
		rc = storscan_delete_game_saves(D.ss, &P.g, STORS_DEL_STATES,
						0, &f);
		size_str(sz, sizeof(sz), f.bytes);
		snprintf(msg, sizeof(msg), rc ? T("Could not delete every save "
						  "state: %s freed") :
			 T("Save states deleted: %s freed"), sz);
		set_toast(msg);
		gone_add(P.g.file, STORS_DEL_STATES);
		break;
	default:
		/* the game first: when it cannot go, its saves stay */
		f.bytes = f.files = 0;
		gl_rc = delete_game_files(1, 1);
		if (gl_rc < 0)
			break;	/* its toast says so; the rescan shows the rest */
		gone_add(P.g.file, GONE_GAME);
		rc = storscan_delete_game_saves(D.ss, &P.g, STORS_DEL_SAVES |
						STORS_DEL_STATES, 0, &f);
		gone_add(P.g.file, STORS_DEL_SAVES | STORS_DEL_STATES);
		f.bytes += P.g.game_bytes;
		f.files++;
		size_str(sz, sizeof(sz), f.bytes);
		if (rc && gl_rc)
			snprintf(msg, sizeof(msg), T("Deleted %s (gamelist.xml "
						     "not updated), but not "
						     "every save could be "
						     "deleted: %s freed"),
				 P.g.name, sz);
		else if (gl_rc)
			snprintf(msg, sizeof(msg), T("Deleted %s, its saves and "
						     "states (gamelist.xml not "
						     "updated): %s freed"),
				 P.g.name, sz);
		else
			snprintf(msg, sizeof(msg), rc ?
				 T("Deleted %s, but not every save could be "
				   "deleted: %s freed") :
				 T("Deleted %s, its saves and states: %s "
				   "freed"), P.g.name, sz);
		set_toast(msg);
		break;
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage freed action=%d bytes=%llu files=%u\n",
		P.action, (unsigned long long)f.bytes, (unsigned)f.files);
#endif
	rescan();
}

/* the work the busy frame announced, once it is on the screen; 1 when
 * the page is to be drawn again */
static int busy_tick(void)
{
	if (!P.busy || !P.busy_drawn)
		return 0;
	switch (P.busy) {
	case B_CLEAN_DRY:
		storscan_clear_cache(D.ss, 1, &P.cache);
		storscan_delete_old_states(D.ss, KEEP_STATES, 1, &P.old);
		P.sel = row_on(0) ? 0 : 1;
		break;
	case B_GAME_DRY:
		storscan_delete_game_saves(D.ss, &P.g, P.action == A_DEL_STATES ?
					   STORS_DEL_STATES : STORS_DEL_SAVES |
					   STORS_DEL_STATES, 1, &P.gdry);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage dry action=%d files=%u "
			"bytes=%llu\n", P.action, (unsigned)P.gdry.files,
			(unsigned long long)P.gdry.bytes);
#endif
		break;
	case B_RUN:
		run_action();
		P.kind = P_NONE;
		break;
	}
	P.busy = P.busy_drawn = 0;
	return 1;
}

/* the buttons of an open panel; 1 used */
static int panel_key(int k)
{
	int n = panel_rows(), i;

	if (P.busy)
		return 1;	/* the card is being read or written */
	/* Cancel is B */
	if (k == K_A && P.kind == P_CONFIRM && P.sel == 0)
		k = K_B;
	if (k == K_B) {
		/* a confirmation goes back to the panel it came from */
		if (P.kind == P_CONFIRM && P.action >= A_DEL_GAME) {
			P.kind = P_GAME;
			P.sel = P.action - A_DEL_GAME;
		} else if (P.kind == P_CONFIRM) {
			P.kind = P_CLEAN;
			P.sel = P.action;
		} else {
			P.kind = P_NONE;
		}
		return 1;
	}
	if (k == K_UP || k == K_DOWN) {
		int step = k == K_UP ? -1 : 1;

		for (i = P.sel + step; i >= 0 && i < n; i += step)
			if (row_on(i)) {
				P.sel = i;
				break;
			}
		return 1;
	}
	if (k != K_A)
		return 1;	/* the page under the panel waits */
	if (!row_on(P.sel))
		return 1;
	/* (no press ripple: the panel it was on is replaced at once) */
	if (P.kind == P_CLEAN || P.kind == P_GAME) {
		P.action = P.kind == P_CLEAN ? P.sel : A_DEL_GAME + P.sel;
		P.kind = P_CONFIRM;
		P.sel = 0;		/* Cancel first */
		/* its exact numbers: a dry run on the card */
		if (P.action == A_DEL_STATES || P.action == A_DEL_ALL)
			P.busy = B_GAME_DRY;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage confirm action=%d folder=%d\n",
			P.action, P.g_folder);
#endif
		return 1;
	}
	/* the confirmation: the work after a "Deleting..." frame */
	P.busy = B_RUN;
	ui_seq++;
	return 1;
}

static int panel_hints(const char *const **l, const char *const **n)
{
	static const char *const letters[] = { "B", "A" };
	static const char *const opt[] = { N_("CLOSE"), N_("SELECT") };
	static const char *const conf[] = { N_("CANCEL"), N_("SELECT") };

	*l = letters;
	*n = P.kind == P_CONFIRM ? conf : opt;
	return 2;
}

/* ------------------------------------------------------------ the bar */

static struct x7m *model;
static int model_bad;		/* the file is missing or broken */
static int cat_of_model[NCAT];	/* our category -> the model's, -1 */
static uint16_t cat_col[NCAT];
static int nseg;		/* source triangles of one stretch */
static float ring[64][2];	/* the bar's cross-section (y, z) */
static int nring;
static float ring_c[2];

/* the bar built for the numbers: which stretch is which */
static struct x7_mesh seg_out;	/* x7m_segments()'s, in its buffers */
static int slot_cat[NCAT];	/* stretch k's category */
static int nslot;
static int first_cat = -1, last_cat = -1;
static float span[NCAT][2];
static int free_end;		/* the free part has room after the last */
static uint16_t free_col;
static uint8_t free_flags;
static int bar_seq = -1;

/* the bar as drawn: seg_out with drawers out, and the caps they need */
static struct x7_vert *bar_v;
static struct x7_tri *bar_t;
static int bar_vcap, bar_tcap;
static struct x7_mesh bar;

static uint16_t col_of(const char *hex)
{
	unsigned v = (unsigned)strtoul(hex + (hex[0] == '#'), NULL, 16);

	return RGB((v >> 16) & 255, (v >> 8) & 255, v & 255);
}

static int model_load(void)
{
	char path[600];
	const struct x7_mesh *m;
	int i, k;

	if (model || model_bad)
		return model ? 0 : -1;
	path_of(path, sizeof(path), MODEL_FILE);
	model = x7m_load(path);
	if (!model || model->type != X7M_SEGMENTS || model->cfg.seg.axis) {
		x7m_free(model);
		model = NULL;
		model_bad = 1;
		return -1;
	}
	for (i = 0; i < NCAT; i++) {
		cat_of_model[i] = -1;
		cat_col[i] = col_of("#404450");
		for (k = 0; k < model->cfg.seg.ncat; k++)
			if (!strcmp(model->cfg.seg.cat[k].id, cats[i].id)) {
				cat_of_model[i] = k;
				cat_col[i] = model->cfg.seg.cat[k].color;
			}
	}
	/* one stretch's triangles, and its end ring */
	m = &model->mesh;
	nseg = 0;
	nring = 0;
	for (i = 0; i < m->ntris; i++) {
		const struct x7_tri *t = &m->t[i];
		uint16_t idx[3] = { t->a, t->b, t->c };

		if (t->group != model->cfg.seg.segment)
			continue;
		nseg++;
		for (k = 0; k < 3; k++) {
			const float *p = m->v[idx[k]].p;
			int r;

			if (fabsf(p[0] - model->cfg.seg.from) > 1e-4f)
				continue;
			for (r = 0; r < nring; r++)
				if (fabsf(ring[r][0] - p[1]) < 1e-4f &&
				    fabsf(ring[r][1] - p[2]) < 1e-4f)
					break;
			if (r == nring && nring < 64) {
				ring[nring][0] = p[1];
				ring[nring][1] = p[2];
				nring++;
			}
		}
	}
	ring_c[0] = ring_c[1] = 0;
	for (i = 0; i < nring; i++) {
		ring_c[0] += ring[i][0] / (float)nring;
		ring_c[1] += ring[i][1] / (float)nring;
	}
	/* round the centre: the fan's triangles in order */
	for (i = 1; i < nring; i++)
		for (k = i; k > 0; k--) {
			float a = atan2f(ring[k - 1][0] - ring_c[0],
					 ring[k - 1][1] - ring_c[1]);
			float b = atan2f(ring[k][0] - ring_c[0],
					 ring[k][1] - ring_c[1]);
			float t0, t1;

			if (b >= a)
				break;
			t0 = ring[k][0];
			t1 = ring[k][1];
			ring[k][0] = ring[k - 1][0];
			ring[k][1] = ring[k - 1][1];
			ring[k - 1][0] = t0;
			ring[k - 1][1] = t1;
		}
	bar_vcap = model->ov_cap + 8 * 65;
	bar_tcap = model->ot_cap + 8 * 64;
	bar_v = st_alloc((size_t)bar_vcap * sizeof(*bar_v));
	bar_t = st_alloc((size_t)bar_tcap * sizeof(*bar_t));
	if (!bar_v || !bar_t) {
		st_free(bar_v);
		st_free(bar_t);
		bar_v = NULL;
		bar_t = NULL;
		x7m_free(model);
		model = NULL;
		return -1;	/* tried again next time */
	}
	return 0;
}

/* the bar for the numbers of D */
static void bar_segments(void)
{
	struct x7m_share sh[NCAT];
	int n = 0, i, k;

	if (bar_seq == D.seq)
		return;
	bar_seq = D.seq;
	for (i = 0; i < C_FREE; i++)
		if (cat_of_model[i] >= 0 && D.total) {
			/* the bar's used part stays statvfs's used: what
			 * no category explains is drawn next to Free, in
			 * System's stretch, and named on the front */
			uint64_t b = D.bytes[i] + (i == C_SYSTEM ? D.unseen : 0);

			sh[n].category = cat_of_model[i];
			sh[n].share = (float)((double)b / (double)D.total);
			n++;
		}
	if (x7m_segments(model, n ? sh : NULL, n, &seg_out)) {
		seg_out.ntris = 0;
		seg_out.nverts = 0;
	}
	/* the stretches are made in the model's category order, one per
	 * category with a share; ours is the same order */
	nslot = 0;
	first_cat = last_cat = -1;
	for (k = 0; k < model->cfg.seg.ncat; k++) {
		int c = -1;
		float share = -1;

		for (i = 0; i < C_FREE; i++)
			if (cat_of_model[i] == k)
				c = i;
		for (i = 0; i < n; i++)
			if (sh[i].category == k)
				share = sh[i].share;
		if (!n)
			share = model->cfg.seg.cat[k].preview;
		if (!(share > 0) || c < 0)
			continue;
		slot_cat[nslot++] = c;
		if (first_cat < 0)
			first_cat = c;
		last_cat = c;
	}
	for (i = 0; i < NCAT; i++)
		span[i][0] = span[i][1] = 0;
	for (k = 0; k < nslot; k++) {
		float a = 1e30f, b = -1e30f;

		for (i = k * nseg; i < (k + 1) * nseg && i < seg_out.ntris;
		     i++) {
			const struct x7_tri *t = &seg_out.t[i];
			uint16_t idx[3] = { t->a, t->b, t->c };
			int j;

			for (j = 0; j < 3; j++) {
				float x = seg_out.v[idx[j]].p[0];

				a = fminf(a, x);
				b = fmaxf(b, x);
			}
		}
		span[slot_cat[k]][0] = a;
		span[slot_cat[k]][1] = b;
	}
	free_end = last_cat >= 0 &&
		   span[last_cat][1] < model->cfg.seg.to - 1e-3f;
	free_col = RGB(0x31, 0x34, 0x39);
	free_flags = 0;
	for (i = 0; i < seg_out.ntris; i++) {
		const struct x7_tri *t = &seg_out.t[i];
		int j;

		for (j = 0; j < model->cfg.seg.nfree; j++)
			if (t->group == model->cfg.seg.free_group[j]) {
				free_col = t->color;
				free_flags = t->flags;
				i = seg_out.ntris;
				break;
			}
	}
}

/* a flat cap at x over the ring, facing +x (dir 1) or -x, moved by off */
static void add_cap(float x, int dir, float off, uint16_t col, uint8_t fl)
{
	float U = (model->cfg.seg.to - model->cfg.seg.from) / 12.0f;
	float dy = off * DRAWER_DY * U, dz = off * DRAWER_DZ * U;
	int base = bar.nverts, i;

	if (nring < 3 || bar.nverts + nring + 1 > bar_vcap ||
	    bar.ntris + nring > bar_tcap)
		return;
	bar_v[base].p[0] = x;
	bar_v[base].p[1] = ring_c[0] + dy;
	bar_v[base].p[2] = ring_c[1] + dz;
	bar_v[base].part = 0xFF;
	for (i = 0; i < nring; i++) {
		bar_v[base + 1 + i].p[0] = x;
		bar_v[base + 1 + i].p[1] = ring[i][0] + dy;
		bar_v[base + 1 + i].p[2] = ring[i][1] + dz;
		bar_v[base + 1 + i].part = 0xFF;
	}
	for (i = 0; i < nring; i++) {
		struct x7_tri *t = &bar_t[bar.ntris++];
		int ia = base + 1 + i, ib = base + 1 + (i + 1) % nring;
		/* the normal's x: (a - c) x (b - c) */
		float ay = ring[i][0] - ring_c[0], az = ring[i][1] - ring_c[1];
		float by = ring[(i + 1) % nring][0] - ring_c[0];
		float bz = ring[(i + 1) % nring][1] - ring_c[1];
		float nx = ay * bz - az * by;

		memset(t, 0, sizeof(*t));
		t->a = (uint16_t)base;
		t->b = (uint16_t)(nx * (float)dir > 0 ? ia : ib);
		t->c = (uint16_t)(nx * (float)dir > 0 ? ib : ia);
		t->color = col;
		t->flags = fl;
	}
	bar.nverts += nring + 1;
}

/* the bar with each category's drawer out by off[c] (0 in .. 1 out) */
static void bar_build(const float off[NCAT])
{
	float U = (model->cfg.seg.to - model->cfg.seg.from) / 12.0f;
	int i, k, c;

	bar.nverts = 0;
	bar.ntris = 0;
	bar.v = bar_v;
	bar.t = bar_t;
	bar.aspect = seg_out.aspect;
	bar.fallback = seg_out.fallback;
	if (seg_out.nverts > bar_vcap || seg_out.ntris > bar_tcap)
		return;
	memcpy(bar_v, seg_out.v, (size_t)seg_out.nverts * sizeof(*bar_v));
	memcpy(bar_t, seg_out.t, (size_t)seg_out.ntris * sizeof(*bar_t));
	bar.nverts = seg_out.nverts;
	bar.ntris = seg_out.ntris;
	for (i = 0; i < seg_out.ntris; i++) {
		struct x7_tri *t = &bar_t[i];
		uint16_t idx[3] = { t->a, t->b, t->c };

		c = -1;
		if (i < nslot * nseg)
			c = slot_cat[i / nseg];
		else if (t->group == model->cfg.seg.start_cap)
			c = first_cat;
		else if (t->group == model->cfg.seg.end_cap)
			c = last_cat;
		if (c < 0 || off[c] <= 0)
			continue;
		/* the triangles are independent: their vertices are theirs */
		for (k = 0; k < 3; k++) {
			bar_v[idx[k]].p[1] = seg_out.v[idx[k]].p[1] +
					     off[c] * DRAWER_DY * U;
			bar_v[idx[k]].p[2] = seg_out.v[idx[k]].p[2] +
					     off[c] * DRAWER_DZ * U;
		}
	}
	/* the ends a drawer leaves open, and the ends of its neighbours */
	for (k = 0; k < nslot; k++) {
		c = slot_cat[k];
		if (off[c] <= 0)
			continue;
		if (c != first_cat) {
			int nb = slot_cat[k - 1];

			add_cap(span[c][0], -1, off[c], cat_col[c], 0);
			add_cap(span[c][0], 1, off[nb], cat_col[nb], 0);
		}
		if (c != last_cat) {
			int nb = slot_cat[k + 1];

			add_cap(span[c][1], 1, off[c], cat_col[c], 0);
			add_cap(span[c][1], -1, off[nb], cat_col[nb], 0);
		} else if (free_end) {
			add_cap(span[c][1], -1, 0, free_col, free_flags);
		}
	}
	for (k = 0; k < 3; k++) {
		bar.bmin[k] = 1e30f;
		bar.bmax[k] = -1e30f;
	}
	for (i = 0; i < bar.nverts; i++)
		for (k = 0; k < 3; k++) {
			bar.bmin[k] = fminf(bar.bmin[k], bar_v[i].p[k]);
			bar.bmax[k] = fmaxf(bar.bmax[k], bar_v[i].p[k]);
		}
}

/* ------------------------------------------------------------ the page */

static struct shelf msh;		/* the Storage page's shelf */
static struct shelf_canvas legend;
static int pick = C_GAMES, was_pick = -1;
static float drawer_t = 1;		/* the slide, 0..1 */
static int scene_key = -1;		/* look and language it was set for */
static int scene_seq = -1, scene_pick = -1;
static int leg_ns = 20, leg_ss = 15;	/* the legend's text sizes */
static int leg_h, leg_row_h, leg_line1, leg_line2;
static char leg_size[NCAT][24];
static int leg_rect[NCAT][4];		/* each label's pill, on the canvas */

/* the shelf's look on a page of colour bg; the legend gap 0: the
 * shelf's own */
static const struct shelf_look *look_for(uint16_t bg, float gap)
{
	return shelf_look_theme(bg, gap);
}

/* the Games page's, as on the Games tab's lists: a ledge built into the
 * right wall, its end a little right of the list, its front covered by
 * the page from the hint row's band down */
static const struct shelf_look *look_game(void)
{
	return shelf_look_end(page_bg(), GAME_INSET, FOOT_Y / 2);
}

static int look_key(void)
{
	return theme_is_dark() * 64 + i18n_current();
}

/* the legend's measures for its text sizes */
static void legend_measure(void)
{
	int ad = (leg_ss + 3) / 4;	/* the size line's descent */

	leg_line1 = gfx_text_ascent(leg_ns);
	leg_line2 = leg_line1 + 3 + gfx_text_ascent(leg_ss);
	leg_row_h = leg_line2 + ad;
	leg_h = 2 * leg_row_h + 8 + 2 * 5;
}

struct legend_ctx {
	int cw;
	int colw[5], iw[NCAT];
	float space;
	char name[NCAT][48];
};

static void legend_draw(void *vctx)
{
	const struct legend_ctx *c = vctx;
	uint16_t name_ink = theme_is_dark() ? RGB(0xE4, 0xE6, 0xEE) :
					      RGB(40, 44, 56);
	uint16_t size_ink = theme_is_dark() ? RGB(0x9C, 0xA0, 0xAE) :
					      RGB(108, 114, 130);
	int n;

	for (n = 0; n < NCAT; n++) {
		int r = n / 5, k = n % 5, x, y, j;
		float fx = 10;
		uint16_t sw = n == C_FREE ? (theme_is_dark() ?
					     RGB(0x8C, 0x90, 0x9C) :
					     RGB(64, 68, 80)) : cat_col[n];

		for (j = 0; j < k; j++)
			fx += (float)c->colw[j] + c->space;
		x = (int)lroundf(fx);
		y = 5 + r * (leg_row_h + 8);
		leg_rect[n][0] = x - 10;
		leg_rect[n][1] = y - 6;
		leg_rect[n][2] = c->iw[n] + 20;
		leg_rect[n][3] = leg_row_h + 10;
		if (n == pick) {
			gfx_round_rect(x - 8, y - 4, c->iw[n] + 16,
				       leg_row_h + 6, 9, C_SEL);
		}
		gfx_round_rect(x, y + leg_line1 - gfx_text_ascent(leg_ns) + 3,
			       11, 11, 3, sw);
		gfx_text(x + 17, y + leg_line1 - gfx_text_ascent(leg_ns),
			 leg_ns, n == pick ? C_ACCENT : name_ink, c->name[n]);
		gfx_text(x + 17, y + leg_line2 - gfx_text_ascent(leg_ss),
			 leg_ss, size_ink, leg_size[n]);
	}
}

/* lay the columns out for the canvas width; 0 when they fit */
static int legend_layout(struct legend_ctx *c, int fit_names)
{
	int n, k, sum = 0;

	for (n = 0; n < NCAT; n++) {
		const char *nm = T(cats[n].name);

		if (fit_names)
			gfx_text_fit(c->name[n], sizeof(c->name[n]), leg_ns,
				     (c->cw - 20 - 4 * 8) / 5 - 17, nm);
		else
			snprintf(c->name[n], sizeof(c->name[n]), "%s", nm);
		c->iw[n] = 17 + (gfx_text_width(leg_ns, c->name[n]) >
				 gfx_text_width(leg_ss, leg_size[n]) ?
				 gfx_text_width(leg_ns, c->name[n]) :
				 gfx_text_width(leg_ss, leg_size[n]));
	}
	for (k = 0; k < 5; k++) {
		c->colw[k] = c->iw[k] > c->iw[k + 5] ? c->iw[k] : c->iw[k + 5];
		sum += c->colw[k];
	}
	c->space = (float)(c->cw - 20 - sum) / 4;
	return c->space < 12 ? -1 : 0;
}

/* the scene's geometry for the look and the language (the legend's text
 * sizes decide how deep the shelf is) */
static int scene_setup(void)
{
	float *pts;
	int n = model->mesh.nverts, i, cw, tries;

	if (scene_key == look_key() && msh.pic[0])
		return 0;
	pts = st_alloc((size_t)n * 3 * sizeof(float));
	if (!pts)
		return -1;
	for (i = 0; i < n; i++) {
		pts[3 * i] = model->mesh.v[i].p[0];
		pts[3 * i + 1] = model->mesh.v[i].p[1];
		pts[3 * i + 2] = model->mesh.v[i].p[2];
	}
	/* the names at 20 and the sizes at 15; a language whose names do
	 * not fit takes 16 and 12 */
	for (tries = 0; tries < 2; tries++) {
		struct legend_ctx c;

		leg_ns = tries ? 16 : 20;
		leg_ss = tries ? 12 : 15;
		legend_measure();
		cw = shelf_setup(&msh, pts, n, 30, 0.56f, 0, SCENE_Y, 320,
				 leg_h, (float)(5 + leg_row_h + 8) +
				 (float)leg_row_h / 2,
				 /* the owner's frame: the legend a little
				  * further from the bar, the shelf deeper */
				 look_for(main_bg(), LEGEND_GAP));
		if (cw <= 0)
			break;
		memset(&c, 0, sizeof(c));
		c.cw = cw;
		for (i = 0; i < NCAT; i++)
			/* the widest a size gets, in the language */
			size_str(leg_size[i], sizeof(leg_size[i]),
				 88800000000ULL);
		if (!legend_layout(&c, 0))
			break;
	}
	st_free(pts);
	if (cw <= 0)
		return -1;
	legend.w = cw;
	scene_key = look_key();
	scene_seq = scene_pick = -1;
	return 0;
}

/* the bar with the drawers where the slide has them */
static void bar_now(void)
{
	float off[NCAT] = { 0 };
	float e = ease_fosi(drawer_t);

	if (pick != C_FREE)
		off[pick] = e;
	if (was_pick >= 0 && was_pick != pick && was_pick != C_FREE)
		off[was_pick] = 1 - e;
	bar_build(off);
}

/* the shelf's picture and legend for the numbers and the pick */
static void scene_build(void)
{
	struct legend_ctx c;
	float off[NCAT] = { 0 };
	const struct x7_mesh *m = &bar;
	int i, cw = legend.w, redo[2][4], nredo = 0;

	if (scene_seq == D.seq && scene_pick == pick && msh.pic[0])
		return;
	/* only the pick moved: the legend changes in its two pills */
	if (scene_seq == D.seq && scene_pick >= 0 && msh.pic[0]) {
		memcpy(redo[0], leg_rect[scene_pick], sizeof(redo[0]));
		memcpy(redo[1], leg_rect[pick], sizeof(redo[1]));
		nredo = 2;
	}
	for (i = 0; i < NCAT; i++) {
		if (!D.have && i != C_FREE)
			snprintf(leg_size[i], sizeof(leg_size[i]), "%s", "...");
		else
			size_str(leg_size[i], sizeof(leg_size[i]), D.bytes[i]);
	}
	memset(&c, 0, sizeof(c));
	c.cw = cw;
	if (legend_layout(&c, 0))
		legend_layout(&c, 1);
	shelf_canvas_free(&legend);
	shelf_canvas_make(&legend, cw, leg_h, legend_draw, &c);
	legend.front_mid = (float)(5 + leg_row_h + 8) + (float)leg_row_h / 2;
	/* the shadows of the bar at rest, the picked drawer out */
	if (pick != C_FREE)
		off[pick] = 1;
	bar_build(off);
	{
#ifdef X7_HEADLESS
		long t0 = cpu_us();
#endif
		if (shelf_build(&msh, &m, 1, &legend, nredo ? redo : NULL,
				nredo) == 0) {
			scene_seq = D.seq;
			scene_pick = pick;
		}
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage build bar %ld us\n",
			cpu_us() - t0);
#endif
	}
}

static void draw_crumb_info(const char *s)
{
	gfx_text_right(630, 50, 12, C_INK2, s);
}

/* the shelf's front as the owner's Storage frame has it: the picked
 * category at the left (from x 10, y 344.5), what is used at the right
 * (right-aligned at 633, from y 330). The frame's text tops are the
 * tops gfx_text() takes. */
static void draw_front(void)
{
	char num[24], unit_s[96], buf[160], l2[160], l3[160], a[32], b[32];
	const char *unit;
	uint16_t ink2 = frame_ink2();
	int nw, uw, base, pct;

	/* "37.6" at 75 px and "GB used" at 25 px on one baseline */
	size_split(num, sizeof(num), &unit, D.used);
	nw = gfx_text_width(75, num);
	snprintf(buf, sizeof(buf), T("%s used"), unit);
	gfx_text_fit(unit_s, sizeof(unit_s), 25, 633 - 200 - nw, buf);
	uw = gfx_text_width(25, unit_s);
	base = 330 + gfx_text_ascent(75);
	gfx_text(633 - uw - nw, 330, 75, C_INK, num);
	gfx_text(633 - uw, base - gfx_text_ascent(25), 25, C_INK, unit_s);
	size_str(a, sizeof(a), D.total);
	size_str(b, sizeof(b), D.freeb);
	snprintf(buf, sizeof(buf), T("of %s · %s free"), a, b);
	gfx_text_right(633, 408, 12, ink2, buf);
#ifdef X7_HEADLESS
	{
		/* the test build says what the figure says, when it changes */
		static char last[320];
		char now[320];

		snprintf(now, sizeof(now), "%s%s | %s", num, unit_s, buf);
		if (strcmp(now, last)) {
			snprintf(last, sizeof(last), "%s", now);
			fprintf(stderr, "x7fe: storage front %s\n", now);
		}
	}
#endif

	/* the picked category: its colour, its name, two lines */
	size_str(a, sizeof(a), D.bytes[pick]);
	pct = D.total ? (int)((D.bytes[pick] * 100 + D.total / 2) / D.total) :
	      0;
	l3[0] = 0;
	if (!D.have && pick != C_FREE) {
		/* no result yet: how far the card is read (System too: all
		 * of used is not System's, it is only not counted yet) */
		state_text(l2, sizeof(l2), list_state(0), "");
#ifdef X7_HEADLESS
		{
			static char last[160];

			if (strcmp(last, l2)) {
				snprintf(last, sizeof(last), "%s", l2);
				fprintf(stderr, "x7fe: storage main %s\n", l2);
			}
		}
#endif
	} else {
		snprintf(l2, sizeof(l2), T("%s · %d%% of the card"), a, pct);
		if (pick == C_GAMES)
			snprintf(l3, sizeof(l3), i18n_ntr("%d games",
				 storscan_ngames(D.ss)), storscan_ngames(D.ss));
		else if (pick == C_SAVES) {
			size_str(a, sizeof(a), storscan_saves_bytes(D.ss));
			size_str(b, sizeof(b), storscan_states_bytes(D.ss));
			snprintf(l3, sizeof(l3), T("Saves %s · save "
						   "states %s"), a, b);
		} else if (pick != C_FREE && pick != C_SYSTEM)
			snprintf(l3, sizeof(l3), i18n_ntr("%d files",
				 (long)D.files[pick]), (int)D.files[pick]);
	}
	/* the left half keeps clear of the figure */
	gfx_round_rect(10, 346, 16, 16, 3, pick == C_FREE ?
		       (theme_is_dark() ? RGB(0x8C, 0x90, 0x9C) :
			RGB(64, 68, 80)) : cat_col[pick]);
	gfx_text_fit(buf, sizeof(buf), 16, 300, T(cats[pick].name));
	gfx_text(31, 345, 16, C_INK, buf);
	gfx_text_fit(buf, sizeof(buf), 12, 320, l2);
	gfx_text(10, 367, 12, ink2, buf);
	if (l3[0]) {
		gfx_text_fit(buf, sizeof(buf), 12, 320, l3);
		gfx_text(10, 381, 12, ink2, buf);
	}
	/* whatever is picked: space no category explains is never quiet
	 * (the System page says why) */
	if (D.have && D.unseen) {
		size_str(a, sizeof(a), D.unseen);
		snprintf(l2, sizeof(l2), T("Not accounted for: %s"), a);
		gfx_text_fit(buf, sizeof(buf), 12, 320, l2);
		gfx_text(10, 395, 12, C_INK, buf);
	}
#ifdef X7_HEADLESS
	{
		static uint64_t last_unseen = ~0ULL;

		if (D.have && D.unseen != last_unseen) {
			last_unseen = D.unseen;
			fprintf(stderr, "x7fe: storage unseen %llu skipped %u\n",
				(unsigned long long)D.unseen,
				(unsigned)storscan_skipped(D.ss));
		}
	}
#endif
}

/* the frame has nothing at the right of the breadcrumb: only while the
 * card is read, how far it is */
static void crumb_card(void)
{
	char buf[96];

	if (!D.scanning)
		return;
	snprintf(buf, sizeof(buf), T("Checking the card... %d%%"),
		 D.progress / 10);
	draw_crumb_info(buf);
}

static void storage_draw(struct page *p)
{
	struct r3d_item it;
#ifdef X7_HEADLESS
	long t0 = cpu_us();
	int sliding = drawer_t < 1;
#endif

	(void)p;
	data_open();
	if (!D.ss || model_load() || scene_setup()) {
		gfx_text_center(320, 238, 16, C_INK,
				T("The storage page could not be drawn."));
		return;
	}
	bar_segments();
	scene_build();
	bar_now();
	shelf_item(&msh, &it, &bar);
	shelf_draw(&msh, ease_fosi(drawer_t), &it, 1);
	gfx_set_clip(0, 0, 640, 480);
	draw_front();
	crumb_card();
	if (P.kind)
		draw_panel();
#ifdef X7_HEADLESS
	if (sliding)
		fprintf(stderr, "x7fe: storage frame %ld us\n", cpu_us() - t0);
#endif
}

static void pick_to(int c)
{
	if (c < 0 || c >= NCAT || c == pick)
		return;
	was_pick = pick;
	pick = c;
	drawer_t = 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage pick %s\n", cats[pick].id);
#endif
}

/* ------------------------------------------------- the category pages */

static int list_cat = C_MUSIC;		/* what the list page shows */

static const struct page_def pd_st_games, pd_st_saves, pd_st_files,
			     pd_st_info;

static void open_category(void)
{
	list_cat = pick;
	switch (pick) {
	case C_GAMES:
		nav_push(&pd_st_games, cats[pick].name);
		break;
	case C_SAVES:
		nav_push(&pd_st_saves, cats[pick].name);
		break;
	case C_BIOS:
	case C_SYSTEM:
		nav_push(&pd_st_info, cats[pick].name);
		break;
	case C_FREE:
		break;
	default:
		nav_push(&pd_st_files, cats[pick].name);
		break;
	}
}

static int storage_key(struct page *p, int k)
{
	(void)p;
	if (P.kind)
		return panel_key(k);
	switch (k) {
	case K_LEFT:
		pick_to(pick - 1);
		return 1;
	case K_RIGHT:
		pick_to(pick + 1);
		return 1;
	case K_UP:
		pick_to(pick - 5);
		return 1;
	case K_DOWN:
		pick_to(pick + 5);
		return 1;
	case K_A:
		if (D.ss && pick != C_FREE)
			open_category();
		return 1;
	case K_X:
		if (D.ss)
			open_clean();
		return 1;
	}
	return 0;
}

static int storage_hints(struct page *p, const char *const **l,
			 const char *const **n)
{
	/* A opens the picked category's page: OPEN (CONFIRM is for real
	 * confirmations only) */
	static const char *const letters[] = { HINT_DPAD_H, "X", "B", "A" };
	static const char *const labels[] = { N_("CATEGORY"), N_("OPTIONS"),
		N_("BACK"), N_("OPEN") };

	(void)p;
	if (P.kind)
		return panel_hints(l, n);
	*l = letters;
	*n = labels;
	return pick == C_FREE ? 3 : 4;
}

/* the scan, and the drawer's slide */
static int storage_anim(struct page *p, double dt)
{
	(void)p;
	if (data_tick() | busy_tick())
		ui_seq++;
	if (drawer_t < 1) {
		drawer_t += (float)(dt / DRAWER_S);
		if (drawer_t >= 1) {
			drawer_t = 1;
			was_pick = -1;
		}
		return 1;
	}
	return 0;
}

static void storage_build(struct page *p)
{
	(void)p;
	data_open();
}

static void storage_leave(struct page *p)
{
	(void)p;
	storage_release();
}

const struct page_def pd_storage = {
	.name = N_("Storage"),
	.build = storage_build,
	.key = storage_key,
	.draw = storage_draw,
	.hints = storage_hints,
	.anim = storage_anim,
	.bg = main_bg,
	.leave = storage_leave,
};

/* ------------------------------------------------------------ lists */

struct list {
	int n, sel, first;
};

static void list_clamp(struct list *l)
{
	if (l->sel >= l->n)
		l->sel = l->n - 1;
	if (l->sel < 0)
		l->sel = 0;
	if (l->first > l->sel)
		l->first = l->sel;
	if (l->first < l->sel - (LIST_ROWS - 1))
		l->first = l->sel - (LIST_ROWS - 1);
	if (l->first > l->n - LIST_ROWS)
		l->first = l->n - LIST_ROWS;
	if (l->first < 0)
		l->first = 0;
}

/* Up/Down a row, L2/R2 a screen; 1 used */
static int list_key(struct list *l, int k)
{
	if (k == K_UP)
		l->sel--;
	else if (k == K_DOWN)
		l->sel++;
	else if (k == K_L2)
		l->sel -= LIST_ROWS;
	else if (k == K_R2)
		l->sel += LIST_ROWS;
	else
		return 0;
	list_clamp(l);
	return 1;
}

/* the 4 px track that says where the list is */
static void list_track(const struct list *l, int x)
{
	int h = ROW_H * LIST_ROWS - 4, th, ty;

	if (l->n <= LIST_ROWS)
		return;
	gfx_round_rect(x, LIST_Y + 2, 4, h, 2, C_SURFACE);
	th = h * LIST_ROWS / l->n;
	if (th < 18)
		th = 18;
	ty = LIST_Y + 2 + (h - th) * l->first / (l->n - LIST_ROWS);
	gfx_round_rect(x, ty, 4, th, 2, C_INK3);
}

/* one row: the title and a line under it, the size at the right with a
 * bar under it as long as it is next to the biggest */
static void list_row(int x0, int x1, int y, int picked, const char *title,
		     const char *sub, uint64_t bytes, uint64_t big,
		     uint16_t col)
{
	char sz[32], buf[200];
	int sw, bw = 72, bx = x1 - 12 - bw, len;

	size_str(sz, sizeof(sz), bytes);
	sw = gfx_text_width(16, sz);
	if (picked)
		gfx_round_rect(x0, y + 2, x1 - x0, ROW_H - 4, 10, C_SEL);
	gfx_text_fit(buf, sizeof(buf), 16, x1 - x0 - 24 - (sw > bw ? sw : bw) -
		     12, title);
	gfx_text(x0 + 12, y + 5, 16, picked ? C_ACCENT : C_INK, buf);
	gfx_text_fit(buf, sizeof(buf), 12, x1 - x0 - 24 - bw - 12, sub);
	gfx_text(x0 + 12, y + 23, 12, picked ? C_ACCENT : C_INK2, buf);
	gfx_text_right(x1 - 12, y + 5, 16, picked ? C_ACCENT : C_INK, sz);
	gfx_round_rect(bx, y + 27, bw, 5, 2, picked ? C_PANEL : C_SURFACE);
	len = big ? (int)((double)bw * (double)bytes / (double)big + 0.5) : 0;
	if (len < 4)
		len = 4;
	if (len > bw)
		len = bw;
	gfx_round_rect(bx, y + 27, len, 5, 2, col);
}

/* what a list with no rows is: nothing read yet (or a scan checking a
 * category that may not be empty any more), a card that cannot be read,
 * or a category truly empty. A list is never just blank. */
static int list_state(int rows)
{
	if (rows > 0)
		return LS_ROWS;
	if (!D.ss || (!D.have && !D.scanning))
		return LS_NOREAD;
	if (!D.have || D.scanning)
		return LS_CHECKING;
	return LS_EMPTY;
}

/* "Checking the card... 40%", or why there is nothing */
static void state_text(char *buf, size_t n, int st, const char *empty)
{
	if (st == LS_CHECKING)
		snprintf(buf, n, T("Checking the card... %d%%"),
			 D.progress / 10);
	else if (st == LS_NOREAD)
		snprintf(buf, n, "%s", T("The card could not be read."));
	else
		snprintf(buf, n, "%s", st == LS_EMPTY ? empty : "");
}

static int list_visit;		/* bumped each time a sub-page opens */

#ifdef X7_HEADLESS
/* the test build says what each page's list shows, when it changes */
static void log_list(const char *page, int st, int rows)
{
	static const char *const names[] = { "rows", "checking", "noread",
		"empty" };
	static char last[64];
	char now[64];

	snprintf(now, sizeof(now), "%s %s rows=%d visit=%d", page, names[st],
		 rows, list_visit);
	if (strcmp(now, last)) {
		snprintf(last, sizeof(last), "%s", now);
		fprintf(stderr, "x7fe: storage list %s\n", now);
	}
}
#endif

/* the list area's state when it has no rows to draw; cx its centre */
static void list_status(int cx, const char *page, int rows,
			const char *empty)
{
	char buf[160];
	int st = list_state(rows);

#ifdef X7_HEADLESS
	log_list(page, st, rows);
#else
	(void)page;
#endif
	if (st == LS_ROWS)
		return;
	state_text(buf, sizeof(buf), st, empty);
	gfx_text_center(cx, 238, 16, C_INK2, buf);
}

/* ------------------------------------------------------------ Games */

static struct list gl;			/* the Games page's list */
static int gl_games;			/* its rows that are games (Saves has
					   one more: the saves of no game) */
static int *gidx;			/* its rows: indices of the result */
static int gidx_seq = -1;
static char gsel_file[192];		/* the picked game, kept by file */
static int saves_view;			/* the rows are Saves' (by game) */

struct sort_key {
	uint64_t key;
	int idx;
};

static int by_key_desc(const void *a, const void *b)
{
	const struct sort_key *x = a, *y = b;

	if (x->key != y->key)
		return x->key < y->key ? 1 : -1;
	return x->idx - y->idx;
}

/* the rows for the result: Games biggest first (the scan's order), or
 * the games with saves, the most first */
static void games_rows(void)
{
	struct stors_game g;
	int n, i;

	if (gidx_seq == D.seq * 2 + saves_view && gidx)
		return;
	if (!gidx)
		gidx = st_alloc(STORS_MAX_GAMES * sizeof(int));
	if (!gidx) {
		gl_games = 0;	/* no rows to index (tried again next frame) */
		return;
	}
	gidx_seq = D.seq * 2 + saves_view;
	n = D.ss ? storscan_ngames(D.ss) : 0;
	gl.n = 0;
	for (i = 0; i < n && gl.n < STORS_MAX_GAMES; i++) {
		if (game_view(i, &g))
			continue;
		if (saves_view && !(g.save_bytes + g.state_bytes))
			continue;
		gidx[gl.n++] = i;
	}
	if (saves_view && gl.n > 1) {
		/* the most first, the scan's order among equals */
		struct sort_key *v = st_alloc((size_t)gl.n * sizeof(*v));

		if (v) {
			for (i = 0; i < gl.n; i++) {
				game_view(gidx[i], &g);
				v[i].key = g.save_bytes + g.state_bytes;
				v[i].idx = gidx[i];
			}
			qsort(v, (size_t)gl.n, sizeof(*v), by_key_desc);
			for (i = 0; i < gl.n; i++)
				gidx[i] = v[i].idx;
			st_free(v);
		}
	}
	gl_games = gl.n;
	/* the picked game stays picked */
	for (i = 0; i < gl.n; i++) {
		if (game_view(gidx[i], &g))
			continue;
		if (!strcmp(g.file, gsel_file)) {
			gl.sel = i;
			break;
		}
	}
	list_clamp(&gl);
}

static int games_picked(struct stors_game *g)
{
	if (!gidx || gl.n <= 0 || gl.sel >= gl_games)
		return -1;
	return game_view(gidx[gl.sel], g);
}

/* the picked game's media on its own shelf */
static struct shelf gsh;
static struct shelf_mesh gpm;		/* its media, posed */
static char gsh_file[192];		/* the game it was built for */
static int gsh_key = -1, gsh_sys = -1, gsh_game = -1, gsh_model;

static void gmesh_free(void)
{
	shelf_pose_free(&gpm);
	gsh_model = 0;
}

/* the media of system sys, leaning back 9 degrees and turned 24, standing
 * on y = 0 (gamespage.py's posed_disc()) */
static int gmesh_pose(int sys)
{
	struct x7_system *s = games_model(sys);

	gmesh_free();
	if (!s || shelf_pose(&gpm, &s->media, 9.0f, -24.0f))
		return -1;
	gsh_model = 1;
	return 0;
}

/* the column's scene for the picked game */
static void game_scene(const struct stors_game *g)
{
	static const float box[8 * 3] = {
		-6, 0, -0.5f, 6, 0, -0.5f, -6, 9, -0.5f, 6, 9, -0.5f,
		-6, 0, 0.5f, 6, 0, 0.5f, -6, 9, 0.5f, 6, 9, 0.5f,
	};
	const struct x7_mesh *m = &gpm.m;
	float *pts;
	int sys = -1, game = -1;

	if (gsh_key == look_key() && !strcmp(gsh_file, g ? g->file : "") &&
	    gsh.pic[0])
		return;
	gsh_key = look_key();
	snprintf(gsh_file, sizeof(gsh_file), "%s", g ? g->file : "");
	gmesh_free();
	if (g && !map_game(g, &sys, &game))
		gmesh_pose(sys);
	gsh_sys = sys;
	gsh_game = game;
	if (gsh_model) {
		pts = shelf_points(&gpm);
		if (!pts)
			return;
		shelf_setup(&gsh, pts, gpm.m.nverts, 16, 0.62f, GAME_X,
			    SCENE_Y, 320 - GAME_X, 0, 0, look_game());
		shelf_points_free(pts);
		{
#ifdef X7_HEADLESS
			long t0 = cpu_us();
#endif
			shelf_build(&gsh, &m, 1, NULL, NULL, 0);
#ifdef X7_HEADLESS
			fprintf(stderr, "x7fe: storage build game %ld us\n",
				cpu_us() - t0);
#endif
		}
	} else {
		/* no model for it: the shelf alone */
		shelf_setup(&gsh, box, 8, 16, 0.62f, GAME_X, SCENE_Y,
			    320 - GAME_X, 0, 0, look_game());
		shelf_build(&gsh, NULL, 0, NULL, NULL, 0);
	}
}

static void draw_game_column(const struct stors_game *g)
{
	char buf[200], v[48], sz[32];
	struct r3d_item it;
	uint16_t ink2 = ink_2nd();
	int P0, i, n = 0, tw, th, tx, tw2, tr;

	game_scene(g);
	if (gsh_model) {
		uint16_t tint, ref;

		shelf_item(&gsh, &it, &gpm.m);
		it.tex = games_label(gsh_sys, gsh_game, &tw, &th);
		if (!it.tex && games_label_state(gsh_sys, gsh_game) == 0 &&
		    games_label_load(gsh_sys, gsh_game))
			it.tex = games_label(gsh_sys, gsh_game, &tw, &th);
		if (!it.tex)
			it.tex = r3d_default_label(&tw, &th);
		it.tw = tw;
		it.th = th;
		if (colors_game_tint(gsh_sys, gsh_game, &tint, &ref)) {
			it.tint = tint;
			it.tint_ref = ref;
		}
		n = 1;
	}
	shelf_draw(&gsh, 1, &it, n);
	gfx_set_clip(0, 0, 640, 480);
	/* the ledge's front stops above the hint row, which sits on the page
	 * colour across the whole width (as on the Games tab's lists): drawn
	 * half on the list and half on the ledge, a hint had the edge running
	 * through its word */
	gfx_fill(2 * GAME_X, FOOT_Y, 640 - 2 * GAME_X, 480 - FOOT_Y,
		 gsh.look.page);
	if (!g)
		return;
	/* the text on the ledge's front, inside its box */
	P0 = gsh.panel_top;
	tx = gsh.face_x0 + GAME_PAD;
	tr = gsh.face_x1 - GAME_RIGHT;
	tw2 = tr - tx;
	gfx_text_fit(buf, sizeof(buf), 20, tw2, g->name);
	gfx_text(tx, P0 + 14, 20, C_INK, buf);
	gfx_text_fit(buf, sizeof(buf), 15, tw2, sys_name(g->sys));
	gfx_text(tx, P0 + 40, 15, ink2, buf);
	for (i = 0; i < 3; i++) {
		static const char *const lab[3] = { N_("Game files"),
			N_("Saves"), N_("Save states") };
		int y = P0 + 70 + 22 * i;

		if (i == 0) {
			size_str(v, sizeof(v), g->game_bytes);
		} else {
			size_str(sz, sizeof(sz), i == 1 ? g->save_bytes :
				 g->state_bytes);
			snprintf(v, sizeof(v), "%u · %s",
				 (unsigned)(i == 1 ? g->saves : g->states), sz);
		}
		gfx_text_fit(buf, sizeof(buf), 15,
			     tw2 - 8 - gfx_text_width(15, v), T(lab[i]));
		gfx_text(tx, y, 15, ink2, buf);
		gfx_text_right(tr, y, 15, C_INK, v);
	}
}

static void games_draw(struct page *p)
{
	struct stors_game g, pg;
	char sub[160], buf[200], sz[32];
	uint64_t big, total, none;
	int i, have_pg;

	(void)p;
	data_open();
	gfx_set_clip(0, 0, 640, 480);
	if (!D.ss) {
		list_status(200, "games", 0, "");
		return;
	}
	saves_view = 0;
	games_rows();
	/* the last row: the Games bytes of no game, so the rows add up to
	 * the Games total (it cannot be picked: it is no game) */
	none = D.have ? storscan_unmatched_bytes(D.ss) : 0;
	gl.n = gl_games + (none > 0);
	list_clamp(&gl);
	big = none;
	total = none;
	for (i = 0; i < gl_games; i++)
		if (!game_view(gidx[i], &g)) {
			uint64_t t = g.game_bytes + g.save_bytes +
				     g.state_bytes;

			big = t > big ? t : big;
			total += t;
		}
	have_pg = games_picked(&pg) == 0;
	if (have_pg)
		snprintf(gsel_file, sizeof(gsel_file), "%s", pg.file);
	draw_game_column(have_pg ? &pg : NULL);
	list_status(200, "games", gl.n, T("No games on the card"));
	for (i = gl.first; i < gl.n && i < gl.first + LIST_ROWS; i++) {
		if (i >= gl_games) {
			list_row(10, 390, LIST_Y + (i - gl.first) * ROW_H,
				 i == gl.sel, T("Files not matched to a game"),
				 T("Pictures, lists and tracks no game names"),
				 none, big, cat_col[C_GAMES]);
			continue;
		}
		if (game_view(gidx[i], &g))
			continue;
		snprintf(sub, sizeof(sub), "%s", sys_name(g.sys));
		list_row(10, 390, LIST_Y + (i - gl.first) * ROW_H, i == gl.sel,
			 g.name, sub, g.game_bytes + g.save_bytes +
			 g.state_bytes, big, cat_col[C_GAMES]);
	}
	list_track(&gl, 395);
	size_str(sz, sizeof(sz), total);
	snprintf(sub, sizeof(sub), i18n_ntr("%d games", gl_games), gl_games);
	snprintf(buf, sizeof(buf), "%s · %s", sub, sz);
	draw_crumb_info(D.scanning ? T("Checking the card...") : buf);
	if (P.kind)
		draw_panel();
}

static int games_key(struct page *p, int k)
{
	struct stors_game g;

	(void)p;
	if (P.kind)
		return panel_key(k);
	if (list_key(&gl, k)) {
		if (games_picked(&g) == 0)
			snprintf(gsel_file, sizeof(gsel_file), "%s", g.file);
		return 1;
	}
	if (k == K_X && games_picked(&g) == 0) {
		open_game_panel(&g);
		return 1;
	}
	if (k == K_A && games_picked(&g) == 0 && !saves_view) {
		int sys, game;

		if (!map_game(&g, &sys, &game))
			nav_open_game(sys, game);
		return 1;
	}
	return k == K_A || k == K_X;
}

static int games_hints(struct page *p, const char *const **l,
		       const char *const **n)
{
	static const char *const letters[] = { "X", "B", "A" };
	static const char *const labels[] = { N_("OPTIONS"), N_("BACK"),
		N_("OPEN") };
	struct stors_game g;

	(void)p;
	if (P.kind)
		return panel_hints(l, n);
	*l = letters;
	*n = labels;
	if (games_picked(&g)) {
		*l = letters + 1;
		*n = labels + 1;
		return 1;
	}
	/* A only for a game the Games page has */
	return gsh_sys >= 0 ? 3 : 2;
}

static int list_anim(struct page *p, double dt)
{
	(void)p;
	(void)dt;
	if (data_tick() | busy_tick())
		ui_seq++;
	return 0;
}

static void games_build(struct page *p)
{
	data_open();
	if (!p->built) {
		/* a fresh list: its rows are made again too. Kept, they
		 * were the reason a list opened a second time was empty
		 * (the rows were still "made" for this result, so its row
		 * count, just cleared, was never set again) */
		memset(&gl, 0, sizeof(gl));
		gsel_file[0] = 0;
		gidx_seq = -1;
		list_visit++;
	}
}

static const struct page_def pd_st_games = {
	.name = N_("Games"),
	.build = games_build,
	.key = games_key,
	.draw = games_draw,
	.hints = games_hints,
	.anim = list_anim,
	.bg = page_bg,
};

/* ------------------------------------------------------------ Saves */

static struct list sl;

/* the saves and states the scan gave to no game (PCSX4All names them
 * after the disc's id, which the card's file names do not say) */
static uint64_t saves_of_none(void)
{
	struct stors_game g;
	uint64_t sum = 0, all;
	int i;

	for (i = 0; i < gl_games; i++)
		if (!game_view(gidx[i], &g))
			sum += g.save_bytes + g.state_bytes;
	all = storscan_saves_bytes(D.ss) + storscan_states_bytes(D.ss);
	return all > sum ? all - sum : 0;
}

/* the Saves rows for the result: the games, then the saves of none,
 * then child mode's (docs/SECURITY.md 6.3: a sub-total of Saves) */
static void saves_rows(void)
{
	saves_view = 1;
	gl = sl;
	games_rows();
	gl.n = gl_games + (saves_of_none() > 0) +
	       (storscan_child_files(D.ss) > 0);
	list_clamp(&gl);
	sl = gl;
}

static void saves_draw(struct page *p)
{
	struct stors_game g;
	char sub[200], a[48], b[48];
	uint64_t big = 0, none, child;
	int i;

	(void)p;
	data_open();
	gfx_set_clip(0, 0, 640, 480);
	if (!D.ss) {
		list_status(320, "saves", 0, "");
		return;
	}
	saves_rows();
	none = saves_of_none();
	child = storscan_child_bytes(D.ss);
	big = none > child ? none : child;
	for (i = 0; i < gl_games; i++)
		if (!game_view(gidx[i], &g) &&
		    g.save_bytes + g.state_bytes > big)
			big = g.save_bytes + g.state_bytes;
	list_status(320, "saves", sl.n, T("No saves on the card"));
	for (i = sl.first; i < sl.n && i < sl.first + LIST_ROWS; i++) {
		if (i >= gl_games && (i > gl_games || !none)) {
			snprintf(sub, sizeof(sub),
				 i18n_ntr("%d file, kept apart; nothing here "
					  "deletes it", (long)storscan_child_files(
					  D.ss)), (int)storscan_child_files(D.ss));
			list_row(10, 620, LIST_Y + (i - sl.first) * ROW_H,
				 i == sl.sel, T("Child mode"), sub, child, big,
				 cat_col[C_SAVES]);
			continue;
		}
		if (i >= gl_games) {
			list_row(10, 620, LIST_Y + (i - sl.first) * ROW_H,
				 i == sl.sel, T("Saves of no game"),
				 T("Saves that match no game: disc-ID saves, "
				   "those of deleted games, files directly in "
				   "saves/"), none, big, cat_col[C_SAVES]);
			continue;
		}
		if (game_view(gidx[i], &g))
			continue;
		snprintf(a, sizeof(a), i18n_ntr("%d saves", (long)g.saves),
			 (int)g.saves);
		snprintf(b, sizeof(b), i18n_ntr("%d save states",
						 (long)g.states),
			 (int)g.states);
		snprintf(sub, sizeof(sub), "%s · %s, %s",
			 sys_name(g.sys), a, b);
		list_row(10, 620, LIST_Y + (i - sl.first) * ROW_H, i == sl.sel,
			 g.name, sub, g.save_bytes + g.state_bytes, big,
			 cat_col[C_SAVES]);
	}
	list_track(&sl, 625);
	size_str(a, sizeof(a), D.bytes[C_SAVES]);
	draw_crumb_info(D.scanning ? T("Checking the card...") : a);
	if (P.kind)
		draw_panel();
}

static int saves_key(struct page *p, int k)
{
	struct stors_game g;

	(void)p;
	if (P.kind)
		return panel_key(k);
	saves_rows();
	if (list_key(&gl, k)) {
		if (games_picked(&g) == 0)
			snprintf(gsel_file, sizeof(gsel_file), "%s", g.file);
		sl = gl;
		return 1;
	}
	sl = gl;
	if (k == K_X && games_picked(&g) == 0) {
		open_game_panel(&g);
		return 1;
	}
	return k == K_A || k == K_X;
}

static int saves_hints(struct page *p, const char *const **l,
		       const char *const **n)
{
	static const char *const letters[] = { "X", "B" };
	static const char *const labels[] = { N_("OPTIONS"), N_("BACK") };

	(void)p;
	if (P.kind)
		return panel_hints(l, n);
	*l = letters;
	*n = labels;
	if (!sl.n || sl.sel >= gl_games) {	/* X is for a game */
		*l = letters + 1;
		*n = labels + 1;
		return 1;
	}
	return 2;
}

static void saves_build(struct page *p)
{
	data_open();
	if (!p->built) {
		memset(&sl, 0, sizeof(sl));
		gsel_file[0] = 0;
		gidx_seq = -1;	/* the rows made again (games_build()) */
		list_visit++;
	}
}

static const struct page_def pd_st_saves = {
	.name = N_("Saves"),
	.build = saves_build,
	.key = saves_key,
	.draw = saves_draw,
	.hints = saves_hints,
	.anim = list_anim,
	.bg = page_bg,
};

/* --------------------------------------------- Photos, Music, ... */

static struct list fl;

/* an empty category in its own words */
static const char *files_empty(int c)
{
	switch (c) {
	case C_MUSIC:
		return N_("No music on the card");
	case C_VIDEO:
		return N_("No videos on the card");
	case C_PHOTOS:
		return N_("No photos or screenshots on the card");
	case C_BOOKS:
		return N_("No books on the card");
	default:
		return N_("No other files on the card");
	}
}

static void files_draw(struct page *p)
{
	int scan = cats[list_cat].scan, n, i;
	char sub[260], dir[200], when[32], sz[32];
	uint64_t big = 0;

	(void)p;
	data_open();
	gfx_set_clip(0, 0, 640, 480);
	if (!D.ss) {
		list_status(320, cats[list_cat].id, 0, "");
		return;
	}
	n = storscan_nitems(D.ss, scan);
	fl.n = n;
	list_clamp(&fl);
	for (i = 0; i < n; i++) {
		const struct stors_item *it = storscan_item(D.ss, scan, i);

		if (it && it->bytes > big)
			big = it->bytes;
	}
	list_status(320, cats[list_cat].id, n, T(files_empty(list_cat)));
	for (i = fl.first; i < n && i < fl.first + LIST_ROWS; i++) {
		const struct stors_item *it = storscan_item(D.ss, scan, i);
		const char *b;

		if (!it)
			continue;
		b = base_of(it->path);
		snprintf(dir, sizeof(dir), "X7DATA/%.*s",
			 b > it->path ? (int)(b - it->path - 1) : 0, it->path);
		if (list_cat == C_PHOTOS) {
			time_t t = (time_t)(it->mtime / 1000000000LL);
			struct tm tmv;

			if (localtime_r(&t, &tmv))
				strftime(when, sizeof(when), "%Y-%m-%d", &tmv);
			else
				when[0] = 0;
			snprintf(sub, sizeof(sub), "%s · %s", when, dir);
		} else {
			snprintf(sub, sizeof(sub), "%s", dir);
		}
		list_row(10, 620, LIST_Y + (i - fl.first) * ROW_H, i == fl.sel,
			 b, sub, it->bytes, big, cat_col[list_cat]);
	}
	list_track(&fl, 625);
	size_str(sz, sizeof(sz), D.bytes[list_cat]);
	draw_crumb_info(D.scanning ? T("Checking the card...") : sz);
}

static int files_key(struct page *p, int k)
{
	(void)p;
	return list_key(&fl, k);
}

static int files_hints(struct page *p, const char *const **l,
		       const char *const **n)
{
	static const char *const letters[] = { "B" };
	static const char *const labels[] = { N_("BACK") };

	(void)p;
	*l = letters;
	*n = labels;
	return 1;
}

static void files_build(struct page *p)
{
	data_open();
	if (!p->built) {
		memset(&fl, 0, sizeof(fl));
		list_visit++;
	}
}

static const struct page_def pd_st_files = {
	.name = N_("Music"),
	.build = files_build,
	.key = files_key,
	.draw = files_draw,
	.hints = files_hints,
	.anim = list_anim,
	.bg = page_bg,
};

/* ------------------------------------------------------- BIOS, System */

static void info_draw(struct page *p)
{
	char buf[200], sz[32], cnt[64];
	const char *text;
	int y;

	(void)p;
	data_open();
	gfx_set_clip(0, 0, 640, 480);
	if (list_cat == C_BIOS)
		text = T("BIOS files are the start-up programs of the consoles "
			 "themselves. Some emulators need them to run games of "
			 "those systems, so removing them can stop those games "
			 "from starting. They are in X7DATA/bios.");
	else
		text = T("X7 Game's own files: the settings, the emulators' "
			 "configurations, logs and caches in X7DATA/system, and "
			 "the space the card's file system keeps for itself. "
			 "To free space here, use Clear the cache in the Storage "
			 "page's options (X).");
	gfx_text(20, 90, 20, C_INK, T(cats[list_cat].name));
	y = gfx_text_para(20, 130, 15, 22, 600, C_INK, text);
	size_str(sz, sizeof(sz), D.bytes[list_cat]);
	if (D.have && D.ss) {
		snprintf(cnt, sizeof(cnt), i18n_ntr("%d files",
			 (long)D.files[list_cat]), (int)D.files[list_cat]);
		snprintf(buf, sizeof(buf), "%s · %s", sz, cnt);
	} else {
		/* nothing read yet: how far, not a number that is not
		 * the category's yet */
		state_text(buf, sizeof(buf), list_state(0), "");
		snprintf(sz, sizeof(sz), "%s", "...");
	}
#ifdef X7_HEADLESS
	log_list(cats[list_cat].id, D.have && D.ss ? LS_ROWS : list_state(0),
		 D.have && D.ss);
#endif
	gfx_text(20, y + 16, 16, ink_2nd(), buf);
	if (list_cat == C_SYSTEM && D.have && D.unseen) {
		char para[400];

		size_str(sz, sizeof(sz), D.unseen);
		snprintf(para, sizeof(para), T("Not accounted for: %s. The last "
					       "scan didn't finish or couldn't "
					       "read some files, so this space "
					       "is in no category."), sz);
		gfx_text_para(20, y + 52, 15, 22, 600, C_INK, para);
		size_str(sz, sizeof(sz), D.bytes[list_cat]);
	}
	draw_crumb_info(sz);
}

static int info_key(struct page *p, int k)
{
	(void)p;
	(void)k;
	return 0;
}

static const struct page_def pd_st_info = {
	.name = N_("BIOS"),
	.build = files_build,
	.key = info_key,
	.draw = info_draw,
	.hints = files_hints,
	.anim = list_anim,
	.bg = page_bg,
};

/* ------------------------------------------------------------ release */

void storage_release(void)
{
	int had = D.ss != NULL;

	/* a delete confirmed but not yet run (the tab left, a game started
	 * before its "Deleting..." frame came): it is done first, never
	 * dropped; a dry run still waiting is just dropped with its panel */
	if (P.busy == B_RUN && D.ss) {
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage delete finished on leaving\n");
#endif
		run_action();
	}
	/* a result is complete and only its cache is being written: the
	 * write is finished (a second at most), or the next visit would
	 * find no cache and show nothing until a whole new scan */
	if (D.ss && storscan_saving(D.ss)) {
		storscan_step(D.ss, 1000);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage cache written on leaving\n");
#endif
	}
	if (D.ss)
		storscan_close(D.ss);
	memset(&D, 0, sizeof(D));
	memset(&P, 0, sizeof(P));
	x7m_free(model);
	model = NULL;
	model_bad = 0;
	st_free(bar_v);
	st_free(bar_t);
	bar_v = NULL;
	bar_t = NULL;
	bar_seq = -1;
	shelf_free(&msh);
	shelf_canvas_free(&legend);
	scene_key = scene_seq = scene_pick = -1;
	drawer_t = 1;
	was_pick = -1;
	shelf_free(&gsh);
	gmesh_free();
	gsh_key = -1;
	gsh_file[0] = 0;
	st_free(gidx);
	gidx = NULL;
	gidx_seq = -1;
	gl_games = 0;
#ifdef X7_HEADLESS
	if (had)
		fprintf(stderr, "x7fe: storage released held=%ld shelf=%ld\n",
			st_held, shelf_bytes());
#endif
	(void)had;
}
