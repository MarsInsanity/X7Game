/* PCSX4All's cheat file loader (the fork's src/cheat.c, with the package's
 * patches applied), run for real against stubbed PSX memory: both its own
 * <disc ID>.txt (a file saved by Windows Notepad keeps its first cheat,
 * CRLF and leading blanks work, bad lines are skipped) and the collection's
 * X7DATA/cheats/psx/<game>.cht, and a damaged file never stops anything. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cheat.h"

char CdromId[10] = "TESTID";
char cheatsdir[512];
static const char *test_iso = "/share/roms/psx/Test Game.cue";
const char *GetIsoFile(void) { return test_iso; }
static unsigned ticks = 1000000;
unsigned get_ticks(void) { return ticks; }
unsigned short pad_read(int num) { (void)num; return 0; }

static uint8_t ram[2 << 20];
void psxMemWrite8(uint32_t mem, uint8_t value) { ram[mem & 0x1fffff] = value; }
void psxMemWrite16(uint32_t mem, uint16_t value)
{
	mem &= 0x1fffff;
	ram[mem] = (uint8_t)value;
	ram[mem ^ 1] = (uint8_t)(value >> 8);
}
uint8_t psxMemRead8(uint32_t mem) { return ram[mem & 0x1fffff]; }
uint16_t psxMemRead16(uint32_t mem)
{
	mem &= 0x1fffff;
	return (uint16_t)(ram[mem] | (ram[mem ^ 1] << 8));
}

static int fails;
#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

static void put_file(const char *name, const void *data, size_t n)
{
	char path[600];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", cheatsdir, name);
	f = fopen(path, "wb");
	CHECK(f != NULL);
	if (f) {
		fwrite(data, 1, n, f);
		fclose(f);
	}
}

static void test_basic(const char *dir)
{
	static const char txt[] =
		"#Infinite HP\n"
		"80010000 0077\n"
		"80010002 0001\n"
		"\n"
		"#Have lives\n"
		"30010010 0063\n";
	const cheat_t *c;

	snprintf(cheatsdir, sizeof(cheatsdir), "%s", dir);
	put_file("TESTID.txt", txt, sizeof(txt) - 1);
	cheat_load();
	c = cheat_get();
	CHECK(c != NULL && c->num_entries == 2);
	if (c && c->num_entries == 2) {
		CHECK(!strcmp(c->entries[0].name + 2, "Infinite HP"));
		CHECK(c->entries[0].num_lines == 2);
		CHECK(c->entries[1].num_lines == 1);
		CHECK(c->entries[0].user_enabled == 0);
		/* off at first: applying writes nothing */
		memset(ram, 0, sizeof(ram));
		ticks = 1000000;
		cheat_apply();
		CHECK(ram[0x10000] == 0 && ram[0x10010] == 0);
		/* switched on in the menu, applied by the next interval */
		cheat_toggle(0);
		ticks = 5000000;
		cheat_apply();
		CHECK(ram[0x10000] == 0x77 && ram[0x10001] == 0x00);
		CHECK(ram[0x10002] == 0x01 && ram[0x10003] == 0x00);
		CHECK(ram[0x10010] == 0);
		/* switched off again */
		cheat_toggle(0);
		ram[0x10000] = 0;
		ticks = 9000000;
		cheat_apply();
		CHECK(ram[0x10000] == 0);
	}
	cheat_unload();
}

static void test_bom(const char *dir)
{
	static const char txt[] =
		"\xEF\xBB\xBF" "#BOM cheat\n"
		"80010000 0077\n";
	const cheat_t *c;

	snprintf(cheatsdir, sizeof(cheatsdir), "%s", dir);
	put_file("TESTID.txt", txt, sizeof(txt) - 1);
	cheat_load();
	c = cheat_get();
	CHECK(c != NULL && c->num_entries == 1);
	if (c && c->num_entries == 1) {
		CHECK(!strcmp(c->entries[0].name + 2, "BOM cheat"));
		CHECK(c->entries[0].num_lines == 1);
		cheat_toggle(0);
		memset(ram, 0, sizeof(ram));
		ticks = 13000000;
		cheat_apply();
		CHECK(ram[0x10000] == 0x77);
	}
	cheat_unload();
}

