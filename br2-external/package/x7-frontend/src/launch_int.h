// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * launch_int.h - what the parts of launch (launch.c and launch_*.c) share,
 * and nothing else includes. The rest of the frontend uses launch.h.
 */
#ifndef X7_LAUNCH_INT_H
#define X7_LAUNCH_INT_H

#include <sys/types.h>

struct game;		/* ingame.h */
struct position_id;	/* positions.h */
struct gsystem;		/* games.h */

#define LAUNCH		"/usr/bin/x7-launch"

/* the play time of the game or app that runs */
struct play {
	const char *folder, *entry;	/* the game; NULL for an app */
	long long started;		/* the launch, now_ms() */
	long long over_at;		/* the limit was reached then; 0 not */
	int resumed;			/* the resume is settled */
	int pos_pending;		/* the switcher's position is still
					   to be loaded (slot X7EMU_POS_SLOT) */
	int pos_given_up;		/* ...the emulator took no load, or is
					   not the one that saved it: the
					   place was never played on from */
	long long info_at;		/* the emulator's info was first seen
					   then; 0 not there */
	int info_late;			/* said once that it is not */
	const struct position_id *pos_id; /* the place's record at launch */
	int pos_dropped;		/* it could not be marked older and
					   no record of it is left */
	int saved;			/* this game wrote a fresh position */
	char state[600];		/* the time's-up slot's file, "" none */
	int standby;			/* x7-hwmon's standby holds the count */
	char banner[48];		/* a timer banner the emulator did not
					   take yet (it was still starting) */
};

struct fn_hold {
	int on;			/* FN down alone since */
	long long since;
	int done;		/* acted: wait for the release */
	int logged;		/* HL_* : what this hold has said already */
	int voided;		/* another key was pressed since FN went down:
				   no hold for the rest of this press */
	long long t_down;	/* when FN went down, for the log */
};

/* launch.c */
int game_running(void);
extern int switcher_after_game;
extern char switcher_folder[256], switcher_entry[256];
extern int from_switcher;
extern int place_left_out;
int quitting_after_game(void);
void back_to_menu(void);
extern int app_launch;
extern char app_exec[96], app_name[32];

/* launch_emu.c: which emulator a state is loaded in. file: the game's; chosen:
 * the emulator the game would start in now */
int launch_emu_second(const char *folder, const char *emu);
/* the saved place of this entry. NULL: its emulator is not in this system any
 * more, or cannot be told: it is not to be loaded */
const char *launch_emu_place(const struct gsystem *s, const char *entry,
			     const char *file, const char *chosen);
/* the state the play time ended on (sec_resume_pending()); never NULL */
const char *launch_emu_limit(const struct gsystem *s, const char *file,
			     const char *chosen);

/* launch_play.c */
extern int time_up;
void play_lock(int back);
void save_profile_env(void);
int wait_game(pid_t pid, const char *emu, int group, int app,
	      const char *folder, const char *entry, int position);
#ifdef X7_HEADLESS
extern pid_t fake_pid;
extern int script_fn, script_fn_other, script_fn_late;
#endif

/* launch_fnhold.c */
extern char game_profile[8];
void power_resume_write(const char *folder, const char *entry,
			const char *profile, int hold);
void power_resume_hide(void);
void power_resume_show(void);
void power_resume_settled(void);
void power_resume_clear(void);
void swlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void swlog_devices(void);
void fn_hold_tick(struct fn_hold *h, struct game *g, struct play *p,
		  const char *folder, const char *entry, int read);
void fn_hold_after_menu(struct fn_hold *h);

/* launch_apps.c */
void run_app(void);
void port_msg(char *msg, size_t n, pid_t pid, int status,
	      int refused, const char *id);

#endif
