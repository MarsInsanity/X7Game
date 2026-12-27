/* The built-in arcade names: arcadedb.c with the committed arcade_db.h,
 * and gmeta.c for the metadata it fills (its other calls are stubbed
 * below). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "arcadedb.h"
#include "gamelist.h"
#include "games.h"
#include "gmeta.h"
#include "sysconf.h"

static int fails;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

/* ---- what gmeta.c and arcadedb.c call besides */

static struct gsystem test_sys[2];
static int test_nsys;

int games_nshown(void)
{
	return test_nsys;
}

const struct gsystem *games_get(int i)
{
	return i >= 0 && i < test_nsys ? &test_sys[i] : NULL;
}

/* arcadedb.c finds a system's cores by its folder */
const struct gsystem *games_sys_folder(const char *folder)
{
	int i;

	for (i = 0; i < test_nsys; i++)
		if (!strcmp(test_sys[i].folder, folder))
			return &test_sys[i];
	return NULL;
}

const struct ggame *games_list(int i, int *n)
{
	(void)i;
	*n = 0;
	return NULL;
}

/* no Favorites page here: every system is its own */
int games_is_favorites(int i)
{
	(void)i;
	return 0;
}

int games_real(int i, int g, int *ri, char *entry, size_t n)
{
	(void)i;
	(void)g;
	(void)ri;
	(void)entry;
	(void)n;
	return -1;
}

const struct gmeta *games_real_meta(int i, int g)
{
	(void)i;
	(void)g;
	return NULL;
}

void path_of(char *dst, size_t n, const char *path)
{
	snprintf(dst, n, "%s", path);
}

int sysconf_get_bool(const char *key, int def)
{
	(void)key;
	return def;
}

int sysconf_set_int(const char *key, int value)
{
	(void)key;
	(void)value;
	return 0;
}

int gamelist_desc(const char *base, const char *file, size_t klen, char *buf,
		  size_t n)
{
	(void)base;
	(void)file;
	(void)klen;
	(void)buf;
	(void)n;
	return -1;
}

int gamelist_desc_at(const char *base, uint32_t size, uint32_t off,
		     uint32_t len, char *buf, size_t n)
{
	(void)base;
	(void)size;
	(void)off;
	(void)len;
	(void)buf;
	(void)n;
	return -1;
}

/* ---- the tests */

static void test_known(void)
{
	struct arcade_info a;

	CHECK(arcadedb_find("fbalpha2012_cps1", "sf2", &a) == 0);
	CHECK(!strcmp(a.name, "Street Fighter II: The World Warrior"));
	CHECK(a.year == 1991 && !strcmp(a.maker, "Capcom"));
	CHECK(!strcmp(a.genre, "Fighting") && a.players == 2);
	CHECK(!a.is_clone && !a.is_bios && !a.parent[0]);
	CHECK(!strcmp(a.set, "sf2") && !strcmp(a.core, "fbalpha2012_cps1"));

	/* a clone keeps its region and revision */
	CHECK(arcadedb_find("fbalpha2012_cps1", "sf2ua", &a) == 0);
	CHECK(!strcmp(a.name,
		      "Street Fighter II: The World Warrior (910206 USA)"));
	CHECK(a.is_clone && !strcmp(a.parent, "sf2"));

	/* any case: a file copied from Windows may be SF2.ZIP */
	CHECK(arcadedb_find("fbalpha2012_cps1", "SF2UA", &a) == 0);
	CHECK(!strcmp(a.set, "sf2ua"));

	CHECK(arcadedb_find("fbalpha2012_neogeo", "mslug", &a) == 0);
	CHECK(!strcmp(a.name, "Metal Slug: Super Vehicle-001"));
	CHECK(a.year == 1996 && !strcmp(a.maker, "Nazca"));
	CHECK(!strcmp(a.genre, "Platform") && !a.is_bios);

	/* the BIOS: not a game (the core's "MVS system" of the same set
	 * name is not what the zip is) */
	CHECK(arcadedb_find("fbalpha2012_neogeo", "neogeo", &a) == 0);
	CHECK(a.is_bios);
	CHECK(!strcmp(a.name, "Neo Geo (BIOS)"));

	CHECK(arcadedb_find("fbalpha2012_cps2", "ssf2t", &a) == 0);
	CHECK(!strcmp(a.name, "Super Street Fighter II Turbo"));

	/* title case leaves an ordinal alone (not "2Nd") */
	CHECK(arcadedb_find("fbalpha2012_neogeo", "shocktr2", &a) == 0);
	CHECK(!strcmp(a.name, "Shock Troopers: 2nd Squad"));
}

