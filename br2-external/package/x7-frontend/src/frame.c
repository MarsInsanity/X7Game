// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * frame - one frame from state to screen.
 *
 * The frame pipeline: the dirty lo rows are the union of the 3D
 * items' bbox rows this and last frame (+1 margin), or all rows when the
 * whole UI changed; the UI is drawn clipped to the matching hi rows; the
 * presented hi rows are the union of this and the previous frame's rows
 * (the hidden page is two frames old).
 */
#include <math.h>
#ifdef X7_HEADLESS
#include <stdio.h>
#include <stdlib.h>
#endif
#include <string.h>
#include <time.h>

#include "app.h"
#include "ease.h"
#include "batpage.h"
#include "display.h"
#include "emptyhome.h"
#include "fb.h"
#include "frame.h"
#include "frametime.h"
#include "gfx.h"
#include "ginfo.h"
#include "i18n.h"
#include "input.h"
#include "kbd.h"
#include "launch.h"
#include "lift.h"
#include "main.h"
#include "motion.h"
#include "nav.h"
#include "options.h"
#include "overlay.h"
#include "pinpick.h"
#include "r3d.h"
#include "ripple.h"
#include "scenes.h"
#include "sysclock.h"
#include "ui.h"
#include "views.h"

/* the rows the last frame presented, and a request for the next one to
 * be full: set by whatever draws on the screen outside draw_frame()
 * (see "the frame" below) */
int prev_hy0, prev_hy1;
int force_next_full;

/* ------------------------------------------------------------ the frame */

/* a row of the 3D buffer cleared to the page colour: the models are drawn
 * on it, so the theme's background is what shows round them */
static void clear_lo(int y, uint16_t bg)
{
	uint16_t *row = &gfx_lo[y][0];
	int x;

	if (bg == 0xFFFF) {
		memset(row, 0xff, 320 * sizeof(uint16_t));
	} else {
		for (x = 0; x < 320; x++)
			row[x] = bg;
	}
}

/* the presented rows are the union of this and the previous frame's;
 * the hidden page is two frames old. The dirty lo rows are the
 * union of the items' bbox rows THIS and LAST frame (a moving
 * item would otherwise smear its old rows); force_next_full makes the
 * frame after a full-screen effect (CRT, black) full. */
static int prev_dy0 = 0, prev_dy1 = 240;
int full_dirty;		/* X7FE_FULLDIRTY (test builds): every frame
				   full, to diff against the dirty-row
				   logic and prove nothing is clipped */
int crt_begun;		/* gfx_crt_begin() ran for this effect */
int ram_pending;		/* /run/x7-ram.state said "pending" */
int black_done;		/* the black frame is up: launch now */
#ifdef X7_HEADLESS
int frame_redraws, frame_fulls;
static long long midframe_skew;	/* X7FE_MIDFRAME_SKEW */
#endif

/* the UI-change flags of the previous frame, for the full-row rule */
static int pv_state = -1, pv_sel = -1, pv_selg = -1, pv_panel = -1;
static int pv_repair = -1, pv_st = -1, pv_gt = -1;
static int pv_minute = -1, pv_textvis = -1, pv_cap = -1;
static int pv_uiseq = -1, pv_kbdseq = -1;
static int pv_badge = -1;

/* The items as the last frame drew them. Items that are the very same
 * this frame (nothing floats, slides or changed its picture) are already
 * in lo and hi as they would be drawn: none of their rows is dirty. A
 * frame drawn outside this bookkeeping (a slide's pictures, the lock, the
 * CRT, the black frame) sets force_next_full, which redraws anyway. */
static struct r3d_item last_items[12];
static int last_nit = -1;
static unsigned last_lgen;

static int items_unchanged(const struct r3d_item *it, int n)
{
	int same = n == last_nit && games_label_gen == last_lgen &&
		   (n == 0 || !memcmp(it, last_items, (size_t)n * sizeof(*it)));

	if (n > 0)
		memcpy(last_items, it, (size_t)n * sizeof(*it));
	last_nit = n;
	last_lgen = games_label_gen;
	return same;
}

