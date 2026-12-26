// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * main - the "Games" page: start-up, the main loop and the frame
 * pacing, the states and their transitions, and the buttons (the other
 * tabs and the moves between pages are nav.c's).
 */
#define _GNU_SOURCE
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "bootfile.h"
#include "colors.h"
#include "ease.h"
#include "emptyhome.h"
#include "standby.h"
#include "fb.h"
#include "dialog.h"
#include "devopts.h"
#include "frame.h"
#include "frametime.h"
#include "gamecount.h"
#include "games.h"
#include "gfx.h"
#include "hooktab.h"
#include "i18n.h"
#include "ginfo.h"
#include "input.h"
#include "launch.h"
#include "lift.h"
#include "main.h"
#include "mirror.h"
#include "motion.h"
#include "nav.h"
#include "options.h"
#include "overlay.h"
#include "perf.h"
#include "pinpick.h"
#include "ripple.h"
#include "safestart.h"
#include "scenes.h"
#include "search.h"
#include "security.h"
#include "settings.h"
#include "sfx.h"
#include "switcher.h"
#include "sysconf.h"
#include "ui.h"
#include "usbxfer.h"
#include "battery.h"
#include "views.h"

#define BROWSER		"/usr/bin/x7-browser"
#define DIRTY_FILE	"/run/x7-data.dirty"
#define REPAIR_MIN_PCT	10	/* no repair at or below, off the charger */
#define MODELS_DIR	"/usr/share/x7game/frontend/models"

volatile sig_atomic_t quit_sig;

static int sec_boot_warn;	/* sec_init() could not read the file whole */
static int sec_ready;		/* sec_init() has run */
static int child_back;		/* the page child mode's panel came from */
/* what a folder move (ST_FOLDER_IN/OUT) does: 1 opens the picked folder,
 * 2 goes up (0: no move); the pick; and whether the list was switched yet
 * (at the move's half way) */
static int fold_what, fold_sel, fold_switched;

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
void __attribute__((noreturn)) to_browser(void)
{
	sysconf_flush();	/* a settings change still waiting */
	if (sec_ready)
		sec_play_flush();	/* the play counted so far */
	sfx_release();
	fb_close();
	input_close();
	/* The text list knows nothing of the PIN or child mode: it is never
	 * opened while the start-up lock is on (a PIN with boot_lock=1, or a
	 * file that cannot be read: sec_boot_lock()) or child mode is (the
	 * review's SF1). With the start-up lock off a normal start is open,
	 * and so is the list (the owner's decision). The text console says
	 * the console is locked; then the frontend ends and init starts it
	 * again (inittab: respawn), which tries the screen once more - with
	 * the lock up first. English only: the kernel's console font has no
	 * other script */
	if (!sec_ready)
		sec_init();
	if (sec_boot_lock() || sec_child_on()) {
		int i;

		/* the console's own palette, plain text, no cursor (the boot
		 * page's may still be there when fb_open() failed early) */
		printf("\033]R\033[0m\033[?25l\033[2J\033[H\n"
		       "  X7 Game is locked.\n\n"
		       "  The screen could not be started:\n"
		       "  trying again in a few seconds.\n");
		fflush(stdout);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: locked: no text game list\n");
		i = 50;		/* the test does not wait */
#else
		i = 0;
#endif
		for (; i < 50 && !quit_sig; i++)
			usleep(100000);
		exit(0);
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: the text game list (x7-browser)\n");
#endif
	execl(BROWSER, BROWSER, (char *)NULL);
	_exit(127);
}

/* ------------------------------------------------------------ the clock */

#ifdef X7_HEADLESS
/* the virtual clock: main() advances it 16 ms per loop iteration */
long long vm_now;

long long now_ms(void)
{
	return vm_now;
}
#else
long long now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}
#endif

/* ------------------------------------------------------------- the state */

int state;			/* the ST_* enum of app.h */
double trans_t;		/* s since the transition started */
int sel_sys;			/* the shown system selected on Home */
float scroll, scroll_target;
int cur_sys;			/* the system opened on the Game page */
int sel_game;			/* the game selected */
float gscroll, gscroll_target;
float float_a;			/* the floating amplitude envelope */
int repair_open;
int panel;			/* 0 none, 1 the options panel,
					   2 the delete confirmation, 3 the
					   cartridge colour page */
int ui_seq;			/* bumped by every change of the
					   panels, of the search page or
					   of the keyboard: the full-frame
					   rule watches it */

int clock_reset;		/* a game or a repair took time: the
					   frame clock resyncs */

/* the games of the current system (built on first use, kept) */
const struct ggame *cur_games;
int cur_ngames;

#ifdef X7_HEADLESS
/* the test build says what the Game page lists: its folder and entries (a
 * folder's name ends in a slash) */
void view_dump(const char *why)
{
	const struct gsystem *s = games_get(cur_sys);
	int k;

	fprintf(stderr, "x7fe: view %s %s \"%s\" sel=%d n=%d:", why,
		s ? s->folder : "-", games_dir_path(cur_sys), sel_game,
		cur_ngames);
	for (k = 0; k < cur_ngames && cur_games; k++)
		fprintf(stderr, " [%s%s]", cur_games[k].name,
			cur_games[k].dir ? "/" : "");
	fprintf(stderr, "\n");
}
#endif

void open_system(int i)
{
	const struct gsystem *s = games_get(i);
	int k;

	cur_sys = i;
	cur_ngames = 0;
	/* the list is read the first time a system opens, and a big set takes
	 * a while: the boot frame's line says so before the scan instead of
	 * leaving Home looking stuck. The transition starts only once the
	 * list is there (below) */
	if (!games_loaded(i)) {
		gfx_set_clip(0, 0, 640, 480);
		gfx_fill(0, 0, 640, 480, C_BG);
		gfx_text_center(320, 232, 16, C_INK2, T("Loading games..."));
		fb_present(gfx_hi[0], 0, 480);
		/* every row changed behind draw_frame()'s back */
		prev_hy0 = 0;
		prev_hy1 = 480;
		force_next_full = 1;
#ifdef X7_HEADLESS
		/* the test harness checks this frame: it is up before the
		 * list is read */
		script_snapshot("loading-game");
#endif
	}
	/* a system opens at its top level (folders that sort games are
	 * opened from there) */
	games_dir_top(i);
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
		if (remember_key[0]) {
			/* a game in a folder: that folder is opened */
			k = games_find(i, remember_key);
			if (k >= 0) {
				cur_games = games_list(i, &cur_ngames);
				sel_game = k;
			}
		} else {
			for (k = 0; k < cur_ngames; k++) {
				const char *base = strrchr(cur_games[k].file,
							   '/');

				base = base ? base + 1 : cur_games[k].file;
				if (!cur_games[k].dir &&
				    !strcmp(base, remember_game)) {
					sel_game = k;
					break;
				}
			}
		}
		gscroll = gscroll_target = (float)sel_game;
	}
	remember_sys[0] = remember_game[0] = remember_key[0] = 0;	/* used once */
	letter_badge = 0;
#ifdef X7_HEADLESS
	view_dump("open");
#endif
	state = ST_TO_GAME;
	trans_t = 0;
	float_a = 0;
}

