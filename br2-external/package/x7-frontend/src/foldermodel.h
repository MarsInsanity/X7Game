// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * foldermodel - the folder the game list shows for a sub-folder
 * (assets/models/folder/folder.json, packed by tools/frontend/mkmodels.py
 * into folder.x7f). tools/models/folder.py is the reference for what is done
 * with it: the folder's games stand in its pocket as their system's media
 * models, each with the game's picture on its label, and the folder takes
 * the accent's colours.
 *
 * x7f_place() is folder.py's place(): the placement of one media model as a
 * transform of the media mesh's own points (r3d draws it with the folder).
 */
#ifndef X7_FOLDERMODEL_H
#define X7_FOLDERMODEL_H

#include <stdint.h>

#include "r3d.h"
#include "scene.h"

#define X7F_MAX_GAMES	3
#define X7F_MAX_ACCENT	4

/* tri.group of the folder's mesh */
#define X7F_G_EMPTY	0x80	/* drawn only when no game is shown */
#define X7F_G_ACCENT	0x0F	/* 0: an ordinary colour, i: accent i */

struct x7_folder {
	float view_yaw, view_pitch;
	float box_w, box_h;	/* what one game's media are fitted into */
	float depth_max, back, gap, sink;
	int naccent;
	struct {
		float l, s;	/* the accent's hue at lightness l, its
				   saturation times s (at most 1) */
	} accent[X7F_MAX_ACCENT];
	struct {
		float x, top, roll;	/* centre, height of the top, degrees */
	} slot[X7F_MAX_GAMES][X7F_MAX_GAMES];	/* [n - 1][i]: i of n games */
	int nbare;		/* triangles drawn with games shown */
	int color_key;		/* what x7f_colors() was last called for; -1:
				   the colours are as packed */
	struct x7_mesh mesh;	/* all of it, with the papers (no games) */
	struct x7_mesh bare;	/* the same arrays, without the papers */
};

/* 0 on success; a bad or damaged file is refused (and nothing is left
 * allocated) */
int x7f_load(const char *path, struct x7_folder *f);
void x7f_free(struct x7_folder *f);

/* the colour the accent materials are drawn in: col[i] for accent i
 * (0 .. naccent - 1). The papers' colours follow too. */
void x7f_colors(struct x7_folder *f, const uint16_t col[X7F_MAX_ACCENT],
		int key);

/* The mesh to draw for n games shown (0: the folder with its papers). */
const struct x7_mesh *x7f_mesh(const struct x7_folder *f, int n);

/* Where the n media meshes media[0..n-1] (game 0 first) stand: pre[i] is
 * applied to the points of media[i]. 0 on success, -1 for no media, a media
 * mesh with no extent, or n outside 1 .. 3. */
int x7f_place(const struct x7_folder *f, const struct x7_mesh *const *media,
	      int n, struct r3d_pre *pre);

/* out = a after b: the points go through b first, then through a (a page
 * that poses the folder, as the list view's shelf does, poses the games'
 * media the same way). out may be a or b. */
void x7f_compose(const struct r3d_pre *a, const struct r3d_pre *b,
		 struct r3d_pre *out);

#endif
