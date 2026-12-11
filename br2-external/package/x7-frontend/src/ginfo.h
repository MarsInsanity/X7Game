// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ginfo - what the frontend shows of a game's metadata (gmeta.h): the line
 * under the game's name on the Game page (the rating as stars, the year,
 * the genre), and the Game info page that the Options panel opens (the
 * description, then Rating, Released, Genre, Players, Developer and
 * Publisher).
 *
 * The Options panel belongs to the Game page, not to the Settings pages,
 * so Game info is not a page of nav.c: like the colour page it is a panel
 * of the Game page (panel 4) that covers the screen under the header,
 * scrolls on its own, and goes back to the Options panel with B. While it
 * is up, no 3D is drawn under it.
 */
#ifndef X7_GINFO_H
#define X7_GINFO_H

/* the line under the name of the game <game> of the <sys>-th shown system;
 * nothing when the game has none of the fields. Its text is made once per
 * selection. */
void ginfo_draw_line(int sys, int game);

/* the Game info page */
void ginfo_open(int sys, int game);
/* the same page as a port's "Needs game files" (ports.h): the files of
 * its required_file_sets, the folder they go in, its setup guide's address
 * and QR (frogui/port-help/<id>.png, decoded by x7-thumb). Opened by A on
 * a GPORT_FILES port; B goes back to the Game page. A port that turned out
 * damaged or not for this console says so as a toast instead */
void ginfo_open_port(int sys, int game);
int  ginfo_is_open(void);
void ginfo_key(int k);
/* the scroll moves; 1 while it still does (the page is then redrawn) */
int  ginfo_tick(double dt);
int  ginfo_moving(void);
/* the page under the header, the whole screen as the clip */
void ginfo_draw(void);

#endif