/* the Game page's list is another folder's now (one was opened or left:
 * games.c's view): the page reads it again and starts on place <sel> */
void list_folder_changed(int sel)
{
	cur_games = games_list(cur_sys, &cur_ngames);
	if (sel >= cur_ngames)
		sel = cur_ngames - 1;
	if (sel < 0)
		sel = 0;
	sel_game = sel;
	gscroll = gscroll_target = (float)sel_game;
	letter_badge = 0;
	games_label_forget(cur_sys);
	/* a list view's shelf stands for the old list's pick (a cartridge or
	 * a folder) */
	views_release();
	ui_seq++;
	force_next_full = 1;
#ifdef X7_HEADLESS
	view_dump("folder");
#endif
}

/* the folder move's half way: the list becomes the folder's (or its
 * parent's), and the page draws it from there */
void fold_apply(void)
{
	if (fold_switched)
		return;
	fold_switched = 1;
	if (fold_what == 1) {
		if (!games_dir_open(cur_sys, fold_sel))
			list_folder_changed(0);
	} else if (fold_what == 2) {
		int up = games_dir_up(cur_sys);

		if (up >= 0)
			list_folder_changed(up);
	}
}

/* start a folder move between the Game page's lists */
static void fold_start(int what, int sel)
{
	fold_what = what;
	fold_sel = sel;
	fold_switched = 0;
	state = what == 1 ? ST_FOLDER_IN : ST_FOLDER_OUT;
	trans_t = 0;
	float_a = 0;
	letter_badge = 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: t=%lld ms: folder move %s\n", now_ms(),
		what == 1 ? "in" : "out");
#endif
}

void list_resync(void)
{
	int n = 0;
	const struct ggame *l;

	if (!cur_games || !games_get(cur_sys))
		return;
	l = games_list(cur_sys, &n);
	if (l == cur_games && n == cur_ngames)
		return;
	cur_games = l;
	cur_ngames = n;
	if (sel_game >= n)
		sel_game = n - 1;
	if (sel_game < 0)
		sel_game = 0;
	gscroll = gscroll_target = (float)sel_game;
	letter_badge = 0;
	views_release();
	ui_seq++;
#ifdef X7_HEADLESS
	view_dump("resync");
#endif
}

/* The page while X7DATA is read: that takes a moment on a big set, and the
 * screen must not look stuck. snap: its picture's name in the test build */
static void loading_page(const char *snap)
{
	gfx_set_clip(0, 0, 640, 480);
	gfx_fill(0, 0, 640, 480, C_BG);
	gfx_text_center(320, 232, 16, C_INK2, T("Loading games..."));
	fb_present(gfx_hi[0], 0, 480);
	force_next_full = 1;
#ifdef X7_HEADLESS
	script_snapshot(snap);
#else
	(void)snap;
#endif
}

/* read X7DATA: the systems and their game counts, the frontend's own
 * choices, the last selection, and whether saves would fail (only
 * after the repair question, if any). keep_page: the user is on the Apps
 * or Settings page, keep it up (the lists are read again under it).
 * first: the start of the program, the counts of the last time will do */
static void load_games_in(int keep_page, int first)
{
	const char *warn;

	/* the settings first: the Hide switches (Customization) decide
	 * what the systems count */
	sysconf_init();
	usbx_settings_loaded();
	if (first)
		gamecount_init();
	else
		games_init();
	settings_init();
	if (keep_page && state == ST_PAGE)
		nav_reload();
	else
		nav_init();
	read_state_file();
	warn = games_share_problem();
	if (warn)
		set_toast(warn);
}

