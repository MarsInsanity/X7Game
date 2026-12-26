/* RetroArch's half of the emulator session (patch 0002): everything from the
 * command handlers to command_x7_frame(), taken out of the patched command.c,
 * and runloop_get_savestate_path() out of runloop.c (run-tests.sh makes
 * ra_*.h), run against a stubbed RetroArch. X7_RUN_DIR is given on the
 * compile line. It leaves in <out dir>: the info files (ra-*.info), the rule's
 * answers (rule-ra) and what each pattern stands for (names-ra).
 *
 *   ra_writer <out dir>
 */
#define _GNU_SOURCE
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

#include "session.h"

#define HAVE_STDIN_CMD 1
#define HAVE_CHEATS 1
#define PATH_MAX_LENGTH 4096
#define RARCH_WARN(...) ((void)0)
#define RARCH_ERR(...)  ((void)0)
#define string_is_empty(s) (!(s) || !*(s))

typedef struct command command_t;
struct command {
	void (*replier)(command_t *cmd, const char *data, size_t len);
};

typedef struct {
	struct { int state_slot; } ints;
	struct { char path_cheat_database[PATH_MAX_LENGTH]; } paths;
	struct { bool stdin_cmd_enable, notification_show_cheats_applied; } bools;
} settings_t;
static settings_t settings_store;
static settings_t *config_get_ptr(void) { return &settings_store; }

enum { CORE_TYPE_PLAIN, CORE_TYPE_DUMMY };
typedef struct {
	struct { char savestate[PATH_MAX_LENGTH]; } name;
	int current_core_type;
} runloop_state_t;
static runloop_state_t runloop_state;
static runloop_state_t *runloop_state_get_ptr(void) { return &runloop_state; }

enum { TASK_TYPE_NONE, TASK_TYPE_BLOCKING };
typedef struct { int type; } retro_task_t;
typedef struct {
	bool (*func)(retro_task_t *task, void *userdata);
	void *userdata;
} task_finder_data_t;
static bool queue_busy;
static bool task_queue_find(task_finder_data_t *d)
{
	retro_task_t t = { TASK_TYPE_BLOCKING };

	return queue_busy && d->func(&t, d->userdata);
}

/* the core and the state tasks */
static bool core_serializes = true;
static bool save_queues = true, load_works = true;
static int saves_queued, loads_run;
static bool core_info_current_supports_savestate(void) { return core_serializes; }
static size_t core_serialize_size(void) { return core_serializes ? 1024 : 0; }
static bool content_save_state(const char *path, bool to_disk)
{
	(void)path;
	(void)to_disk;
	saves_queued += save_queues;
	return save_queues;
}
static bool content_load_state(const char *path, bool to_ram, bool autoload)
{
	(void)path;
	(void)to_ram;
	(void)autoload;
	loads_run++;
	return load_works;
}
static void command_post_state_loaded(void) {}
static size_t fill_pathname_join_delim(char *s, const char *dir,
				       const char *path, int delim, size_t len)
{
	return (size_t)snprintf(s, len, "%s%c%s", dir, delim, path);
}

/* cheats */
struct x7_cheat { bool state; const char *desc; };
static struct { struct x7_cheat *cheats; unsigned size; } cheat_manager_state;
static char cheat_file[PATH_MAX_LENGTH];	/* "" = none */
static unsigned cheat_manager_get_size(void) { return cheat_manager_state.size; }
static bool cheat_manager_get_code_state(unsigned i)
{
	return cheat_manager_state.cheats[i].state;
}
static const char *cheat_manager_get_desc(unsigned i)
{
	return cheat_manager_state.cheats[i].desc;
}
static const char *cheat_manager_get_code(unsigned i) { (void)i; return ""; }
static void cheat_manager_update(void *state, int i) { (void)state; (void)i; }
static void cheat_manager_apply_cheats(bool notify) { (void)notify; }
static void cheat_manager_mark_modified(void) {}
static size_t cheat_manager_get_game_specific_path(char *s, size_t len,
						    const char *database)
{
	(void)database;
	if (!*cheat_file)
		return 0;
	return (size_t)snprintf(s, len, "%s", cheat_file);
}

#include "x7_atomic.h"

void command_x7_reset(void);
void command_x7_write_info(void);
void command_x7_save_result(bool ok);
void command_x7_frame(bool menu_alive);

#include "ra_savestate_path.h"
#include "ra_channel.h"

static void replier(command_t *cmd, const char *data, size_t len)
{
	(void)cmd;
	(void)data;
	(void)len;
}
static command_t cmd = { replier };

static const char *out_dir;
static FILE *rule, *names;

/* content loaded: as retroarch_main_init() does it */
static void start(const char *savestate, const char *cheats)
{
	core_serializes = true;
	save_queues = load_works = true;
	queue_busy = false;
	snprintf(runloop_state.name.savestate, sizeof(runloop_state.name.savestate),
		 "%s", savestate);
	snprintf(cheat_file, sizeof(cheat_file), "%s", cheats ? cheats : "");
	command_x7_reset();
	command_x7_write_info();
}

