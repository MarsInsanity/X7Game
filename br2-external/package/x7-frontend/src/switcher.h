// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * switcher - the Game Switcher (docs/GAME-SWITCHER.md): held FN on Home
 * opens it; the saved positions float as framed pictures; A on one slides
 * its cartridge out and into the console and the game goes on from there.
 */
#ifndef X7_SWITCHER_H
#define X7_SWITCHER_H

/* open it over Home (FN held on Home); nothing when the setting is off,
 * no position can be shown, or Home is not what is up (state ST_HOME and
 * no X7DATA repair question) */
void switcher_open(void);
/* the way back from a game left with the FN hold: the same, focused on
 * this game's position (that game first, whatever the clock said when it
 * was saved; the newest when it is not among them), and arriving instead
 * of opening - the frames rise from below while the return stage's
 * cartridge drops back behind its picture */
void switcher_open_game(const char *folder, const char *entry);
int  switcher_is_open(void);
/* the frame and the keys while it is open (main loop / nav hooks) */
void switcher_tick(long long now);
/* the framed pictures into lo, within the dirty lo rows [dy0, dy1)
 * (frame.c's render, in place of the page's own 3D part) */
void switcher_draw_lo(int dy0, int dy1);
/* the flat UI over them: the name, how long ago, the hints (ui.c's
 * draw_ui, under its clip) */
void switcher_draw(void);
int  switcher_key(int key);	/* 1 when taken */

#endif
