// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * mirror - the layout helpers for a right-to-left UI (Arabic, like
 * Android's RTL layout). A page stays designed left to right in screen
 * coordinates and calls these wherever a position, an alignment, an order,
 * an arrow or a D-pad direction depends on the reading direction. In a
 * left-to-right UI every one of them is the identity, so a page calls them
 * always and needs no "if": mirroring a page becomes replacing
 *
 *   gfx_fill(x, y, w, h, c)         by  gfx_fill(rtl_x(x, w), y, w, h, c)
 *   gfx_text(x, top, size, c, s)    by  rtl_text_start(x, top, size, c, s)
 *   gfx_text_right(r, ...)          by  rtl_text_end(r, ...)
 *   icon_draw(ICON_CHEVRON, ...)    by  rtl_icon(ICON_CHEVRON, ..., 1)
 *   k == K_LEFT                     by  rtl_key(k) == K_LEFT
 *
 * The hint line (hints.c) and the text itself (gfx.c: shaping, bidi
 * order) follow the direction by themselves.
 */
#ifndef X7_MIRROR_H
#define X7_MIRROR_H

#include <stdint.h>

/* the UI reads right to left (i18n_rtl()) */
int  rtl_on(void);

/* The x of a box w wide whose left edge is at x in the left-to-right
 * design: on the screen (rtl_x) or within the area left..right (right
 * excluded; rtl_x_in), mirrored when the UI reads right to left. */
int  rtl_x(int x, int w);
int  rtl_x_in(int x, int w, int left, int right);
/* a point's x (a centre, a dot) on the screen, mirrored */
int  rtl_px(int x);
/* the x of n points (x, y pairs: gfx_stroke's, gfx_triangle's) mirrored
 * on the screen */
void rtl_points(float *p, int n);

/* Text at its start side: in the design, its left edge at x; right to
 * left, its right edge at the mirrored x (the text is read from there). */
void rtl_text_start(int x, int top, int size, uint16_t c, const char *s);
/* text at its end side: in the design its right edge at right */
void rtl_text_end(int right, int top, int size, uint16_t c, const char *s);
/* the same within the area left..right instead of the screen */
void rtl_text_start_in(int x, int left, int right, int top, int size,
		       uint16_t c, const char *s);
/* text at its end side within left..right: in the design its right edge
 * at end; right to left its left edge at the mirrored place */
void rtl_text_end_in(int end, int left, int right, int top, int size,
		     uint16_t c, const char *s);

/* An icon at x, y (left edge in the design): mirrored in place; flip: a
 * directional icon (a chevron, an arrow) also turns round */
void rtl_icon(int id, int x, int y, int h, uint16_t c, int flip);

/* the D-pad's left and right as the screen means them: in a mirrored
 * page "left" moves to what the design has on the right; a key that is
 * neither comes back as it is */
int  rtl_key(int k);
/* the same for a row that moves sideways (the carousels): L2 and R2 jump
 * toward their side too (docs/RTL-PLAN.md 1.4), so they swap with Left
 * and Right */
int  rtl_key_side(int k);

/* "‹" (back, next = 0) or "›" (on, next = 1) as text: gfx_text() turns
 * them round in right-to-left text (they are bidi-mirrored brackets), so
 * the text arrow points back or on in the reading direction either way;
 * never swap them by hand */
const char *rtl_arrow(int next);
/* the screen direction of an arrow drawn as a shape (gfx_triangle): -1
 * left, +1 right, for back (next = 0) or on (next = 1) */
int  rtl_dir(int next);

#endif