static void load_games(void)
{
	load_games_in(0, 1);
}

/* ---------------------------------------------------------- the loop */

/* is something moving? the frame pacing: 60 fps while
 * sliding (or while the toast fades, a press shows or a tile rises),
 * 30 fps when only floating; the
 * static pages (Home, the Game page, the Search page) pace at 30 */
static int sliding(void)
{
	return (state != ST_HOME && state != ST_GAME &&
		state != ST_SEARCH && state != ST_PAGE) ||
		fabsf(scroll_target - scroll) > 0.002f ||
		fabsf(gscroll_target - gscroll) > 0.002f ||
		nav_animating() || toast_animating() || ginfo_moving() ||
		dialog_animating() ||
		overlay_animating() || ripple_animating() || lift_animating() ||
		views_animating();
}

/* The first picture is up, or the game that POWER left is about to start
 * (game): the second half of the start (rcL) waits for this file. It holds the
 * uptime, as the kernel's log and x7-hwmon count it: what a start took is read
 * there. "game" behind it: that half leaves the CPU to the game's start. The
 * word goes with the first picture after it: that game has ended, or did not
 * start at all. A menu that init started again takes both over from the one
 * before it */
static void menu_up(int game)
{
	static int said;	/* 1: a game's start, 2: the menu */
	static char up[32];
	char path[300], tmp[320], word[8];
	struct timespec ts;
	FILE *f;
	int ok;

	if (said == 2 || (said && game))
		return;
	path_of(path, sizeof(path), "/run/x7-menu-up");
	if (!said && (f = fopen(path, "re"))) {
		/* not the console's start: the menu's own */
		said = fscanf(f, "%31s %7s", up, word) == 2 ? 1 : 2;
		fclose(f);
		if (said == 2 || game)
			return;
	}
	if (!said) {
		clock_gettime(CLOCK_MONOTONIC, &ts);
		/* i18n: no */
		snprintf(up, sizeof(up), "%lld.%02ld", (long long)ts.tv_sec,
			 ts.tv_nsec / 10000000);
	}
	said = game ? 1 : 2;
	/* replaced whole: rcL and x7-hwmon look at it all the time */
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "we");
	if (!f)
		return;
	ok = fprintf(f, "%s%s\n", up, game ? " game" : "") > 0;
	if (fclose(f))
		ok = 0;
	if (!ok || rename(tmp, path))
		unlink(tmp);
}

/* the shown systems as gamecount_tick() left them. <was>: Home's system */
static void counts_taken(const struct gsystem *was)
{
	int i, n = games_nshown();

	for (i = 0; i < n && games_get(i) != was; i++)
		;
	if (i == n)		/* it went: the one in its place */
		i = sel_sys < n ? sel_sys : n > 0 ? n - 1 : 0;
	sel_sys = i;
	scroll = scroll_target = (float)i;
	/* the Game page's system is an index too: opened anew from Home */
	cur_games = NULL;
	cur_ngames = 0;
	cur_sys = 0;
	views_release();
	if (!was)
		read_state_file();	/* there was none before: as at the start */
#ifdef X7_HEADLESS
	was = games_get(sel_sys);
	fprintf(stderr, "x7fe: systems changed: %d shown, on %s\n", n,
		was ? was->folder : "-");
#endif
}

/* the transitions end: called after draw_frame() */
static void tick_state(void)
{
	/* a settings change still waiting (a burst) */
	sysconf_tick(now_ms());
	safestart_tick(state != ST_LOCK);
	/* the OTG cable, once a second; the computer's hold on X7DATA while
	 * there is one (it waits for x7-usb-transfer, so it stands here, after
	 * the frame, and not in the middle of one) */
	usbx_tick();
	/* the games on the card counted again, beside the menu */
	{
		const struct gsystem *was = games_get(sel_sys);
		int r = gamecount_tick(state == ST_HOME && !panel &&
				       !repair_open && !sliding() &&
				       !switcher_is_open() && !usbx_open());

		if (r == 2)
			counts_taken(was);
		if (r) {
			force_next_full = 1;
			ui_seq++;
		}
	}
	/* the security file could not be read whole (FP-1): said once
	 * something other than the lock is up to say it on */
	if (sec_boot_warn && state != ST_LOCK) {
		sec_boot_warn = 0;
		set_toast(T("Security settings could not be read"));
	}

	/* SCAN AGAIN on the empty Games page found games: Home as at the
	 * start (the systems and their counts are read already). Only with
	 * Home up: nav_init() starts the tabs over, and in the middle of a
	 * move to another tab (A, then L1 before the next frame: the move's
	 * picture shows the busy line) the move would end on a tab nav.c no
	 * longer has. The scan waits for Home to be back */
	if (state == ST_HOME && emptyhome_poll()) {
		settings_init();
		nav_init();
		read_state_file();
		force_next_full = 1;
	}
	if (state == ST_TO_GAME && trans_t >= 0.75) {
		state = ST_GAME;
		trans_t = 0;
	} else if (state == ST_TO_HOME && trans_t >= 0.65) {
		state = ST_HOME;
		trans_t = 0;
	} else if (state == ST_FOLDER_IN || state == ST_FOLDER_OUT) {
		double end = state == ST_FOLDER_IN ? TO_GAME_END : TO_HOME_END;

		if (trans_t >= end) {
			state = ST_GAME;
			trans_t = 0;
			force_next_full = 1;
			fold_what = 0;
			fold_switched = 0;
		}
	} else if (state == ST_RETURN && trans_t >= return_end()) {
#ifdef X7_HEADLESS
		/* where it ended: with the Game page back (its own R_CAR after
		 * car=), or where that would start (back to the switcher) */
		fprintf(stderr, "x7fe: return ends t=%.3f car=%.3f\n", trans_t,
			(double)return_car_at());
#endif
		state = ST_GAME;
		trans_t = 0;
		force_next_full = 1;	/* the stage frames dirtied every
					   row: the first game-page frame
					   must redraw in full */
		if (launch_msg[0]) {
			set_toast(launch_msg);
			launch_msg[0] = 0;
		}
		launch_after_return();
	}
	/* the boot marker POWER left: back into its game, once the start-up
	 * lock is passed (launch.c does nothing before) */
	launch_boot_resume();
	/* the Game Switcher: FN's hold on Home, its floating and slides */
	switcher_tick(now_ms());
}