/* the info file, kept as <name>.info; absent when there is none */
static void keep(const char *name)
{
	char from[600], to[600], buf[16384];
	size_t n;
	FILE *f = fopen(X7_RUN_DIR "/x7-emu.info", "r");

	snprintf(to, sizeof(to), "%s/%s.info", out_dir, name);
	if (!f) {
		fprintf(stderr, "no info file for %s\n", name);
		exit(2);
	}
	n = fread(buf, 1, sizeof(buf), f);
	fclose(f);
	snprintf(from, sizeof(from), "%s", to);
	f = fopen(to, "w");
	if (!f || fwrite(buf, 1, n, f) != n || fclose(f))
		exit(2);
}

/* the last= line's value in the info file, "-" for none */
static const char *last_line(void)
{
	static char line[PATH_MAX_LENGTH + 64], val[64];
	FILE *f = fopen(X7_RUN_DIR "/x7-emu.info", "r");

	snprintf(val, sizeof(val), "-");
	if (!f)
		return "no info file";
	while (fgets(line, sizeof(line), f))
		if (!strncmp(line, "last=", 5)) {
			line[strcspn(line, "\n")] = 0;
			snprintf(val, sizeof(val), "%.60s", line + 5);
		}
	fclose(f);
	return val;
}

/* SAVE/LOAD_STATE_SLOT, then the frame that carries it out */
static void command(bool save, int slot)
{
	char arg[16];

	snprintf(arg, sizeof(arg), "%d", slot);
	if (save)
		command_save_state_slot(&cmd, arg);
	else
		command_load_state_slot(&cmd, arg);
	command_x7_frame(false);
}

/* what the save's task says, then the frame that writes it */
static void saved(bool ok)
{
	command_x7_save_result(ok);
	command_x7_frame(false);
}

/* the last= line of the text the patch builds for the file, whether or not
 * it then reaches the file */
static const char *built_last(void)
{
	static char text[3 * PATH_MAX_LENGTH + 64], val[64];
	size_t n = command_x7_info_text(text, sizeof(text));
	char *p;

	text[n < sizeof(text) ? n : sizeof(text) - 1] = 0;
	p = strstr(text, "\nlast=");
	if (!p)
		return "-";
	p += 6;
	p[strcspn(p, "\n")] = 0;
	snprintf(val, sizeof(val), "%.60s", p);
	return val;
}

/* the rule: the request is answered by "last=<verb> <slot> ok|fail" */
static void answer(const char *what, bool save, int slot)
{
	char ok[32], fail[32];
	const char *l = last_line();

	snprintf(ok, sizeof(ok), "%s %d ok", save ? "save" : "load", slot);
	snprintf(fail, sizeof(fail), "%s %d fail", save ? "save" : "load", slot);
	fprintf(rule, "retroarch | %s | last=%s (built: %s) | %s\n", what, l,
		built_last(),
		!strcmp(l, ok) || !strcmp(l, fail) ? "KEPT" : "BROKEN");
}

static void fixtures(const char *tag, const char *savestate, const char *cheats)
{
	char name[64];

	start(savestate, cheats);
	snprintf(name, sizeof(name), "ra-%s-start", tag);
	keep(name);
	command(true, 99);
	saved(true);
	snprintf(name, sizeof(name), "ra-%s-saved-ok", tag);
	keep(name);
	start(savestate, cheats);
	command(true, 99);
	saved(false);
	snprintf(name, sizeof(name), "ra-%s-saved-fail", tag);
	keep(name);
	start(savestate, cheats);
	command(false, 99);
	snprintf(name, sizeof(name), "ra-%s-loaded", tag);
	keep(name);
}

/* what RetroArch itself calls the slot's file */
static void slot_names(const char *tag, const char *savestate)
{
	static const int slots[] = { 0, 1, 10, 99 };
	char path[PATH_MAX_LENGTH], pattern[2 * PATH_MAX_LENGTH];
	size_t i;

	start(savestate, NULL);
	if (!command_x7_state_pattern(savestate, pattern, sizeof(pattern)))
		return;
	for (i = 0; i < sizeof(slots) / sizeof(slots[0]); i++) {
		runloop_get_savestate_path(path, sizeof(path), slots[i]);
		fprintf(names, "%s\t%d\t%s\t%s\n", tag, slots[i], pattern, path);
	}
}