/* the rows a0..a1 and b0..b1 have one in common */
static int meets(int a0, int a1, int b0, int b1)
{
	return a0 < b1 && b0 < a1;
}

void draw_frame(double dt)
{
	struct r3d_item items[12];
	int nit = 0, i, y;
	int dy0 = 240, dy1 = 0, hy0, hy1, py0, py1;
	int textvis, full, crt = 0, force_full = 0, ft_corner = 0;
	int toast_box = 0, ty0 = 0, ty1 = 0;
	int ov_box = 0, oy0 = 0, oy1 = 0;
	int rip_box = 0, ry0 = 0, ry1 = 0;
	int bat_box = 0, by0 = 0, by1 = 0;
	/* a flat page, drawn whole or not at all: the Apps and Settings
	 * pages, and the Game info page over the Game page */
	int flat = state == ST_PAGE || ginfo_is_open();
	float t = (float)trans_t;

	if (dt > 0.1)
		dt = 0.1;	/* a late frame must not jump the transitions;
				   the loops also resync the clock after a
				   game or a repair */
	/* Reduce motion: every transition runs on this clock, so a faster
	 * clock is a shorter move (Max: over in the first frame; Mild: a
	 * system opens and Home comes back at once too) */
	trans_t += dt * (double)((state == ST_TO_GAME || state == ST_TO_HOME) &&
				 !motion_opens() ? 1000.0f : motion_speed());
	/* a view with no move of its own (a list) is gone or there at
	 * once: its part of the move is skipped */
	views_skip_moves();
	t = (float)trans_t;
	float_tick(dt);
	status_tick();
	/* the toast's and the pill's time: one reading for the frame, so
	 * what decides the rows and what is drawn agree */
	toast_tick();
	overlay_tick();
	ripple_tick();
	/* the focused tile, card or key rises: the page is drawn again */
	if (lift_tick(dt))
		ui_seq++;
#ifdef X7_HEADLESS
	{
		/* the test build can make the clock move on inside a frame,
		 * between the rows' decision and the drawing */
		static long long skew = -1;

		if (skew < 0) {
			const char *e = getenv("X7FE_MIDFRAME_SKEW");

			skew = e ? atoll(e) : 0;
		}
		midframe_skew = skew;
	}
#endif
	nav_tick(dt);
	if (ginfo_tick(dt))
		ui_seq++;	/* the Game info page scrolls: drawn again */
	if (views_tick(dt))
		ui_seq++;	/* a list glides, or its shelf has news */
	frametime_tick();
	{
		struct tm tm;

		sysclock_now(&tm);
		minute = tm.tm_min;
	}

	/* the smooth scrolling (FastOutSlowIn) and the floating envelope */
	{
		static struct glide gs, ggs;
		double sdt = dt * (double)motion_speed();

		if (motion_level() == MOTION_MAX) {
			scroll = scroll_target;
			gscroll = gscroll_target;
		} else {
			/* the carousels' positions are in items: the
			 * scroll's time is the same however far it goes */
			glide_step(&gs, &scroll, scroll_target, sdt,
				   EASE_SCROLL);
			glide_step(&ggs, &gscroll, gscroll_target, sdt,
				   EASE_SCROLL);
		}
		/* the carousel wraps: once it rests, the numbers go back
		 * into the range of the systems */
		home_settle();
	}
	{
		int gamepage = state == ST_GAME || state == ST_TO_GAME ||
			(state == ST_LAUNCH && t < 0.35f);
		float o = gamepage ?
			(float)(sel_game - gscroll) :
			(scroll_target - scroll);
		/* the floating only runs on the resting pages, and during
		 * the launch lift-off (the first 0.35 s, while the game
		 * carousel is still on screen): the other transitions must
		 * move the items cleanly into place */
		int centred = (state == ST_HOME || state == ST_GAME ||
			      (state == ST_LAUNCH && t < 0.35f)) &&
			fabsf(o) < 0.05f;

		if (centred && !display_dimmed()) {
			float_a += (float)dt / 0.3f;
			if (float_a > 1.0f)
				float_a = 1.0f;
		} else if (centred) {
			/* x7-hwmon dimmed the screen: nobody is looking.
			 * The floating settles over the same 0.3 s and the
			 * page is then still, nothing redrawn until a
			 * button wakes it */
			float_a -= (float)dt / 0.3f;
			if (float_a < 0.0f)
				float_a = 0.0f;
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
	case ST_PAGE:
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
	       /* the letter badge comes and goes: its first and last
		frame must be full (the toast redraws only its own rows,
		see below) */
	       (letter_badge && now_ms() < badge_until) != pv_badge ||
	       (int)scroll_target != pv_st || (int)gscroll_target != pv_gt ||
	       minute != pv_minute || textvis != pv_textvis ||
	       cap_pct != pv_cap;
	pv_state = state; pv_sel = sel_sys; pv_selg = sel_game;
	pv_panel = panel; pv_repair = repair_open;
	pv_uiseq = ui_seq; pv_kbdseq = kbd_seq();

	pv_badge = letter_badge && now_ms() < badge_until;
	pv_st = (int)scroll_target; pv_gt = (int)gscroll_target;
	pv_minute = minute; pv_textvis = textvis; pv_cap = cap_pct;

#ifdef X7_HEADLESS
	{
		/* the test build says when the state changes: how long a move
		 * lasted is read off these lines */
		static int traced = -1;

		if (state != traced) {
			fprintf(stderr, "x7fe: t=%lld ms: state %d -> %d\n",
				now_ms(), traced, state);
			traced = state;
		}
	}
#endif

	/* ------------------------------------------------ the lock screen */
	if (state == ST_LOCK) {
		/* pinpick.c paints the whole screen itself - the wheel,
		 * the lock's lines, the hints - so nothing else of the
		 * page is drawn. Only a screen that changed is painted
		 * and presented: an idle lock would otherwise present
		 * the same frame over and over */
		if (pinpick_lock_dirty()) {
			pinpick_lock_draw();
			fb_present(gfx_hi[0], 0, 480);
			prev_hy0 = 0;
			prev_hy1 = 480;
			force_next_full = 1;
		}
		return;
	}

	/* ------------------------------------------- a move between pages */
	if (state == ST_SLIDE) {
		/* nav.c puts the whole frame together from its two pictures;
		 * every row changes, so every row is presented, and the frame
		 * after the move is a full one */
		nav_slide_frame();
		fb_present(gfx_hi[0], 0, 480);
		prev_hy0 = 0;
		prev_hy1 = 480;
		force_next_full = 1;
		return;
	}

	/* ------------------------------------------------ the black phase */
	if (state == ST_LAUNCH && (launch_is_app() || t >= launch_black_at())) {
		/* the first black frame (with the "Preparing memory" line
		 * when /run/x7-ram.state says pending) goes to BOTH pages,
		 * so it stays up while x7-launch waits for the memory by
		 * itself; then the game starts at once (no 2 s hold) */
		if (!black_done) {
			gfx_set_clip(0, 0, 640, 480);
			gfx_fill(0, 0, 640, 480, COLOR_BLACK);
			if (ram_pending)
				gfx_text_center(320, 231, 16, C_OVL_TEXT2,
					T("Preparing memory, the game starts "
					  "in a few seconds..."));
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
	case ST_GAME:
	case ST_TO_GAME:
	case ST_TO_HOME:
		/* the chosen views' items (views.c): with the carousels, Home
		 * -> Game has the consoles slide down (centre first, sides
		 * 0.05 later), then the cartridges come down into their
		 * slots; Game -> Home the reverse. The Game info page covers
		 * the Game page: nothing is drawn under it */
		nit = views_build(items, 12, t);
		break;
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
		int still = items_unchanged(items, nit);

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
		} else if (still) {
			/* the very items of the last frame, which drew
			 * them (and cleared what they left): nothing to do
			 * for them */
			dy0 = 240;
			dy1 = 0;
		} else {
			dy0 = idy0 < prev_dy0 ? idy0 : prev_dy0;
			dy1 = idy1 > prev_dy1 ? idy1 : prev_dy1;
		}
		prev_dy0 = idy0;
		prev_dy1 = idy1;
		force_next_full = 0;
	}

	/* the frame time readout has a new number: its rows only. On the
	 * Apps and Settings pages (drawn whole or not at all) the corner is
	 * painted on its own further down */
	if (frametime_take_change() && !(dy0 == 0 && dy1 == 240)) {
		if (flat) {
			ft_corner = 1;
		} else if (dy0 >= dy1) {
			dy0 = FRAMETIME_Y0 / 2;
			dy1 = (FRAMETIME_Y1 + 1) / 2;
		} else {
			if (dy0 > FRAMETIME_Y0 / 2)
				dy0 = FRAMETIME_Y0 / 2;
			if (dy1 < (FRAMETIME_Y1 + 1) / 2)
				dy1 = (FRAMETIME_Y1 + 1) / 2;
		}
	}
	/* the empty Games page's animation moved: its rows only */
	{
		int e0, e1;

		if (emptyhome_tick(&e0, &e1) && !(dy0 == 0 && dy1 == 240)) {
			if (dy0 >= dy1) {
				dy0 = e0 / 2;
				dy1 = (e1 + 1) / 2;
			} else {
				if (dy0 > e0 / 2)
					dy0 = e0 / 2;
				if (dy1 < (e1 + 1) / 2)
					dy1 = (e1 + 1) / 2;
			}
		}
	}
	/* the toast came, faded a step, went or changed: its rows only (it
	 * must never cost a whole 3D frame). The Apps and Settings pages put
	 * it back over the pixels kept under it instead, or are drawn whole
	 * when those were not kept */
	if (toast_changed() && !(dy0 == 0 && dy1 == 240) &&
	    toast_rows(&ty0, &ty1)) {
		if (!flat) {
			if (dy0 >= dy1) {
				dy0 = ty0 / 2;
				dy1 = (ty1 + 1) / 2;
			} else {
				if (dy0 > ty0 / 2)
					dy0 = ty0 / 2;
				if (dy1 < (ty1 + 1) / 2)
					dy1 = (ty1 + 1) / 2;
			}
		} else if (toast_can_repaint()) {
			toast_box = 1;
		} else {
			dy0 = 0;
			dy1 = 240;
		}
	}
	/* the volume / brightness pill: the same as the toast */
	if (overlay_changed() && !(dy0 == 0 && dy1 == 240) &&
	    overlay_rows(&oy0, &oy1)) {
		if (!flat) {
			if (dy0 >= dy1) {
				dy0 = oy0 / 2;
				dy1 = (oy1 + 1) / 2;
			} else {
				if (dy0 > oy0 / 2)
					dy0 = oy0 / 2;
				if (dy1 < (oy1 + 1) / 2)
					dy1 = (oy1 + 1) / 2;
			}
		} else if (overlay_can_repaint()) {
			ov_box = 1;
		} else {
			dy0 = 0;
			dy1 = 240;
			toast_box = 0;	/* the whole frame draws it too */
		}
	}
	/* the ripple: the same again, its rows only. On the Apps and
	 * Settings pages it is laid again over the kept pixels; a toast or
	 * the pill in its rows would be cut by that, so the page is drawn
	 * whole then */
	if (ripple_changed() && !(dy0 == 0 && dy1 == 240) &&
	    ripple_rows(&ry0, &ry1)) {
		int s0, s1;

		if (!flat) {
			if (dy0 >= dy1) {
				dy0 = ry0 / 2;
				dy1 = (ry1 + 1) / 2;
			} else {
				if (dy0 > ry0 / 2)
					dy0 = ry0 / 2;
				if (dy1 < (ry1 + 1) / 2)
					dy1 = (ry1 + 1) / 2;
			}
		} else if (ripple_can_repaint() &&
			   !(toast_shown_rows(&s0, &s1) && meets(s0, s1, ry0, ry1)) &&
			   !(toast_box && meets(ty0, ty1, ry0, ry1)) &&
			   !(overlay_shown_rows(&s0, &s1) &&
			     meets(s0, s1, ry0, ry1)) &&
			   !(ov_box && meets(oy0, oy1, ry0, ry1))) {
			rip_box = 1;
		} else {
			dy0 = 0;
			dy1 = 240;
			toast_box = ov_box = 0;	/* the whole frame draws them */
		}
	}
	/* the Battery page's battery floated to another pixel: its box only,
	 * laid over the kept page; a toast, the pill or a press in its rows
	 * would be cut by that, so the page is drawn whole then */
	if (batpage_float_take(&by0, &by1) && !(dy0 == 0 && dy1 == 240)) {
		int s0, s1;

		if (flat &&
		    !(toast_shown_rows(&s0, &s1) && meets(s0, s1, by0, by1)) &&
		    !(toast_box && meets(ty0, ty1, by0, by1)) &&
		    !(overlay_shown_rows(&s0, &s1) && meets(s0, s1, by0, by1)) &&
		    !(ov_box && meets(oy0, oy1, by0, by1)) &&
		    !(rip_box && meets(ry0, ry1, by0, by1))) {
			bat_box = 1;
		} else {
			dy0 = 0;
			dy1 = 240;
			toast_box = ov_box = rip_box = 0;
		}
	}
#ifdef X7_HEADLESS
	/* the test build says how a press is drawn: its rows, or all */
	if (ripple_animating())
		fprintf(stderr, "x7fe: ripple frame full=%d box=%d\n",
			dy0 == 0 && dy1 == 240, rip_box);
	vm_now += midframe_skew;
	if (dy0 < dy1 || ft_corner || toast_box || ov_box || rip_box ||
	    bat_box)
		frame_redraws++;
	if (dy0 == 0 && dy1 == 240)
		frame_fulls++;
#endif

	/* once the CRT effect has its copy, it overwrites every pixel from
	 * that copy: the stage need not be drawn underneath */
	if (!(crt && crt_begun)) {
		/* 1. clear the dirty lo rows, 2. draw the items (scissor) */
		uint16_t bg = nav_bg();	/* a Settings page may have its own */

		for (y = dy0; y < dy1; y++) {
			clear_lo(y, bg);
			memset(&gfx_zb[y][0], 0, 320 * sizeof(float));
		}
		for (i = 0; i < nit; i++)
			r3d_draw(&items[i], dy0, dy1);
		/* the page's own part of the 3D frame (a list's shelf) */
		views_draw_lo(dy0, dy1);
		/* 3. double the rows into hi */
		gfx_double_rows(dy0, dy1);
		/* 4. the UI, clipped to the matching hi rows. The Apps and
		 * Settings pages set clips of their own inside the page, so
		 * they draw only when every row is dirty (they redraw whole
		 * on every change): drawn over an unchanged page, the
		 * anti-aliased edges would thicken */
		if ((!flat && dy0 < dy1) || (dy0 == 0 && dy1 == 240)) {
			gfx_set_clip(0, 2 * dy0, 640, 2 * dy1);
			draw_ui(textvis);
			/* the colour page over the carousel (and over the
			 * Game page's hints), in the same rows: the rows not
			 * drawn again show it already, and drawn over itself
			 * its edges would thicken */
			if (color_page_open())
				draw_color_page();
			/* the Game info page over all of it (a whole frame:
			 * it is drawn whole or not at all) */
			if (ginfo_is_open())
				ginfo_draw();
			/* the press over the page; the toast and the pill
			 * over everything */
			gfx_set_clip(0, 2 * dy0, 640, 2 * dy1);
			ripple_draw();
			draw_toast_if_up();
			overlay_draw_if_up();
			gfx_set_clip(0, 0, 640, 480);
		}
		/* the readout's corner of a page: the header there again
		 * on the page colour (nothing of the page reaches it) */
		if (ft_corner) {
			gfx_set_clip(FRAMETIME_X0, FRAMETIME_Y0, 640,
				     FRAMETIME_Y1);
			gfx_fill(FRAMETIME_X0, FRAMETIME_Y0, 640 - FRAMETIME_X0,
				 FRAMETIME_Y1 - FRAMETIME_Y0, nav_bg());
			draw_header();
			gfx_set_clip(0, 0, 640, 480);
		}
		if (bat_box)
			batpage_float_repaint();
		if (rip_box)
			ripple_repaint();
		if (toast_box)
			toast_repaint();
		if (ov_box)
			overlay_repaint();
	}
	/* the CRT effect runs on the whole frame (the copy is made once,
	 * at the effect's first frame, when hi is complete) */
	if (crt) {
#ifdef X7_HEADLESS
		/* the test build says when the CRT effect runs (Reduce
		 * motion Mild and Max have none) */
		fprintf(stderr, "x7fe: t=%lld ms: crt\n", now_ms());
#endif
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
	if (ft_corner) {
		if (hy0 >= hy1) {
			hy0 = FRAMETIME_Y0;
			hy1 = FRAMETIME_Y1;
		} else {
			hy0 = hy0 < FRAMETIME_Y0 ? hy0 : FRAMETIME_Y0;
			hy1 = hy1 > FRAMETIME_Y1 ? hy1 : FRAMETIME_Y1;
		}
	}
	if (rip_box) {
		if (hy0 >= hy1) {
			hy0 = ry0;
			hy1 = ry1;
		} else {
			hy0 = hy0 < ry0 ? hy0 : ry0;
			hy1 = hy1 > ry1 ? hy1 : ry1;
		}
	}
	if (toast_box) {
		if (hy0 >= hy1) {
			hy0 = ty0;
			hy1 = ty1;
		} else {
			hy0 = hy0 < ty0 ? hy0 : ty0;
			hy1 = hy1 > ty1 ? hy1 : ty1;
		}
	}
	if (ov_box) {
		if (hy0 >= hy1) {
			hy0 = oy0;
			hy1 = oy1;
		} else {
			hy0 = hy0 < oy0 ? hy0 : oy0;
			hy1 = hy1 > oy1 ? hy1 : oy1;
		}
	}
	if (bat_box) {
		if (hy0 >= hy1) {
			hy0 = by0;
			hy1 = by1;
		} else {
			hy0 = hy0 < by0 ? hy0 : by0;
			hy1 = hy1 > by1 ? hy1 : by1;
		}
	}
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

/* The Games page as a picture for a slide: the same steps as a full frame
 * of draw_frame(), for the resting Home or Game page; the arriving page
 * with the floating off (the page at rest), the leaving one as it is on
 * screen. The dirty-row bookkeeping does
 * not know about it: the next frame is a full one. */
void frame_render_games(int gstate, int leaving)
{
	struct r3d_item items[12];
	int nit, i, y, saved_state = state;
	float saved_float = float_a;
	long long saved_badge = badge_until;

	state = gstate;
	if (!leaving)
		float_a = 0;
	/* the toast and the badge are not part of the page: the toast is
	 * drawn over a slide by nav.c, and the badge stays with the page at
	 * rest */
	badge_until = 0;
	nit = views_build(items, 12, 0);
	for (y = 0; y < 240; y++) {
		clear_lo(y, pal->bg);
		memset(&gfx_zb[y][0], 0, 320 * sizeof(float));
	}
	for (i = 0; i < nit; i++)
		r3d_draw(&items[i], 0, 240);
	views_draw_lo(0, 240);
	gfx_double_rows(0, 240);
	gfx_set_clip(0, 0, 640, 480);
	draw_ui(1);
	state = saved_state;
	float_a = saved_float;

	badge_until = saved_badge;
	force_next_full = 1;
}
