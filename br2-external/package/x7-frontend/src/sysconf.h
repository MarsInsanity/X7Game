// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * sysconf - the system's own settings (the console's, not a game's) in
 * /share/system/x7-settings.cfg: one "key=value" per line. Lines this
 * build does not know, comments and blank lines are kept as they are when
 * the file is written again.
 */
#ifndef X7_SYSCONF_H
#define X7_SYSCONF_H

/* the keys the frontend uses */
#define SC_DEVICE_NAME	"device_name"	/* text; SC_DEVICE_DEFAULT when unset */
#define SC_DEV_OPTIONS	"dev_options"	/* 0 or 1: the Developer options
					   were unlocked */
#define SC_THEME	"theme"		/* "light" (the default) or "dark" */
#define SC_REDUCE_MOTION "reduce_motion"	/* 0 Off, 1 Mild, 2 Max */
#define SC_CLOCK_24H	"clock_24h"	/* 0 AM/PM, 1 24 hours; unset (the
					   user never chose): the language
					   says, 12 h in English, 24 h in
					   the others */
#define SC_CLOCK_SHOW	"clock_show"	/* 0/1: the time in the status bar;
					   off by default - there is no
					   clock battery, so it is often
					   wrong */
#define SC_DEV_FRAMETIME "dev_frametime"	/* 0/1: the frame time readout */
#define SC_APPS_SORT	"apps_sort"	/* the Apps tab: "order" (the
					   default) or "alpha" */
#define SC_LANGUAGE	"language"	/* an i18n id (tools/i18n/gen.py's
					   LANGS), "en" the default */
#define SC_GAME_SWITCHER "game_switcher"	/* 0/1 (default 1): hold FN on
						   Home for the Game
						   Switcher; hold FN 3 s in a
						   game to save the position
						   and go there
						   (docs/GAME-SWITCHER.md) */
#define SC_POWER_RESUME	"power_resume"	/* 0/1 (default 1): POWER in a
						   game saves the position
						   and the next start goes
						   back into it */
#define SC_GS_HOLD_MS	"gs_hold_ms"	/* how long FN is held in a game for
						   the Game Switcher: 500..5000
						   in steps of 500, default 3000
						   (Settings > System > Hold FN
						   for) */
#define SC_GS_HOLD_DEFAULT	3000
#define SC_GS_HOLD_MIN		500
#define SC_GS_HOLD_MAX		5000
#define SC_GS_HOLD_STEP		500
#define SC_GS_GAMES	"gs_games"	/* how many games the Game Switcher
					   shows at most, the newest ones:
					   5..100, default 20 (Settings >
					   System > Games in the switcher) */
#define SC_GS_GAMES_DEFAULT	20
#define SC_GS_GAMES_MIN		5
#define SC_GS_GAMES_MAX		100
#define SC_USB_CONNECT	"usb_connect"	/* "ask" (default), "files",
					   "debug" or "charge": what a
					   new cable connection does
					   (Settings > System > When
					   connected to a computer) */
#define SC_DEVICE_DEFAULT	"R36SX"
#define SC_NAME_LIMIT	32		/* the longest device name, in bytes */

/* read the file (again). A missing file is an empty store; a file that
 * could not be read whole (too big, unreadable, a NUL byte) makes every
 * write refuse, so that what is in it is never thrown away. With its
 * folder missing too (X7DATA is away) nothing is written, but
 * sysconf_set() keeps the change for the next read that finds the card. */
void sysconf_init(void);
int  sysconf_loaded(void);	/* 1 when the file was read, or is new */

/* The value of key, or def when there is none. The pointer stays valid
 * until the next sysconf_set()/sysconf_init(). A key that is there more
 * than once has its last line win. */
const char *sysconf_get(const char *key, const char *def);
/* the value as a whole number or a yes/no; def when it is missing or is
 * not one ("1", "true", "yes", "on" / "0", "false", "no", "off") */
int  sysconf_get_int(const char *key, int def);
int  sysconf_get_bool(const char *key, int def);

/* Set key to value (NULL removes the line). The file is written whole to
 * a hidden temporary file next to it, synced and renamed over it, so a
 * failure leaves the old file as it was. 0 ok, -1 refused: the file was
 * not read whole, the key or value is not allowed (a key is letters,
 * digits and _ . -; a value has no line break), or the card said no.
 * On failure the value in memory is the old one again.
 *
 * A change that comes less than SC_SETTLE_MS after the one before (a
 * held D-pad going round a choice) is not written at once: the value is
 * in memory, and the file is written once the changes stop for
 * SC_SETTLE_MS (sysconf_tick()), at the next write, sysconf_flush() or
 * sysconf_init(). The first change of a burst is written at once, so its
 * result says whether the card takes it. The time is the one the last
 * sysconf_tick() gave; a program that never calls it (x7ui, a test)
 * has every change written at once. */
#define SC_SETTLE_MS	600
int  sysconf_set(const char *key, const char *value);
int  sysconf_set_int(const char *key, int value);

/* Remove every key=value line (the settings reset): comments, blank lines
 * and anything that is not a setting stay. Same results as sysconf_set(),
 * always written at once (with any change still waiting). */
int  sysconf_clear(void);

/* the main loop, once a frame (now_ms()'s clock): the time the changes
 * go by, and a change still waiting written once the changes have
 * stopped for SC_SETTLE_MS */
void sysconf_tick(long long now);
/* a change still waiting written now (before a game starts, at the end);
 * 0 written or nothing waiting, -1 the card said no */
int  sysconf_flush(void);

/* the in-game FN hold of the Game Switcher, in ms: gs_hold_ms clamped to
 * SC_GS_HOLD_MIN..SC_GS_HOLD_MAX and rounded to a step, the default when it
 * is missing or is not a number */
static inline int sysconf_gs_hold_ms(void)
{
	int v = sysconf_get_int(SC_GS_HOLD_MS, SC_GS_HOLD_DEFAULT);

	if (v < SC_GS_HOLD_MIN)
		v = SC_GS_HOLD_MIN;
	if (v > SC_GS_HOLD_MAX)
		v = SC_GS_HOLD_MAX;
	return (v + SC_GS_HOLD_STEP / 2) / SC_GS_HOLD_STEP * SC_GS_HOLD_STEP;
}

/* how many games the Game Switcher shows: gs_games clamped to
 * SC_GS_GAMES_MIN..SC_GS_GAMES_MAX, the default when it is missing or is not
 * a number */
static inline int sysconf_gs_games(void)
{
	int v = sysconf_get_int(SC_GS_GAMES, SC_GS_GAMES_DEFAULT);

	return v < SC_GS_GAMES_MIN ? SC_GS_GAMES_MIN :
	       v > SC_GS_GAMES_MAX ? SC_GS_GAMES_MAX : v;
}

/* the device's name: device_name, or SC_DEVICE_DEFAULT while it is unset
 * or empty (same lifetime as sysconf_get()) */
const char *sysconf_device_name(void);

#endif
