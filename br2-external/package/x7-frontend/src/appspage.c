// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * appspage - Settings > Apps, see appspage.h.
 *
 * Right to left (docs/RTL-PLAN.md): the rows are mirrored by wlist.c; the
 * two things this page draws itself (the list's row and the app page's
 * header) mirror their boxes and text through mirror.h. The calls to
 * apps_icon_draw() and app_root_chip() pass a place the caller mirrored.
 */
/* rtl: mirrored */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "appicon.h"
#include "appperm.h"
#include "appstore.h"
#include "apps.h"
#include "appspage.h"
#include "dialog.h"
#include "games.h"		/* path_of() */
#include "gfx.h"
#include "i18n.h"
#include "icons.h"
#include "launch.h"
#include "frameclock.h"		/* now_ms() */
#include "mirror.h"
#include "secpage.h"
#include "security.h"
#include "setpages.h"
#include "sysinfo.h"
#include "theme.h"
#include "toast.h"
#include "wlist.h"

#define SCREEN_W	640
#define PAD		20
#define APP_ROW_H	84	/* the Settings > Apps list: every row, built-in
				 * or card app, has the same height */
#define A_BASE		100	/* list rows: A_BASE + the apps[] index */
#define HEAD_H		120	/* the app page's hero: icon, name and sub;
				 * a Description adds 20 px per line, up to 2 */
#define HEAD_LINE_H	20
#define HEAD_DESC_MAX	2
#define HEAD_DESC_W	560	/* the width a description line is broken at,
				 * centred on the hero's axis (x 320) */
#define CHIP_W		40	/* the ROOT chip's box (appicon.c) */
#define CHIP_H		16	/* the ROOT chip's height (appicon.c) */
#define ICON_SZ		48	/* the list row's icon square */
#define TEXT_X		(PAD + ICON_SZ + 16) /* the text starts past the icon */
#define GAP		12	/* between the size and the ROOT chip */
#define ACT_H		104	/* the app page's action strip: 24 px outline
				 * icons with 24 px above and a label below.
				 * Its cells share the content width as one
				 * band: n of them, (640 - 2 * PAD) / n each,
				 * so three sit at 120/320/520 and two at
				 * 170/470, the band's ends on the page's
				 * margin, where the divider's ends are */
#define ACT_ICON_TOP	24	/* top of the 24 px icons inside the band */
#define ACT_LABEL_TOP	52	/* the labels sit just under the icons, with
				 * the rest of the band as air above and below */

/* the action cells keep their old ids in the headless page trace; the
 * focusable strip itself has one id of its own */
enum { A_OPEN = 1, A_STOP, A_PERMS, A_STORAGE, A_UNINSTALL, A_CHILD,
       A_ACTIONS };
static int actions_pos;	/* survives a refill between Left/Right and A */

/* the strip's cells: a built-in has no Uninstall, so it shows only the
 * first two. The order is Open, Force stop, Uninstall. */
#ifdef X7_HEADLESS
static const int act_id[] = { A_OPEN, A_STOP, A_UNINSTALL };
#endif
static const char *const act_label[] = {
	N_("Open"), N_("Force stop"), N_("Uninstall")
};

/* nav_push() takes no context: A on a list row remembers the app, and
 * the app page reads the same id through these */
static int page_index = -1;
static char page_id[32];
static char page_desc[400];

/* --------------------------------------------------------- the sizes (D) */

/* the list's sizes are filled one app at a time, a slice on every tick:
 * a build shows what is known so far, so no frame walks 64 folders */
static struct appsize list_sz;
static char list_val[APPS_MAX][48];
static char list_id[APPS_MAX][40];
static char list_ids[APPS_MAX][40];	/* the apps[] ids the cached sizes
					 * (by index) belong to; a re-sort or
					 * uninstall on the Apps tab moves
					 * them, so the build compares */
static int list_ids_n = -1;
static unsigned char list_state[APPS_MAX];	/* 0 new, 1 walking, 2 done */
static int list_cur = -1;
static int list_dirty;

/* the one app page open gets its own walker and its own formatted values */
static struct appsize page_sz;
static char page_app[48], page_data[48], page_sub[128];
static unsigned char page_sz_state;		/* 0 new, 1 walking, 2 done */
static int page_sz_dirty;

static void size_format(char *dst, size_t n, const struct appsize *s,
			unsigned long long bytes)
{
	char part[48];

	if (s->capped) {
		sysinfo_size(part, sizeof(part), bytes);
		snprintf(dst, n, T("More than %s"), part);
	} else {
		sysinfo_size(dst, n, bytes);
	}
}

static void list_size_done(int i)
{
	size_format(list_val[i], sizeof(list_val[i]), &list_sz,
		    list_sz.app + list_sz.data);
	list_state[i] = 2;
	list_dirty = 1;
	list_cur = -1;
}

