// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * games - the data: systems from /usr/share/x7game/systems.txt (like
 * x7-browser), their display names and models, and the games of a system
 * in /share/roms/<folder>.
 */
#ifndef X7_GAMES_H
#define X7_GAMES_H

#include <stddef.h>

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

#endif