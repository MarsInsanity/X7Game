/* The X7_OSD parser, the pill's helpers and the accent colours
 * (X7_OSD_FILL/TRACK/TEXT) of both emulators, as the patches leave them:
 * run-tests.sh takes the functions out of the patched sources into
 * ra_osd.h and pc_osd.h. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int64_t retro_time_t;	/* RetroArch's */
/* the fields of x7fb's video state that the pill's rectangle reads and
 * writes, with their types there */
typedef struct {
	bool hw;			/* the GMA enlarges the picture */
	unsigned hw_w, hw_h;		/* the source size it is given */
	unsigned out_x, out_y, out_w, out_h;	/* its window on the screen */
	int pill_screen_x, pill_screen_y;
} x7fb_video_t;
/* RetroArch's command handle, the part its slot commands use */
struct command_handler;
typedef void (*command_replier_t)(struct command_handler *cmd,
		const char *data, size_t len);
typedef struct command_handler {
	command_replier_t replier;
} command_t;
#include "ra_osd.h"

static int x7_fb_bgr;		/* PCSX4All's panel order: RGB */
static uint16_t x7_osd_fill, x7_osd_amber, x7_osd_red;
#include "pc_osd.h"
#include "pc_state.h"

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

/* One placement in both emulators. hw = 0: no scaling. Else the display
 * enlarges the top-left sw x sh source to an ow x oh window at (ox, oy).
 * want_sx/want_sy: the pill's top left on the screen; -1 = must refuse. */
struct place {
	const char *what;
	int hw, sw, sh, ox, oy, ow, oh;
	int want_sx, want_sy;
	int rx, ry, rw, rh;		/* the source rectangle, when given */
};

static void check_place(const struct place *p)
{
	x7fb_video_t vid;
	int rx, ry, rw, rh, sx = -1, sy = -1, i, ok_ra, ok_pc;
	int prx, pry, prw, prh;
	int mapx[64], mapy[200], pmapx[64], pmapy[200];

	memset(&vid, 0, sizeof(vid));
	vid.hw = p->hw;
	vid.hw_w = p->sw;
	vid.hw_h = p->sh;
	vid.out_x = p->ox;
	vid.out_y = p->oy;
	vid.out_w = p->ow;
	vid.out_h = p->oh;
	ok_ra = x7fb_pill_rect(&vid, &rx, &ry, &rw, &rh, mapx, mapy);
	ok_pc = x7_osd_rect(p->hw, p->sw, p->sh, p->ox, p->oy, p->ow, p->oh,
			    &prx, &pry, &prw, &prh, pmapx, pmapy, &sx, &sy);
	if (p->want_sx < 0) {
		if (ok_ra || ok_pc) {
			printf("FAIL: %s: drawn (RetroArch %d, PCSX4All %d)\n",
			       p->what, ok_ra, ok_pc);
			fails++;
		}
		return;
	}
	if (!ok_ra || !ok_pc) {
		printf("FAIL: %s: refused (RetroArch %d, PCSX4All %d)\n",
		       p->what, ok_ra, ok_pc);
		fails++;
		return;
	}
	/* where the pill is on the screen: as wanted, the same in both */
	if (vid.pill_screen_x != p->want_sx || vid.pill_screen_y != p->want_sy ||
	    sx != p->want_sx || sy != p->want_sy) {
		printf("FAIL: %s: pill at RetroArch %d,%d, PCSX4All %d,%d, want %d,%d\n",
		       p->what, vid.pill_screen_x, vid.pill_screen_y, sx, sy,
		       p->want_sx, p->want_sy);
		fails++;
	}
	/* the same source rectangle and the same screen pixels */
	CHECK(rx == prx && ry == pry && rw == prw && rh == prh);
	if (p->rw) {
		if (rx != p->rx || ry != p->ry || rw != p->rw || rh != p->rh) {
			printf("FAIL: %s: source %d,%d %dx%d, want %d,%d %dx%d\n",
			       p->what, rx, ry, rw, rh, p->rx, p->ry, p->rw, p->rh);
			fails++;
		}
	}
	/* even, so whole 32-bit words are written; inside the source */
	CHECK(rx % 2 == 0 && rw % 2 == 0);
	CHECK(rx >= 0 && ry >= 0);
	if (p->hw)
		CHECK(rx + rw <= p->sw && ry + rh <= p->sh);
	/* every page pixel shows a screen pixel inside the window, so
	 * nothing of the pill is cut off by the display, and at most the
	 * pixel or two the even start adds lies outside the pill's box (drawn
	 * as the picture: the pill's colour is only asked for inside it) */
	for (i = 0; i < rw; i++) {
		CHECK(mapx[i] == pmapx[i]);
		CHECK(mapx[i] >= sx - 2 && mapx[i] < sx + X7FB_PILL_W + 2);
		if (p->hw)
			CHECK(mapx[i] >= p->ox && mapx[i] < p->ox + p->ow);
	}
	for (i = 0; i < rh; i++) {
		CHECK(mapy[i] == pmapy[i]);
		CHECK(mapy[i] >= sy - 2 && mapy[i] < sy + X7FB_PILL_H + 2);
		if (p->hw)
			CHECK(mapy[i] >= p->oy && mapy[i] < p->oy + p->oh);
	}
	/* the whole pill is covered: its first and last columns and rows */
	CHECK(mapx[0] - sx <= 2 && sx + X7FB_PILL_W - 1 - mapx[rw - 1] <= 2);
	CHECK(mapy[0] - sy <= 2 && sy + X7FB_PILL_H - 1 - mapy[rh - 1] <= 2);
}

