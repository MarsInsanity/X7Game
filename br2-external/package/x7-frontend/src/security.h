// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * security - the device PIN, child mode (what it hides) and the play time
 * allowance. The data lives on the boot partition, /boot/x7game/security
 * and /boot/x7game/playtime, so a missing data partition can neither hide
 * the lock nor reset this round's usage. See docs/SECURITY.md for the
 * design and what this can and cannot stop.
 *
 * The play time rule: the allowance counts only game and app time; when it
 * is used up the console locks, and the lock stays until the parent enters
 * the PIN and chooses "New day". Idle time is not play: with no button
 * pressed for SEC_IDLE_MS the count stops until the next press. No clock or
 * date is used for it - see the play allowance section below.
 *
 * Nothing here draws or reads the pad: the pages that show a PIN wheel call
 * these functions and act on what they return.
 */
#ifndef X7_SECURITY_H
#define X7_SECURITY_H

#include <stddef.h>

#define SEC_PIN_MIN	4	/* digits; the wheel shows this many slots */
#define SEC_PIN_MAX	6	/* a long enough PIN for a parent's taste */

/* PBKDF2-SHA256 rounds for a new PIN. The cost on the console is a time
 * budget, not a number to copy from a desktop: about 10 us a round on the
 * 900 MHz MIPS puts 20000 rounds at some 0.2 s, which is what an unlock and
 * the boot can afford. The console should be timed once with `time` around
 * a PIN change; a PIN set with another count keeps that count, so the value
 * can be raised later without asking for the PIN again. */
#ifndef SEC_KDF_ITERS
#define SEC_KDF_ITERS	20000
#endif

/* where the two files live (the tests point these elsewhere) */
#ifndef SEC_FILE
#define SEC_FILE	"/boot/x7game/security"
#endif
#ifndef SEC_USAGE_FILE
#define SEC_USAGE_FILE	"/boot/x7game/playtime"
#endif

/* sec_verify_pin() and sec_set_pin() say */
enum {
	SEC_OK = 0,		/* the PIN matched, or was stored */
	SEC_WRONG = -1,		/* not this PIN */
	SEC_WAIT = -2,		/* too many tries: wait, see sec_wait_s() */
	SEC_BADARG = -3,	/* not 4..6 digits */
	SEC_IO = -4,		/* the boot file could not be written */
};

/* what sec_play_tick() reports, a bit each; a warning is said once */
enum {
	SEC_WARN_10 = 1,	/* ten minutes are left */
	SEC_WARN_2 = 2,		/* two minutes are left */
	SEC_OVER = 4,		/* the limit is reached: leave the game */
};

/* idle pause: with no button pressed (sec_press()) for this long the play
 * count stops - exactly at the last press + SEC_IDLE_MS - and goes on at
 * the next press */
#define SEC_IDLE_MS	180000

/* Read both files. A missing file is a console without a PIN, without
 * child mode and without a limit. 0 ok, -1 a file is there but could not
 * be read whole (damaged, or not openable at all), or the boot partition
 * did not mount (S00x7boot's /run/x7-boot.state says so, and a missing
 * marker counts on the console), or a PIN line did not decode: the lines
 * that parse are loaded - the lock does not fail open - the defaults
 * stand, and writes of that file are refused until the PIN has been entered
 * in this session, so that what is in it is not thrown away over a guess.
 * A security file nothing can be made of (empty, a PIN line without a whole
 * pair, damaged with no PIN left in it) is unreadable: see sec_unreadable().
 * A playtime file that cannot be read whole or holds no count, or one the
 * unmounted partition hides, also fails closed: child mode's lock goes up
 * rather than the allowance coming back ("New day" or a new allowance
 * writes a good file). */
int sec_init(void);

/* the state the pages ask about */
int sec_pin_set(void);		/* a PIN is stored (or the file cannot be
				   read: as if one were) */
int sec_pin_len(void);		/* its digits (SEC_PIN_MIN when none) */
/* 1 when sec_pin_len() is what the file said (or the PIN set in this run);
 * 0 when there is no PIN or the file's pin_len line is missing or not a
 * length of 4..6 - then sec_pin_len() is only the shortest, and a prompt
 * that wants the PIN must take any of 4..6 digits and check them. */
