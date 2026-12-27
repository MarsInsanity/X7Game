/* PCSX4All's half of the emulator session: x7_cmd.c and x7_atomic.c are the
 * patched sources linked in; write_status_files(), run_state(), the two
 * command tables, the emulator menu's way in and the Reset are taken out of
 * the patched port.c (run-tests.sh makes pc_port.h). It leaves in <out dir>:
 * the info files (pc-*.info), the rule's answers (rule-pc), what each pattern
 * stands for (names-pc) and whether it takes the lines in <sent lines>.
 *
 *   pc_writer <out dir> <sent lines>
 */
#define _GNU_SOURCE
#include <stdbool.h>
#include <stdint.h>
#include <sys/param.h>

#include "session.h"
#include "x7_cmd.h"
#include "x7_atomic.h"

static char info_path[600], cheats_path[600];
#define X7_INFO_FILE info_path
#define X7_CHEATS_FILE cheats_path

static char sstatesdir[MAXPATHLEN], cheatsdir[MAXPATHLEN], CdromId[64];

/* the cheats */
typedef struct { char name[37]; int user_enabled; } cheat_entry_t;
typedef struct { int num_entries; cheat_entry_t *entries; } cheat_t;
static cheat_entry_t entries[2];
static cheat_t cheat_list = { 2, entries };
static const cheat_t *cheat_get(void) { return &cheat_list; }
static void cheat_toggle(int i) { entries[i].user_enabled ^= 1; }
static void cheat_load(void) {}

/* the console */
static struct { uint32_t cycle, io_cycle_counter; } psxRegs;
static struct { int AnalogMode, HLE; } Config;
static unsigned int x7_reset_pending;
static int analog_at_start, emu_running;
static int save_fails, load_fails, card_busy, ran;
static int state_load(int slot) { (void)slot; ran++; return load_fails ? -1 : 0; }
/* a load that waits until the CPU is left: tests/osd/test_reset.c has it */
static int wait_slot = -1, hle_own = -1;
static void load_outside(void) {}
static int state_save(int slot) { (void)slot; ran++; return save_fails ? -1 : 0; }
static void sioSyncMcds(void) {}
static int sioMcdBusy(void) { return card_busy; }
static void pl_pause(void) {}
static void pl_resume(void) {}
static void CDR_stop(void) {}
static void SPU_clear_running(void) {}
static const char *GetIsoFile(void) { return "game.cue"; }
static int cheat_cht_path(char *out, size_t len, int hint)
{
	(void)hint;
	snprintf(out, len, "%s", cheatsdir);
	return 0;
}
static void check_spec_bios(void) {}
static void psxReset(void) {}
static int LoadCdrom(void) { return 0; }
static void CheckforCDROMid_applyhacks(void) {}
static void x7_vout_invalidate(void) {}
static uint32_t x7_input_poll(void) { return 0; }
static uint_fast8_t in_game_menu, menu_leave, menu_idle;
static uint32_t menu_suppress, game_suppress, prev_held;
static void cmd_osd(int kind, int percent) { (void)kind; (void)percent; }

/* the emulator's own menu: a line arrives while it is up */
static const char *during_menu;
static void line_in_menu(void);
static int GameMenu(void)
{
	line_in_menu();
	return 0;
}

#include "pc_port.h"

static void line_in_menu(void)
{
	if (during_menu) {
		const char *l = during_menu;

		during_menu = NULL;
		x7_cmd_feed(l, strlen(l), &menu_cmd_ops);
	}
}

static const char *out_dir;
static FILE *rule, *names;

static void send(const char *line)
{
	x7_cmd_feed(line, strlen(line), &cmd_ops);
}

/* pad_update(): what was held back */
static void frames(int n)
{
	while (n--)
		x7_cmd_poll_states(&state_ops);
}

/* a game started, as main() does it */
static void start(const char *states, const char *cheats, const char *id)
{
	save_fails = load_fails = card_busy = 0;
	x7_cmd_reset_states();
	snprintf(sstatesdir, sizeof(sstatesdir), "%s", states);
	snprintf(cheatsdir, sizeof(cheatsdir), "%s", cheats);
	snprintf(CdromId, sizeof(CdromId), "%s", id);
	x7_cmd_hold_states();
	write_status_files();
	x7_cmd_game_started();
}

static size_t info(char *buf, size_t n)
{
	FILE *f = fopen(info_path, "r");
	size_t got = 0;

	if (f) {
		got = fread(buf, 1, n - 1, f);
		fclose(f);
	}
	buf[got] = 0;
	return got;
}

