// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * views - the ways the Games tab can show its two pages: Home (the
 * systems) and a system's Game page (its games).
 *
 * A view is a small table of what a page needs from it (struct view). The
 * frame, the buttons and the Customization page ask the view that is
 * chosen and never test which one it is, so another view is one more table
 * and one more line in its page's list. The carousels are the first views
 * (scenes.c), the lists the second (listview.c).
 *
 * Whatever the view, the selection is sel_sys on Home and sel_game on the
 * Game page, and A, X, START and B stay main.c's: they open, launch,
 * search and go back the same way in every view.
 *
 * The choice is kept in the system settings (x7-settings.cfg), one key per
 * page; no line is the first view (the carousel), so a settings reset
 * brings the carousels back.
 */
#ifndef X7_VIEWS_H
#define X7_VIEWS_H

#include "r3d.h"

enum { VIEW_SYSTEMS, VIEW_GAMES, VIEW_NPAGES };

#define SC_SYSTEMS_VIEW	"systems_view"	/* "carousel" (default), "list" or
					   "shelf" */
#define SC_GAMES_VIEW	"games_view"	/* "cartridges" (default), "list" or
					   "shelf" */

/* the moves between Home and a Game page (frame.c, main.c): Home -> Game
 * takes 0.75 s, the consoles going first and the cartridges coming from
 * 0.35; Game -> Home takes 0.65 s, the cartridges going first and the
 * consoles coming from 0.30. A page goes or comes VIEWS_MOVE_LO frame px
 * (down or up), as the carousels' items do */
#define TO_GAME_IN	0.35
#define TO_GAME_END	0.75
#define TO_HOME_IN	0.30
#define TO_HOME_END	0.65
#define VIEWS_MOVE_LO	200

struct view {
	const char *id;		/* its value in x7-settings.cfg */
	const char *name;	/* N_(): its name in Customization */
	/* the page's 3D items at rest, at most cap */
	int (*build)(struct r3d_item *items, int cap);
	/* the page going and coming on the moves between Home and a Game
	 * page, t s into the move (frame.c's timeline); NULL: the view has
	 * no move of its own and the page is gone or there at once */
	int (*build_out)(struct r3d_item *items, int cap, float t);
	int (*build_in)(struct r3d_item *items, int cap, float t);
	/* what the page draws into the 3D frame (gfx_lo) after the items,
	 * rows y0..y1, before they are doubled; NULL: nothing */
	void (*draw_lo)(int y0, int y1);
	/* the page's own text and pictures over the frame; NULL: ui.c's
	 * name line under the carousel */
	void (*draw)(void);
	/* a button on the page at rest, before main.c's; 1 used */
	int (*key)(int k);
	/* once per frame: 1 (bit) the page must be drawn again whole, 2 it
	 * moves (frames at 60 fps; its rows hook says which rows) */
	int (*tick)(double dt);
	/* what lets the memory go before a game starts, or while another
	 * tab is up; NULL: nothing held */
	void (*release)(void);
	/* the view in miniature, for the Customization page's card
	 * (viewcards.c): the page drawn into x, y, w, h (about a quarter of
	 * the screen) in the theme in use */
	void (*mock)(int x, int y, int w, int h);
	/* the page's items are a carousel: the launch stage lifts them off
	 * and brings them back, and the labels around the centre are loaded
	 * ahead. 0: the stage plays alone and the page loads its own */
	int carousel;
	/* a page with no 3D items of its own (a list) that moves all the
	 * same: draw_lo and draw are also called during the moves, the
	 * launch's start and the return's end, the page placed off its
	 * place as views_place says (listview.h) */
	int draws_moves;
	/* the frame rows (gfx_lo) the page changes by itself this frame
	 * (a model floating, spinning), with last frame's; 0: none. NULL:
	 * it never does */
	int (*rows)(int *y0, int *y1);
	/* draw_lo() paints every pixel of every row it is given (the frame
	 * need not clear them first) and zeroes the depth there */
	int fills_lo;
	/* When the only thing the page changes this frame is the model's
	 * rectangle on a resting shelf: its lo columns x0..x1 and rows
	 * y0..y1 (this and last frame's); 0: anything else. The frame then
	 * redraws just that rectangle and doubles it, leaving the UI around
	 * it as it is (the shelf's model stands clear of the text, header
	 * and spines) */
	int (*rect)(int *x0, int *y0, int *x1, int *y1);
	void (*draw_lo_rect)(int x0, int y0, int x1, int y1);
};

