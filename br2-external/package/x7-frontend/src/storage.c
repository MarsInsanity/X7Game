// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * storage - the Storage pages, see storage.h. The layout follows the
 * mock-ups in docs/mockups/settings/ (docs/STORAGE-PAGE-HANDOFF.md); the
 * breadcrumb and the panels are the frontend's own (nav.c, options.c).
 *
 * Right to left (docs/RTL-PLAN.md 2.5, D2) the main page is usage.c's,
 * which mirrors itself; the Games and Photos pages swap their columns (the
 * list at the right, the shelf with the game or the photo at the left, its
 * ledge's end mirrored by shelf.c, the model and the photo not flipped);
 * the panels and the info pages put their text at the start side.
 */
/* rtl: mirrored */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "colors.h"
#include "ease.h"
#include "frame.h"
#include "games.h"
#include "dialog.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "listkit.h"
#include "frameclock.h"
#include "mirror.h"
#include "motion.h"
#include "page.h"
#include "r3d.h"
#include "ripple.h"
#include "security.h"
#include "setmodel.h"
#include "setpages.h"
#include "settings.h"
#include "shelf.h"
#include "storage.h"
#include "storscan.h"
#include "sysinfo.h"
#include "theme.h"
#include "thumb.h"
#include "toast.h"
#include "usage.h"
#include "usbxfer.h"
#include "views.h"
#include "x7alloc.h"

#define MODEL_FILE	"/usr/share/x7game/frontend/models/settings/storage.x7m"
#define SCENE_Y		USAGE_SCENE_Y	/* the shelf from screen row 74 down */
#define STEP_MS		4	/* the scan's share of a frame */
#define KEEP_STATES	3	/* "Delete old save states" keeps these */
#define PANEL_X		90	/* the panels: options.c's */
#define PANEL_W		460
#define LIST_Y		LK_Y	/* the lists: rows of ROW_H from here */
/* the lists' rows: the list views' roomy ones (listkit.h) */
static const struct lk_rows *const LR = &lk_rows48;
#define ROW_H		(LR->row_h)
#define LIST_ROWS	(LR->rows)
/* the Games page's front starts at this screen row at most: the name, the
 * system and the three sizes fit above its foot (FOOT_Y); a model too
 * tall for it is made smaller (shelf_setup_room()) */
#define GAME_PANEL_MAX	300
#define GAME_X		202	/* the Games page's shelf column, frame px */
#define GAME_INSET	4	/* its ledge's end, frame px into the column */
#define FOOT_Y		USAGE_FOOT_Y	/* the hint row's band starts here
					   (hints.c: 450..470) */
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

/* the main page is usage.c's (the bar, the shelf, the legend, the front):
 * the parts are the categories, in their own colours and places */
static const struct usage_part st_parts[NCAT] = {
	{ "games", NULL, N_("Games"), "games" },
	{ "saves", NULL, N_("Saves"), "saves" },
	{ "music", NULL, N_("Music"), "music" },
	{ "video", NULL, N_("Video"), "video" },
	{ "photos", NULL, N_("Photos"), "photos" },
	{ "ebooks", NULL, N_("Books"), "ebooks" },
	{ "bios", NULL, N_("BIOS"), "bios" },
	{ "other", NULL, N_("Other"), "other" },
	{ "system", NULL, N_("System"), "system" },
	{ "free", NULL, N_("Free"), "free" },
};

/* ------------------------------------------------------------ memory */

static long st_held;		/* bytes this module holds (shelf.c counts
				   its own) */

static void *st_alloc(size_t n)
{
	/* x7alloc.h: the counted, uint64_t-aligned block (struct sort_key's
	 * key is one) */
	return x7_alloc(n, &st_held);
}

static void st_free(void *q)
{
	x7_free(q, &st_held);
}

/* ------------------------------------------------------------ the data */

/* what a delete took away, until the next scan says so itself */
#define GONE_MAX	16
#define GONE_GAME	4
/* (its child mode copies: not STORS_DEL_CHILD's bit, which is GONE_GAME's) */
#define GONE_CSAVES	8
#define GONE_CSTATES	16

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
		int what;	/* GONE_GAME | STORS_DEL_SAVES | ..._STATES |
				   GONE_CSAVES | GONE_CSTATES */
	} gone[GONE_MAX];
	int ngone;
	int child_gone;		/* "Delete all child mode saves" done */
} D;

/* what a page shows where its list (or its numbers) would be: see
 * list_state() */
enum { LS_ROWS, LS_CHECKING, LS_NOREAD, LS_EMPTY };
static int list_state(int rows);
static void state_text(char *buf, size_t n, int st, const char *empty);
static int photo_tick(void);
static int photo_pending(void);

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
	D.ngone = D.child_gone = 0;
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
		D.ngone = D.child_gone = 0;
		refresh();
	}
	/* the walk is over: the result is complete, whatever is left of
	 * its cache write goes on behind the pages (D.scanning is "the
	 * card is being read", never "a file is being written") */
	if (D.scanning && (!storscan_scanning(D.ss) ||
			   storscan_saving(D.ss))) {
		D.scanning = 0;
		D.have = 1;
		D.ngone = D.child_gone = 0;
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
			if (D.gone[k].what & GONE_CSAVES) {
				g->child_save_bytes = 0;
				g->child_saves = 0;
			}
			if (D.gone[k].what & GONE_CSTATES) {
				g->child_state_bytes = 0;
				g->child_states = 0;
			}
		}
	if (D.child_gone) {
		g->child_save_bytes = g->child_state_bytes = 0;
		g->child_saves = g->child_states = 0;
	}
	return 0;
}

/* child mode's saves as the pages show them: none once all went */
static uint64_t child_bytes(void)
{
	return D.ss && !D.child_gone ? storscan_child_bytes(D.ss) : 0;
}

static uint32_t child_files(void)
{
	return D.ss && !D.child_gone ? storscan_child_files(D.ss) : 0;
}

/* The delete actions are a parent's. Storage is inside Settings, which
 * child mode hides, so this never shows; it is refused all the same,
 * should a way in ever open (the test build can say child mode is on) */
