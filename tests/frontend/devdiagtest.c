/* devdiagtest - the visibility reason mapping on its own. Includes the real
 * diagdata.c; the scanner, metadata and child-mode inputs are controlled. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diagdata.c"

static int test_child, test_system_visible = 1, test_game_visible = 1;
static int test_key_error, test_meta_hides, test_nongames, test_unscraped;
static int scan_n = 1, scan_skips, scan_calls;
static struct ggame scan_game;

int games_key_of(const char *folder, const struct ggame *g, char *dst, size_t n)
{
	if (test_key_error)
		return -1;
	snprintf(dst, n, "%s", "game.nes");
	return 0;
}

int games_scan_unfiltered(const char *folder, struct ggame **out,
			  struct gscan_diag *diag)
{
	int i;

	scan_calls++;
	*out = calloc((size_t)(scan_n ? scan_n : 1), sizeof(**out));
	if (!*out)
		return -1;
	for (i = 0; i < scan_n; i++)
		(*out)[i] = scan_game;
	if (diag)
		diag->count = scan_skips;
	return scan_n;
}

int gmeta_hides(const struct gmeta *m)
{
	return test_meta_hides;
}

int gmeta_hide_nongames(void)
{
	return test_nongames;
}

int gmeta_hide_unscraped(void)
{
	return test_unscraped;
}

int sec_child_on(void)
{
	return test_child;
}

int sec_system_visible(const char *folder)
{
	return test_system_visible;
}

int sec_game_visible(const char *folder, const char *entry)
{
	return test_game_visible;
}

static int fails;

static void expect(const char *name, int got, int wanted)
{
	if (got == wanted) {
		printf("ok: %s\n", name);
		return;
	}
	printf("FAIL: %s: got %d, wanted %d\n", name, got, wanted);
	fails = 1;
}

static void reset(struct diag_report *r, struct diag_system *s, struct ggame *g)
{
	memset(r, 0, sizeof(*r));
	memset(s, 0, sizeof(*s));
	memset(g, 0, sizeof(*g));
	s->folder = "nes";
	s->defined = 1;
	s->nemu = 1;
	s->menu_index = 0;
	s->top_entries = 1;
	r->systems = s;
	r->nsystems = 1;
	r->current = 0;
	r->games = g;
	r->ngames = 1;
	test_child = test_key_error = test_meta_hides = 0;
	test_nongames = test_unscraped = 0;
	test_system_visible = test_game_visible = 1;
	scan_n = 1;
	scan_skips = scan_calls = 0;
	memset(&scan_game, 0, sizeof(scan_game));
}

int main(void)
{
	struct diag_report r;
	struct diag_system s;
	struct ggame g;

	reset(&r, &s, &g);
	expect("ordinary game is shown", diag_game_reason(&r, 0), DF_SHOWN);
	s.defined = 0;
	expect("unknown folder", diag_game_reason(&r, 0), DF_UNKNOWN_FOLDER);
	reset(&r, &s, &g);
	s.nemu = 0;
	expect("missing emulator", diag_game_reason(&r, 0), DF_NO_EMULATOR);
	reset(&r, &s, &g);
	s.menu_index = -1;
	expect("system list full", diag_game_reason(&r, 0), DF_LIST_FULL);
	reset(&r, &s, &g);
	s.defined = 2;
	s.menu_index = -1;
	s.top_entries = 0;
	set_reason(&s);
	expect("empty built-in Ports folder", s.reason, DS_EMPTY_FOLDER);
	s.top_entries = -1;
	set_reason(&s);
	expect("missing built-in Ports folder", s.reason, DS_NO_FOLDER);

	reset(&r, &s, &g);
	test_meta_hides = test_nongames = 1;
	g.meta.flags = GMETA_NOTGAME;
	expect("not a game", diag_game_reason(&r, 0), DF_NOTGAME);
	g.meta.flags = GMETA_HIDDEN;
	expect("metadata hidden", diag_game_reason(&r, 0), DF_META_HIDDEN);
	reset(&r, &s, &g);
	test_meta_hides = test_unscraped = 1;
	g.meta.flags = GMETA_SCRAPED;
	expect("unscraped", diag_game_reason(&r, 0), DF_UNSCRAPED);
	reset(&r, &s, &g);
	g.meta.flags = GMETA_UNSUPPORTED;
	expect("listed but unsupported", diag_game_reason(&r, 0), DF_UNSUPPORTED);

	reset(&r, &s, &g);
	test_child = 1;
	test_system_visible = test_game_visible = 0;
	expect("child system", diag_game_reason(&r, 0), DF_CHILD_SYSTEM);
	test_system_visible = 1;
	expect("child game", diag_game_reason(&r, 0), DF_CHILD_GAME);
	test_game_visible = 1;
	expect("child favorite exception", diag_game_reason(&r, 0), DF_SHOWN);
	test_key_error = 1;
	expect("child key too long", diag_game_reason(&r, 0), DF_PATH_LONG);
	expect("bad game index", diag_game_reason(&r, 1), DF_SCAN_ERROR);

	reset(&r, &s, &g);
	test_child = 1;
	test_system_visible = test_game_visible = 0;
	set_reason(&s);
	expect("system hidden by child mode", s.reason, DS_CHILD_HIDDEN);
	reset(&r, &s, &g);
	test_meta_hides = test_nongames = 1;
	scan_game.meta.flags = GMETA_NOTGAME;
	set_reason(&s);
	expect("system hidden by customization", s.reason, DS_CUSTOM_HIDDEN);
	reset(&r, &s, &g);
	set_reason(&s);
	expect("system shown by live scan", s.reason, DS_SHOWN);
	reset(&r, &s, &g);
	scan_game.meta.flags = GMETA_UNSUPPORTED;
	set_reason(&s);
	expect("unsupported games count as shown", s.reason, DS_SHOWN);
	reset(&r, &s, &g);
	s.defined = 2;
	s.menu_index = -1;
	set_reason(&s);
	expect("unplaced Ports has no startable games", s.reason, DS_NO_GAMES);
	expect("unplaced Ports is not scanned again", scan_calls, 0);
	reset(&r, &s, &g);
	s.defined = 2;
	s.all_games = 2;
	s.shown_games = 1;
	set_reason(&s);
	expect("placed Ports uses the menu count", s.reason, DS_SHOWN);
	expect("placed Ports is not scanned again", scan_calls, 0);
	reset(&r, &s, &g);
	s.defined = 2;
	s.all_games = 2;
	test_child = 1;
	set_reason(&s);
	expect("child-hidden Ports uses the menu count", s.reason, DS_CHILD_HIDDEN);
	expect("child-hidden Ports is not scanned again", scan_calls, 0);
	reset(&r, &s, &g);
	scan_n = 0;
	set_reason(&s);
	expect("system with no games", s.reason, DS_NO_GAMES);
	reset(&r, &s, &g);
	scan_n = 0;
	scan_skips = 2;
	set_reason(&s);
	expect("system with scanner skips", s.reason, DS_SCAN_LIMIT);

	return fails;
}
