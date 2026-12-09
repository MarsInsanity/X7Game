// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * options - the options panel (the emulator choice) and the delete
 * confirmation: what they show and how the buttons drive them.
 */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "app.h"
#include "games.h"
#include "gfx.h"
#include "input.h"
#include "options.h"
#include "search.h"
#include "settings.h"
#include "ui.h"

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

/* the options panel's and the delete confirmation's geometry: the
 * repair panel's width (ui.c), a little higher */
#define OPT_X	90
#define OPT_Y	120
#define OPT_W	460
#define OPT_H	280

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
void draw_options(void)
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
void draw_delete(void)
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
void open_opts(int home)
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
void panel_key(int k)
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
