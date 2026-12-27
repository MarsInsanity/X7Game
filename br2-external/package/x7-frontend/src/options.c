// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * options - the options panel (the emulator choice) and the delete
 * confirmation: what they show and how the buttons drive them.
 *
 * Right to left (docs/RTL-PLAN.md 2.4) the panels, symmetric already, have
 * their text at the right; the cartridge colour page's swatch, name and
 * hints mirror; Left/Right on "< choice >" rows are screen directions (D1).
 * The cartridge behind the colour page is a 3D model and is not flipped.
 */
/* rtl: mirrored */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "app.h"
#include "colors.h"
#include "dialog.h"
#include "emus.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "ginfo.h"
#include "i18n.h"
#include "input.h"
#include "frameclock.h"
#include "mirror.h"
#include "options.h"
#include "ports.h"
#include "ripple.h"
#include "search.h"
#include "security.h"
#include "settings.h"
#include "statusbar.h"
#include "toast.h"
#include "views.h"

static int panel_home;		/* the options panel was opened on
					   Home (else on the Game page) */
static int opts_sel;			/* the selected options row */

/* the card system behind the game on the Game page (Favorites: its own) */
static const struct gsystem *game_sys(void)
{
	int rs = games_game_sys(cur_sys, sel_game);

	return games_get(rs >= 0 ? rs : cur_sys);
}
static int shown_by_folder(const char *f);
static int del_sel;			/* the delete confirmation choice:
					   0 Cancel (selected first),
					   1 Delete */
static int emu_choice;		/* the options panel's emulator row:
					   0 the "System default" choice
					   (Game page only), 1.. the
					   emulators offered (choices()) */
static int del_kind;		/* what Delete will do (games.h), read
					   once when the panel opens */

/* the options panel's and the delete confirmation's geometry: the
 * repair panel's width (ui.c), a little higher */
#define OPT_X	90
#define OPT_W	460
#define OPT_H	280

/* the selected game's file size, read once when the options panel
 * opens (stat() on the SD card every frame would be I/O per frame) */
static char info_size[40];

static void update_info_size(void)
{
	const struct ggame *g = &cur_games[sel_game];
	struct stat st;

	/* a port: what kind it is (its config.json's size says nothing),
	 * or why it does not start */
	if (g->port) {
		snprintf(info_size, sizeof(info_size), "%s",
			 g->port == GPORT_ARCH || g->port == GPORT_BAD ?
			 ports_note(g) : g->port_native ? T("Native port") :
			 T("Libretro port"));
		return;
	}
	if (stat(g->file, &st) == 0) {
		float mb = (float)st.st_size / 1048576.0f;

		if (mb >= 1.0f)
			snprintf(info_size, sizeof(info_size),
				 T("Size: %.1f MB"), mb);
		else
			snprintf(info_size, sizeof(info_size),
				 T("Size: %lld KB"),
				 (long long)((st.st_size + 1023) / 1024));
	} else {
		snprintf(info_size, sizeof(info_size), "%s", T("Size: ?"));
	}
}

/* the emulator's display name (emus.h); a core the table does not have
 * shows its own */
static void emu_label(const char *emu, char *dst, size_t n)
{
	const char *name = emus_name(emu);

	if (name)
		snprintf(dst, n, "%s", name);
	else
		snprintf(dst, n, T("RetroArch: %s"), emu);
}

/* The emulators the panel offers, as places in s->emu: on Home all of the
 * system's, on the Game page those that can run the game's file. Returns
 * how many (0: none can run it) */
static int choices(const struct gsystem *s, int idx[G_MAX_EMU])
{
	int i;

	if (!panel_home)
		return emus_for_file(s, cur_games[sel_game].file, idx);
	for (i = 0; i < s->nemu; i++)
		idx[i] = i;
	return s->nemu;
}

/* what starts when the panel has no choice to show: the only emulator that
 * can run the file, or what the launch falls back to */
static const char *emu_started(const struct gsystem *s)
{
	if (panel_home)
		return s->emu[0];
	return s->emu[emus_pick(s, cur_games[sel_game].file,
				games_setting_own(cur_sys, sel_game,
						  "emulator"),
				settings_get(s->folder, "*", "emulator"))];
}

