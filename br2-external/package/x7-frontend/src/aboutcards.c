// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * aboutcards - the banner and the Device facts cards at the top of
 * Settings > About handheld, see aboutcards.h.
 *
 * The banner is the owner's mockup (About handheld.png): a black field, the
 * X7 mark and its tagline, and at the far end a slanted band with the R36S
 * on it, leaning with the band, a face on its screen. The mark is the boot
 * picture's (board/r36sx/mklogo.py: X_BARS and SEVEN, the same polygons
 * and colours); the R36S is the project's own model in the user's handheld
 * colour (handheld.c), its face the Easter egg's smile (egg.c), the band
 * that colourway's tone (handheld_band()). Every picture is made once and
 * kept: the art side as one 180 x 150 picture for the colourway, the theme
 * and the reading direction it was made for, the mark as two coverage
 * masks.
 *
 * Right to left (docs/RTL-PLAN.md 1.2, 1.3) the row of cards starts at the
 * right and Left and Right are the screen's (wlist.c); the banner swaps its
 * sides: the lockup (the mark, then its tagline: a logo, left to right
 * whatever the language) at the start, the art at the end. The 3D model is
 * never flipped: it leans the other way with the mirrored band.
 */
/* rtl: mirrored */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aboutcards.h"
#include "app.h"
#include "batpage.h"
#include "dialog.h"
#include "ease.h"
#include "egg.h"
#include "games.h"
#include "gfx.h"
#include "handheld.h"
#include "i18n.h"
#include "icons.h"
#include "mempage.h"
#include "mirror.h"
#include "page.h"
#include "setpages.h"
#include "sysinfo.h"
#include "theme.h"
#include "ui.h"

/* ------------------------------------------------------------- layout */

#define BAN_X		20	/* the Settings pages' margin */
#define BAN_W		600
#define BAN_H		150
#define BAN_Y		4	/* under the breadcrumb, as the mockup has it */
#define BAN_R		10	/* the corner radius every card and panel has */
#define ART_W		180	/* the art side: from the banner's end */
#define SLANT		40	/* the band's edge leans this far (15 deg) over
				   the banner's height */
#define EDGE0		9	/* its foot, from the art's start */

#define CARD_W		150	/* the mockup's */
#define CARD_H		128
#define CARD_GAP	10
#define CARD_PAD	10	/* round the icon and the texts */
#define CARD_IN		(CARD_W - 2 * CARD_PAD)
#define MARGIN		20

/* U+200E: keeps a technical value (a size, a resolution) one run, left to
 * right, in a right-to-left line (the bidi rules would turn 640x480 round) */
#define LRM		"\xE2\x80\x8E"

#define C_BANNER	RGB(0, 0, 0)	/* a brand banner: black in both themes */
#define C_MARK_X	RGB(0xF0, 0xF0, 0xF4)	/* the boot picture's */
#define C_MARK_7	RGB(0xB3, 0xAC, 0xFF)
#define C_TAGLINE	RGB(0xF0, 0xF0, 0xF4)

/* ---------------------------------------------------------- the X7 mark */

/* The boot picture's shapes (board/r36sx/mklogo.py X_BARS, SEVEN, MARK_W:
 * 100 units high, y up; tests/frontend/about_check.py holds these to it) */
static const float X_BARS[2][4][2] = {
	{ { 0, 0 }, { 24, 0 }, { 76, 100 }, { 52, 100 } },
	{ { 52, 0 }, { 76, 0 }, { 24, 100 }, { 0, 100 } },
};
static const float SEVEN[6][2] = {
	{ 90, 100 }, { 166, 100 }, { 114, 0 }, { 90, 0 }, { 131.6f, 80 },
	{ 90, 80 },
};
#define MARK_H		78			/* px: as the mockup's */
#define MARK_S		(MARK_H / 100.0f)
#define MARK_PW		131			/* ceil(166 * MARK_S) + 1 */
#define MARK_PH		(MARK_H + 1)
#define MARK_GAP	14			/* the mark, then the tagline */

static uint8_t mask_x[MARK_PW * MARK_PH], mask_7[MARK_PW * MARK_PH];
static int mask_done;

