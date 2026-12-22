// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * frame - one frame from state to screen.
 *
 * The frame pipeline: the dirty lo rows are the union of the 3D
 * items' bbox rows this and last frame (+1 margin), or all rows when the
 * whole UI changed; the UI is drawn clipped to the matching hi rows; the
 * presented hi rows are the union of this and the previous frame's rows
 * (the hidden page is two frames old).
 *
 * Right to left only the frame time's corner moves (to the left, with the
 * status bar); the rest of what it draws itself is full width or centred.
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#ifdef X7_HEADLESS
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
#include "dialog.h"
#include "frame.h"
#include "frametime.h"
#include "games.h"
#include "gfx.h"
#include "ginfo.h"
#include "i18n.h"
#include "input.h"
#include "kbd.h"
#include "launch.h"
#include "lift.h"
#include "main.h"
#include "mirror.h"
#include "motion.h"
#include "movelog.h"
#include "nav.h"
#include "options.h"
#include "overlay.h"
#include "perf.h"
#include "pinpick.h"
#include "r3d.h"
#include "ripple.h"
#include "scenes.h"
#include "usage.h"
#include "switcher.h"
#include "sysclock.h"
#include "ui.h"
#include "usbxfer.h"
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

	PF(clear_px, 320);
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
int rom_cache_pending;		/* a Neo Geo game builds its ROM cache: about
				   this many seconds */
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

/* the rows a..b added to y0..y1 (an empty y0..y1 becomes a..b) */
static void rows_add(int *y0, int *y1, int a, int b)
{
	if (*y0 >= *y1) {
		*y0 = a;
		*y1 = b;
		return;
	}
	if (*y0 > a)
		*y0 = a;
	if (*y1 < b)
		*y1 = b;
}

/* the lo rows a band of hi rows y0..y1 covers, added to the dirty rows */
static void lo_add(int *dy0, int *dy1, int y0, int y1)
{
	rows_add(dy0, dy1, y0 / 2, (y1 + 1) / 2);
}

/* every lo row dirty: the whole frame is drawn */
static int all_rows(int dy0, int dy1)
{
	return dy0 == 0 && dy1 == 240;
}

/* ------------------------------------------------------ the box layers */

/* The things drawn over the page that change by themselves: the toast,
 * the volume / brightness pill, the press ripple, the Battery page's
 * floating battery and the Storage and Memory pages' bar while it grows
 * (usage.c). On the 3D
 * pages a change adds its rows to the dirty
 * rows. The flat pages (Apps, Settings, the Game info page) are drawn
 * whole or not at all, so there a layer that can is laid again over the
 * kept pixels on its own ("a box"); one that would cut a layer above it
 * (shown there, or boxed there this frame), or that cannot, makes the
 * frame whole. */
enum { LY_TOAST, LY_OVERLAY, LY_RIPPLE, LY_BATTERY, LY_STORAGE, LY_N };

static int bat_y0, bat_y1, stor_y0, stor_y1;

static int toast_take(void) { return toast_changed(); }
static int overlay_take(void) { return overlay_changed(); }
static int ripple_take(void) { return ripple_changed(); }
static int bat_take(void) { return batpage_float_take(&bat_y0, &bat_y1); }
static int bat_rows(int *y0, int *y1)
{
	*y0 = bat_y0;
	*y1 = bat_y1;
	return 1;
}
static int stor_take(void) { return usage_bar_take(&stor_y0, &stor_y1); }
static int stor_rows(int *y0, int *y1)
{
	*y0 = stor_y0;
	*y1 = stor_y1;
	return stor_y1 > stor_y0;
}
static int always(void) { return 1; }