/* the options panel's rows. The Emulator row is row 0 and selectable
 * only when there is a choice (else the emulator is an info line instead);
 * the Game page adds Rename, the colour choice and Delete. */
static void opt_emu_row(char *dst, size_t n, const struct gsystem *s);

#define OPT_MAX_ROWS	8
enum { ROW_EMU, ROW_RENAME, ROW_COLOUR, ROW_SEARCH, ROW_DELETE, ROW_AUTO,
       ROW_INFO, ROW_FAV };

/* "Automatic colors for <system>: < On >": the system's name up to its
 * " / " (Super Nintendo / Super Famicom: Super Nintendo), cut to the
 * panel's width */
static void auto_row(char *dst, size_t n, const struct gsystem *s, int sys)
{
	char name[64], fit[64];
	const char *slash = strstr(s->name, " / ");
	const char *val = colors_auto_for(sys) ? T("On") : T("Off");
	int room;

	snprintf(name, sizeof(name), "%.*s",
		 slash ? (int)(slash - s->name) : (int)strlen(s->name),
		 s->name);
	/* the room the name has: the row's own words without it */
	snprintf(dst, n, T("Automatic colors for %s: < %s >"), "", val);
	room = OPT_W - 40 - gfx_text_width(16, dst);
	gfx_text_fit(fit, sizeof(fit), 16, room > 40 ? room : 40, name);
	snprintf(dst, n, T("Automatic colors for %s: < %s >"), fit, val);
}

/* Build the panel's rows once, so the drawing and the key handling can
 * never disagree about their order. lab holds the dynamic labels; the
 * labels[] pointers point into it. */
static int opt_rows(const struct gsystem *s, int sys,
		    int kinds[OPT_MAX_ROWS], char lab[OPT_MAX_ROWS][128],
		    const char *labels[OPT_MAX_ROWS])
{
	int n = 0;
	/* a port: its name, its picture and its files are the port's own
	 * (no Rename, no Delete, no gamelist to say anything of it) */
	int port = ports_is(s->folder);
	int idx[G_MAX_EMU];

	if (choices(s, idx) > 1) {
		opt_emu_row(lab[n], sizeof(lab[n]), s);
		kinds[n] = ROW_EMU;
		labels[n] = lab[n];
		n++;
	}
	if (!panel_home && !port) {
		/* first: what the game is (the description and the rest of
		 * its metadata, ginfo.c) */
		snprintf(lab[n], sizeof(lab[n]), "%s", T("Game info"));
		kinds[n] = ROW_INFO;
		labels[n] = lab[n];
		n++;
	}
	/* the favourite switch: not for folders or ports, and child mode
	 * leaves it to the parent */
	if (!panel_home && !port && !sec_child_on() &&
	    sel_game >= 0 && sel_game < cur_ngames &&
	    !cur_games[sel_game].dir) {
		snprintf(lab[n], sizeof(lab[n]), "%s",
			 cur_games[sel_game].fav ? T("Remove from favorites") :
						   T("Add to favorites"));
		kinds[n] = ROW_FAV;
		labels[n] = lab[n];
		n++;
	}
	/* child mode touches no game on the card: no Rename, no Delete
	 * (docs/SECURITY.md 4; the review's SF8). The Emulator choice and
	 * the cartridge colour still save there - settings, not games */
	if (!panel_home && !sec_child_on() && !port) {
		snprintf(lab[n], sizeof(lab[n]), "%s", T("Rename"));
		kinds[n] = ROW_RENAME;
		labels[n] = lab[n];
		n++;
	}
	snprintf(lab[n], sizeof(lab[n]), "%s", T("Search this system"));
	kinds[n] = ROW_SEARCH;
	labels[n] = lab[n];
	n++;
	if (!panel_home &&
	    colors_shell_ref(games_game_sys(sys, sel_game) >= 0 ?
			     games_game_sys(sys, sel_game) : sys, NULL)) {
		snprintf(lab[n], sizeof(lab[n]), "%s",
			 T("Change cartridge color"));
		kinds[n] = ROW_COLOUR;
		labels[n] = lab[n];
		n++;
	}
	if (!panel_home) {
		/* Delete stays last: the destructive row is never next to
		 * Rename/Search when the list changes */
		if (!sec_child_on() && !port) {
			snprintf(lab[n], sizeof(lab[n]), "%s", T("Delete"));
			kinds[n] = ROW_DELETE;
			labels[n] = lab[n];
			n++;
		}
	} else {
		auto_row(lab[n], sizeof(lab[n]), s, sys);
		kinds[n] = ROW_AUTO;
		labels[n] = lab[n];
		n++;
	}
	return n;
}