static int in_poly(const float (*p)[2], int n, float u, float v)
{
	int i, j, in = 0;

	for (i = 0, j = n - 1; i < n; j = i++)
		if ((p[i][1] > v) != (p[j][1] > v) &&
		    u < p[i][0] + (v - p[i][1]) * (p[j][0] - p[i][0]) /
			(p[j][1] - p[i][1]))
			in = !in;
	return in;
}

/* the two masks, 3 x 3 samples a pixel (the union of a letter's polygons) */
static void marks_make(void)
{
	int x, y, i, j, k;

	if (mask_done)
		return;
	mask_done = 1;
	for (y = 0; y < MARK_PH; y++)
		for (x = 0; x < MARK_PW; x++) {
			int hx = 0, h7 = 0;

			for (j = 0; j < 3; j++)
				for (i = 0; i < 3; i++) {
					float u = ((float)x + ((float)i + 0.5f) / 3) /
						  MARK_S;
					float v = 100.0f - ((float)y +
							    ((float)j + 0.5f) / 3) / MARK_S;

					for (k = 0; k < 2; k++)
						if (in_poly(X_BARS[k], 4, u, v)) {
							hx++;
							break;
						}
					if (in_poly(SEVEN, 6, u, v))
						h7++;
				}
			mask_x[y * MARK_PW + x] = (uint8_t)(hx * 255 / 9);
			mask_7[y * MARK_PW + x] = (uint8_t)(h7 * 255 / 9);
		}
}

/* ------------------------------------------------------------ the art */

static void rgb_of(uint16_t c, int *r, int *g, int *b)
{
	*r = ((c >> 11) & 31) * 255 / 31;
	*g = ((c >> 5) & 63) * 255 / 63;
	*b = (c & 31) * 255 / 31;
}

/* a over b, a's share t in 0..256 */
static uint16_t mix(uint16_t a, uint16_t b, int t)
{
	int ar, ag, ab, br, bg, bb;

	rgb_of(a, &ar, &ag, &ab);
	rgb_of(b, &br, &bg, &bb);
	return RGB((ar * t + br * (256 - t)) / 256,
		   (ag * t + bg * (256 - t)) / 256,
		   (ab * t + bb * (256 - t)) / 256);
}

struct art_ctx {
	int rtl;
	uint16_t band;
};

/* the field and the slanted band on the model's canvas, before the model:
 * the band's edge leans right going up (left, mirrored) */
static void art_paint(uint16_t (*cv)[320], int x0, int y0, int w, int h,
		      void *ctx)
{
	const struct art_ctx *a = ctx;
	int x, y;

	for (y = 0; y < h; y++) {
		float e = (float)EDGE0 + (float)SLANT *
			  (1.0f - (float)y / (float)BAN_H);

		for (x = 0; x < w; x++) {
			/* how much of pixel x the band covers */
			float cov = a->rtl ? ((float)w - e) - (float)x :
					     (float)(x + 1) - e;

			if (cov > 1.0f)
				cov = 1.0f;
			cv[y0 + y][x0 + x] = cov <= 0 ? C_BANNER :
				cov >= 1.0f ? a->band :
				mix(a->band, C_BANNER, (int)(cov * 256));
		}
	}
}

/* the banner's two outer corners on the art side, rounded in the page's
 * colour (the field's other corners are gfx_round_rect's) */
static void art_corners(uint16_t *px, int w, int h, int rtl, uint16_t page)
{
	int k, x, y;

	for (k = 0; k < 4; k++) {
		int right = !(k & 1), bottom = k >> 1;
		/* the corners on the art's outer side only */
		int cx0 = right ? w - BAN_R : 0, cy0 = bottom ? h - BAN_R : 0;

		if (rtl ? right : !right)
			continue;
		for (y = cy0; y < cy0 + BAN_R; y++)
			for (x = cx0; x < cx0 + BAN_R; x++) {
				float dx = (float)x + 0.5f - (float)(right ?
					   w - BAN_R : BAN_R);
				float dy = (float)y + 0.5f - (float)(bottom ?
					   h - BAN_R : BAN_R);
				int in_x = right ? dx > 0 : dx < 0;
				int in_y = bottom ? dy > 0 : dy < 0;
				float cov;

				if (!in_x || !in_y)
					continue;
				/* coverage as gfx_round_rect's rule: inside
				 * for dist < r + 0.5 */
				cov = (float)BAN_R + 0.5f -
				      sqrtf(dx * dx + dy * dy);
				if (cov >= 1.0f)
					continue;
				if (cov < 0)
					cov = 0;
				px[y * w + x] = mix(px[y * w + x], page,
						    (int)(cov * 256));
			}
	}
}

