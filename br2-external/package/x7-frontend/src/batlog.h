// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * batlog - what x7-hwmon tells about the battery, for the Battery page and
 * the low-battery toast:
 *
 *  /run/x7-battery.state  key=value lines: percent, charging, charger,
 *                         minutes_left, minutes_to_full (-1 until known),
 *                         cycles (one decimal), full_at (wall clock, 0 if
 *                         none), warn_seq (counts the low-battery warnings,
 *                         never decreasing)
 *  /run/x7-battery.log    the charge over the last 24 hours of ON time:
 *                           v=1  interval=300  span=86400
 *                           end=<ON seconds of the newest sample>
 *                           seg=<ON s of its first sample> <wall clock then,
 *                               0 = not set> <sample> <sample> ...
 *                         one seg line per boot, oldest first; sample i of a
 *                         segment is at <seg on> + i * interval. A sample is
 *                         the charge 0..100 and two letters: b on battery,
 *                         c charging, f on the charger and full; o screen
 *                         on, d dimmed, s standby ("87bo").
 *  /run/x7-battery.apps   the use per app over the same span:
 *                           v=1  span=86400  total_m=<thousandths of a %>
 *                           <kind> <name> <active_s> <drop_m> <share_pct10>
 *                               <ago_s>
 *                         biggest first; kind/name: "menu menu",
 *                         "emu retroarch", "emu pcsx4all", "app <id>" ("app
 *                         app" unknown), "standby standby". ago_s: ON
 *                         seconds since it was last in front, 0 now.
 *
 * Unknown lines are skipped. Each file is read again only when its size or
 * time changed; the time axis is ON time, never the clock.
 */
#ifndef X7_BATLOG_H
#define X7_BATLOG_H

struct batstate {
	int pct;		/* 0..100, -1 unknown */
	int charging;		/* 0/1 */
	int charger;		/* 0/1 */
	int min_left;		/* -1 unknown */
	int min_full;		/* -1 unknown */
	char cycles[12];	/* as written ("12.3"), "" unknown */
	long long full_at;	/* wall clock, 0 none */
	long warn_seq;		/* -1 none */
};

/* the state file; 1 when it changed since the last call (also the first
 * time). *s is filled either way (unknowns as above when there is no file) */
int batlog_state(struct batstate *s);

/* the log and the apps read again if they changed; 1 when one did. What
 * batlog_points() and batlog_apps() give is what this last read. */
int batlog_refresh(void);

#define BATLOG_SPAN	(24 * 3600)	/* what the graph shows, ON s */
#define BATLOG_MAX	700		/* samples kept (x7-hwmon writes 288) */

enum { BP_BATTERY, BP_CHARGING, BP_FULL };	/* batpoint.power */
enum { BP_ON, BP_DIMMED, BP_STANDBY };		/* batpoint.screen */

struct batpoint {
	int age;		/* ON s before the newest sample (0) */
	short pct;
	unsigned char power;	/* BP_BATTERY... */
	unsigned char screen;	/* BP_ON... */
	int seg;		/* the boot (segment) it belongs to */
};

/* the samples of the span, oldest first; the count (0: no log) */
int batlog_points(struct batpoint *p, int max);

#define BATAPP_MAX	16

enum { BA_MENU, BA_EMU, BA_APP, BA_STANDBY };

struct batapp {
	int kind;		/* BA_* */
	char name[32];		/* as written: the emulator's, the app's id */
	int active_s;		/* in front on battery (standby: in standby) */
	int drop_m;		/* thousandths of a percent */
	int share10;		/* tenths of a percent */
	int ago_s;		/* ON s since last in front, 0 now, -1 unknown */
};

/* the apps, the biggest share first; the count */
int batlog_apps(struct batapp *a, int max);

/* once a second while the frontend is in front (status_tick()): 1 when
 * x7-hwmon warned of a low battery since the last call, with the percent
 * in *pct. The first call, and the first after batlog_resync(), only
 * learn where the counter stands. */
int batlog_warned(int *pct);

/* the frontend leaves the front (a game): a warning meanwhile is the
 * game's to show, not a toast afterwards */
void batlog_resync(void);

#endif