static void test_rect(void)
{
	static const struct place places[] = {
		/* no scaling: the pill's own place, 1:1 */
		{ "unscaled", 0, 0, 0, 0, 0, 0, 0, 580, 150, 580, 150, 44, 180 },
		/* a 320x240 picture enlarged to the whole screen: half size
		 * in the source, the same place on the screen */
		{ "320x240 full screen", 1, 320, 240, 0, 0, 640, 480,
		  580, 150, 290, 75, 22, 90 },
		/* 256x224 doubled and centred (integer scaling): the window
		 * ends at x 576, so the pill moves left to stay whole */
		{ "256x224 pillarboxed", 1, 256, 224, 64, 16, 512, 448,
		  532, 150, 234, 67, 22, 90 },
		/* 640x240 to a letterboxed 640x360 band: the pill fits as
		 * it is, its source rows follow the band */
		{ "640x240 letterboxed", 1, 640, 240, 0, 60, 640, 360,
		  580, 150, 580, 60, 44, 120 },
		/* a band shorter than the screen's middle: moved up into it */
		{ "320x120 low band", 1, 320, 120, 0, 280, 640, 200,
		  580, 280, 290, 0, 22, 108 },
		/* 368x240, a PS1 width, to 552x360 (1.5x), centred */
		{ "368x240 at 1.5x", 1, 368, 240, 44, 60, 552, 360,
		  552, 150, 338, 60, 30, 120 },
		/* the source a pill would need is bigger than the saved
		 * copy: a window much smaller than the picture refuses */
		{ "shrunk window", 1, 640, 480, 0, 0, 160, 480,
		  -1, -1, 0, 0, 0, 0 },
		{ "no picture", 1, 0, 240, 0, 0, 640, 480, -1, -1, 0, 0, 0, 0 },
		{ "no window", 1, 320, 240, 0, 0, 0, 480, -1, -1, 0, 0, 0, 0 },
	};
	size_t i;

	for (i = 0; i < sizeof(places) / sizeof(places[0]); i++)
		check_place(&places[i]);
}

/* ---- the accent: X7_OSD_FILL / X7_OSD_TRACK / X7_OSD_TEXT ---------- */

