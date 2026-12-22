// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * clockpick - the date and time picker. Setting the date keeps the time
 * of day, setting the time keeps the date and starts the seconds at 0.
 * The time is picked the way the clock shows it: hour, minute and AM/PM
 * with the 12-hour clock, hour and minute with the 24-hour one.
 *
 * Right to left (docs/RTL-PLAN.md 1.2, 1.3), as Android's pickers: the
 * date's fields mirror their order (the year at the right, read first)
 * and Left/Right go through rtl_key(); the time keeps hour : minute
 * [AM/PM] left to right, as a clock reads and as Android's TimePicker
 * keeps it in a right-to-left locale, so its fields stay put and Left and
 * Right are the screen's as they are. The heading starts at the start
 * side, the step at the end.
 */
/* rtl: mirrored */
#include <stdio.h>

#include "app.h"
#include "clockpick.h"
#include "gfx.h"
#include "i18n.h"
#include "input.h"
#include "mirror.h"
#include "page.h"
#include "sysclock.h"
#include "toast.h"

/* the system's time_t is 32 bits (glibc on mipsel, no 64-bit time): the
 * clock ends on 2038-01-19, so the last year that can be picked whole is
 * 2037 */
#define LAST_YEAR	2037
#define BOX_Y		140
#define BOX_H		170
#define BOX_GAP		24
#define ARROW_H		7	/* the little triangles above and below */

static int mode, nfields, field;
static int h12;			/* the time with AM/PM: val[2] 0 AM, 1 PM */
/* Time on a clock that was never set: the date has to come first (the time
 * alone would land on 1970-01-01), then the time on the same page. The page
 * says so, or opening Time and getting a date looks like a mistake. */
static int step;		/* 0 one picker; 1 the date first; 2 the time */
static int val[3];

static int lo_of(int f)
{
	if (mode == PICK_DATE)
		return f == 0 ? SYSCLOCK_FIRST_YEAR : 1;
	return h12 && f == 0 ? 1 : 0;
}

static int hi_of(int f)
{
	if (mode == PICK_DATE) {
		if (f == 0)
			return LAST_YEAR;
		return f == 1 ? 12 : sysclock_days_in(val[0], val[1]);
	}
	if (f == 2)
		return 1;	/* AM, PM */
	return f == 1 ? 59 : h12 ? 12 : 23;
}

#ifdef X7_HEADLESS
/* the test build says what the fields hold */
static void trace(void)
{
	if (mode == PICK_DATE)
		fprintf(stderr, "x7fe: pick date %04d-%02d-%02d\n", val[0],
			val[1], val[2]);
	else if (h12)
		fprintf(stderr, "x7fe: pick time %02d:%02d %s\n", val[0],
			val[1], val[2] ? "PM" : "AM");
	else
		fprintf(stderr, "x7fe: pick time %02d:%02d\n", val[0],
			val[1]);
}
#else
static void trace(void)
{
}
#endif

/* the field one step on, wrapping; the day follows the month's length */
static void change(int f, int d)
{
	int lo = lo_of(f), n = hi_of(f) - lo + 1;

	val[f] = lo + (val[f] - lo + d + n) % n;
	if (mode == PICK_DATE && val[2] > hi_of(2))
		val[2] = hi_of(2);
	trace();
}

/* ---------------------------------------------------------- the page */

/* the date's fields mirror (their order and everything in them); the
 * time's stay left to right */
static int mirrored(void)
{
	return mode == PICK_DATE;
}

/* the x of a box w wide at x in the design: mirrored for the date */
static int fx(int x, int w)
{
	return mirrored() ? rtl_x(x, w) : x;
}

/* a small triangle, point up or down, centred on cx (the design's), top
 * at y; each line a box, mirrored with the date's fields */
static void arrow(int cx, int y, int up, uint16_t c)
{
	int i;

	for (i = 0; i < ARROW_H; i++) {
		int w = up ? i : ARROW_H - 1 - i;
		int ax = fx(cx - w, 2 * w + 1);

		/* rtl: same - fx() mirrors the date's and keeps the time's */
		gfx_fill(ax, y + i, 2 * w + 1, 1, c);
	}
}