/* the view chosen for a page (VIEW_SYSTEMS, VIEW_GAMES) */
const struct view *view_of(int page);

/* the choices of a page, for the Customization rows: how many, the n-th,
 * the place of the chosen one, and the choice made (saved, and used at
 * once; 0 ok, -1 the setting could not be written: the view still
 * changes, as the other settings do) */
int view_count(int page);
const struct view *view_nth(int page, int n);
int view_pos(int page);
int view_set(int page, int n);
/* the views' names as a choice row takes them (N_() keys) */
const char *const *view_names(int page);

/* the frame's hooks (frame.c, ui.c, main.c) */

/* the page whose view is on screen with its text (-1: none: a move, the
 * stage, Search, another tab) */
int  views_page_up(void);
/* the 3D items of the Games page in the state it is in: at rest, or a
 * move between Home and a Game page t s in (not the stage: scenes.c's
 * build_stage()) */
int  views_build(struct r3d_item *items, int cap, float t);
/* a move between Home and a Game page skips what the views do not
 * animate */
void views_skip_moves(void);
/* the page's own part of the 3D frame, the dirty rows y0..y1; drawn
 * before the 3D items (a carousel's consoles going over a list's ledge in
 * a move, the stage's console rising past it), so the items are in front */
void views_draw_lo(int y0, int y1);
/* the frame rows the page changes by itself this frame (views' rows);
 * 0: none */
int  views_rows(int *y0, int *y1);
/* over the UI, in its clip: the text of a list page that moves (a move
 * between Home and a Game page, the launch, the return), which ui.c's
 * page text does not draw then */
void views_draw_over(void);
/* the page's text; 1 when the view drew it (ui.c then draws no name
 * line) */
int  views_draw(void);
/* the page's buttons, before main.c's; 1 used */
int  views_key(int k);
/* once per frame: 1 when the page must be drawn again whole */
int  views_tick(double dt);
/* the page's view is moving something (a list's glide): frames at 60 fps */
int  views_animating(void);
/* the views' memory goes (a game starts, another tab is up) */
void views_release(void);
/* the Game page's items are a carousel (see struct view) */
int  views_games_carousel(void);

/* The Game page's jump by first letter (L2/R2): dir > 0 to the first
 * game of the next group (or the last game), dir < 0 to the first game of
 * the current group, or of the previous one (or the first game). Sets
 * sel_game, aims the carousel at it and shows the letter badge. */
void views_letter_jump(int dir);
/* the letter badge's value for the favourites group (a star is drawn) */
#define VIEWS_FAV_LETTER	'*'

/* A game no core of the console runs (GMETA_UNSUPPORTED, arcadedb.c): it
 * is listed, greyed, says views_unsupported_text() where its information
 * goes, and A says it as a toast instead of starting it. */
int views_game_unsupported(int sys, int game);	/* of the shown system sys */
/* the colour a game's cartridge is drawn in: grey when it is unsupported,
 * else what colors_game_tint() says (same results) */
int views_game_tint(int sys, int game, uint16_t *tint, uint16_t *ref);
/* a game's cartridge item as it is drawn: its colour, or greyed whole when
 * it is unsupported (r3d's grey; without it, a grey shell) */
void views_game_look(struct r3d_item *it, int sys, int game);
const char *views_unsupported_text(void);	/* translated */
/* what a game's row says instead of what is known of it: a port's note
 * (ports_note(): needs game files, not for this console, damaged), else
 * views_unsupported_text() for a greyed game; NULL for any other */
struct ggame;
const char *views_game_note(const struct ggame *g);
/* why the game of the shown system sys does not start: for the toast A
 * gives on a greyed one (a port's reason, else views_unsupported_text()) */
const char *views_game_why(int sys, int game);
#define VIEWS_GREY	0x9492	/* RGB565, about #909090: light and dark */

#endif