/* both parsers on one value: the same answer, -1 = refused */
static void hex(const char *s, long want)
{
	long ra = x7fb_osd_hex(s), pc = x7_osd_hex(s);

	if (ra != want || pc != want) {
		printf("FAIL: hex \"%s\": RetroArch %ld, PCSX4All %ld, want %ld\n",
		       s ? s : "(null)", ra, pc, want);
		fails++;
	}
}

static void test_accent_parse(void)
{
	hex("6A5EE0", 0x6A5EE0);
	hex("6a5ee0", 0x6A5EE0);
	hex("000000", 0);
	hex("FFFFFF", 0xFFFFFF);
	hex("aBcDeF", 0xABCDEF);
	/* refused: only exactly six hex digits */
	hex(NULL, -1);
	hex("", -1);
	hex("6A5EE", -1);
	hex("6A5EE00", -1);
	hex("#6A5EE0", -1);
	hex("0x6A5E", -1);
	hex("6A5EEG", -1);
	hex(" 6A5EE0", -1);
	hex("6A5EE0 ", -1);
	hex("6A5EE0\n", -1);
	hex("+A5EE0", -1);
	hex("-A5EE0", -1);
	hex("6A 5EE0", -1);
}

/* RRGGBB to the 16-bit pixel: today's constants come out of their own
 * hex values, the corners are exact, and both emulators agree */
static void test_accent_colours(void)
{
	static const long some[] = {
		0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x0000FF, 0x808080,
		0x6A5EE0, 0x2C2C33, 0xF0F0F4, 0x0A84FF, 0x30D158, 0xFF9F0A,
		0xFF375F, 0x123456, 0xFEDCBA, 0x7F7F7F,
	};
	size_t i;

	CHECK(x7fb_osd_rgb565(0x6A5EE0) == X7FB_PILL_FILL);
	CHECK(x7fb_osd_rgb565(0x2C2C33) == X7FB_PILL_SURFACE);
	CHECK(x7fb_osd_rgb565(0xF0F0F4) == X7FB_PILL_WHITE);
	CHECK(x7fb_osd_rgb565(0xF5A524) == X7FB_PILL_AMBER);
	CHECK(x7fb_osd_rgb565(0xE5484D) == X7FB_PILL_RED);
	CHECK(x7fb_osd_rgb565(0x000000) == 0x0000);
	CHECK(x7fb_osd_rgb565(0xFFFFFF) == 0xFFFF);
	CHECK(x7fb_osd_rgb565(0xFF0000) == 0xF800);
	CHECK(x7fb_osd_rgb565(0x00FF00) == 0x07E0);
	CHECK(x7fb_osd_rgb565(0x0000FF) == 0x001F);
	CHECK(x7fb_osd_rgb565(0x808080) == 0x8410);
	for (i = 0; i < sizeof(some) / sizeof(some[0]); i++) {
		long v = some[i];
		int r = (int)(v >> 16) & 255, g = (int)(v >> 8) & 255, b = (int)v & 255;
		uint16_t ra = x7fb_osd_rgb565(v);

		x7_fb_bgr = 0;
		CHECK(x7_osd_colour(r, g, b) == ra);
		/* PCSX4All on a BGR panel: red and blue swap places */
		x7_fb_bgr = 1;
		CHECK(x7_osd_colour(r, g, b) ==
		      (uint16_t)(((ra & 31) << 11) | (ra & 0x7E0) | (ra >> 11)));
	}
	x7_fb_bgr = 0;
}

static void env3(const char *fill, const char *track, const char *text)
{
	const char *v[3] = { fill, track, text };
	const char *n[3] = { "X7_OSD_FILL", "X7_OSD_TRACK", "X7_OSD_TEXT" };
	int i;

	for (i = 0; i < 3; i++) {
		if (v[i])
			setenv(n[i], v[i], 1);
		else
			unsetenv(n[i]);
	}
}