static int child_mode(void)
{
#ifdef X7_HEADLESS
	if (getenv("X7FE_STOR_CHILDMODE"))
		return 1;
#endif
	return sec_child_on();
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

static void size_str(char *dst, size_t n, uint64_t bytes)
{
	sysinfo_size(dst, n, (unsigned long long)bytes);
}

static const char *base_of(const char *path)
{
	const char *b = strrchr(path, '/');

	return b ? b + 1 : path;
}

/* the shown system and game a scanned game is, 0 found. The game is found
 * by its entry key (the scan's file below the system's folder: a file, or
 * a sub-folder that is one game); the folder it is in is opened, and its
 * place is in that folder's list. A sub-folder that sorts games (a
 * category) is no game here: it is not found, so nothing of it can be
 * deleted from this page - its games are the Games page's. */
static int map_game(const struct stors_game *g, int *sys, int *game)
{
	char pre[64];
	const char *key;
	int j, k;

	/* i18n: no */	/* a path, not text */
	snprintf(pre, sizeof(pre), "roms/%s/", g->sys);
	if (strncmp(g->file, pre, strlen(pre)))
		return -1;
	key = g->file + strlen(pre);
	for (j = 0; j < games_nshown(); j++) {
		const struct gsystem *s = games_get(j);

		if (!s || strcmp(s->folder, g->sys))
			continue;
		/* the folder's own key: a category is not the game its old key
		 * started (games_find() would say it is) */
		k = games_find_exact(j, key);
		if (k >= 0) {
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

/* ------------------------------------------------------------ panels */

/* the options panels and the confirmations, over any Storage page */
enum { P_NONE, P_CLEAN, P_GAME, P_CONFIRM, P_FILE, P_CGAME };
/* (A_CDEL_*: child mode's copies of a game, all of child mode's) */
enum { A_CACHE, A_OLD_STATES, A_DEL_GAME, A_DEL_STATES, A_DEL_ALL,
       A_DEL_FILE, A_CDEL_SAVES, A_CDEL_STATES, A_CDEL_ALL };

/* work that reads or writes the card while the frame waits: the panel
 * says so in a frame of its own first, the work runs at the next tick */
enum { B_NONE, B_CLEAN_DRY, B_GAME_DRY, B_RUN, B_FILE_DRY, B_CHILD_DRY };

static struct {
	int kind, sel;
	int action;			/* what the confirmation is for */
	struct stors_game g;		/* the game (a copy: the result can
					   change under the panel) */
	int g_sys, g_game;		/* its place on the Games page, -1 */
	int g_folder;			/* the game is a folder (its discs) */
	int g_refused;			/* the Games page would not delete it */
	char start[256];		/* g.start */
	struct stors_free cache, old;	/* the clean-ups' dry runs */
	struct stors_free gdry;		/* the game's saves/states dry run */
	uint64_t freed;			/* what the game's delete removed */
	struct stors_free sdry, tdry, gtdry;	/* what of its saves, its states,
					 * would go: the game panel's */
	struct stors_item it;		/* the file (a copy, as the game) */
	int it_cat;			/* its storscan category */
	int it_ok;			/* it can be deleted from here */
	struct stors_free fdry;		/* the file checked on the card */
	struct stors_free cdry;		/* child mode's files, counted */
	int busy, busy_drawn;		/* B_*: the "Counting..." frame is up */
} P;

/* row i of the open panel can be chosen */
static int row_on(int i)
{
	if (P.kind == P_CLEAN)
		return i ? P.old.files > 0 : P.cache.files > 0;
	if (P.kind == P_GAME) {
		if (i == 1)
			return P.tdry.files > P.tdry.thumbs;
		return P.g_sys >= 0 && !P.g_refused;
	}
	if (P.kind == P_FILE)
		return P.it_ok;
	if (P.kind == P_CGAME)
		return i ? P.tdry.files > P.tdry.thumbs : P.sdry.files > 0;
	return 1;
}

/* X on a file of Photos, Music, Video, Books or Other. Whether it can go
 * is what the delete itself would say (a dry run: a few look-ups): a
 * path cut in the list, an app's file, a folder of the system's under
 * another name, a link, show their Delete off rather than fail later */
static void open_file_panel(const struct stors_item *it, int cat)
{
	struct stors_free f;

	memset(&P, 0, sizeof(P));
	P.kind = P_FILE;
	P.it = *it;
	P.it_cat = cat;
	P.it_ok = !it->cut &&
		  storscan_delete_item(D.ss, cat, it->path, 1, &f) == 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage file panel ok=%d %s\n", P.it_ok,
		it->path);
#endif
}

/* "X7DATA/music/Album" for a file's path under /share */
static void folder_of(char *dst, size_t n, const char *path)
{
	const char *b = strrchr(path, '/');

	/* a file directly on the card is in X7DATA itself */
	snprintf(dst, n, "X7DATA/%.*s", b ? (int)(b - path) : 0, path);
	if (!b && n > 6)
		dst[6] = 0;
}

/* a file's time as the lists show it */
static void date_of(char *dst, size_t n, int64_t mtime_ns, int with_time)
{
	time_t t = (time_t)(mtime_ns / 1000000000LL);
	struct tm tmv;

	if (localtime_r(&t, &tmv))
		strftime(dst, n, with_time ? "%Y-%m-%d %H:%M" : "%Y-%m-%d",
			 &tmv);
	else if (n)
		dst[0] = 0;
}

static void open_clean(void)
{
	memset(&P, 0, sizeof(P));
	P.kind = P_CLEAN;
	/* what each would free is counted after a "Counting..." frame */
	P.busy = B_CLEAN_DRY;
}

/* the file that starts the game, as the Games page has it: its own saves
 * are named after it (the scan's key may be the folder's name) */
static void set_start(void)
{
	const struct ggame *l;
	int n = 0;

	if (P.g_sys < 0 || !(l = games_list(P.g_sys, &n)) || P.g_game >= n)
		return;
	/* (a file name is 255 bytes at most) */
	snprintf(P.start, sizeof(P.start), "%.255s",
		 base_of(l[P.g_game].file));
	P.g.start = P.start;
}

/* "Saves: 2 (8 KB)   Save states: 1 (4 KB)", a count of nothing left out */
static void saves_line(char *dst, size_t n)
{
	unsigned sn = P.sdry.files, tn = P.tdry.files - P.tdry.thumbs;
	char s1[32], s2[32], num[64];

	size_str(s1, sizeof(s1), P.sdry.bytes);
	size_str(s2, sizeof(s2), P.tdry.bytes);
	dst[0] = 0;
	if (sn && tn) {
		snprintf(dst, n, T("Saves: %u (%s)   Save states: %u (%s)"),
			 sn, s1, tn, s2);
	} else if (sn) {
		snprintf(num, sizeof(num), i18n_ntr("%d saves", (long)sn),
			 (int)sn);
		snprintf(dst, n, "%s (%s)", num, s1);
	} else if (tn) {
		snprintf(num, sizeof(num),
			 i18n_ntr("%d save states", (long)tn), (int)tn);
		snprintf(dst, n, "%s (%s)", num, s2);
	}
}

/* the panel's numbers: what of the game's saves and states a delete would
 * take now, not what the scan gave it */
static void game_dry(void)
{
	int c = P.kind == P_CGAME ? STORS_DEL_CHILD : 0;
	/* the parent's saves go only with the game */
	int gone = c ? 0 : STORS_DEL_GONE;

	storscan_delete_game_saves(D.ss, &P.g, c | gone | STORS_DEL_SAVES, 1,
				   &P.sdry);
	storscan_delete_game_saves(D.ss, &P.g, c | STORS_DEL_STATES, 1,
				   &P.tdry);
	/* the states that go when the game goes too */
	storscan_delete_game_saves(D.ss, &P.g, c | gone | STORS_DEL_STATES, 1,
				   &P.gtdry);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage %s panel saves=%u states=%u kept=%u "
		"frees=", c ? "child" : "game", (unsigned)P.sdry.files,
		(unsigned)(P.tdry.files - P.tdry.thumbs),
		(unsigned)(P.sdry.kept + P.gtdry.kept));
	if (c)
		fprintf(stderr, "%llu,%llu\n",
			(unsigned long long)P.sdry.bytes,
			(unsigned long long)P.tdry.bytes);
	else
		fprintf(stderr, "%llu,%llu,%llu\n",
			(unsigned long long)P.g.game_bytes,
			(unsigned long long)P.tdry.bytes,
			(unsigned long long)(P.g.game_bytes + P.sdry.bytes +
					     P.gtdry.bytes));
	{
		char line[200];

		saves_line(line, sizeof(line));
		fprintf(stderr, "x7fe: storage panel line [%s]\n", line);
	}
#endif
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
	if (!stat(path, &st)) {
		const char *ext = strrchr(g->file, '.');

		P.g_folder = S_ISDIR(st.st_mode);
		/* a playlist's row adds up its discs, which stay when it
		 * is deleted: offer to free no more than it does */
		if (!P.g_folder && ext && !strcasecmp(ext, ".m3u"))
			P.g.game_bytes = (uint64_t)st.st_size;
	}
	/* a category (a folder that sorts games, no game of its own) has no
	 * panel: its row adds up every game below it, and a delete here would
	 * take the save states of all of them. Its games are the Games
	 * page's (A opens it there) */
	if (P.g_folder && P.g_sys < 0) {
		memset(&P, 0, sizeof(P));
		return;
	}
	set_start();
	game_dry();
	P.g_refused = P.g_sys >= 0 &&
		      games_delete_kind(P.g_sys, P.g_game) < 0;
#ifdef X7_HEADLESS
	if (P.g_refused)
		fprintf(stderr, "x7fe: storage game panel refused\n");
#endif
	/* the safest choice that frees the most comes first */
	P.sel = row_on(0) ? 0 : row_on(1) ? 1 : 2;
}

/* X on a game of Saves > Child mode: its child copies, never the game */
static void open_cgame_panel(const struct stors_game *g)
{
	char rel[220], path[600];
	struct stat st;

	memset(&P, 0, sizeof(P));
	P.kind = P_CGAME;
	P.g = *g;
	if (map_game(g, &P.g_sys, &P.g_game))
		P.g_sys = P.g_game = -1;
	/* a category has no panel here either (open_game_panel()) */
	snprintf(rel, sizeof(rel), "/share/%s", g->file);
	path_of(path, sizeof(path), rel);
	if (P.g_sys < 0 && !stat(path, &st) && S_ISDIR(st.st_mode)) {
		memset(&P, 0, sizeof(P));
		return;
	}
	set_start();
	game_dry();
	P.sel = row_on(0) ? 0 : 1;
}

/* the confirmation's text says exactly what the choice does */
static void confirm_text(char *title, size_t tn, char *para, size_t pn,
			 const char **yes)
{
	char sz[32];
	/* saves and states: a state's picture goes with it, uncounted */
	uint32_t gn = P.gdry.files - P.gdry.thumbs;
	uint32_t cn = P.cdry.files - P.cdry.thumbs;

	/* the numbers are what the dry runs found on the card now. None of
	 * the saves would go: the delete is the game's alone, in the Games
	 * page's words (not the keep-the-saves choice's, which promises
	 * that they stay) */
	if (P.action == A_DEL_ALL && !gn) {
		snprintf(title, tn, "%s", T("Delete this game?"));
		if (P.g_folder)
			snprintf(para, pn, T("The folder \"%s\" and everything "
					     "in it are removed from X7DATA."),
				 base_of(P.g.file));
		else
			snprintf(para, pn, "%s",
				 T("The game file and its picture are removed "
				   "from X7DATA."));
		*yes = N_("Delete");
	} else switch (P.action) {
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
	case A_DEL_FILE: {
		char dir[220];

		/* the numbers are the file's as checked on the card now */
		size_str(sz, sizeof(sz), P.fdry.bytes);
		folder_of(dir, sizeof(dir), P.it.path);
		snprintf(title, tn, "%s", T("Delete this file?"));
		snprintf(para, pn, T("\"%s\" (%s) is removed from %s. This "
				     "cannot be undone."),
			 base_of(P.it.path), sz, dir);
		*yes = N_("Delete");
		break;
	}
	case A_DEL_STATES:
		size_str(sz, sizeof(sz), P.gdry.bytes);
		snprintf(title, tn, "%s", T("Delete its save states?"));
		snprintf(para, pn, i18n_ntr("\"%s\": its %d save state goes "
					    "(%s). The game, its saves and child "
					    "mode's saves stay.",
					    (long)gn),
			 P.g.name, (int)gn, sz);
		*yes = N_("Delete");
		break;
	/* child mode's: the numbers are the dry run's (P.cdry) */
	case A_CDEL_SAVES:
		size_str(sz, sizeof(sz), P.cdry.bytes);
		snprintf(title, tn, "%s", T("Delete its saves?"));
		snprintf(para, pn, i18n_ntr("\"%s\": its %d child mode save goes "
					    "(%s). Its save states, the game and "
					    "the saves made outside child mode "
					    "stay. This cannot be undone.",
					    (long)cn),
			 P.g.name, (int)cn, sz);
		*yes = N_("Delete");
		break;
	case A_CDEL_STATES:
		size_str(sz, sizeof(sz), P.cdry.bytes);
		snprintf(title, tn, "%s", T("Delete its save states?"));
		snprintf(para, pn, i18n_ntr("\"%s\": its %d child mode save state "
					    "goes (%s). Its saves, the game and "
					    "the saves made outside child mode "
					    "stay. This cannot be undone.",
					    (long)cn),
			 P.g.name, (int)cn, sz);
		*yes = N_("Delete");
		break;
	case A_CDEL_ALL:
		size_str(sz, sizeof(sz), P.cdry.bytes);
		snprintf(title, tn, "%s", T("Delete all child mode saves?"));
		snprintf(para, pn, i18n_ntr("Every file in X7DATA/saves-child "
					    "goes: %d file, %s (child mode's "
					    "saves, save states and screenshots). "
					    "The folder stays; the folders in it "
					    "go once empty. Saves made outside "
					    "child mode stay. This cannot be "
					    "undone.", (long)P.cdry.files),
			 (int)P.cdry.files, sz);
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
						    "undone.", (long)gn),
				 P.g.name, (int)gn, sz);
		else
			snprintf(para, pn, i18n_ntr("\"%s\": the game file, its "
						    "picture and %d save file or "
						    "save state (%s) are removed "
						    "from X7DATA. Child mode's "
						    "saves stay. This cannot be "
						    "undone.", (long)gn),
				 P.g.name, (int)gn, sz);
		*yes = N_("Delete");
		break;
	}
	/* what the dry run found that cannot be told to be this game's */
	{
		uint32_t kept = P.action >= A_CDEL_SAVES ? P.cdry.kept :
				P.action == A_DEL_STATES ||
				P.action == A_DEL_ALL ? P.gdry.kept : 0;
		size_t l = strlen(para);

		if (kept && l + 1 < pn) {
			para[l++] = '\n';
			snprintf(para + l, pn - l,
				 i18n_ntr("%d save file or save state stays: it "
					  "may belong to another game.",
					  (long)kept), (int)kept);
		}
	}
}

/* ---------------------------------------------------- the dialogs */

