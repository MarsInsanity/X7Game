// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * wlist - the widget list of the settings pages.
 *
 * The look follows the Settings list: full-width rows, the focused one on
 * C_SEL with its text and icons in C_ACCENT, the others C_INK on C_BG.
 * Drawing assumes the whole screen is the clip (the pages only draw on a
 * full frame) and leaves it that way.
 *
 * Right to left (docs/RTL-PLAN.md 1.2, D1) the list mirrors itself: the
 * pages pass nothing in x. Titles and subtitles at the right (the start),
 * values, switches, ticks, chevrons and "< value >" at the left (the end),
 * the chevron turned round; a switch that is on has its knob at the left,
 * a slider its min at the right; Left and Right are screen directions
 * (wl_key()).
 */
/* rtl: mirrored */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "i18n.h"
#include "icons.h"
#include "input.h"
#include "lift.h"
#include "mirror.h"
#include "theme.h"
#include "themecards.h"
#include "wlist.h"

#define SCREEN_W	640
#define PAD		20	/* the text's left margin and the right one */
#define SCROLL_STEP	60	/* a page with nothing to focus scrolls by this */
/* an entry (the Settings list's rows, the only ones: a big icon, a title
 * and a subtitle). 92 px, the least shortening from 100 that does it:
 * four of them end at y 418, and a sliver of the fifth's title and the
 * very top of its icon show just above the hints (the rows end at 450) -
 * the list says there is more below it (the owner's "slightly shorter
 * rows", barely peeking) */
#define ENTRY_H		92

/* ------------------------------------------------------------ metrics */

static int row_h(const struct wrow *r)
{
	/* a row whose page draws itself (the Settings > Apps list) sets h
	 * to its own height: ask it before the kind-based metrics */
	if (r->draw && r->h > 0)
		return r->h;
	switch (r->kind) {
	case W_ENTRY:
		return ENTRY_H;
	case W_SLIDER:
		return 76;
	case W_CARDS:
		return THEMECARDS_H;
	case W_BAR:
		return 96;
	case W_SECTION:
		return 44;
	case W_SPACER:
		return r->h;
	case W_TEXT:
		return 40;
	case W_HERO:
	case W_STRIP:
		return r->h;
	default:
		return r->sub[0] ? 68 : 52;
	}
}

static int focusable(const struct wrow *r)
{
	return r->kind != W_SECTION && r->kind != W_SPACER &&
	       r->kind != W_TEXT && r->kind != W_HERO;
}

static int total_h(const struct wlist *l)
{
	int i, h = 0;

	for (i = 0; i < l->n; i++)
		h += row_h(&l->rows[i]);
	return h;
}

static int row_top(const struct wlist *l, int idx)
{
	int i, y = 0;

	for (i = 0; i < idx; i++)
		y += row_h(&l->rows[i]);
	return y;
}

/* the next focusable row from `from` in direction d (+1/-1), -1 if none;
 * from = -1 with d = +1 finds the first */
static int next_focus(const struct wlist *l, int from, int d)
{
	int i;

	for (i = from + d; i >= 0 && i < l->n; i += d)
		if (focusable(&l->rows[i]))
			return i;
	return -1;
}

static int max_scroll(const struct wlist *l)
{
	int vh = l->view_bottom - l->view_top;
	int total = total_h(l);

	return total > vh ? total - vh : 0;
}

/* aim the scroll so the focused row is whole on screen; the first and the
 * last focusable row go to the page's ends, so a header above the first
 * row (or the last lines under the last) can be seen */
static void follow(struct wlist *l)
{
	int vh = l->view_bottom - l->view_top;
	int t = (int)l->target, maxs = max_scroll(l);

	if (l->focus >= 0) {
		int top = row_top(l, l->focus);
		int bot = top + row_h(&l->rows[l->focus]);

		if (l->focus == next_focus(l, -1, 1))
			t = 0;
		else if (next_focus(l, l->focus, 1) < 0)
			t = maxs;
		if (top < t)
			t = top;
		if (bot > t + vh)
			t = bot - vh;
	}
	if (t > maxs)
		t = maxs;
	if (t < 0)
		t = 0;
	l->target = (float)t;
}

/* ----------------------------------------------------------- the rows */

