// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * sfx - the frontend's sounds: soft clicks and short tones for the
 * buttons, the charger, the R36S of About and its game, and the cartridge
 * going in. The clips are assets/sfx/<action>-<sound>.wav
 * (tools/sfx/mksfx.py makes them), read when first played.
 *
 * Each action has two or three sounds to choose from, or Off (Settings ›
 * Sound), and the UI sounds have a volume of their own. Nothing plays
 * while the console's volume (x7-hwmon's, /run/x7-display.state) is 0 -
 * the card's amplifier is off then - or while it is in standby.
 *
 * The sound card is opened when a sound first plays (raw ALSA: the
 * kernel's PCM ioctls, as x7-hwmon uses the mixer's) and played by a small
 * thread; it keeps playing silence for a few seconds after a sound, as the
 * speaker amp is on only while the card plays and takes a while to come
 * up (a cold start plays a pre-roll of silence first), then closes. It is
 * given back before a game
 * or an app starts (sfx_release()) and not taken again until the frontend's
 * own loop runs once more (sfx_turn()). The in-game menu (FN) is silent:
 * the card is the game's, paused or not, and nothing of ours may take it
 * while the game might reopen it. The
 * test build has no card and no thread: it mixes on its own clock and
 * writes what the card would have played to X7FE_SFX_OUT (a WAV file).
 */
#ifndef X7_SFX_H
#define X7_SFX_H

enum {
	SFX_MOVE,	/* the focus or the pick moved */
	SFX_OPEN,	/* something opens or is confirmed */
	SFX_BACK,	/* back, out of a page */
	SFX_TAB,	/* L1/R1: another tab */
	SFX_TOGGLE,	/* a switch or a choice changed */
	SFX_BUMP,	/* the end of a list */
	SFX_PLUG,	/* the charger is plugged in */
	SFX_UNPLUG,	/* ... and pulled out */
	SFX_PUNCH,	/* the R36S is punched (About's Easter egg) */
	SFX_HOP,	/* it hops (the mini-game, Charge Hop) */
	SFX_SCORE,	/* a bolt collected, a stack passed */
	SFX_CRASH,	/* it hits a stack */
	SFX_GAMEOVER,	/* the game-over panel */
	SFX_SLIDE,	/* the cartridge slides into the console */
	SFX_CLICK,	/* ... and clicks home */
	SFX_COUNT
};

/* play the action's chosen sound (nothing when it is Off, the UI volume
 * is 0 or the console is silent); never blocks the frame loop */
void sfx_play(int id);
/* the same for the Sound page's choice: what the button itself started in
 * this same instant gives way, so only the chosen sound is heard */
void sfx_preview(int id);
/* give the sound card back (a game or an app starts, the frontend ends):
 * what plays stops, the thread ends, and no sound plays (the card stays
 * closed) until the next sfx_turn() */
void sfx_release(void);

/* The buttons' sounds, said once for every key in main.c's loop: what
 * the key changed tells which (a move, an opening, a back, a tab, the end
 * of a list), unless the page played one of its own meanwhile.
 * sfx_turn() also watches the charger (each loop turn, k -1 without a
 * key), and ends the hold of sfx_release(). */
void sfx_key_begin(void);
void sfx_turn(int k);

/* --------------------------------------------- for the Sound page */

#define SFX_VOL_KEY	"sfx_volume"	/* 0..100, SFX_VOL_DEFAULT unset */
#define SFX_VOL_DEFAULT	50
/* the silence the card plays first each time it starts, for the speaker
 * amp to come up (it is switched on with the stream); no page, a line in
 * x7-settings.cfg to try another (0..500 ms) */
#define SFX_PREROLL_KEY	"sfx_preroll_ms"
#define SFX_PREROLL_MS	150

/* the action's name and its section's on the page (N_() keys) */
const char *sfx_label(int id);
const char *sfx_group(int id);
/* the choices, as a choice row shows them (N_() keys): the sounds, then
 * Off; the one chosen (its index); choose one (0 ok, -1 not saved) */
const char *const *sfx_options(int id, int *n);
int  sfx_choice(int id);
int  sfx_set_choice(int id, int i);
/* the UI sounds' volume, 0..100 (0 ok, -1 not saved) */
int  sfx_volume(void);
int  sfx_set_volume(int pct);
/* the console is silent now: its volume is 0, or it is in standby */
int  sfx_silent(void);

#endif
