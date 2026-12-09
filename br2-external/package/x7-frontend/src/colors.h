// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * colors - the cartridge colours a game can have: its own choice, the
 * global "Auto cartridge colors" switch, and the automatic colour read
 * from its label picture (colors.c, with the per-system shell reference
 * and the small choice cache).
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

/* The global switch: 0 off (the default) / 1 on. colors_auto_set() saves
 * at once and returns -1 when the file could not be written. */
int colors_auto_on(void);
int colors_auto_set(int on);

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