static void test_damaged(const char *dir)
{
	static const char txt[] =
		"\r\n"
		"80010000 0077\n"		/* before any name: dropped */
		"#Crlf entry\r\n"
		"\t 80010000 0077\r\n"		/* leading blanks */
		"garbage line here\n"
		"#No codes\n"
		"#Last entry\n"
		"ZZZZZZZZ 0077\n";		/* not hex: dropped */
	const cheat_t *c;

	snprintf(cheatsdir, sizeof(cheatsdir), "%s", dir);
	put_file("TESTID.txt", txt, sizeof(txt) - 1);
	cheat_load();
	c = cheat_get();
	CHECK(c != NULL && c->num_entries == 3);
	if (c && c->num_entries == 3) {
		CHECK(!strcmp(c->entries[0].name + 2, "Crlf entry"));
		CHECK(c->entries[0].num_lines == 1);
		CHECK(!strcmp(c->entries[1].name + 2, "No codes"));
		CHECK(c->entries[1].num_lines == 0);
		CHECK(!strcmp(c->entries[2].name + 2, "Last entry"));
		CHECK(c->entries[2].num_lines == 0);
	}
	cheat_unload();

	/* an empty file and a missing one: no cheats, nothing to crash */
	put_file("TESTID.txt", "", 0);
	cheat_load();
	c = cheat_get();
	CHECK(c == NULL || c->num_entries == 0);
	cheat_unload();

	{
		char path[600];

		snprintf(path, sizeof(path), "%s/TESTID.txt", dir);
		unlink(path);
	}
	snprintf(cheatsdir, sizeof(cheatsdir), "%s", dir);
	cheat_load();
	c = cheat_get();
	CHECK(c == NULL);
	cheat_unload();

	/* an M code is marked and stays on (cannot be toggled) */
	{
		static const char m[] = "#Master code\nC0000000 0000\n";
		put_file("TESTID.txt", m, sizeof(m) - 1);
		cheat_load();
		c = cheat_get();
		/* (user_enabled is a 2-bit field: 2 reads as -2 on GCC, so
		 * "not 0, not 1" is what the code and menu go by) */
		CHECK(c != NULL && c->num_entries == 1 &&
		      c->entries[0].user_enabled != 0 &&
		      !(c->entries[0].user_enabled == 1) &&
		      c->entries[0].name[0] == 'M');
		if (c && c->num_entries == 1) {
			cheat_toggle(0);
			CHECK(c->entries[0].user_enabled != 0 &&
			      !(c->entries[0].user_enabled == 1) &&
			      c->entries[0].name[0] == 'M');
		}
		cheat_unload();
	}
}

static void put_in(const char *path, const void *data, size_t n)
{
	FILE *f = fopen(path, "wb");

	CHECK(f != NULL);
	if (f) {
		fwrite(data, 1, n, f);
		fclose(f);
	}
}

static void mkdir_in(const char *dir, const char *sub)
{
	char p[600];

	snprintf(p, sizeof(p), "%s/%s", dir, sub);
	mkdir(p, 0755);
}