/* what each emulator takes from the environment at start */
static void accent(uint16_t fill, uint16_t track, uint16_t text)
{
	x7fb_osd_accent();
	CHECK(x7fb_osd_fill == fill && x7fb_osd_track == track && x7fb_osd_text == text);
	CHECK(x7_osd_env("X7_OSD_FILL", 0x6A, 0x5E, 0xE0) == fill);
	CHECK(x7_osd_env("X7_OSD_TRACK", 0x2C, 0x2C, 0x33) == track);
	CHECK(x7_osd_env("X7_OSD_TEXT", 0xF0, 0xF0, 0xF4) == text);
}

static void test_accent_env(void)
{
	int p;

	/* none: today's colours, exactly */
	CHECK(x7fb_osd_fill == X7FB_PILL_FILL);
	CHECK(x7fb_osd_track == X7FB_PILL_SURFACE);
	CHECK(x7fb_osd_text == X7FB_PILL_WHITE);
	env3(NULL, NULL, NULL);
	accent(X7FB_PILL_FILL, X7FB_PILL_SURFACE, X7FB_PILL_WHITE);

	/* all three */
	env3("0A84FF", "1C1C1E", "FFFFFF");
	accent(x7fb_osd_rgb565(0x0A84FF), x7fb_osd_rgb565(0x1C1C1E), 0xFFFF);
	/* the level is the accent; the battery's amber and red stay */
	for (p = 0; p <= 100; p++) {
		CHECK(x7fb_pill_fill_colour(0, p) == x7fb_osd_rgb565(0x0A84FF));
		CHECK(x7fb_pill_fill_colour(1, p) == x7fb_osd_rgb565(0x0A84FF));
		CHECK(x7fb_pill_fill_colour(2, p) ==
		      (p <= 10 ? X7FB_PILL_RED : X7FB_PILL_AMBER));
	}

	/* each one on its own: a bad one is today's, the others the accent */
	env3("0A84FF", "#1C1C1E", "FFFFFF");
	accent(x7fb_osd_rgb565(0x0A84FF), X7FB_PILL_SURFACE, 0xFFFF);
	env3("", "1C1C1E", "FFFFFFF");
	accent(X7FB_PILL_FILL, x7fb_osd_rgb565(0x1C1C1E), X7FB_PILL_WHITE);
	env3("zzzzzz", " 1C1C1E", "fff");
	accent(X7FB_PILL_FILL, X7FB_PILL_SURFACE, X7FB_PILL_WHITE);

	/* gone again: today's */
	env3(NULL, NULL, NULL);
	accent(X7FB_PILL_FILL, X7FB_PILL_SURFACE, X7FB_PILL_WHITE);
	for (p = 0; p <= 100; p++)
		CHECK(x7fb_pill_fill_colour(0, p) == X7FB_PILL_FILL);
}

/* ---- SAVE_STATE_SLOT / LOAD_STATE_SLOT: the Time's-up state is slot 10 */

static void ra_replier(struct command_handler *cmd, const char *data, size_t len)
{
	(void)cmd;
	(void)data;
	(void)len;
}

/* the slot RetroArch noted, -1 = refused */
static int ra_slot(const char *arg, bool save)
{
	command_t cmd = { ra_replier };

	x7_state_slot = -1;
	if (!command_state_slot(&cmd, arg, save ? "SAVE_STATE_SLOT" : "LOAD_STATE_SLOT", save))
		return -1;
	return x7_state_slot;
}

static int pc_saved, pc_loaded;
static void pc_save(int slot) { pc_saved = slot; }
static void pc_load(int slot) { pc_loaded = slot; }