static struct {
	uint16_t *px;		/* ART_W x BAN_H */
	int shell, key, rtl;
} art = { NULL, -1, -1, -1 };

/* the art side's picture for this colourway, theme and direction, made
 * only when one of them is not the one kept; NULL when it cannot be made
 * (no model, no memory: the banner is then its field alone) */
static const uint16_t *art_get(void)
{
	int shell = handheld_current(), key = theme_key(), rtl = rtl_on();
	struct art_ctx ctx;
	struct handheld_scene sc;
	uint16_t *face;
	int bad;

	if (art.px && art.shell == shell && art.key == key && art.rtl == rtl)
		return art.px;
	if (!art.px)
		art.px = malloc((size_t)ART_W * BAN_H * sizeof(uint16_t));
	art.shell = -1;
	if (!art.px)
		return NULL;
	face = malloc((size_t)EGG_FACE_W * EGG_FACE_H * sizeof(*face));
	if (face && egg_face_picture(face, EGG_FACE_W, EGG_FACE_H)) {
		free(face);
		face = NULL;
	}
	ctx.rtl = rtl;
	ctx.band = handheld_band(shell);
	memset(&sc, 0, sizeof(sc));
	sc.paint = art_paint;
	sc.ctx = &ctx;
	sc.fit_w = 165;
	sc.fit_h = 210;
	/* the device stands up from the banner's foot, cut by it, as in the
	 * mockup; it leans with the band (the lean's sign is the screen's) */
	sc.cx = rtl ? ART_W - 90 : 90;
	sc.cy = 112;
	sc.tilt = rtl ? 15.0f : -15.0f;
	sc.tex = face;
	sc.tw = EGG_FACE_W;
	sc.th = EGG_FACE_H;
	bad = handheld_render_scene(shell, art.px, ART_W, BAN_H, C_BG, &sc);
	free(face);
	if (bad)
		return NULL;
	art_corners(art.px, ART_W, BAN_H, rtl, C_BG);
	art.shell = shell;
	art.key = key;
	art.rtl = rtl;
	return art.px;
}

/* the picture at x, y within the clip */
static void blit(const uint16_t *px, int x, int y, int w, int h)
{
	int c0, r0, c1, r1, a, b, r;

	gfx_get_clip(&c0, &r0, &c1, &r1);
	a = x > c0 ? x : c0;
	b = x + w < c1 ? x + w : c1;
	for (r = 0; r < h && b > a; r++) {
		if (y + r < r0 || y + r >= r1)
			continue;
		/* rtl: placed - the 3D picture lies where its caller put it */
		memcpy(&gfx_hi[y + r][a], &px[r * w + (a - x)],
		       (size_t)(b - a) * sizeof(*px));
	}
}

/* --------------------------------------------------------- the banner */

void aboutcards_hero(const struct wrow *r, int y, int sel)
{
	/* the lockup: the mark and its tagline, a logo: its order stays
	 * whatever the direction; the group sits at the start side */
	/* i18n: no - the brand line, English in every language */
	const char *tag = "intelligent game OS";
	int by = y + BAN_Y, tw = gfx_text_width(24, tag);
	int gw = MARK_PW + MARK_GAP + tw, gx, ax;
	const uint16_t *pic;

	(void)r;
	(void)sel;
	gfx_round_rect(BAN_X, by, BAN_W, BAN_H, BAN_R, C_BANNER);
	pic = art_get();
	ax = rtl_x(BAN_X + BAN_W - ART_W, ART_W);
	if (pic)
		blit(pic, ax, by, ART_W, BAN_H);
	marks_make();
	gx = rtl_x(BAN_X + 36, gw);
	gfx_mask(gx, by + 30, MARK_PW, MARK_PH, C_MARK_X, mask_x);
	gfx_mask(gx, by + 30, MARK_PW, MARK_PH, C_MARK_7, mask_7);
	/* the tagline follows the mark on its right, in the group gx placed */
	/* rtl: same - the lockup keeps its order whatever the direction */
	gfx_text(gx + MARK_PW + MARK_GAP, by + 74, 24, C_TAGLINE, tag);
}