static void keep(const char *name)
{
	char to[600], buf[4096];
	size_t n = info(buf, sizeof(buf));
	FILE *f;

	snprintf(to, sizeof(to), "%s/%s.info", out_dir, name);
	f = fopen(to, "w");
	if (!n || !f || fwrite(buf, 1, n, f) != n || fclose(f)) {
		fprintf(stderr, "no info file for %s\n", name);
		exit(2);
	}
}

static const char *last_line(void)
{
	static char buf[4096], val[64];
	char *p;

	info(buf, sizeof(buf));
	p = strstr(buf, "\nlast=");
	if (!p)
		return "-";
	p += 6;
	p[strcspn(p, "\n")] = 0;
	snprintf(val, sizeof(val), "%.60s", p);
	return val;
}

static void answer(const char *what, int save, int slot)
{
	char ok[32], fail[32];
	const char *l = last_line();

	snprintf(ok, sizeof(ok), "%s %d ok", save ? "save" : "load", slot);
	snprintf(fail, sizeof(fail), "%s %d fail", save ? "save" : "load", slot);
	fprintf(rule, "pcsx4all | %s | ran=%d last=%s | %s\n", what, ran, l,
		!strcmp(l, ok) || !strcmp(l, fail) ? "KEPT" : "BROKEN");
}

/* a command table that only counts */
static int taken;
static void probe_slot(int slot) { (void)slot; taken++; }
static void probe_line(void) { taken++; }
static void probe_pair(int a, int b) { (void)a; (void)b; taken++; }
static const struct x7_cmd_ops probe = {
	.save_state = probe_slot,
	.load_state = probe_slot,
	.menu_toggle = probe_line,
	.cheat_set = probe_pair,
	.reset = probe_line,
	.osd = probe_pair,
};

#define STATES	"/share/saves/psx/states"
#define CHEATS	"/share/system/pcsx4all/cheats"
#define ID	"SLUS00001"

static void fixtures(const char *tag, const char *states, const char *id)
{
	static const int slots[] = { 0, 1, 10, 99 };
	char name[64], pattern[MAXPATHLEN * 2], file[MAXPATHLEN * 2];
	size_t i;

	start(states, CHEATS, id);
	snprintf(name, sizeof(name), "pc-%s-start", tag);
	keep(name);
	send("SAVE_STATE_SLOT 99\n");
	snprintf(name, sizeof(name), "pc-%s-saved-ok", tag);
	keep(name);
	start(states, CHEATS, id);
	save_fails = 1;
	send("SAVE_STATE_SLOT 99\n");
	snprintf(name, sizeof(name), "pc-%s-saved-fail", tag);
	keep(name);
	start(states, CHEATS, id);
	send("LOAD_STATE_SLOT 99\n");
	snprintf(name, sizeof(name), "pc-%s-loaded", tag);
	keep(name);
	if (x7_cmd_state_pattern(pattern, sizeof(pattern), states, id))
		return;
	for (i = 0; i < sizeof(slots) / sizeof(slots[0]); i++) {
		if (state_name(file, sizeof(file), slots[i]))
			return;
		fprintf(names, "%s\t%d\t%s\t%s\n", tag, slots[i], pattern, file);
	}
}