/* MAME 2000: its driver list, the names of its GAME() lines, the genres of
 * its catver.ini; what MAME marks as not working is not in the table */
static void test_mame2000(void)
{
	static const char *const broken[] = { "tetris", "popeye", "tokio" };
	struct arcade_info a;
	int i;

	CHECK(arcadedb_find("mame2000", "dkong", &a) == 0);
	CHECK(!strcmp(a.name, "Donkey Kong"));
	CHECK(a.year == 1981 && !strncmp(a.maker, "Nintendo", 8));
	CHECK(!strcmp(a.genre, "Platform") && !a.players && !a.is_clone);
	CHECK(arcadedb_find("mame2000", "dkongjp", &a) == 0);
	CHECK(a.is_clone && !strcmp(a.parent, "dkong"));
	CHECK(strstr(a.name, "Donkey Kong (") == a.name);
	/* a Neo Geo game's parent there is a "container", not a set */
	CHECK(arcadedb_find("mame2000", "mslug", &a) == 0);
	CHECK(!a.is_clone && !a.parent[0]);
	for (i = 0; i < (int)(sizeof(broken) / sizeof(broken[0])); i++)
		CHECK(arcadedb_find("mame2000", broken[i], &a) == -1);
	/* a driver of its source that is not in the core (TESTDRIVER) */
	CHECK(arcadedb_find("mame2000", "metalb", &a) == -1);
}

/* the Neo Geo sets the core keeps in a ROM cache file: sprites + ADPCM-A
 * + ADPCM-B of NEO_CACHE_AUTO_MIN (60 MB) and up, as the core itself works
 * them out (mkarcade.py, neo_cache_bytes()); the launch frame says that
 * their first start takes up to a minute */
static void test_rom_cache(void)
{
	static const char *const big[] = {
		"kof98",	/* 80 MB */
		"mslugx",	/* 74 MB: the smallest of them */
		"kof97", "garou", "mslug5", "svc", "kof2003",
		"kf2k3pcb",	/* the PCB's own BIOS list: 144 MB */
		"lastbladsp",	/* a hack of 80 MB */
	};
	static const char *const small[] = {
		"mslug",	/* 24 MB */
		"kof96",	/* 42 MB */
		"aof",		/* the SWAPC rule: 16 MB */
		"kotm2",
		"pbobblenb",	/* its ADPCM-A size is the core's own */
		"neogeo",	/* the BIOS */
	};
	/* the first start's estimate (mkarcade.py neo_first_start_secs()):
	 * the fast build, plain and CMC-encrypted, and the slower one of
	 * bootlegs and hacks, plain and encrypted */
	static const struct { const char *set; int secs; } est[] = {
		{ "kof98", 20 }, { "mslugx", 20 }, { "kof2000", 40 },
		{ "garou", 40 }, { "kog", 55 }, { "kf2k3bl", 90 },
		{ "kf2k3pcb", 155 },	/* the most the row holds */
	};
	struct arcade_info a;
	int i, n, cache = 0;

	for (i = 0; i < (int)(sizeof(big) / sizeof(big[0])); i++) {
		CHECK(arcadedb_find("fbalpha2012_neogeo", big[i], &a) == 0);
		if (!a.rom_cache) {
			printf("FAIL: %s has no ROM cache\n", big[i]);
			fails++;
		}
	}
	for (i = 0; i < (int)(sizeof(est) / sizeof(est[0])); i++) {
		CHECK(arcadedb_find("fbalpha2012_neogeo", est[i].set, &a) == 0);
		if (a.rom_cache_secs != est[i].secs) {
			printf("FAIL: %s's first start: %d s, not %d s\n",
			       est[i].set, a.rom_cache_secs, est[i].secs);
			fails++;
		}
	}
	for (i = 0; i < (int)(sizeof(small) / sizeof(small[0])); i++) {
		CHECK(arcadedb_find("fbalpha2012_neogeo", small[i], &a) == 0);
		if (a.rom_cache) {
			printf("FAIL: %s has a ROM cache\n", small[i]);
			fails++;
		}
	}
	/* only the Neo Geo core has one */
	n = arcadedb_count();
	for (i = 0; i < n; i++) {
		CHECK(arcadedb_get(i, &a) == 0);
		if (a.rom_cache) {
			cache++;
			CHECK(!strcmp(a.core, "fbalpha2012_neogeo"));
			CHECK(a.rom_cache_secs >= 5 && a.rom_cache_secs <= 155);
		} else {
			CHECK(!a.rom_cache_secs);
		}
	}
	CHECK(cache == 97);	/* the core's e5a3800 */
}

