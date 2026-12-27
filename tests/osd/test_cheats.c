/* Cheats, as the patched RetroArch does them, taken out of its sources by
 * run-tests.sh:
 *  - the cheat file's two places: the core's folder when any of its names
 *    is there (plain first, then the eight libretro-database endings in a
 *    fixed order), else the game's system folder with the same names, and
 *    the system folder's plain place as the hint when there is no file;
 *  - cheat codes go to the core whole, including '+' (address and value
 *    on GBA and PlayStation, or the snes9x cores' several codes);
 *  - the card is searched when a game's cheats are loaded, not for every
 *    question (the info file's check asks once per frame);
 *  - the cheat file's name keeps the dots of a game's name;
 *  - the file is only saved back when a cheat was changed, and then to the
 *    file that is used;
 *  - a UTF-8 byte order mark is skipped. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#if !defined(NO_LIBC_STRLCPY) && defined(__GLIBC__) && defined(__GLIBC_PREREQ)
#if __GLIBC_PREREQ(2, 38)
#define HAVE_LIBC_STRLCPY 1
#endif
#endif
#ifndef HAVE_LIBC_STRLCPY
static size_t strlcpy(char *dst, const char *src, size_t n)
{
	size_t l = strlen(src);

	if (n)
		memcpy(dst, src, l >= n ? n - 1 : l),
		dst[l >= n ? n - 1 : l] = '\0';
	return l;
}
static size_t strlcat(char *dst, const char *src, size_t n)
{
	size_t l = strlen(dst), s = strlen(src), c;

	if (l >= n)
		return l + s;
	c = s < n - l - 1 ? s : n - l - 1;
	memcpy(dst + l, src, c);
	dst[l + c] = '\0';
	return l + s;
}
#endif

#define PATH_MAX_LENGTH 1024
#define HAVE_CHEATS 1

/* ---- what the extracted RetroArch functions see --------------------- */

struct retro_system_info {
	const char *library_name;
};
static const char *core_library = "FCEUmm";
static bool core_get_system_info(struct retro_system_info *i)
{
	i->library_name = core_library;
	return true;
}

enum { RARCH_PATH_CONTENT };
static const char *content_path = "/share/roms/nes/Game.nes";
static const char *path_get(int type)
{
	(void)type;
	return content_path;
}

typedef struct {
	char runtime_content_path_basename[PATH_MAX_LENGTH];
	struct {
		char savefile[PATH_MAX_LENGTH];
		char savestate[PATH_MAX_LENGTH];
		char replay[PATH_MAX_LENGTH];
		char cheatfile[PATH_MAX_LENGTH];
	} name;
} runloop_state_t;
static runloop_state_t runloop_state;
static runloop_state_t *runloop_state_get_ptr(void)
{
	return &runloop_state;
}

static size_t fill_pathname_join_special(char *s, const char *dir,
					 const char *path, size_t len);
static const char *path_basename_nocompression(const char *path)
{
	const char *slash = strrchr(path, '/');

	return slash ? slash + 1 : path;
}
static size_t fill_pathname_join_special(char *s, const char *dir,
					 const char *path, size_t len)
{
	size_t l = strlcpy(s, dir, len);

	if (l && l + 1 < len && s[l - 1] != '/') {
		s[l++] = '/';
		s[l] = '\0';
	}
	if (l < len)
		l += strlcpy(s + l, path, len - l);
	return l;
}

static int looks;	/* at the card */
static bool path_is_valid(const char *path)
{
	struct stat st;

	looks++;
	return stat(path, &st) == 0;
}
static bool path_is_directory(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}
static bool path_mkdir(const char *dir)
{
	char buf[PATH_MAX_LENGTH];
	char *p;

	strlcpy(buf, dir, sizeof(buf));
	for (p = buf + 1; *p; p++)
		if (*p == '/') {
			*p = '\0';
			mkdir(buf, 0755);
			*p = '/';
		}
	return mkdir(buf, 0755) == 0 || path_is_directory(buf);
}
static void path_basedir(char *s)
{
	char *slash = strrchr(s, '/');

	if (!slash)
		strcpy(s, ".");
	else if (slash == s)
		s[1] = '\0';
	else
		*slash = '\0';
}