static void list_ids_take(void)
{
	int i, n = apps_count();

	list_ids_n = n < APPS_MAX ? n : APPS_MAX;
	for (i = 0; i < list_ids_n; i++) {
		char id[40];

		if (apps_id(i, id, sizeof(id)))
			id[0] = 0;
		snprintf(list_ids[i], sizeof(list_ids[i]), "%s", id);
	}
}

/* 1 when apps[] still has the same ids in the same order as the cached
 * sizes were made for */
static int list_ids_same(void)
{
	int i, n = apps_count();

	if (n != list_ids_n)
		return 0;
	for (i = 0; i < n; i++) {
		char id[40];

		if (apps_id(i, id, sizeof(id)))
			id[0] = 0;
		if (strcmp(id, list_ids[i]))
			return 0;
	}
	return 1;
}

static void list_sizes_reset(void)
{
	int i;

	memset(list_state, 0, sizeof(list_state));
	list_cur = -1;
	list_dirty = 1;
	for (i = 0; i < APPS_MAX; i++)
		snprintf(list_val[i], sizeof(list_val[i]), "%s",
			 T("Calculating…"));
	list_ids_take();
}

static void page_sizes_reset(void)
{
	page_sz_state = 0;
	page_sz_dirty = 0;
	memset(&page_sz, 0, sizeof(page_sz));
	snprintf(page_app, sizeof(page_app), "%s", T("Calculating…"));
	snprintf(page_data, sizeof(page_data), "%s", T("Calculating…"));
}

static void page_size_done(void)
{
	sysinfo_size(page_app, sizeof(page_app), page_sz.app);
	sysinfo_size(page_data, sizeof(page_data), page_sz.data);
	page_sz_state = 2;
	page_sz_dirty = 1;
}

/* --------------------------------------------------------- the app sub */

/* "Version · Author", "Version", "Author" or empty */
static void app_sub(char *dst, size_t n, int i)
{
	const char *v = apps_ver(i);
	const char *a = apps_author(i);

	if (v && *v && a && *a)
		snprintf(dst, n, "%s \302\267 %s", v, a);
	else if (v && *v)
		snprintf(dst, n, "%s", v);
	else if (a && *a)
		snprintf(dst, n, "%s", a);
	else
		dst[0] = 0;
}

/* ------------------------------------------- the two drawings the page owns */

/* the height of a capital at a text size (Roboto's 1456/2048, as in
 * batpage.c): text is centred by its capitals, not by its line box */
static int cap_h(int size)
{
	return (size * 1456 + 1024) / 2048;
}

/* the top of text whose capitals are centred on cy */
static int cap_top(int cy, int size)
{
	return cy + cap_h(size) / 2 - gfx_text_ascent(size);
}

/* the app page's page_id is the app; its apps[] index moves under the page
 * when the Apps tab re-sorts or rescans (Y, an uninstall, a folder copied
 * in), so find it again by id before anything reads apps[]. 0 and the
 * index set when it is there; -1 and page_index = -1 when it is gone. */
static int page_resolve(void)
{
	int i, n = apps_count();

	for (i = 0; i < n; i++) {
		char id[32];
		const char *name;

		if (apps_id(i, id, sizeof(id)) || strcmp(id, page_id))
			continue;
		name = apps_name(i);
		if (!name || !*name)
			continue;
		page_index = i;
		return 0;
	}
	page_index = -1;
	return -1;
}

/* the whole first character of a UTF-8 name, not one byte of it (the same
 * fallback the Apps tab's tile draws), never past the string's end (a
 * cut lead byte goes alone and draws as the replacement glyph); "?" for
 * an empty name */
static void first_glyph(char *dst, size_t n, const char *s)
{
	unsigned char c = (unsigned char)(s && *s ? *s : '?');
	size_t k = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 :
		   c >= 0xC0 ? 2 : 1;
	size_t l = s ? strlen(s) : 0;

	if (k > l)
		k = l;
	if (!n)
		return;
	if (!k) {
		snprintf(dst, n, "?");
		return;
	}
	if (k >= n)
		k = n - 1;
	memcpy(dst, s, k);
	dst[k] = 0;
}

/* wlist's per-row draw hook (wlist.c's draw_row()): focus, keys, scroll and
 * clipping stay the list's; these are the row's pixels. The row tells us
 * its real height in r->h: one box of that height, content centred in it. */
