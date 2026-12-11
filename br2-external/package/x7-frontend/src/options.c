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
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "ginfo.h"
#include "i18n.h"
#include "input.h"
#include "mirror.h"
#include "options.h"
#include "ports.h"
#include "ripple.h"
#include "search.h"
#include "security.h"
#include "settings.h"
#include "ui.h"
#include "views.h"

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

/* the emulator's display name, as the old INFO panel had it */
static void emu_label(const char *emu, char *dst, size_t n)
{
	if (!strcmp(emu, "pcsx4all"))
		snprintf(dst, n, "PCSX4All");
	else
		snprintf(dst, n, T("RetroArch: %s"), emu);
}

/* the options panel's rows. The Emulator row is row 0 and selectable
 * only when the system has more than one emulator installed (else the
 * emulator is an info line instead); the Game page adds Rename, the
 * colour choice and Delete. */
static void opt_emu_row(char *dst, size_t n, const struct gsystem *s);

#define OPT_MAX_ROWS	6
enum { ROW_EMU, ROW_RENAME, ROW_COLOUR, ROW_SEARCH, ROW_DELETE, ROW_AUTO,
       ROW_INFO };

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

	if (s->nemu > 1) {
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
	if (!panel_home && colors_shell_ref(sys, NULL)) {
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
		snprintf(dst, n, T("Emulator: < System default (%s) >"),
			 elabel);
	} else {
		emu_label(s->emu[emu_choice - 1], elabel, sizeof(elabel));
		snprintf(dst, n, T("Emulator: < %s >"), elabel);
	}
}

/* the emulator as an info line: the system has only one (a port has
 * none: x7-launch starts it as its config.json says) */
static int opt_emu_line(const struct gsystem *s)
{
	return s->nemu == 1 && !ports_is(s->folder);
}

/* the panel's info lines: the count or the game's three, and the
 * emulator when there is only one */
static int opt_ninfo(const struct gsystem *s)
{
	return 1 + (opt_emu_line(s) ? 1 : 0) + (panel_home ? 0 : 2);
}

/* where draw_options() puts its row i, of nrows */
static int opt_row_y(int ninfo, int nrows, int i)
{
	int h = 70 + 22 * ninfo + 34 * nrows;

	return (480 - h) / 2 + 48 + 22 * ninfo + 10 + 34 * i;
}

/* where draw_delete() puts its row i */
static int del_row_y(int i)
{
	return (480 - (70 + 22 * 3 + 34 * 2)) / 2 + 124 + 34 * i;
}

/* the options panel (X on Home or on the Game page): the title, the
 * info lines, then the option rows; the selected row has a C_SEL
 * round-rect background and C_ACCENT text. It replaced the INFO
 * panel, whose information (System, File, Size) is in the info lines
 * now. */
void draw_options(void)
{
	const struct gsystem *s = games_get(panel_home ? sel_sys : cur_sys);
	char buf[160], line[560], elab[96], lab[OPT_MAX_ROWS][128];
	const char *labels[OPT_MAX_ROWS];
	int kinds[OPT_MAX_ROWS];
	int ninfo, nrows, h, T, y, ry, i;

	if (!s || (!panel_home && (cur_ngames <= 0 ||
				   sel_game >= cur_ngames))) {
		panel = 0;	/* the page it was opened on is gone */
		ui_seq++;
		return;
	}
	/* the panel fits its content and sits centred on the screen:
	 * the title 16 px below the top, the info lines from 48 px,
	 * the rows from 10 px below them, 16 px below the last row */
	ninfo = opt_ninfo(s);
	nrows = opt_rows(s, panel_home ? sel_sys : cur_sys, kinds, lab,
			 labels);
	h = 70 + 22 * ninfo + 34 * nrows;
	T = (480 - h) / 2;
	draw_panel_chrome(OPT_X, T, OPT_W, h);
	gfx_text_fit(buf, sizeof(buf), 20, OPT_W - 40,
		     panel_home ? s->name : cur_games[sel_game].name);
	rtl_text_start(110, T + 16, 20, C_INK, buf);
	y = T + 48;
	if (panel_home) {
		snprintf(line, sizeof(line), i18n_ntr("%d games", s->ngames),
			 s->ngames);
		gfx_text_fit(buf, sizeof(buf), 15, OPT_W - 40, line);
		rtl_text_start(110, y, 15, C_INK, buf);
		y += 22;
		if (opt_emu_line(s)) {
			emu_label(s->emu[0], elab, sizeof(elab));
			snprintf(buf, sizeof(buf), T("Emulator: %s"), elab);
			rtl_text_start(110, y, 15, C_INK, buf);
			y += 22;
		}
	} else {
		const struct ggame *g = &cur_games[sel_game];
		const char *base = strrchr(g->file, '/');
		char id[48];

		base = base ? base + 1 : g->file;
		/* a port's file is its folder (config.json says nothing) */
		if (!ports_id(g, id, sizeof(id)))
			base = id;
		snprintf(line, sizeof(line), T("System: %s"), s->name);
		gfx_text_fit(buf, sizeof(buf), 15, OPT_W - 40, line);
		rtl_text_start(110, y, 15, C_INK, buf);
		y += 22;
		snprintf(line, sizeof(line), T("File: %s"), base);
		gfx_text_fit(buf, sizeof(buf), 15, OPT_W - 40, line);
		rtl_text_start(110, y, 15, C_INK, buf);
		y += 22;
		rtl_text_start(110, y, 15, C_INK, info_size);
		y += 22;
		if (opt_emu_line(s)) {
			emu_label(s->emu[0], elab, sizeof(elab));
			snprintf(buf, sizeof(buf), T("Emulator: %s"), elab);
			rtl_text_start(110, y, 15, C_INK, buf);
			y += 22;
		}
	}
	/* the rows */
	ry = opt_row_y(ninfo, nrows, 0);
	for (i = 0; i < nrows; i++) {
		if (i == opts_sel) {
			gfx_round_rect(100, ry, 440, 30, 10, C_SEL);
			rtl_text_start(110, ry + 7, 16, C_ACCENT, labels[i]);
		} else {
			rtl_text_start(110, ry + 7, 16, C_INK, labels[i]);
		}
		ry += 34;
	}
}

