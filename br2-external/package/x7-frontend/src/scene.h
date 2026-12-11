// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * scene - a system file (.x7s, packed by tools/frontend/mkmodels.py): the
 * console and its media mesh, the moving parts, the media path and the
 * steps. x7s_state() is an exact port of tools/models/scene.py System.state().
 */
#ifndef X7_SCENE_H
#define X7_SCENE_H

#include <stdint.h>

#define X7_PART_KIND_HINGE	0
#define X7_PART_KIND_SLIDE	1

/* triangle flags (struct x7_tri.flags) */
#define X7_TRI_IMAGE	0x01	/* bit0: draws the game's picture */
#define X7_TRI_SHELL	0x02	/* bit1: part of the cartridge's plastic shell */
/* The settings-page models (assets/models/settings) add two kinds of
 * material, drawn as tools/models/render.py draws them: glow (e_RRGGBB) is
 * a solid colour with no shading; glass (g_RRGGBB_N) is drawn after every
 * solid triangle, both sides, far to near, z-tested but not z-written, and
 * blended N/8 over what is behind it. N (1..7) sits in bits 4-6. */
#define X7_TRI_GLOW		0x04	/* bit2: unshaded */
#define X7_TRI_GLASS		0x08	/* bit3: blended, see above */
#define X7_TRI_ALPHA_SHIFT	4
#define X7_TRI_ALPHA_MASK	0x70	/* glass opacity in eighths */
#define X7_TRI_ALPHA(f)		(((f) & X7_TRI_ALPHA_MASK) >> X7_TRI_ALPHA_SHIFT)
/* bit7, settings models only (setmodel.c; set by mkmodels.py): the
 * triangle's colour is the one the live value replaces. The renderer
 * ignores it. */
#define X7_TRI_TINT		0x80

struct x7_part {
	char name[16];
	int kind;
	float pivot[3], axis[3], angle, slide[3];
};

struct x7_vert {
	float p[3];
	uint8_t part;		/* 0xFF = body / not a moving part */
};

struct x7_tri {
	uint16_t a, b, c, color;
	uint8_t flags;		/* X7_TRI_IMAGE, X7_TRI_SHELL, GLOW, GLASS */
	uint8_t group;		/* settings models: the triangle's group
				   (seg, level, bolt...), 0 = none; the
				   packed byte after flags */
	uint8_t glass0;		/* .x7s: packed as glass (X7_TRI_GLASS):
				   the see-through shell x7s_shell()
				   recolours, opaque or not */
	float uv[6];
};

struct x7_mesh {
	int nverts, ntris;
	float aspect;
	uint16_t fallback;
	struct x7_vert *v;
	struct x7_tri *t;
	float bmin[3], bmax[3];	/* computed at load */
	int nshell;		/* triangles packed as glass (glass0) */
	uint32_t shell_key;	/* the colourway x7s_shell() last gave them,
				   0: as packed */
};

struct x7_pose {
	float pos[3], rot[3];
};

struct x7_step {
	float time;
	int ma, mb;
	uint32_t open, close;
};

struct x7_system {
	float view_yaw, view_pitch;
	int nparts;
	struct x7_part part[8];
	int npath;
	struct x7_pose path[8];
	int nsteps;
	struct x7_step step[8];
	float total;
	struct x7_mesh console, media;
};

int  x7s_load(const char *path, struct x7_system *s);	/* 0 ok */
void x7s_free(struct x7_system *s);
/* A console whose shell is glass (the Ports R36S) in a colourway: every
 * triangle packed as glass (glass0) gets colour c, see-through at
 * opacity8 eighths (1..7), or solid at 8 (and above), as setmodel's
 * x7m_shell() does for the Settings R36S. Again with other numbers, it
 * changes them back and forth; the same ones again cost nothing. A mesh
 * with no glass is left as it is. */
void x7s_shell(struct x7_mesh *m, uint16_t c, int opacity8);
/* exact port of tools/models/scene.py System.state(): t in 0..1 */
void x7s_state(const struct x7_system *s, float t,
	       struct x7_pose *pose, float open[8]);

#endif