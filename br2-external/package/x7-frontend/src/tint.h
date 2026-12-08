/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tint - recolouring a cartridge's plastic shell, and the automatic colour
 * taken from a game's label picture. All colours are RGB565.
 */
#ifndef X7_TINT_H
#define X7_TINT_H

#include <stdint.h>

struct x7_mesh;

/* Recolour one shell colour. ref is the model's main shell colour (see
 * tint_shell_ref below) and target the colour the user chose: ref comes out
 * as target, the other shell colours keep their lightness relative to it so
 * grooves stay dark and edges light. */
uint16_t tint_recolor(uint16_t orig, uint16_t ref, uint16_t target);

/* The dominant shell colour of a mesh (the one covering the most surface,
 * used as the reference for tint_recolor). Returns 0 when the mesh has no
 * triangle flagged as shell, so 0 always means "no reference", never a
 * colour. */
uint16_t tint_shell_ref(const struct x7_mesh *m);

/* The automatic colour of a label picture (RGB565, w*h, row-major): its most
 * prominent saturated colour, toned down into a pleasant plastic range, or a
 * neutral grey when the picture is essentially grey. Labels are at most
 * 256x256, so pictures over 65536 pixels are rejected. Returns 1 and writes
 * *out, or 0 when the picture is unusable (NULL, empty or too large). */
int tint_from_picture(const uint16_t *px, int w, int h, uint16_t *out);

/* The offered preset colours, in this order: black, white, red, orange,
 * yellow, green, teal, blue, purple, pink, gold, smoke. */
#define TINT_NPRESETS	12
extern const uint16_t tint_presets[TINT_NPRESETS];
extern const char *const tint_preset_names[TINT_NPRESETS];

#endif