static void emu_row_text(char *dst, size_t n, int deflt, const char *name)
{
	if (deflt)
		snprintf(dst, n, T("Emulator: < System default (%s) >"), name);
	else
		snprintf(dst, n, T("Emulator: < %s >"), name);
}

/* the Emulator row's label: "< name >" around the choice so Left/
 * Right is self-explanatory (no extra hint for it). A name the row has no
 * room for is cut, never the brackets */
static void opt_emu_row(char *dst, size_t n, const struct gsystem *s)
{
	char elabel[80], fit[80];
	int idx[G_MAX_EMU], k = choices(s, idx), room;
	/* the choice in brackets is what "System default" launches for
	 * this game now */
	int deflt = !panel_home && emu_choice == 0;

	if (deflt) {
		emu_label(emu_started(s), elabel, sizeof(elabel));
	} else {
		/* (the list of a game that changed under the panel) */
		int c = emu_choice > k ? k : emu_choice;

		emu_label(s->emu[idx[c > 0 ? c - 1 : 0]], elabel,
			  sizeof(elabel));
	}
	emu_row_text(dst, n, deflt, "");
	room = DLG_W - 2 * DLG_PAD - gfx_text_width(16, dst);
	gfx_text_fit(fit, sizeof(fit), 16, room > 40 ? room : 40, elabel);
	emu_row_text(dst, n, deflt, fit);
}

/* the emulator as an info line: there is no choice (a port has no
 * emulator: x7-launch starts it as its config.json says) */
static int opt_emu_line(const struct gsystem *s)
{
	int idx[G_MAX_EMU];

	return choices(s, idx) < 2 && !ports_is(s->folder);
}

/* ------------------------------------------------------- the dialogs */

/* The options panel (X on Home or on the Game page) is an Android list
 * dialog (dialog.h): the system's or the game's name, what is known of it
 * as the message, the options as its rows (no buttons: B closes), and the
 * delete confirmation a two button dialog after it. Both are made again
 * from the state for every draw and every key. */
static long long opt_t0, del_t0;	/* when each opened */
static char od_title[160], od_msg[640], od_row[OPT_MAX_ROWS][128];

static void options_dlg(struct dlg *d)
{
	const struct gsystem *s = panel_home ? games_get(sel_sys) : game_sys();
	const char *labels[OPT_MAX_ROWS];
	char line[560], elab[96];
	int kinds[OPT_MAX_ROWS], nrows, i;

	od_msg[0] = 0;
#define OD_LINE(...) do { \
		size_t o_ = strlen(od_msg); \
		if (o_ && o_ + 1 < sizeof(od_msg)) \
			od_msg[o_++] = '\n'; \
		snprintf(od_msg + o_, sizeof(od_msg) - o_, __VA_ARGS__); \
	} while (0)
	if (panel_home) {
		snprintf(od_title, sizeof(od_title), "%s", s->name);
		snprintf(line, sizeof(line), i18n_ntr("%d games", s->ngames),
			 s->ngames);
		OD_LINE("%s", line);
		if (opt_emu_line(s)) {
			emu_label(emu_started(s), elab, sizeof(elab));
			OD_LINE(T("Emulator: %s"), elab);
		}
	} else {
		const struct ggame *g = &cur_games[sel_game];
		const char *base = strrchr(g->file, '/');
		char id[48];

		base = base ? base + 1 : g->file;
		/* a port's file is its folder (config.json says nothing) */
		if (!ports_id(g, id, sizeof(id)))
			base = id;
		snprintf(od_title, sizeof(od_title), "%s", g->name);
		OD_LINE(T("System: %s"), s->name);
		OD_LINE(T("File: %s"), base);
		OD_LINE("%s", info_size);
		if (opt_emu_line(s)) {
			emu_label(emu_started(s), elab, sizeof(elab));
			OD_LINE(T("Emulator: %s"), elab);
		}
	}
