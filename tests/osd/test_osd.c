/* The X7_OSD parser and the pill's helpers of both emulators, as the
 * patches leave them: run-tests.sh takes the functions out of the patched
 * sources into ra_osd.h and pc_osd.h. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int64_t retro_time_t;	/* RetroArch's */
#include "ra_osd.h"

static int x7_fb_bgr;		/* PCSX4All's panel order: RGB */
static uint16_t x7_osd_fill, x7_osd_amber, x7_osd_red;
#include "pc_osd.h"

static int fails;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

/* both parsers on one line: the same answer, kind -1 = refused */
static void parse(const char *line, int want_kind, int want_value)
{
	int rk = -1, pk = -1, pv = -1;
	unsigned rv = 0;

	if (!command_x7_osd_parse(line, &rk, &rv))
		rk = -1;
	if (x7_osd_parse(line, &pk, &pv))
		pk = -1;
	if (rk != want_kind || pk != want_kind ||
	    (want_kind >= 0 && ((int)rv != want_value || pv != want_value))) {
		printf("FAIL: \"%s\": RetroArch %d/%u, PCSX4All %d/%d, want %d/%d\n",
		       line, rk, rv, pk, pv, want_kind, want_value);
		fails++;
	}
}

static void test_parse(void)
{
	parse("volume 0", 0, 0);
	parse("volume 100", 0, 100);
	parse("brightness 55", 1, 55);
	parse("battery 15", 2, 15);
	parse("battery 0", 2, 0);
	parse("battery 100", 2, 100);
	parse("  battery\t7  ", 2, 7);
	parse("battery 010", 2, 10);
	parse("timer 10", 3, 10);
	parse("timer 0", 3, 0);
	/* refused */
	parse("battery 101", -1, 0);
	parse("battery 1000", -1, 0);
	parse("battery", -1, 0);
	parse("battery ", -1, 0);
	parse("battery15", -1, 0);
	parse("batteryx 5", -1, 0);
	parse("battery -1", -1, 0);
	parse("battery 15 x", -1, 0);
	parse("battery 1.5", -1, 0);
	parse("Battery 15", -1, 0);
	parse("charge 15", -1, 0);
	parse("timer 100", -1, 0);
	parse("", -1, 0);
}

static void test_fill(void)
{
	int p;

	/* the same rows in both, rounded */
	for (p = 0; p <= 100; p++)
		CHECK(x7fb_pill_fill_top(p) == x7_osd_fill_top(p));
	CHECK(x7fb_pill_fill_top(0) == 180);
	CHECK(x7fb_pill_fill_top(100) == 0);
	CHECK(x7fb_pill_fill_top(50) == 90);
	CHECK(x7fb_pill_fill_top(15) == 153);
	CHECK(x7fb_pill_fill_top(10) == 162);
	CHECK(x7fb_pill_fill_top(1) == 178);	/* 1.8 rows: 2 */

	/* RetroArch's colours, as the rule says */
	CHECK(x7fb_pill_fill_colour(2, 100) == X7FB_PILL_AMBER);
	CHECK(x7fb_pill_fill_colour(2, 11) == X7FB_PILL_AMBER);
	CHECK(x7fb_pill_fill_colour(2, 10) == X7FB_PILL_RED);
	CHECK(x7fb_pill_fill_colour(2, 0) == X7FB_PILL_RED);
	CHECK(x7fb_pill_fill_colour(0, 5) == X7FB_PILL_FILL);
	CHECK(x7fb_pill_fill_colour(1, 5) == X7FB_PILL_FILL);

	/* PCSX4All works its colours out at start: the same 16-bit values */
	x7_osd_fill = x7_osd_colour(0x6A, 0x5E, 0xE0);
	x7_osd_amber = x7_osd_colour(0xF5, 0xA5, 0x24);
	x7_osd_red = x7_osd_colour(0xE5, 0x48, 0x4D);
	CHECK(x7_osd_fill == X7FB_PILL_FILL);
	CHECK(x7_osd_amber == X7FB_PILL_AMBER);
	CHECK(x7_osd_red == X7FB_PILL_RED);
	for (p = 0; p <= 100; p++) {
		CHECK(x7_osd_fill_colour(2, p) == x7fb_pill_fill_colour(2, p));
		CHECK(x7_osd_fill_colour(0, p) == x7fb_pill_fill_colour(0, p));
	}
}

static void test_timing(void)
{
	CHECK(x7fb_pill_hold_us(2) == 4000000);
	CHECK(x7fb_pill_fade_us(2) == 300000);
	CHECK(x7fb_pill_hold_us(0) == 1500000);
	CHECK(x7fb_pill_fade_us(1) == 200000);
	CHECK(x7_osd_hold_ms(2) == 4000);
	CHECK(x7_osd_fade_ms(2) == 300);
	CHECK(x7_osd_hold_ms(0) == 1500);
	CHECK(x7_osd_fade_ms(1) == 200);
}

/* an outline: the body's edge and the terminal set, the inside clear,
 * the same picture in both and symmetric */
static void test_icon(void)
{
	uint8_t ra[X7FB_PILL_ICON * X7FB_PILL_ICON];
	uint8_t pc[OSD_ICON * OSD_ICON];
	int x, y;

	CHECK(X7FB_PILL_ICON == 24 && OSD_ICON == 24);
	memset(ra, 0, sizeof(ra));
	memset(pc, 0, sizeof(pc));
	x7fb_pill_battery(ra);
	x7_osd_battery(pc);
	CHECK(!memcmp(ra, pc, sizeof(ra)));
	CHECK(ra[5 * 24 + 6] && ra[22 * 24 + 17]);	/* the corners */
	CHECK(ra[3 * 24 + 11]);				/* the terminal */
	for (y = 7; y <= 20; y++)
		for (x = 8; x <= 15; x++)
			CHECK(!ra[y * 24 + x]);		/* hollow */
	for (y = 0; y < 24; y++)
		for (x = 0; x < 12; x++)
			CHECK(ra[y * 24 + x] == ra[y * 24 + 23 - x]);
	CHECK(!ra[0] && !ra[23 * 24 + 23]);
}

int main(void)
{
	test_parse();
	test_fill();
	test_timing();
	test_icon();
	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}