int sec_pin_len_known(void);
/* 1 when a wrong try can be written to the card. 0 while the security file
 * was damaged, could not be read whole, or /boot did not mount, until the PIN has been entered in this run - and 0 from the moment
 * a wrong try could not be saved (the card went read-only, or full), until
 * a later save works: a try is then counted in memory only, and a program
 * that quits and starts again (the File Manager) would have the five tries
 * back every time. Such a program must not ask for the PIN then. */
int sec_tries_saved(void);
int sec_child_on(void);		/* child mode is on */
/* the security file is there but nothing of it can be relied on - it cannot
 * be opened, is empty or half-written (sec_init()) - or there was no memory
 * to read it: the boot lock says so and how to recover, as no PIN can be
 * checked */
int sec_unreadable(void);

/* The start-up lock (docs/SECURITY.md 3.4): the PIN wheel before anything
 * else at start-up, while child mode is off. A setting of its own
 * (boot_lock= in the file), only with a PIN: 1 when it is on and a PIN is
 * stored, or the file cannot be read (fail-closed). A file without the key
 * (older ones) keeps the old rule: a PIN locks. */
int sec_boot_lock(void);
/* Turn it on (needs a PIN: -1 without) or off; the page asks for the PIN
 * first. SEC_OK, SEC_IO not saved: it then stays as it was. Off keeps the
 * PIN, and child mode works with it as before. */
int sec_boot_lock_set(int on);

/* ------------------------------------------------------------- the PIN */

/* Store digits as the PIN (4..6 of '0'..'9'), with a fresh salt and
 * SEC_KDF_ITERS. A new PIN keeps child mode and its lists: the parent's
 * rules are not a leftover of the old PIN. Removing the PIN (below) is the
 * one that takes child mode with it. A changed PIN keeps the start-up
 * lock; a first one turns it on (sec_set_pin_lock() says otherwise). */
int sec_set_pin(const char *digits);
/* The same with the start-up lock given: lock 1 on, 0 off (the PIN made
 * to turn child mode on: docs/SECURITY.md 4.2), -1 as sec_set_pin(). One
 * write for both. */
int sec_set_pin_lock(const char *digits, int lock);
/* Forget the PIN and child mode (the parent's "Remove PIN"); the start-up
 * lock goes with them. */
int sec_remove_pin(void);

/* Check digits. SEC_OK, SEC_WRONG (a failed try is counted), SEC_WAIT while
 * a cool-down still runs, SEC_BADARG. While the file could not be read at
 * all, every input is SEC_WRONG and no try is counted: there is nothing to
 * count against. */
int sec_verify_pin(const char *digits);
/* Read the failure count and the cool-down in from the file again. Another
 * process (the File Manager, which asks for the PIN itself while the
 * frontend waits under it) writes them too; every check and every save
 * does this on its own, this is for a screen that shows them (after an
 * app has ended). Does nothing while the file could not be read whole. */
void sec_refresh_fail(void);
/* seconds still to wait before another try (0: now). Never more than the
 * longest cool-down: a wait that ends further out (a clock that went back,
 * a hand-edited file) is pulled in to that, so it runs out. */
int sec_wait_s(void);
/* tries left before the next cool-down: five minus the wrong tries on the
 * card since the last right PIN, whichever program made them (1 once a
 * cool-down has passed: one try is taken, a wrong one waits again) */
int sec_tries_left(void);
/* 1 when digits is what sec_set_pin() takes */
int sec_pin_valid(const char *digits);

/* ------------------------------------------------------- what is shown */

/* These are 1 outside child mode, so a page can call them without asking
 * sec_child_on() first. */
int sec_settings_allowed(void);	/* the Settings tab is there */
int sec_native_menu_allowed(void);	/* the in-game menu's Native Menu
					   row (RetroArch's file browser) */
/* "child" while child mode is on, else "": the frontend puts it in the
 * game's environment as X7_SAVE_PROFILE, and x7-launch turns it into the
 * separate save folders. Never NULL. */
const char *sec_save_profile(void);
int sec_system_visible(const char *folder);	/* a system, by its
						   /share/roms folder */
int sec_game_visible(const char *folder, const char *entry);	/* one game,
					   by folder and entry key (the rom
					   file name, or a sub-folder's) */
