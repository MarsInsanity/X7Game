// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * shelfview - the Shelf views of the Games tab: a bookcase of two shelves.
 *
 * The lower shelf holds the page's items as spines standing side by side,
 * each with its name written down it, as games stand in a cabinet: the
 * systems on Home, the games (and the folders that sort them) on a Game
 * page. The pick is pulled up out of the row, outlined in the accent; Left
 * and Right go along the row, which slides to keep the pick in view.
 *
 * The upper shelf shows the pick, standing on it: on Home its console (the
 * carousel's model) with the system's name and its number of games; on a
 * Game page its cartridge (or disc, card...) as the Game carousel draws
 * it, in its colour with its box art on the label, with what is known of
 * the game beside it - the List view's rating, year, genre and players -
 * or a folder's model with its first games in the pocket and how many
 * games it holds. A system without a media model shows the box art flat.
 * The upper shelf is drawn into the 3D frame under the model, whose foot
 * stands on its top face, still, with its shadow on the wood round it; a
 * new pick is set down onto it from a little above.
 *
 * A spine has the game's own cartridge colour when the user picked one for
 * it (greyed when no core here runs it); every other spine takes one of a
 * few muted colours, chosen by its name, so a shelf looks like a shelf and
 * a spine keeps its colour from one visit to the next. Folders are spines
 * in the accent's colour with a tab at the top and their count at the foot.
 *
 * The page goes and comes as the List view's does (views.c's places), the
 * console on Home with it; on the launch the spines go left and the box art
 * lifts off the top. Right to left the bookcase is mirrored: the row starts
 * at the right, the display stands at the right with its text at the left.
 *
 * Reduce motion: Mild and Max put a new pick on the shelf at once (no
 * set-down); Max also moves the row and the pick's lift at once.
 */
#ifndef X7_SHELFVIEW_H
#define X7_SHELFVIEW_H

#include "views.h"

extern const struct view shelfview_systems, shelfview_games;

#endif