/* The open panel as an Android dialog (dialog.h), made again from P for
 * every draw and every key: the options are its rows (a note under each),
 * the confirmation its message with CANCEL and the action as buttons.
 * P.sel is the focus: a row, or the confirmation's button (0 CANCEL, the
 * negative one). A change of panel plays the opening again. */
static char pd_title[200], pd_msg[760], pd_note[3][72];
static long long panel_t0;
static int panel_last = -1;

/* a paragraph (a line of the message) added to pd_msg */
static void pd_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void pd_line(const char *fmt, ...)
{
	size_t o = strlen(pd_msg);
	va_list ap;

	if (o && o + 1 < sizeof(pd_msg))
		pd_msg[o++] = '\n';
	va_start(ap, fmt);
	vsnprintf(pd_msg + o, sizeof(pd_msg) - o, fmt, ap);
	va_end(ap);
}

static void panel_dlg(struct dlg *d)
{
	char s1[32];
	int i, key = P.kind * 1000 + P.action * 10 + (P.busy != 0);

	if (key != panel_last) {
		panel_last = key;
		panel_t0 = now_ms();
	}
	pd_msg[0] = 0;
	if (P.busy) {
		/* the card is being read or written: a card that says so */
		dlg_begin(d, P.busy == B_RUN ? T("Deleting...") :
			  T("Counting..."), NULL, DLG_NOANIM);
		return;
	}
	switch (P.kind) {
	case P_CLEAN: {
		const char *what[2] = { T("Clear the cache"),
					T("Delete old save states") };
		static const char *const none[2] = {
			N_("nothing to clear"), N_("nothing to delete") };
		const struct stors_free *f[2] = { &P.cache, &P.old };

		dlg_begin(d, T("Free up space"), NULL, 0);
		for (i = 0; i < 2; i++) {
			if (f[i]->files) {
				size_str(s1, sizeof(s1), f[i]->bytes);
				snprintf(pd_note[i], sizeof(pd_note[i]),
					 T("frees %s"), s1);
			} else {
				snprintf(pd_note[i], sizeof(pd_note[i]), "%s",
					 T(none[i]));
			}
			dlg_row(d, what[i], pd_note[i], !row_on(i));
		}
		break;
	}
	case P_GAME:
	case P_CGAME: {
		static const char *const rows[2][3] = {
			{ N_("Delete the game, keep its saves"),
			  N_("Delete its save states"),
			  N_("Delete the game, saves and states") },
			{ N_("Delete its saves"),
			  N_("Delete its save states"), NULL },
		};
		int child = P.kind == P_CGAME, nr = child ? 2 : 3;
		uint64_t frees[3];
		uint64_t sb = P.sdry.bytes, tb = P.tdry.bytes;
		unsigned kept = P.sdry.kept + P.gtdry.kept;
		char line[200];

		if (child) {
			frees[0] = sb;
			frees[1] = tb;
		} else {
			frees[0] = P.g.game_bytes;
			frees[1] = tb;
			frees[2] = P.g.game_bytes + sb + P.gtdry.bytes;
		}
		pd_line(T("System: %s"), sys_name(P.g.sys));
		if (!child)
			pd_line(T("File: %s"), base_of(P.g.file));
		saves_line(line, sizeof(line));
		if (line[0])
			pd_line("%s", line);
		if (P.kind == P_GAME && P.g_refused)
			pd_line("%s", T("This game cannot be deleted here. "
					"Delete it on a PC."));
		if (kept)
			pd_line(i18n_ntr("%d save file or save state stays: it "
					 "may belong to another game.",
					 (long)kept), (int)kept);
		snprintf(pd_title, sizeof(pd_title), "%s", P.g.name);
		dlg_begin(d, pd_title, pd_msg, 0);
		for (i = 0; i < nr; i++) {
			size_str(s1, sizeof(s1), frees[i]);
			snprintf(pd_note[i], sizeof(pd_note[i]), T("frees %s"),
				 s1);
			dlg_row(d, T(rows[child][i]),
				row_on(i) ? pd_note[i] : NULL, !row_on(i));
		}
		break;
	}
	case P_FILE: {
		char dir[220], when[32];

		folder_of(dir, sizeof(dir), P.it.path);
		size_str(s1, sizeof(s1), P.it.bytes);
		date_of(when, sizeof(when), P.it.mtime, 1);
		pd_line(T("Folder: %s"), dir);
		pd_line("%s · %s", s1, when);
		snprintf(pd_title, sizeof(pd_title), "%s", base_of(P.it.path));
		dlg_begin(d, pd_title, pd_msg, 0);
		snprintf(pd_note[0], sizeof(pd_note[0]), T("frees %s"), s1);
		dlg_row(d, T("Delete this file"),
			row_on(0) ? pd_note[0] : P.it.cut ?
			T("name too long") : T("protected"), !row_on(0));
		break;
	}
	case P_CONFIRM: {
		const char *yes;

		confirm_text(pd_title, sizeof(pd_title), pd_msg,
			     sizeof(pd_msg), &yes);
		dlg_begin(d, pd_title, pd_msg, DLG_DESTRUCTIVE);
		dlg_button(d, T("Cancel"));
		dlg_button(d, T(yes));
		break;
	}
	default:
		dlg_begin(d, NULL, NULL, 0);
		break;
	}
	d->t0 = panel_t0;
	dlg_focus(d, P.sel);
}

static void draw_panel(void)
{
	static struct dlg d;

	gfx_set_clip(0, 0, 640, 480);
	panel_dlg(&d);
	dlg_draw(&d);
	if (P.busy) {
		P.busy_drawn = 1;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage busy %d\n", P.busy);
#endif
	}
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
	char cur_folder[32] = "", sel_folder[32] = "";
	struct games_del d;

	/* the game's folder is the open one again (a page since then may
	 * have opened another); a game gone from the card is no delete */
	if (map_game(&P.g, &P.g_sys, &P.g_game)) {
		P.g_sys = P.g_game = -1;
		set_toast(T("This game is no longer on the card"));
		return -1;
	}
	if (cur_games && games_get(cur_sys))
		snprintf(cur_folder, sizeof(cur_folder), "%s",
			 games_get(cur_sys)->folder);
	if (games_get(sel_sys))
		snprintf(sel_folder, sizeof(sel_folder), "%s",
			 games_get(sel_sys)->folder);
	d.i = P.g_sys;
	d.g = P.g_game;
	d.name = P.g.name;
	if (games_delete_game(&d) == -2) {
		set_toast(d.msg);
		return -1;
	}
	P.g_sys = -1;		/* the shown indices moved */
	P.freed = d.freed;
	games_page_fix(cur_folder, sel_folder);
	if (d.rc == -3 || !quiet)
		set_toast(d.msg);
	if (d.rc == -3 && whole)
		return -1;
	return d.rc == -1;	/* 1: gone, gamelist.xml not updated */
}

/* After a delete under saves-child/: when the "Time's up" state
 * (docs/SECURITY.md 5.5) went with it, its resume record goes too, so the
 * game's next start in child mode does not wait for a state that is not
 * there. security.c's own sec_resume_done() clears it, given the game's
 * folder and entry as the launch gives them (its roms/ folder, its file's
 * name). A record whose game is not on the Games page (deleted, or
 * hidden) is left: security.c forgets it the first time the game starts,
 * as the state is not there. */
static void resume_check(void)
{
	const char *st = sec_resume_state();
	char share[600], phys[600], entry[G_ENTRY_MAX];
	const struct stors_game *g;
	const struct gsystem *gs = NULL;
	const char *rel;
	struct stat sb;
	size_t l;
	int sys = -1, game = -1, rc = -1;

	if (!st || !st[0] || !D.ss)
		return;
	/* the record says /share/...; the test build's root is elsewhere */
	path_of(share, sizeof(share), "/share");
	l = strlen(share);
	if (!strncmp(st, "/share/", 7)) {
		rel = st + 7;
		path_of(phys, sizeof(phys), st);
	} else if (!strncmp(st, share, l) && st[l] == '/') {
		rel = st + l + 1;
		snprintf(phys, sizeof(phys), "%s", st);
	} else {
		return;
	}
	if (strncmp(rel, "saves-child/", 12) || !lstat(phys, &sb))
		return;		/* not the child's, or still on the card */
	g = storscan_game(D.ss, storscan_child_game_of(D.ss, rel));
	if (g && !map_game(g, &sys, &game) && (gs = games_get(sys)) &&
	    !games_entry(sys, game, entry, sizeof(entry)))
		rc = sec_resume_done(gs->folder, entry);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage resume %s %s\n",
		rc == 1 ? "cleared" : "kept", rel);
#else
	(void)rc;
#endif
}

static void run_action(void)
{
	struct stors_free f;
	char sz[32], msg[240];
	int rc, gl_rc;

	/* a parent's action (child_mode()): refused, nothing touched */
	if (child_mode()) {
		set_toast(T("Not available in child mode"));
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage refused in child mode "
			"action=%d\n", P.action);
#endif
		return;
	}
	switch (P.action) {
	case A_DEL_FILE:
		/* the same checks as the dry run, again: the card may have
		 * changed under the confirmation */
		rc = storscan_delete_item(D.ss, P.it_cat, P.it.path, 0, &f);
		if (rc) {
			snprintf(msg, sizeof(msg), T("Could not delete %s"),
				 base_of(P.it.path));
		} else {
			gone_add(P.it.path, GONE_GAME);
			size_str(sz, sizeof(sz), f.bytes);
			snprintf(msg, sizeof(msg), T("Deleted %s: %s freed"),
				 base_of(P.it.path), sz);
			if (P.it_cat == STORS_SAVES)
				resume_check();
		}
		set_toast(msg);
		break;
	case A_CDEL_SAVES:
	case A_CDEL_STATES:
		rc = storscan_delete_game_saves(D.ss, &P.g, STORS_DEL_CHILD |
						(P.action == A_CDEL_SAVES ?
						 STORS_DEL_SAVES :
						 STORS_DEL_STATES), 0, &f);
		size_str(sz, sizeof(sz), f.bytes);
		if (P.action == A_CDEL_SAVES)
			snprintf(msg, sizeof(msg), rc ?
				 T("Could not delete every save: %s freed") :
				 T("Saves deleted: %s freed"), sz);
		else
			snprintf(msg, sizeof(msg), rc ?
				 T("Could not delete every save state: %s "
				   "freed") :
				 T("Save states deleted: %s freed"), sz);
		set_toast(msg);
		if (!rc)
			gone_add(P.g.file, P.action == A_CDEL_SAVES ?
				 GONE_CSAVES : GONE_CSTATES);
		resume_check();
		break;
	case A_CDEL_ALL:
		rc = storscan_delete_child_all(D.ss, 0, &f);
		if (!rc)	/* else the rescan shows what stayed */
			D.child_gone = 1;
		D.seq++;
		size_str(sz, sizeof(sz), f.bytes);
		snprintf(msg, sizeof(msg), rc ?
			 T("Could not delete every child mode save: %s freed") :
			 T("Child mode saves deleted: %s freed"), sz);
		set_toast(msg);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage child all left=%u\n",
			(unsigned)child_files());