static void pick_draw(struct page *p)
{
	static const char *const date_names[3] = { N_("Year"), N_("Month"),
						   N_("Day") };
	static const char *const time_names[3] = { N_("Hour"), N_("Minute"),
						   N_("AM/PM") };
	static const int date_w[3] = { 150, 100, 100 };
	static const int time_w[2] = { 130, 130 };
	static const int time12_w[3] = { 120, 120, 120 };
	const int *bw = mode == PICK_DATE ? date_w : h12 ? time12_w : time_w;
	const char *const *names = mode == PICK_DATE ? date_names :
			       time_names;
	int total = BOX_GAP * (nfields - 1), x, f;

	for (f = 0; f < nfields; f++)
		total += bw[f];
	/* in line with the breadcrumb above it */
	rtl_text_start(10, 80, 20, C_INK, step == 1 ? T("First, set the date") :
		       step == 2 ? T("Now set the time") :
		       mode == PICK_DATE ? T("Set the date") :
		       T("Set the time"));
	if (step)
		rtl_text_end(630, 84, 15, C_INK2, step == 1 ?
			     T("Step 1 of 2") : T("Step 2 of 2"));
	x = 320 - total / 2;
	for (f = 0; f < nfields; f++) {
		int foc = f == field, in = foc ? 3 : 1, dcx = x + bw[f] / 2;
		/* the field's middle on the screen (a box's mirrored middle
		 * is the mirrored point); the arrows take the design's */
		int cx = mirrored() ? rtl_px(dcx) : dcx;
		char buf[8];
		uint16_t ac = foc ? C_ACCENT : C_INK3;

		/* rtl: same - fx() mirrors the date's and keeps the time's */
		gfx_round_rect(fx(x, bw[f]), BOX_Y, bw[f], BOX_H, 14,
			       foc ? C_FILL : C_BORDER);
		/* rtl: same - fx() mirrors the date's and keeps the time's */
		gfx_round_rect(fx(x + in, bw[f] - 2 * in), BOX_Y + in,
			       bw[f] - 2 * in, BOX_H - 2 * in, foc ? 11 : 13,
			       foc ? C_SEL : C_PANEL);
		gfx_text_center(cx, BOX_Y + 12, 15, C_INK2, T(names[f]));
		arrow(dcx, BOX_Y + 44, 1, ac);
		if (mode == PICK_TIME && f == 2)
			snprintf(buf, sizeof(buf), "%s",
				 val[2] ? T("PM") : T("AM"));
		else
			snprintf(buf, sizeof(buf), f == 0 &&
				 mode == PICK_DATE ? "%d" : "%02d", val[f]);
		/* the big size has digits and Latin only: a translated
		 * AM/PM that it lacks goes at 24, on the same middle */
		if (gfx_text_has(48, buf))
			gfx_text_center(cx, BOX_Y + 72, 48,
					foc ? C_ACCENT : C_INK, buf);
		else
			gfx_text_center(cx, BOX_Y + 84, 24,
					foc ? C_ACCENT : C_INK, buf);
		arrow(dcx, BOX_Y + BOX_H - 44, 0, ac);
		x += bw[f] + BOX_GAP;
	}
	gfx_text_center(320, BOX_Y + BOX_H + 28, 15, C_INK2,
			T("Left and Right pick a field, Up and Down change "
			  "it"));
}

/* the time fields as they are now on the clock */
static void load_time(void)
{
	struct tm tm;

	sysclock_now(&tm);
	h12 = !sysclock_24h();
	nfields = h12 ? 3 : 2;
	val[0] = tm.tm_hour;
	val[1] = tm.tm_min;
	if (h12) {
		val[2] = tm.tm_hour >= 12;
		val[0] = tm.tm_hour % 12 ? tm.tm_hour % 12 : 12;
	}
}

/* A: set the clock from the fields and go back (or, the first time, on
 * from the date to the time) */
static void apply(void)
{
	struct tm tm;
	int rc, hour;

	sysclock_now(&tm);
	if (mode == PICK_DATE) {
		rc = sysclock_set(val[0], val[1], val[2], tm.tm_hour,
				  tm.tm_min, tm.tm_sec);
	} else {
		hour = h12 ? val[0] % 12 + (val[2] ? 12 : 0) : val[0];
		rc = sysclock_set(tm.tm_year + 1900, tm.tm_mon + 1,
				  tm.tm_mday, hour, val[1], 0);
	}
	if (rc == -1)
		set_toast(T("Could not set the clock"));
	else if (rc == -2)
		set_toast(T("Set, but not saved for the next start"));
	else
		set_toast(mode == PICK_DATE ? T("Date set") : T("Time set"));
	if (step == 1 && rc != -1) {
		step = 2;
		mode = PICK_TIME;
		field = 0;
		load_time();
		trace();
		return;
	}
	nav_pop();
}

/* Left and Right pick a field: the screen's sides - right to left the
 * date's fields are mirrored (rtl_key()), the time's are not */
static int pick_key(struct page *p, int k)
{
	switch (mirrored() ? rtl_key(k) : k) {
	case K_LEFT:
		if (field > 0)
			field--;
		return 1;
	case K_RIGHT:
		if (field < nfields - 1)
			field++;
		return 1;
	case K_UP:
		change(field, 1);
		return 1;
	case K_DOWN:
		change(field, -1);
		return 1;
	case K_A:
		apply();
		return 1;
	}
	return 0;		/* B goes back */
}

static int pick_hints(struct page *p, const char *const **letters,
		      const char *const **labels)
{
	static const char *const l[] = { "B", "A" };
	static const char *const n[] = { N_("CANCEL"), N_("SET") };

	*letters = l;
	*labels = n;
	return 2;
}

static const struct page_def pd_pick = {
	.name = N_("Set"),
	.key = pick_key,
	.draw = pick_draw,
	.hints = pick_hints,
	.flags = PF_PROMPT,
};

void pick_open(int what)
{
	struct tm tm;

	sysclock_now(&tm);
	step = what == PICK_TIME && !sysclock_is_set(&tm);
	mode = step ? PICK_DATE : what;
	field = 0;
	if (mode == PICK_DATE) {
		nfields = 3;
		if (sysclock_is_set(&tm)) {
			val[0] = tm.tm_year + 1900;
			val[1] = tm.tm_mon + 1;
			val[2] = tm.tm_mday;
			if (val[0] > LAST_YEAR)
				val[0] = LAST_YEAR;
		} else {	/* nothing is set: start at the first date */
			val[0] = SYSCLOCK_FIRST_YEAR;
			val[1] = 1;
			val[2] = 1;
		}
	} else {
		load_time();
	}
	trace();
	/* the breadcrumb names what was opened, also while the date comes
	 * first */
	nav_push(&pd_pick, what == PICK_DATE ? "Date" : "Time");
}