// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * batpage - Settings > Battery, see batpage.h. The layout follows the
 * owner's mock-ups (docs/mockups/settings/battery_*_page.png) and the
 * measures of docs/BATTERY-PAGE-HANDOFF.md, sections 2 and 4.
 *
 * The battery is drawn at the screen's full resolution: r3d draws it into
 * a 320x240 canvas of its own (gfx_lo and gfx_zb point at it meanwhile) at
 * the size it has on the screen, glass and glow halo included, and the
 * part around it is copied 1:1 into the frame. The picture is made again
 * only when the percent, the charging or the theme changes, and for the
 * frames of the fill growing as the page opens (see "the fill").
 *
 * Right to left (docs/RTL-PLAN.md 2.5) the page is the design mirrored:
 * the battery's picture at the right (placed, not flipped: an object, its
 * fill still grows as the battery's own), the number and the status at
 * its left, the tab bar from the right, the graph's time axis turned round
 * (D5: now at the left, the past to the right, its percent axis at the
 * right), the apps' rows and their bars filling from the right, and Left
 * and Right the screen's (D1). text_cap() mirrors its text itself.
 */
/* rtl: mirrored */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "batlog.h"
#include "batpage.h"
#include "blend.h"
#include "display.h"
#include "ease.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "frameclock.h"
#include "mirror.h"
#include "motion.h"
#include "page.h"
#include "r3d.h"
#include "setmodel.h"
#include "sysclock.h"
#include "sysconf.h"
#include "theme.h"
#include "toast.h"
#include "statusbar.h"
#include "wlist.h"

#define MODEL_FILE	"/usr/share/x7game/frontend/models/settings/battery.x7m"
#define APPS_DIR	"/usr/share/x7game/apps"	/* <id>.app, Name= */
#define USER_APPS_DIR	"/share/apps"		/* <id>/app.conf, Name= */

/* the measures (handoff 2) */
#define PAD		20
#define ICON_CX		94	/* the battery's box: 156x91 at (16, 80) */
#define ICON_CY		125
#define ICON_FIT_W	162	/* render.py's 188x100 fit at 0.86 */
#define ICON_FIT_H	86
#define ICON_YAW	20
#define ICON_PITCH	20
#define ICON_HALO	150	/* calmer than R3D_HALO_BASE: next to text */
#define PIC_X0		0	/* the picture copied into the frame */
#define PIC_Y0		66
#define PIC_W		188
#define PIC_H		124
#define NUM_X		190
#define TAB_X		10	/* the header's L pill's left edge (ui.c) */
#define TAB_END		630	/* its battery's right edge: the subtitle's */
#define TAB_Y		194
#define TAB_H		40
#define TAB_PAD		22
#define TAB_INSET	5
#define LIST_Y		246	/* the list (TAB_Y + TAB_H + 12) */
#define ROW_H		68
#define PLOT_X0		50
#define PLOT_X1		620
#define PLOT_Y0		258
#define PLOT_Y1		426
#define AXIS_TEXT	15	/* the graph's numbers and times (12 was too small) */

enum { VIEW_GRAPH, VIEW_APPS, VIEW_OPTIONS, NVIEWS };
enum { O_PCT = 1, O_STANDBY, O_OFF_AFTER, O_LOW_WARN, O_CYCLES };

static int view;		/* VIEW_* */
static int bar = 1;		/* the tab bar has the focus */
static int panel_app = -1;	/* the details panel's app, -1 none */
static long long polled_at;
static struct batstate bs;	/* what the page shows */
static struct batstate raw;	/* the state file's, as it was read */
static int raw_cap = -2;	/* the header's percent, then */

static struct batapp apps[BATAPP_MAX];
static int napps;

/* ------------------------------------------------------------ colours */

static int dark(void)
{
	return theme_is_dark();
}

static uint16_t page_bg(void)
{
	return dark() ? C_BG : RGB(0xE6, 0xE8, 0xEE);
}

static uint16_t green(void)
{
	return RGB(0x1F, 0xB0, 0x63);
}

static uint16_t fill_col(void)
{
	return dark() ? mix565(page_bg(), green(), 8) : RGB(0xC6, 0xE9, 0xD4);
}

static uint16_t band_col(void)
{
	return dark() ? mix565(page_bg(), green(), 4) : RGB(0xDA, 0xEC, 0xE3);
}

static uint16_t grid_col(void)
{
	return dark() ? mix565(page_bg(), C_INK, 5) : RGB(0xD0, 0xD3, 0xDB);
}

static uint16_t track_col(void)
{
	return dark() ? C_SURFACE : RGB(0xD9, 0xDB, 0xE2);
}

/* ------------------------------------------------------------- text */

/* the height of a capital at a text size (Roboto's 1456/2048) */
static int cap_h(int size)
{
	return (size * 1456 + 1024) / 2048;
}

/* text whose capitals are centred on cy; align -1 left, 0 centre, 1 right
 * (handoff: centred on the cap height, not on the line box). x is the
 * design's: right to left the text is at the mirrored place, a left one
 * at its start side and a right one at its end side */
static void text_cap(int x, int cy, int size, uint16_t c, const char *s,
		     int align)
{
	int top = cy + cap_h(size) / 2 - gfx_text_ascent(size);

	if (align < 0)
		rtl_text_start(x, top, size, c, s);
	else if (align == 0)
		gfx_text_center(rtl_px(x), top, size, c, s);
	else
		rtl_text_end(x, top, size, c, s);
}

/* "4h 20m", "45m" */
static void fmt_dur(char *dst, size_t n, int minutes)
{
	if (minutes >= 60)
		snprintf(dst, n, T("%dh %02dm"), minutes / 60, minutes % 60);
	else
		snprintf(dst, n, T("%dm"), minutes);
}

/* --------------------------------------------------------- the battery */

#define CHARGER_ONLINE	"/sys/class/power_supply/charger/online"

/* the state file; without one (or before its first percent, just after
 * boot) what the header shows: the kernel's percent and the charger */
static void read_state(void)
{
	char path[600], buf[8] = "";
	FILE *f;

	batlog_state(&raw);
	raw_cap = cap_pct;
	bs = raw;
	if (bs.pct >= 0)
		return;
	bs.pct = cap_pct;
	path_of(path, sizeof(path), CHARGER_ONLINE);
	f = fopen(path, "re");
	if (f) {
		if (!fgets(buf, sizeof(buf), f))
			buf[0] = 0;
		fclose(f);
	}
	bs.charging = bs.charger = buf[0] == '1';
}