static char loaded[PATH_MAX_LENGTH], saved[PATH_MAX_LENGTH];
static int loads, saves;
static bool save_ok = true;
static bool cheat_manager_load(const char *path, bool append)
{
	(void)append;
	loads++;
	strlcpy(loaded, path, sizeof(loaded));
	return true;
}
static bool cheat_manager_save(const char *path, const char *db, bool overwrite)
{
	(void)db;
	(void)overwrite;
	saves++;
	strlcpy(saved, path, sizeof(saved));
	return save_ok;
}
static bool cheat_manager_modified;
static char x7_cheat_names[PATH_MAX_LENGTH], x7_cheat_answer[PATH_MAX_LENGTH];
static int x7_cheat_found;
#define RARCH_LOG(...) ((void)0)
#define RARCH_WARN(...) ((void)0)

/* the cheat manager's list, as cheat_manager_apply_cheats sees it */
#define CHEAT_HANDLER_TYPE_EMU 0
typedef struct {
	bool state;
	unsigned handler;
	char *code;
} cheat_item_t;
typedef struct {
	cheat_item_t *cheats;
	unsigned size;
} cheat_manager_t;
static cheat_manager_t cheat_manager_state;

typedef struct {
	unsigned index;
	bool enabled;
	const char *code;
} retro_ctx_cheat_info_t;

static int resets;
static struct { unsigned index; bool enabled; char code[512]; } set_calls[32];
static int nsets;
static void core_reset_cheat(void)
{
	resets++;
}
static void core_set_cheat(retro_ctx_cheat_info_t *info)
{
	if (nsets < 32) {
		set_calls[nsets].index = info->index;
		set_calls[nsets].enabled = info->enabled;
		snprintf(set_calls[nsets].code, sizeof(set_calls[nsets].code),
			 "%s", info->code ? info->code : "(null)");
		nsets++;
	}
}
static bool string_is_empty(const char *s)
{
	return !s || !*s;
}
#define MSG_APPLYING_CHEAT 0
#define MESSAGE_QUEUE_ICON_DEFAULT 0
#define MESSAGE_QUEUE_CATEGORY_INFO 0
static const char *msg_hash_to_str(int m)
{
	(void)m;
	return "Applying cheat changes.";
}
static void runloop_msg_queue_push(const char *msg, size_t len, int prio,
				   int dur, bool flush, void *ud, int icon,
				   int cat)
{
	(void)msg; (void)len; (void)prio; (void)dur; (void)flush;
	(void)ud; (void)icon; (void)cat;
}

/* runloop_path_set_names()'s own helpers */
#define RARCH_OVERRIDE_SETTING_SAVE_PATH 0
#define RARCH_OVERRIDE_SETTING_STATE_PATH 1
static char override_set[2];
static bool retroarch_override_setting_is_set(int setting, const char *path)
{
	(void)path;
	return override_set[setting] != 0;
}
static size_t fill_pathname(char *s, const char *in_path, const char *replace,
			    size_t len)
{
	size_t l = strlcpy(s, in_path, len);
	char *base = strrchr(s, '/');
	char *tok;

	base = base ? base + 1 : s;
	tok = strrchr(base, '.');
	if (tok) {
		*tok = '\0';
		l = (size_t)(tok - s);
	}
	l += strlcpy(s + l, replace, len - l);
	return l;
}

#include "cheats_test.h"

static int fails;
#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

static void mkfile(const char *path)
{
	FILE *f = fopen(path, "w");

	CHECK(f != NULL);
	if (f)
		fclose(f);
}

static void reset_state(void)
{
	static cheat_item_t items[8];
	static char gba_code[] = "33003FCD+0000";
	static char multi[] = "0754:00+0756:01";
	static char plain[] = "079E:07";
	static char empty[] = "";
	int i;

	memset(items, 0, sizeof(items));
	for (i = 0; i < 8; i++)
		items[i].handler = CHEAT_HANDLER_TYPE_EMU;
	items[0].state = true; items[0].code = gba_code;
	items[1].state = true; items[1].code = multi;
	items[2].state = false; items[2].code = plain;
	items[3].state = true; items[3].handler = 1; items[3].code = plain;
	items[4].state = true; items[4].code = empty;
	cheat_manager_state.cheats = items;
	cheat_manager_state.size = 5;
	resets = nsets = 0;
}

