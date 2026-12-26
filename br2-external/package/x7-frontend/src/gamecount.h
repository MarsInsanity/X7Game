// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * gamecount - Home comes up with the game counts of the last time.
 *
 * To count the games is to read every system's folder and its gamelist.xml:
 * seconds on a card with thousands of games, at every start, and until then
 * there was nothing on the screen but "Loading games...". So the counts, and
 * what they were made from (struct gcount), stay on the card, in
 * /share/system/x7-games.cache, and the start takes them from there.
 *
 * They may be wrong: the card may have been in a PC since. A process beside
 * the menu, the last in line for the core and the card, looks at every folder
 * again right after the first picture. It reads a gamelist only where
 * something changed. The numbers that changed are put right in place; a
 * system that got its first game, or lost its last, comes or goes the next
 * time Home is at rest. Then the file is written again, by that process too.
 *
 * Without the file (or with one of another version, of other Hide switches,
 * without one of the systems, cut short) the games are counted first, as
 * always. So they are in child mode, whose counts leave games out, and in a
 * safe start, which reads and writes nothing of the kind.
 */
#ifndef X7_GAMECOUNT_H
#define X7_GAMECOUNT_H

/* games_init() for the start of the program: from the file, if it can be */
void gamecount_init(void);
/* After a frame: the process is started, asked, and what it found is taken.
 * home: Home is up and at rest, a system may come or go. 0 nothing new, 1 a
 * number changed, 2 the shown systems did (the indices of games_get() are
 * others now) */
int  gamecount_tick(int home);
/* The process ends at once: before a game or an app (they need the core and
 * the card), and before X7DATA goes away. It starts over when gamecount_tick()
 * is called again */
void gamecount_stop(void);

#endif