/* ----------------------------------------------------------- the facts */

static struct {
	char value[64], small[64];
} fc[FACT_N];

/* the processor's clock, from the kernel's command line: nzclk= is the
 * limit the boot gives it in MHz (docs/HARDWARE.md); 0 when it is not
 * there */
static int cpu_mhz(void)
{
	char p[600], line[1024];
	const char *s;
	FILE *f;
	int mhz = 0;

	path_of(p, sizeof(p), "/proc/cmdline");
	f = fopen(p, "r");
	if (!f)
		return 0;
	if (fgets(line, sizeof(line), f)) {
		s = strstr(line, "nzclk=");
		while (s && s != line && s[-1] != ' ')
			s = strstr(s + 1, "nzclk=");
		if (s)
			mhz = atoi(s + 6);
	}
	fclose(f);
	return mhz >= 50 && mhz <= 5000 ? mhz : 0;
}

#define BATTERY_MAH	3500	/* what the battery is sold as: the console
				   cannot measure it, so this is the spec */
#define PANEL_PX_W	640	/* the panel's pixels (fb.c's picture) */
#define PANEL_PX_H	480

static void size_pair(char *dst, size_t n, unsigned long long used,
		      unsigned long long total)
{
	char a[16], b[16], ua[16], ub[16];
	const char *u1, *u2;

	sysinfo_size_split(a, sizeof(a), &u1, used);
	snprintf(ua, sizeof(ua), "%s", u1);
	sysinfo_size_split(b, sizeof(b), &u2, total);
	snprintf(ub, sizeof(ub), "%s", u2);
	if (!strcmp(ua, ub))
		snprintf(dst, n, "%s/%s %s", a, b, ub);	/* "12.3/59.6 GB" */
	else
		snprintf(dst, n, "%s %s/%s %s", a, ua, b, ub);
}

void aboutcards_fill(void)
{
	unsigned long long total, avail;
	struct sys_battery bat;
	char a[32];
	int mhz = cpu_mhz();

	/* rtl: same - technical names, as printed on the chip */
	/* i18n: no */
	snprintf(fc[FACT_CPU].value, sizeof(fc[0].value), LRM "1\xC3\x97 MIPS 74Kc");
	if (mhz)
		snprintf(fc[FACT_CPU].small, sizeof(fc[0].small),
			 T("%d MHz"), mhz);
	else
		snprintf(fc[FACT_CPU].small, sizeof(fc[0].small), "%s",
			 T("Not available"));

	if (!sysinfo_ram(&avail, &total)) {
		sysinfo_size(fc[FACT_MEMORY].value, sizeof(fc[0].value), total);
		sysinfo_size(a, sizeof(a), avail);
		snprintf(fc[FACT_MEMORY].small, sizeof(fc[0].small),
			 T("%s free"), a);
	} else {
		snprintf(fc[FACT_MEMORY].value, sizeof(fc[0].value), "%s",
			 T("Not available"));
		fc[FACT_MEMORY].small[0] = 0;
	}

	if (!sysinfo_data(&total, &avail)) {
		if (avail > total)
			avail = total;
		size_pair(fc[FACT_STORAGE].value, sizeof(fc[0].value),
			  total - avail, total);
	} else {
		snprintf(fc[FACT_STORAGE].value, sizeof(fc[0].value), "%s",
			 T("Not available"));
	}
	snprintf(fc[FACT_STORAGE].small, sizeof(fc[0].small), "%s",
		 T("TF card"));

	/* the panel's size and pixels, not text */
	snprintf(fc[FACT_DISPLAY].value, sizeof(fc[0].value),
		 /* i18n: no */
		 LRM "3.5\"" LRM " %d" LRM "\xC3\x97" LRM "%d", PANEL_PX_W, PANEL_PX_H);
	snprintf(fc[FACT_DISPLAY].small, sizeof(fc[0].small), "%s",
		 T("size, resolution"));

	snprintf(fc[FACT_BATTERY].value, sizeof(fc[0].value), T("%d mAh"),
		 BATTERY_MAH);
	sysinfo_battery(&bat);
	if (bat.pct >= 0)
		snprintf(fc[FACT_BATTERY].small, sizeof(fc[0].small),
			 T("%d%% now"), bat.pct);
	else
		snprintf(fc[FACT_BATTERY].small, sizeof(fc[0].small), "%s",
			 T("Not available"));
#ifdef X7_HEADLESS
	{
		static char last[FACT_N * 130];
		char now[sizeof(last)];
		int i, o = 0;

		for (i = 0; i < FACT_N; i++)
			o += snprintf(now + o, sizeof(now) - (size_t)o,
				      "[%s | %s]", fc[i].value, fc[i].small);
		if (strcmp(now, last)) {
			snprintf(last, sizeof(last), "%s", now);
			fprintf(stderr, "x7fe: facts cards %s\n", now);
		}
	}
#endif
}