void wl_begin(struct wlist *l, int view_top)
{
	l->keep_id = l->n > 0 && l->focus >= 0 && l->focus < l->n ?
		     l->rows[l->focus].id : 0;
	l->n = 0;
	l->view_top = view_top;
	l->view_bottom = WL_BOTTOM;
}

void wl_end(struct wlist *l)
{
	if (l->keep_id) {
		int i;

		for (i = 0; i < l->n; i++)
			if (l->rows[i].id == l->keep_id &&
			    focusable(&l->rows[i])) {
				l->focus = i;
				break;
			}
		l->keep_id = 0;
	}
	if (l->focus < 0 || l->focus >= l->n ||
	    !focusable(&l->rows[l->focus])) {
		int f;

		/* the nearest row that can have the focus, else none */
		if (l->focus >= l->n) {
			f = next_focus(l, l->n, -1);
		} else if (l->focus < 0) {
			f = next_focus(l, -1, 1);
		} else {
			f = next_focus(l, l->focus, 1);
			if (f < 0)
				f = next_focus(l, l->focus, -1);
		}
		l->focus = f;
	}
	follow(l);
}

static struct wrow *add(struct wlist *l, int kind, int id)
{
	struct wrow *r;

	if (l->n >= WL_MAX)
		return &l->sink;
	r = &l->rows[l->n++];
	memset(r, 0, sizeof(*r));
	r->kind = (unsigned char)kind;
	r->id = (short)id;
	r->icon = WL_NOICON;
	return r;
}

