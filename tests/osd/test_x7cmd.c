/* The X7 command channel as it runs: the save-state slot range, the info
 * file's line safety (a bad path loses its own line, not the whole file),
 * x7_atomic.c's write, and write_status_files()/state_name() taken out of
 * the patched port.c (run-tests.sh makes pc_x7cmd.h).
 *
 * x7_cmd.c and x7_atomic.c are the patched sources themselves, linked in;
 * the paths the two extracted functions use are ours, so the test writes
 * nowhere near /run. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <unistd.h>

#include "x7_cmd.h"
#include "x7_atomic.h"

static char info_path[512], cheats_path[512];
#define X7_INFO_FILE info_path
#define X7_CHEATS_FILE cheats_path

/* port.c's, for the two extracted functions */
static char sstatesdir[MAXPATHLEN];
static char cheatsdir[MAXPATHLEN];
static char CdromId[64];

static const char *GetIsoFile(void) { return "game.cue"; }
static int cheat_cht_path(char *out, size_t len, int hint)
{
	(void)hint;
	snprintf(out, len, "%s", cheatsdir);
	return 0;
}
static int cheat_list_get(int index, int *on, const char **desc, void *arg)
{
	(void)index;
	(void)on;
	(void)desc;
	(void)arg;
	return -1;	/* no cheat file: the list is empty */
}

#include "pc_x7cmd.h"

static int fails;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

static void info_path_set(const char *p)
{
	snprintf(info_path, sizeof(info_path), "%s", p);
}

static void read_file(const char *path, char *out, size_t size)
{
	FILE *f = fopen(path, "r");
	size_t n = 0;

	if (f) {
		n = fread(out, 1, size - 1, f);
		fclose(f);
	}
	out[n] = '\0';
}

static void tmp_gone(const char *path)
{
	char tmp[600];

	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	CHECK(access(tmp, F_OK) != 0);
}

/* ---- SAVE_STATE_SLOT / LOAD_STATE_SLOT through the real line assembler */

static int got_slot, got_load, got_reset;

static void on_save(int slot) { got_slot = slot; got_load = 0; }
static void on_load(int slot) { got_slot = slot; got_load = 1; }
static void on_reset(void) { got_reset++; }

static const struct x7_cmd_ops ops = {
	on_save, on_load, NULL, NULL, on_reset, NULL, NULL
};

/* the slot the line ran, -1 = refused */
static int feed(const char *line)
{
	char buf[64];

	got_slot = -1;
	snprintf(buf, sizeof(buf), "%s\n", line);
	x7_cmd_feed(buf, strlen(buf), &ops);
	return got_slot;
}

static void test_slots(void)
{
	CHECK(feed("SAVE_STATE_SLOT 0") == 0);
	CHECK(feed("SAVE_STATE_SLOT 10") == 10);	/* the time's-up slot */
	CHECK(feed("SAVE_STATE_SLOT 99") == 99);
	CHECK(feed("LOAD_STATE_SLOT 99") == 99 && got_load == 1);
	CHECK(feed("SAVE_STATE_SLOT 100") == -1);
	CHECK(feed("LOAD_STATE_SLOT 1000") == -1);
	CHECK(feed("SAVE_STATE_SLOT 10x") == -1);
	CHECK(feed("SAVE_STATE_SLOT -1") == -1);
}

/* ---- RESET through the real line assembler ---------------------------- */

static void test_reset(void)
{
	got_reset = 0;
	CHECK(feed("RESET") == -1 && got_reset == 1);
	CHECK(feed("RESET ") == -1 && got_reset == 2);	/* trailing blank */
	CHECK(feed("RESET\t") == -1 && got_reset == 3);	/* tab is blank too */
	CHECK(feed("RESET 1") == -1 && got_reset == 3);	/* no arguments */
	CHECK(feed("RESETX") == -1 && got_reset == 3);	/* not a prefix match */
}

/* ---- last=: PCSX4All's answer at POWER, as RetroArch reports it ------- */