static void apps_row_draw(const struct wrow *r, int y, int sel)
{
	uint16_t ink = sel ? C_ACCENT : C_INK;
	uint16_t subc = sel ? C_ACCENT : C_INK2;
	uint16_t sizec = sel ? C_ACCENT : C_INK2;
	int h = r->h > 0 ? r->h : APP_ROW_H;
	int cy = y + h / 2;
	int ix = rtl_x(PAD, ICON_SZ);
	int iy = y + (h - ICON_SZ) / 2;
	/* the end side reads: size, ROOT chip, then the chevron that says
	 * the row opens a page (draw_row()'s own place for it: the value
	 * ends 8 px before the chevron's box) */
	int chev = icon_width(ICON_CHEVRON, 16);
	int end = SCREEN_W - PAD - chev - 8;
	int size_right = end;
	int root = 0;
	char fit[128];
	char first[5];
	int i = r->id - A_BASE;
	int drawn = 0;

	/* the ROOT chip gets its own space on the end side: the size ends
	 * GAP px before it, so they never overlap */
	if (i >= 0 && (apps_flags(i) & APPF_ROOT_ASK)) {
		root = 1;
		size_right -= CHIP_W + GAP;
	}

	/* one highlight of exactly the row's height */
	if (sel)
		gfx_fill(0, y, SCREEN_W, h, C_SEL);

	/* a 48 px icon on its tinted square, centred in the row: a built-in
	 * gets a flat outline glyph, not the baked mask's silhouette */
	gfx_round_rect(ix, iy, ICON_SZ, ICON_SZ, 9, C_FILL);
	/* rtl: placed - a built-in's glyph is symmetric; its box is the
	 * caller's mirrored ix */
	if (i >= 0 && !apps_user(i)) {
		char id[32];

		if (!apps_id(i, id, sizeof(id)))
			drawn = app_builtin_glyph_draw(id, ix, iy, ICON_SZ,
						       C_ONACC);
	}
	if (!drawn && !apps_icon_draw(i, ix, iy, ICON_SZ, C_ONACC)) {
		first_glyph(first, sizeof(first), r->title);
		/* rtl: placed - the letter is centred in the mirrored
		 * square by the width it draws, and on its capitals: the
		 * 34 px size draws with the 25 px table (gfx.c's
		 * font_for), whose capital is cap_h(25) tall */
		rtl_text_start_in(ix + (ICON_SZ -
				  gfx_text_width(34, first)) / 2,
				  ix, ix + ICON_SZ,
				  cap_top(iy + ICON_SZ / 2, 25), 34,
				  C_ONACC, first);
	}

	/* the name and the "Version · Author" line: the pair is centred as
	 * a block (6 px between the capitals), or the 20 px title alone
	 * when there is no subtitle */
	{
		int block = cap_h(20) + 6 + cap_h(14);
		int top = cy - block / 2;
		int title_cy = r->sub[0] ? top + cap_h(20) / 2 : cy;

		gfx_text_fit(fit, sizeof(fit), 20, 340, r->title);
		rtl_text_start(TEXT_X, cap_top(title_cy, 20), 20, ink, fit);
		if (r->sub[0]) {
			gfx_text_fit(fit, sizeof(fit), 14, 340, r->sub);
			rtl_text_start(TEXT_X,
				       cap_top(top + cap_h(20) + 6 +
					       cap_h(14) / 2, 14),
				       14, subc, fit);
		}
	}
	/* the size at 14 px, centred and clear of the chip */
	rtl_text_end(size_right, cap_top(cy, 14), 14, sizec, r->value);

	if (root) {
		/* rtl: placed - the chip's box is mirrored; the word keeps
		 * its own order (appicon.c) */
		app_root_chip(rtl_x(end - CHIP_W, CHIP_W),
			      y + (h - CHIP_H) / 2);
	}
	/* the chevron WF_CHEVRON promises (wlist.c's draw_row draws it at
	 * this place for every other row): "on" - it turns round, pointing
	 * left. rtl: placed - the box is the caller's mirrored end */
	rtl_icon(ICON_CHEVRON, SCREEN_W - PAD - chev, cy - 8, 16, ink, 1);
}

/* the app page's header (a wl_hero): the identity is one centred unit —
 * a 64 px icon box at x 288..352, the name and "Version · Author" at
 * x 320 — and a Description only when the app has one, in at most two
 * lines. The hero's height is computed by apps_app_build() from those
 * lines, so there is no blank band under a one-line description. */
