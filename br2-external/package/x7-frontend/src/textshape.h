// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * textshape - right-to-left text: Arabic shaping and the bidirectional
 * order of one line, for gfx.c's text drawing. tools/i18n/arabic.py is
 * the same in Python (the tests hold the two together).
 *
 * Shaping: the letters of Modern Standard Arabic (U+0621..U+064A) take
 * their contextual form (Arabic Presentation Forms-B) from their Unicode
 * joining types; lam + alef becomes a lam-alef ligature. Tashkeel and the
 * other marks are transparent for joining and are not drawn; ZWJ, ZWNJ,
 * LRM, RLM and ALM do their work and are not drawn.
 *
 * Bidi: a simplified UAX #9 for one line of UI text (no explicit
 * embeddings or isolates): the paragraph takes its first strong
 * character's direction (else the UI's), weak and neutral types are
 * resolved by their neighbours, a pair of brackets goes the way of what
 * it holds, runs are reversed by level, and brackets turn round inside
 * right-to-left runs.
 */
#ifndef X7_TEXTSHAPE_H
#define X7_TEXTSHAPE_H

#include <stddef.h>
#include <stdint.h>

/* the most characters of one line laid out (a longer text is cut: no
 * line of the screen holds this many) */
#define TS_MAX		640

struct ts_char {
	uint32_t cp;		/* drawn: a presentation form, a mirrored
				   bracket, or the character; 0: nothing */
	uint32_t orig;		/* the character in the text */
	uint16_t src;		/* its byte offset in the text */
	uint8_t len;		/* its UTF-8 length */
	uint8_t level;		/* its bidi embedding level */
};

/* The next code point of a UTF-8 text; *s moves past it. A broken
 * sequence or a control character is '?'. (gfx.c's reader.) */
int ts_utf8_next(const char **s);

/* the first max bytes of the text have right-to-left characters, joiners
 * or direction marks: it needs shaping and the bidi order */
int ts_has_rtl(const char *utf8, size_t max);

/* The text's characters, shaped, in logical order, into c (at most max):
 * their number. */
int ts_shape(const char *utf8, struct ts_char *c, int max);

/* the paragraph's direction for ts_levels(): its first strong
 * character's (else left-to-right, or else right-to-left), or one given */
enum { TS_AUTO_LTR, TS_AUTO_RTL, TS_LTR, TS_RTL };

/* Their levels (c[].level) for one line. The paragraph's level: 0
 * left-to-right, 1 right-to-left. */
int ts_levels(struct ts_char *c, int n, int dir);

/* the direction of a paragraph of this text: 1 right-to-left when its
 * first strong character is (RLM counts), 0 left-to-right; default_rtl
 * when its first TS_MAX characters have none */
int ts_direction(const char *utf8, int default_rtl);

/* the bracket a right-to-left level draws for cp (cp itself if none) */
uint32_t ts_mirror(uint32_t cp);

/* the visual order: order[i] is the logical index of the i-th character
 * from the left; the brackets on odd levels are mirrored in c[].cp */
void ts_reorder(struct ts_char *c, int n, uint16_t *order);

#endif