#endif
		resume_check();
		break;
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
		/* a game only partly gone is not counted as freed */
		f.bytes = f.files = 0;
		if (delete_game_files(1, 0) >= 0) {
			gone_add(P.g.file, GONE_GAME);
			f.bytes = P.freed;
			f.files = 1;
		}
		break;
	case A_DEL_STATES:
		rc = storscan_delete_game_saves(D.ss, &P.g, STORS_DEL_STATES,
						0, &f);
		if (!rc)	/* else the rescan shows what stayed */
			gone_add(P.g.file, STORS_DEL_STATES);
		size_str(sz, sizeof(sz), f.bytes);
		snprintf(msg, sizeof(msg), rc ? T("Could not delete every save "
						  "state: %s freed") :
			 T("Save states deleted: %s freed"), sz);
		set_toast(msg);
		break;
	default:
		/* the game first: when it cannot go, its saves stay */
		f.bytes = f.files = 0;
		gl_rc = delete_game_files(1, 1);
		if (gl_rc < 0)
			break;	/* its toast says so; the rescan shows the rest */
		gone_add(P.g.file, GONE_GAME);
		rc = storscan_delete_game_saves(D.ss, &P.g, STORS_DEL_SAVES |
						STORS_DEL_STATES |
						STORS_DEL_GONE, 0, &f);
		if (!rc)
			gone_add(P.g.file,
				 STORS_DEL_SAVES | STORS_DEL_STATES);
		/* no save was its own: the game alone went */
		if (!rc && !gl_rc && !f.files) {
			f.bytes = P.freed;
			f.files = 1;
			size_str(sz, sizeof(sz), f.bytes);
			snprintf(msg, sizeof(msg), T("Deleted %s: %s freed"),
				 P.g.name, sz);
			set_toast(msg);
			break;
		}
		f.bytes += P.freed;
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
	int rc;

	if (!P.busy || !P.busy_drawn)
		return 0;
	switch (P.busy) {
	case B_CLEAN_DRY:
		storscan_clear_cache(D.ss, 1, &P.cache);
		storscan_delete_old_states(D.ss, KEEP_STATES, 1, &P.old);
		P.sel = row_on(0) ? 0 : 1;
		break;
	case B_GAME_DRY:
		rc = storscan_delete_game_saves(D.ss, &P.g,
				P.action == A_DEL_STATES ? STORS_DEL_STATES :
				STORS_DEL_SAVES | STORS_DEL_STATES |
				STORS_DEL_GONE, 1, &P.gdry);
		/* saves that cannot be read are not counted: no
		 * confirmation with a count too low (keeping them needs
		 * none; a name too long for the scan has none to count) */
		if (rc && P.action != A_DEL_GAME && P.g.key[0] &&
		    P.g.savedir[0]) {
			char msg[240];

			snprintf(msg, sizeof(msg), T("Could not delete %s"),
				 P.g.name);
			set_toast(msg);
			P.kind = P_NONE;
		}
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage dry action=%d files=%u "
			"bytes=%llu kept=%u\n", P.action,
			(unsigned)P.gdry.files,
			(unsigned long long)P.gdry.bytes,
			(unsigned)P.gdry.kept);
		{
			char title[128], para[600];
			const char *yes = NULL;

			confirm_text(title, sizeof(title), para, sizeof(para),
				     &yes);
			fprintf(stderr, "x7fe: storage says %.*s\n",
				(int)strcspn(para, "\n"), para);
		}
#endif
		break;
	case B_CHILD_DRY:
		/* what would go, counted on the card now; a saves-child/
		 * that is a link (or no folder): no confirmation at all */
		if (P.action == A_CDEL_ALL)
			rc = storscan_delete_child_all(D.ss, 1, &P.cdry);
		else
			rc = storscan_delete_game_saves(D.ss, &P.g,
							STORS_DEL_CHILD |
							(P.action == A_CDEL_SAVES ?
							 STORS_DEL_SAVES :
							 STORS_DEL_STATES), 1,
							&P.cdry);
		if (rc || !P.cdry.files) {
			char msg[240];

			snprintf(msg, sizeof(msg), T("Could not delete %s"),
				 "X7DATA/saves-child");
			set_toast(msg);
			P.kind = P_NONE;
		}
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage child dry action=%d rc=%d "
			"files=%u bytes=%llu kept=%u\n", P.action, rc,
			(unsigned)P.cdry.files,
			(unsigned long long)P.cdry.bytes,
			(unsigned)P.cdry.kept);
#endif
		break;
	case B_FILE_DRY:
		/* still there, still the category's, still a plain file: or
		 * no confirmation at all */
		if (storscan_delete_item(D.ss, P.it_cat, P.it.path, 1,
					 &P.fdry)) {
			char msg[240];

			snprintf(msg, sizeof(msg), T("Could not delete %s"),
				 base_of(P.it.path));
			set_toast(msg);
			P.kind = P_NONE;
		}
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage file dry ok=%d bytes=%llu %s\n",
			P.kind == P_CONFIRM, (unsigned long long)P.fdry.bytes,
			P.it.path);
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

/* child mode is on (child_mode()): the toast, the panel closed, 1 */
static int refuse_child(void)
{
	if (!child_mode())
		return 0;
	set_toast(T("Not available in child mode"));
	P.kind = P_NONE;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage refused in child mode\n");
#endif
	return 1;
}

/* "Delete all child mode saves": its confirmation, after a dry run */
static void open_child_all(void)
{
	memset(&P, 0, sizeof(P));
	if (refuse_child())
		return;
	P.kind = P_CONFIRM;
	P.action = A_CDEL_ALL;
	P.sel = 0;			/* Cancel first */
	P.busy = B_CHILD_DRY;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage confirm action=%d child all\n",
		P.action);
#endif
}