/* the delete confirmation (inside the options panel): Cancel is
 * selected first */
void draw_delete(void)
{
	const struct ggame *g = &cur_games[sel_game];
	static const char *const rows[] = { N_("Cancel"), N_("Delete") };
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
	rtl_text_start(110, T + 16, 20, C_INK, T("Delete this game?"));
	y = T + 48;
	snprintf(line, sizeof(line), T("\"%s\""), g->name);
	gfx_text_fit(buf, sizeof(buf), 15, OPT_W - 40, line);
	rtl_text_start(110, y, 15, C_INK, buf);
	y += 22;
	gfx_text_fit(buf, sizeof(buf), 15, OPT_W - 40,
		     T("The game file and its picture are removed from "
		     "X7DATA."));
	rtl_text_start(110, y, 15, C_INK, buf);
	y += 22;
	rtl_text_start(110, y, 15, C_INK, T("Saves and save states are kept."));
	y = del_row_y(0);	/* 48 + 3*22 + 10: rows after the info */
	for (i = 0; i < 2; i++) {
		if (i == del_sel) {
			gfx_round_rect(100, y, 440, 30, 10, C_SEL);
			rtl_text_start(110, y + 7, 16, C_ACCENT, T(rows[i]));
		} else {
			rtl_text_start(110, y + 7, 16, C_INK, T(rows[i]));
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
	char entry[G_ENTRY_MAX];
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
	}
#endif
}

/* Left/Right on the Emulator row: cycle the choice and save it at
 * once - the system's default on Home, the game's own on the Game
 * page ("System default" removes the game's own line). On a refused
 * write the choice stays as it was and a toast says so */
static void emu_cycle(int right)
{
	const struct gsystem *s = games_get(panel_home ? sel_sys :
					   cur_sys);
	char entry[G_ENTRY_MAX];
	int next;

	if (!s)
		return;
	if (panel_home) {
		next = emu_choice + (right ? 1 : s->nemu - 1);
		if (next > s->nemu)
			next = 1;
		if (settings_set(s->folder, "*", "emulator",
				 s->emu[next - 1])) {
			set_toast(T("Could not save the setting."));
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
	char folder[32], entry[G_ENTRY_MAX], name[120], msg[160];
	int rc, n, j, k;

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
	if (games_entry(cur_sys, sel_game, entry, sizeof(entry))) {
		panel = 1;
		ui_seq++;
		return;
	}
	rc = games_delete(cur_sys, sel_game);
	if (rc == -2) {
		/* the files could not be removed: nothing changed */
		set_toast(T("Could not delete the game."));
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
	colors_invalidate();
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
			 T("Deleted %s (gamelist.xml not updated)"), name);
	else if (rc == -3)
		snprintf(msg, sizeof(msg),
			 T("Could not delete everything of %s"), name);
	else
		snprintf(msg, sizeof(msg), T("Deleted %s"), name);
	set_toast(msg);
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
	int i;

	if (!colors_shell_ref(cur_sys, &ref))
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
		i = colors_auto_for(cur_sys) && col_has_auto ? 1 : 0;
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

/* the options panel and the delete confirmation own the buttons:
 * Up/Down move, A chooses, B (or X) closes; the Emulator and Auto rows
 * cycle with Left/Right */
void panel_key(int k)
{
	const struct gsystem *s = games_get(panel_home ? sel_sys :
					   cur_sys);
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
		if (k == K_UP || k == K_DOWN) {
			del_sel = !del_sel;
			ui_seq++;
		} else if (k == K_A) {
			/* the press shows on the row (it goes with the
			 * dialog when it closes) */
			ripple_press(100, del_row_y(del_sel), 440, 30, 10,
				     C_INK, 0, 480);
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
		ripple_press(100, opt_row_y(opt_ninfo(s), nrows, opts_sel),
			     440, 30, 10, C_INK, 0, 480);
		switch (kinds[opts_sel]) {
		case ROW_INFO:
			ginfo_open(cur_sys, sel_game);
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