/* Child mode went off: what the Games tab shows changes, so every list,
 * model and label goes (they are keyed by the old system indices), the
 * systems are counted again and Home starts over, as at the start
 * (emptyhome.c's rescan and custpage.c do the same) */
static void games_reread(void)
{
	games_lists_free(-1);
	games_models_free(-1);
	games_label_free();
	views_release();
	colors_invalidate();
	cur_games = NULL;
	cur_ngames = 0;
	cur_sys = sel_sys = 0;
	scroll = scroll_target = 0;
	games_init();
	nav_init();
	read_state_file();
	force_next_full = 1;
	ui_seq++;
}

/* What the Games tab showed before X7DATA went to a computer (usbxfer.c):
 * share_back() reads the card again, so the Home system and the Game page's
 * system, open folder and game are kept by value and found again once the
 * new lists are in (share_restore()). */
static struct {
	int live;
	int state;
	int keep_page;	/* reload under the Apps/Settings page that is up */
	char home[32];
	char sys[32];
	char dir[G_KEY_MAX + 1];
	struct ggame game;
	int have_game;
} share_was;

static int shown_folder(const char *f)
{
	int i;

	for (i = 0; f[0] && i < games_nshown(); i++) {
		const struct gsystem *s = games_get(i);

		if (s && !strcmp(s->folder, f))
			return i;
	}
	return -1;
}

/* the place of the game <was> in the Game page's new list: the same file,
 * else the next one in the list's order, or the last */
static int game_again(const struct ggame *was)
{
	int i;

	for (i = 0; i < cur_ngames; i++)
		if (cur_games[i].file[0] &&
		    !strcmp(cur_games[i].file, was->file))
			return i;
	for (i = 0; i < cur_ngames; i++)
		if (games_cmp(&cur_games[i], was) > 0)
			return i;
	return cur_ngames > 0 ? cur_ngames - 1 : 0;
}

static void share_remember(int keep_page)
{
	const struct gsystem *s;

	memset(&share_was, 0, sizeof(share_was));
	share_was.live = 1;
	share_was.state = state;
	share_was.keep_page = keep_page;
	s = games_get(sel_sys);
	if (s)
		snprintf(share_was.home, sizeof(share_was.home), "%s",
			 s->folder);
	if (state != ST_GAME)
		return;
	s = games_get(cur_sys);
	if (s)
		snprintf(share_was.sys, sizeof(share_was.sys), "%s",
			 s->folder);
	snprintf(share_was.dir, sizeof(share_was.dir), "%s",
		 games_dir_path(cur_sys));
	if (cur_games && cur_ngames > 0 && sel_game >= 0 &&
	    sel_game < cur_ngames) {
		share_was.game = cur_games[sel_game];
		share_was.have_game = 1;
	}
}

static void share_restore(void)
{
	int i;

	if (!share_was.live)
		return;
	share_was.live = 0;
	i = shown_folder(share_was.home);
	if (i >= 0) {
		sel_sys = i;
		scroll = scroll_target = (float)i;
	} else {
		if (sel_sys >= games_nshown())
			sel_sys = games_nshown() > 0 ? games_nshown() - 1 : 0;
		if (sel_sys < 0)
			sel_sys = 0;
		scroll = scroll_target = (float)sel_sys;
	}
	if (share_was.state == ST_GAME) {
		i = shown_folder(share_was.sys);
		cur_games = NULL;
		cur_ngames = 0;
		if (i >= 0) {
			cur_sys = i;
			games_dir_goto(i, share_was.dir);
			cur_games = games_list(i, &cur_ngames);
		}
		if (cur_ngames > 0) {
			if (share_was.have_game)
				sel_game = game_again(&share_was.game);
			else if (sel_game >= cur_ngames)
				sel_game = cur_ngames - 1;
			if (sel_game < 0)
				sel_game = 0;
			gscroll = gscroll_target = (float)sel_game;
			letter_badge = 0;
		} else {
			/* the system is gone with its games: Home */
			cur_games = NULL;
			cur_ngames = 0;
			cur_sys = 0;
			state = ST_HOME;
			trans_t = 0;
			float_a = 0;
			nav_games_state(ST_HOME);
		}
	} else if (share_was.state == ST_PAGE) {
		if (share_was.keep_page) {
			/* reloaded under the Apps/Settings page that is up:
			 * it stays there; the Games tab comes back on Home
			 * with the new lists when it is opened */
			nav_games_state(ST_HOME);
			cur_games = NULL;
			cur_ngames = 0;
			nav_card_reloaded();
			if (nav_tab() == TAB_SETTINGS)
				nav_refresh();
		} else {
			/* load_games()'s nav_init() put the tabs back on
			 * Games: the resting page is Home, not an
			 * Apps/Settings state with no page under it */
			state = ST_HOME;
			trans_t = 0;
			float_a = 0;
			nav_games_state(ST_HOME);
			cur_games = NULL;
			cur_ngames = 0;
		}
	}
	force_next_full = 1;
	ui_seq++;
#ifdef X7_HEADLESS
	{
		const struct ggame *g = cur_games && sel_game >= 0 &&
			sel_game < cur_ngames ? &cur_games[sel_game] : NULL;

		fprintf(stderr, "x7fe: share back state=%d sys=%s dir=\"%s\" "
			"n=%d sel=%d game=%s home=%d\n", state, share_was.sys,
			share_was.dir, cur_ngames, sel_game,
			g ? g->name : "-", sel_sys);
		view_dump("share");
	}
#endif
}