static struct x7m *model;
static int model_bad;
static uint16_t *pic;			/* PIC_W x PIC_H, or NULL */
static int pic_pct = -2, pic_tint = -2, pic_chg = -1, pic_dark = -1;

/* ------------------------------------------------------------- the fill */

/* The page opening: the battery's fill grows from empty to the charge
 * once the page has slid in (nav runs a page's anim only when no slide
 * is under way), and the number counts up with it: the two say the same
 * thing at every frame. The motion is shared with Storage's bar: 600 ms
 * of LinearOutSlowIn, the curve of a page coming in, decelerating. A
 * charge that changes while the page is up eases there in 200 ms. The
 * fill keeps the charge's own colour (green, amber, red) all the way.
 * Reduce motion Mild and Max open on the charge (Mild drops the opening
 * moves; Max every move). Each frame of it makes the battery's picture
 * again at the shown percent (only when that percent changed) and paints
 * the battery's box and the number alone (frame.c, batpage_float_take),
 * at the 30 fps of the float: never a whole frame for it. */
#define FILL_OPEN_S	0.6f
#define FILL_LIVE_S	0.2f

static float fa_pos, fa_from, fa_t, fa_dur;	/* the shown charge, % */
static float fa_to = -1;	/* where it heads (the charge), -1 unknown */
static int fa_on;		/* moving */
static int fa_dirty;		/* the shown percent changed this frame */
static int fa_opening;		/* the build is the page opening */

/* the percent the battery and the number show: the charge, or on the way
 * to it */
static int shown_pct(void)
{
	if (bs.pct < 0 || !fa_on)
		return bs.pct;
	return (int)lroundf(fa_pos);
}

static void fill_start(float from, float to, float dur)
{
	fa_from = fa_pos = from;
	fa_to = to;
	fa_t = 0;
	fa_dur = dur;
	fa_on = (int)lroundf(from) != (int)lroundf(to);
}

static int model_ready(void);

/* after every build: the page opening starts the fill from empty; a
 * charge that changed eases to it. With the details panel up the box is
 * not painted on its own (the panel covers a corner of it): a change
 * snaps, in the whole frame the rebuild draws anyway. */
static void fill_follow(void)
{
	if (bs.pct < 0) {
		fa_on = 0;
		fa_to = -1;
		return;
	}
	if (fa_opening) {
		fa_on = 0;
		fa_to = (float)bs.pct;
		if (motion_opens() && bs.pct > 0 && !model_ready())
			fill_start(0, (float)bs.pct, FILL_OPEN_S);
		return;
	}
	if ((float)bs.pct == fa_to)
		return;
	if (fa_to < 0 || panel_app >= 0 || motion_level() == MOTION_MAX) {
		fa_on = 0;
		fa_to = (float)bs.pct;
		return;
	}
	fill_start(fa_on ? fa_pos : fa_to, (float)bs.pct, FILL_LIVE_S);
}

/* from bat_anim(), with the frame's time (Reduce motion's clock) */
static void fill_step(double dt)
{
	int was = shown_pct();

	if (!fa_on)
		return;
	if (panel_app >= 0) {
		/* the panel came up on the way: the end, in a whole frame */
		fa_on = 0;
		ui_seq++;
		return;
	}
	fa_t += (float)dt / fa_dur;
	if (fa_t >= 1.0f) {
		fa_t = 1.0f;
		fa_on = 0;
	}
	fa_pos = fa_from + (fa_to - fa_from) * ease_losi(fa_t);
	if (shown_pct() != was)
		fa_dirty = 1;
}

/* the fill as if the page were up long: the page goes */
static void fill_reset(void)
{
	fa_on = fa_dirty = 0;
	fa_to = -1;
}

static int model_ready(void)
{
	char path[600];

	if (model || model_bad)
		return model ? 0 : -1;
	path_of(path, sizeof(path), MODEL_FILE);
	model = x7m_load(path);
	model_bad = !model;
	return model ? 0 : -1;
}

/* the item once into cv on a plain colour (the glass over it, then the
 * halo) */
static void draw_on(uint16_t (*cv)[320], float (*zb)[320],
		    struct r3d_item *it, uint16_t under)
{
	uint16_t (*save_lo)[320] = gfx_lo;
	float (*save_zb)[320] = gfx_zb;
	int x, y;

	for (y = 0; y < 240; y++)
		for (x = 0; x < 320; x++) {
			cv[y][x] = under;
			zb[y][x] = 0;
		}
	gfx_lo = cv;
	gfx_zb = zb;
	r3d_draw(it, 0, 240);
	r3d_flush_glass();
	r3d_glow_halo(ICON_HALO);
	gfx_lo = save_lo;
	gfx_zb = save_zb;
}

/* RGB565 to 8 bits a channel, and back */
static void rgb8(uint16_t c, int *r, int *g, int *b)
{
	*r = (c >> 11) << 3 | (c >> 13);
	*g = ((c >> 5) & 63) << 2 | ((c >> 9) & 3);
	*b = (c & 31) << 3 | ((c >> 2) & 7);
}

/* The mock-up's look (tools/mockups/batterypage.py): the battery is drawn
 * on black and on white, the two give each pixel its cover (how much of
 * the background still shows: the mean of white - black) and its own
 * light (black), and it goes over the page as black + page x show. The
 * halo is light the battery adds, so it shows on the light page as well
 * as on the dark one; screened straight onto #E6E8EE it all but vanished.
 * The hot centre's dither is the same in both pictures: it stays a 1 px
 * pattern at the screen's resolution. */