static const struct layer {
	int (*changed)(void);		/* called every frame (it takes the
					   change in) */
	int (*rows)(int *y0, int *y1);	/* its hi rows, 0: none */
	int (*shown)(int *y0, int *y1);	/* on screen in these rows (NULL:
					   not asked) */
	int (*can_repaint)(void);	/* the pixels under it were kept */
	void (*repaint)(void);
	unsigned above;			/* the layers a repaint would cut */
	int flat_only;			/* off a flat page a change makes the
					   frame whole */
} layers[LY_N] = {
	[LY_TOAST] = { toast_take, toast_rows, toast_shown_rows,
		       toast_can_repaint, toast_repaint, 0, 0 },
	[LY_OVERLAY] = { overlay_take, overlay_rows, overlay_shown_rows,
			 overlay_can_repaint, overlay_repaint, 0, 0 },
	[LY_RIPPLE] = { ripple_take, ripple_rows, NULL, ripple_can_repaint,
			ripple_repaint,
			1u << LY_TOAST | 1u << LY_OVERLAY, 0 },
	[LY_BATTERY] = { bat_take, bat_rows, NULL, always,
			 batpage_float_repaint,
			 1u << LY_TOAST | 1u << LY_OVERLAY | 1u << LY_RIPPLE, 1 },
	[LY_STORAGE] = { stor_take, stor_rows, NULL, usage_bar_can_repaint,
			 usage_bar_repaint,
			 1u << LY_TOAST | 1u << LY_OVERLAY | 1u << LY_RIPPLE, 1 },
};

/* the order the boxes are painted in: the pages' own (the battery, the
 * storage bar) first, the pill last, over everything */
static const int paint_order[LY_N] = { LY_BATTERY, LY_STORAGE, LY_RIPPLE,
				       LY_TOAST, LY_OVERLAY };

struct boxes {
	int on[LY_N];			/* repainted on its own this frame */
	int y0[LY_N], y1[LY_N];		/* its rows */
};

/* would a repaint of the rows y0..y1 cut one of the layers in mask? */
static int cuts(const struct boxes *b, unsigned mask, int y0, int y1)
{
	int j, s0, s1;

	for (j = 0; j < LY_N; j++) {
		if (!(mask & 1u << j))
			continue;
		if (layers[j].shown && layers[j].shown(&s0, &s1) &&
		    meets(s0, s1, y0, y1))
			return 1;
		if (b->on[j] && meets(b->y0[j], b->y1[j], y0, y1))
			return 1;
	}
	return 0;
}

/* each layer's change: its rows dirty, a box, or the whole frame; 1 when
 * any layer changed */
static int layer_rows(struct boxes *b, int flat, int *dy0, int *dy1)
{
	int i, j, any = 0;

	for (i = 0; i < LY_N; i++) {
		const struct layer *l = &layers[i];
		int y0, y1;

		if (!l->changed())
			continue;
		any = 1;
		if (all_rows(*dy0, *dy1) || !l->rows(&y0, &y1))
			continue;
		b->y0[i] = y0;
		b->y1[i] = y1;
		if (!flat && !l->flat_only) {
			lo_add(dy0, dy1, y0, y1);
		} else if (flat && l->can_repaint() &&
			   !cuts(b, l->above, y0, y1)) {
			b->on[i] = 1;
		} else {
			*dy0 = 0;
			*dy1 = 240;
			for (j = 0; j < i; j++)
				b->on[j] = 0;	/* the whole frame draws them */
		}
	}
	return any;
}

/* ------------------------------------------------- the remote control's dot */

/* A PC is connected over the USB cable and drives the console: the remote
 * daemon says so in /run/x7-remote.state (docs/REMOTE-PLAN.md 4), and the
 * header's corner dot shows it, so a person holding the console can see
 * the cable is watching. Read like the battery's state (ui.c's
 * status_tick): once a second, not per frame. A change is a whole frame
 * (ui_seq). */
#define REMOTE_STATE	"/run/x7-remote.state"
static int dot_on;		/* 1 while the state file says connected */

static void dot_tick(void)
{
	static long long at;
	long long t = now_ms();
	char path[600], buf[32];
	FILE *f;
	int on = 0;

	if (at && t - at < 1000)
		return;
	at = t;
	path_of(path, sizeof(path), REMOTE_STATE);
	f = fopen(path, "re");
	if (f) {
		if (fgets(buf, sizeof(buf), f) &&
		    !strncmp(buf, "connected", 9))
			on = 1;
		fclose(f);
	}
	if (on != dot_on) {
		dot_on = on;
		ui_seq++;
	}
}

