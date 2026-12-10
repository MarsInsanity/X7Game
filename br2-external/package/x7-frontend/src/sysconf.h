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
#define SC_DEV_FRAMETIME "dev_frametime"	/* 0/1: the frame time readout */
#define SC_APPS_SORT	"apps_sort"	/* the Apps tab: "order" (the
					   default) or "alpha" */
#define SC_LANGUAGE	"language"	/* "en" (the default), "pt-BR",
					   "zh-CN", "ru", "de", "it",
					   "fr", "es", "ja" */
#define SC_DEVICE_DEFAULT	"R36SX"
#define SC_NAME_LIMIT	32		/* the longest device name, in bytes */

/* read the file (again). A missing file is an empty store; a file that
 * could not be read whole (too big, unreadable, a NUL byte) makes every
 * write refuse, so that what is in it is never thrown away. */
void sysconf_init(void);
int  sysconf_loaded(void);	/* 1 when writing is allowed */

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
 * On failure the value in memory is the old one again. */
int  sysconf_set(const char *key, const char *value);
int  sysconf_set_int(const char *key, int value);

/* Remove every key=value line (the settings reset): comments, blank lines
 * and anything that is not a setting stay. Same writing rules and results
 * as sysconf_set(). */
int  sysconf_clear(void);

/* the device's name: device_name, or SC_DEVICE_DEFAULT while it is unset
 * or empty (same lifetime as sysconf_get()) */
const char *sysconf_device_name(void);

#endif