static void test_miss(void)
{
	struct arcade_info a;
	const char *const fbneo[] = {
		"fbalpha2012_cps1", "fbalpha2012_cps2", "fbalpha2012_neogeo"
	};

	CHECK(arcadedb_find("fbalpha2012_cps1", "notaset", &a) == -1);
	CHECK(arcadedb_find("fbalpha2012_cps1", "", &a) == -1);
	CHECK(arcadedb_find("fbalpha2012_cps1", NULL, &a) == -1);
	CHECK(arcadedb_find("fbalpha2012_cps1",
			    "averyveryverylongnamethatisnoset", &a) == -1);
	CHECK(arcadedb_find("snes9x", "sf2", &a) == -1);
	CHECK(arcadedb_find(NULL, "sf2", &a) == -1);
	/* a set of another core */
	CHECK(arcadedb_find("fbalpha2012_neogeo", "sf2", &a) == -1);
	/* the first, last and just outside the table */
	CHECK(arcadedb_find("fbalpha2012_cps1", "0", &a) == -1);
	CHECK(arcadedb_find("fbalpha2012_neogeo", "zzzzzz", &a) == -1);
	/* a system of several cores finds it in any of them */
	CHECK(arcadedb_find_any(fbneo, 3, "mslug", &a) == 0);
	CHECK(!strcmp(a.core, "fbalpha2012_neogeo"));
	CHECK(arcadedb_find_any(fbneo, 3, "nope", &a) == -1);
	CHECK(arcadedb_find_any(fbneo, 0, "sf2", &a) == -1);
}

/* every row is found by its own lookup, and no two names of a core are
 * alike (not even in case) */
static void test_table(void)
{
	struct arcade_info a, b;
	int i, j, n = arcadedb_count(), bios = 0;

	CHECK(n > 700);
	CHECK(arcadedb_get(-1, &a) == -1 && arcadedb_get(n, &a) == -1);
	for (i = 0; i < n; i++) {
		struct arcade_info f;

		CHECK(arcadedb_get(i, &a) == 0);
		CHECK(a.name[0] && a.set[0]);
		CHECK(strlen(a.name) < ARCADE_NAME_MAX - 1);
		CHECK(arcadedb_find(a.core, a.set, &f) == 0 &&
		      !strcmp(f.name, a.name));
		if (a.is_clone)
			CHECK(a.parent[0] != 0);
		bios += a.is_bios;
		for (j = i + 1; j < n; j++) {
			CHECK(arcadedb_get(j, &b) == 0);
			if (strcmp(a.core, b.core))
				continue;
			if (!strcasecmp(a.name, b.name)) {
				printf("FAIL: %s: %s and %s are both \"%s\"\n",
				       a.core, a.set, b.set, a.name);
				fails++;
			}
		}
	}
	CHECK(bios == 1);	/* the Neo Geo BIOS, nothing else */
	{
		size_t rows, strings;

		arcadedb_bytes(&rows, &strings);
		CHECK(rows == (size_t)n * 28);	/* five 4-byte offsets */
		printf("table: %d sets, %zu bytes of rows + %zu bytes of strings\n",
		       n, rows, strings);
	}
}