/* One app, by the id it is started with (the <id> of
 * Exec=x7-launch --app <id>, or the .app file's name without its extension
 * for an app started another way). The Apps tab is hidden when no app the
 * card has passes this. The built-in emulators and the File Manager
 * (sec_app_never_child) never pass while child mode is on, whatever the
 * lists say. */
int sec_app_never_child(const char *id);	/* the id is one of them:
						   pure check, gate on
						   sec_child_on() */
int sec_app_visible(const char *id);

/* --------------------------------------------------------- child mode */

/* The two ways child mode describes what may be used. Each keeps its own
 * lists, so switching between them loses neither. */
enum { SEC_MODE_BLOCK, SEC_MODE_ALLOW };

/* Turn child mode on or off. On needs a PIN (a way to leave it); off is the
 * parent's business, which the page asks for with sec_verify_pin() first.
 * SEC_OK, -1 no PIN, SEC_IO not saved: the mode then stays as it was. */
int sec_child_set(int on);
int sec_mode(void);
int sec_mode_set(int mode);

/* One system's, game's or app's switch in the mode child mode uses: 1 means
 * visible, 0 hidden. sec_system_set(folder, 0) in allow mode also drops
 * that system's single games and exceptions from the list.
 * sec_game_set(folder, entry, 0) inside an allowed system hides that one
 * game; outside it, it removes it from the allowed list. Both take the
 * child's favorite mark away with it (below). sec_game_list_off() is
 * sec_game_set(folder, entry, 0) with the mark left as it is: a favorite
 * goes on showing. For a folder's entry that is taken apart: each game in
 * it gets one of its own. */
int sec_system_rule(const char *folder);
int sec_system_set(const char *folder, int on);
int sec_game_rule(const char *folder, const char *entry);
int sec_game_set(const char *folder, const char *entry, int on);
int sec_game_list_off(const char *folder, const char *entry);
int sec_app_rule(const char *id);
int sec_app_set(const char *id, int on);
int sec_app_forget(const char *id);	/* uninstalled: drop both lists' entry */
int sec_app_unallow(const char *id);	/* another app's now: the Allow one */

/* The child's favorites: the parent's choice, one list for both modes, and
 * not the gamelist's favorites (those are the parent's own). In child mode
 * they are the stars, the top of the lists and Home's Favorites (games.c).
 * A favorite is always visible there: sec_game_rule() is 1 for it and its
 * system shows, with this game alone when the system is blocked. The first
 * answers with child mode off too. The second: SEC_OK, -1 it cannot be
 * marked (or the list is full), SEC_IO not saved. */
int sec_game_fav(const char *folder, const char *entry);
int sec_game_fav_set(const char *folder, const char *entry, int on);

/* What the lists hold, for the page that shows them even while the card is
 * pulled: SEC_LIST_SYS entries are folder names, SEC_LIST_GAME,
 * SEC_LIST_GAME_HIDDEN and SEC_LIST_FAV (the child's favorites, the same in
 * both modes) entries are "folder/entry", SEC_LIST_APP entries are app
 * ids. */
enum { SEC_LIST_SYS, SEC_LIST_GAME, SEC_LIST_GAME_HIDDEN, SEC_LIST_APP,
       SEC_LIST_FAV };
int sec_list_count(int kind);
const char *sec_list_item(int kind, int i);
/* Remove one stored entry from the list the kind maps to in the mode child
 * mode uses (a game's with the child's favorite of the same key): 0 removed
 * and written, SEC_IO the write was refused, -1 it was not on that list (or
 * the kind is not one of the five, or entry is NULL).
 * The setters are no-ops for an entry already on the list, so a stale entry
 * the card no longer has is removed this way (docs/SECURITY.md 4.3). */
int sec_list_remove(int kind, const char *entry);

/* ------------------------------------------------- the play allowance */

int sec_limit_min(void);		/* 0: no allowance */
/* The allowance in minutes (0..1440). Setting it starts a fresh round: the
 * terms changed, so what the last round counted is behind. */
int sec_limit_set(int minutes);

/* While a game or an app runs: sec_play_start() when it starts,
 * sec_play_tick() about once a second (it returns the SEC_WARN_* bits),
 * sec_play_stop() when it ends. mono_ms is now_ms()'s clock: it does not
 * jump when the user sets the time. */
