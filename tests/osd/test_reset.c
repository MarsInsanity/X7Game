/* When a queued save/load may run, at the game's start and around the
 * deferred Reset. x7_cmd.c is the patched source itself, linked in;
 * cmd_reset(), x7_reset_perform(), run_state(), state_load() with the loads
 * that wait, the state ops and the emulator's menu (enter_menu()) are taken
 * out of the patched port.c (run-tests.sh makes pc_reset.h). The console is
 * stubbed: psxReset() polls the pad as psxExecuteBios() does, and the
 * frontend's line arrives there. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "x7_cmd.h"

#define CALLBACK

static struct { uint32_t cycle, io_cycle_counter; } psxRegs;
static struct { int AnalogMode, HLE; } Config;
static unsigned int x7_reset_pending;
static int analog_at_start, emu_running;

static int in_bios;		/* inside psxReset()'s BIOS */
static int loads, saves;	/* states actually run */
static int bios_loads;		/* ...of them, loads inside the BIOS */
static int bios_runs;		/* psxReset()s */
static int save_fails, card_busy;
static const char *during_bios;	/* a line the frontend writes meanwhile */

static void bios_poll(void);
static void psxReset(void)
{
	bios_runs++;
	in_bios = 1;
	bios_poll();
	in_bios = 0;
}

/* the state files: slots 1 and 3 were saved with the built-in BIOS, the others
 * with a real one; slot 50 is broken */
enum { CHECKSTATE_SUCCESS, CHECKSTATE_BROKEN };
static int last_load;
static int in_handler;		/* the built-in BIOS waits for one */
static int bios_inits, counters;
static int state_name(char *out, size_t size, int slot)
{
	snprintf(out, size, "%d", slot);
	return 0;
}
static int FileExists(const char *name) { (void)name; return 1; }
static int CheckState(const char *name, uint_fast8_t *hle, uint_fast8_t pic,
		      void *mem)
{
	int slot = atoi(name);

	(void)pic;
	(void)mem;
	*hle = slot == 1 || slot == 3;
	return slot == 50 ? CHECKSTATE_BROKEN : CHECKSTATE_SUCCESS;
}
static int LoadState(const char *name)
{
	last_load = atoi(name);
	if (last_load == 50)
		return -1;
	loads++;
	bios_loads += in_bios;
	return 0;
}
static int psxBiosInHandler(void) { return in_handler; }
static void psxBiosInit(void) { bios_inits++; }
static void psxRcntLoadedOutside(void) { counters++; }
static int state_load(int slot);
static int state_save(int slot)
{
	(void)slot;
	saves++;
	return save_fails ? -1 : 0;
}

static void sioSyncMcds(void) {}
static int sioMcdBusy(void) { return card_busy; }
static void pl_pause(void) {}
static void pl_resume(void) {}
static void CDR_stop(void) {}
static void SPU_clear_running(void) {}
static const char *GetIsoFile(void) { return "game.cue"; }
static void check_spec_bios(void) {}
static int LoadCdrom(void) { return 0; }
static void cheat_load(void) {}
static void cheats_remember(void) {}
static void cheats_restore(void) {}
static void cheats_forget(void) {}
static void CheckforCDROMid_applyhacks(void) {}

/* the emulator's own menu: the player picks "Load state" at once, which
 * loads by itself, past the command queue (frontend.c's gui_state_load()) */
static int menus;
static uint_fast8_t in_game_menu, menu_leave, menu_idle;
static uint32_t menu_suppress, game_suppress, prev_held;
static uint32_t x7_input_poll(void) { return 0; }
static void x7_vout_invalidate(void) {}
static void write_status_files(void) {}
static int GameMenu(void)
{
	menus++;
	return state_load(7);
}

#include "pc_reset.h"

static const struct x7_cmd_ops ops = {
	cmd_state_save, cmd_state_load, cmd_menu_toggle, NULL, cmd_reset,
	NULL, NULL
};

static void send(const char *line)
{
	x7_cmd_feed(line, strlen(line), &ops);
}

/* port.c's pad_update(): the queue first, then what has arrived */
static void pad_update(void)
{
	x7_cmd_poll_states(&state_ops);
	if (during_bios) {
		const char *l = during_bios;

		during_bios = NULL;
		send(l);
	}
	poll_waiting_load();
}

/* main()'s loop: the CPU was left because something is pending */
static void cpu_left(void)
{
	if (x7_reset_pending)
		x7_reset_perform();
}

static void bios_poll(void)
{
	int i;

	for (i = 0; i < 4; i++)
		pad_update();
}

static int fails;

#define CHECK(msg, cond) do { \
	if (!(cond)) { \
		printf("FAIL: %s (line %d)\n", msg, __LINE__); \
		fails++; \
	} else \
		printf("ok: %s\n", msg); \
} while (0)