static uint16_t over_page(uint16_t blk, uint16_t wht, int pr, int pg, int pb)
{
	int br, bgc, bb, wr, wg, wb, show, r, g, b;

	rgb8(blk, &br, &bgc, &bb);
	rgb8(wht, &wr, &wg, &wb);
	show = ((wr - br) + (wg - bgc) + (wb - bb) + 1) / 3;
	show = show < 0 ? 0 : show > 255 ? 255 : show;
	r = br + (pr * show + 127) / 255;
	g = bgc + (pg * show + 127) / 255;
	b = bb + (pb * show + 127) / 255;
	return RGB(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
}

/* the battery at pct, its fill in tint's colour (charging) into pic: r3d
 * in a canvas of its own, at the screen's resolution, twice (on black, on
 * white), matted over the page's colour */
static void render_battery(int pct, int tint, int chg)
{
	uint16_t (*cv)[320], (*cw)[320];
	float (*zb)[320], *pts;
	struct x7_mesh out;
	struct r3d_cam cam;
	struct r3d_item it;
	uint16_t bg = page_bg();
	int x, y, n, i, cx0, cy0, pr, pg, pb;

	if (model_ready())
		return;
	if (!pic)
		pic = malloc(PIC_W * PIC_H * sizeof(*pic));
	cv = malloc(240 * sizeof(*cv));
	cw = malloc(240 * sizeof(*cw));
	zb = malloc(240 * sizeof(*zb));
	n = model->mesh.nverts;
	pts = malloc((size_t)(n > 0 ? n : 1) * 3 * sizeof(*pts));
	if (!pic || !cv || !cw || !zb || !pts ||
	    x7m_level_as(model, (float)(pct < 0 ? 0 : pct) / 100.0f,
			 (float)(tint < 0 ? 0 : tint) / 100.0f, chg, &out)) {
		free(cv);
		free(cw);
		free(zb);
		free(pts);
		return;
	}
	/* the camera from the whole model, so it does not move with the
	 * charge */
	for (i = 0; i < n; i++) {
		pts[3 * i] = model->mesh.v[i].p[0];
		pts[3 * i + 1] = model->mesh.v[i].p[1];
		pts[3 * i + 2] = model->mesh.v[i].p[2];
	}
	r3d_fit(&cam, ICON_YAW, ICON_PITCH, pts, n, ICON_FIT_W, ICON_FIT_H);
	free(pts);
	memset(&it, 0, sizeof(it));
	it.mesh = &out;
	it.cam = &cam;
	it.x = 160;
	it.y = 120;
	it.scale = 1;
	draw_on(cv, zb, &it, 0x0000);
	draw_on(cw, zb, &it, 0xFFFF);
	rgb8(bg, &pr, &pg, &pb);
	/* the canvas's centre is the battery's box's centre on the screen */
	cx0 = 160 - (ICON_CX - PIC_X0);
	cy0 = 120 - (ICON_CY - PIC_Y0);
	for (y = 0; y < PIC_H; y++)
		for (x = 0; x < PIC_W; x++) {
			int sx = cx0 + x, sy = cy0 + y;

			pic[y * PIC_W + x] = sx >= 0 && sx < 320 && sy >= 0 &&
					     sy < 240 ?
				over_page(cv[sy][sx], cw[sy][sx], pr, pg, pb) :
				bg;
		}
	free(cv);
	free(cw);
	free(zb);
	pic_pct = pct;
	pic_tint = tint;
	pic_chg = chg;
	pic_dark = dark();
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: battery render pct=%d charging=%d box=%d,%d,"
		"%d,%d t=%lld\n", pct, chg, it.bbox[0] - cx0, it.bbox[1] - cy0 +
		PIC_Y0, it.bbox[2] - cx0, it.bbox[3] - cy0 + PIC_Y0, now_ms());
#endif
}

/* the picture is not the battery as it is to be shown now */
static int pic_stale(void)
{
	return pic_pct != shown_pct() || pic_tint != bs.pct ||
	       pic_chg != bs.charging || pic_dark != dark();
}

/* ------------------------------------------------------------ the float */

/* The battery floats as the models on Home do (scenes.c float_bob(): 1.5
 * of the 320 frame at a 2.9 s period, the amplitude easing in over 0.3 s,
 * none with Reduce motion Max), by blitting the cached picture lower or
 * higher: never rendered again for it. Home's tilt needs a render, so the
 * bob only. The picture moves inside its own box (PIC_Y0..PIC_Y0+PIC_H,
 * clear of the breadcrumb and the tab bar; its top and bottom rows are the
 * page's colour), and only that box is painted and presented when the bob
 * reaches another pixel (frame.c, batpage_float_take()). */
#define FLOAT_PX	3.0f	/* Home's 1.5, doubled */
#define FLOAT_PERIOD	2.9f
#define FLOAT_PHASE	0.4f
#define FLOAT_EASE_S	0.3f

static float fl_T, fl_a;	/* the float's clock and envelope */
static long long fl_last;	/* now_ms() at the last step, 0 none */
static int fl_dy;		/* the offset drawn, screen px */
static int fl_moved;		/* fl_dy changed since the last take */
static int fl_ticked;		/* the page stepped the float this frame */

/* from bat_anim(): nav calls it only while this page is up and on top of
 * the shown Settings tab. Real time, not Reduce motion's faster clock. */
static void float_step(void)
{
	long long now = now_ms();
	float dt = fl_last ? (float)(now - fl_last) / 1000.0f : 0.0f;
	float amp;
	int dy;

	if (dt > 0.1f)
		dt = 0.1f;	/* a stall (a slide, standby): no jump */
	fl_last = now;
	fl_T += dt;
	fl_a += dt / FLOAT_EASE_S;
	if (fl_a > 1.0f)
		fl_a = 1.0f;
	amp = fl_a * motion_float();
	dy = (int)lroundf(FLOAT_PX * amp *
			  sinf(2.0f * (float)M_PI * fl_T / FLOAT_PERIOD +
			       FLOAT_PHASE));
	fl_ticked = 1;
	if (dy != fl_dy) {
		fl_dy = dy;
		fl_moved = 1;
	}
}

/* the float from the start (the page opens or comes back) */
static void float_reset(void)
{
	fl_T = fl_a = 0;
	fl_last = 0;
	fl_dy = 0;
	fl_moved = fl_ticked = 0;
}

/* the cached picture at the float's offset, cut to its box; with fill the
 * box's rows it leaves are painted the page's colour first */
static void blit_battery(int fill)
{
	/* right to left at the right: the box moves, the picture is not
	 * flipped (an object, docs/RTL-PLAN.md 1.3) */
	int y, top = PIC_Y0 + fl_dy, x = rtl_x(PIC_X0, PIC_W);

	for (y = PIC_Y0; y < PIC_Y0 + PIC_H; y++) {
		int sy = y - top;

		if (sy >= 0 && sy < PIC_H)
			memcpy(&gfx_hi[y][x], &pic[sy * PIC_W],
			       PIC_W * sizeof(*pic));
		else if (fill)
			gfx_fill(x, y, PIC_W, 1, page_bg());
	}
}