static void test_whole_codes(void)
{
	/* RetroArch does not cut '+' strings up: on GBA and PlayStation it
	 * stands between address and value, and the snes9x split is in the
	 * core. Index counts enabled cheats, not '+' parts. */
	reset_state();
	cheat_manager_apply_cheats(false);
	CHECK(resets == 1);
	CHECK(nsets == 2);
	CHECK(set_calls[0].index == 0 && set_calls[0].enabled);
	CHECK(!strcmp(set_calls[0].code, "33003FCD+0000"));
	CHECK(set_calls[1].index == 1 && set_calls[1].enabled);
	CHECK(!strcmp(set_calls[1].code, "0754:00+0756:01"));

	reset_state();
	cheat_manager_state.size = 0;
	cheat_manager_apply_cheats(false);
	CHECK(resets == 1 && nsets == 0);
}

static void set_paths(const char *content, const char *cheatfile_base)
{
	content_path = content;
	/* what runloop_path_set_names() leaves: <dir>/<name>.cht */
	snprintf(runloop_state.name.cheatfile,
		 sizeof(runloop_state.name.cheatfile),
		 "/share/roms/x/%s.cht", cheatfile_base);
}

static void mkdirs(const char *base, const char *sub)
{
	char p[600];

	snprintf(p, sizeof(p), "%s/%s", base, sub);
	CHECK(path_mkdir(p));
}

static void put(const char *base, const char *sub, const char *name)
{
	char p[600];

	snprintf(p, sizeof(p), "%s/%s/%s", base, sub, name);
	mkfile(p);
	x7_cheat_names[0] = '\0';	/* as at the game's next start */
}

static void rm(const char *base, const char *sub, const char *name)
{
	char p[600];

	snprintf(p, sizeof(p), "%s/%s/%s", base, sub, name);
	unlink(p);
	x7_cheat_names[0] = '\0';
}

/* the info file's check asks every frame: the card is looked at once for a
 * game, and what is copied onto it meanwhile counts from the next start */
static void test_one_search(const char *base)
{
	char db[512], got[600], a[600], b[600];
	int i;

	snprintf(db, sizeof(db), "%s/cheats", base);
	mkdirs(db, "nes");
	core_library = "Nestopia";
	set_paths("/share/roms/nes/Frame.nes", "Frame");
	snprintf(a, sizeof(a), "%s/nes/Frame (Game Genie).cht", db);
	snprintf(b, sizeof(b), "%s/nes/Frame.cht", db);

	/* no file: 18 names, once */
	cheat_manager_load_game_specific_cheats(db);
	looks = 0;
	for (i = 0; i < 60; i++) {
		cheat_manager_get_game_specific_path(got, sizeof(got), db);
		CHECK(!strcmp(got, b));
	}
	CHECK(looks == 0);

	/* a file that comes while the game runs counts from the next start */
	mkfile(a);
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(!strcmp(got, b) && looks == 0);
	cheat_manager_load_game_specific_cheats(db);
	CHECK(!strcmp(loaded, a));

	/* and a switch goes into the file the cheats came from */
	mkfile(b);
	cheat_manager_mark_modified();
	saved[0] = '\0';
	cheat_manager_save_game_specific_cheats(db);
	CHECK(!strcmp(saved, a));
	cheat_manager_load_game_specific_cheats(db);
	CHECK(!strcmp(loaded, b));

	/* another core, another game, the same name in another system: the
	 * answer changes at once, with no load in between */
	mkdirs(db, "QuickNES");
	snprintf(a, sizeof(a), "%s/QuickNES/Frame.cht", db);
	mkfile(a);
	core_library = "QuickNES";
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(!strcmp(got, a));
	core_library = "Nestopia";
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(!strcmp(got, b));
	set_paths("/share/roms/nes/Other.nes", "Other");
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	snprintf(a, sizeof(a), "%s/nes/Other.cht", db);
	CHECK(!strcmp(got, a));
	set_paths("/share/roms/nes/Frame.nes", "Frame");
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(!strcmp(got, b));
	set_paths("/share/roms/fds/Frame.fds", "Frame");
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	snprintf(a, sizeof(a), "%s/fds/Frame.cht", db);
	CHECK(!strcmp(got, a));

	/* the list saved into a new file: that is the file in use from now */
	cheat_manager_mark_modified();
	cheat_manager_save_game_specific_cheats(db);
	CHECK(!strcmp(saved, a));
	mkfile(a);
	CHECK(x7_cheat_used(got, sizeof(got), db) == 1 && !strcmp(got, a));
}