static void apps_head_draw(const struct wrow *r, int y, int sel)
{
	char sub[128], first[5];
	const char *s = page_desc, *next;
	int i;
	int ix = rtl_x(288, 64);
	int drawn = 0;

	(void)r;
	(void)sel;
	/* apps[] can change under this page (a re-sort or uninstall from the
	 * Apps tab): use the index the page's id has now, never a stale one */
	if (page_resolve())
		return;
	i = page_index;
	gfx_round_rect(ix, y + 8, 64, 64, 10, C_FILL);
	/* rtl: placed - a built-in's glyph is symmetric; its box is the
	 * caller's mirrored ix */
	if (!apps_user(i))
		drawn = app_builtin_glyph_draw(page_id, ix, y + 8, 64,
					       C_ONACC);
	if (!drawn && !apps_icon_draw(i, ix, y + 8, 64, C_ONACC)) {
		first_glyph(first, sizeof(first), apps_name(i));
		/* rtl: placed - the letter is centred in the mirrored
		 * square by the width it draws, and on its capitals: the
		 * 34 px size draws with the 25 px table (gfx.c's
		 * font_for), whose capital is cap_h(25) tall */
		rtl_text_start_in(ix + (64 - gfx_text_width(34, first)) / 2,
				  ix, ix + 64,
				  cap_top(y + 8 + 32, 25), 34,
				  C_ONACC, first);
	}
	app_sub(sub, sizeof(sub), i);
	/* rtl: centred - 320 is the screen's centre either way */
	gfx_text_center(320, y + 74, 20, C_INK, apps_name(i));
	if (sub[0])
		gfx_text_center(320, y + 98, 12, C_INK2, sub);
	if (page_desc[0]) {
		char line[400];
		int nline = 0;

		/* the hero only reserves room for two lines, so draw no
		 * more than two even if the manifest has a longer text.
		 * Each line is centred on the hero's axis: the description
		 * belongs to the centred identity (icon, name, sub), and
		 * left-aligned at x 40 it aligned with nothing - neither
		 * the rows' text column (x 84) nor x 320 */
		while (*s && nline < HEAD_DESC_MAX) {
			size_t n = gfx_text_line(15, HEAD_DESC_W, s, &next);

			if (n >= sizeof(line))
				n = sizeof(line) - 1;
			memcpy(line, s, n);
			line[n] = 0;
			/* rtl: centred - 320 is the screen's centre either
			 * way, so the lines mirror with the hero */
			gfx_text_center(320, y + 112 + nline * HEAD_LINE_H,
					15, C_INK2, line);
			s = next;
			nline++;
		}
	}
}

/* the app page's one action band: outline cells, Open, Force stop and
 * Uninstall (a built-in has no Uninstall and shows two). Focus tint, a
 * 24 px icon with air above it and a label under it; no small line below
 * the label. Cells mirror as a strip, their icons are placed shapes. */
static void apps_actions_draw(const struct wrow *r, int y, int sel)
{
	int n = r->max + 1;
	/* the cells share the content width as one band: (640 - 2 * PAD)
	 * / n each, so three sit at 120/320/520 (unchanged) and two at
	 * 170/470 - the band's ends on x 20 / x 620, where the divider
	 * and the rows below it begin, instead of floating inside them */
	int cw = (SCREEN_W - 2 * PAD) / n;
	int cx0 = PAD + cw / 2;
	int running = app_running();
	int i;

	/* the strip keeps the last picked cell across a refill: apps_app_build()
	 * reads it back from the old row before one (a size tick between
	 * Left/Right and A) */
	actions_pos = r->pos;
	for (i = 0; i < n; i++) {
		int cx = cx0 + i * cw;
		int sx = rtl_px(cx);		/* rtl: placed - each cell mirrors */
		int dis = i == 1 && !running;	/* Force stop, not running */
		int on = sel && i == r->pos;
		/* disabled reads grey against the page; on the focus pill
		 * C_INK3 is 1.44:1 (theme.c's sel), so the cell is C_INK
		 * there - never the accent, so it still reads as off */
		uint16_t ink = dis ? (on ? C_INK : C_INK3)
			: on ? C_ACCENT : C_INK;
		int top = y + ACT_ICON_TOP;

		if (on)
			gfx_round_rect(rtl_x(cx - cw / 2, cw),
				       y + 8, cw, 84, 10, C_SEL);

		/* rtl: placed - the point arrays are mirrored as shapes */
		if (i == 0) {			/* an outlined play triangle */
			float tri[8] = { cx - 9, top, cx - 9, top + 24,
					 cx + 11, top + 12, cx - 9, top };

			rtl_points(tri, 4);
			gfx_stroke(tri, 4, 2.5f, ink);
		} else if (i == 1) {		/* an outlined stop square */
			float sq[10] = { cx - 9, top + 3, cx + 9, top + 3,
					 cx + 9, top + 21, cx - 9, top + 21,
					 cx - 9, top + 3 };

			rtl_points(sq, 5);
			gfx_stroke(sq, 5, 2.5f, ink);
		} else {			/* an outlined bin: lid and body */
			float lid[4] = { cx - 10, top + 3,
					 cx + 10, top + 3 };
			float body[10] = { cx - 8, top + 7, cx + 8, top + 7,
					   cx + 7, top + 23, cx - 7, top + 23,
					   cx - 8, top + 7 };

			rtl_points(lid, 2);
			gfx_stroke(lid, 2, 2.0f, ink);
			rtl_points(body, 5);
			gfx_stroke(body, 5, 2.0f, ink);
		}

		gfx_text_center(sx, y + ACT_LABEL_TOP, 16, ink,
				T(act_label[i]));
	}
}

/* ------------------------------------------------------------- the list */