/* the picture made again when it is not what is shown now; 1 when it is */
static int battery_ready(void)
{
	if (pic_stale())
		render_battery(shown_pct(), bs.pct, bs.charging);
	return pic && !pic_stale();
}

static void draw_battery3d(void)
{
	if (battery_ready())
		blit_battery(0);	/* a whole frame: the page is under it */
}

/* the big percent; with clear its box is painted the page's colour first
 * (the fill's frames paint it alone: "100%" is the widest it gets, and
 * the box stops short of the status line under it) */
static void draw_number(int clear)
{
	char num[16];
	int cap48 = cap_h(48), cap16 = cap_h(16);
	int top = ICON_CY - (cap48 + 14 + cap16) / 2;	/* the number's caps */
	int pct = shown_pct();

	if (pct >= 0)
		snprintf(num, sizeof(num), "%d%%", pct);
	else
		/* i18n: no */
		snprintf(num, sizeof(num), "--%%");
	if (clear) {
		int w = gfx_text_width(48, "100%") + 8;

		gfx_fill(rtl_x(NUM_X, w), top - 4, w, cap48 + 8, page_bg());
	}
	rtl_text_start(NUM_X, top - (gfx_text_ascent(48) - cap48), 48, C_INK,
		       num);
}

int batpage_float_take(int *y0, int *y1)
{
	int r = ((fl_moved && fl_ticked) || fa_dirty) && pic;

	fl_moved = fl_ticked = 0;
	fa_dirty = 0;
	*y0 = PIC_Y0;
	*y1 = PIC_Y0 + PIC_H;
	return r;
}

void batpage_float_repaint(void)
{
	gfx_set_clip(0, 0, 640, 480);
	if (battery_ready())
		blit_battery(1);
	draw_number(1);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: battery float dy=%d pct=%d t=%lld\n", fl_dy,
		shown_pct(), now_ms());
#endif
}

static void release_pic(void)
{
	free(pic);
	pic = NULL;
	pic_pct = pic_tint = -2;
	x7m_free(model);
	model = NULL;
	model_bad = 0;
}

/* -------------------------------------------------------- the top half */

static const char *const view_name[NVIEWS] = {
	N_("Graph"), N_("Apps"), N_("Options")
};

static void draw_top(void)
{
	char st[160], d[32];
	int cap48 = cap_h(48), cap16 = cap_h(16);
	int top = ICON_CY - (cap48 + 14 + cap16) / 2;	/* the number's caps */
	int sy = top + cap48 + 14 + cap16 / 2;		/* the line's middle */
	const char *where;

	/* the breadcrumb's line: on battery or on the charger */
	where = bs.charging ? T("Charging") : bs.charger ? T("Plugged in") :
		T("On battery");
	rtl_text_end(630, 48, 15, C_INK2, where);	/* the crumb's line */

	draw_battery3d();
	draw_number(0);

	/* the status line: what it does, and how long once x7-hwmon knows */
	if (bs.charging) {
		if (bs.min_full > 0) {
			fmt_dur(d, sizeof(d), bs.min_full);
			snprintf(st, sizeof(st), T("Charging · about %s to full"),
				 d);
		} else {
			snprintf(st, sizeof(st), "%s", T("Charging"));
		}
	} else if (bs.charger && bs.pct >= 100) {
		snprintf(st, sizeof(st), "%s", T("Fully charged"));
	} else if (bs.min_left > 0) {
		fmt_dur(d, sizeof(d), bs.min_left);
		snprintf(st, sizeof(st), T("Discharging · about %s left"), d);
	} else {
		snprintf(st, sizeof(st), "%s", T("Discharging"));
	}
	gfx_circle((float)rtl_px(NUM_X + 5), (float)sy, 4, green());
	text_cap(NUM_X + 16, sy, 16, C_INK2, st, -1);
}

/* the tab bar: one cell per view, the label's width and TAB_PAD each side.
 * The bar row mirrors the header row: the bar starts where the L pill
 * starts, the subtitle ends where the header's battery ends; in a
 * right-to-left UI both turn round (mirror.h) */
static void draw_tabs(void)
{
	static const char *const what[NVIEWS] = {
		N_("Last 24 hours switched on"), N_("Estimated battery use"), NULL
	};
	int w[NVIEWS], x, i, total = 0, cy = TAB_Y + TAB_H / 2;

	for (i = 0; i < NVIEWS; i++) {
		w[i] = gfx_text_width(16, T(view_name[i])) + 2 * TAB_PAD;
		total += w[i];
	}
	gfx_round_rect(rtl_x(TAB_X, total), TAB_Y, total, TAB_H, 12, C_SEL);
	for (x = TAB_X, i = 0; i < NVIEWS; x += w[i], i++) {
		uint16_t ink = C_ACCENT;

		if (i == view) {
			/* the bar's focus: the accent; down in the list: a
			 * quiet white that still says which view this is */
			gfx_round_rect(rtl_x(x + TAB_INSET,
					     w[i] - 2 * TAB_INSET),
				       TAB_Y + TAB_INSET,
				       w[i] - 2 * TAB_INSET,
				       TAB_H - 2 * TAB_INSET, 12 - TAB_INSET,
				       bar ? C_FILL : C_PANEL);
			ink = bar ? C_ONACC : C_ACCENT;
		}
		text_cap(x + w[i] / 2, cy, 16, ink, T(view_name[i]), 0);
	}
	if (what[view])
		rtl_text_end(TAB_END, cy + cap_h(16) / 2 - gfx_text_ascent(16),
			     16, C_INK2, T(what[view]));
}

/* ------------------------------------------------------------ the graph */

static int px_of_age(int age)
{
	return PLOT_X1 - (int)((long long)age * (PLOT_X1 - PLOT_X0) /
			       BATLOG_SPAN);
}

static float py_of(float pct)
{
	return (float)PLOT_Y1 - pct * (float)(PLOT_Y1 - PLOT_Y0) / 100.0f;
}

/* two samples belong to one stretch of the line: the same boot (a
 * segment's samples follow each other at x7-hwmon's interval) */