static void test_last(void)
{
	const char *t = getenv("X7_TEST_TMP");
	char path[512], got[1024];

	snprintf(path, sizeof(path), "%s/info-last", t);
	info_path_set(path);
	CHECK(x7_cmd_write_info(path, "pcsx4all",
		"/share/saves/psx/states/G.%d.sav", "/share/cheats") == 0);
	x7_cmd_write_last("save 99 ok");
	read_file(path, got, sizeof(got));
	CHECK(strstr(got, "emu=pcsx4all\n") != NULL);
	CHECK(strstr(got, "state=/share/saves/psx/states/G.%d.sav\n") != NULL);
	CHECK(strstr(got, "cheats=/share/cheats\n") != NULL);
	CHECK(strstr(got, "last=save 99 ok\n") != NULL);
	/* a later result replaces the line, it does not append another */
	x7_cmd_write_last("save 99 fail");
	read_file(path, got, sizeof(got));
	CHECK(strstr(got, "last=save 99 ok") == NULL);
	CHECK(strstr(got, "last=save 99 fail\n") != NULL);
	tmp_gone(path);
}

/* ---- the info file: one bad field costs its line only ----------------- */

static void test_info(void)
{
	const char *t = getenv("X7_TEST_TMP");
	char want[1024], got[1024];
	char path[512];

	snprintf(path, sizeof(path), "%s/info", t);
	info_path_set(path);

	/* the ordinary three lines */
	CHECK(x7_cmd_write_info(path, "pcsx4all",
				"/share/saves/psx/states/g.%d.sav",
				"/share/saves/psx/cheats/g") == 0);
	snprintf(want, sizeof(want),
		 "emu=pcsx4all\n"
		 "state=/share/saves/psx/states/g.%%d.sav\n"
		 "cheats=/share/saves/psx/cheats/g\n");
	read_file(path, got, sizeof(got));
	CHECK(strcmp(got, want) == 0);
	tmp_gone(path);

	/* a newline in the cheat path drops cheats=, the state line stays */
	CHECK(x7_cmd_write_info(path, "pcsx4all",
				"/share/saves/psx/states/g.%d.sav",
				"/share/saves/ps\nx/cheats/g") == 0);
	snprintf(want, sizeof(want),
		 "emu=pcsx4all\n"
		 "state=/share/saves/psx/states/g.%%d.sav\n");
	read_file(path, got, sizeof(got));
	CHECK(strcmp(got, want) == 0);
	tmp_gone(path);

	/* and the other way round: no state line, the cheats line stays */
	CHECK(x7_cmd_write_info(path, "pcsx4all",
				"/share/saves/ps\nx/states/g.%d.sav",
				"/share/saves/psx/cheats/g") == 0);
	snprintf(want, sizeof(want),
		 "emu=pcsx4all\n"
		 "cheats=/share/saves/psx/cheats/g\n");
	read_file(path, got, sizeof(got));
	CHECK(strcmp(got, want) == 0);

	/* no state at all: the other two lines are still written */
	CHECK(x7_cmd_write_info(path, "pcsx4all", NULL,
				"/share/saves/psx/cheats/g") == 0);
	snprintf(want, sizeof(want),
		 "emu=pcsx4all\n"
		 "cheats=/share/saves/psx/cheats/g\n");
	read_file(path, got, sizeof(got));
	CHECK(strcmp(got, want) == 0);
	tmp_gone(path);
}

/* ---- x7_atomic.c ------------------------------------------------------ */