static void apps_list_build(struct page *p)
{
	struct wlist *l = &p->wl;
	int i, n = apps_count();

	if (!p->built || !list_ids_same()) {
		/* a fresh scan, or the Apps tab sorted or removed an app since:
		 * every size starts over (the rows are by apps[] index, so the
		 * old values would sit on other apps now) */
		list_sizes_reset();
		list_dirty = 0;
	}
	wl_begin(l, l->view_top);
	for (i = 0; i < n && i + A_BASE < 300; i++) {
		char id[40], sub[128];
		const char *name = apps_name(i);
		struct wrow *row;

		if (apps_id(i, id, sizeof(id)) || !name || !*name)
			continue;
		app_sub(sub, sizeof(sub), i);
		row = wl_row(l, A_BASE + i, name, sub,
			     i < APPS_MAX ? list_val[i] : T("Calculating…"),
			     WF_CHEVRON);
		if (row) {
			/* built-in and card apps share one height: wlist's
			 * row_h() asks a row with a draw hook for its h */
			row->h = APP_ROW_H;
			row->draw = apps_row_draw;
		}
#ifdef X7_HEADLESS
		/* one line per row, on the opening build only: the timer's
		 * refills would otherwise repeat the same rows many times */
		if (!p->built)
			fprintf(stderr,
				"x7fe: apps-page: %d|%s|%s|%s|%s|%d|%d\n",
				i, id, name, sub, row ? row->value : "",
				apps_user(i),
				apps_flags(i) & APPF_ROOT_ASK ? 1 : 0);
#endif
	}
	if (!n)
		wl_text(l, T("No apps yet"));
	wl_end(l);
}

/* one beat: walk a slice of the current app, or start the next one; 1
 * while a rebuild is needed to show what changed. The time budget keeps
 * a 64-app list from stalling a single frame. */
static int apps_list_poll(struct page *p)
{
	long long end = now_ms() + 6;
	int i, n = apps_count();

	(void)p;
	/* the indices can move under a built list (a scan or sort done
	 * elsewhere): start over rather than write another app's row */
	if (!list_ids_same()) {
		list_sizes_reset();
		return 1;
	}
	if (list_cur >= 0) {
		do {
			if (appsize_step(list_id[list_cur], &list_sz, 2))
				list_size_done(list_cur);
		} while (list_cur >= 0 && now_ms() < end);
	}
	if (list_cur < 0) {
		for (i = 0; i < n && i < APPS_MAX; i++) {
			char id[40];

			if (list_state[i] || apps_id(i, id, sizeof(id)))
				continue;
			list_state[i] = 1;
			snprintf(list_id[i], sizeof(list_id[i]), "%s", id);
			memset(&list_sz, 0, sizeof(list_sz));
			list_cur = i;
			break;
		}
	}
	if (list_dirty) {
		list_dirty = 0;
		return 1;
	}
	return list_cur >= 0;
}

static void apps_list_act(struct page *p, int ev, int id)
{
	char name[56];

	(void)p;
	if (ev != WL_ACTIVATE || id < A_BASE || id >= A_BASE + 300)
		return;
	page_index = id - A_BASE;
	if (apps_id(page_index, page_id, sizeof(page_id)) || !page_id[0])
		return;
	snprintf(name, sizeof(name), "%s", apps_name(page_index));
	/* each app opens with the first cell of its action band */
	actions_pos = 0;
	/* the breadcrumb is the app's own name, no new string */
	nav_push(&pd_app, name);
}

/* The Apps tab's App Info opens the same page from outside the Settings
 * stack: the caller pushes the stack, this only puts the page's state on
 * the app (page_index, page_id and the action band's first cell, as
 * apps_list_act() does) and hands back the name for the breadcrumb. */
const char *appspage_select(const char *id)
{
	int i, n = apps_count();

	if (!id || !*id)
		return NULL;
	for (i = 0; i < n; i++) {
		char aid[32];
		const char *name;

		if (apps_id(i, aid, sizeof(aid)) || strcmp(aid, id))
			continue;
		name = apps_name(i);
		if (!name || !*name)
			return NULL;
		page_index = i;
		snprintf(page_id, sizeof(page_id), "%s", aid);
		/* each app opens with the first cell of its action band */
		actions_pos = 0;
		return name;
	}
	return NULL;
}

/* ------------------------------------------------------------ the app page */