static int joined(const struct batpoint *a, const struct batpoint *b)
{
	return a->seg == b->seg;
}

static void draw_graph(void)
{
	static struct batpoint pt[BATLOG_MAX];
	static float sm[BATLOG_MAX];
	static float line[2 * BATLOG_MAX];
	char lab[16];
	int n = batlog_points(pt, BATLOG_MAX), i, j, x;
	static const int lv[3] = { 100, 50, 0 };

	for (i = 0; i < 3; i++) {
		int y = (int)py_of((float)lv[i]);

		gfx_fill(rtl_x(PLOT_X0, PLOT_X1 - PLOT_X0), y,
			 PLOT_X1 - PLOT_X0, 1, grid_col());
		snprintf(lab, sizeof(lab), "%d", lv[i]);
		text_cap(42, y, AXIS_TEXT, C_INK3, lab, 1);
	}
	text_cap(PLOT_X0, PLOT_Y1 + 12, AXIS_TEXT, C_INK3, T("24h ago"), -1);
	text_cap((PLOT_X0 + PLOT_X1) / 2, PLOT_Y1 + 12, AXIS_TEXT, C_INK3, T("12h"),
		 0);
	text_cap(PLOT_X1, PLOT_Y1 + 12, AXIS_TEXT, C_INK3, T("now"), 1);
	if (n <= 0) {
		text_cap((PLOT_X0 + PLOT_X1) / 2, (PLOT_Y0 + PLOT_Y1) / 2, 16,
			 C_INK2, T("No battery history yet"), 0);
		return;
	}
	/* the steps of 1 % smoothed: the mean of each sample and its
	 * neighbours on the same stretch */
	for (i = 0; i < n; i++) {
		float s = pt[i].pct;
		int c = 1;

		if (i > 0 && joined(&pt[i - 1], &pt[i])) {
			s += pt[i - 1].pct;
			c++;
		}
		if (i + 1 < n && joined(&pt[i], &pt[i + 1])) {
			s += pt[i + 1].pct;
			c++;
		}
		sm[i] = s / (float)c;
	}
	/* the charging bands, behind everything */
	for (i = 0; i + 1 < n; i++)
		if (joined(&pt[i], &pt[i + 1]) &&
		    pt[i].power != BP_BATTERY) {	/* on the charger */
			int x0 = px_of_age(pt[i].age);
			int x1 = px_of_age(pt[i + 1].age);

			gfx_fill(rtl_x(x0, x1 - x0 + 1), PLOT_Y0, x1 - x0 + 1,
				 PLOT_Y1 - PLOT_Y0, band_col());
		}
	/* the fill under the line, a column at a time */
	for (i = 0; i + 1 < n; i++) {
		int x0, x1;

		if (!joined(&pt[i], &pt[i + 1]))
			continue;
		x0 = px_of_age(pt[i].age);
		x1 = px_of_age(pt[i + 1].age);
		for (x = x0; x <= x1; x++) {
			float t = x1 > x0 ? (float)(x - x0) / (float)(x1 - x0) :
				  0;
			float y = py_of(sm[i] + (sm[i + 1] - sm[i]) * t);

			gfx_fill(rtl_x(x, 1), (int)(y + 0.5f), 1,
				 PLOT_Y1 - (int)(y + 0.5f), fill_col());
		}
	}
	/* a new boot: a narrow column of the page between the stretches (in
	 * ON time they touch; the console was off in between) */
	for (i = 1; i < n; i++)
		if (!joined(&pt[i - 1], &pt[i])) {
			int xm = (px_of_age(pt[i - 1].age) +
				  px_of_age(pt[i].age)) / 2;

			gfx_fill(rtl_x(xm - 2, 4), PLOT_Y0 - 4, 4,
				 PLOT_Y1 - PLOT_Y0 + 4, page_bg());
		}
	/* the line, one stroke per stretch: the gaps stay gaps */
	for (i = 0; i < n; i = j) {
		int k = 0;

		for (j = i; j < n && (j == i || joined(&pt[j - 1], &pt[j]));
		     j++) {
			line[2 * k] = (float)px_of_age(pt[j].age);
			line[2 * k + 1] = py_of(sm[j]);
			k++;
		}
		rtl_points(line, k);
		if (k > 1)
			gfx_stroke(line, k, 3, green());
		else
			gfx_circle(line[0], line[1], 1.5f, green());	/* rtl: same - line[] went through rtl_points */
	}
	/* now: the line's end, when the last sample is recent */
	if (pt[n - 1].age < 900) {
		float ex = (float)rtl_px(px_of_age(pt[n - 1].age));
		float ey = py_of(sm[n - 1]);

		gfx_circle(ex, ey, 5, green());
		gfx_circle(ex, ey, 2, page_bg());
	}
}

/* -------------------------------------------------------------- the apps */

static void app_desc(const struct batapp *a, char *dst, size_t n)
{
	char d[32];

	fmt_dur(d, sizeof(d), (a->active_s + 30) / 60);
	snprintf(dst, n, a->kind == BA_STANDBY ? T("In standby %s") :
		 T("Active %s"), d);
}

/* an app's manifest Name (its .app file, or app.conf on the card); 1 when
 * found */
static int manifest_name(const char *file, char *dst, size_t n)
{
	char path[600], line[160];
	int found = 0;
	FILE *f;

	path_of(path, sizeof(path), file);
	f = fopen(path, "re");
	if (!f)
		return 0;
	while (!found && fgets(line, sizeof(line), f))
		/* i18n: no */
		if (!strncmp(line, "Name=", 5)) {
			line[strcspn(line, "\r\n")] = 0;
			found = line[5] != 0;
			if (found)
				snprintf(dst, n, "%.*s", (int)n - 1,
					 line + 5);
		}
	fclose(f);
	return found;
}

/* the names of the apps looked up so far: they do not change */
static struct {
	char id[32];
	char name[48];
} known[BATAPP_MAX];
static int nknown;