/* The dot itself, drawn by the header (ui.c's draw_header, next to the
 * frame time's readout): 6 px across in its own 8 px box, under the L/R
 * badge at the start side, which nothing else ever draws in - a dot that
 * went is erased with the page colour, and no other row ever has to know
 * about it. The box ends at row 47: the breadcrumb below starts at 48
 * (nav.c's CRUMB_TOP), and a taller box would paint over it */
#define DOT_X0	15		/* the box, left to right */
#define DOT_Y0	40
#define DOT_W	8
#define DOT_H	8
#define DOT_R	3		/* the dot inside it */
void remote_dot_draw(void)
{
	int x = rtl_x(DOT_X0, DOT_W);

	/* rtl: placed - a dot has no left or right; the box moves whole */
	gfx_fill(x, DOT_Y0, DOT_W, DOT_H, nav_bg());
	if (dot_on)
		gfx_circle(x + DOT_W / 2, DOT_Y0 + DOT_H / 2, DOT_R,
			   C_ACCENT);
}

/* --------------------------------------------------- the frame's parts */

/* everything that moves with time: the transitions' clock, the scrolls,
 * the floating envelope, the toast, the pill, the pages' ticks */
static void frame_ticks(double dt)
{
	float t;

	/* Reduce motion: every transition runs on this clock, so a faster
	 * clock is a shorter move (Max: over in the first frame; Mild: a
	 * system opens and Home comes back at once too) */
	trans_t += dt * (double)((state == ST_TO_GAME || state == ST_TO_HOME ||
				  state == ST_FOLDER_IN ||
				  state == ST_FOLDER_OUT) && !motion_opens() ?
				 1000.0f : motion_speed());
	/* a view with no move of its own (a list) is gone or there at
	 * once: its part of the move is skipped */
	views_skip_moves();
	t = (float)trans_t;
	float_tick(dt);
	status_tick();
	dot_tick();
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
	if (dialog_animating())
		ui_seq++;	/* a dialog opens: whole frames meanwhile */
	/* the computer has X7DATA: the lists (and the pictures they read) are
	 * let go and not drawn */
	if (usbx_full())
		views_release();
	else if (views_tick(dt))
		ui_seq++;	/* a list glides, or its shelf has news */
	frametime_tick();
	/* the status bar's minute: a new one redraws the frame - only
	 * while the bar shows the time (clock_show); otherwise it stays -1
	 * and nothing wakes for it */
	if (ui_clock_shown()) {
		struct tm tm;

		sysclock_now(&tm);
		minute = tm.tm_min;
	} else {
		minute = -1;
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
}

/* is the page text on screen? (it decides the full-row rule and what
 * draw_ui() shows) */
static int text_visible(float t)
{
	switch (state) {
	case ST_HOME:
	case ST_GAME:
	case ST_SEARCH:
	case ST_PAGE:
		return 1;
	case ST_TO_GAME:
		return t >= TO_GAME_END;
	case ST_TO_HOME:
		return t >= TO_HOME_END;
	case ST_FOLDER_IN:
		return t >= TO_GAME_END;
	case ST_FOLDER_OUT:
		return t >= TO_HOME_END;
	default:
		return 0;
	}
}

/* The whole UI changed: every row is dirty. The static pages (the Search
 * page and the panels) bump ui_seq / kbd_seq on every change they act on,
 * so watching the counters catches them without the page listing every
 * piece of its state */
static int ui_changed(int textvis)
{
	int badge = letter_badge && now_ms() < badge_until;
	int full;

	full = state != pv_state || sel_sys != pv_sel ||
	       sel_game != pv_selg || panel != pv_panel ||
	       ui_seq != pv_uiseq || kbd_seq() != pv_kbdseq ||
	       repair_open != pv_repair ||
	       /* the letter badge comes and goes: its first and last
		frame must be full (the toast redraws only its own rows,
		see below) */
	       badge != pv_badge ||
	       (int)scroll_target != pv_st || (int)gscroll_target != pv_gt ||
	       minute != pv_minute || textvis != pv_textvis ||
	       cap_pct != pv_cap;
	pv_state = state; pv_sel = sel_sys; pv_selg = sel_game;
	pv_panel = panel; pv_repair = repair_open;
	pv_uiseq = ui_seq; pv_kbdseq = kbd_seq();
	pv_badge = badge;
	pv_st = (int)scroll_target; pv_gt = (int)gscroll_target;
	pv_minute = minute; pv_textvis = textvis; pv_cap = cap_pct;
	return full;
}

/* The frames drawn whole by someone else: the lock screen, a move between
 * tabs, the black frame before a launch. 1: this frame was one of them */
static int other_frame(float t)
{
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
		return 1;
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
		return 1;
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
				gfx_text_center(320, rom_cache_pending ? 215 : 231,
					16, C_OVL_TEXT2,
					T("Preparing memory, the game starts "
					  "in a few seconds..."));
			/* the Neo Geo core builds the ROM cache file of a
			 * big game on this frame (launch.c rom_cache_game()) */
			if (rom_cache_pending) {
				char line[256];

				snprintf(line, sizeof(line),
					 i18n_ntr("Getting the game ready. Its "
						  "first start takes about %d "
						  "seconds.", rom_cache_pending),
					 rom_cache_pending);
				gfx_text_center(320, ram_pending ? 247 : 231, 16,
						C_OVL_TEXT2, line);
			}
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
		return 1;
	}
	return 0;
}

