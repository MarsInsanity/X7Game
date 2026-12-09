// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * launch - starting a game, the repair and the state file (launch.c).
 */
#ifndef X7_LAUNCH_H
#define X7_LAUNCH_H

/* what the state file remembers, used once by open_system() */
extern char remember_sys[32];
extern char remember_game[128];
/* the failure message of the last game, shown after the return */
extern char launch_msg[160];

void end_orphans(void);	/* at start-up, before the screen is taken */
void read_state_file(void);
void start_game(void);
/* A on an app: the black frame, then x7-launch with the .app's Exec
 * arguments (split on whitespace); id is the app's own name (--app <id>),
 * for the in-game menu's commands. Back on the Apps tab afterwards. */
void start_app(const char *exec, const char *id);
int  launch_is_app(void);	/* the launch under way is an app's */
void run_game(void);
void run_repair(void);

#endif