int main(int argc, char **argv)
{
	static char long_dir[700];
	char path[600], line[128], cheats[600];
	FILE *f;
	int i;

	if (argc != 3)
		return 2;
	out_dir = argv[1];
	snprintf(info_path, sizeof(info_path), "%s/pc.info.live", out_dir);
	snprintf(cheats_path, sizeof(cheats_path), "%s/pc.cheats.live", out_dir);
	snprintf(path, sizeof(path), "%s/rule-pc", out_dir);
	rule = fopen(path, "w");
	snprintf(path, sizeof(path), "%s/names-pc", out_dir);
	names = fopen(path, "w");
	if (!rule || !names)
		return 2;
	snprintf(entries[0].name, sizeof(entries[0].name), "  Infinite HP");
	snprintf(entries[1].name, sizeof(entries[1].name), "* Moon jump");
	entries[1].user_enabled = 1;

	fixtures("plain", STATES, ID);
	fixtures("child", "/share/saves-child/psx/states", ID);
	fixtures("spaces", "/share/saves/My PS1 games/states", ID);
	fixtures("percent", "/share/saves/100% psx %d/states", ID);
	fixtures("noid", STATES, "");

	/* with the game's own cheat file rather than the folder */
	snprintf(cheats, sizeof(cheats), "%s/cheats", out_dir);
	snprintf(path, sizeof(path), "%s/%s.txt", cheats, ID);
	mkdir(cheats, 0700);
	f = fopen(path, "w");
	if (!f || fclose(f))
		return 2;
	start(STATES, cheats, ID);
	keep("pc-cheatfile-start");
	/* a state folder too long for the writer's field */
	memset(long_dir, 'd', sizeof(long_dir) - 1);
	memcpy(long_dir, "/share/", 7);
	start(long_dir, CHEATS, ID);
	keep("pc-cut-start");

	/* ---- once the info file is there, a command is not lost ---- */
	x7_cmd_reset_states();
	x7_cmd_hold_states();		/* the BIOS is booting */
	snprintf(sstatesdir, sizeof(sstatesdir), "%s", STATES);
	write_status_files();		/* main(): the file, then the flag */
	ran = 0;
	send("LOAD_STATE_SLOT 99\n");
	x7_cmd_game_started();
	frames(1);
	answer("load sent when the file appears, before game_started", 0, 99);

#define CASE(what, save, slot, ...) do { \
		start(STATES, CHEATS, ID); \
		ran = 0; \
		__VA_ARGS__; \
		answer(what, save, slot); \
	} while (0)

	CASE("save 99 that works", 1, 99, send("SAVE_STATE_SLOT 99\n"));
	CASE("save 99 whose file cannot be written", 1, 99,
	     save_fails = 1, send("SAVE_STATE_SLOT 99\n"));
	CASE("load 99 that works", 0, 99, send("LOAD_STATE_SLOT 99\n"));
	CASE("load 99 that fails", 0, 99,
	     load_fails = 1, send("LOAD_STATE_SLOT 99\n"));
	CASE("save 1, memory card busy for a moment", 1, 1,
	     card_busy = 1, send("SAVE_STATE_SLOT 1\n"), frames(10),
	     card_busy = 0, frames(1));
	CASE("save 1, memory card busy past the grace", 1, 1,
	     card_busy = 1, send("SAVE_STATE_SLOT 1\n"), frames(5000),
	     card_busy = 0, frames(5));
	CASE("save with the queue full", 1, 77,
	     card_busy = 1,
	     ({ for (i = 0; i < STATE_QUEUE_MAX; i++)
			send("SAVE_STATE_SLOT 1\n"); }),
	     send("SAVE_STATE_SLOT 77\n"), card_busy = 0,
	     frames(STATE_QUEUE_MAX + 2));
	/* MENU_TOGGLE is still being run while the menu reads: the first
	 * line it reads is glued onto it */
	CASE("save 1, the first line written while the emulator's menu is open",
	     1, 1,
	     during_menu = "SAVE_STATE_SLOT 1\n", send("MENU_TOGGLE\n"));
	CASE("save 1, a later line while the emulator's menu is open", 1, 1,
	     during_menu = "X7_OSD volume 50\nSAVE_STATE_SLOT 1\n",
	     send("MENU_TOGGLE\n"));
	CASE("failed save, a later line while the emulator's menu is open", 1, 1,
	     save_fails = 1,
	     during_menu = "X7_OSD volume 50\nSAVE_STATE_SLOT 1\n",
	     send("MENU_TOGGLE\n"));
	CASE("load 1, a later line while the emulator's menu is open", 0, 1,
	     during_menu = "X7_OSD volume 50\nLOAD_STATE_SLOT 1\n",
	     send("MENU_TOGGLE\n"));
	CASE("save 1, then the emulator's menu opened and closed", 1, 1,
	     send("SAVE_STATE_SLOT 1\n"), send("MENU_TOGGLE\n"));
	CASE("save 1, then CHEAT_SET", 1, 1,
	     send("SAVE_STATE_SLOT 1\n"), send("CHEAT_SET 0 1\n"),
	     cmd_batch_end());
	CASE("save 1 queued, Reset, card free", 1, 1,
	     card_busy = 1, send("SAVE_STATE_SLOT 1\n"), send("RESET\n"),
	     card_busy = 0, x7_reset_perform());
	CASE("save 1 queued, Reset, card still busy", 1, 1,
	     card_busy = 1, send("SAVE_STATE_SLOT 1\n"), send("RESET\n"),
	     x7_reset_perform(), card_busy = 0, frames(5));
	CASE("load 1 queued, Reset", 0, 1,
	     card_busy = 1, send("LOAD_STATE_SLOT 1\n"), send("RESET\n"),
	     card_busy = 0, x7_reset_perform(), frames(5));

	/* ---- every line the three senders write is one it takes ---- */
	f = fopen(argv[2], "r");
	if (!f)
		return 2;
	while (fgets(line, sizeof(line), f)) {
		taken = 0;
		x7_cmd_feed(line, strlen(line), &probe);
		printf("%s %s", taken == 1 ? "takes" : "REFUSES", line);
	}
	fclose(f);
	fclose(rule);
	fclose(names);
	return 0;
}