static void game(struct ggame *g, const char *file, const char *name)
{
	memset(g, 0, sizeof(*g));
	snprintf(g->file, sizeof(g->file), "/share/roms/fbneo/%s", file);
	snprintf(g->name, sizeof(g->name), "%s", name);
	gmeta_clear(&g->meta);
}

/* the fallback over a scanned list: only what no gamelist entry covers */
static void test_apply(void)
{
	struct ggame g[5];
	const char *const cores[] = { "fbalpha2012_cps1", "fbalpha2012_neogeo" };

	game(&g[0], "sf2.zip", "sf2");
	game(&g[1], "mslug.zip", "My Metal Slug");
	g[1].meta.flags = GMETA_SCRAPED | GMETA_LISTED;	/* the gamelist's */
	g[1].meta.year = 2000;
	game(&g[2], "neogeo.zip", "neogeo");
	game(&g[3], "mygame.zip", "mygame");
	game(&g[4], "sf2ua.7z", "sf2ua");
	g[4].meta.flags = GMETA_SCRAPED;	/* a gamelist without it */
	CHECK(arcadedb_apply(cores, 2, g, 5) == 3);

	CHECK(!strcmp(g[0].name, "Street Fighter II: The World Warrior"));
	CHECK(g[0].meta.year == 1991);
	CHECK(!strcmp(g[0].meta.genre, "Fighting"));
	CHECK(!strcmp(g[0].meta.players, "1-2"));
	CHECK(!strcmp(g[0].meta.developer, "Capcom"));
	CHECK(!strcmp(g[0].meta.publisher, "Capcom"));
	CHECK(g[0].meta.rating == -1);
	CHECK(!(g[0].meta.flags & GMETA_NOTGAME));

	/* a real gamelist wins */
	CHECK(!strcmp(g[1].name, "My Metal Slug") && g[1].meta.year == 2000);

	/* the BIOS: a non-game for "Hide non-games" */
	CHECK(g[2].meta.flags & GMETA_NOTGAME);
	CHECK(gmeta_hides(&g[2].meta));		/* the switch is on by default */
	CHECK(!gmeta_hides(&g[0].meta));

	CHECK(!strcmp(g[3].name, "mygame") && g[3].meta.year == 0);

	/* a scraped folder's file it had no entry for: named, still
	 * "unscraped" for the other switch */
	CHECK(!strcmp(g[4].name,
		      "Street Fighter II: The World Warrior (910206 USA)"));
	CHECK(g[4].meta.flags == GMETA_SCRAPED);
}

/* the cores come from the system's systems.txt line */
static void test_apply_folder(void)
{
	struct ggame g[1];

	memset(test_sys, 0, sizeof(test_sys));
	snprintf(test_sys[0].folder, sizeof(test_sys[0].folder), "fbneo");
	snprintf(test_sys[0].emu[0], 32, "fbalpha2012_cps1");
	snprintf(test_sys[0].emu[1], 32, "fbalpha2012_cps2");
	snprintf(test_sys[0].emu[2], 32, "fbalpha2012_neogeo");
	test_sys[0].nemu = 3;
	snprintf(test_sys[1].folder, sizeof(test_sys[1].folder), "snes");
	snprintf(test_sys[1].emu[0], 32, "snes9x");
	test_sys[1].nemu = 1;
	test_nsys = 2;

	game(&g[0], "mslug.zip", "mslug");
	CHECK(arcadedb_apply_folder("fbneo", g, 1) == 1);
	CHECK(!strcmp(g[0].name, "Metal Slug: Super Vehicle-001"));

	game(&g[0], "mslug.zip", "mslug");
	CHECK(arcadedb_apply_folder("snes", g, 1) == 0);
	CHECK(!strcmp(g[0].name, "mslug"));
	CHECK(arcadedb_apply_folder("nosuchfolder", g, 1) == 0);
}