static void test_paths(const char *base)
{
	char db[512], got[600], p[600];
	const char *game = "Advance Wars 2 - Black Hole Rising (USA, Europe)";
	const char *core = "FCEUmm";
	const char *sys = "gba";
	unsigned i;

	snprintf(db, sizeof(db), "%s/cheats", base);
	CHECK(path_mkdir(db));
	mkdirs(db, core);
	mkdirs(db, sys);
	set_paths("/share/roms/gba/Advance Wars 2 - Black Hole Rising (USA, Europe).gba",
		  game);

	/* the fixed order of the eight collection endings */
	CHECK(sizeof(x7_cheat_endings) / sizeof(x7_cheat_endings[0]) == 8);
	CHECK(!strcmp(x7_cheat_endings[0], "GameShark"));
	CHECK(!strcmp(x7_cheat_endings[1], "Action Replay"));
	CHECK(!strcmp(x7_cheat_endings[2], "Game Genie"));
	CHECK(!strcmp(x7_cheat_endings[3], "Game Buster"));
	CHECK(!strcmp(x7_cheat_endings[4], "Code Breaker"));
	CHECK(!strcmp(x7_cheat_endings[5], "CodeBreaker"));
	CHECK(!strcmp(x7_cheat_endings[6], "Xploder"));
	CHECK(!strcmp(x7_cheat_endings[7], "Pro Action Replay"));

	/* neither file yet: hint is the system folder's plain place */
	snprintf(p, sizeof(p), "%s/%s/%s.cht", db, sys, game);
	CHECK(cheat_manager_get_game_specific_path(got, sizeof(got), db) ==
	      strlen(p));
	CHECK(!strcmp(got, p));
	loads = 0;
	cheat_manager_load_game_specific_cheats(db);
	CHECK(loads == 0);

	/* a Rumble is not a cheat file */
	put(db, sys, "Advance Wars 2 - Black Hole Rising (USA, Europe) (Rumbles).cht");
	CHECK(cheat_manager_get_game_specific_path(got, sizeof(got), db) ==
	      strlen(p));
	rm(db, sys, "Advance Wars 2 - Black Hole Rising (USA, Europe) (Rumbles).cht");

	/* system folder, ending: used and named, and saved back there */
	snprintf(p, sizeof(p), "%s/%s/%s (Code Breaker).cht", db, sys, game);
	put(db, sys, "Advance Wars 2 - Black Hole Rising (USA, Europe) (Code Breaker).cht");
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(!strcmp(got, p));
	loads = saves = 0;
	cheat_manager_load_game_specific_cheats(db);
	CHECK(loads == 1 && !strcmp(loaded, p));
	cheat_manager_save_game_specific_cheats(db);
	CHECK(saves == 0);
	cheat_manager_mark_modified();
	cheat_manager_save_game_specific_cheats(db);
	CHECK(saves == 1 && !strcmp(saved, p) && !cheat_manager_modified);

	/* plain name in the system folder wins over its endings */
	snprintf(got, sizeof(got), "%s", p);
	put(db, sys, "Advance Wars 2 - Black Hole Rising (USA, Europe).cht");
	snprintf(p, sizeof(p), "%s/%s/%s.cht", db, sys, game);
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(!strcmp(got, p));

	/* the core's folder with ALL its names goes before the system folder,
	 * and inside a folder the endings are tried in the fixed order */
	put(db, core, "Advance Wars 2 - Black Hole Rising (USA, Europe) (Game Genie).cht");
	put(db, core, "Advance Wars 2 - Black Hole Rising (USA, Europe) (GameShark).cht");
	snprintf(p, sizeof(p), "%s/%s/%s (GameShark).cht", db, core, game);
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(!strcmp(got, p));
	rm(db, core, "Advance Wars 2 - Black Hole Rising (USA, Europe) (GameShark).cht");
	snprintf(p, sizeof(p), "%s/%s/%s (Game Genie).cht", db, core, game);
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(!strcmp(got, p));
	loads = 0;
	cheat_manager_load_game_specific_cheats(db);
	CHECK(loads == 1 && !strcmp(loaded, p));
	/* a failed save keeps the change pending */
	cheat_manager_mark_modified();
	save_ok = false;
	cheat_manager_save_game_specific_cheats(db);
	CHECK(cheat_manager_modified);
	save_ok = true;
	cheat_manager_mark_modified();
	cheat_manager_save_game_specific_cheats(db);
	CHECK(!cheat_manager_modified);

	/* core's plain name wins over core's endings */
	put(db, core, "Advance Wars 2 - Black Hole Rising (USA, Europe).cht");
	snprintf(p, sizeof(p), "%s/%s/%s.cht", db, core, game);
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(!strcmp(got, p));

	/* another game in another system gets its own place, not this one's */
	set_paths("/share/roms/snes/Other Game.sfc", "Other Game");
	snprintf(p, sizeof(p), "%s/snes/Other Game.cht", db);
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(!strcmp(got, p));
	loads = 0;
	cheat_manager_load_game_specific_cheats(db);
	CHECK(loads == 0);

	/* a dot in the game's name is kept (the cheatfile has it) */
	set_paths("/share/roms/nes/Super Mario Bros. (World).nes",
		  "Super Mario Bros. (World)");
	cheat_manager_get_game_specific_path(got, sizeof(got), db);
	CHECK(strstr(got, "/cheats/nes/Super Mario Bros. (World).cht") != NULL);

	/* no system folder: a port's folder, a bad folder name, a file at the
	 * top of roms/ */
	set_paths("/share/saves/ports/x/Game.zip", "Game");
	CHECK(cheat_manager_get_game_specific_path(got, sizeof(got), db) != 0);
	CHECK(strstr(got, "/cheats/FCEUmm/Game.cht") != NULL);
	set_paths("/share/roms/Bad Name/Game.nes", "Game");
	CHECK(cheat_manager_get_game_specific_path(got, sizeof(got), db) != 0);
	CHECK(strstr(got, "/cheats/FCEUmm/Game.cht") != NULL);
	set_paths("/share/roms/Game.nes", "Game");
	CHECK(cheat_manager_get_game_specific_path(got, sizeof(got), db) != 0);
	CHECK(strstr(got, "/cheats/FCEUmm/Game.cht") != NULL);

	/* a new folder is made for a save when there is no file */
	core_library = "mGBA";
	set_paths("/share/roms/gba/New Game.gba", "New Game");
	cheat_manager_mark_modified();
	saves = 0;
	cheat_manager_save_game_specific_cheats(db);
	snprintf(p, sizeof(p), "%s/gba/New Game.cht", db);
	CHECK(saves == 1 && !strcmp(saved, p));
	set_paths("/share/saves/ports/x/Port Game.zip", "Port Game");
	cheat_manager_mark_modified();
	saves = 0;
	cheat_manager_save_game_specific_cheats(db);
	snprintf(p, sizeof(p), "%s/mGBA/Port Game.cht", db);
	CHECK(saves == 1 && !strcmp(saved, p));
	(void)i;
}