/* X7DATA is back from a computer (usbxfer.c): what the frontend knew of it
 * is old - the lists, the box art, the settings, the last game - and is read
 * again, the selected system kept where it still is. dirty: the computer did
 * not close it cleanly, so it is not read before the repair question
 * (handle_key() reads it once that is answered), as at the start. Without a
 * card to read (it could not be mounted) the read finds Home's own "X7DATA
 * is not ready" */
static void share_back_in(int dirty, int keep_page)
{
	share_remember(keep_page);
	games_lists_free(-1);
	games_models_free(-1);
	games_label_free();
	views_release();
	colors_invalidate();
	cur_games = NULL;
	cur_ngames = 0;
	cur_sys = sel_sys = 0;
	scroll = scroll_target = 0;
	if (dirty) {
		repair_open = 1;
	} else {
		load_games_in(keep_page, 0);
		share_restore();
	}
	force_next_full = 1;
	ui_seq++;
}

void share_back(int dirty)
{
	share_back_in(dirty, 0);
}

/* the idle remount finished while the Apps/Settings page is up: read the
 * lists again under it without sending the user to Home */
void share_back_keep(int dirty)
{
	share_back_in(dirty, 1);
}

/* the panel SELECT opens on the Games tab in child mode (docs/SECURITY.md
 * 4): the PIN turns child mode off; B leaves it as it was */
static void child_leave_done(int ok, void *ctx)
{
	(void)ctx;
	if (ok) {
		if (sec_child_set(0) != SEC_OK)
			set_toast(T("Could not save the setting"));
		games_reread();
		child_back = ST_HOME;
	}
	state = child_back;
	trans_t = 0;
	force_next_full = 1;
}

/* SELECT on the Games tab: in child mode, the PIN panel that leaves it
 * ("Child mode - enter PIN to leave"; wrong tries count against the same
 * five and the same cool-down). Turning it on needs no PIN: Settings */
static void child_leave(void)
{
	if (!sec_child_on())
		return;
	child_back = state;
	state = ST_LOCK;
	pinpick_lock_start(PP_LOCK_CHILD, child_leave_done, NULL);
	force_next_full = 1;
}

/* the start-up lock is over - the PIN (child mode off), or, in child
 * mode, the play-time lock the boot put up (the parent's "New day"):
 * the Games page. The wheel is down by the time done() runs (pinpick.c
 * takes it down first); nothing is loaded again - the lists were read at
 * the boot, behind the lock */
static void boot_lock_done(int ok, void *ctx)
{
	(void)ok;
	(void)ctx;
	state = ST_HOME;
	/* the PIN was the one thing to show: the game POWER left starts now,
	 * before Home is ever drawn (launch.c: direct launch) */
	launch_boot_resume();
}

/* the buttons: ignored during the transitions,
 * the launch and the return */