int main(int argc, char **argv)
{
	static char deep[1024];
	static struct x7_cheat two[] = { { false, "Infinite lives" },
					 { true, "Moon\tjump" } };
	static const struct { const char *tag, *state, *cheats; } games[] = {
		{ "plain", "/share/saves/snes/Game.state",
		  "/share/cheats/Snes9x/Game.cht" },
		{ "nocheats", "/share/saves/nes/Game.state", NULL },
		{ "spaces",
		  "/share/saves/Super Nintendo/My Game (USA) [!].state",
		  "/share/cheats/Snes9x/My Game (USA) [!].cht" },
		{ "percent", "/share/saves/.folders/snes/100% Fun/G %d %s.state",
		  "/share/cheats/Snes9x/G %d %s.cht" },
		{ "child", "/share/saves-child/gba/Game.state",
		  "/share/cheats/mGBA/Game.cht" },
		{ "nodata", "/tmp/x7-system/saves/nes/Game.state", NULL },
		{ "deep", deep, "/share/cheats/Snes9x/Game.cht" },
		/* a DEL byte in a name: RetroArch writes it as it is */
		{ "del", "/share/saves/nes/Odd\177Name.state", NULL },
		{ "port", "/share/saves/ports/demo/Game.state",
		  "/share/saves/ports/demo/cheats/Core/Game.cht" },
		{ "portchild", "/share/saves-child/ports/demo/Game.state", NULL },
	};
	char path[600], part[101];
	size_t i;

	if (argc != 2)
		return 2;
	out_dir = argv[1];
	snprintf(path, sizeof(path), "%s/rule-ra", out_dir);
	rule = fopen(path, "w");
	snprintf(path, sizeof(path), "%s/names-ra", out_dir);
	names = fopen(path, "w");
	if (!rule || !names)
		return 2;
	settings_store.bools.stdin_cmd_enable = true;
	cheat_manager_state.cheats = two;
	cheat_manager_state.size = 2;
	/* a game five folders down: every name is far below NAME_MAX, the
	 * whole pattern is past the frontend's 480 bytes */
	memset(part, 'f', 100);
	part[100] = 0;
	snprintf(deep, sizeof(deep),
		 "/share/saves/.folders/snes/%s/%s/%s/%s/%s/Game.state",
		 part, part, part, part, part);

	for (i = 0; i < sizeof(games) / sizeof(games[0]); i++) {
		fixtures(games[i].tag, games[i].state, games[i].cheats);
		slot_names(games[i].tag, games[i].state);
	}

	/* a core that cannot serialize: no state= line */
	start("/share/saves/nes/Game.state", NULL);
	core_serializes = false;
	command_x7_write_info();
	keep("ra-nostates-start");
	command(true, 99);
	command_x7_frame(false);
	saved(true);	/* no task: nothing pending */
	keep("ra-nostates-saved-fail");
	answer("save, core without states (no state= line)", true, 99);

	start("/share/saves/snes/Game.state", NULL);
	command(true, 99);
	answer("save 99, task still running", true, 99);
	saved(true);
	answer("save 99 that works", true, 99);
	start("/share/saves/snes/Game.state", NULL);
	command(true, 99);
	saved(false);
	answer("save 99 whose file cannot be written", true, 99);
	start("/share/saves/snes/Game.state", NULL);
	save_queues = false;
	command(true, 99);
	command_x7_frame(false);
	answer("save 99 refused before its task", true, 99);
	start("/share/saves/snes/Game.state", NULL);
	command(false, 99);
	answer("load 99 that works", false, 99);
	start("/share/saves/snes/Game.state", NULL);
	load_works = false;
	command(false, 99);
	answer("load 99 that fails", false, 99);
	start("/share/saves/snes/Game.state", NULL);
	command(true, 1);
	saved(true);
	command(false, 1);
	answer("load 1 after save 1 (the save's line stays)", false, 1);
	/* two lines read before one frame: the second is refused */
	start("/share/saves/snes/Game.state", NULL);
	command_save_state_slot(&cmd, "1");
	command_save_state_slot(&cmd, "2");
	command_x7_frame(false);
	saved(true);
	answer("second save read in the same frame", true, 2);
	/* a state task or a screenshot running: held, not dropped */
	start("/share/saves/snes/Game.state", NULL);
	queue_busy = true;
	command(true, 99);
	queue_busy = false;
	command_x7_frame(false);
	saved(true);
	answer("save 99 while another task runs (held)", true, 99);
	/* a menu close rewrites the file: the result stays */
	command_x7_write_info();
	answer("save 99, then the info file rewritten", true, 99);
	/* a file that is only the start of the new text does not say it yet:
	 * else a first save's result would never get into the file */
	{
		FILE *f;

		snprintf(path, sizeof(path), "%s/prefix", out_dir);
		f = fopen(path, "w");
		if (!f || fputs("emu=retroarch\n", f) < 0 || fclose(f))
			return 2;
		fprintf(rule, "retroarch | command_x7_file_is: the file is only "
			"the start of the new text | same=%s | %s\n",
			command_x7_file_is(path, "emu=retroarch\nlast=x\n", 21) ?
			"yes" : "no",
			command_x7_file_is(path, "emu=retroarch\nlast=x\n", 21) ?
			"BROKEN" : "KEPT");
		unlink(path);
	}
	/* the line itself is right: with no file in the way it is written */
	start("/share/saves/snes/Game.state", NULL);
	command(true, 99);
	unlink(X7_RUN_DIR "/x7-emu.info");
	saved(true);
	answer("save 99 that works, the info file not there", true, 99);
	command_x7_reset();
	fprintf(rule, "retroarch | content closed | info file %s | -\n",
		access(X7_RUN_DIR "/x7-emu.info", F_OK) ? "removed" : "left");

	fclose(rule);
	fclose(names);
	return 0;
}