#undef OD_LINE
	/* DLG_COMPACT: the note under the Emulator row makes the Game
	 * page's six rows a little taller than the screen holds */
	dlg_begin(d, od_title, od_msg, DLG_COMPACT);
	nrows = opt_rows(s, panel_home ? sel_sys : cur_sys, kinds, od_row,
			 labels);
	/* under the choice, never scrolled out of sight with the message */
	for (i = 0; i < nrows; i++)
		dlg_row(d, labels[i], kinds[i] == ROW_EMU ?
			T("Each emulator keeps its own saves") : NULL, 0);
	d->t0 = opt_t0;
	dlg_focus(d, opts_sel < nrows ? opts_sel : 0);
}

void draw_options(void)
{
	static struct dlg d;
	const struct gsystem *s = panel_home ? games_get(sel_sys) : game_sys();
	const char *const *l, *const *n;
	int k;

	if (!s || (!panel_home && (cur_ngames <= 0 ||
				   sel_game >= cur_ngames))) {
		panel = 0;	/* the page it was opened on is gone */
		ui_seq++;
		return;
	}
	options_dlg(&d);
	dlg_draw(&d);
	k = dlg_hints(&d, &l, &n);
	draw_hints(l, n, k);
}

/* the delete confirmation: CANCEL (focused first) and DELETE; its text
 * says what really goes: a sub-folder that is one game goes whole */
static void delete_dlg(struct dlg *d)
{
	const struct ggame *g = &cur_games[sel_game];
	char name[160], entry[G_ENTRY_MAX], what[320];

	snprintf(name, sizeof(name), T("\"%s\""), g->name);
	if (del_kind < 0) {
		/* it would only fail: nothing to choose */
		snprintf(od_msg, sizeof(od_msg), "%s",
			 T("This game cannot be deleted here. Delete it on a "
			   "PC."));
		dlg_begin(d, g->name, od_msg, 0);
		dlg_button(d, T("OK"));
		d->t0 = del_t0;
		return;
	}
	if (del_kind == 1 && !games_entry(cur_sys, sel_game, entry, sizeof(entry)))
		snprintf(what, sizeof(what),
			 T("The folder \"%s\" and everything in it are removed "
			   "from X7DATA."), entry);
	else
		snprintf(what, sizeof(what), "%s",
			 T("The game file and its picture are removed from "
			   "X7DATA."));
	snprintf(od_msg, sizeof(od_msg), "%s\n%s\n%s", name, what,
		 T("Saves and save states are kept."));
	dlg_begin(d, T("Delete this game?"), od_msg, DLG_DESTRUCTIVE);
	dlg_button(d, T("Cancel"));
	dlg_button(d, T("Delete"));
	d->t0 = del_t0;
	dlg_focus(d, del_sel);
}

void draw_delete(void)
{
	static struct dlg d;
	const char *const *l, *const *n;
	int k;

	if (cur_ngames <= 0 || sel_game >= cur_ngames) {
		panel = 1;	/* back to the options panel */
		ui_seq++;
		return;
	}
	delete_dlg(&d);
	dlg_draw(&d);
	k = dlg_hints(&d, &l, &n);
	draw_hints(l, n, k);
}

/* ------------------------------------------------- the options panel */

/* the choice number (1..) of an emulator's name among those the panel
 * offers, 0 when it is not one of them (a saved name that is not installed
 * any more, or cannot run the file, is ignored) */
static int emu_index(const struct gsystem *s, const char *name)
{
	int idx[G_MAX_EMU], k = choices(s, idx), i;

	if (!name)
		return 0;
	for (i = 0; i < k; i++)
		if (!strcmp(name, s->emu[idx[i]]))
			return i + 1;
	return 0;
}

/* open the options panel: home = on the Home page for the selected
 * system, else on the Game page for the selected game. The emulator
 * row starts on the saved choice (the system's default on Home, the
 * game's own on the Game page), else on the first emulator / "System
 * default" */