/* the real systems.txt, read the way games.c and x7-browser read it:
 * every line fits their buffers, and mame is the Arcade system on the
 * three FB Alpha cores and MAME 2000, which comes last: a set that several
 * run starts on FB Alpha's */
static struct gsystem file_sys[G_MAX_SYSTEMS];
static int file_nsys;

static void test_systems_txt(const char *path)
{
	char line[512];
	FILE *f = fopen(path, "r");
	int i, j, mame = -1, fbneo = -1;

	CHECK(f != NULL);
	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		char folder[32], emus[256], *name, *tok, *save;
		struct gsystem *s;
		int used;

		CHECK(strchr(line, '\n') != NULL);	/* not cut at 511 */
		if (line[0] == '#' || sscanf(line, "%31s %255s %n", folder, emus, &used) < 2)
			continue;
		CHECK(file_nsys < G_MAX_SYSTEMS - 1);
		if (file_nsys >= G_MAX_SYSTEMS - 1)
			break;
		/* nothing cut by the widths */
		CHECK(strlen(folder) < 31 && strlen(emus) < 255);
		s = &file_sys[file_nsys];
		memset(s, 0, sizeof(*s));
		snprintf(s->folder, sizeof(s->folder), "%s", folder);
		name = line + used;
		name[strcspn(name, "\r\n")] = 0;
		CHECK(name[0] && strlen(name) < sizeof(s->name));
		snprintf(s->name, sizeof(s->name), "%s", name);
		for (tok = strtok_r(emus, ",", &save); tok;
		     tok = strtok_r(NULL, ",", &save)) {
			CHECK(s->nemu < G_MAX_EMU && strlen(tok) < 32);
			if (s->nemu < G_MAX_EMU)
				snprintf(s->emu[s->nemu++], 32, "%s", tok);
		}
		if (!strcmp(folder, "mame"))
			mame = file_nsys;
		if (!strcmp(folder, "fbneo"))
			fbneo = file_nsys;
		file_nsys++;
	}
	fclose(f);
	for (i = 0; i < file_nsys; i++)
		for (j = i + 1; j < file_nsys; j++) {
			CHECK(strcmp(file_sys[i].folder, file_sys[j].folder));
			CHECK(strcmp(file_sys[i].name, file_sys[j].name));
		}
	CHECK(mame >= 0 && fbneo >= 0);
	if (mame < 0 || fbneo < 0)
		return;
	CHECK(!strcmp(file_sys[mame].name, "Arcade"));
	CHECK(file_sys[mame].nemu == 4);
	CHECK(!strcmp(file_sys[mame].emu[0], "fbalpha2012_cps1"));
	CHECK(!strcmp(file_sys[mame].emu[1], "fbalpha2012_cps2"));
	CHECK(!strcmp(file_sys[mame].emu[2], "fbalpha2012_neogeo"));
	CHECK(!strcmp(file_sys[mame].emu[3], "mame2000"));
	/* the folder for FB Alpha's sets, an honest and different name; what
	 * those cores don't know goes to MAME 2000 here too */
	CHECK(file_sys[fbneo].nemu == 4);
	CHECK(strstr(file_sys[fbneo].name, "FB Alpha") != NULL);
	for (i = 0; i < 4; i++) {
		CHECK(arcadedb_is_core(file_sys[mame].emu[i]));
		CHECK(!strcmp(file_sys[fbneo].emu[i], file_sys[mame].emu[i]));
	}
}

/* the mame folder: names from the table, each set on the core that runs
 * it, a set no core runs left as its file */