/* the buttons of an open panel; 1 used */
static int panel_key(int k)
{
	struct dlg d;

	if (P.busy)
		return 1;	/* the card is being read or written */
	/* the dialog's keys: Up and Down through the rows, Left and Right
	 * between the confirmation's buttons, A, B */
	panel_dlg(&d);
	switch (dlg_key(&d, k)) {
	case DLG_CANCEL:
		k = K_B;
		break;
	case DLG_SELECT:
	case DLG_PRESS:
		P.sel = d.pick;
		/* CANCEL is B */
		k = P.kind == P_CONFIRM && P.sel == 0 ? K_B : K_A;
		break;
	default:
		P.sel = d.focus;	/* (a move; or a key that is nothing) */
		return 1;
	}
	if (k == K_B) {
		/* a confirmation goes back to the panel it came from */
		if (P.kind == P_CONFIRM && P.action == A_DEL_FILE) {
			P.kind = P_FILE;
			P.sel = 0;
		} else if (P.kind == P_CONFIRM && P.action == A_CDEL_ALL) {
			P.kind = P_NONE;	/* it came from the list */
		} else if (P.kind == P_CONFIRM && P.action >= A_CDEL_SAVES) {
			P.kind = P_CGAME;
			P.sel = P.action - A_CDEL_SAVES;
		} else if (P.kind == P_CONFIRM && P.action >= A_DEL_GAME) {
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
	if (k != K_A)
		return 1;	/* the page under the panel waits */
	if (!row_on(P.sel))
		return 1;
	/* every row of these panels deletes: none in child mode */
	if (P.kind != P_CONFIRM && refuse_child())
		return 1;
	/* (no press ripple: the panel it was on is replaced at once) */
	if (P.kind == P_CGAME) {
		P.action = A_CDEL_SAVES + P.sel;
		P.kind = P_CONFIRM;
		P.sel = 0;		/* Cancel first */
		P.busy = B_CHILD_DRY;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage confirm action=%d game=%s\n",
			P.action, P.g.file);
#endif
		return 1;
	}
	if (P.kind == P_FILE) {
		P.action = A_DEL_FILE;
		P.kind = P_CONFIRM;
		P.sel = 0;		/* Cancel first */
		P.busy = B_FILE_DRY;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: storage confirm action=%d file=%s\n",
			P.action, P.it.path);
#endif
		return 1;
	}
	if (P.kind == P_CLEAN || P.kind == P_GAME) {
		P.action = P.kind == P_CLEAN ? P.sel : A_DEL_GAME + P.sel;
		P.kind = P_CONFIRM;
		/* Cancel first, but for clearing the cache, which deletes
		 * nothing of the user's: the positive button */
		P.sel = P.action == A_CACHE ? 1 : 0;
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
	static const char *const conf[] = { N_("CANCEL"), N_("SELECT") };

	*l = letters;
	*n = conf;
	return 2;
}

/* the Games page's, as on the Games tab's lists: a ledge built into the
 * right wall, its end a little right of the list, its front covered by
 * the page from the hint row's band down */
static const struct shelf_look *look_game(void)
{
	/* right to left built into the left wall, its end at the column's
	 * right (D2: mirrored geometry, the model as it is) */
	return shelf_look_end_side(page_bg(), GAME_INSET, FOOT_Y / 2, rtl_on());
}

/* the Games and Photos pages' shelf column, frame px: right of the list,
 * or left of it */
static int game_col(void)
{
	return rtl_on() ? 0 : GAME_X;
}

/* the shelf's front as the owner's Storage frame has it: the picked
 * category at the left (from x 10, y 344.5), what is used at the right
 * (right-aligned at 633, from y 330). The frame's text tops are the
 * tops gfx_text() takes. */
static void draw_front(void)
{
	char buf[160], l2[160], l3[160], l4[160], a[32], b[32], now[320];
	int pct, right_l, pick = usage_pick();

	/* used at the right, "of 64 GB · 45.6 GB free" under it */
	size_str(a, sizeof(a), D.total);
	size_str(b, sizeof(b), D.freeb);
	snprintf(buf, sizeof(buf), T("of %s · %s free"), a, b);
	right_l = usage_figure(D.used, buf, now, sizeof(now));
#ifdef X7_HEADLESS
	{
		/* the test build says what the figure says, when it changes */
		static char last[320];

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
	/* whatever is picked: space no category explains is never quiet
	 * (the System page says why) */
	l4[0] = 0;
	if (D.have && D.unseen) {
		size_str(a, sizeof(a), D.unseen);
		snprintf(l4, sizeof(l4), T("Not accounted for: %s"), a);
	}
	/* (the text appears as the bar's growth finishes) */
	if (!usage_growing())
		usage_front_left(l2, l3, l4, right_l);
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
	usage_crumb_info(buf);
}

/* usage.c's view of the numbers: the bar's used part stays statvfs's
 * used (what no category explains is drawn next to Free, in System's
 * stretch, and named on the front), the labels the categories' own */
static void st_numbers(struct usage_numbers *n)
{
	int i;

	memset(n, 0, sizeof(*n));
	n->seq = D.seq;
	n->known = D.have;
	n->total = D.total;
	for (i = 0; i < NCAT; i++) {
		n->bar[i] = D.bytes[i] + (i == C_SYSTEM ? D.unseen : 0);
		n->label[i] = D.bytes[i];
	}
}

static int st_panel_up(void)
{
	return P.kind != P_NONE;
}

static const struct usage_client st_usage = {
	/* i18n: no */	/* the test build's log name, not text */
	.name = "storage",
	.model = MODEL_FILE,
	.nparts = NCAT,
	.parts = st_parts,
	.widest = 88800000000ULL,	/* "88.8 GB": the widest a size gets */
	.bg = main_bg,
	.numbers = st_numbers,
	.panel_up = st_panel_up,
};

static void storage_draw(struct page *p)
{
#ifdef X7_HEADLESS
	long t0 = cpu_us();
	int sliding = usage_sliding();
#endif

	(void)p;
	data_open();
	usage_use(&st_usage);
	if (!D.ss || usage_draw_scene()) {
		gfx_text_center(320, 238, 16, C_INK,
				T("The storage page could not be drawn."));
		return;
	}
	draw_front();
	crumb_card();
	if (P.kind)
		draw_panel();
#ifdef X7_HEADLESS
	if (sliding)
		fprintf(stderr, "x7fe: storage frame %ld us\n", cpu_us() - t0);
#endif
}

/* ------------------------------------------------- the category pages */

static int list_cat = C_MUSIC;		/* what the list page shows */

static const struct page_def pd_st_games, pd_st_saves, pd_st_files,
			     pd_st_info, pd_st_child;

static void open_category(void)
{
	int pick = usage_pick();

	/* a page above: the bar is done growing when it comes back */
	usage_grow_end();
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

/* X7DATA is still marked "not closed cleanly": NOT NOW was answered, or
 * its check could not run. START asks again */
static int repair_due(void)
{
	char path[600];

	path_of(path, sizeof(path), "/run/x7-data.dirty");
	return !access(path, F_OK);
}

static int storage_key(struct page *p, int k)
{
	(void)p;
	if (P.kind)
		return panel_key(k);
	usage_use(&st_usage);
	if (usage_key(k))
		return 1;
	switch (k) {
	case K_A:
		if (D.ss && usage_pick() != C_FREE)
			open_category();
		return 1;
	case K_X:
		if (D.ss)
			open_clean();
		return 1;
	case K_START:
		if (!repair_due())
			break;
		usbx_repair_ask();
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
	/* (too wide for the screen, the first group goes: draw_hints()) */
	static const char *const rl[] = { HINT_DPAD_H, "START", "X", "B",
		"A" };
	static const char *const rn[] = { N_("CATEGORY"), N_("REPAIR"),
		N_("OPTIONS"), N_("BACK"), N_("OPEN") };
	int due;

	(void)p;
	if (P.kind)
		return panel_hints(l, n);
	due = repair_due();
	*l = due ? rl : letters;
	*n = due ? rn : labels;
	return (usage_pick() == C_FREE ? 3 : 4) + due;
}

/* the scan, the drawer's slide and the bar's growth (usage.c) */
static int storage_anim(struct page *p, double dt)
{
	(void)p;
	if (data_tick() | busy_tick())
		ui_seq++;
	usage_use(&st_usage);
	return usage_anim(dt);
}

static void storage_build(struct page *p)
{
	data_open();
	usage_use(&st_usage);
	/* each opening grows the bar again; a return from a category's
	 * page does not */
	usage_open(!p->built);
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
	gfx_text_center(rtl_px(cx), 238, 16, C_INK2, buf);
}

/* ------------------------------------------------------------ Games */

static struct usage_list gl;			/* the Games page's list */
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
	usage_list_clamp(&gl);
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
static char gsh_dir[G_KEY_MAX + 1];	/* the game's folder (games_dir_path) */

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

	if (gsh_key == usage_look_key() && !strcmp(gsh_file, g ? g->file : "") &&
	    gsh.pic[0])
		return;
	gsh_key = usage_look_key();
	snprintf(gsh_file, sizeof(gsh_file), "%s", g ? g->file : "");
	gmesh_free();
	if (g && !map_game(g, &sys, &game))
		gmesh_pose(sys);
	gsh_sys = sys;
	gsh_game = game;
	snprintf(gsh_dir, sizeof(gsh_dir), "%s",
		 sys >= 0 ? games_dir_path(sys) : "");
	if (gsh_model) {
		pts = shelf_points(&gpm);
		if (!pts)
			return;
		shelf_setup_room(&gsh, pts, gpm.m.nverts, 16, 0.62f, game_col(),
				 SCENE_Y, 320 - GAME_X, look_game(),
				 GAME_PANEL_MAX);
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
		shelf_setup(&gsh, box, 8, 16, 0.62f, game_col(), SCENE_Y,
			    320 - GAME_X, 0, 0, look_game());
		shelf_build(&gsh, NULL, 0, NULL, NULL, 0);
	}
}

static void draw_game_column(const struct stors_game *g)
{
	char buf[200], v[48], sz[32];
	struct r3d_item it;
	uint16_t ink2 = lk_ink_front();
	int P0, i, n = 0, tw, th, tx, tw2, tr;

	game_scene(g);
	if (gsh_model) {
		shelf_item(&gsh, &it, &gpm.m);
		/* the folder the game is listed in is the open one (the
		 * Games page reads its own again when it is shown) */
		games_dir_goto(gsh_sys, gsh_dir);
		it.tex = games_label(gsh_sys, gsh_game, &tw, &th);
		if (!it.tex && games_label_state(gsh_sys, gsh_game) == 0 &&
		    games_label_load(gsh_sys, gsh_game))
			it.tex = games_label(gsh_sys, gsh_game, &tw, &th);
		if (!it.tex)
			it.tex = r3d_default_label(&tw, &th);
		it.tw = tw;
		it.th = th;
		/* as the Games tab draws it: its colour, or greyed whole when
		 * no core of this console runs it */
		views_game_look(&it, gsh_sys, gsh_game);
		n = 1;
#ifdef X7_HEADLESS
		{
			/* the test build says how the picked game is drawn */
			static char last[220];
			char now[220];

			snprintf(now, sizeof(now), "%s grey=%d", g ? g->file : "-",
				 (int)it.grey);
			if (strcmp(now, last)) {
				snprintf(last, sizeof(last), "%s", now);
				fprintf(stderr, "x7fe: storage game look %s\n", now);
			}
		}
#endif
	}
	shelf_draw(&gsh, 1, &it, n);
	gfx_set_clip(0, 0, 640, 480);
	/* the ledge's front stops above the hint row, which sits on the page
	 * colour across the whole width (as on the Games tab's lists): drawn
	 * half on the list and half on the ledge, a hint had the edge running
	 * through its word */
	gfx_fill(rtl_x(2 * GAME_X, 640 - 2 * GAME_X), FOOT_Y,
		 640 - 2 * GAME_X, 480 - FOOT_Y,
		 gsh.look.page);
	if (!g)
		return;
	/* the text on the ledge's front, inside its box */
	P0 = gsh.panel_top;
	/* on the screen GAME_PAD from the ledge's end and GAME_RIGHT from
	 * the screen's edge (mirrored, the end is at the front's right);
	 * then back in the design's x, the text drawn through mirror.h */
	tx = gsh.face_x0 + (rtl_on() ? GAME_RIGHT : GAME_PAD);
	tw2 = gsh.face_x1 - (rtl_on() ? GAME_PAD : GAME_RIGHT) - tx;
	tx = rtl_x(tx, tw2);
	tr = tx + tw2;
	gfx_text_fit(buf, sizeof(buf), 20, tw2, g->name);
	rtl_text_start(tx, P0 + 14, 20, C_INK, buf);
	gfx_text_fit(buf, sizeof(buf), 15, tw2, sys_name(g->sys));
	rtl_text_start(tx, P0 + 40, 15, ink2, buf);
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
		rtl_text_start(tx, y, 15, ink2, buf);
		rtl_text_end(tr, y, 15, C_INK, v);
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
	usage_list_clamp(&gl);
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
			usage_list_row(10, 390, LIST_Y + (i - gl.first) * ROW_H,
				 i == gl.sel, T("Files not matched to a game"),
				 T("Pictures, lists and tracks no game names"),
				 none, big, usage_color(C_GAMES));
			continue;
		}
		if (game_view(gidx[i], &g))
			continue;
		snprintf(sub, sizeof(sub), "%s", sys_name(g.sys));
		usage_list_row(10, 390, LIST_Y + (i - gl.first) * ROW_H, i == gl.sel,
			 g.name, sub, g.game_bytes + g.save_bytes +
			 g.state_bytes, big, usage_color(C_GAMES));
	}
	usage_list_track(&gl, 395);
	size_str(sz, sizeof(sz), total);
	snprintf(sub, sizeof(sub), i18n_ntr("%d games", gl_games), gl_games);
	snprintf(buf, sizeof(buf), "%s · %s", sub, sz);
	usage_crumb_info(D.scanning ? T("Checking the card...") : buf);
	if (P.kind)
		draw_panel();
}

static int games_key(struct page *p, int k)
{
	struct stors_game g;

	(void)p;
	if (P.kind)
		return panel_key(k);
	if (usage_list_key(&gl, k)) {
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
	if (data_tick() | busy_tick() | photo_tick())
		ui_seq++;
	/* while a picture is due, the frame loop keeps coming back */
	return photo_pending();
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

static struct usage_list sl;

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
	gl.n = gl_games + (saves_of_none() > 0) + (child_files() > 0);
	usage_list_clamp(&gl);
	sl = gl;
}

/* the picked row is child mode's (the last, when there are any) */
static int saves_child_picked(void)
{
	return child_files() > 0 && sl.n > 0 && sl.sel == sl.n - 1 &&
	       sl.sel >= gl_games;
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
	child = child_bytes();
	big = none > child ? none : child;
	for (i = 0; i < gl_games; i++)
		if (!game_view(gidx[i], &g) &&
		    g.save_bytes + g.state_bytes > big)
			big = g.save_bytes + g.state_bytes;
	list_status(320, "saves", sl.n, T("No saves on the card"));
	for (i = sl.first; i < sl.n && i < sl.first + LIST_ROWS; i++) {
		if (i >= gl_games && (i > gl_games || !none)) {
			/* A opens its drill-down (Saves > Child mode) */
			snprintf(sub, sizeof(sub), i18n_ntr("%d files",
							    (long)child_files()),
				 (int)child_files());
			usage_list_row(10, 620, LIST_Y + (i - sl.first) * ROW_H,
				 i == sl.sel, T("Child mode"), sub, child, big,
				 usage_color(C_SAVES));
			continue;
		}
		if (i >= gl_games) {
			usage_list_row(10, 620, LIST_Y + (i - sl.first) * ROW_H,
				 i == sl.sel, T("Saves of no game"),
				 T("Saves that match no game: disc-ID saves, "
				   "those of deleted games, files directly in "
				   "saves/"), none, big, usage_color(C_SAVES));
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
		usage_list_row(10, 620, LIST_Y + (i - sl.first) * ROW_H, i == sl.sel,
			 g.name, sub, g.save_bytes + g.state_bytes, big,
			 usage_color(C_SAVES));
	}
	usage_list_track(&sl, 625);
	size_str(a, sizeof(a), D.bytes[C_SAVES]);
	usage_crumb_info(D.scanning ? T("Checking the card...") : a);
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
	if (usage_list_key(&gl, k)) {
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
	if (k == K_A && saves_child_picked()) {
		nav_push(&pd_st_child, N_("Child mode"));
		return 1;
	}
	return k == K_A || k == K_X;
}

static int saves_hints(struct page *p, const char *const **l,
		       const char *const **n)
{
	static const char *const letters[] = { "X", "B" };
	static const char *const labels[] = { N_("OPTIONS"), N_("BACK") };
	static const char *const cl[] = { "B", "A" };
	static const char *const cn[] = { N_("BACK"), N_("OPEN") };

	(void)p;
	if (P.kind)
		return panel_hints(l, n);
	*l = letters;
	*n = labels;
	if (saves_child_picked()) {		/* A opens child mode's */
		*l = cl;
		*n = cn;
		return 2;
	}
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

/* ------------------------------------------- Saves > Child mode */

/* docs/SECURITY.md 6.3: child mode's saves (saves-child/) by game, as
 * the Saves page has the parent's, then those of no game, then "Delete
 * all child mode saves". A on a game: its files (below); X: its panel. */
static struct usage_list cl;
static int *cidx;			/* its game rows: indices of the result */
static int cl_games, cidx_seq = -1;
static uint64_t cl_none;		/* child bytes of no game */
static char csel_file[192];		/* the picked game, kept by file */
static struct stors_game cg;		/* the game whose files are open */
static char cg_title[96];

static uint64_t child_of(const struct stors_game *g)
{
	return g->child_save_bytes + g->child_state_bytes;
}

static void child_rows(void)
{
	struct stors_game g;
	uint64_t sum = 0;
	int n, i;

	if (cidx_seq == D.seq && cidx)
		goto rows;
	if (!cidx)
		cidx = st_alloc(STORS_MAX_GAMES * sizeof(int));
	cl_games = 0;
	if (!cidx)
		goto rows;
	cidx_seq = D.seq;
	n = D.ss ? storscan_ngames(D.ss) : 0;
	for (i = 0; i < n && cl_games < STORS_MAX_GAMES; i++)
		if (!game_view(i, &g) && child_of(&g)) {
			cidx[cl_games++] = i;
			sum += child_of(&g);
		}
	if (cl_games > 1) {
		/* the most first, the scan's order among equals */
		struct sort_key *v = st_alloc((size_t)cl_games * sizeof(*v));

		if (v) {
			for (i = 0; i < cl_games; i++) {
				game_view(cidx[i], &g);
				v[i].key = child_of(&g);
				v[i].idx = cidx[i];
			}
			qsort(v, (size_t)cl_games, sizeof(*v), by_key_desc);
			for (i = 0; i < cl_games; i++)
				cidx[i] = v[i].idx;
			st_free(v);
		}
	}
	cl_none = child_bytes() > sum ? child_bytes() - sum : 0;
	/* the picked game stays picked */
	for (i = 0; i < cl_games; i++)
		if (!game_view(cidx[i], &g) && !strcmp(g.file, csel_file)) {
			cl.sel = i;
			break;
		}
rows:
	cl.n = cl_games + (cl_none > 0) + (child_files() > 0);
	usage_list_clamp(&cl);
}

/* the picked row: 0 a game (g filled), 1 those of no game, 2 "Delete
 * all", -1 none */
static int child_picked(struct stors_game *g)
{
	if (cl.n <= 0)
		return -1;
	if (cl.sel < cl_games)
		return game_view(cidx[cl.sel], g) ? -1 : 0;
	if (cl.sel == cl_games && cl_none > 0)
		return 1;
	return 2;
}

static void child_draw(struct page *p)
{
	struct stors_game g;
	char sub[200], a[48], b[48];
	uint64_t big;
	int i;

	(void)p;
	data_open();
	gfx_set_clip(0, 0, 640, 480);
	if (!D.ss) {
		list_status(320, "child", 0, "");
		return;
	}
	child_rows();
	big = child_bytes();
	list_status(320, "child", cl.n, T("No child mode saves on the card"));
	for (i = cl.first; i < cl.n && i < cl.first + LIST_ROWS; i++) {
		int y = LIST_Y + (i - cl.first) * ROW_H;

		if (i >= cl_games) {
			if (i == cl_games && cl_none > 0) {
				usage_list_row(10, 620, y, i == cl.sel,
					 T("Saves of no game"),
					 T("Screenshots and saves that match no "
					   "game"), cl_none, big,
					 usage_color(C_SAVES));
				continue;
			}
			snprintf(sub, sizeof(sub), i18n_ntr("%d files",
							    (long)child_files()),
				 (int)child_files());
			usage_list_row(10, 620, y, i == cl.sel,
				 T("Delete all child mode saves"), sub,
				 child_bytes(), big, usage_color(C_SAVES));
			continue;
		}
		if (game_view(cidx[i], &g))
			continue;
		snprintf(a, sizeof(a), i18n_ntr("%d saves",
						 (long)g.child_saves),
			 (int)g.child_saves);
		snprintf(b, sizeof(b), i18n_ntr("%d save states",
						 (long)g.child_states),
			 (int)g.child_states);
		snprintf(sub, sizeof(sub), "%s · %s, %s", sys_name(g.sys), a, b);
		usage_list_row(10, 620, y, i == cl.sel, g.name, sub, child_of(&g), big,
			 usage_color(C_SAVES));
	}
	usage_list_track(&cl, 625);
	size_str(a, sizeof(a), child_bytes());
	usage_crumb_info(D.scanning ? T("Checking the card...") : a);
#ifdef X7_HEADLESS
	{
		/* the test build says the rows, when they change */
		static char last[400];
		char now[400];
		int k, o = 0;

		o += snprintf(now + o, sizeof(now) - (size_t)o, "games=%d "
			      "none=%llu all=%u/%llu:", cl_games,
			      (unsigned long long)cl_none,
			      (unsigned)child_files(),
			      (unsigned long long)child_bytes());
		for (k = 0; k < cl_games && o < (int)sizeof(now) - 40; k++)
			if (!game_view(cidx[k], &g))
				o += snprintf(now + o, sizeof(now) - (size_t)o,
					      " %s=%u/%u", base_of(g.file),
					      (unsigned)g.child_saves,
					      (unsigned)g.child_states);
		if (strcmp(now, last)) {
			snprintf(last, sizeof(last), "%s", now);
			fprintf(stderr, "x7fe: storage child %s\n", now);
		}
	}
#endif
	if (P.kind)
		draw_panel();
}

static const struct page_def pd_st_cgame;

static int child_key(struct page *p, int k)
{
	struct stors_game g;
	int what;

	(void)p;
	if (P.kind)
		return panel_key(k);
	child_rows();
	if (usage_list_key(&cl, k)) {
		if (child_picked(&g) == 0)
			snprintf(csel_file, sizeof(csel_file), "%s", g.file);
		return 1;
	}
	what = child_picked(&g);
	if (k == K_X && what == 0) {
		open_cgame_panel(&g);
		return 1;
	}
	if (k == K_A && what == 0) {
		cg = g;
		snprintf(cg_title, sizeof(cg_title), "%s", g.name);
		nav_push(&pd_st_cgame, cg_title);
		return 1;
	}
	if (k == K_A && what == 2) {
		open_child_all();
		return 1;
	}
	return k == K_A || k == K_X;
}

static int child_hints(struct page *p, const char *const **l,
		       const char *const **n)
{
	static const char *const letters[] = { "X", "B", "A" };
	static const char *const labels[] = { N_("OPTIONS"), N_("BACK"),
		N_("OPEN") };
	static const char *const al[] = { "B", "A" };
	static const char *const an[] = { N_("BACK"), N_("SELECT") };
	struct stors_game g;

	(void)p;
	if (P.kind)
		return panel_hints(l, n);
	switch (child_picked(&g)) {
	case 0:
		*l = letters;
		*n = labels;
		return 3;
	case 2:
		*l = al;
		*n = an;
		return 2;
	default:
		*l = letters + 1;
		*n = labels + 1;
		return 1;
	}
}

static void child_build(struct page *p)
{
	data_open();
	if (!p->built) {
		memset(&cl, 0, sizeof(cl));
		csel_file[0] = 0;
		cidx_seq = -1;
		list_visit++;
	}
}

static const struct page_def pd_st_child = {
	.name = N_("Child mode"),
	.build = child_build,
	.key = child_key,
	.draw = child_draw,
	.hints = child_hints,
	.anim = list_anim,
	.bg = page_bg,
};

/* ------------------------------- Saves > Child mode > a game's files */

/* the game's child saves by name, then its states newest first; X (or A)
 * on one: the file panel, "Delete this file" */
#define CF_MAX	256
static struct stors_cfile *cf;
static int cf_n, cf_seq = -1;		/* found (at most CF_MAX) */
static int cfi[CF_MAX], cf_rows;	/* the rows: not deleted since */
static struct usage_list cfl;
static int item_gone(const struct stors_item *it);

static void cgame_rows(void)
{
	int i, n;

	if (cf_seq != D.seq || !cf) {
		if (!cf)
			cf = st_alloc(CF_MAX * sizeof(*cf));
		cf_n = 0;
		if (cf && D.ss) {
			n = storscan_child_game_files(D.ss, &cg, cf, CF_MAX);
			cf_n = n < 0 ? 0 : n > CF_MAX ? CF_MAX : n;
		}
		cf_seq = D.seq;
	}
	cf_rows = 0;
	for (i = 0; i < cf_n; i++)
		if (!item_gone(&cf[i].it))
			cfi[cf_rows++] = i;
	cfl.n = cf_rows;
	usage_list_clamp(&cfl);
}

static void cgame_draw(struct page *p)
{
	char sub[200], when[32], sz[32];
	uint64_t big = 0, total = 0;
	int i;

	(void)p;
	data_open();
	gfx_set_clip(0, 0, 640, 480);
	cgame_rows();
	for (i = 0; i < cf_rows; i++) {
		uint64_t b = cf[cfi[i]].it.bytes;

		big = b > big ? b : big;
		total += b;
	}
	list_status(320, "cgame", cfl.n, T("No child mode saves on the card"));
	for (i = cfl.first; i < cfl.n && i < cfl.first + LIST_ROWS; i++) {
		const struct stors_cfile *c = &cf[cfi[i]];

		date_of(when, sizeof(when), c->it.mtime, 1);
		/* "Save file", the noun: "Save" is the in-game menu's verb */
		snprintf(sub, sizeof(sub), "%s · %s",
			 c->state ? T("Save state") : T("Save file"), when);
		usage_list_row(10, 620, LIST_Y + (i - cfl.first) * ROW_H,
			 i == cfl.sel, base_of(c->it.path), sub, c->it.bytes,
			 big, usage_color(C_SAVES));
	}
	usage_list_track(&cfl, 625);
	size_str(sz, sizeof(sz), total);
	usage_crumb_info(sz);
#ifdef X7_HEADLESS
	{
		static char last[600];
		char now[600];
		int o = 0;

		o += snprintf(now, sizeof(now), "%s rows=%d:", cg.file,
			      cf_rows);
		for (i = 0; i < cf_rows && o < (int)sizeof(now) - 80; i++)
			o += snprintf(now + o, sizeof(now) - (size_t)o, " %s%s",
				      cf[cfi[i]].state ? "S:" : "",
				      base_of(cf[cfi[i]].it.path));
		if (strcmp(now, last)) {
			snprintf(last, sizeof(last), "%s", now);
			fprintf(stderr, "x7fe: storage cgame %s\n", now);
		}
	}
#endif
	if (P.kind)
		draw_panel();
}

static int cgame_key(struct page *p, int k)
{
	(void)p;
	if (P.kind)
		return panel_key(k);
	cgame_rows();
	if (usage_list_key(&cfl, k))
		return 1;
	if ((k == K_X || k == K_A) && cfl.n > 0) {
		open_file_panel(&cf[cfi[cfl.sel]].it, STORS_SAVES);
		return 1;
	}
	return k == K_A || k == K_X;
}

static int cgame_hints(struct page *p, const char *const **l,
		       const char *const **n)
{
	static const char *const letters[] = { "X", "B" };
	static const char *const labels[] = { N_("OPTIONS"), N_("BACK") };

	(void)p;
	if (P.kind)
		return panel_hints(l, n);
	*l = cfl.n > 0 ? letters : letters + 1;
	*n = cfl.n > 0 ? labels : labels + 1;
	return cfl.n > 0 ? 2 : 1;
}

static void cgame_build(struct page *p)
{
	data_open();
	if (!p->built) {
		memset(&cfl, 0, sizeof(cfl));
		cf_seq = -1;
		list_visit++;
	}
}

static void cgame_leave(struct page *p)
{
	(void)p;
	st_free(cf);
	cf = NULL;
	cf_seq = -1;
}

static const struct page_def pd_st_cgame = {
	.name = N_("Child mode"),
	.build = cgame_build,
	.key = cgame_key,
	.draw = cgame_draw,
	.hints = cgame_hints,
	.anim = list_anim,
	.bg = page_bg,
	.leave = cgame_leave,
};

/* --------------------------------------------- Photos, Music, ... */

static struct usage_list fl;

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

/* the list's rows: indices of the category's items, without the ones
 * deleted since the last scan */
static int fidx[STORS_MAX_ITEMS];

static int item_gone(const struct stors_item *it)
{
	int k;

	for (k = 0; k < D.ngone; k++)
		if ((D.gone[k].what & GONE_GAME) &&
		    !strcmp(D.gone[k].file, it->path))
			return 1;
	return 0;
}

static int files_rows(void)
{
	int scan = cats[list_cat].scan, n, i, k = 0;

	n = D.ss ? storscan_nitems(D.ss, scan) : 0;
	for (i = 0; i < n && k < STORS_MAX_ITEMS; i++) {
		const struct stors_item *it = storscan_item(D.ss, scan, i);

		if (it && !item_gone(it))
			fidx[k++] = i;
	}
	return k;
}

static const struct stors_item *files_picked(void)
{
	if (!D.ss || fl.n <= 0 || fl.sel < 0 || fl.sel >= fl.n)
		return NULL;
	return storscan_item(D.ss, cats[list_cat].scan, fidx[fl.sel]);
}

/* ----------------------- Photos: the picked picture as a framed print */

/* the print: a frame round the picture, 7 quads of 4 corners of their own
 * (flat shading: nothing shared), standing on its foot */
#define PRINT_QUADS	7
#define PRINT_BORDER	0.11f	/* the frame, a share of the picture's height */
/* deep enough that its sides are a strip, not a flicker of single pixels
 * in the half-resolution 3D frame */
#define PRINT_DEPTH	0.16f
#define PRINT_PROUD	0.01f	/* the picture in front of the frame's face */
#define PRINT_ASPECT0	(4.0f / 3.0f)	/* until the picture says its own */
static struct x7_vert pv[PRINT_QUADS * 4];
static struct x7_tri ptri[PRINT_QUADS * 2];
static struct x7_mesh pmesh;
static struct shelf_mesh ppm;		/* the print, posed */
static struct shelf psh;
static int psh_key = -1, psh_model;
static float psh_aspect;
static char psh_file[192];
/* the picture: made by thumb.c in a process of its own, once per pick */
static struct thumb *thb;
static int thb_state;			/* 0 none, 3 the pick resting, 1 being
					   made, 2 here, -1 none to be had */
static char thb_file[192];
static int thb_cut;			/* thb_file's path was cut */
static long long thb_since;		/* the pick's time */
/* the pick rests this long before its picture is asked for */
#define PHOTO_REST_MS	180

static void print_quad(int *nv, int *nt, const float c[4][3], uint16_t col,
		       int image)
{
	static const float uv[2][6] = {
		{ 0, 0, 1, 0, 1, 1 }, { 0, 0, 1, 1, 0, 1 },
	};
	int b = *nv, k;

	for (k = 0; k < 4; k++) {
		memcpy(pv[b + k].p, c[k], sizeof(pv[0].p));
		pv[b + k].part = 0xFF;
	}
	for (k = 0; k < 2; k++) {
		struct x7_tri *t = &ptri[*nt + k];

		memset(t, 0, sizeof(*t));
		t->a = (uint16_t)b;
		t->b = (uint16_t)(b + 1 + k);
		t->c = (uint16_t)(b + 2 + k);
		t->color = col;
		t->flags = image ? X7_TRI_IMAGE : 0;
		memcpy(t->uv, uv[k], sizeof(t->uv));
	}
	*nv += 4;
	*nt += 2;
}

/* the print for a picture of this aspect (width / height); every quad
 * goes round counter-clockwise seen from outside, as the models' do */
static void print_build(float aspect)
{
	const uint16_t frame = RGB(0xF4, 0xF2, 0xEC);
	float b = PRINT_BORDER, d = PRINT_DEPTH / 2, ph = 1, pw = aspect * ph;
	float x0 = -pw / 2 - b, x1 = pw / 2 + b, y0 = 0, y1 = ph + 2 * b;
	float xi0 = -pw / 2, xi1 = pw / 2, yi0 = b, yi1 = b + ph;
	int nv = 0, nt = 0, i, k;
	/* the picture stands a hair proud of the frame's front: one whole
	 * front behind it rather than four strips round it, so no seam
	 * between edge-sharing triangles shows the page through */
	float dp = d + PRINT_PROUD;
	const float q[PRINT_QUADS][4][3] = {
		/* the front, then the picture */
		{ { x0, y0, d }, { x1, y0, d }, { x1, y1, d }, { x0, y1, d } },
		{ { xi0, yi0, dp }, { xi1, yi0, dp }, { xi1, yi1, dp },
		  { xi0, yi1, dp } },
		/* the back, the sides, the top and the foot */
		{ { x1, y0, -d }, { x0, y0, -d }, { x0, y1, -d }, { x1, y1, -d } },
		{ { x0, y0, -d }, { x0, y0, d }, { x0, y1, d }, { x0, y1, -d } },
		{ { x1, y0, d }, { x1, y0, -d }, { x1, y1, -d }, { x1, y1, d } },
		{ { x0, y1, d }, { x1, y1, d }, { x1, y1, -d }, { x0, y1, -d } },
		{ { x0, y0, -d }, { x1, y0, -d }, { x1, y0, d }, { x0, y0, d } },
	};

	for (i = 0; i < PRINT_QUADS; i++)
		print_quad(&nv, &nt, q[i], frame, i == 1);
	memset(&pmesh, 0, sizeof(pmesh));
	pmesh.nverts = nv;
	pmesh.ntris = nt;
	pmesh.v = pv;
	pmesh.t = ptri;
	/* the picture's own aspect: r3d then crops nothing of it */
	pmesh.aspect = aspect;
	/* no picture (yet, or none to be had): a pale card */
	pmesh.fallback = theme_is_dark() ? RGB(0x5A, 0x5E, 0x6A) :
					   RGB(0xD4, 0xD7, 0xDE);
	for (k = 0; k < 3; k++) {
		pmesh.bmin[k] = 1e30f;
		pmesh.bmax[k] = -1e30f;
	}
	for (i = 0; i < nv; i++)
		for (k = 0; k < 3; k++) {
			pmesh.bmin[k] = fminf(pmesh.bmin[k], pv[i].p[k]);
			pmesh.bmax[k] = fmaxf(pmesh.bmax[k], pv[i].p[k]);
		}
}

static float thb_aspect(const char *file)
{
	if (thb_state == 2 && !strcmp(thb_file, file) && thb->h > 0)
		return (float)thb->w / (float)thb->h;
	return PRINT_ASPECT0;
}

/* the column's scene for the picked file: built again for another file,
 * another look, or a picture whose shape is not the print's */
static void photo_scene(const struct stors_item *it)
{
	static const float box[8 * 3] = {
		-6, 0, -0.5f, 6, 0, -0.5f, -6, 9, -0.5f, 6, 9, -0.5f,
		-6, 0, 0.5f, 6, 0, 0.5f, -6, 9, 0.5f, 6, 9, 0.5f,
	};
	const char *file = it ? it->path : "";
	float aspect = thb_aspect(file);
	const struct x7_mesh *m;
	float *pts;

	if (psh_key == usage_look_key() && !strcmp(psh_file, file) && psh.pic[0] &&
	    fabsf(aspect - psh_aspect) < 0.02f)
		return;
	psh_key = usage_look_key();
	snprintf(psh_file, sizeof(psh_file), "%s", file);
	psh_aspect = aspect;
	shelf_pose_free(&ppm);
	psh_model = 0;
	if (it) {
		print_build(aspect);
		psh_model = shelf_pose(&ppm, &pmesh, 10.0f, -16.0f) == 0;
	}
	if (psh_model) {
		pts = shelf_points(&ppm);
		if (!pts)
			return;
		shelf_setup_room(&psh, pts, ppm.m.nverts, 16, 0.62f, game_col(),
				 SCENE_Y, 320 - GAME_X, look_game(),
				 GAME_PANEL_MAX);
		shelf_points_free(pts);
		m = &ppm.m;
		shelf_build(&psh, &m, 1, NULL, NULL, 0);
	} else {
		shelf_setup(&psh, box, 8, 16, 0.62f, game_col(), SCENE_Y,
			    320 - GAME_X, 0, 0, look_game());
		shelf_build(&psh, NULL, 0, NULL, NULL, 0);
	}
}

/* the picture for the picked file: asked for once the pick has rested
 * (holding Down through the list starts no decoder per row) */
static void photo_want(const struct stors_item *it)
{
	if (!it) {
		thumb_cancel();
		thb_state = 0;
		thb_file[0] = 0;
		return;
	}
	if (!strcmp(thb_file, it->path))
		return;
	thumb_cancel();
	snprintf(thb_file, sizeof(thb_file), "%s", it->path);
	thb_cut = it->cut;
	thb_state = 3;
	thb_since = now_ms();
}

static int photo_pending(void)
{
	return thb_state == 1 || thb_state == 3;
}

/* the decoder started on the rested pick */
static void photo_start(void)
{
	char root[600], helper[600];

	thb_state = -1;
	if (!thb)
		thb = st_alloc(sizeof(*thb));
	/* a cut path names another file (or none): no picture of it. The
	 * file is opened a part of the path at a time under the card's
	 * root; the decoder is a program of its own (thumb.h), and without
	 * it there is no picture */
	if (thb && !thb_cut) {
		path_of(root, sizeof(root), "/share");
		path_of(helper, sizeof(helper), THUMB_HELPER);
		if (thumb_start(helper, root, thb_file) == 0)
			thb_state = 1;
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage thumb start %s state=%d\n", thb_file,
		thb_state);
#endif
}

/* from the frame loop: 1 when the picture came (or will not) */
static int photo_tick(void)
{
	int r;

	if (thb_state == 3) {
		if (now_ms() - thb_since < PHOTO_REST_MS)
			return 0;
		photo_start();
		if (thb_state != 1)
			return 1;	/* "No preview" at once */
	}
	if (thb_state != 1)
		return 0;
	r = thumb_poll(thb);
#ifdef X7_HEADLESS
	/* the test build's clock is not the wall's: a script can ask the
	 * page to wait for the picture, so what it sees does not depend on
	 * how fast the PC decodes */
	if (getenv("X7FE_THUMB_WAIT"))
		while (r == THUMB_WAIT) {
			usleep(2000);
			r = thumb_poll(thb);
		}
#endif
	if (r == THUMB_WAIT)
		return 0;
	thb_state = r == THUMB_DONE ? 2 : -1;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: storage thumb %s %dx%d %s\n",
		r == THUMB_DONE ? "done" : "none", r == THUMB_DONE ? thb->w : 0,
		r == THUMB_DONE ? thb->h : 0, thb_file);
#endif
	return 1;
}

static void draw_photo_column(const struct stors_item *it)
{
	char buf[200], dir[220], v[48];
	struct r3d_item ri;
	uint16_t ink2 = lk_ink_front();
	int P0, n = 0, tx, tr, tw, i;

	photo_want(it);
	photo_scene(it);
	memset(&ri, 0, sizeof(ri));
	if (psh_model) {
		shelf_item(&psh, &ri, &ppm.m);
		if (it && thb_state == 2 && !strcmp(thb_file, it->path)) {
			ri.tex = thb->px;
			ri.tw = thb->w;
			ri.th = thb->h;
		}
		n = 1;
	}
	shelf_draw(&psh, 1, &ri, n);
	gfx_set_clip(0, 0, 640, 480);
	/* the hint row on the page colour, as on the Games page */
	gfx_fill(rtl_x(2 * GAME_X, 640 - 2 * GAME_X), FOOT_Y,
		 640 - 2 * GAME_X, 480 - FOOT_Y,
		 psh.look.page);
	if (!it)
		return;
	P0 = psh.panel_top;
	/* (as the Games column's) */
	tx = psh.face_x0 + (rtl_on() ? GAME_RIGHT : GAME_PAD);
	tw = psh.face_x1 - (rtl_on() ? GAME_PAD : GAME_RIGHT) - tx;
	tx = rtl_x(tx, tw);
	tr = tx + tw;
	gfx_text_fit(buf, sizeof(buf), 20, tw, base_of(it->path));
	rtl_text_start(tx, P0 + 14, 20, C_INK, buf);
	folder_of(dir, sizeof(dir), it->path);
	gfx_text_fit(buf, sizeof(buf), 15, tw, dir);
	rtl_text_start(tx, P0 + 40, 15, ink2, buf);
	for (i = 0; i < 2; i++) {
		static const char *const lab[2] = { N_("Size"), N_("Date") };
		int y = P0 + 70 + 22 * i;

		if (i == 0)
			size_str(v, sizeof(v), it->bytes);
		else
			date_of(v, sizeof(v), it->mtime, 1);
		gfx_text_fit(buf, sizeof(buf), 15,
			     tw - 8 - gfx_text_width(15, v), T(lab[i]));
		rtl_text_start(tx, y, 15, ink2, buf);
		rtl_text_end(tr, y, 15, C_INK, v);
	}
	if (thb_state == -1) {
		gfx_text_fit(buf, sizeof(buf), 15, tw, T("No preview"));
		rtl_text_start(tx, P0 + 70 + 44, 15, ink2, buf);
	}
}

static void files_draw(struct page *p)
{
	int scan = cats[list_cat].scan, i, photos = list_cat == C_PHOTOS;
	int x1 = photos ? 390 : 620;
	char sub[260], dir[220], when[32], sz[32];
	uint64_t big = 0;

	(void)p;
	data_open();
	gfx_set_clip(0, 0, 640, 480);
	if (!D.ss) {
		list_status(photos ? 200 : 320, cats[list_cat].id, 0, "");
		return;
	}
	fl.n = files_rows();
	usage_list_clamp(&fl);
	for (i = 0; i < fl.n; i++) {
		const struct stors_item *it = storscan_item(D.ss, scan, fidx[i]);

		if (it && it->bytes > big)
			big = it->bytes;
	}
	if (photos)
		draw_photo_column(files_picked());
	list_status(photos ? 200 : 320, cats[list_cat].id, fl.n,
		    T(files_empty(list_cat)));
	for (i = fl.first; i < fl.n && i < fl.first + LIST_ROWS; i++) {
		const struct stors_item *it = storscan_item(D.ss, scan, fidx[i]);

		if (!it)
			continue;
		folder_of(dir, sizeof(dir), it->path);
		if (photos) {
			date_of(when, sizeof(when), it->mtime, 0);
			snprintf(sub, sizeof(sub), "%s · %s", when, dir);
		} else {
			snprintf(sub, sizeof(sub), "%s", dir);
		}
		usage_list_row(10, x1, LIST_Y + (i - fl.first) * ROW_H, i == fl.sel,
			 base_of(it->path), sub, it->bytes, big,
			 usage_color(list_cat));
	}
	usage_list_track(&fl, x1 + 5);
	size_str(sz, sizeof(sz), D.bytes[list_cat]);
	usage_crumb_info(D.scanning ? T("Checking the card...") : sz);
	if (P.kind)
		draw_panel();
}

static int files_key(struct page *p, int k)
{
	const struct stors_item *it;

	(void)p;
	if (P.kind)
		return panel_key(k);
	if (usage_list_key(&fl, k))
		return 1;
	if (k == K_X) {
		it = files_picked();
		if (it)
			open_file_panel(it, cats[list_cat].scan);
		return 1;
	}
	return 0;
}

static int files_hints(struct page *p, const char *const **l,
		       const char *const **n)
{
	static const char *const letters[] = { "X", "B" };
	static const char *const labels[] = { N_("OPTIONS"), N_("BACK") };

	(void)p;
	if (P.kind)
		return panel_hints(l, n);
	*l = letters;
	*n = labels;
	if (!files_picked()) {	/* X is for a file */
		*l = letters + 1;
		*n = labels + 1;
		return 1;
	}
	return 2;
}

static void files_build(struct page *p)
{
	data_open();
	if (!p->built) {
		memset(&fl, 0, sizeof(fl));
		list_visit++;
	}
}

/* back to Storage: no picture is made for a page no longer shown */
static void files_leave(struct page *p)
{
	(void)p;
	photo_want(NULL);
}

static const struct page_def pd_st_files = {
	.name = N_("Music"),
	.build = files_build,
	.key = files_key,
	.draw = files_draw,
	.hints = files_hints,
	.leave = files_leave,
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
	rtl_text_start(20, 90, 20, C_INK, T(cats[list_cat].name));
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
	rtl_text_start(20, y + 16, 16, lk_ink_front(), buf);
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
	usage_crumb_info(sz);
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
	/* the main page's bar, shelf and legend (usage.c) */
	usage_release();
	shelf_free(&gsh);
	gmesh_free();
	gsh_key = -1;
	gsh_file[0] = 0;
	/* the photo's print and its picture (a picture still being made
	 * is dropped: its process ended) */
	thumb_cancel();
	st_free(thb);
	thb = NULL;
	thb_state = 0;
	thb_file[0] = 0;
	shelf_free(&psh);
	shelf_pose_free(&ppm);
	psh_model = 0;
	psh_key = -1;
	psh_file[0] = 0;
	st_free(gidx);
	gidx = NULL;
	gidx_seq = -1;
	gl_games = 0;
#ifdef X7_HEADLESS
	if (had)
		fprintf(stderr, "x7fe: storage released held=%ld shelf=%ld\n",
			st_held + usage_held(), shelf_bytes());
#endif
	(void)had;
}

int storage_on_page(const struct page *p)
{
	const struct page_def *d = p ? p->def : NULL;

	return d == &pd_storage || d == &pd_st_games ||
	       d == &pd_st_saves || d == &pd_st_child ||
	       d == &pd_st_cgame || d == &pd_st_files ||
	       d == &pd_st_info;
}