static void apps_app_build(struct page *p)
{
	struct wlist *l = &p->wl;
	struct wrow *row;
	int lines, user;

	/* the app may have moved in apps[] (the Apps tab's Y sort or an
	 * uninstall): resolve the stored id before reading apps[]. A missing
	 * app is marked here and popped by the poll (nav_pop() is not safe
	 * inside a build: it can rebuild pages in the middle of a tab move) */
	if (page_resolve()) {
		wl_begin(l, l->view_top);
		wl_end(l);
		return;
	}
	user = apps_user(page_index);

	/* read on demand: a built-in .app has no Description, so its hero
	 * is the short one below (no reserved blank description block) */
	page_desc[0] = 0;
	ua_conf_get(page_id, "Description", page_desc, sizeof(page_desc));
	lines = page_desc[0] ?
		gfx_text_nlines(15, HEAD_DESC_W, page_desc) : 0;
	if (lines > HEAD_DESC_MAX)
		lines = HEAD_DESC_MAX;
	if (!p->built) {
		page_sizes_reset();
	} else {
		/* a rebuild (the 200 ms size tick) can come between
		 * Left/Right and A: the key only moved the strip's row, so
		 * keep the cell it moved to, or the refill would put the old
		 * one back and A would fire the wrong action */
		int i;

		for (i = 0; i < l->n; i++)
			if (l->rows[i].id == A_ACTIONS) {
				actions_pos = l->rows[i].pos;
				break;
			}
	}

	wl_begin(l, l->view_top);
	wl_hero(l, HEAD_H + HEAD_LINE_H * lines, apps_head_draw);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: app-running: %s %d\n", page_id, app_running());
#endif

	/* one focusable band: Open, Force stop and Uninstall. A built-in
	 * cannot be uninstalled, so its cell is left out altogether. */
	row = wl_strip(l, A_ACTIONS, ACT_H, user ? 3 : 2, actions_pos,
		       apps_actions_draw);
	/* the title is only the headless page trace's label for the band */
	snprintf(row->title, sizeof(row->title), "%s", T("Open"));
	/* the reference's divider: one thin line between actions and settings */
	wl_spacer(l, 12, 1);

	wl_row(l, A_PERMS, T("Permissions"), NULL, NULL, WF_CHEVRON);

	/* the two on-card folders, filled in a slice at a time; A on the
	 * row opens the Clear data confirmation. Only a card app has them:
	 * a built-in would only get a stray /share/appdata/<id> */
	if (user) {
		snprintf(page_sub, sizeof(page_sub), "%s %s · %s %s",
			 T("App size"), page_app, T("Data size"), page_data);
		wl_row(l, A_STORAGE, T("Storage & cache"), page_sub, NULL,
		       WF_CHEVRON);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: appsize: %s app=%s data=%s "
			"appb=%llu datab=%llu\n", page_id, page_app, page_data,
			page_sz.app, page_sz.data);
#endif
	}

	/* the child-mode rule is a setting now, with the Security page's
	 * own state and helpers; the two built-in emulators keep their
	 * "never available in child mode" treatment */
	if (sec_app_never_child(page_id)) {
		row = wl_toggle(l, A_CHILD, T("Show in child mode"),
				T("Not available in child mode"), 0);
		if (row)
			row->flags |= WF_DISABLED;
	} else {
		wl_toggle(l, A_CHILD, T("Show in child mode"), NULL,
			  sec_app_rule(page_id));
	}

	if (user)
		wl_row(l, A_UNINSTALL, T("Uninstall"), NULL, NULL,
		       WF_CHEVRON);
	else
		wl_text(l, T("Part of X7 Game"));

	/* Uninstall (or the built-in's "Part of X7 Game" line) is the last
	 * settings row; the strip's divider stays clear of the first row */
	wl_end(l);
#ifdef X7_HEADLESS
	{
		int i;

		fprintf(stderr, "x7fe: app-head: name=%s sub=", apps_name(page_index));
		{
			char sub[128];

			app_sub(sub, sizeof(sub), page_index);
			fprintf(stderr, "%s desc=%s\n", sub, page_desc);
		}
		/* one line per cell: the label and the greyed state, no
		 * descriptor; the old ids keep Force stop traceable */
		for (i = 0; i < (user ? 3 : 2); i++)
			fprintf(stderr, "x7fe: app-page: %d|%s||%d\n",
				act_id[i], T(act_label[i]),
				i == 1 && !app_running() ? 1 : 0);
		fprintf(stderr, "x7fe: app-child: %s %d\n", page_id,
			sec_app_rule(page_id));
		for (i = 0; i < l->n; i++) {
			const struct wrow *r = &l->rows[i];

			if (r->kind == W_STRIP)
				continue;
			fprintf(stderr, "x7fe: app-page: %d|%s|%s|%d\n",
				r->id, r->title, r->sub,
				r->flags & WF_DISABLED ? 1 : 0);
		}
	}
#endif
}

/* the app page fills its two sizes the same way as the list: a slice on
 * each beat until both folders are done, then the polls stop. */
static int apps_app_poll(struct page *p)
{
	long long end = now_ms() + 6;

	(void)p;
	/* the app went from apps[] (uninstalled on the Apps tab): back to
	 * the list; nav_pop() has built the page below, so this old page
	 * must not be built again */
	if (page_resolve()) {
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: app-gone %s\n", page_id);
#endif
		nav_pop();
		return 0;
	}
	if (page_sz_state == 2)
		return 0;
	do {
		if (appsize_step(page_id, &page_sz, 2))
			page_size_done();
	} while (page_sz_state != 2 && now_ms() < end);
	if (page_sz_dirty) {
		page_sz_dirty = 0;
		return 1;
	}
	return 1;
}

/* ------------------------------------------------- the two confirmations */

