// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * scenes - the 3D items of each page and transition (scenes.c) and
 * the timeline of the launch and the return.
 */
#ifndef X7_SCENES_H
#define X7_SCENES_H

#include "r3d.h"

/* the launch timeline (s) */
#define L_TXT		0.35f	/* the cartridges slide/lift out */
#define L_RISE0		0.15f	/* the console starts rising */
#define L_RISE		0.45f
/* the media drop (DROP_CM, 90 cm) takes 0.45 s and ends exactly when the
 * steps start at L_STEPS0 (0.65), or the pose would jump when the steps
 * take over */
#define L_DROP0		0.20f	/* the media starts dropping */
#define L_DROP		0.45f
#define L_STEPS0	0.65f	/* the system's steps start */
#define L_HOLD		0.25f
#define L_CRT		0.40f

/* the return timeline (s) */
#define R_CRT		0.30f	/* the CRT turns on */
#define R_RISE		0.40f	/* the media rises, the console slides */
#define R_CAR		0.40f	/* the carousel comes back */

void float_tick(double dt);
/* the centred item's floating on an item of another page (a list's model
 * on its ledge): the carousel's tilt and bob, none when the floating is
 * off; float_on(): it floats this frame (the envelope is up and Reduce
 * motion lets it) */
void float_item(struct r3d_item *it);
int  float_on(void);
/* The Home carousel is endless: it wraps from the last system to the
 * first and back. home_move() takes the selection `steps` systems on
 * (negative: back) round the ring and aims the scroll at it; the scroll
 * keeps counting past the ends while it moves, and home_settle() brings
 * it back into the range of the systems once it rests. Nothing moves
 * with fewer than two systems. */
void home_move(int steps);
void home_settle(void);
float stage_total(void);
/* the stage as Reduce motion has it: the steps' length (Mild: a short
 * insert, MILD_STEPS), the hold after them and the CRT's (none with
 * Mild); when the launch's black frame comes, and when the return ends */
#define MILD_STEPS	0.6f
float stage_steps(void);
float launch_black_at(void);
float return_end(void);
/* on the return, when the Game page starts coming back (it takes R_CAR) */
float return_car_at(void);
void label_tick(void);
int build_home(struct r3d_item *items, int cap);
int build_game(struct r3d_item *items, int cap);
int build_home_off(struct r3d_item *items, int cap, float t);
int build_game_off(struct r3d_item *items, int cap, float t);
int build_game_out(struct r3d_item *items, int cap, float t);
int build_home_off2(struct r3d_item *items, int cap, float t);
int build_stage(struct r3d_item *items, int cap, float t, int *crt);
/* The Game page's centred cartridge of game <game> of the shown system
 * <sys>: its camera, slot, colour, label and floating, exactly as the
 * launch stage draws the selected cartridge at its start (t = 0, before
 * it lifts off). The Game Switcher's pick slides the cartridge into this
 * pose and hands over to launch_position(), so the launch goes on from it
 * without a jump. 0 ok, -1 no model. */
int scenes_cart_item(struct r3d_item *it, int sys, int game);
/* The console of the shown system sys as the Home carousel draws it (its
 * camera and its Handheld color), its box's centre at x, y (lo px), scale
 * times the carousel's centred size, not floating; it->bbox set. 0 ok,
 * -1 no model. */
int scenes_console_item(struct r3d_item *it, int sys, float x, float y,
			float scale);
/* The same for the Game page's entry game (of cur_sys): its cartridge (or
 * disc, card...) in its colour with its label, or a folder's model with
 * its first games in its pocket, as the Game carousel's centred one. 0 ok,
 * -1 no model. */
int scenes_media_item(struct r3d_item *it, int game, float x, float y,
		      float scale);
/* The folder model (games_folder()) in the accent's colours; NULL when
 * there is none. */
struct x7_folder;
struct x7_folder *scenes_folder(void);
/* The games in the pocket of the folder entry g of system sys: it->sub[]
 * gets the system's media with the games' box art (up to three), each
 * placed as the folder.json says and then through base (NULL: as it is);
 * only the first show (1..3) are drawn. Returns how many; the caller draws the folder's mesh for that many
 * (x7f_mesh()). */
int scenes_folder_subs(struct r3d_item *it, int sys, int g,
		       const struct r3d_pre *base, int show);
float crt_frac(float t, int st);

#endif