static void set_text(char *dst, size_t n, const char *s)
{
	size_t len, i, need;
	unsigned char c;

	if (!n)
		return;
	if (!s)
		s = "";
	len = strlen(s);
	if (len < n) {
		memcpy(dst, s, len + 1);
		return;
	}
	/* too long: keep what fits, but back off over a UTF-8 character cut
	 * in half (a Thai or Russian letter is two or three bytes; a lone
	 * fragment would be drawn as '?') */
	len = n - 1;
	memcpy(dst, s, len);
	i = len;
	while (i > 0 && ((unsigned char)dst[i - 1] & 0xC0) == 0x80)
		i--;
	if (i == 0) {
		len = 0;	/* only continuation bytes: no character at all */
	} else {
		c = (unsigned char)dst[i - 1];
		need = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 :
		       (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 :
		       0;
		if (!need || len - (i - 1) < need)
			len = i - 1;
	}
	dst[len] = 0;
}

struct wrow *wl_entry(struct wlist *l, int id, int icon, const char *title,
		      const char *sub)
{
	struct wrow *r = add(l, W_ENTRY, id);

	r->icon = (short)icon;
	set_text(r->title, sizeof(r->title), title);
	set_text(r->sub, sizeof(r->sub), sub);
	return r;
}

struct wrow *wl_row(struct wlist *l, int id, const char *title,
		    const char *sub, const char *value, int flags)
{
	struct wrow *r = add(l, W_ROW, id);

	r->flags = (unsigned char)flags;
	set_text(r->title, sizeof(r->title), title);
	set_text(r->sub, sizeof(r->sub), sub);
	set_text(r->value, sizeof(r->value), value);
	return r;
}

struct wrow *wl_toggle(struct wlist *l, int id, const char *title,
		       const char *sub, int on)
{
	struct wrow *r = add(l, W_TOGGLE, id);

	r->on = on != 0;
	set_text(r->title, sizeof(r->title), title);
	set_text(r->sub, sizeof(r->sub), sub);
	return r;
}

struct wrow *wl_toggle_icon(struct wlist *l, int id, int icon,
			    const char *title, const char *sub, int on)
{
	struct wrow *r = wl_toggle(l, id, title, sub, on);

	r->icon = (short)icon;
	return r;
}

struct wrow *wl_choice(struct wlist *l, int id, const char *title,
		       const char *const *opts, int nopts, int pos)
{
	struct wrow *r = add(l, W_CHOICE, id);

	if (pos < 0 || pos >= nopts)
		pos = 0;
	r->opts = opts;
	r->nopts = nopts;
	r->pos = pos;
	/* no chevron: that one marks rows that open a page, and a choice
	 * shows its own arrows (draw_row) */
	set_text(r->title, sizeof(r->title), title);
	if (nopts > 0)
		set_text(r->value, sizeof(r->value), T(opts[pos]));
	return r;
}

struct wrow *wl_slider(struct wlist *l, int id, const char *title, int icon,
		       int min, int max, int step, int pos)
{
	struct wrow *r = add(l, W_SLIDER, id);

	if (max <= min)
		max = min + 1;
	if (step < 1)
		step = 1;
	if (pos < min)
		pos = min;
	if (pos > max)
		pos = max;
	r->icon = (short)icon;
	r->min = min;
	r->max = max;
	r->step = step;
	r->pos = pos;
	set_text(r->title, sizeof(r->title), title);
	snprintf(r->value, sizeof(r->value), "%d", pos);
	return r;
}

struct wrow *wl_cards(struct wlist *l, int id, const char *title, int pos)
{
	struct wrow *r = add(l, W_CARDS, id);

	r->pos = pos != 0;
	set_text(r->title, sizeof(r->title), title);
	return r;
}

struct wrow *wl_bar(struct wlist *l, int id, const char *title, int icon,
		    int min, int max, int step, int pos)
{
	struct wrow *r = wl_slider(l, id, title, icon, min, max, step, pos);

	if (r != &l->sink)
		r->kind = W_BAR;
	return r;
}

struct wrow *wl_radio(struct wlist *l, int id, const char *title,
		      const char *sub, int chosen)
{
	struct wrow *r = add(l, W_RADIO, id);

	r->on = chosen != 0;
	set_text(r->title, sizeof(r->title), title);
	set_text(r->sub, sizeof(r->sub), sub);
	return r;
}

struct wrow *wl_info(struct wlist *l, int id, const char *key,
		     const char *value)
{
	struct wrow *r = add(l, W_INFO, id);

	set_text(r->title, sizeof(r->title), key);
	set_text(r->value, sizeof(r->value), value);
	return r;
}

struct wrow *wl_section(struct wlist *l, const char *title)
{
	struct wrow *r = add(l, W_SECTION, 0);

	set_text(r->title, sizeof(r->title), title);
	return r;
}

struct wrow *wl_spacer(struct wlist *l, int h, int divider)
{
	struct wrow *r = add(l, W_SPACER, 0);

	r->h = (short)(h < 1 ? 1 : h);
	if (divider)
		r->flags = WF_DIVIDER;
	return r;
}

struct wrow *wl_text(struct wlist *l, const char *text)
{
	struct wrow *r = add(l, W_TEXT, 0);

	set_text(r->title, sizeof(r->title), text);
	return r;
}

struct wrow *wl_hero(struct wlist *l, int h, wl_draw_fn fn)
{
	struct wrow *r = add(l, W_HERO, 0);

	r->h = (short)(h < 1 ? 1 : h);
	r->draw = fn;
	return r;
}

struct wrow *wl_strip(struct wlist *l, int id, int h, int n, int pos,
		      wl_draw_fn fn)
{
	struct wrow *r = add(l, W_STRIP, id);

	if (n < 1)
		n = 1;
	if (pos < 0 || pos >= n)
		pos = 0;
	r->h = (short)(h < 1 ? 1 : h);
	r->min = 0;
	r->max = n - 1;
	r->pos = pos;
	r->draw = fn;
	return r;
}

struct wrow *wl_disabled(struct wlist *l, int id, const char *title)
{
	struct wrow *r = add(l, W_ROW, id);

	r->flags = WF_DISABLED;
	set_text(r->title, sizeof(r->title), title);
	set_text(r->value, sizeof(r->value), T("Coming soon"));
	return r;
}

/* ------------------------------------------------------------- buttons */

const struct wrow *wl_focused(const struct wlist *l)
{
	return l->focus >= 0 && l->focus < l->n ? &l->rows[l->focus] : NULL;
}

/* the row after `from` that is `steps` focusable rows away, the last one
 * reached when there are fewer */
static int move_focus(const struct wlist *l, int d, int steps)
{
	int f = l->focus, i;

	for (i = 0; i < steps; i++) {
		int nf = next_focus(l, f, d);

		if (nf < 0)
			break;
		f = nf;
	}
	return f;
}

static int scroll_by(struct wlist *l, int dy)
{
	float t = l->target + (float)dy;
	float maxs = (float)max_scroll(l);

	if (t < 0)
		t = 0;
	if (t > maxs)
		t = maxs;
	if (t == l->target)
		return WL_NONE;
	l->target = t;
	return WL_MOVED;
}

int wl_key(struct wlist *l, int k)
{
	struct wrow *r = l->focus >= 0 && l->focus < l->n ?
			 &l->rows[l->focus] : NULL;
	int d;

	l->ev_id = r ? r->id : -1;
	switch (k) {
	case K_UP:
	case K_DOWN:
	case K_L2:
	case K_R2:
		d = (k == K_UP || k == K_L2) ? -1 : 1;
		if (!r) {		/* nothing to focus: just scroll */
			return scroll_by(l, d * SCROLL_STEP);
		} else {
			int f = move_focus(l, d, k == K_UP || k == K_DOWN ?
					   1 : 5);

			if (f == l->focus)
				return WL_NONE;
			l->focus = f;
			follow(l);
			return WL_MOVED;
		}
	case K_LEFT:
	case K_RIGHT:
		if (!r || (r->flags & WF_DISABLED))
			return WL_NONE;
		/* Left and Right are screen directions (docs/RTL-PLAN.md
		 * 1.4, D1): in a mirrored list what the design has on the
		 * right is on the left, so Right is the design's Left. A
		 * slider's knob moves right, toward its min: the value goes
		 * down; a switch's knob moves right: off; a choice row steps
		 * to the option of its right-hand arrow, the previous one; the
		 * cards pick the right-hand one, Light mode */
		d = rtl_key(k) == K_LEFT ? -1 : 1;
		if (r->kind == W_STRIP) {
			/* along the row, as the screen has it: right to left
			 * the first one is at the right */
			int p = r->pos + d;

			if (p < r->min || p > r->max)
				return WL_NONE;
			r->pos = p;
			return WL_MOVED;
		}
		if (r->kind == W_CARDS) {
			if (r->pos == (d > 0))
				return WL_NONE;
			r->pos = d > 0;
			return WL_CHANGED;
		}
		if (r->kind == W_SLIDER || r->kind == W_BAR) {
			int p = r->pos + d * r->step;

			if (p < r->min)
				p = r->min;
			if (p > r->max)
				p = r->max;
			if (p == r->pos)
				return WL_NONE;
			r->pos = p;
			return WL_CHANGED;
		}
		if (r->kind == W_CHOICE && r->nopts > 1) {
			/* in place, round from the last to the first */
			r->pos = (r->pos + d + r->nopts) % r->nopts;
			set_text(r->value, sizeof(r->value), T(r->opts[r->pos]));
			return WL_CHANGED;
		}
		if (r->kind == W_TOGGLE) {
			int on = d > 0;

			if (on == r->on)
				return WL_NONE;
			r->on = on;
			return WL_CHANGED;
		}
		return WL_NONE;
	case K_A:
		if (!r || (r->flags & WF_DISABLED) || r->kind == W_SLIDER ||
		    r->kind == W_BAR)
			return WL_NONE;
		if (r->kind == W_CARDS) {	/* A picks the other card */
			r->pos = !r->pos;
			return WL_CHANGED;
		}
		if (r->kind == W_INFO && !(r->flags & (WF_ACTION | WF_SECRET)))
			return WL_NONE;	/* a plain reading */
		if (r->kind == W_TOGGLE) {
			r->on = !r->on;
			return WL_CHANGED;
		}
		return WL_ACTIVATE;
	}
	return WL_NONE;
}

int wl_tick(struct wlist *l, double dt)
{
	/* the same curve as the carousels' scroll */
	return glide_step(&l->glide, &l->scroll, l->target, dt, EASE_SCROLL);
}

/* ------------------------------------------------------------- drawing */

/* a switch: the track and a white knob, at the end of the row (x: its
 * left edge in the design). Mirrored, the knob of a switch that is on
 * sits at the left (Android's Switch in a right-to-left layout) */
static void draw_switch(int x, int cy, int on, int sel, int disabled)
{
	uint16_t track = on ? C_FILL : (sel ? C_INK2 : C_INK3);

	if (disabled)
		track = C_SURFACE;
	gfx_round_rect(rtl_x(x, 44), cy - 12, 44, 24, 12, track);
	gfx_circle((float)rtl_px(x + (on ? 32 : 12)), (float)cy, 9.0f,
		   C_KNOB);
}

/* a slider: laid out in the design (min at the left), then each part
 * mirrored as a box: right to left the min is at the right and the fill
 * grows leftwards from it, the icon at the right end */
static void draw_slider(const struct wrow *r, int y, int sel, uint16_t ink)
{
	int tx0 = PAD, tx1 = SCREEN_W - PAD, ty = y + 52;
	int kx0, kx1, kx;
	int iw = 0;

	if (r->icon != WL_NOICON) {
		iw = icon_width(r->icon, 24);
		rtl_icon(r->icon, PAD, ty + 3 - 12, 24, ink, 0);
		tx0 = PAD + iw + 12;
	}
	kx0 = tx0 + 10;
	kx1 = tx1 - 10;
	/* (the differences in long long: min..max may span all of an int) */
	kx = kx0 + (int)((float)(kx1 - kx0) *
			 (float)((long long)r->pos - r->min) /
			 (float)((long long)r->max - r->min) + 0.5f);
	gfx_round_rect(rtl_x(tx0, tx1 - tx0), ty, tx1 - tx0, 6, 3,
		       sel ? C_BG : C_SURFACE);
	if (kx > tx0)
		gfx_round_rect(rtl_x(tx0, kx - tx0), ty, kx - tx0, 6, 3,
			       C_FILL);
	gfx_circle((float)rtl_px(kx), (float)(ty + 3), 10.0f, C_FILL);
}

/* the brightness bar: a wide rounded track, the filled part (never less
 * than the round end that holds the icon) in the accent fill, a sun inside
 * the round end at the start (the left; the right, mirrored, the fill
 * growing leftwards), no knob */
static void draw_bar(const struct wrow *r, int y, int sel, uint16_t ink,
		     uint16_t subc)
{
	const int bx = PAD, bw = SCREEN_W - 2 * PAD, bh = 44, by = y + 40;
	int fw = bh + (int)((float)(bw - bh) * (float)(r->pos - r->min) /
			    (float)(r->max - r->min) + 0.5f);
	char buf[128];
	int iw = icon_width(r->icon, 24);

	gfx_text_fit(buf, sizeof(buf), 20, 440, r->title);
	rtl_text_start(PAD, y + 8, 20, ink, buf);
	rtl_text_end(SCREEN_W - PAD, y + 10, 16, subc, r->value);
	gfx_round_rect(rtl_x(bx, bw), by, bw, bh, bh / 2,
		       sel ? C_BG : C_SURFACE);
	gfx_round_rect(rtl_x(bx, fw), by, fw, bh, bh / 2, C_FILL);
	if (r->icon != WL_NOICON)
		rtl_icon(r->icon, bx + (bh - iw) / 2, by + (bh - 24) / 2, 24,
			 C_ONACC, 0);
}

static void draw_entry(const struct wrow *r, int y, int sel)
{
	uint16_t ink = sel ? C_ACCENT : C_INK;
	int iw = r->icon != WL_NOICON ? icon_width(r->icon, 46) : 0;

	/* the icon, the title and the subtitle as a block, centred in the
	 * row to 1 px: 5 px up from where a 100 px row had them (centred
	 * would be 4; the one more lets the fifth row's icon top show with
	 * its title's above the hints) */
	int dy = (ENTRY_H - 100) / 2 - 1;

	if (sel)
		gfx_fill(0, y, SCREEN_W, ENTRY_H, C_SEL);
	if (iw)
		rtl_icon(r->icon, 43 - iw / 2, y + 27 + dy, 46, ink, 0);
	rtl_text_start(86, y + 26 + dy, 24, ink, r->title);
	rtl_text_start(86, y + 54 + dy, 16, ink, r->sub);
}

/* a choice row's "‹ value ›": the arrow, its gap to the value, and the
 * widest a value may be (a longer one is cut with "...", so the arrows
 * and the title always keep their room) */
#define CH_ARROW	7
#define CH_GAP		10
#define CH_VALUE_MAX	260

/* A choice row's right-hand side, ending at right: the value between two
 * arrows, in the same place whether the row is focused or not (nothing
 * moves when the focus does). The arrows are the row's secondary grey,
 * the accent colour when focused, the disabled grey when disabled; the
 * value keeps the colours a value has. Returns where the title must end
 * (in the design). The arrows are shapes in screen directions: each
 * points at the side of the D-pad that steps toward it, so they are laid
 * out in the design and mirrored with the row as points (rtl_points),
 * never swapped by hand. Mirrored, the group is at the row's left end,
 * the design's right arrow becomes the left one (pointing left) and the
 * design's left one the right one (pointing right); wl_key() steps with
 * the screen direction (rtl_key), so Right goes to the option behind the
 * right-hand arrow either way: the next one left to right, the previous
 * one right to left, as Android's mirrored pickers do. */
static int draw_choice(const struct wrow *r, int right, int cy, int sel,
		       int dis, uint16_t ink)
{
	char v[sizeof(r->value) + 4];
	uint16_t ac = dis ? ink : sel ? C_ACCENT : C_INK2;
	uint16_t vc = dis ? ink : sel ? C_ACCENT : C_INK2;
	int vw, vr = right - CH_ARROW - CH_GAP;
	float rx, lx;

	gfx_text_fit(v, sizeof(v), 16, CH_VALUE_MAX, r->value);
	vw = gfx_text_width(16, v);
	rx = (float)right;
	lx = (float)(vr - vw - CH_GAP - CH_ARROW);
	{
		float ra[6] = { rx - CH_ARROW, (float)cy - 6,
				rx - CH_ARROW, (float)cy + 6, rx, (float)cy };
		float la[6] = { lx + CH_ARROW, (float)cy - 6,
				lx + CH_ARROW, (float)cy + 6, lx, (float)cy };

		rtl_points(ra, 3);
		rtl_points(la, 3);
		gfx_triangle(ra, ac);
		gfx_triangle(la, ac);
	}
	rtl_text_end(vr, cy - 10, 16, vc, v);
	return (int)lx - 16;
}

static void draw_row(const struct wrow *r, int y, int sel)
{
	int h = row_h(r);
	int dis = r->flags & WF_DISABLED;
	uint16_t ink = sel ? C_ACCENT : C_INK;
	uint16_t subc = sel ? C_ACCENT : C_INK2;
	int right = SCREEN_W - PAD;	/* where the right-hand things end */
	int tx0;			/* where the title starts, past an icon */
	int cy = y + h / 2;
	char buf[128];
	int maxw;

	/* W_HERO/W_STRIP, or any row with a draw hook (the Settings > Apps
	 * list's row): the page draws the pixels, mirroring itself; the list
	 * still owns the focus, keys, scroll and clipping */
	if (r->kind == W_HERO || r->kind == W_STRIP || r->draw) {
		if (r->draw)
			r->draw(r, y, sel);
		return;
	}
	if (r->kind == W_ENTRY) {
		draw_entry(r, y, sel);
		return;
	}
	if (r->kind == W_SECTION) {
		rtl_text_start(PAD, y + 20, 15, C_ACCENT, r->title);
		return;
	}
	if (r->kind == W_SPACER) {
		if (r->flags & WF_DIVIDER)
			gfx_fill(PAD, y + r->h / 2, SCREEN_W - 2 * PAD, 1,
				 C_SURFACE);
		return;
	}
	if (r->kind == W_TEXT) {
		gfx_text_center(SCREEN_W / 2, y + 10, 16, C_INK2, r->title);
		return;
	}
	if (dis) {
		ink = sel ? C_INK2 : C_INK3;
		subc = ink;
	}
	if (sel)
		gfx_fill(0, y, SCREEN_W, h, C_SEL);

	/* the end side (the right; the left, mirrored): a switch, a tick, a
	 * chevron, a value. "right" is laid out in the design; every draw
	 * mirrors itself */
	switch (r->kind) {
	case W_TOGGLE:
		draw_switch(right - 44, cy, r->on, sel, dis);
		right -= 44 + 12;
		break;
	case W_RADIO:
		if (r->on) {
			int iw = icon_width(ICON_CHECK, 16);

			/* the tick only moves (Android's ic_check is not
			 * auto-mirrored) */
			rtl_icon(ICON_CHECK, right - iw, cy - 8, 16, ink, 0);
			right -= iw + 12;
		}
		break;
	case W_SLIDER:
	case W_BAR:
	case W_CARDS:
		break;
	case W_CHOICE:
		if (r->nopts > 1) {
			right = draw_choice(r, right, cy, sel, dis, ink);
			break;
		}
		/* fall through - one option, nothing to choose: the value */
	default:
		if (r->flags & WF_CHEVRON) {
			int iw = icon_width(ICON_CHEVRON, 16);

			/* "on": it turns round, pointing left */
			rtl_icon(ICON_CHEVRON, right - iw, cy - 8, 16, ink, 1);
			right -= iw + 8;
		}
		if (r->value[0]) {
			uint16_t vc = dis ? ink : (sel ? C_ACCENT : C_INK2);

			rtl_text_end(right, cy - 10, 16, vc, r->value);
			right -= gfx_text_width(16, r->value) + 16;
		}
		break;
	}

	if (r->kind == W_CARDS) {
		themecards_draw(y, r->pos, sel);
		return;
	}
	if (r->kind == W_BAR) {
		draw_bar(r, y, sel, ink, subc);
		return;
	}
	if (r->kind == W_SLIDER) {
		gfx_text_fit(buf, sizeof(buf), 20, 440, r->title);
		rtl_text_start(PAD, y + 8, 20, ink, buf);
		rtl_text_end(SCREEN_W - PAD, y + 10, 16, subc, r->value);
		draw_slider(r, y, sel, ink);
		return;
	}
	/* a row with a baked icon (a toggle of the Permissions page): the
	 * icon sits at the start, its title and note start past it. rtl:
	 * placed - the icon's box is mirrored, it has no direction of its
	 * own */
	tx0 = PAD;
	if (r->icon != WL_NOICON) {
		int iw = icon_width(r->icon, 24);

		rtl_icon(r->icon, PAD, cy - 12, 24, ink, 0);
		tx0 = PAD + iw + 12;
	}
	/* the title and the subtitle at the start side, whatever script
	 * they are in (Android's viewStart) */
	maxw = right - tx0;
	gfx_text_fit(buf, sizeof(buf), 20, maxw, r->title);
	if (r->sub[0]) {
		char sb[sizeof(r->sub)];

		rtl_text_start(tx0, y + 10, 20, ink, buf);
		gfx_text_fit(sb, sizeof(sb), 15, right - tx0, r->sub);
		rtl_text_start(tx0, y + 36, 15, subc, sb);
	} else {
		rtl_text_start(tx0, y + (h - 23) / 2, 20, ink, buf);
	}
}

/* the thin bar at the end edge of a page taller than the screen (the
 * right; the left, mirrored, as Android puts it) */
static void draw_scrollbar(const struct wlist *l)
{
	int vh = l->view_bottom - l->view_top, total = total_h(l);
	int th, ty, maxs = total - vh;

	if (total <= vh)
		return;
	th = vh * vh / total;
	if (th < 24)
		th = 24;
	ty = l->view_top + (int)((float)(vh - th) * l->scroll / (float)maxs +
				 0.5f);
	if (ty < l->view_top)
		ty = l->view_top;
	if (ty + th > l->view_bottom)
		ty = l->view_bottom - th;
	gfx_round_rect(rtl_x(SCREEN_W - 5, 3), ty, 3, th, 1, C_INK3);
}

int wl_focus_box(const struct wlist *l, int *x, int *y, int *w, int *h,
		 int *cy0, int *cy1)
{
	const struct wrow *r;

	if (l->focus < 0 || l->focus >= l->n)
		return 0;
	r = &l->rows[l->focus];
	/* where wl_draw() puts it */
	*x = 0;
	*y = l->view_top - (int)(l->scroll + 0.5f) + row_top(l, l->focus);
	*w = SCREEN_W;
	*h = row_h(r);
	*cy0 = l->view_top;
	*cy1 = l->view_bottom;
	return r->kind != W_CARDS && r->kind != W_STRIP;
}

void wl_draw(const struct wlist *l)
{
	/* the rows end at the hints on every page: the Settings list's next
	 * entry peeks above them (ENTRY_H), its subtitle is not drawn along
	 * the hint row */
	int bottom = l->view_bottom;
	int y = l->view_top - (int)(l->scroll + 0.5f);
	int i;

	gfx_set_clip(0, l->view_top, SCREEN_W, bottom);
	for (i = 0; i < l->n; i++) {
		const struct wrow *r = &l->rows[i];
		int h = row_h(r);

		/* only the theme cards lift (themecards_draw()) */
		if (i == l->focus && r->kind != W_CARDS)
			lift_amount(LIFT_NONE);
		if (y + h > l->view_top && y < bottom)
			draw_row(r, y, i == l->focus);
		y += h;
	}
	if (l->focus < 0)
		lift_amount(LIFT_NONE);
	if (!l->peek)
		draw_scrollbar(l);
	gfx_set_clip(0, 0, SCREEN_W, 480);
}