/* Clear data: a destructive dialog over the app page. The folder is made
 * again after the walk, so a link left inside it is untouched and the app
 * still has its data folder. */
static struct dlg clr_dlg;
static const struct page_def pd_clear_confirm;

static void clr_open(void)
{
	dlg_begin(&clr_dlg, T("Clear data?"),
		  T("All of this app's saved data goes. The app itself stays. "
		    "This cannot be undone."), DLG_DESTRUCTIVE);
	dlg_button(&clr_dlg, T("Cancel"));
	dlg_button(&clr_dlg, T("Clear data"));
	dlg_default_focus(&clr_dlg);
	nav_push(&pd_clear_confirm, NULL);
}

static void clr_apply(void)
{
	char path[600], parent[600], sz[48], msg[200];
	unsigned long long freed = 0;
	struct stat sb;
	int rc = 0;

	appstore_dir(path, sizeof(path), page_id, 1);
	if (!path[0])
		return;
	/* a folder that is not there yet has nothing to clear; rm_tree()
	 * refuses it as well as a link, a file or a mount at path, so only
	 * a plain folder goes to the walker */
	if (!lstat(path, &sb))
		rc = rm_tree(path, &freed);
	else if (errno != ENOENT)
		rc = -1;
	sysinfo_size(sz, sizeof(sz), freed);
	if (!rc) {
		/* mkdir on a folder a link kept is harmless */
		path_of(parent, sizeof(parent), "/share/appdata");
		mkdir(parent, 0755);
		mkdir(path, 0755);
		snprintf(msg, sizeof(msg), T("Data cleared: %s freed"), sz);
	} else {
		/* refused or stopped partway: say so, never claim it is gone */
		snprintf(msg, sizeof(msg),
			 T("Could not clear everything: %s freed"), sz);
	}
	set_toast(msg);
	/* the folder changed: measure again, so the page and Uninstall's
	 * "Keep <size>" show what is there now, not the old size */
	page_sizes_reset();
	nav_refresh();
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: clear %s freed=%llu ok=%d\n", page_id, freed,
		!rc);
#endif
}

static void clr_draw(struct page *p)
{
	(void)p;
	dlg_draw(&clr_dlg);
}

static int clr_key(struct page *p, int k)
{
	(void)p;
	switch (dlg_key(&clr_dlg, k)) {
	case DLG_CANCEL:
		nav_pop();
		return 1;
	case DLG_PRESS:
		if (clr_dlg.pick == 1)
			clr_apply();
		nav_pop();
		return 1;
	}
	return 1;
}

static int clr_hints(struct page *p, const char *const **letters,
		     const char *const **labels)
{
	(void)p;
	return dlg_hints(&clr_dlg, letters, labels);
}

static const struct page_def pd_clear_confirm = {
	.name = N_("Clear data"),
	.key = clr_key,
	.draw = clr_draw,
	.hints = clr_hints,
	.anim = nav_dialog_anim,
	.flags = PF_DIALOG,
};

/* Uninstall: Android's confirmation — a question and one real checkbox,
 * "Keep <size> of app data." Unchecked is the default and means the data
 * goes with the app; ticking it keeps the folder. A flips the box (the
 * dialog changes its own value), the dialog is refilled without an
 * animation and the focus stays on the row. */
static struct dlg un_dlg;
static int un_keep;		/* 0 unchecked: delete the data */
static const struct page_def pd_uninstall;
static char un_title[200];	/* the dlg keeps the pointer: not a local */
static char un_keep_text[96];

static void un_fill(int flags)
{
	snprintf(un_title, sizeof(un_title), T("Uninstall %s?"),
		 apps_name(page_index));
	snprintf(un_keep_text, sizeof(un_keep_text),
		 T("Keep %s of app data."), page_data);
	dlg_begin(&un_dlg, un_title, NULL, flags);
	dlg_check(&un_dlg, un_keep_text, NULL, &un_keep);
	dlg_button(&un_dlg, T("Cancel"));
	dlg_button(&un_dlg, T("Uninstall"));
	dlg_default_focus(&un_dlg);
}

static void un_open(void)
{
	un_keep = 0;		/* Android: unchecked deletes the data */
	un_fill(DLG_DESTRUCTIVE);
	nav_push(&pd_uninstall, NULL);
}