int main(void)
{
	int i;

	/* the start: the frontend's line comes while the BIOS boots */
	during_bios = "LOAD_STATE_SLOT 99\n";
	psxReset();
	CHECK("a load sent during the boot does not run in the BIOS", !loads);
	during_bios = "MENU_TOGGLE\n";
	psxReset();
	CHECK("the emulator's menu does not open over the booting BIOS",
	      !menus && !loads);
	x7_cmd_game_started();
	CHECK("main's start call runs nothing: Execute() is not running yet",
	      !loads);
	pad_update();
	CHECK("the first pad poll of the game runs it, once",
	      loads == 1 && !bios_loads);

	/* a Reset: a load arrives while psxReset() runs the BIOS */
	loads = bios_loads = 0;
	send("RESET\n");
	CHECK("RESET only asks", x7_reset_pending && !loads);
	during_bios = "LOAD_STATE_SLOT 4\n";
	x7_reset_perform();
	CHECK("a load sent during a Reset does not run in the BIOS",
	      !bios_loads);
	pad_update();
	pad_update();
	CHECK("...and is not lost: it runs in the new game", loads == 1);

	loads = bios_loads = menus = 0;
	send("MENU_TOGGLE\n");
	CHECK("with the game up the menu opens", menus == 1 && loads == 1);
	menus = loads = bios_loads = 0;
	send("RESET\n");
	during_bios = "MENU_TOGGLE\n";
	x7_reset_perform();
	CHECK("...but not over the BIOS of a Reset", !menus && !bios_loads);
	send("MENU_TOGGLE\n");
	CHECK("...and again once the Reset is over", menus == 1);

	/* a cancelled Reset holds nothing */
	loads = saves = bios_runs = 0;
	save_fails = 1;
	card_busy = 1;		/* so the save is still queued at the Reset */
	send("SAVE_STATE_SLOT 1\n");
	send("RESET\n");
	card_busy = 0;
	x7_reset_perform();
	CHECK("a failed queued save cancels the Reset",
	      saves == 1 && !x7_reset_pending && !bios_runs);
	save_fails = 0;
	send("LOAD_STATE_SLOT 2\n");
	CHECK("after a cancelled Reset a load runs at once", loads == 1);

	/* a state of the other BIOS: once the CPU is left, with that one */
	loads = bios_runs = 0;
	send("LOAD_STATE_SLOT 1\n");
	CHECK("a state of the built-in BIOS waits with a real one in use",
	      !loads && x7_reset_pending);
	cpu_left();
	CHECK("...and is loaded outside, the BIOS changed, no Reset",
	      loads == 1 && last_load == 1 && Config.HLE == 1 && hle_own == 0 &&
	      bios_inits == 1 && counters == 1 && !bios_runs && !x7_reset_pending);
	send("LOAD_STATE_SLOT 3\n");
	CHECK("the next one of that kind is loaded at once", loads == 2);
	send("LOAD_STATE_SLOT 2\n");
	cpu_left();
	CHECK("back to one of a real BIOS: the player's own choice again",
	      loads == 3 && last_load == 2 && !Config.HLE && hle_own < 0);

	/* the built-in BIOS waits for a handler of the game */
	Config.HLE = 1;
	in_handler = 1;
	loads = bios_inits = 0;
	send("LOAD_STATE_SLOT 1\n");
	CHECK("a load waits for the handler", !loads && x7_reset_pending);
	send("LOAD_STATE_SLOT 3\n");
	CHECK("a second one doesn't run inside it either", !loads);
	in_handler = 0;
	cpu_left();
	CHECK("...it takes the place of the first, and runs once",
	      loads == 1 && last_load == 3 && wait_slot < 0 && !bios_inits);
	cpu_left();
	pad_update();
	CHECK("...with nothing left to do", loads == 1 && !x7_reset_pending);

	in_handler = 1;
	loads = bios_runs = 0;
	send("LOAD_STATE_SLOT 1\n");
	send("RESET\n");
	cpu_left();
	CHECK("a Reset wins over a load that waits",
	      !loads && bios_runs == 1 && !x7_reset_pending && wait_slot < 0);

	send("LOAD_STATE_SLOT 1\n");
	for (i = 0; i < 60; i++)
		pad_update();
	CHECK("a handler that doesn't return: a second of patience", !loads);
	pad_update();
	CHECK("...then the state is loaded in it",
	      loads == 1 && !x7_reset_pending && wait_slot < 0);

	loads = 0;
	send("LOAD_STATE_SLOT 2\n");
	for (i = 0; i < 61; i++)
		pad_update();
	CHECK("...but not one of the other BIOS: that load fails",
	      !loads && !x7_reset_pending && wait_slot < 0 && Config.HLE == 1);

	in_handler = 0;
	bios_runs = 0;
	send("LOAD_STATE_SLOT 50\n");
	CHECK("a broken file fails at once, the game goes on",
	      !loads && !x7_reset_pending && !bios_runs);

	printf("test_reset: %s\n", fails ? "FAIL" : "PASS");
	return fails != 0;
}
