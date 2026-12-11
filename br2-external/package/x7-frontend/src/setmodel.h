// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * setmodel - the settings-page models (.x7m, packed by
 * tools/frontend/mkmodels.py): load one, and produce the mesh to draw for
 * a live value. The renderer (r3d) draws the result like any x7_mesh.
 *
 * .x7m is scene.c's mesh record with the model's live-value settings in
 * front of it; the format is documented in tools/frontend/mkmodels.py and
 * tools/frontend/README.md. The loader is bounds-checked: a truncated or
 * damaged file is refused, never read past.
 *
 * Output triangles are independent (three vertices each), like
 * tools/models/settings.py's scene: it makes the states easy to compare
 * with the reference and keeps the mesh below r3d's 4096-vertex limit. The
 * buffers are allocated once in x7m_load(); a state build never allocates.
 */
#ifndef X7_SETMODEL_H
#define X7_SETMODEL_H

#include <stdint.h>

#include "scene.h"

#define X7M_MAX_GROUPS		16
#define X7M_MAX_PRESETS		16
#define X7M_MAX_COLORS		8
#define X7M_MAX_CATEGORIES	16
#define X7M_MAX_FREE		8

/* r3d transforms at most 4096 vertices per mesh; the worst state of a
 * settings model is 3 vertices per triangle, so leave room for 1365. */
#define X7M_MAX_OUT_TRIS	1365

/* A storage bar never draws a stretch narrower than this, in centimetres,
 * so a share of a few thousandths is still visible. A stretch that grows
 * takes the width from the free space; if the shares already fill the
 * bar, all stretches are scaled down together so it still fits. */
#define X7M_MIN_STRETCH_CM	0.25f

enum x7m_type {
	X7M_SHELL = 0,		/* the R36S: a shell that takes a colour */
	X7M_LEVEL = 1,		/* the battery: a fill and a charging bolt */
	X7M_SEGMENTS = 2	/* the storage block: one stretch per category */
};

struct x7m_preset {
	char name[32];
	uint16_t color;		/* RGB565 */
	uint8_t opacity8;	/* opacity in eighths, 8 = solid */
};

struct x7m_color {
	float upto;
	uint16_t color;		/* RGB565 */
};

struct x7m_category {
	char id[16];
	char name[32];
	uint16_t color;		/* RGB565 */
	float preview;		/* the preview state's share */
};

struct x7m {
	enum x7m_type type;
	float view_yaw, view_pitch;
	int ngroups;
	char group[X7M_MAX_GROUPS][16];
	union {
		struct {
			int npresets;
			struct x7m_preset preset[X7M_MAX_PRESETS];
			int def;	/* default preset index */
		} shell;
		struct {
			int axis;	/* 0 x, 1 y, 2 z */
			float from, to;	/* the modelled fill range */
			int nfill;
			int fill[X7M_MAX_GROUPS];
			int ncharging;
			int charging[X7M_MAX_GROUPS];
			int ncolors;
			struct x7m_color color[X7M_MAX_COLORS];
		} level;
		struct {
			int axis;	/* 0 x, 1 y, 2 z */
			float from, to;	/* the bar */
			int segment, start_cap, end_cap;
			int nfree;
			int free_group[X7M_MAX_FREE];
			int ncat;
			struct x7m_category cat[X7M_MAX_CATEGORIES];
		} seg;
	} cfg;
	struct x7_mesh mesh;	/* the model as packed */
	struct x7_mesh out;	/* updated by each state call */
	struct x7_vert *ov;	/* owned output buffers */
	struct x7_tri *ot;
	int ov_cap, ot_cap;
};

struct x7m_share {
	int category;		/* index into cfg.seg.cat[] */
	float share;		/* fraction of the whole card */
};

/* Load a .x7m; NULL on a missing, truncated or malformed file. */
struct x7m *x7m_load(const char *path);
void x7m_free(struct x7m *m);

/* The R36S in a colour. preset >= 0 picks cfg.shell.preset[]; -1 uses the
 * given RGB565 colour and opacity. Opacity below 1 keeps the shell glass
 * with the opacity rounded to eighths; 1 or more makes it solid. */
int x7m_shell(struct x7m *m, int preset, uint16_t color, float opacity,
	      struct x7_mesh *out);

/* The battery at charge (0..1) and whether it is charging. */
int x7m_level(struct x7m *m, float charge, int charging, struct x7_mesh *out);
/* The same with the fill coloured as at colour_of (0..1) instead: a fill
 * on its way to its level (the Battery page opening) already has the
 * level's colour, not red and amber as it passes them. */
int x7m_level_as(struct x7m *m, float charge, float colour_of, int charging,
		 struct x7_mesh *out);

/* The storage bar. shares may be NULL (nshares 0): the json preview is
 * used. Otherwise each pair sets one category's share (fraction of the
 * whole card); a later pair for the same category wins, as a json object
 * would. */
int x7m_segments(struct x7m *m, const struct x7m_share *shares, int nshares,
		 struct x7_mesh *out);

/* The name of group index (1..ngroups), or NULL. 0 is no group. */
const char *x7m_group(const struct x7m *m, int index);

/* The R36S's default preset index, or -1 if this is not a shell model. */
int x7m_default_preset(const struct x7m *m);

#endif