/* the slot PCSX4All's command line ran, -1 = refused */
static int pc_slot(const char *line, bool save)
{
	struct x7_cmd_ops ops;
	char buf[64];

	memset(&ops, 0, sizeof(ops));
	ops.save_state = pc_save;
	ops.load_state = pc_load;
	pc_saved = pc_loaded = -1;
	snprintf(buf, sizeof(buf), "%s %s", save ? "SAVE_STATE_SLOT" : "LOAD_STATE_SLOT", line);
	if (!run_line(buf, &ops))
		return -1;
	return save ? pc_saved : pc_loaded;
}

static void slot(const char *arg, int want_ra, int want_pc)
{
	int s;

	for (s = 0; s < 2; s++) {
		int ra = ra_slot(arg, s), pc = pc_slot(arg, s);

		if (ra != want_ra || pc != want_pc) {
			printf("FAIL: %s_STATE_SLOT \"%s\": RetroArch %d, PCSX4All %d, want %d, %d\n",
			       s ? "SAVE" : "LOAD", arg, ra, pc, want_ra, want_pc);
			fails++;
		}
	}
}

static void test_slots(void)
{
	slot("0", 0, 0);
	slot("9", 9, 9);
	slot("10", 10, 10);	/* Time's up */
	slot("99", 99, 99);
	/* PCSX4All's channel stops at 99 (0008), RetroArch's at 999 */
	slot("100", 100, -1);
	slot("999", 999, -1);
	slot("1000", -1, -1);
	slot("-1", -1, -1);
	slot("10x", -1, -1);
	slot("", -1, -1);
	slot("1 0", -1, -1);
}

/* ---- the deferred save/load queue: drained on quit, not before --------- */

static int drain_busy, drain_runs, drain_fail;
static int drain_slots[8], drain_loads[8];
static int drain_is_busy(void *arg) { (void)arg; return drain_busy; }
static int drain_run(int slot, int load, void *arg)
{
	(void)arg;
	drain_slots[drain_runs % 8] = slot;
	drain_loads[drain_runs % 8] = load;
	drain_runs++;
	return drain_fail ? -1 : 0;
}

static const struct x7_cmd_state_ops drain_ops_test = {
	drain_is_busy, drain_run, NULL
};

static void test_drain(void)
{
	/* the game is up: nothing is held for the BIOS (test_reset.c) */
	x7_cmd_game_started();
	/* queued behind a busy card, run in order once the card is idle */
	drain_busy = 1;
	x7_cmd_reset_states();
	x7_cmd_queue_state(3, 0, &drain_ops_test);
	x7_cmd_queue_state(4, 1, &drain_ops_test);
	x7_cmd_queue_state(5, 0, &drain_ops_test);
	CHECK(drain_runs == 0);
	/* this is what quit_now() does: bounded, one per pass */
	drain_busy = 0;
	x7_cmd_drain_states();
	CHECK(drain_runs == 3);
	CHECK(drain_slots[0] == 3 && drain_slots[1] == 4 && drain_slots[2] == 5);
	CHECK(drain_loads[1] == 1);
	CHECK(drain_slots[0] == 3);	/* nothing lost, nothing duplicated */

	/* a card that is busy stops the drain: no save or load mid-write */
	drain_busy = 1;
	x7_cmd_queue_state(6, 0, &drain_ops_test);
	x7_cmd_queue_state(7, 0, &drain_ops_test);
	x7_cmd_drain_states();
	CHECK(drain_runs == 3);
	/* the queue survived it: the frame poll runs them later, in order */
	drain_busy = 0;
	x7_cmd_poll_states(&drain_ops_test);
	x7_cmd_poll_states(&drain_ops_test);
	CHECK(drain_runs == 5);
	CHECK(drain_slots[3] == 6 && drain_slots[4] == 7);

	/* a reset in place keeps a queued save (it lands once the card is
	 * idle) but throws away a queued load: no old state in the new game */
	drain_busy = 1;
	x7_cmd_reset_states();
	x7_cmd_queue_state(8, 0, &drain_ops_test);
	x7_cmd_queue_state(9, 1, &drain_ops_test);
	x7_cmd_queue_state(10, 0, &drain_ops_test);
	{
		int before = drain_runs;

		drain_busy = 0;
		CHECK(x7_cmd_drain_saves() == 0);
		CHECK(drain_runs == before + 2);
		CHECK(drain_slots[before % 8] == 8 &&
		      drain_slots[(before + 1) % 8] == 10);
		CHECK(drain_loads[before % 8] == 0 &&
		      drain_loads[(before + 1) % 8] == 0);
	}
	x7_cmd_reset_states();
}