static void test_mame(void)
{
	const char *cores[G_MAX_EMU];
	struct arcade_info a;
	struct ggame g[6];
	int i, k, n = 0;

	for (i = 0; i < file_nsys; i++)
		if (!strcmp(file_sys[i].folder, "mame")) {
			test_sys[0] = file_sys[i];
			for (k = 0; k < file_sys[i].nemu; k++)
				cores[n++] = file_sys[i].emu[k];
		}
	CHECK(n == 4);
	if (n != 4)
		return;
	test_nsys = 1;
	game(&g[0], "sf2.zip", "sf2");
	game(&g[1], "ssf2t.zip", "ssf2t");
	game(&g[2], "mslug.zip", "mslug");
	game(&g[3], "neogeo.zip", "neogeo");
	game(&g[4], "tekken3.zip", "tekken3");	/* a newer MAME's */
	game(&g[5], "galaga.zip", "galaga");	/* MAME 2000 only */
	CHECK(arcadedb_apply_folder("mame", g, 6) == 5);
	CHECK(!strcmp(g[0].name, "Street Fighter II: The World Warrior"));
	CHECK(!strcmp(g[1].name, "Super Street Fighter II Turbo"));
	CHECK(!strcmp(g[2].name, "Metal Slug: Super Vehicle-001"));
	CHECK(g[3].meta.flags & GMETA_NOTGAME);
	CHECK(!strcmp(g[4].name, "tekken3") && g[4].meta.year == 0);
	CHECK(!strcmp(g[5].name, "Galaga") && g[5].meta.year == 1981);

	/* the core each one starts on, by the set: no trying in turn */
	CHECK(!arcadedb_find_any(cores, n, "sf2", &a) &&
	      !strcmp(a.core, "fbalpha2012_cps1"));
	CHECK(!arcadedb_find_any(cores, n, "ssf2t", &a) &&
	      !strcmp(a.core, "fbalpha2012_cps2"));
	CHECK(!arcadedb_find_any(cores, n, "mslug", &a) &&
	      !strcmp(a.core, "fbalpha2012_neogeo"));
	CHECK(!arcadedb_find_any(cores, n, "pacman", &a) &&
	      !strcmp(a.core, "mame2000"));
	CHECK(arcadedb_find_any(cores, n, "tekken3", &a) == -1);
#ifdef GMETA_UNSUPPORTED
	/* the mark for a set no core runs, also under a gamelist entry;
	 * none on what runs */
	CHECK(g[4].meta.flags & GMETA_UNSUPPORTED);
	CHECK(!(g[0].meta.flags & GMETA_UNSUPPORTED));
	CHECK(!(g[3].meta.flags & GMETA_UNSUPPORTED));
	CHECK(!(g[5].meta.flags & GMETA_UNSUPPORTED));
	game(&g[0], "tekken3.zip", "My Tekken");
	g[0].meta.flags = GMETA_SCRAPED | GMETA_LISTED;
	arcadedb_apply_folder("mame", g, 1);
	CHECK(!strcmp(g[0].name, "My Tekken"));
	CHECK(g[0].meta.flags == (GMETA_SCRAPED | GMETA_LISTED | GMETA_UNSUPPORTED));
	printf("checked with GMETA_UNSUPPORTED\n");
#endif

	/* the set name of a file */
	{
		char set[32];

		CHECK(!arcadedb_set_of("/share/roms/mame/sf2.zip", set, sizeof(set)) &&
		      !strcmp(set, "sf2"));
		CHECK(!arcadedb_set_of("mslug.7z", set, sizeof(set)) &&
		      !strcmp(set, "mslug"));
		CHECK(!arcadedb_set_of("/x/noext", set, sizeof(set)) &&
		      !strcmp(set, "noext"));
		CHECK(arcadedb_set_of("/x/.zip", set, sizeof(set)) == 0);
		CHECK(arcadedb_set_of("/x/", set, sizeof(set)) == -1);
		CHECK(arcadedb_set_of("/x/averyveryverylongnamethatisnoset.zip",
				      set, sizeof(set)) == -1);
	}
	test_nsys = 0;
}

int main(int argc, char **argv)
{
	test_known();
	test_mame2000();
	test_rom_cache();
	test_miss();
	test_table();
	test_apply();
	test_apply_folder();
	if (argc > 1) {
		test_systems_txt(argv[1]);
		test_mame();
	} else {
		printf("FAIL: no systems.txt given\n");
		fails++;
	}
	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}