void open_opts(int home)
{
	const struct gsystem *s;
	char entry[G_ENTRY_MAX];
	const char *saved = NULL;
	int idx;

	/* Favorites has no options of its own on Home */
	if (home && games_is_favorites(sel_sys))
		return;
	s = home ? games_get(sel_sys) : game_sys();
	if (!s || (!home && (cur_ngames <= 0 || sel_game >= cur_ngames)))
		return;
	/* a folder that sorts games has no options of its own: its games
	 * have */
	if (!home && cur_games[sel_game].dir)
		return;
	panel_home = home;
	if (home)
		saved = settings_get(s->folder, "*", "emulator");
	else if (!games_entry(cur_sys, sel_game, entry, sizeof(entry)))
		saved = games_setting_own(cur_sys, sel_game, "emulator");
	idx = emu_index(s, saved);
	opts_sel = 0;
	del_sel = 0;
	del_kind = home ? 0 : games_delete_kind(cur_sys, sel_game);
	emu_choice = idx ? idx : (home ? 1 : 0);
	if (!home)
		update_info_size();
	panel = 1;
	opt_t0 = now_ms();
	ui_seq++;
#ifdef X7_HEADLESS
	{
		/* the test build lists the panel's rows */
		char lab[OPT_MAX_ROWS][128];
		const char *labels[OPT_MAX_ROWS];
		int kinds[OPT_MAX_ROWS], i, n;

		n = opt_rows(s, home ? sel_sys : cur_sys, kinds, lab, labels);
		fprintf(stderr, "x7fe: options:");
		for (i = 0; i < n; i++)
			fprintf(stderr, " [%s]", labels[i]);
		fprintf(stderr, "\n");
		/* and what the emulator choice offers */
		if (!ports_is(s->folder)) {
			int av[G_MAX_EMU], k = choices(s, av);

			fprintf(stderr, "x7fe: emulators: %d of %d:", k,
				s->nemu);
			for (i = 0; i < k; i++)
				fprintf(stderr, " %s", s->emu[av[i]]);
			fprintf(stderr, ", starts %s\n",
				home ? "-" : emu_started(s));
		}
	}
#endif
}

/* Left/Right on the Emulator row: cycle the choice and save it at
 * once - the system's default on Home, the game's own on the Game
 * page ("System default" removes the game's own line). On a refused
 * write the choice stays as it was and a toast says so */