static const char *user_app_name(const char *id)
{
	char file[96];
	int i;

	for (i = 0; i < nknown; i++)
		if (!strcmp(known[i].id, id))
			return known[i].name;
	if (nknown == BATAPP_MAX)
		nknown = 0;		/* forget the oldest: a few files */
	i = nknown++;
	snprintf(known[i].id, sizeof(known[i].id), "%s", id);
	snprintf(known[i].name, sizeof(known[i].name), "%s", id);
	/* an id is a file name, nothing that climbs out of the folder */
	if (id[0] && id[0] != '.' && !strchr(id, '/')) {
		/* i18n: no */
		snprintf(file, sizeof(file), "%s/%s.app", APPS_DIR, id);
		if (!manifest_name(file, known[i].name, sizeof(known[i].name))) {
			/* i18n: no */
			snprintf(file, sizeof(file), "%s/%s/app.conf",
				 USER_APPS_DIR, id);
			manifest_name(file, known[i].name,
				      sizeof(known[i].name));
		}
	}
	return known[i].name;
}

/* the name a row shows: the menus and standby in words, the two
 * emulators by name, an app by its manifest's Name, else its id */
static const char *app_name(const struct batapp *a)
{
	switch (a->kind) {
	case BA_MENU:
		return T("X7 Game menus");
	case BA_STANDBY:
		return T("Standby");
	case BA_EMU:
		/* i18n: no */
		if (!strcmp(a->name, "retroarch"))
			return "RetroArch";
		/* i18n: no */
		if (!strcmp(a->name, "pcsx4all"))
			return "PCSX4All";
		/* i18n: no */
		if (!strcmp(a->name, "x7-files"))
			return "File Manager";
		return a->name;
	}
	/* i18n: no */
	if (!strcmp(a->name, "app"))	/* x7-hwmon did not know which */
		return T("Other apps");
	return user_app_name(a->name);
}

/* "Now", "12 min ago", "2 h ago": relative, in ON time, never a clock */
static void fmt_ago(char *dst, size_t n, int s)
{
	if (s < 0)
		/* i18n: no */
		snprintf(dst, n, "\xE2\x80\x94");
	else if (s == 0)
		snprintf(dst, n, "%s", T("Now"));
	else if (s < 3600)
		snprintf(dst, n, T("%d min ago"), s < 90 ? 1 : (s + 30) / 60);
	else
		snprintf(dst, n, T("%d h ago"), (s + 1800) / 3600);
}

static void draw_apps(const struct page *p)
{
	const struct wlist *l = &p->wl;
	int y = LIST_Y - (int)(l->scroll + 0.5f), i, big = 1;
	int vh = WL_BOTTOM - LIST_Y, total = napps * ROW_H;
	char buf[128], desc[96];

	if (!napps) {
		text_cap(320, 330, 16, C_INK2, T("No estimate yet"), 0);
		return;
	}
	for (i = 0; i < napps; i++)
		if (apps[i].share10 > big)
			big = apps[i].share10;
	gfx_set_clip(0, LIST_Y, 640, WL_BOTTOM);
	for (i = 0; i < napps; i++, y += ROW_H) {
		int sel = !bar && l->focus == i, bw;
		uint16_t ink = sel ? C_ACCENT : C_INK;
		uint16_t subc = sel ? C_ACCENT : C_INK2;

		if (y + ROW_H <= LIST_Y || y >= WL_BOTTOM)
			continue;
		if (sel)
			gfx_fill(0, y, 640, ROW_H, C_SEL);
		gfx_text_fit(buf, sizeof(buf), 20, 400, app_name(&apps[i]));
		rtl_text_start(PAD, y + 10, 20, ink, buf);
		app_desc(&apps[i], desc, sizeof(desc));
		gfx_text_fit(buf, sizeof(buf), 15, 400, desc);
		rtl_text_start(PAD, y + 36, 15, subc, buf);
		snprintf(buf, sizeof(buf), "%d%%", (apps[i].share10 + 5) / 10);
		rtl_text_end(620, y + 10, 20, ink, buf);
		gfx_round_rect(rtl_x(440, 180), y + 42, 180, 6, 3,
			       sel ? C_PANEL : track_col());
		bw = 180 * apps[i].share10 / big;
		if (apps[i].share10 > 0 && bw < 6)
			bw = 6;
		if (bw > 0)
			gfx_round_rect(rtl_x(440, bw), y + 42, bw, 6, 3,
				       green());
	}
	/* the scroll bar, as wlist draws it */
	if (total > vh) {
		int th = vh * vh / total, maxs = total - vh, ty;

		if (th < 24)
			th = 24;
		ty = LIST_Y + (int)((float)(vh - th) * l->scroll /
				    (float)maxs + 0.5f);
		gfx_round_rect(rtl_x(635, 3), ty, 3, th, 1, C_INK3);
	}
	gfx_set_clip(0, 0, 640, 480);
}

/* A on an app: what is known of it, in a panel */
static void draw_app_panel(void)
{
	const struct batapp *a = &apps[panel_app];
	char d[32], v[64];
	int x = 90, w = 460, h = 190, y0 = (480 - h) / 2 + 20, y;

	draw_panel_chrome(x, y0, w, h);
	gfx_text_fit(v, sizeof(v), 20, w - 40, app_name(a));
	rtl_text_start(x + 20, y0 + 16, 20, C_INK, v);
	y = y0 + 56;
	fmt_dur(d, sizeof(d), (a->active_s + 30) / 60);
	rtl_text_start(x + 20, y, 16, C_INK2, a->kind == BA_STANDBY ?
		 T("Time in standby") : T("Time on battery"));
	rtl_text_end(x + w - 20, y, 16, C_INK, d);
	y += 28;
	snprintf(v, sizeof(v), "%d%%", (a->share10 + 5) / 10);
	rtl_text_start(x + 20, y, 16, C_INK2, T("Share of battery use"));
	rtl_text_end(x + w - 20, y, 16, C_INK, v);
	y += 28;
	fmt_ago(v, sizeof(v), a->ago_s);
	rtl_text_start(x + 20, y, 16, C_INK2, a->kind == BA_STANDBY ?
		 T("Last in standby") : T("Last used"));
	rtl_text_end(x + w - 20, y, 16, C_INK, v);
	y += 34;
	rtl_text_start(x + 20, y, 15, C_INK3, T("Estimated over the last 24 hours switched on"));
}

/* ------------------------------------------------------------ the options */

static const int off_after_s[] = { 0, 1800, 3600, 7200, 14400, 28800 };
static const char *const off_after_opt[] = {
	N_("Never"), N_("30 min"), N_("1 h"), N_("2 h"), N_("4 h"), N_("8 h")
};
static const int low_warn[] = { 0, 10, 15, 20 };
static char low_warn_txt[4][24];
static const char *low_warn_opt[4];

