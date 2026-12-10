// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * textshape - Arabic shaping and the bidi order of a line, see
 * textshape.h. The tables are those of tools/i18n/arabic.py; the tests
 * check that both give the same glyphs in the same order.
 */
#include <string.h>

#include "textshape.h"

enum { JT_U, JT_R, JT_D, JT_C, JT_T };

/* U+0621..U+064A: the joining type and the forms (isolated, final,
 * initial, medial; 0 none) */
#define AR_FIRST	0x0621
#define AR_LAST		0x064A
static const struct {
	uint8_t jt;
	uint16_t f[4];
} forms[AR_LAST - AR_FIRST + 1] = {
	{ JT_U, { 0xFE80, 0, 0, 0 } },			/* 0621 hamza */
	{ JT_R, { 0xFE81, 0xFE82, 0, 0 } },		/* alef madda */
	{ JT_R, { 0xFE83, 0xFE84, 0, 0 } },		/* alef hamza above */
	{ JT_R, { 0xFE85, 0xFE86, 0, 0 } },		/* waw hamza */
	{ JT_R, { 0xFE87, 0xFE88, 0, 0 } },		/* alef hamza below */
	{ JT_D, { 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C } },	/* yeh hamza */
	{ JT_R, { 0xFE8D, 0xFE8E, 0, 0 } },		/* alef */
	{ JT_D, { 0xFE8F, 0xFE90, 0xFE91, 0xFE92 } },	/* beh */
	{ JT_R, { 0xFE93, 0xFE94, 0, 0 } },		/* teh marbuta */
	{ JT_D, { 0xFE95, 0xFE96, 0xFE97, 0xFE98 } },	/* teh */
	{ JT_D, { 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C } },	/* theh */
	{ JT_D, { 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0 } },	/* jeem */
	{ JT_D, { 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4 } },	/* hah */
	{ JT_D, { 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8 } },	/* khah */
	{ JT_R, { 0xFEA9, 0xFEAA, 0, 0 } },		/* dal */
	{ JT_R, { 0xFEAB, 0xFEAC, 0, 0 } },		/* thal */
	{ JT_R, { 0xFEAD, 0xFEAE, 0, 0 } },		/* reh */
	{ JT_R, { 0xFEAF, 0xFEB0, 0, 0 } },		/* zain */
	{ JT_D, { 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4 } },	/* seen */
	{ JT_D, { 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8 } },	/* sheen */
	{ JT_D, { 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC } },	/* sad */
	{ JT_D, { 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0 } },	/* dad */
	{ JT_D, { 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4 } },	/* tah */
	{ JT_D, { 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8 } },	/* zah */
	{ JT_D, { 0xFEC9, 0xFECA, 0xFECB, 0xFECC } },	/* ain */
	{ JT_D, { 0xFECD, 0xFECE, 0xFECF, 0xFED0 } },	/* ghain */
	{ JT_U, { 0, 0, 0, 0 } },			/* 063B..063F: */
	{ JT_U, { 0, 0, 0, 0 } },			/* no forms here, */
	{ JT_U, { 0, 0, 0, 0 } },			/* drawn as they */
	{ JT_U, { 0, 0, 0, 0 } },			/* are */
	{ JT_U, { 0, 0, 0, 0 } },
	{ JT_C, { 0x0640, 0x0640, 0x0640, 0x0640 } },	/* tatweel */
	{ JT_D, { 0xFED1, 0xFED2, 0xFED3, 0xFED4 } },	/* feh */
	{ JT_D, { 0xFED5, 0xFED6, 0xFED7, 0xFED8 } },	/* qaf */
	{ JT_D, { 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC } },	/* kaf */
	{ JT_D, { 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0 } },	/* lam */
	{ JT_D, { 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4 } },	/* meem */
	{ JT_D, { 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8 } },	/* noon */
	{ JT_D, { 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC } },	/* heh */
	{ JT_R, { 0xFEED, 0xFEEE, 0, 0 } },		/* waw */
	{ JT_D, { 0xFEEF, 0xFEF0, 0xFBE8, 0xFBE9 } },	/* alef maksura */
	{ JT_D, { 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4 } },	/* yeh */
};