/* a queued save that fails must be reported, so the reset can keep the
 * live game instead of throwing away progress the player asked to save */
static void test_reset_save_fail(void)
{
	int before;

	drain_fail = 0;
	x7_cmd_reset_states();
	CHECK(x7_cmd_drain_saves() == 0);	/* nothing queued is not a failure */
	drain_busy = 1;
	x7_cmd_queue_state(11, 0, &drain_ops_test);
	before = drain_runs;
	drain_busy = 0;
	CHECK(x7_cmd_drain_saves() == 0);	/* a good save: reset proceeds */
	CHECK(drain_runs == before + 1);

	drain_fail = 1;
	drain_busy = 1;
	x7_cmd_reset_states();
	x7_cmd_queue_state(12, 0, &drain_ops_test);
	before = drain_runs;
	drain_busy = 0;
	CHECK(x7_cmd_drain_saves() != 0);	/* a failed save: no reset */
	CHECK(drain_runs == before + 1);

	/* a card still writing is also a save that did not land */
	drain_fail = 0;
	drain_busy = 1;
	x7_cmd_reset_states();
	x7_cmd_queue_state(13, 0, &drain_ops_test);
	before = drain_runs;
	CHECK(x7_cmd_drain_saves() != 0);
	CHECK(drain_runs == before);
	drain_busy = 0;
	x7_cmd_reset_states();
}

/* ---- the state= pattern: the name the state files are made from, %d ---- */

static void pattern(const char *name, const char *want)
{
	char out[256];

	if (!command_x7_state_pattern(name, out, sizeof(out))) {
		printf("FAIL: \"%s\": no pattern, want \"%s\"\n", name, want);
		fails++;
		return;
	}
	if (strcmp(out, want)) {
		printf("FAIL: \"%s\": \"%s\", want \"%s\"\n", name, out, want);
		fails++;
	}
}

static void test_state_pattern(void)
{
	char out[8];

	/* the slot's number goes after the name as it is, whatever it ends
	 * in: slot 1's file is this with a 1 after it, and slot 0's (the
	 * quick save) the name alone */
	pattern("/share/saves/psx/Chrono Cross.state",
		"/share/saves/psx/Chrono Cross.state%d");
	pattern("/share/saves/snes/Zelda.state",
		"/share/saves/snes/Zelda.state%d");
	pattern("/share/saves/a/1.state", "/share/saves/a/1.state%d");
	/* a % in a name is written %%, as the menu reads the pattern */
	pattern("/share/saves/100%/a%b.state",
		"/share/saves/100%%/a%%b.state%d");
	pattern("%%%", "%%%%%%%d");

	/* no name, no pattern; and one that does not fit in the buffer */
	CHECK(!command_x7_state_pattern("", out, sizeof(out)));
	CHECK(!command_x7_state_pattern(NULL, out, sizeof(out)));
	CHECK(!command_x7_state_pattern("abc", out, 5));
	CHECK(command_x7_state_pattern("abc", out, 6));
	CHECK(!strcmp(out, "abc%d"));
}

int main(void)
{
	test_parse();
	test_fill();
	test_timing();
	test_icon();
	test_rect();
	test_accent_parse();
	test_accent_colours();
	test_accent_env();
	test_slots();
	test_state_pattern();
	test_drain();
	test_reset_save_fail();
	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}
