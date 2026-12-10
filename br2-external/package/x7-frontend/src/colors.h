// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * colors - the cartridge colours a game can have: its own choice, the
 * automatic colour read from its label picture where the Cartridge colors
 * setting turns it on (all systems, the systems picked one by one, or
 * none), and the original colour (colors.c, with the per-system shell
 * reference and the small caches).
 *
 * A game's own choice always wins: the setting only changes the games
 * that have none, and only the reset of the cartridge colours removes the
 * choices.
 */
#ifndef X7_COLORS_H
#define X7_COLORS_H

#include <stdint.h>

/* 1 when the i-th shown system's media model has shell triangles; *ref
 * (when not NULL) receives its reference colour. */
int colors_shell_ref(int sys, uint16_t *ref);

/* The automatic colour of a game's loaded label: 1 and *out set when the
 * label is cached and gave a usable colour. */
int colors_label_auto(int sys, int game, uint16_t *out);

/* The game's own saved choice ("original", "auto", or a preset's lower
 * case name), or NULL when it has none. The pointer is valid only until
 * the next colors_*() call: a cache miss can evict the slot, so copy it
 * if it must outlive that call. */
const char *colors_choice(int sys, int game);

/* Save (or, with value NULL, clear) the game's own choice. 0 ok, -1 when
 * the settings file could not be written. */
int colors_set_choice(int sys, int game, const char *value);

/* Forget cached settings reads (a game was deleted or settings were
 * reloaded). */
void colors_invalidate(void);

/* The Cartridge colors setting, in frontend-games.cfg: "*" "*"
 * auto_colors = on (all systems; what older builds wrote for their one
 * switch), system (per system: a system's own "<folder>" "*" auto_colors
 * = on turns it on, no line is off) or off. No line at all is the
 * default: Per system with the Game Boys (gb, gbc, gba) on, whether they
 * have games yet or not. The first change made from the default writes
 * it out first (system, and the three lines), so a switch turned off is
 * never taken for "not set". The setters save at once: 0 ok, -1 the file
 * could not be written. */
enum { COLORS_AUTO_OFF, COLORS_AUTO_ALL, COLORS_AUTO_SYSTEMS };
int colors_auto_mode(void);
int colors_auto_set_mode(int mode);
/* the i-th shown system's own switch (what Per system uses) */
int colors_auto_sys(int sys);
int colors_auto_sys_set(int sys, int on);
/* the automatic colours are on for the i-th shown system */
int colors_auto_for(int sys);
/* The switch for one system where a game's options have it: All with
 * this system turned off becomes Per system with every other system on;
 * Off with it turned on becomes Per system with only this one; Per
 * system flips its own switch. */
int colors_auto_toggle_system(int sys);
/* Remove every game's own colour choice (nothing else). */
int colors_reset_choices(void);

/* The effective tint of a game: 1 and the tint and reference colours set
 * when its cartridge is recoloured, else 0 (draw it original). */
int colors_game_tint(int sys, int game, uint16_t *tint, uint16_t *ref);

/* The colour the colour page is browsing: overrides the game's effective
 * colour while open, so the centred cartridge shows it live. */
void colors_preview_set(int sys, int game, uint16_t tint);
void colors_preview_clear(void);

/* The presets' names: colors_preset_label() is the displayed name,
 * colors_preset_value() the setting value, both index 0..COLORS_NPRESETS-1
 * in tint.c's order. */
#define COLORS_NPRESETS	12
const char *colors_preset_label(int i);
const char *colors_preset_value(int i);
uint16_t colors_preset_tint(int i);

#endif
