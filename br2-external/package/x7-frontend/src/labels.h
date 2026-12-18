// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * labels - the slots of the label cache (labels.c). games.c empties
 * the slots of a list it frees or edits; the pictures are read through
 * the games_label*() functions of games.h.
 */
#ifndef X7_LABELS_H
#define X7_LABELS_H

#include <stdint.h>

#include "games.h"

/* the cartridge labels (roms/<folder>/media/x7/<key>.x7l, small RGB565
 * pictures the scraper app writes next to the gamelist.xml, converted
 * by tools/frontend/mklabel.py). Loading one costs SD-card I/O, so
 * the frontend loads at most one per frame; the cache holds LABELS of them,
 * the least recently used going first out. A slot is keyed by the
 * system's own index (games_sys_index(), not its place in the shown
 * list, which a delete can shift) and the game's place in its list;
 * the lists are kept, so the keys stay valid (games_lists_free()
 * empties the slots of a list it frees). */
#define LABELS		8

struct label_slot {
	int live;			/* the slot holds a label */
	int sys, game;		/* the system (own index) and the game */
	uint16_t *px;		/* w * h RGB565, row by row from the top */
	int w, h;
	/* the automatic cartridge colour read from the picture when it
	   was loaded, so it costs nothing per frame */
	uint16_t auto_color;
	int auto_ok;
	/* the load order, for the LRU: 64-bit, so the clock cannot
	   wrap on the 32-bit console */
	unsigned long long used;
};

extern struct label_slot lslot[LABELS];
extern unsigned long long lclock;

/* games.c's lists of the system si (its own index) changed: the pictures
 * of its folders' previews (games_folder_preview()) go too */
void labels_preview_drop(int si);

/* The automatic cartridge colour of a cached label: 1 and *out set when
 * the label is cached and gave a usable colour (a missing label, or one
 * still loading, gives 0). */
int games_label_auto(int i, int g, uint16_t *out);

/* games.c's tables, shared with labels.c only: it keys its cache by
 * them */
extern int shown[G_MAX_SYSTEMS];	/* the ones with at least 1 game */
extern int nshown;

/* the game lists, built when a system is first opened and kept; keyed
 * by the system's own index, as the models are */
extern struct ggame *lists[G_MAX_SYSTEMS];
extern int listn[G_MAX_SYSTEMS];

#endif