static void un_apply(void)
{
	char appdir[600], datadir[600], rel[600], perms[700];
	unsigned long long freed = 0;
	int ok = 1;

	appstore_dir(appdir, sizeof(appdir), page_id, 0);
	appstore_dir(datadir, sizeof(datadir), page_id, 1);
	if (!appdir[0] || rm_tree(appdir, &freed))
		ok = 0;
	if (ok && !un_keep && datadir[0])
		rm_tree(datadir, &freed);
	if (ok) {
		path_of(rel, sizeof(rel), PERMS_DIR);
		/* i18n: no */
		snprintf(perms, sizeof(perms), "%s/%.31s.perms", rel, page_id);
		unlink(perms);
		/* the child-mode rule goes with the app, as the Apps tab's
		 * uninstall does: an app installed later with this id must
		 * not inherit the parent's choice for this one */
		sec_app_forget(page_id);
		apps_init();
		apps_vis_changed();
		/* apps[] shifted: the list's cached sizes belong to old rows */
		list_sizes_reset();
		page_index = -1;	/* this app is gone from apps[] now */
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: uninstall %s data=%d ok=%d\n", page_id,
		!un_keep, ok);
#endif
	set_toast(ok ? T("App uninstalled") : T("Could not uninstall the app"));
}

static void un_draw(struct page *p)
{
	(void)p;
	dlg_draw(&un_dlg);
}

static int un_key(struct page *p, int k)
{
	(void)p;
	switch (dlg_key(&un_dlg, k)) {
	case DLG_CANCEL:
		nav_pop();
		return 1;
	case DLG_CHECK:
		/* dlg_key() already flipped un_keep through the pointer */
		un_fill(DLG_NOANIM);
		dlg_focus(&un_dlg, 0);
		return 1;
	case DLG_PRESS:
		if (un_dlg.pick == 1) {
			un_apply();
			nav_pop();	/* the dialog */
			nav_pop();	/* the app page: the app is gone */
		} else {
			nav_pop();
		}
		return 1;
	}
	return 1;
}

static int un_hints(struct page *p, const char *const **letters,
		    const char *const **labels)
{
	(void)p;
	return dlg_hints(&un_dlg, letters, labels);
}

static const struct page_def pd_uninstall = {
	.name = N_("Uninstall"),
	.key = un_key,
	.draw = un_draw,
	.hints = un_hints,
	.anim = nav_dialog_anim,
	.flags = PF_DIALOG,
};

/* the three action cells of the band, A/SELECT on the focused one */
static void act_open(void)
{
	/* the same first-start gate as the Apps tab; an app whose manifest
	 * has not been answered yet asks there. There is no exec accessor yet
	 * (phase D can add one): a card app is "--userapp <id>", a built-in
	 * "--app <id>" */
	if (!appperm_gate(page_id)) {
		/* the prompt is drawn and answered on the Apps tab only: take
		 * the user there, or Open would seem to do nothing and the
		 * prompt would wait unseen */
		nav_show_apps_tab();
		return;
	}
	{
		char exec[96];
		char idbuf[32];

		/* i18n: no - x7-launch's command tokens */
		if (apps_user(page_index)) {
			/* i18n: no */
			snprintf(exec, sizeof(exec), "--userapp %s", page_id);
		} else {
			/* i18n: no */
			snprintf(exec, sizeof(exec), "--app %s", page_id);
		}
		snprintf(idbuf, sizeof(idbuf), "%s", page_id);
		start_app(exec, idbuf);
	}
}

static void act_stop(void)
{
	if (app_running()) {
		app_force_stop();
		nav_refresh();
	}
}

/* the child-mode switch uses the Security page's own rule: A flips the
 * row, the rule is saved and the Apps tab walks its visible apps again */
static void child_set(int on)
{
	if (sec_app_set(page_id, on))
		set_toast(T("Could not save the setting"));
	apps_vis_changed();
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: app child rule %s %d\n", page_id, on);
#endif
}

static void apps_app_act(struct page *p, int ev, int id)
{
	const struct wrow *r;

	/* page_id is the app: after a re-sort or rescan on the Apps tab the
	 * stored index may name another app. A gone app goes back to the
	 * list instead of acting through this page */
	if (page_resolve()) {
		nav_pop();
		return;
	}
	if (ev == WL_CHANGED && id == A_CHILD) {
		r = wl_focused(&p->wl);
		if (r && !(r->flags & WF_DISABLED))
			child_set(r->on);
		return;
	}
	if (ev != WL_ACTIVATE)
		return;
	if (id == A_ACTIONS) {
		r = wl_focused(&p->wl);
		switch (r ? r->pos : 0) {
		case 0:
			act_open();
			break;
		case 1:
			act_stop();	/* keeps the not-running check */
			break;
		case 2:
			un_open();
			break;
		}
		return;
	}
	switch (id) {
	case A_PERMS:
		appperm_page_set(page_id);
		nav_push(&pd_app_perms, NULL);
		break;
	case A_STORAGE:
		if (apps_user(page_index))
			clr_open();
		break;
	case A_UNINSTALL:
		un_open();
		break;
	}
}

const struct page_def pd_apps = {
	.name = N_("Apps"),
	.build = apps_list_build,
	.act = apps_list_act,
	.tick_ms = 200,			/* the sizes fill in over a second */
	.poll = apps_list_poll,
};

const struct page_def pd_app = {
	.name = N_("App"),
	.build = apps_app_build,
	.act = apps_app_act,
	.tick_ms = 200,
	.poll = apps_app_poll,
};
