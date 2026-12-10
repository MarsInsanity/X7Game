// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * emptyhome - the Games tab with no games: where the games go on the card
 * (X7DATA › roms › <system folder>), a file dragged into its folder, and A
 * to scan the card again.
 */
#ifndef X7_EMPTYHOME_H
#define X7_EMPTYHOME_H

/* the page under the header (draw_ui() on Home when no system has a
 * game); drawn with the state emptyhome_tick() fixed for the frame */
void emptyhome_draw(void);

/* the hint groups of the page; how many */
int emptyhome_hints(const char *const **letters, const char *const **labels);

/* Once a frame, before it is drawn (frame.c): the animation's state for
 * the frame. 1 when it changed, with the hi rows y0..y1 that must be
 * drawn again (the previous frame's place included); 0 when nothing of
 * it moved or the page is not up. */
int emptyhome_tick(int *y0, int *y1);

/* A on the page (SCAN AGAIN): a "Scanning for games..." frame, then the
 * rescan */
void emptyhome_look_again(void);

/* After a frame is drawn (main.c): a rescan asked for runs once its
 * frame is on the screen. 1 when games were found: the systems and the
 * counts are read again (games_init()), the caller refreshes Home the way
 * the start does (settings, pages, the last selection). */
int emptyhome_poll(void);

#endif