static void test_names(void)
{
	memset(&runloop_state, 0, sizeof(runloop_state));
	override_set[0] = override_set[1] = 0;
	strlcpy(runloop_state.runtime_content_path_basename,
		"/share/roms/snes/Super Mario Bros. (World)",
		sizeof(runloop_state.runtime_content_path_basename));
	runloop_path_set_names();
	CHECK(!strcmp(runloop_state.name.cheatfile,
		      "/share/roms/snes/Super Mario Bros. (World).cht"));

	strlcpy(runloop_state.runtime_content_path_basename,
		"/share/roms/nes/Game",
		sizeof(runloop_state.runtime_content_path_basename));
	runloop_path_set_names();
	CHECK(!strcmp(runloop_state.name.cheatfile,
		      "/share/roms/nes/Game.cht"));
}

static void test_bom(void)
{
	char buf[32] = "\xEF\xBB\xBF" "cheats = 1";
	char plain[32] = "cheats = 1";
	char middle[32] = "abc"
			   "\xEF\xBB\xBF" "def";

	x7_config_strip_bom(buf);
	CHECK(!strcmp(buf, "cheats = 1"));
	x7_config_strip_bom(plain);
	CHECK(!strcmp(plain, "cheats = 1"));
	x7_config_strip_bom(middle);
	CHECK(!strcmp(middle, "abc"
			      "\xEF\xBB\xBF" "def"));
	x7_config_strip_bom(NULL);
	{
		char short1[8] = "\xEF\xBB";
		x7_config_strip_bom(short1);
		CHECK(!strcmp(short1, "\xEF\xBB"));
	}
}

int main(int argc, char **argv)
{
	char tmpl[] = "/tmp/x7cheats.XXXXXX";
	char *base;

	(void)argc;
	(void)argv;
	test_whole_codes();
	base = mkdtemp(tmpl);
	CHECK(base != NULL);
	if (base) {
		test_paths(base);
		test_one_search(base);
		test_names();
		test_bom();
	}
	if (fails)
		printf("FAIL: %d check(s) failed\n", fails);
	else
		printf("ok: cheats: two places with collection endings, one search per game, whole codes, dots in names, BOM, save only when changed\n");
	return fails != 0;
}