/* ------------------------------------------------------ the cards' row */

static const int fact_icon[FACT_N] = { ICON_FACT_CPU, ICON_FACT_RAM,
				       ICON_FACT_SD, ICON_FACT_SCREEN,
				       ICON_FACT_BATTERY };

static const char *fact_title(int i)
{
	switch (i) {
	case FACT_CPU:
		return T("CPU");
	case FACT_MEMORY:
		return T("Memory");
	case FACT_STORAGE:
		return T("Storage");
	case FACT_DISPLAY:
		return T("Display");
	}
	return T("Battery");
}

static float off;		/* the row's scroll, px */
static struct glide glide;

/* where the row rests with card pos whole inside the margins: it moves
 * only when the card would leave them (the neighbours peek in the rest) */
static float rest_at(int pos)
{
	int left = pos * (CARD_W + CARD_GAP), right = left + CARD_W;
	int view = 640 - 2 * MARGIN, total = FACT_N * CARD_W +
					     (FACT_N - 1) * CARD_GAP;
	float t = off;

	if ((float)left < t)
		t = (float)left;
	if ((float)right > t + (float)view)
		t = (float)(right - view);
	if (t > (float)(total - view))
		t = (float)(total - view);
	if (t < 0)
		t = 0;
	return t;
}

int aboutcards_anim(int pos, double dt)
{
	return glide_step(&glide, &off, rest_at(pos), dt, EASE_SCROLL);
}

static void put(int x, int y, int size, uint16_t c, const char *s)
{
	char b[96];

	gfx_text_fit(b, sizeof(b), size, CARD_IN, s);
	rtl_text_start(x, y, size, c, b);
}

static void card(int i, int x, int y, int sel)
{
	uint16_t ink = sel ? C_ACCENT : C_INK, ink2 = sel ? C_ACCENT : C_INK2;
	int vs = gfx_text_width(20, fc[i].value) <= CARD_IN ? 20 : 16;

	if (sel)
		gfx_round_rect(rtl_x(x, CARD_W), y, CARD_W, CARD_H, BAN_R,
			       C_SEL);
	rtl_icon(fact_icon[i], x + CARD_PAD, y + CARD_PAD, 46, ink, 0);
	put(x + CARD_PAD, y + 60, 16, ink, fact_title(i));
	put(x + CARD_PAD, y + 80, vs, ink, fc[i].value);
	put(x + CARD_PAD, y + 105, 15, ink2, fc[i].small);
}

void aboutcards_strip(const struct wrow *r, int y, int sel)
{
	int i, shift = (int)(off + 0.5f);

	for (i = 0; i < FACT_N; i++) {
		int x = MARGIN + i * (CARD_W + CARD_GAP) - shift;

		if (x + CARD_W <= 0 || x >= 640)
			continue;
		card(i, x, y, sel && i == r->pos);
	}
}

/* ----------------------------------------------------- the details page */

