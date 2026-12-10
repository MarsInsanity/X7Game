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
 * The shelf with its shadows is worked out when the model changes (a new
 * system); the model on it is drawn when the pick changes, and the column
 * is kept as drawn, so the other frames copy it. While a button is held
 * the slow work (a new console's shelf, a label from the card) waits until
 * the pick rests.
 */
#ifndef X7_LISTVIEW_H
#define X7_LISTVIEW_H

#include "views.h"

extern const struct view listview_systems, listview_games;

#endif