static void handle_key(int k)
{
	int n = games_nshown();

	if (k < 0)
		return;

	/* the lock owns every button while it is up: nothing behind it -
	 * the repair panel, the pages, the keyboard - takes one */
	if (state == ST_LOCK) {
		pinpick_lock_key(k);
		return;
	}

	/* "Use USB to" and the transfer screen own every button, and are
	 * the only thing that may be up with them (usbxfer.c) */
	if (usbx_key(k))
		return;

	/* the X7DATA repair panel owns the buttons */
	if (repair_open) {
		int rk = repair_key(k);

		if (rk == 1) {
			int pct, charging, charger;

			/* a check the battery cuts off leaves X7DATA worse */
			if (battery_from_state(&pct, &charging, &charger) &&
			    !charger && pct <= REPAIR_MIN_PCT) {
				char msg[80];

				snprintf(msg, sizeof(msg),
					 T("Battery low: %d%%"), pct);
				set_toast(msg);
				return;	/* the question stays */
			}
			run_repair();
			usbx_remount_reset();
		} else if (rk == 2)
			repair_open = 0;
		/* now X7DATA may be read - unless the console is going
		 * down (a SIGTERM during the repair's wait) */
		if (!repair_open && !quit_sig) {
			/* at the start, the question may have waited past
			 * x7-fe-start's 60 s: a crash in this first read must
			 * still add up. Not after a transfer: an old count
			 * would turn one crash into a safe start */
			if (!share_was.live)
				safestart_again();
			loading_page("loading");
			load_games_in(share_was.live && share_was.keep_page,
				      !share_was.live);
			share_restore();
		}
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

	/* the Game Switcher: open over Home, it owns every button; while
	 * FN is held on Home it watches the hold */
	if (switcher_key(k))
		return;

	/* L1/R1 change the tab; the Apps and Settings pages and the moves
	 * between pages have all the other buttons */
	if (nav_key(k))
		return;

	switch (state) {
	case ST_HOME:
		/* the chosen view moves its own selection (views.c) */
		if (views_key(k))
			break;
		/* the carousel is endless: the ends wrap round. Its sideways
		 * keys are screen directions: right to left the next system
		 * comes from the left (docs/RTL-PLAN.md 1.4) */
		if (rtl_key_side(k) == K_LEFT)
			home_move(-1);
		else if (rtl_key_side(k) == K_RIGHT)
			home_move(1);
		else if (rtl_key_side(k) == K_L2)
			home_move(-5);
		else if (rtl_key_side(k) == K_R2)
			home_move(5);
		else if (k == K_A && n > 0)
			open_system(sel_sys);
		else if (k == K_A && n == 0)
			emptyhome_look_again();	/* SCAN AGAIN */
		else if (k == K_X && n > 0)
			open_opts(1);
		else if (k == K_START && n > 0)
			open_search_page(1, 0, 1);
		else if (k == K_SELECT)
			child_leave();
		break;
	case ST_GAME:
		/* the folder emptied since the count (card pulled, out of
		 * memory): only B, never an index into an empty list */
		if (cur_ngames <= 0 && k != K_B)
			break;
		if (views_key(k))
			break;
		/* the carousel's sideways keys as on Home */
		if (rtl_key_side(k) == K_LEFT) {
			if (sel_game > 0)
				sel_game--;
			gscroll_target = sel_game;
		} else if (rtl_key_side(k) == K_RIGHT) {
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
			/* jump by first letter (views.c, the list view's
			 * jump too), toward the shoulder's side */
			views_letter_jump(rtl_key_side(k) == K_R2 ? 1 : -1);
		} else if (k == K_X) {
			open_opts(0);
		} else if (k == K_START && cur_ngames > 0) {
			open_search_page(0, cur_sys, 0);
		} else if (k == K_B) {
			/* in a folder that sorts games: up one, on the folder
			 * just left; at the top level: Home */
			if (games_dir_depth(cur_sys) > 0 && motion_opens()) {
				fold_start(2, 0);
			} else {
				int up = games_dir_up(cur_sys);

				if (up >= 0) {
					list_folder_changed(up);
				} else {
					state = ST_TO_HOME;
					trans_t = 0;
					float_a = 0;
				}
			}
		} else if (k == K_A) {
			if (games_is_dir(cur_sys, sel_game)) {
				if (motion_opens()) {
					fold_start(1, sel_game);
				} else if (!games_dir_open(cur_sys,
							  sel_game)) {
					list_folder_changed(0);
				}
			} else {
				start_game();
			}
		} else if (k == K_SELECT) {
			child_leave();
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
	/* the characters since the last snapshot that had no glyph */
	fprintf(stderr, "x7fe: snapshot %s missing=%d\n", name, gfx_missing);
	gfx_missing = 0;
}
#endif

/* ----------------------------------------------------------- the loop */

#ifdef X7_HEADLESS
/* the test build's report, once a (virtual) second: the frames, the ones
 * that redrew rows, the CPU they took, the whole ones; then the presents
 * and the page flips; then the work counters (perf.h) */
static void report_tick(int *nframes)
{
	static long long next_report = 1000;
	static struct timespec c0;
	struct timespec c1;
	double ms;

	if (!c0.tv_sec && !c0.tv_nsec)
		clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c0);
	if (vm_now < next_report)
		return;
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c1);
	ms = (double)(c1.tv_sec - c0.tv_sec) * 1000.0 +
	     (double)(c1.tv_nsec - c0.tv_nsec) / 1e6;
	fprintf(stderr, "x7fe: t=%lld s: %d frames, %d redrawn, "
		"%.2f ms CPU per frame, %d full\n", vm_now / 1000, *nframes,
		frame_redraws, *nframes ? ms / *nframes : 0.0, frame_fulls);
	/* a line of its own: the one above is matched to its end by the
	 * checks */
	fprintf(stderr, "x7fe: t=%lld s: fb %d presents, %d flips\n",
		vm_now / 1000, fb_presents, fb_flips);
	fprintf(stderr, "x7fe: t=%lld s: work clear=%llu dbl=%llu fill=%llu "
		"cover=%llu glyph=%llu text=%llu fit=%llu turned=%llu "
		"tpx=%llu verts=%llu tris=%llu spans=%llu rpx=%llu "
		"rhit=%llu rtex=%llu shelf=%llu sbuild=%llu spine=%llu "
		"row=%llu ledge=%llu dim=%llu present=%llu label=%llu "
		"x7l=%llu art=%llu pask=%llu pread=%llu\n",
		vm_now / 1000, x7pf.clear_px, x7pf.double_px, x7pf.fill_px,
		x7pf.cover_px, x7pf.glyphs, x7pf.texts, x7pf.fits,
		x7pf.turned, x7pf.turned_px, x7pf.r3d_verts, x7pf.r3d_tris,
		x7pf.r3d_spans, x7pf.r3d_px, x7pf.r3d_hit, x7pf.r3d_tex,
		x7pf.shelf_px, x7pf.shelf_builds, x7pf.spines,
		x7pf.row_draws, x7pf.ledges, x7pf.dim_px,
		x7pf.present_rows, x7pf.label_loads, x7pf.x7l_reads,
		x7pf.art_starts, x7pf.preview_asks, x7pf.preview_reads);
	memset(&x7pf, 0, sizeof(x7pf));
	fb_presents = fb_flips = 0;
	c0 = c1;
	*nframes = 0;
	frame_redraws = 0;
	frame_fulls = 0;
	next_report += 1000;
}
#endif

/* One turn of the main loop: x7-hwmon's standby, the pad, and a frame
 * when it is due. -1: leave; 0: in standby (no frame, no report); 1: a
 * turn, 2: a turn that drew a frame. The console and the test build run
 * the very same turn; the test build's clock is virtual (main.c's vm_now,
 * 16 ms a turn), its pad a script */
static int loop_turn(long long *next_frame, long long *last_frame)
{
	long long now, wait_ms;
	int k, drew = 0;

	/* x7-hwmon's standby: the console sleeps until it ends (1: a
	 * signal woke it, see quit_sig); the test build skips the frames,
	 * the script goes on (its keys are x7-hwmon's) */
	k = standby_hold();
	if (k == 1) {
#ifdef X7_HEADLESS
		input_poll(0);
		if (script_done())
			return -1;
#endif
		return 0;
	}
	if (k == 2)
		*next_frame = 0;	/* a fresh frame clock */
	now = now_ms();
	if (!*next_frame) {
		*next_frame = now;
		*last_frame = now;
	}
	/* read the pad every turn, even when the frame is late: a slow
	 * frame must not swallow the buttons */
	wait_ms = *next_frame - now;
	k = input_poll(wait_ms > 0 ? (int)wait_ms : 0);
	sfx_key_begin();
	handle_key(k);
	/* the key's sound (what it changed tells which), the charger's */
	sfx_turn(k);
#ifdef X7_HEADLESS
	if (script_done())
		return -1;
#endif
	/* the boot resume: the game before any frame of ours (Home, the
	 * carousel, the cartridge); also when the start-up PIN just led to it */
	if (launch_direct_due()) {
		menu_up(1);
		run_game();
		*next_frame = 0;
		return 1;
	}
	if (clock_reset) {
		/* a game or a repair took time: the next frame starts
		 * fresh */
		clock_reset = 0;
		*last_frame = *next_frame = now_ms();
		return 1;
	}
	now = now_ms();
	wait_ms = *next_frame - now;
	if (wait_ms <= 0) {
		frametime_begin();
		draw_frame((double)(now - *last_frame) / 1000.0);
		frametime_end();
		*last_frame = now;
		menu_up(0);
		*next_frame = now + (sliding() ? 16 : 33);
		tick_state();
		if (state == ST_LAUNCH && black_done) {
			run_game();
			if (clock_reset) {
				clock_reset = 0;
				*last_frame = *next_frame = now_ms();
			}
		}
		drew = 1;
	}
	return 1 + drew;
}

/* the main loop: 60 fps while something slides, 30 fps when only
 * floating, the pad read in between frames; until asked to stop (or, in
 * the test build, until the script is over) */
static void main_loop(void)
{
	long long next_frame = 0, last_frame = 0;
#ifdef X7_HEADLESS
	int nframes = 0;
#endif

	for (;;) {
		int r;

		if (quit_sig)
			break;
#ifdef X7_HEADLESS
		vm_now += 16;
#endif
		r = loop_turn(&next_frame, &last_frame);
		if (r < 0)
			break;
#ifdef X7_HEADLESS
		if (r == 0)
			continue;	/* standby: no report, as before */
		nframes += r == 2;
		report_tick(&nframes);
#endif
	}
}

/* ---------------------------------------------------------------- main */

int main(void)
{
	/* the table of hooks before anything else: security.c closes the USB
	 * shell through it when child mode comes on, and input.c gives it
	 * every press */
	hooks_set();
#ifdef X7_HEADLESS
	/* the test build says what is set (tests/frontend/builds.sh) */
	if (getenv("X7FE_HOOKS"))
		return hooktab_dump() != 0;
#endif
	signal(SIGCHLD, SIG_DFL);
	signal(SIGPIPE, SIG_IGN);
	signal(SIGINT, SIG_IGN);
	signal(SIGQUIT, SIG_IGN);
	catch_term();
#ifndef X7_HEADLESS
	/* x7-bench stops this process while it times a core
	 * (docs/PERF-HARNESS.md): it finds it by this file, not by name, and
	 * checks /proc/<pid>/exe before it signals anything */
	{
		FILE *pf = fopen("/run/x7-frontend.pid", "we");

		if (pf) {
			fprintf(pf, "%d\n", (int)getpid());
			fclose(pf);
		}
	}
#endif
	/* the motion curves' tables: made now, not in the first frame */
	ease_init();
	/* a game left by a frontend that died keeps the screen until it is
	 * gone */
	end_orphans();
	/* the PIN and the play time: from the boot partition, before the
	 * data card is touched and before anything can open the text list
	 * (to_browser() refuses it while a PIN or child mode is set) - a
	 * PIN set means the lock is up before anything else
	 * (docs/SECURITY.md) */
	if (sec_init() < 0) {
		/* the lines that parse are used (a PIN among them still
		 * locks below); the toast says it once the lock is down.
		 * Deleting the file on a PC is the recovery (4.2) */
		fprintf(stderr, "x7-frontend: the security file could not be "
			"read whole\n");
		sec_boot_warn = 1;
	}
	sec_ready = 1;
	/* a card that already had a PIN when the shell was closed on a
	 * first PIN (the promise docs/SECURITY.md makes, and the scripts'
	 * child-mode check): the shell is closed once at this start, and
	 * the marker beside the devopts file says it was done - a later
	 * start may open it again (the toggle asks for the PIN). An
	 * unreadable security file counts as having a PIN (sec_pin_set),
	 * so the shell stays closed */
	if (sec_pin_set()) {
		char buf[16];

		if (bootfile_read("/boot/x7game/usb-shell-off", buf,
				  sizeof(buf)) < 0 &&
		    devopts_set(DEVOPT_USB_SHELL, 0) == 0)
			bootfile_write("/boot/x7game/usb-shell-off", "off\n");
	}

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
	/* the page colour at once: the boot log would otherwise stay frozen
	 * on screen while the card is read and the pad comes up. The
	 * loading line goes up with it: reading the card and the lists
	 * takes a moment on a big set, and the screen must not look
	 * stuck. The theme comes from its copy on the boot partition:
	 * X7DATA, where the setting is, is not read yet */
	theme_boot();
	/* the language too, from its copy (the glyphs of other scripts come
	 * from their files when they are drawn: cjkfont.h) */
	i18n_boot();
	/* The start-up lock (read above), before anything else:
	 *  - "Lock at start-up" on (a PIN; a file from before the switch:
	 *    any PIN) with child mode off: the PIN wheel. Off, the PIN stays
	 *    and guards what it guards, but the console starts open;
	 *  - child mode on: no PIN at start-up - the console is the child's
	 *    and boots into child mode; the PIN only leaves it (SELECT) and
	 *    guards what it guarded. A used-up allowance is the play-time
	 *    lock screen at once;
	 *  - a security file that cannot be read: its own lock screen, as
	 *    whether child mode is on cannot be known (fail-closed) */
	if (sec_unreadable() || (sec_boot_lock() && !sec_child_on())) {
		state = ST_LOCK;
		pinpick_lock_start(PP_LOCK_BOOT, boot_lock_done, NULL);
	} else if (sec_limit_locked()) {
		state = ST_LOCK;
		pinpick_lock_start(PP_LOCK_PLAY, boot_lock_done, NULL);
	}
	/* (the test harness checks this frame) */
	loading_page("boot");
	input_open(3000);
	/* a transfer a frontend that died left (the computer still has
	 * X7DATA): its screen is up and X7DATA is read when it ends; one the
	 * computer let go of is taken back first */
	usbx_init();
	{
		char path[600];

		/* X7DATA was not closed cleanly (or a boot-time stop left it
		 * needing the repair): ask before reading it (as x7-browser
		 * does); the games are read once it is answered */
		path_of(path, sizeof(path), DIRTY_FILE);
		if (!usbx_full() &&
		    (!access(path, F_OK) || repair_open))
			repair_open = 1;
		else if (!usbx_full())
			load_games();
	}
	/* the game POWER left, straight from the loading page (behind a
	 * start-up lock, boot_lock_done() does it once the PIN is in) */
	launch_boot_resume();

#ifdef X7_HEADLESS
	/* the test build: the virtual clock advances 16 ms per
	 * loop iteration, input_poll() runs one script token per
	 * iteration, and the frame pacing mirrors the device */
	full_dirty = getenv("X7FE_FULLDIRTY") != NULL;
	if (getenv("X7FE_I18N_DUMP")) {
		/* the test build says what the plural rules give, in every
		 * language, and the language it then goes back to */
		static const int ns[] = { 0, 1, 2, 3, 4, 5, 11, 12, 21, 22,
					  25, 101, 111 };
		int was = i18n_current(), l;
		size_t i;

		for (l = 0; l < i18n_count(); l++) {
			char b[160];

			i18n_set(l);
			for (i = 0; i < sizeof(ns) / sizeof(ns[0]); i++) {
				snprintf(b, sizeof(b),
					 i18n_ntr("%d games", ns[i]), ns[i]);
				fprintf(stderr, "x7fe: i18n %s %d %s\n",
					i18n_id(l), ns[i], b);
			}
			fprintf(stderr, "x7fe: i18n %s T Settings=%s\n",
				i18n_id(l), T("Settings"));
		}
		i18n_set(was);
	}
	if (getenv("X7FE_EASE_DUMP")) {
		/* the test build says what the motion curves give */
		static const char *const names[EASE_COUNT] = {
			"fosi", "losi", "foli" };
		int c, i;

		for (c = 0; c < EASE_COUNT; c++)
			for (i = 0; i <= 20; i++)
				fprintf(stderr, "x7fe: ease %s %.2f %.5f\n",
					names[c], i / 20.0,
					(double)ease(c, i / 20.0f));
	}
#endif
	main_loop();

	gamecount_stop();
	sysconf_flush();	/* a settings change still waiting */
	sec_play_flush();	/* the play counted since the last write */
	sfx_release();
	fb_close();
	safestart_done();
	return 0;
}