#define LAM	0x0644
#define ZWNJ	0x200C
#define ZWJ	0x200D
#define LRM	0x200E
#define RLM	0x200F
#define ALM	0x061C

/* lam + this alef: the ligature (isolated, final); 0 for no alef */
static const uint16_t *lam_alef(uint32_t cp)
{
	static const uint16_t lig[4][2] = {
		{ 0xFEF5, 0xFEF6 }, { 0xFEF7, 0xFEF8 }, { 0xFEF9, 0xFEFA },
		{ 0xFEFB, 0xFEFC },
	};

	switch (cp) {
	case 0x0622: return lig[0];
	case 0x0623: return lig[1];
	case 0x0625: return lig[2];
	case 0x0627: return lig[3];
	}
	return NULL;
}

/* the marks: tashkeel and the Quranic signs (transparent, not drawn) */
static int is_mark(uint32_t cp)
{
	return (cp >= 0x0610 && cp <= 0x061A) ||
	       (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670 ||
	       (cp >= 0x06D6 && cp <= 0x06DC) ||
	       (cp >= 0x06DF && cp <= 0x06E4) ||
	       cp == 0x06E7 || cp == 0x06E8 ||
	       (cp >= 0x06EA && cp <= 0x06ED);
}

static int jtype(uint32_t cp)
{
	if (cp >= AR_FIRST && cp <= AR_LAST)
		return forms[cp - AR_FIRST].jt;
	if (is_mark(cp) || cp == LRM || cp == RLM || cp == ALM)
		return JT_T;
	if (cp == ZWJ)
		return JT_C;
	return JT_U;
}

int ts_utf8_next(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	int cp;

	if (p[0] < 0x80) {
		cp = p[0];
		*s += 1;
	} else if ((p[0] & 0xe0) == 0xc0 && (p[1] & 0xc0) == 0x80) {
		cp = ((p[0] & 0x1f) << 6) | (p[1] & 0x3f);
		*s += 2;
	} else if ((p[0] & 0xf0) == 0xe0 && (p[1] & 0xc0) == 0x80 &&
		   (p[2] & 0xc0) == 0x80) {
		cp = ((p[0] & 0x0f) << 12) | ((p[1] & 0x3f) << 6) |
		     (p[2] & 0x3f);
		*s += 3;
	} else if ((p[0] & 0xf8) == 0xf0 && (p[1] & 0xc0) == 0x80 &&
		   (p[2] & 0xc0) == 0x80 && (p[3] & 0xc0) == 0x80) {
		cp = ((p[0] & 0x07) << 18) | ((p[1] & 0x3f) << 12) |
		     ((p[2] & 0x3f) << 6) | (p[3] & 0x3f);
		*s += 4;
	} else {
		cp = '?';
		*s += 1;
	}
	if (cp < 32)
		cp = '?';
	return cp;
}

int ts_has_rtl(const char *utf8, size_t max)
{
	const unsigned char *p = (const unsigned char *)utf8;
	size_t i;

	/* By the lead bytes, no decoding: U+0580..U+08FF is D6..DF and
	 * E0 A0..A3 (the bit of Armenian in it only costs the slower path,
	 * the result is the same); the presentation forms (U+FB1D..U+FEFF)
	 * EF AC..BB; ZWNJ, ZWJ, LRM, RLM (E2 80 8C..8F) and ALM (D8 9C, in
	 * the first range). A NUL stops each test before it reads past it. */
	for (i = 0; *p && i < max; p++, i++) {
		if (*p < 0xD6)
			continue;
		if (*p <= 0xDF)
			return 1;
		if (p[0] == 0xE0 && p[1] >= 0xA0 && p[1] <= 0xA3)
			return 1;
		if (p[0] == 0xEF && p[1] >= 0xAC && p[1] <= 0xBB)
			return 1;
		if (p[0] == 0xE2 && p[1] == 0x80 && p[2] >= 0x8C &&
		    p[2] <= 0x8F)
			return 1;
	}
	return 0;
}

int ts_shape(const char *utf8, struct ts_char *c, int max)
{
	const char *s = utf8;
	int n = 0, i;

	while (*s && n < max) {
		const char *at = s;

		c[n].orig = (uint32_t)ts_utf8_next(&s);
		c[n].cp = c[n].orig;
		c[n].src = (uint16_t)(at - utf8 > 0xFFFF ? 0xFFFF : at - utf8);
		c[n].len = (uint8_t)(s - at);
		c[n].level = 0;
		n++;
	}
	for (i = 0; i < n; i++) {
		uint32_t cp = c[i].orig;
		int jt = jtype(cp), p, q, jp, jn, f;
		const uint16_t *lig;

		if (jt == JT_T || cp == ZWJ || cp == ZWNJ) {
			c[i].cp = 0;
			continue;
		}
		if (cp < AR_FIRST || cp > AR_LAST || c[i].cp == 0)
			continue;	/* not a letter here, or a lam-alef's alef */
		for (p = i - 1; p >= 0 && jtype(c[p].orig) == JT_T; p--)
			;
		for (q = i + 1; q < n && jtype(c[q].orig) == JT_T; q++)
			;
		jp = (jt == JT_D || jt == JT_R || jt == JT_C) && p >= 0 &&
		     (jtype(c[p].orig) == JT_D || jtype(c[p].orig) == JT_C);
		jn = (jt == JT_D || jt == JT_C) && q < n &&
		     (jtype(c[q].orig) == JT_D || jtype(c[q].orig) == JT_R ||
		      jtype(c[q].orig) == JT_C);
		if (cp == LAM && q < n && (lig = lam_alef(c[q].orig)) != NULL) {
			c[i].cp = lig[jp ? 1 : 0];
			c[q].cp = 0;	/* the alef is in the ligature */
			continue;
		}
		f = jp && jn ? 3 : jp ? 1 : jn ? 2 : 0;
		c[i].cp = forms[cp - AR_FIRST].f[f] ?
			  forms[cp - AR_FIRST].f[f] : forms[cp - AR_FIRST].f[0];
		if (!c[i].cp)
			c[i].cp = cp;	/* 063B..063F: as it is */
	}
	return n;
}

/* ------------------------------------------------------------------ bidi */

enum { B_L, B_R, B_AL, B_EN, B_AN, B_ES, B_ET, B_CS, B_WS, B_ON, B_NSM,
       B_BN };

static int bidi_class(uint32_t cp)
{
	if ((cp >= '0' && cp <= '9') || cp == 0xB2 || cp == 0xB3 ||
	    cp == 0xB9 || (cp >= 0x06F0 && cp <= 0x06F9))
		return B_EN;
	if ((cp >= 0x0660 && cp <= 0x0669) || cp == 0x066B || cp == 0x066C ||
	    (cp >= 0x0600 && cp <= 0x0605))
		return B_AN;
	if (cp == '+' || cp == '-')
		return B_ES;
	if (cp == '#' || cp == '$' || cp == '%' || (cp >= 0xA2 && cp <= 0xA5) ||
	    cp == 0xB0 || cp == 0xB1 || cp == 0x066A || cp == 0x2030 ||
	    cp == 0x2031 || (cp >= 0x20A0 && cp <= 0x20CF))
		return B_ET;
	if (cp == ',' || cp == '.' || cp == '/' || cp == ':' || cp == 0xA0 ||
	    cp == 0x060C || cp == 0x202F)
		return B_CS;
	if (cp == ' ' || (cp >= 0x2000 && cp <= 0x200A))
		return B_WS;
	if (cp == LRM)
		return B_L;
	if (cp == RLM)
		return B_R;
	if (cp == ALM)
		return B_AL;
	if (is_mark(cp))
		return B_NSM;
	if (cp == ZWJ || cp == ZWNJ)
		return B_BN;
	if ((cp >= 0x0590 && cp <= 0x05FF) || (cp >= 0x07C0 && cp <= 0x085F) ||
	    (cp >= 0xFB1D && cp <= 0xFB4F))
		return B_R;
	if ((cp >= 0x0600 && cp <= 0x07BF) || (cp >= 0x0860 && cp <= 0x08FF) ||
	    (cp >= 0xFB50 && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF))
		return B_AL;
	if (cp < 0x80)
		return (cp | 0x20) >= 'a' && (cp | 0x20) <= 'z' ? B_L : B_ON;
	if ((cp >= 0xA1 && cp <= 0xBF) || cp == 0xD7 || cp == 0xF7 ||
	    (cp >= 0x2010 && cp <= 0x2027) || (cp >= 0x2032 && cp <= 0x205E) ||
	    (cp >= 0x2190 && cp <= 0x2BFF))
		return B_ON;
	return B_L;
}

/* the closing bracket of an opening one (BD16's pairs), else 0 */
static uint32_t closing(uint32_t cp)
{
	return cp == '(' ? ')' : cp == '[' ? ']' : cp == '{' ? '}' : 0;
}

/* a resolved type as N0 sees it: numbers go right to left; -1 neutral */
static int strong_of(int type)
{
	return type == B_L ? B_L :
	       type == B_R || type == B_EN || type == B_AN ? B_R : -1;
}

/* N0: a bracket pair takes the paragraph's direction (e) when its inside
 * has a strong character of it, else the inside's when the text before
 * the opening bracket goes that way too. "(مرحبا) end" in an English
 * line stays one Arabic piece with its brackets. At most 63 brackets open
 * at once; past that the rest of the line has no pairs. */
static void brackets(const struct ts_char *c, uint8_t *t, int n, int e)
{
	uint16_t open[63], po[TS_MAX / 2], pc[TS_MAX / 2];
	int sp = 0, np = 0, i, j, k;

	for (i = 0; i < n; i++) {
		if (t[i] != B_ON)
			continue;
		if (closing(c[i].orig)) {
			if (sp == 63)
				break;
			open[sp++] = i;
			continue;
		}
		for (k = sp - 1; k >= 0; k--)
			if (closing(c[open[k]].orig) == c[i].orig) {
				/* in the opening bracket's order */
				for (j = np; j > 0 && po[j - 1] > open[k]; j--) {
					po[j] = po[j - 1];
					pc[j] = pc[j - 1];
				}
				po[j] = open[k];
				pc[j] = i;
				np++;
				sp = k;
				break;
			}
	}
	for (j = 0; j < np; j++) {
		int has_e = 0, has_o = 0, before = e, d;

		for (k = po[j] + 1; k < pc[j]; k++) {
			int s = strong_of(t[k]);

			has_e |= s == e;
			has_o |= s >= 0 && s != e;
		}
		if (!has_e && !has_o)
			continue;
		for (k = po[j] - 1; k >= 0; k--)
			if (strong_of(t[k]) >= 0) {
				before = strong_of(t[k]);
				break;
			}
		d = has_e ? e : before;
		t[po[j]] = t[pc[j]] = (uint8_t)d;
	}
}

int ts_levels(struct ts_char *c, int n, int dir)
{
	uint8_t t[TS_MAX], cls[TS_MAX];
	int para = dir == TS_LTR ? 0 : dir == TS_RTL ? 1 : -1;
	int sos, last, i, j, k;

	if (n > TS_MAX)
		n = TS_MAX;
	for (i = 0; i < n; i++) {
		cls[i] = (uint8_t)bidi_class(c[i].orig);
		if (para < 0 && (cls[i] == B_L || cls[i] == B_R ||
				 cls[i] == B_AL))
			para = cls[i] == B_L ? 0 : 1;
	}
	if (para < 0)
		para = dir == TS_AUTO_RTL ? 1 : 0;
	sos = para ? B_R : B_L;
	/* W1 (and BN, as if not there): the type before */
	for (i = 0; i < n; i++)
		t[i] = cls[i] == B_NSM || cls[i] == B_BN ?
		       (i ? t[i - 1] : (uint8_t)sos) : cls[i];
	/* W2: European digits after Arabic letters are Arabic numbers */
	for (i = 0, last = sos; i < n; i++)
		if (t[i] == B_L || t[i] == B_R || t[i] == B_AL)
			last = t[i];
		else if (t[i] == B_EN && last == B_AL)
			t[i] = B_AN;
	/* W3 */
	for (i = 0; i < n; i++)
		if (t[i] == B_AL)
			t[i] = B_R;
	/* W4: one separator between two numbers of a kind */
	for (i = 1; i < n - 1; i++)
		if (t[i] == B_ES && t[i - 1] == B_EN && t[i + 1] == B_EN)
			t[i] = B_EN;
		else if (t[i] == B_CS && t[i - 1] == t[i + 1] &&
			 (t[i - 1] == B_EN || t[i - 1] == B_AN))
			t[i] = t[i - 1];
	/* W5: terminators next to European digits */
	for (i = 0; i < n; ) {
		if (t[i] != B_ET) {
			i++;
			continue;
		}
		for (j = i; j < n && t[j] == B_ET; j++)
			;
		if ((i > 0 && t[i - 1] == B_EN) || (j < n && t[j] == B_EN))
			for (k = i; k < j; k++)
				t[k] = B_EN;
		i = j;
	}
	/* W6 */
	for (i = 0; i < n; i++)
		if (t[i] == B_ES || t[i] == B_ET || t[i] == B_CS)
			t[i] = B_ON;
	/* W7: European digits after left-to-right text are left-to-right */
	for (i = 0, last = sos; i < n; i++)
		if (t[i] == B_L || t[i] == B_R)
			last = t[i];
		else if (t[i] == B_EN && last == B_L)
			t[i] = B_L;
	brackets(c, t, n, sos);
	/* N1, N2: neutrals take their neighbours' direction when both
	 * agree (numbers count as right-to-left), else the paragraph's */
	for (i = 0; i < n; ) {
		int before, after, d;

		if (t[i] != B_ON && t[i] != B_WS) {
			i++;
			continue;
		}
		for (j = i; j < n && (t[j] == B_ON || t[j] == B_WS); j++)
			;
		before = i == 0 ? sos : t[i - 1] == B_L ? B_L : B_R;
		after = j == n ? sos : t[j] == B_L ? B_L : B_R;
		d = before == after ? before : sos;
		for (k = i; k < j; k++)
			t[k] = (uint8_t)d;
		i = j;
	}
	/* I1, I2 */
	for (i = 0; i < n; i++)
		if (para == 0)
			c[i].level = t[i] == B_L ? 0 : t[i] == B_R ? 1 : 2;
		else
			c[i].level = t[i] == B_R ? 1 : 2;
	/* L1: the spaces at the line's end take the paragraph's level */
	for (k = n; k > 0 && (cls[k - 1] == B_WS || cls[k - 1] == B_BN ||
			      cls[k - 1] == B_NSM); k--)
		;
	for (i = k; i < n; i++)
		c[i].level = (uint8_t)para;
	return para;
}

int ts_direction(const char *utf8, int default_rtl)
{
	const char *s = utf8;
	int i;

	/* the characters a line's layout looks at, no more: a long text
	 * with no letter is not read to its end for every line */
	for (i = 0; *s && i < TS_MAX; i++) {
		int b = bidi_class((uint32_t)ts_utf8_next(&s));

		if (b == B_L)
			return 0;
		if (b == B_R || b == B_AL)
			return 1;
	}
	return default_rtl != 0;
}

uint32_t ts_mirror(uint32_t cp)
{
	static const uint32_t pairs[][2] = {
		{ '(', ')' }, { ')', '(' }, { '<', '>' }, { '>', '<' },
		{ '[', ']' }, { ']', '[' }, { '{', '}' }, { '}', '{' },
		{ 0xAB, 0xBB }, { 0xBB, 0xAB }, { 0x2039, 0x203A },
		{ 0x203A, 0x2039 },
	};
	size_t i;

	for (i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++)
		if (pairs[i][0] == cp)
			return pairs[i][1];
	return cp;
}

void ts_reorder(struct ts_char *c, int n, uint16_t *order)
{
	int top = 0, low = 255, level, i, j, a, b, tmp;

	for (i = 0; i < n; i++) {
		order[i] = i;
		if (c[i].level > top)
			top = c[i].level;
		if ((c[i].level & 1) && c[i].level < low)
			low = c[i].level;
		if ((c[i].level & 1) && c[i].cp)
			c[i].cp = ts_mirror(c[i].cp);
	}
	/* L2: from the highest level down to the lowest odd one, every run
	 * at that level or above turns round */
	for (level = top; level >= low; level--)
		for (i = 0; i < n; ) {
			if (c[order[i]].level < level) {
				i++;
				continue;
			}
			for (j = i; j < n && c[order[j]].level >= level; j++)
				;
			for (a = i, b = j - 1; a < b; a++, b--) {
				tmp = order[a];
				order[a] = order[b];
				order[b] = tmp;
			}
			i = j;
		}
}