static void emu_cycle(int right)
{
	const struct gsystem *s = panel_home ? games_get(sel_sys) : game_sys();
	char entry[G_ENTRY_MAX];
	int idx[G_MAX_EMU], next, k;

	if (!s)
		return;
	k = choices(s, idx);
	if (k < 2)
		return;
	if (panel_home) {
		next = emu_choice + (right ? 1 : k - 1);
		if (next > k)
			next -= k;
		if (settings_set(s->folder, "*", "emulator",
				 s->emu[idx[next - 1]])) {
			set_toast(T("Could not save the setting."));
			return;
		}
		emu_choice = next;
	} else {
		/* 0..k: 0 is the "System default" choice */
		next = emu_choice + (right ? 1 : k);
		if (next > k)
			next -= k + 1;
		if (games_entry(cur_sys, sel_game, entry, sizeof(entry)))
			return;
		if (games_setting_set(cur_sys, sel_game, "emulator",
				      next ? s->emu[idx[next - 1]] : NULL)) {
			set_toast(T("Could not save the setting."));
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
	char folder[32], name[120], homef[32];
	const struct gsystem *hs;
	struct games_del d;
	int n, j, k;

	s = games_get(cur_sys);
	/* child mode offers no Delete: the last word, should the panel
	 * ever be up when the mode changes under it */
	if (!s || cur_ngames <= 0 || sel_game >= cur_ngames ||
	    sec_child_on()) {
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
	hs = games_get(sel_sys);
	snprintf(homef, sizeof(homef), "%s", hs ? hs->folder : "");
	d.i = cur_sys;
	d.g = sel_game;
	d.name = name;
	if (games_delete_game(&d) == -2) {
		/* the files could not be removed: nothing changed */
		set_toast(d.msg);
		panel = 1;
		ui_seq++;
		return;
	}
	/* a list view's shelf is kept by the system's place in the shown
	 * list, which the delete may have shifted (custpage.c does the same
	 * after a hide) */
	views_release();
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
		cur_ngames = 0;
		/* the open folder, or the nearest one above it that still
		 * has games (its last game went) */
		cur_games = games_list(k, &cur_ngames);
		if (sel_game >= cur_ngames)
			sel_game = cur_ngames - 1;
		if (sel_game < 0)
			sel_game = 0;
		gscroll = gscroll_target = (float)sel_game;
	}
	/* Home stays on its system (Favorites coming or going moved them) */
	j = shown_by_folder(homef);
	if (j >= 0) {
		sel_sys = j;
		scroll = scroll_target = (float)j;
	}
	set_toast(d.msg);
	ui_seq++;
}

/* --------------------------------------------------- the colour page */

/* The colour page reuses panel == 3: main.c routes the buttons here as
 * for any panel, while ui.c (which owns the panel drawing) draws neither
 * the options panel nor its own hints for it; frame.c calls
 * draw_color_page() over the carousel. */
static int col_sys = -1, col_game = -1;
static int col_sel, col_n, col_has_auto;
static uint16_t col_auto, col_ref;

static int col_choice_count(void)
{
	return (col_has_auto ? 2 : 1) + COLORS_NPRESETS;
}

static int col_preset(int idx)
{
	return idx - (col_has_auto ? 2 : 1);
}

/* the colour a choice shows: 0 is Original (draw the model as it is) */
static uint16_t col_tint(int idx)
{
	int p;

	if (idx == 0)
		return 0;
	if (col_has_auto && idx == 1)
		return col_auto;
	p = col_preset(idx);
	return p >= 0 && p < COLORS_NPRESETS ? colors_preset_tint(p) : 0;
}

static uint16_t col_swatch(int idx)
{
	return idx == 0 ? col_ref : col_tint(idx);
}

static const char *col_name(int idx)
{
	int p;

	if (idx == 0)
		return T("Original");
	if (col_has_auto && idx == 1)
		return T("Auto");
	p = col_preset(idx);
	return T(colors_preset_label(p));
}

static const char *col_value(int idx)
{
	int p;

	if (idx == 0)
		return "original";
	if (col_has_auto && idx == 1)
		return "auto";
	p = col_preset(idx);
	return colors_preset_value(p);
}

static int col_find_value(const char *value)
{
	int i;

	for (i = 0; i < col_choice_count(); i++)
		if (!strcmp(col_value(i), value))
			return i;
	return -1;
}

static void open_color_page(void)
{
	const char *own;
	uint16_t ref;
	int i, ms = games_game_sys(cur_sys, sel_game);

	if (ms < 0)
		ms = cur_sys;
	if (!colors_shell_ref(ms, &ref))
		return;
	/* Auto is offered only with a picture: try the game's label now,
	 * so the choice does not depend on whether the carousel had got
	 * to it yet */
	if (games_label_state(cur_sys, sel_game) == 0)
		games_label_load(cur_sys, sel_game);
	col_sys = cur_sys;
	col_game = sel_game;
	col_ref = ref;
	col_has_auto = colors_label_auto(cur_sys, sel_game, &col_auto);
	if (!col_has_auto)
		col_auto = 0;
	col_n = col_choice_count();
	/* start on what the cartridge shows now */
	own = colors_choice(cur_sys, sel_game);
	i = own ? col_find_value(own) : -1;
	if (i < 0)
		i = colors_auto_for(ms) && col_has_auto ? 1 : 0;
	col_sel = i;
	panel = 3;
	colors_preview_set(col_sys, col_game, col_tint(col_sel));
	ui_seq++;
}

int color_page_open(void)
{
	return panel == 3;
}

/* a hint group from the right (laid out left to right, then mirrored as
 * hints.c's are: right to left they run from the left edge) */
static void col_hint(int *cursor, const char *key, const char *label)
{
	int lw;

	label = T(label);
	lw = gfx_text_width(HINT_TEXT, label);
	int gw = 25 + lw;
	int gx = *cursor - gw;

	gfx_circle((float)rtl_px(gx + 10), 460, 10, C_SURFACE);
	gfx_text_center(rtl_px(gx + 10), HINT_TOP, HINT_TEXT, C_INK, key);
	rtl_text_start(gx + 25, HINT_TOP, HINT_TEXT, C_INK, label);
	*cursor = gx - 10;
}

/* drawn every frame the page is up, after ui.c: the page replaces the
 * Game page's hints and the panel chrome would be clipped by the items'
 * dirty rows if it were part of draw_ui() */
void draw_color_page(void)
{
	char buf[64];
	uint16_t sw;
	int cursor = 630;

	if (panel != 3)
		return;
	/* the hint row belongs to this page now */
	gfx_fill(0, 450, 640, 30, C_BG);
	draw_panel_chrome(170, 364, 300, 44);
	sw = col_swatch(col_sel);
	/* the swatch at the start, the name after it */
	gfx_fill(rtl_x(190, 20), 376, 20, 20, sw);
	gfx_ring((float)rtl_px(200), 386.0f, 10.0f, 1.0f, C_INK3);
	snprintf(buf, sizeof(buf), T("< %s >"), col_name(col_sel));
	gfx_text_center(rtl_px(335), 378, 16, C_INK, buf);
	col_hint(&cursor, "A", N_("KEEP"));
	col_hint(&cursor, "B", N_("CANCEL"));
}

/* the system's automatic colours: Left/Right or A flips them and saves
 * at once (colors_auto_toggle_system() says how the setting changes) */
static void auto_toggle(int sys)
{
	if (colors_auto_toggle_system(sys))
		set_toast(T("Could not save the setting."));
	ui_seq++;
}

static int shown_by_folder(const char *f)
{
	int i;

	for (i = 0; i < games_nshown(); i++) {
		const struct gsystem *s = games_get(i);

		if (s && !strcmp(s->folder, f))
			return i;
	}
	return -1;
}

/* Add to favorites / Remove from favorites: the panel closes, the
 * gamelist is written, a toast says it, the list is in order again with
 * the same game selected. Favorites coming or going moves every shown
 * system by one: both pages are found again by their folders. */
static void do_favorite(void)
{
	const struct ggame *g;
	const struct gsystem *ps, *hs;
	char pagef[32], homef[32], file[512];
	int on, rc, k, n = 0, j;

	if (cur_ngames <= 0 || sel_game < 0 || sel_game >= cur_ngames) {
		panel = 0;
		ui_seq++;
		return;
	}
	g = &cur_games[sel_game];
	if (g->dir || g->port || sec_child_on()) {
		panel = 0;
		ui_seq++;
		return;
	}
	snprintf(file, sizeof(file), "%s", g->file);
	on = !g->fav;
	ps = games_get(cur_sys);
	hs = games_get(sel_sys);
	snprintf(pagef, sizeof(pagef), "%s", ps ? ps->folder : "");
	snprintf(homef, sizeof(homef), "%s", hs ? hs->folder : "");
	rc = games_fav_set(cur_sys, sel_game, on);
	panel = 0;
	ui_seq++;
	if (rc) {
		if (rc == -2)
			set_toast(T("gamelist.xml is damaged: favorites not "
				    "saved"));
		else if (rc == -3)
			set_toast(T("Could not save the favorites: the card "
				    "refused the write."));
		else if (rc == -4)
			set_toast(T("gamelist.xml is too big to edit"));
		else
			set_toast(T("Could not save the favorites."));
		return;
	}
	views_release();
	k = shown_by_folder(pagef);
	if (k < 0) {
		/* Favorites lost its last game: back to Home */
		cur_games = NULL;
		cur_ngames = 0;
		state = ST_HOME;
		trans_t = 0;
		float_a = 0;
		n = games_nshown();
		if (sel_sys >= n)
			sel_sys = n > 0 ? n - 1 : 0;
	} else {
		cur_sys = k;
		cur_games = games_list(k, &cur_ngames);
		for (j = 0; cur_games && j < cur_ngames; j++)
			if (!strcmp(cur_games[j].file, file))
				break;
		if (cur_games && j < cur_ngames)
			sel_game = j;
		else if (sel_game >= cur_ngames)
			sel_game = cur_ngames > 0 ? cur_ngames - 1 : 0;
		if (sel_game < 0)
			sel_game = 0;
		gscroll = gscroll_target = (float)sel_game;
		letter_badge = 0;
	}
	/* Home stays on its system */
	n = games_nshown();
	j = shown_by_folder(homef);
	if (j < 0)
		j = sel_sys < n ? sel_sys : n > 0 ? n - 1 : 0;
	sel_sys = j;
	scroll = scroll_target = (float)sel_sys;
	set_toast(on ? T("Added to favorites") : T("Removed from favorites"));
	ui_seq++;
}

/* the options panel and the delete confirmation own the buttons:
 * Up/Down move, A chooses, B (or X) closes; the Emulator and Auto rows
 * cycle with Left/Right */
void panel_key(int k)
{
	const struct gsystem *s = panel_home ? games_get(sel_sys) : game_sys();
	int kinds[OPT_MAX_ROWS];
	char lab[OPT_MAX_ROWS][128];
	const char *labels[OPT_MAX_ROWS];
	int nrows;

	if (panel == 4) {
		ginfo_key(k);
		return;
	}
	if (panel == 3) {
		/* screen directions: right to left, Right steps toward the
		 * right-hand arrow, the previous colour */
		int sk = rtl_key(k);

		if (sk == K_LEFT || sk == K_RIGHT) {
			col_sel = (col_sel +
				   (sk == K_RIGHT ? 1 : col_n - 1)) % col_n;
			colors_preview_set(col_sys, col_game,
					   col_tint(col_sel));
			ui_seq++;
		} else if (k == K_A) {
			const char *want = col_value(col_sel);
			const char *have = colors_choice(col_sys,
							 col_game);
			/* no own line means Original: keeping the same
			 * choice must not write the file (and sync the
			 * card) for nothing */
			int same = have ? !strcmp(have, want) :
				!strcmp(want, "original");

			if (same) {
				colors_preview_clear();
				panel = 0;
				ui_seq++;
			} else if (colors_set_choice(col_sys, col_game,
						     want)) {
				set_toast(T("Could not save the setting."));
			} else {
				colors_preview_clear();
				panel = 0;
				ui_seq++;
			}
		} else if (k == K_B) {
			colors_preview_clear();	/* nothing was saved */
			panel = 0;
			ui_seq++;
		}
		return;
	}
	if (panel == 2) {
		struct dlg d;

		if (cur_ngames <= 0 || sel_game >= cur_ngames) {
			panel = 1;
			ui_seq++;
			return;
		}
		delete_dlg(&d);
		if (k == K_X) {		/* closes it, as B */
			panel = 1;
			ui_seq++;
			return;
		}
		switch (dlg_key(&d, k)) {
		case DLG_MOVED:
			del_sel = d.focus;
			ui_seq++;
			break;
		case DLG_PRESS:
			if (d.pick)
				do_delete();
			else {
				panel = 1;
				ui_seq++;
			}
			break;
		case DLG_CANCEL:
			panel = 1;	/* CANCEL */
			ui_seq++;
			break;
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
	nrows = opt_rows(s, panel_home ? sel_sys : cur_sys, kinds, lab,
			 labels);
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
	} else if (rtl_key(k) == K_LEFT || rtl_key(k) == K_RIGHT) {
		/* "< Emulator >": screen directions, as the colour page */
		if (opts_sel >= nrows)
			return;
		if (kinds[opts_sel] == ROW_EMU)
			emu_cycle(rtl_key(k) == K_RIGHT);
		else if (kinds[opts_sel] == ROW_AUTO)
			auto_toggle(sel_sys);
	} else if (k == K_A) {
		if (opts_sel >= nrows)
			return;
		switch (kinds[opts_sel]) {
		case ROW_INFO:
			ginfo_open(cur_sys, sel_game);
			break;
		case ROW_FAV:
			do_favorite();
			break;
		case ROW_RENAME:
			panel = 0;
			open_rename();
			break;
		case ROW_COLOUR:
			open_color_page();
			break;
		case ROW_SEARCH:
			/* the page the panel was opened on is where the
			 * Search goes back to */
			panel = 0;
			open_search_page(0,
					 panel_home ? sel_sys : cur_sys,
					 panel_home);
			break;
		case ROW_DELETE:
			panel = 2;
			del_sel = 0;
			del_t0 = now_ms();
			ui_seq++;
			break;
		case ROW_AUTO:
			auto_toggle(sel_sys);
			break;
		default:
			break;
		}
	}
}
