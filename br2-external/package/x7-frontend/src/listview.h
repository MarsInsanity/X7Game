// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * listview - the list views of the Games tab, the way Storage > Games
 * looks: the rows on the left (a name, and under it what the page knows
 * of it), the picked one's model standing on the shelf on the right with
 * its information on the shelf's front.
 *
 * Systems: the system's name and its number of games; the console on the
 * shelf. Games: the game's name and its stars, year and genre; its
 * cartridge or disc on the shelf, with its label and its colour, and its
 * rating, year, genre and players.
 *
 * The model floats as the carousel's centred item does. A new pick spins
 * it half way, to edge-on; there it becomes the new one (a console of
 * another system too) and spins on to face the front, while the ledge
 * eases to the height the new model needs. A held button keeps it edge-on
 * until the pick rests, so the slow work (a new console's shelf and its
 * shadows, a label from the card) is done once. The shelf with its
 * shadows is worked out when the model changes; the frames copy it and
 * draw the model over it, in the model's rows only while it floats.
 *
 * Reduce motion: Mild as Off (the floating and the spin are no opening
 * moves); Max: no floating, the new model and the ledge's height at once.
 */
#ifndef X7_LISTVIEW_H
#define X7_LISTVIEW_H

#include "views.h"

extern const struct view listview_systems, listview_games;

/* Where views.c has a list page drawn this frame, off its place (all 0: at
 * rest): the rows by rows_dx, rows_dy screen px, the ledge (and the text
 * on its front) by ledge_dx, ledge_dy frame px, the model by model_dx,
 * model_dy frame px. A page placed off its place does not spin. */
struct views_place {
	int rows_dx, rows_dy;
	int ledge_dx, ledge_dy;
	int model_dx, model_dy;
	/* the model's shadow on the ledge: 0 as it is, 1 gone (the launch
	 * lifts the model off the ledge, the return puts it back) */
	float fade;
};
extern struct views_place views_place;

#endif
