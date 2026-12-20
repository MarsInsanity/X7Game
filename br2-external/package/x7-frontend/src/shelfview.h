// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * shelfview - the Shelf views of the Games tab: the pick standing on a
 * ledge across the screen, the page's items as spines on a shelf fixed to
 * the ledge's face.
 *
 * The ledge is the List view's (shelf.c), but across the whole screen and
 * shallow: the pick stands on its top in the display column, its shadows
 * cast on the wood (worked out once per model), floating over its contact
 * shadow as the List view's does: on Home its console with the system's
 * name and its number of games beside it; on a Game page its cartridge (or
 * disc, card...) as the Game carousel draws it, in its colour with its box
 * art on the label, with what is known of the game beside it - the List
 * view's rating, year and genre - or a folder's model with its
 * first games in the pocket and how many games it holds. A system without
 * a media model shows the box art flat on the ledge. The text stays on the
 * page above the ledge, not on it.
 *
 * The ledge's face runs down to the hint row. On it a wooden shelf holds
 * the page's items as spines standing side by side, each with its name
 * written down it: the systems on Home, the games (and the folders that
 * sort them) on a Game page. The pick is pulled up out of the row,
 * outlined in the accent; Left and Right go along the row, which slides to
 * keep the pick in view. A new pick turns the model as the List view's
 * (spin.h), waiting edge-on until a held button's pick rests.
 *
 * A spine has the game's own cartridge colour when the user picked one for
 * it (greyed when no core here runs it); every other spine takes one of a
 * few muted colours, chosen by its name, so a shelf looks like a shelf and
 * a spine keeps its colour from one visit to the next. Folders are spines
 * in the accent's colour with a tab at the top and their count at the foot.
 *
 * The page goes and comes as the List view's does (views.c's places), the
 * ledge and the model with it; on the launch the text goes right, the
 * model lifts off the top and the ledge and the spines' wooden shelf go
 * down off the bottom together, the shadow fading; the return brings
 * them back up. Right to left the page is mirrored: the row starts at
 * the right, the model stands at the right, its text at the left.
 *
 * Reduce motion: Mild floats at half the amplitude, as the List view does,
 * and changes the model at once once the pick rests (no spin); Max:
 * nothing floats, no spin, the row and the pick's lift move at once.
 */
#ifndef X7_SHELFVIEW_H
#define X7_SHELFVIEW_H

#include "views.h"

extern const struct view shelfview_systems, shelfview_games;

#endif
