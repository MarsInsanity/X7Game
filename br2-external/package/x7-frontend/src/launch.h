// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * launch - starting a game, the repair and the state file (launch.c).
 */
#ifndef X7_LAUNCH_H
#define X7_LAUNCH_H

#include "games.h"

/* what the state file remembers, used once by open_system() */
extern char remember_sys[32];
extern char remember_game[128];
extern char remember_key[G_ENTRY_MAX];	/* the game's entry key when that is
					   a path, else "" */
/* the failure message of the last game, shown after the return */
extern char launch_msg[160];

/* one line in the switcher log (X7DATA's system/logs/switcher.log), as the
 * game start and the FN hold write theirs. Not while the computer has
 * X7DATA (usbxfer.c holds its lines back then). 1 when the line was
 * written, 0 when not (the directory or file could not be opened or the
 * write failed) */
int fe_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void end_orphans(void);	/* at start-up, before the screen is taken */
void read_state_file(void);
void start_game(void);
/* A on an app: the black frame, then x7-launch with the .app's Exec
 * arguments (split on whitespace); id is the app's own name (--app <id>),
 * for the in-game menu's commands. Back on the Apps tab afterwards. */
void start_app(const char *exec, const char *id);
int  launch_is_app(void);	/* the launch under way is an app's */
/* A card app started from the USB shell (the Settings page's Force stop
 * and "Stop the app first" rows, phase C): the pid file + the cmdline rule
 * x7-launch documents. app_force_stop() sends SIGTERM to the group, then
 * SIGKILL after 3 s, and removes the pid file; 1 when one was stopped. */
int  app_running(void);
int  app_force_stop(void);
void run_game(void);
void run_repair(void);
/* Game Switcher / power resume (docs/GAME-SWITCHER.md): start the game
 * the usual way (checks, cartridge animation) and load its position once
 * the emulator is up; -1 when the game cannot be started */
int  launch_position(const char *folder, const char *entry);
/* at start-up, after the start-up lock: the boot marker POWER left goes
 * back into its game (when power_resume is on) */
void launch_boot_resume(void);
/* the way back from the FN hold's game (the Game Switcher follows the
 * return animation) and from the boot resume (Home follows it): where
 * the return stage ends */
void launch_after_return(void);
/* 1 when the boot resume's game is to start now, before any frame is drawn
 * (main.c's loop calls run_game() then) */
int  launch_direct_due(void);
/* the launch under way was picked in the Game Switcher: the stage lifts the
 * one cartridge the switcher slid in, with no neighbours, also on a list */
int  launch_from_switcher(void);
/* the return under way goes back to the Game page. Not to the Game Switcher
 * (the FN hold left the game) or to Home (the boot resume): the return stage
 * ends where the page would come back, and these take over from there
 * (scenes.c) */
int  launch_to_page(void);

#endif