void sec_play_start(long long mono_ms);
int sec_play_tick(long long mono_ms);
void sec_play_stop(long long mono_ms);
/* The game runs but is not being played: the in-game menu is up, or the
 * console is in standby. on=1 holds the count (tick first: what came before
 * mono_ms counts, its warnings with it); ticks while held count nothing and
 * report nothing; on=0 counts again from mono_ms. */
void sec_play_hold(int on, long long mono_ms);

/* A button press - any key, the D-pad and sticks as buttons, FN, VOL and
 * POWER included: the idle pause of the count runs from the last press.
 * The input layer feeds every press it sees; mono_ms is the press's own
 * stamp on now_ms()'s clock. */
void sec_press(long long mono_ms);

int sec_play_left_s(void);	/* -1: no allowance in force */
int sec_limit_locked(void);	/* used up: the lock screen, until "New day" */
int sec_play_used_s(void);	/* played this round */
/* "New day" from the lock screen, after the PIN: the count starts fresh and
 * the lock lifts - the only way it lifts. 0 ok, SEC_IO the card would not
 * take it (reset either way). */
int sec_new_day(void);
/* write what was counted now (a switch-off, or the end of a game) */
void sec_play_flush(void);

/* ------------------------------------------------ the time's-up state */

#define SEC_STATE_WAIT_MS 5000		/* how long the save may take */
#define SEC_LIMIT_BANNER_MS 2000	/* the timer banner before the exit */
/* The wait for the state's file after SAVE_STATE_SLOT
 * (x7emu.h: X7EMU_LIMIT_SLOT, x7emu_state_path()): 0 keep waiting, 1 it is
 * there, 2 SEC_STATE_WAIT_MS has passed (the caller still exits). */
int sec_wait_state(const char *path, long long started_ms,
		   long long now_ms);

/* Remember (for one resume) the state saved when time ran out, and ask
 * later whether this game has one to load. Kept with the playtime file, so
 * it survives a restart. */
int sec_resume_note(const char *folder, const char *entry,
		    const char *state);
int sec_resume_pending(const char *folder, const char *entry);
const char *sec_resume_state(void);
/* it was loaded (or could not be): never again for this record */
int sec_resume_done(const char *folder, const char *entry);
/* The warning line for the emulator's command FIFO from a tick's events:
 * "X7_OSD timer <minutes left>\n" (the emulator draws the timer banner over
 * the game). 1 written, 0 when the events say nothing. */
int sec_play_banner(char *dst, size_t n, int events);

/* ------------------------------------------------------------- the KDF */

/* SHA-256, HMAC-SHA256 and PBKDF2-HMAC-SHA256 (RFC 8018), written here
 * because the frontend links no crypto library and forking sha256sum per
 * try would be slower and no safer. Exposed for the tests' test vectors. */
struct sec_sha256 {
	unsigned int h[8];
	unsigned long long n;	/* bytes hashed so far */
	unsigned char buf[64];
	size_t fill;
};
void sec_sha256_init(struct sec_sha256 *s);
void sec_sha256_update(struct sec_sha256 *s, const void *data, size_t n);
void sec_sha256_final(struct sec_sha256 *s, unsigned char out[32]);
void sec_sha256(const void *data, size_t n, unsigned char out[32]);
void sec_hmac_sha256(const void *key, size_t keylen, const void *msg,
		     size_t msglen, unsigned char out[32]);
void sec_pbkdf2_sha256(const void *pass, size_t passlen, const void *salt,
		       size_t saltlen, unsigned int iters,
		       unsigned char *out, size_t outlen);

/* the tests' clock: wall seconds to read instead of time(NULL); 0 restores
 * the real clock. The play time does not use the clock at all any more;
 * only the PIN's cool-down does. */
void sec_clock_override(long long wall);

/* the tests' own view: whether a write is refused, and what is in memory
 * with it (tests/security links it; the console never calls it) */
int sec_test_writable(void);
/* the tests' own view: SHA-256 compressions run so far, to measure deltas
 * (tests/security links it; the console never calls it) */
unsigned long long sec_test_blocks(void);

#endif
