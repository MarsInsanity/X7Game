// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * settings - the frontend's own choices, kept on the data partition in
 * /share/system/frontend-games.cfg. One setting per line, tab-separated:
 *
 *   <system folder>\t<entry key or *>\t<setting>\t<value>
 *
 * The entry key is the game's entry name in the system folder (the rom
 * file name, or a sub-folder's name) or "*" for the system default. A
 * setting set to nothing (a NULL value) removes its line. Comments (#)
 * and lines this build does not know are kept as they are when the file
 * is rewritten, so a newer frontend's lines survive an older one.
 */
#ifndef X7_SETTINGS_H
#define X7_SETTINGS_H

/* Read the file (at start and after a repair). */
void settings_init(void);
/* The value of the setting, or NULL: the game's own line wins over the
 * system default's ("*"), the last matching line over an earlier one.
 * The pointer stays valid until the next settings_init()/settings_set(). */
const char *settings_get(const char *sys, const char *entry,
			 const char *key);
/* The value of the entry's own line only (no fallback to the system
 * default's "*"), or NULL: the options panel must tell a game's own
 * choice from the system default's. */
const char *settings_get_own(const char *sys, const char *entry,
			     const char *key);
/* Set the value (NULL removes the line) and write the file (temp file +
 * fsync + rename + sync); 0 ok, -1 when the file could not be written
 * (the card refused, or the file could not be read whole at start and
 * writing would throw it away); the in-memory state is left as it was.
 * Lines this build does not change go back byte for byte, their line
 * endings included. */
int settings_set(const char *sys, const char *entry, const char *key,
		 const char *value);
/* Drop every line of one game (the game was deleted); 0 ok, -1 when
 * the file could not be read whole or the card refused (the lines then
 * stay, harmlessly, until the next write). */
int settings_drop_entry(const char *sys, const char *entry);
/* Drop every line of a key this build knows (the emulator choices, the
 * cartridge colours), for every game: the settings reset. Lines this
 * build does not know stay. 0 ok, -1 as above. */
int settings_reset_all(void);
/* Drop every line of one key (the cartridge colours' reset: "color"),
 * for every game and system; 0 ok, -1 as above. */
int settings_drop_key(const char *key);
/* Several settings_set() calls written once: after settings_hold() they
 * change only what is in memory, settings_release() writes the file (0
 * ok; -1 the card refused, and the settings are read again from the file,
 * so they say what it holds). */
void settings_hold(void);
int  settings_release(void);

#endif