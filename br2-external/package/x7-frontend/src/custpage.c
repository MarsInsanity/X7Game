// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * custpage - the Customization page, see custpage.h.
 *
 * The colours a user picked for a game are never changed here except by
 * "Reset cartridge colors": the mode only decides what the games without a
 * choice of their own show (colors.c).
 */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "colors.h"
#include "custpage.h"
#include "games.h"
#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "nav.h"
#include "radio.h"
#include "ui.h"
#include "wlist.h"

#define N(a)	((int)(sizeof(a) / sizeof((a)[0])))

/* the choice's order, and the setting's mode for each */
static const char *const mode_opts[] = { N_("All systems"),
					 N_("Per system"), N_("Off") };
static const int mode_of[] = { COLORS_AUTO_ALL, COLORS_AUTO_SYSTEMS,
			       COLORS_AUTO_OFF };

enum { C_MODE = 1, C_SYSTEMS, C_RESET };

static int mode_pos(void)
{
	int m = colors_auto_mode(), i;

	for (i = 0; i < N(mode_of); i++)
		if (mode_of[i] == m)
			return i;
	return N(mode_of) - 1;
}

static void custom_build(struct page *p)
{
	struct wlist *l = &p->wl;
	struct wrow *r;

	wl_begin(l, l->view_top);
	r = wl_choice(l, C_MODE, T("Cartridge colors"), mode_opts, N(mode_opts),
		      mode_pos());
	snprintf(r->sub, sizeof(r->sub), "%s",
		 T("Automatic colors from the pictures"));
	if (colors_auto_mode() == COLORS_AUTO_SYSTEMS)
		wl_row(l, C_SYSTEMS, T("Systems"), T("Which systems have them"),
		       NULL, WF_CHEVRON);
	wl_row(l, C_RESET, T("Reset cartridge colors"),
	       T("Forget the colors picked for single games"), NULL,
	       WF_CHEVRON);
	wl_end(l);
}

static void set_mode(int pos)
{
	if (colors_auto_set_mode(mode_of[pos]))
		set_toast(T("Could not save the setting"));
	/* the carousels show the new colours: every cached answer goes */
	colors_invalidate();
}

static void mode_picked(int idx, void *ctx)
{
	set_mode(idx);
}

static void reset_colors_open(void);
static const struct page_def pd_systems;

static void custom_act(struct page *p, int ev, int id)
{
	const struct wrow *r = &p->wl.rows[p->wl.focus];

	switch (id) {
	case C_MODE:
		if (ev == WL_ACTIVATE)
			radio_open("Cartridge colors", mode_opts, N(mode_opts),
				   r->pos, mode_picked, NULL);
		else
			set_mode(r->pos);
		break;
	case C_SYSTEMS:
		nav_push(&pd_systems, NULL);
		break;
	case C_RESET:
		reset_colors_open();
		break;
	}
}

const struct page_def pd_custom = {
	.name = N_("Customization"),
	.build = custom_build,
	.act = custom_act,
};

/* ------------------------------------------------------- the systems */

static void systems_build(struct page *p)
{
	struct wlist *l = &p->wl;
	int n = games_nshown(), i;

	wl_begin(l, l->view_top);
	for (i = 0; i < n; i++) {
		const struct gsystem *s = games_get(i);

		if (s)
			wl_toggle(l, 1 + i, s->name, NULL, colors_auto_sys(i));
	}
	if (!n)
		wl_text(l, T("No systems with games"));
	wl_end(l);
}

static void systems_act(struct page *p, int ev, int id)
{
	if (id < 1)
		return;
	if (colors_auto_sys_set(id - 1, p->wl.rows[p->wl.focus].on))
		set_toast(T("Could not save the setting"));
	colors_invalidate();
}

static const struct page_def pd_systems = {
	.name = N_("Systems"),
	.build = systems_build,
	.act = systems_act,
};

/* ------------------------------------------- the reset of the colours */

#define PANEL_X		60
#define PANEL_Y		120
#define PANEL_W		520
#define PANEL_H		270
#define TEXT_X		84
#define TEXT_W		400	/* the paragraphs' lines */

static int sel;			/* 0 Cancel, 1 Reset */

static void reset_draw(struct page *p)
{
	static const char *const rows[2] = { N_("Cancel"),
					     N_("Reset cartridge colors") };
	const char *p1 = T("The colors picked for single games are "
			   "forgotten: those games show what the Cartridge "
			   "colors setting gives them.");
	const char *p2 = T("The setting itself, the emulators and the games "
			   "stay.");
	/* the panel grows down when a language needs more lines */
	int n = gfx_text_nlines(15, TEXT_W, p1) +
		gfx_text_nlines(15, TEXT_W, p2) + 1;
	int extra = 56 + 22 * n + 46 - (PANEL_H - 80), i;

	if (extra < 0)
		extra = 0;
	draw_panel_chrome(PANEL_X, PANEL_Y, PANEL_W, PANEL_H + extra);
	gfx_text(TEXT_X, PANEL_Y + 16, 20, C_INK, T("Reset cartridge colors?"));
	gfx_text_para(TEXT_X, gfx_text_para(TEXT_X, PANEL_Y + 56, 15, 22,
					    TEXT_W, C_INK, p1) + 22,
		      15, 22, TEXT_W, C_INK, p2);
	for (i = 0; i < 2; i++) {
		int ry = PANEL_Y + PANEL_H + extra - 80 + i * 36;

		if (i == sel) {
			gfx_round_rect(PANEL_X + 16, ry, PANEL_W - 32, 30, 10,
				       C_SEL);
			gfx_text(TEXT_X, ry + 7, 16, C_ACCENT, T(rows[i]));
		} else {
			gfx_text(TEXT_X, ry + 7, 16, C_INK, T(rows[i]));
		}
	}
}

static int reset_key(struct page *p, int k)
{
	if (k == K_UP || k == K_DOWN) {
		sel = k == K_DOWN;
		return 1;
	}
	if (k != K_A)
		return 0;	/* B cancels, like the Cancel row */
	if (sel) {
		int bad = colors_reset_choices();

		nav_pop();
		set_toast(bad ? T("Could not reset the cartridge colors") :
				T("Cartridge colors reset"));
	} else {
		nav_pop();
	}
	return 1;
}

static int reset_hints(struct page *p, const char *const **letters,
		       const char *const **labels)
{
	static const char *const l[] = { "B", "A" };
	static const char *const n[] = { N_("CANCEL"), N_("SELECT") };

	*letters = l;
	*labels = n;
	return 2;
}

static const struct page_def pd_reset_colors = {
	.name = N_("Reset cartridge colors"),
	.key = reset_key,
	.draw = reset_draw,
	.hints = reset_hints,
};

static void reset_colors_open(void)
{
	sel = 0;		/* Cancel is picked first */
	nav_push(&pd_reset_colors, NULL);
}