static int index_of(const int *v, int n, int x, int def)
{
	int i;

	for (i = 0; i < n; i++)
		if (v[i] == x)
			return i;
	return def;
}

/* "Last full charge 2026-12-09 14:30" */
static void full_desc(char *dst, size_t n)
{
	struct tm tm;
	time_t t = (time_t)bs.full_at;
	char when[48];

	if (bs.full_at <= 0 || !localtime_r(&t, &tm)) {
		snprintf(dst, n, "%s", T("No full charge yet"));
		return;
	}
	if (sysclock_24h())
		snprintf(when, sizeof(when), "%04d-%02d-%02d %02d:%02d",
			 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
			 tm.tm_hour, tm.tm_min);
	else
		snprintf(when, sizeof(when), "%04d-%02d-%02d %d:%02d %s",
			 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
			 tm.tm_hour % 12 ? tm.tm_hour % 12 : 12, tm.tm_min,
			 /* i18n: no */
			 tm.tm_hour < 12 ? "AM" : "PM");
	snprintf(dst, n, T("Last full charge %s"), when);
}

static void build_options(struct wlist *l)
{
	struct wrow *r;
	char d[96];
	int i;

	for (i = 0; i < 4; i++) {
		if (low_warn[i])
			snprintf(low_warn_txt[i], sizeof(low_warn_txt[i]),
				 T("At %d%%"), low_warn[i]);
		else
			snprintf(low_warn_txt[i], sizeof(low_warn_txt[i]),
				 "%s", T("Off"));
		low_warn_opt[i] = low_warn_txt[i];
	}
	wl_toggle(l, O_PCT, T("Battery percentage"),
		  T("Show the charge in the status bar"),
		  sysconf_get_bool(SC_BATTERY_PCT, 1));
	wl_toggle(l, O_STANDBY, T("Use standby"),
		  T("POWER puts it to sleep; hold POWER to switch off"),
		  display_use_standby());
	if (display_use_standby()) {
		r = wl_choice(l, O_OFF_AFTER, T("Switch off after standby"),
			      off_after_opt, 6,
			      index_of(off_after_s, 6,
				       display_off_standby_s(), 3));
		snprintf(r->sub, sizeof(r->sub), "%s",
			 T("Save the battery when it sleeps long"));
	}
	r = wl_choice(l, O_LOW_WARN, T("Low-battery warning"), low_warn_opt, 4,
		      index_of(low_warn, 4, display_low_warn_pct(), 2));
	snprintf(r->sub, sizeof(r->sub), "%s",
		 T("Warn before the battery runs out"));
	full_desc(d, sizeof(d));
	wl_row(l, O_CYCLES, T("Charge cycles"), d,
	       bs.cycles[0] ? bs.cycles : "\xE2\x80\x94", 0);
}

static void option_changed(struct page *p, const struct wrow *r)
{
	int rc = 0;

	switch (r->id) {
	case O_PCT:
		rc = sysconf_set_int(SC_BATTERY_PCT, r->on);
		ui_seq++;	/* the header's number */
		break;
	case O_STANDBY:
		rc = display_ask("use_standby", r->on);
		break;
	case O_OFF_AFTER:
		rc = display_ask("off_after_standby_s", off_after_s[r->pos]);
		break;
	case O_LOW_WARN:
		rc = display_ask("low_warn_pct", low_warn[r->pos]);
		break;
	}
	if (rc)
		set_toast(T("Could not save the setting"));
	(void)p;
}

/* -------------------------------------------------------------- the page */

/* the list of the view (none for Graph); the bar's focus keeps no row
 * picked */
static void build(struct page *p)
{
	struct wlist *l = &p->wl;
	int i;

	read_state();
	batlog_refresh();
	display_poll();
	wl_begin(l, LIST_Y);
	if (view == VIEW_APPS) {
		napps = batlog_apps(apps, BATAPP_MAX);
		for (i = 0; i < napps; i++)
			wl_row(l, 1 + i, app_name(&apps[i]), " ", NULL, 0);
	} else if (view == VIEW_OPTIONS) {
		build_options(l);
	}
	wl_end(l);
	if (bar) {
		l->focus = -1;
		l->target = 0;
	}
	fill_follow();
#ifdef X7_HEADLESS
	{
		static char last[64];
		char now[64];

		snprintf(now, sizeof(now), "view=%d bar=%d focus=%d rows=%d",
			 view, bar, l->focus, l->n);
		if (strcmp(now, last)) {
			snprintf(last, sizeof(last), "%s", now);
			fprintf(stderr, "x7fe: battery %s\n", now);
		}
	}
#endif
}

static void set_view(struct page *p, int v)
{
	view = v;
	bar = 1;
	panel_app = -1;
	p->wl.scroll = p->wl.target = 0;
	p->wl.n = 0;
	p->wl.focus = -1;
	build(p);
}

static void bat_build(struct page *p)
{
	if (!p->built) {	/* the page opens: Graph, the bar focused */
		view = VIEW_GRAPH;
		bar = 1;
		panel_app = -1;
		p->wl.n = 0;
		p->wl.focus = -1;
		p->wl.scroll = p->wl.target = 0;
		float_reset();
		fa_opening = 1;	/* the fill grows from empty */
	}
	build(p);
	fa_opening = 0;
}

static void bat_draw(struct page *p)
{
	gfx_set_clip(0, 0, 640, 480);
	draw_top();
	draw_tabs();
	if (view == VIEW_GRAPH) {
		draw_graph();
	} else if (view == VIEW_APPS) {
		draw_apps(p);
	} else {
		int f = p->wl.focus;

		/* no row picked while the bar has the focus */
		if (bar)
			p->wl.focus = -1;
		wl_draw(&p->wl);
		p->wl.focus = f;
	}
	if (panel_app >= 0 && panel_app < napps)
		draw_app_panel();
}

