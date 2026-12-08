// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * games - the data: systems from /usr/share/x7game/systems.txt (like
 * x7-browser), their display names and models, and the games of a system
 * in /share/roms/<folder>.
 */
#ifndef X7_GAMES_H
#define X7_GAMES_H

#include <stddef.h>
#include <stdint.h>

#include "scene.h"

#define G_MAX_SYSTEMS	64
#define G_MAX_EMU	4

struct gsystem {
	char folder[32];
	char name[64];		/* display name: the name column of systems.txt */
	char emu[G_MAX_EMU][32];
	int nemu;
	int has_model;		/* <id>.x7s in the models directory */
	int ngames;		/* counted at start, kept */
};

struct ggame {
	char name[128];		/* display name */
	char file[512];		/* full path of the startable file */
	int label_missing;	/* the label file is missing or bad: do not
				   try again until the system is opened
				   again (games_label_forget()) */
};

/* prefix every absolute path with $X7FE_ROOT in a headless build */
void path_of(char *dst, size_t n, const char *path);

int  games_init(void);			/* systems + game counts; 0 ok */
int  games_nshown(void);		/* systems with at least 1 game */
const struct gsystem *games_get(int i);	/* i-th shown system */
/* the games of the i-th system, built on first call and kept */
const struct ggame *games_list(int i, int *n);
int  games_share_ready(void);		/* /share/roms exists */
const char *games_share_problem(void);	/* x7-browser's warning, or NULL */

/* The model of the i-th shown system, loaded lazily the first time it is
 * shown and kept; NULL when the system has no (usable) model file. */
struct x7_system *games_model(int i);
/* Give memory back before a game is launched: free every loaded
 * model except the i-th shown system's, and every game list except the
 * i-th's. i < 0 frees everything. */
void games_models_free(int keep);
void games_lists_free(int keep);

/* The cartridge labels (roms/<folder>/media/x7/<key>.x7l, RGB565).
 * games_label() returns the picture of the game from the cache, or NULL
 * when it is not cached (yet); *w, *h receive its size. games_label_load()
 * tries one file once: 1 when the label is in the cache afterwards,
 * 0 when the file is missing, bad or memory ran out (a missing or bad
 * file is then not tried again until games_label_forget()). */
const uint16_t *games_label(int i, int g, int *w, int *h);
int games_label_state(int i, int g);	/* 0 not loaded, 1 loaded,
					   2 missing or bad */
int games_label_load(int i, int g);
void games_label_free(void);		/* free the whole cache (before a
					   game is launched) */
void games_label_forget(int i);		/* forget the missing marks of the
					   i-th system (when it is opened
					   again) */

#endif