/* the 3D items of the page (12 at most); *crt: the CRT effect runs */
static int build_items(struct r3d_item *items, float t, int *crt)
{
	switch (state) {
	case ST_HOME:
	case ST_GAME:
	case ST_TO_GAME:
	case ST_TO_HOME:
	case ST_FOLDER_IN:
	case ST_FOLDER_OUT:
		/* the chosen views' items (views.c): with the carousels, Home
		 * -> Game has the consoles slide down (centre first, sides
		 * 0.05 later), then the cartridges come down into their
		 * slots; Game -> Home the reverse. The Game info page covers
		 * the Game page: nothing is drawn under it. A folder opened
		 * or left moves the cartridges the same way */
		return views_build(items, 12, t);
	case ST_LAUNCH:
	case ST_RETURN:
		return build_stage(items, 12, t, crt);
	default:
		/* the Search page is flat: no 3D items, the white page and
		 * the UI are all there is */
		return 0;
	}
}

/* The dirty lo rows: the items' bbox rows (+1 margin) THIS frame unioned
 * with LAST frame's (otherwise a moving item smears), none when the items
 * are the very ones of the last frame, or all rows when the UI changed
 * or a full-screen effect just ran */
static void item_rows(const struct r3d_item *items, int nit, int whole,
		      int *dy0, int *dy1)
{
	int idy0 = 240, idy1 = 0, i;
	int still = items_unchanged(items, nit);

	for (i = 0; i < nit; i++) {
		int b0 = items[i].bbox[1] - 1, b1 = items[i].bbox[3] + 1;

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
	/* the stage (launch/return): the lid or door swings outside the
	 * body box r3d_bbox() estimates, so its rows would be clipped by
	 * the scissor; the stage is the only thing on screen then, so
	 * dirty every row */
	if (whole || force_next_full || full_dirty ||
	    state == ST_LAUNCH || state == ST_RETURN) {
		*dy0 = 0;
		*dy1 = 240;
	} else if (still) {
		/* the very items of the last frame, which drew them (and
		 * cleared what they left): nothing to do for them */
		*dy0 = 240;
		*dy1 = 0;
	} else {
		*dy0 = idy0 < prev_dy0 ? idy0 : prev_dy0;
		*dy1 = idy1 > prev_dy1 ? idy1 : prev_dy1;
	}
	prev_dy0 = idy0;
	prev_dy1 = idy1;
	force_next_full = 0;
}

/* the dirty rows drawn: the 3D buffer, doubled into hi, the UI over it,
 * then the corner and the boxes laid over the kept page */
static void render(struct r3d_item *items, int nit, int dy0, int dy1,
		   int flat, int textvis, int ft_corner,
		   const struct boxes *b)
{
	uint16_t bg = nav_bg();	/* a Settings page may have its own */
	int i, y;

	/* 1. clear the dirty lo rows (a view that paints every row it is
	 * given, views.h's fills_lo, does so in draw_lo), 2. the page's own
	 * part of the 3D frame (a list's shelf), 3. the items over it
	 * (scissor): what moves in a move or the launch (the carousel's
	 * consoles, the stage's console) goes in front of a list's ledge,
	 * whose model's depth is another camera's. The depth of the dirty
	 * rows is cleared by whoever draws there (draw_lo, the switcher, or
	 * below for the items), never twice. The test build's FULLDIRTY
	 * clears every row first, as the whole-frame reference. */
	{
		int pg = views_page_up();
		int filled = !full_dirty && !switcher_is_open() &&
			     !usbx_full() && pg >= 0 && view_of(pg)->fills_lo;

		for (y = dy0; y < dy1; y++) {
			if (!filled)
				clear_lo(y, bg);
			if (switcher_is_open())
				memset(&gfx_zb[y][0], 0,
				       320 * sizeof(float));
		}
	}
	/* the Game Switcher stands over Home: its framed pictures are the
	 * page's 3D then, and Home's (the list's shelf, the carousel) is
	 * not drawn under it at all */
	if (switcher_is_open())
		switcher_draw_lo(dy0, dy1);
	else if (!usbx_full())
		views_draw_lo(dy0, dy1);
	if (nit > 0)
		for (y = dy0; y < dy1; y++)
			memset(&gfx_zb[y][0], 0, 320 * sizeof(float));
	for (i = 0; i < nit; i++)
		r3d_draw(&items[i], dy0, dy1);
	/* 3b. the glass of every item (a see-through shell: the Ports R36S)
	 * over all their solids, far to near; and no glow halo on the
	 * carousel (the queued glow goes). Both empty without glass or glow,
	 * and must run every frame that drew (r3d.h) */
	r3d_flush_glass();
	r3d_glow_halo(0);
	/* 4. double the rows into hi */
	gfx_double_rows(dy0, dy1);
	movelog_mark(MV_LO);
	/* 5. the UI, clipped to the matching hi rows. The Apps and
	 * Settings pages set clips of their own inside the page, so they
	 * draw only when every row is dirty (they redraw whole on every
	 * change): drawn over an unchanged page, the anti-aliased edges
	 * would thicken. No row dirty: no UI either */
	if ((!flat && dy0 < dy1) || all_rows(dy0, dy1)) {
		gfx_set_clip(0, 2 * dy0, 640, 2 * dy1);
		draw_ui(textvis);
		/* a list page in a move: its rows and its ledge's text,
		 * which the page text above leaves out then */
		views_draw_over();
		/* the colour page over the carousel (and over the Game
		 * page's hints), in the same rows: the rows not drawn again
		 * show it already, and drawn over itself its edges would
		 * thicken */
		if (color_page_open())
			draw_color_page();
		/* the Game info page over all of it (a whole frame: it is
		 * drawn whole or not at all) */
		if (ginfo_is_open())
			ginfo_draw();
		/* the press over the page; the toast and the pill over
		 * everything */
		gfx_set_clip(0, 2 * dy0, 640, 2 * dy1);
		ripple_draw();
		draw_toast_if_up();
		overlay_draw_if_up();
		gfx_set_clip(0, 0, 640, 480);
	}
	/* the readout's corner of a page: the header there again on the
	 * page colour (nothing of the page reaches it) */
	if (ft_corner) {
		/* the status bar's corner: at the left right to left */
		int fx = rtl_x(FRAMETIME_X0, 640 - FRAMETIME_X0);

		gfx_set_clip(fx, FRAMETIME_Y0, fx + 640 - FRAMETIME_X0,
			     FRAMETIME_Y1);
		gfx_fill(fx, FRAMETIME_Y0, 640 - FRAMETIME_X0,
			 FRAMETIME_Y1 - FRAMETIME_Y0, nav_bg());
		draw_header();
		gfx_set_clip(0, 0, 640, 480);
	}
	for (i = 0; i < LY_N; i++)
		if (b->on[paint_order[i]])
			layers[paint_order[i]].repaint();
}

/* Just the model's rectangle on a shelf at rest (views.h's rect): its lo
 * pixels and depth, doubled into hi within the same columns; the page's
 * text, header and spines around it are left as they are. */
static void render_rect(int x0, int y0, int x1, int y1)
{
	int pg = views_page_up();

	if (pg < 0 || !view_of(pg)->draw_lo_rect)
		return;
	view_of(pg)->draw_lo_rect(x0, y0, x1, y1);
	gfx_double_rows_x(y0, y1, x0, x1);
	movelog_mark(MV_LO);
}

void draw_frame(double dt)
{
	struct r3d_item items[12];
	struct boxes b;
	int nit, dy0 = 240, dy1 = 0, hy0, hy1, py0, py1, i;
	int textvis, full, crt = 0, force_full = 0, ft_corner = 0;
	int partial = 0, rx0 = 0, ry0 = 0, rx1 = 0, ry1 = 0, extra = 0;
	/* a flat page, drawn whole or not at all: the Apps and Settings
	 * pages, and the Game info page over the Game page */
	int flat = state == ST_PAGE || ginfo_is_open() || usbx_full();
	float t;
#ifdef X7_HEADLESS
	unsigned long long reads = x7pf.x7l_reads;
#endif

	if (dt > 0.1)
		dt = 0.1;	/* a late frame must not jump the transitions;
				   the loops also resync the clock after a
				   game or a repair */
	movelog_begin();
	frame_ticks(dt);
	movelog_mark(MV_TICK);
	/* the folder move's half way: trans_t has advanced for this frame but
	 * the list has not been built yet. Do it here (tick_state runs too
	 * late), so the crossing frame draws the new list, opening or closing. */
	if ((state == ST_FOLDER_IN || state == ST_FOLDER_OUT) &&
	    trans_t >= (state == ST_FOLDER_IN ? TO_GAME_IN : TO_HOME_IN))
		fold_apply();
#ifdef X7_HEADLESS
	/* the test build reads the list switch at the threshold frame: full=1
	 * means the fold was applied before this frame was rendered */
	if (state == ST_FOLDER_IN || state == ST_FOLDER_OUT)
		fprintf(stderr, "x7fe: folder frame %s t=%lld trans=%.3f full=%d\n",
			state == ST_FOLDER_IN ? "in" : "out",
			now_ms(), trans_t, force_next_full);
#endif
	t = (float)trans_t;
	textvis = text_visible(t);
	full = ui_changed(textvis);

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
	if (other_frame(t))
		return;

	label_tick();
	/* under the Game Switcher Home has no items: it is not drawn (the
	 * switcher's frames ask for whole frames while they move); nor under
	 * the transfer screen, which has the whole screen */
	nit = switcher_is_open() || usbx_full() ? 0 :
	      build_items(items, t, &crt);
	if (crt)
		force_full = 1;
	item_rows(items, nit, full || force_full, &dy0, &dy1);
	/* what the page moves by itself (a list's model floating or
	 * spinning, a list in a move): its rows. Asked every frame, so the
	 * page knows the rows it took the frame before */
	if (!flat && !switcher_is_open()) {
		int v0, v1;

		if (views_rows(&v0, &v1) && !all_rows(dy0, dy1))
			rows_add(&dy0, &dy1, v0, v1);
	}

	/* the frame time readout has a new number: its rows only. On the
	 * Apps and Settings pages (drawn whole or not at all) the corner is
	 * painted on its own further down */
	if (frametime_take_change()) {
		extra = 1;
		if (!all_rows(dy0, dy1)) {
			if (flat)
				ft_corner = 1;
			else
				lo_add(&dy0, &dy1, FRAMETIME_Y0,
				       FRAMETIME_Y1);
		}
	}
	/* the empty Games page's animation moved: its rows only */
	{
		int e0, e1;

		if (emptyhome_tick(&e0, &e1)) {
			extra = 1;
			if (!all_rows(dy0, dy1))
				lo_add(&dy0, &dy1, e0, e1);
		}
	}
	/* the toast, the pill, the press, the battery: their rows, a box,
	 * or the whole frame */
	memset(&b, 0, sizeof(b));
	if (layer_rows(&b, flat, &dy0, &dy1))
		extra = 1;
	/* a model's rectangle alone on a resting shelf: the page's own
	 * layers are clear of it, so just that rectangle is drawn */
	if (dy0 < dy1 && !extra && !flat && !switcher_is_open() &&
	    !usbx_full() && nit == 0 && !full && !force_full && !full_dirty &&
	    !crt && (state == ST_HOME || state == ST_GAME) && !panel &&
	    !repair_open && !usbx_open() &&
	    !(letter_badge && now_ms() < badge_until)) {
		int pg = views_page_up(), z0, z1;

		for (i = 0; i < LY_N; i++)
			if (layers[i].shown && layers[i].shown(&z0, &z1))
				extra = 1;
#ifdef X7_HEADLESS
		if (gfx_drawlog_on())
			extra = 1;
#endif
		if (!extra && pg >= 0 && view_of(pg)->rect &&
		    view_of(pg)->draw_lo_rect &&
		    view_of(pg)->rect(&rx0, &ry0, &rx1, &ry1) &&
		    rx0 >= 0 && rx1 <= 320 && ry0 >= 0 && ry1 <= 240 &&
		    rx1 > rx0 && ry1 > ry0 &&
		    ry0 <= dy0 && ry1 >= dy1)
			partial = 1;
	}
#ifdef X7_HEADLESS
	/* the test build says how a press is drawn: its rows, or all */
	if (ripple_animating())
		fprintf(stderr, "x7fe: ripple frame full=%d box=%d\n",
			all_rows(dy0, dy1), b.on[LY_RIPPLE]);
	vm_now += midframe_skew;
	if (dy0 < dy1 || ft_corner || b.on[LY_TOAST] || b.on[LY_OVERLAY] ||
	    b.on[LY_RIPPLE] || b.on[LY_BATTERY] || b.on[LY_STORAGE])
		frame_redraws++;
	if (all_rows(dy0, dy1))
		frame_fulls++;
	/* a picture read from the card: in what kind of frame */
	if (x7pf.x7l_reads != reads)
		fprintf(stderr, "x7fe: t=%lld ms: card read full=%d\n",
			now_ms(), all_rows(dy0, dy1));
#endif

	/* once the CRT effect has its copy, it overwrites every pixel from
	 * that copy: the stage need not be drawn underneath */
	if (partial)
		render_rect(rx0, ry0, rx1, ry1);
	else if (!(crt && crt_begun))
		render(items, nit, dy0, dy1, flat, textvis, ft_corner, &b);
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

	movelog_mark(MV_UI);
	/* 5. present the union of this and the previous frame's rows */
	hy0 = 2 * dy0;
	hy1 = 2 * dy1;
	if (ft_corner)
		rows_add(&hy0, &hy1, FRAMETIME_Y0, FRAMETIME_Y1);
	for (i = 0; i < LY_N; i++)
		if (b.on[i])
			rows_add(&hy0, &hy1, b.y0[i], b.y1[i]);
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
	movelog_end(dy0, dy1);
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
	views_draw_lo(0, 240);
	for (i = 0; i < nit; i++)
		r3d_draw(&items[i], 0, 240);
	r3d_flush_glass();	/* as render() */
	r3d_glow_halo(0);
	gfx_double_rows(0, 240);
	gfx_set_clip(0, 0, 640, 480);
	draw_ui(1);
	state = saved_state;
	float_a = saved_float;

	badge_until = saved_badge;
	force_next_full = 1;
}