/* CPU and Display open G3's Android dialog (dialog.h): the card's name as
 * its title, a line "name: value" for each fact, and OK */

static int fact_which;
static struct dlg fact_dlg;
static char fact_msg[400];

struct fact_row {
	const char *key;
	char val[48];
};

static int fact_rows(struct fact_row *r)
{
	int mhz;

	if (fact_which == FACT_CPU) {
		mhz = cpu_mhz();
		r[0].key = T("Model");
		/* i18n: no */
		snprintf(r[0].val, sizeof(r[0].val), "MIPS 74Kc");
		r[1].key = T("Cores");
		snprintf(r[1].val, sizeof(r[1].val), "1");
		r[2].key = T("Clock speed");
		if (mhz)
			snprintf(r[2].val, sizeof(r[2].val), T("%d MHz"), mhz);
		else
			snprintf(r[2].val, sizeof(r[2].val), "%s",
				 T("Not available"));
		r[3].key = T("Architecture");
		/* i18n: no */
		snprintf(r[3].val, sizeof(r[3].val), "MIPS32r2 + FPU");
		return 4;
	}
	r[0].key = T("Size");
	/* i18n: no */
	snprintf(r[0].val, sizeof(r[0].val), "3.5\"");
	r[1].key = T("Resolution");
	snprintf(r[1].val, sizeof(r[1].val), LRM "%d" LRM "\xC3\x97" LRM "%d", PANEL_PX_W,
		 PANEL_PX_H);
	r[2].key = T("Color depth");
	snprintf(r[2].val, sizeof(r[2].val), T("%d-bit"), 16);
	return 3;
}

static void fact_draw(struct page *p)
{
	(void)p;
	dlg_draw(&fact_dlg);
}

static int fact_key(struct page *p, int k)
{
	(void)p;
	switch (dlg_key(&fact_dlg, k)) {
	case DLG_CANCEL:
		return 0;	/* B closes the page, like OK */
	case DLG_PRESS:
		nav_pop();
		return 1;
	}
	return 1;
}

static int fact_hints(struct page *p, const char *const **letters,
		      const char *const **labels)
{
	(void)p;
	return dlg_hints(&fact_dlg, letters, labels);
}

static const struct page_def pd_fact = {
	.name = N_("CPU"),
	.key = fact_key,
	.draw = fact_draw,
	.hints = fact_hints,
	.anim = nav_dialog_anim,
	.flags = PF_DIALOG,
};

/* a line of the card's message: each fact on its own line, the text cut
 * (never the size) when the card is fuller than the message */
static void fact_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void fact_line(const char *fmt, ...)
{
	size_t o = strlen(fact_msg);
	va_list ap;

	if (o && o + 1 < sizeof(fact_msg))
		fact_msg[o++] = '\n';
	va_start(ap, fmt);
	vsnprintf(fact_msg + o, sizeof(fact_msg) - o, fmt, ap);
	va_end(ap);
}

/* the dialog for the card: made when it opens (the language does not
 * change under it, nor the clock) */
static void fact_make(int i)
{
	struct fact_row r[4];
	int n, j;

	fact_which = i;
	n = fact_rows(r);
	fact_msg[0] = 0;
	for (j = 0; j < n; j++)
		fact_line("%s: %s", r[j].key, r[j].val);
	dlg_begin(&fact_dlg, fact_title(i), fact_msg, 0);
	dlg_button(&fact_dlg, T("OK"));
	dlg_default_focus(&fact_dlg);
}
void aboutcards_open(int i)
{
	switch (i) {
	case FACT_MEMORY:
		nav_push(&pd_memory, NULL);
		break;
	case FACT_STORAGE:
		nav_push(&pd_storage, NULL);
		break;
	case FACT_BATTERY:
		nav_push(&pd_batpage, NULL);
		break;
	case FACT_CPU:
	case FACT_DISPLAY:
		fact_make(i);
		nav_push(&pd_fact, i == FACT_CPU ? N_("CPU") : N_("Display"));
		break;
	}
}

void aboutcards_leave(void)
{
	free(art.px);
	art.px = NULL;
	art.shell = -1;
	off = 0;
	memset(&glide, 0, sizeof(glide));
	handheld_release();
}