static void test_atomic(void)
{
	const char *t = getenv("X7_TEST_TMP");
	char path[512], tmp[600], got[64];
	FILE *f;

	snprintf(path, sizeof(path), "%s/atomic", t);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);

	/* a leftover temporary is truncated, not appended to */
	f = fopen(tmp, "w");
	CHECK(f != NULL);
	if (f) {
		fputs("a much longer leftover of a crashed write", f);
		fclose(f);
	}
	f = x7_atomic_open(path, tmp, sizeof(tmp));
	CHECK(f != NULL);
	if (f) {
		fputs("new", f);
		CHECK(x7_atomic_finish(f, tmp, path) == 0);
	}
	read_file(path, got, sizeof(got));
	CHECK(strcmp(got, "new") == 0);
	CHECK(access(tmp, F_OK) != 0);

	/* a directory that is not there: no open, and a commit removes the
	 * temporary instead of leaving it behind */
	snprintf(tmp, sizeof(tmp), "%s/atomic2.tmp", t);
	f = x7_atomic_open(path, tmp, sizeof(tmp));
	CHECK(f != NULL);
	if (f) {
		fputs("x", f);
		fclose(f);
	}
	snprintf(path, sizeof(path), "%s/no/such/dir/file", t);
	CHECK(x7_atomic_commit(tmp, path) != 0);
	CHECK(access(tmp, F_OK) != 0);
	CHECK(x7_atomic_finish(NULL, tmp, path) != 0);
	/* a name that cannot fit is refused, never cut */
	CHECK(x7_atomic_tmpname(path, got, 8) != 0);
}

/* ---- write_status_files(): the state line and the cheat path separately */

static void test_status(void)
{
	const char *t = getenv("X7_TEST_TMP");
	char path[512], want[1024], got[1024];

	snprintf(path, sizeof(path), "%s/info", t);
	info_path_set(path);
	snprintf(cheats_path, sizeof(cheats_path), "%s/cheats", t);
	snprintf(sstatesdir, sizeof(sstatesdir), "%s/states", t);
	snprintf(cheatsdir, sizeof(cheatsdir), "%s/cheats", t);
	snprintf(CdromId, sizeof(CdromId), "g");

	/* a good path: both lines */
	write_status_files();
	snprintf(want, sizeof(want),
		 "emu=pcsx4all\n"
		 "state=%s/states/g.%%d.sav\n"
		 "cheats=%s/cheats\n", t, t);
	read_file(path, got, sizeof(got));
	CHECK(strcmp(got, want) == 0);

	/* the cheat folder's name has a newline: the cheats= line goes, the
	 * state= line is still there (the whole file used to be suppressed) */
	snprintf(cheatsdir, sizeof(cheatsdir), "%s/che\nats", t);
	write_status_files();
	snprintf(want, sizeof(want),
		 "emu=pcsx4all\n"
		 "state=%s/states/g.%%d.sav\n", t);
	read_file(path, got, sizeof(got));
	CHECK(strcmp(got, want) == 0);

	/* the state folder's name has one: the file is still rewritten, so
	 * the frontend sees no state pattern rather than the last game's */
	snprintf(cheatsdir, sizeof(cheatsdir), "%s/cheats", t);
	snprintf(sstatesdir, sizeof(sstatesdir), "%s/sta\ntes", t);
	write_status_files();
	snprintf(want, sizeof(want),
		 "emu=pcsx4all\n"
		 "cheats=%s/cheats\n", t);
	read_file(path, got, sizeof(got));
	CHECK(strcmp(got, want) == 0);
}

/* ---- state_name(): a cut name must fail, not name another game's state */

static void test_state_name(void)
{
	char out[512], long_dir[512];

	snprintf(sstatesdir, sizeof(sstatesdir), "/share/saves/psx/states");
	snprintf(CdromId, sizeof(CdromId), "SLUS_000.01");
	CHECK(state_name(out, sizeof(out), 7) == 0);
	CHECK(strcmp(out, "/share/saves/psx/states/SLUS_000.01.7.sav") == 0);

	/* too small for the name: -1, not a shorter (another game's) name */
	CHECK(state_name(out, 12, 7) == -1);
	CHECK(state_name(out, 0, 7) == -1);

	memset(long_dir, 'a', sizeof(long_dir) - 1);
	long_dir[sizeof(long_dir) - 1] = '\0';
	snprintf(sstatesdir, sizeof(sstatesdir), "%s", long_dir);
	CHECK(state_name(out, sizeof(out), 7) == -1);
	snprintf(sstatesdir, sizeof(sstatesdir), "/share/saves/psx/states");
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: %s <temp dir>\n", argv[0]);
		return 2;
	}
	setenv("X7_TEST_TMP", argv[1], 1);

	test_slots();
	test_reset();
	test_last();
	test_info();
	test_atomic();
	test_status();
	test_state_name();

	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}