static int bat_key(struct page *p, int k)
{
	struct wlist *l = &p->wl;
	int ev;

	if (panel_app >= 0) {
		if (k == K_A || k == K_B)
			panel_app = -1;
		return 1;	/* the panel has the buttons */
	}
	if (bar) {
		/* the screen's Left and Right (D1): right to left the first
		 * tab is at the right, so Left goes on to the next view */
		switch (rtl_key(k)) {
		case K_LEFT:
			if (view > 0)
				set_view(p, view - 1);
			return 1;
		case K_RIGHT:
			if (view < NVIEWS - 1)
				set_view(p, view + 1);
			return 1;
		case K_DOWN:
			if (view != VIEW_GRAPH && l->n > 0) {
				bar = 0;
				l->focus = -1;
				build(p);	/* the first row */
			}
			return 1;
		case K_B:
			return 0;	/* back */
		}
		return 1;
	}
	ev = wl_key(l, k);
	switch (ev) {
	case WL_NONE:
		if (k == K_UP) {	/* above the first row: the bar */
			bar = 1;
			build(p);
			return 1;
		}
		return k != K_B;
	case WL_ACTIVATE:
		if (view == VIEW_APPS && l->focus >= 0 && l->focus < napps) {
			panel_app = l->focus;
		} else if (l->focus >= 0 &&
			   l->rows[l->focus].kind == W_CHOICE) {
			/* A on a choice: the next value, round */
			struct wrow *r = &l->rows[l->focus];

			r->pos = (r->pos + 1) % r->nopts;
			option_changed(p, r);
			build(p);
		}
		return 1;
	case WL_CHANGED:
		if (view == VIEW_OPTIONS && l->focus >= 0) {
			option_changed(p, &l->rows[l->focus]);
			build(p);
		}
		return 1;
	}
	build(p);
	return 1;
}

static int bat_hints(struct page *p, const char *const **letters,
		     const char *const **labels)
{
	/* the order of every list page (nav.c): the D-pad, B, then A, the
	 * main action, last. The bar: Left/Right another view; the lists:
	 * Up/Down MOVE, and A what it does on the row */
	static const char *const bar_l[] = { HINT_DPAD_H, "B" };
	static const char *const bar_n[] = { N_("VIEW"), N_("BACK") };
	static const char *const ba_l[] = { HINT_DPAD_V, "B", "A" };
	/* A opens the app's details panel: OPEN (the owner's rule) */
	static const char *const apps_n[] = { N_("MOVE"), N_("BACK"),
		N_("OPEN") };
	static const char *const tog_n[] = { N_("MOVE"), N_("BACK"),
		N_("TOGGLE") };
	/* a choice: A CHANGE (the owner's rule for every choice row) */
	static const char *const ch_n[] = { N_("MOVE"), N_("BACK"),
		N_("CHANGE") };
	static const char *const b_l[] = { "B" };
	static const char *const mv_l[] = { HINT_DPAD_V, "B" };
	static const char *const mv_n[] = { N_("MOVE"), N_("BACK") };
	static const char *const pan_n[] = { N_("CLOSE") };
	const struct wrow *r = wl_focused(&p->wl);

	if (panel_app >= 0) {
		*letters = b_l;
		*labels = pan_n;
		return 1;
	}
	if (bar) {
		*letters = bar_l;
		*labels = bar_n;
		return 2;
	}
	if (view == VIEW_APPS) {
		*letters = ba_l;
		*labels = apps_n;
		return 3;
	}
	if (r && r->kind == W_TOGGLE) {
		*letters = ba_l;
		*labels = tog_n;
		return 3;
	}
	if (r && r->kind == W_CHOICE) {
		*letters = ba_l;
		*labels = ch_n;
		return 3;
	}
	*letters = mv_l;	/* the cycles: nothing for A to do */
	*labels = mv_n;
	return 2;
}

static int bat_anim(struct page *p, double dt)
{
	/* the fill's frames paint the box alone (batpage_float_take), so
	 * they ask for no whole frame here */
	fill_step(dt);
	/* the details panel covers a corner of the battery's box: the
	 * battery holds still under it */
	if (panel_app < 0)
		float_step();
	else
		fl_last = 0;
	return wl_tick(&p->wl, dt);
}

static int same_state(const struct batstate *a, const struct batstate *b)
{
	return a->pct == b->pct && a->charging == b->charging &&
	       a->charger == b->charger && a->min_left == b->min_left &&
	       a->min_full == b->min_full && a->full_at == b->full_at &&
	       !strcmp(a->cycles, b->cycles);
}

/* twice a second (tick_ms): built and redrawn when what it shows changed
 * (compared with what is shown: the header reads the same file), and once
 * a minute anyway, the graph's "now" moving on */
static int bat_poll(struct page *p)
{
	static int shown_opts = -1;
	struct batstate s;
	long long now = now_ms();
	int ch, opts;

	(void)p;
	batlog_state(&s);
	ch = !same_state(&s, &raw) || (s.pct < 0 && cap_pct != raw_cap);
	ch |= batlog_refresh();
	display_poll();
	opts = display_use_standby() | display_off_standby_s() << 1 |
	       display_low_warn_pct() << 20;
	if (opts != shown_opts) {
		shown_opts = opts;
		ch = 1;
	}
	if (now - polled_at >= 60000)
		ch = 1;
	if (ch)
		polled_at = now;
	return ch;
}

static void bat_leave(struct page *p)
{
	(void)p;
	panel_app = -1;
	release_pic();
	float_reset();
	fill_reset();	/* back on this page (another tab): no fill again */
}

void batpage_release(void)
{
	release_pic();
	/* a low-battery warning while the game is up is the game's to
	 * show: none afterwards */
	batlog_resync();
}

static uint16_t bat_bg(void)
{
	return page_bg();
}

const struct page_def pd_batpage = {
	.name = N_("Battery"),
	.build = bat_build,
	.draw = bat_draw,
	.key = bat_key,
	.hints = bat_hints,
	.anim = bat_anim,
	.bg = bat_bg,
	.leave = bat_leave,
	.tick_ms = 500,
	.poll = bat_poll,
};

/* ------------------------------------------------- the low-battery toast */

void batpage_warn_tick(void)
{
	char msg[96];
	int pct = -1;

	if (!batlog_warned(&pct))
		return;
	if (pct >= 0)
		snprintf(msg, sizeof(msg), T("Battery low: %d%%"), pct);
	else
		snprintf(msg, sizeof(msg), "%s", T("Battery low"));
	set_toast(msg);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: battery low toast pct=%d\n", pct);
#endif
}