static void test_cht(const char *dir)
{
	static const char cht[] =
		"\xEF\xBB\xBF" "cheats = 4000000000\n"
		"\n"
		"cheat0_desc = \"Infinite health\"\n"
		"cheat0_code = \"80010000+0077+80010002+0001\"\n"
		"cheat0_enable = true\n"
		"\n"
		"cheat1_desc = \"Lives\"\n"
		"cheat1_code = \" 30010010+0063 + D00B7328+???? \"\n"
		"cheat1_enable = false\n";
	char path[600], hint[600];
	const cheat_t *c;

	mkdir_in(dir, "cheats");
	mkdir_in(dir, "cheats/psx");
	snprintf(path, sizeof(path), "%s/cheats/psx", dir);
	snprintf(hint, sizeof(hint), "%s/%s", path, "Test Game.cht");

	/* no .txt, no .cht: hint names X7DATA/cheats/psx/<game>.cht */
	cheat_cht_path(path, sizeof(path), 1);
	CHECK(!strcmp(path, hint));
	cheat_load();
	CHECK(cheat_get() == NULL);

	/* collection's ending, with BOM, huge cheats number and a bad code */
	snprintf(path, sizeof(path), "%s/cheats/psx/Test Game (GameShark).cht", dir);
	put_in(path, cht, sizeof(cht) - 1);
	cheat_cht_path(path, sizeof(path), 1);
	CHECK(strstr(path, "Test Game (GameShark).cht") != NULL);
	cheat_load();
	c = cheat_get();
	CHECK(c != NULL && c->num_entries == 2);
	if (c && c->num_entries == 2) {
		CHECK(!strcmp(c->entries[0].name + 2, "Infinite health") &&
		      c->entries[0].user_enabled == 1 &&
		      c->entries[0].num_lines == 2);
		CHECK(c->entries[0].lines[0].code1 == 0x80010000u &&
		      c->entries[0].lines[0].code2 == 0x0077);
		CHECK(c->entries[0].lines[1].code1 == 0x80010002u &&
		      c->entries[0].lines[1].code2 == 0x0001);
		CHECK(!strcmp(c->entries[1].name + 2, "Lives") &&
		      c->entries[1].user_enabled == 0 &&
		      c->entries[1].num_lines == 1);
		memset(ram, 0, sizeof(ram));
		ticks = 20000000;
		cheat_apply();
		CHECK(ram[0x10000] == 0x77 && ram[0x10002] == 0x01 &&
		      ram[0x10010] == 0);
	}
	cheat_unload();

	/* .txt wins when both exist */
	snprintf(cheatsdir, sizeof(cheatsdir), "%s/system/pcsx4all/cheats", dir);
	snprintf(path, sizeof(path), "%s/system/pcsx4all/cheats/TESTID.txt", dir);
	static const char txt[] = "#From txt\n301F0000 0077\n";
	put_in(path, txt, sizeof(txt) - 1);
	cheat_load();
	c = cheat_get();
	CHECK(c != NULL && c->num_entries == 1 &&
	      !strcmp(c->entries[0].name + 2, "From txt"));
	cheat_unload();
	unlink(path);
	snprintf(path, sizeof(path), "%s/cheats/psx/Test Game (GameShark).cht", dir);
	unlink(path);

	/* a damaged 0-byte .cht and a folder with the name: no crash */
	snprintf(path, sizeof(path), "%s/cheats/psx/Test Game.cht", dir);
	put_in(path, "", 0);
	cheat_load();
	CHECK(cheat_get() == NULL);
	cheat_unload();
	unlink(path);
	mkdir(path, 0755);
	cheat_load();
	CHECK(cheat_get() == NULL);
	cheat_unload();
	rmdir(path);
}

int main(int argc, char **argv)
{
	char tmpl[] = "/tmp/x7pccheat.XXXXXX";
	char *dir = mkdtemp(tmpl);
	char cfg[600];

	(void)argc;
	(void)argv;
	CHECK(dir != NULL);
	if (dir) {
		snprintf(cfg, sizeof(cfg), "%s/system/pcsx4all", dir);
		setenv("PCSX4ALL_CONFIG_DIR", cfg, 1);
		mkdir_in(dir, "system");
		mkdir_in(dir, "system/pcsx4all");
		mkdir_in(dir, "system/pcsx4all/cheats");
		test_basic(dir);
		test_bom(dir);
		test_damaged(dir);
		{
			char old[600];

			snprintf(old, sizeof(old), "%s/TESTID.txt", dir);
			unlink(old);
		}
		test_cht(dir);
	}
	if (fails)
		printf("FAIL: %d check(s) failed\n", fails);
	else
		printf("ok: PCSX4All's cheat files: BOM, CRLF, damaged, .txt and .cht in X7DATA/cheats/psx\n");
	return fails != 0;
}
