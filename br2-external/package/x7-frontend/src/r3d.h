// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * r3d - the 320x240 software rasteriser (lo/zb in gfx.c) and the camera,
 * ported from tools/models/render.py: flat shading, back faces culled,
 * z-buffer, perspective-correct depth and picture.
 */
#ifndef X7_R3D_H
#define X7_R3D_H

#include <stdint.h>

#include "scene.h"

struct r3d_cam {			/* tools/models/render.py Camera */
	float cyw, syw, cp, sp;		/* cos/sin yaw, pitch */
	float c[3], dist, f;		/* centre, distance, focal (fov 30 deg) */
	float s, pcx, pcy;		/* fit scale, projected bbox centre */
};

/* Fit like render.py Camera(yaw, pitch, scenes, w=box_w, h=box_h) but with
 * fit 1.0 instead of 0.86. pts = n points (x,y,z). */
void r3d_fit(struct r3d_cam *cam, float yaw, float pitch,
	     const float *pts, int n, float box_w, float box_h);

/* struct r3d_item has .grey (views.c sets it only then) */
#define R3D_GREY	1

/* A placement applied to a mesh's points before anything else: p' = m*p + o
 * (the folder stands its games' media in its pocket with it). */
struct r3d_pre {
	float m[3][3];
	float o[3];
};

/* A mesh drawn with its parent item: the parent's place on the screen,
 * camera and tilt, its own mesh, picture and placement. */
struct r3d_sub {
	const struct x7_mesh *mesh;
	const uint16_t *tex; int tw, th;
	struct r3d_pre pre;
};

#define R3D_MAX_SUB	3

struct r3d_item {
	const struct x7_mesh *mesh;
	const struct r3d_cam *cam;
	float x, y;			/* projected bbox centre lands here, lo px */
	float scale;			/* multiplies cam->s */
	float tilt[3];			/* deg about X, Y, Z, about the mesh bbox
					   centre (floating) */
	const struct x7_pose *pose;	/* media pose in console space, or NULL */
	const struct x7_part *parts;	/* console parts, or NULL */
	const float *open;
	int nparts;
	const uint16_t *tex; int tw, th;	/* label picture (RGB565), or NULL */
	/* 1: stretch the whole picture into the mesh's image area instead of
	 * centre-cropping it to the area's aspect (r3d_crop_rect's rule). */
	int stretch_picture;
	uint16_t tint, tint_ref;	/* recolour the shell: tint 0 = none */
	int grey;			/* 1: every colour and the label in greys,
					   lifted (a game that cannot start) */
	const struct r3d_pre *pre;	/* placement of the mesh's points, or
					   NULL (set by r3d for a sub item) */
	const float *pivot;		/* the tilt's pivot (3 floats), or NULL:
					   the mesh's bottom centre */
	int bbox[4];			/* out: x0, y0, x1, y1 drawn, for dirty rows */
	/* The folder: its mesh is the item's, and up to three more meshes
	 * (the games' media) are drawn with it, each placed by its own
	 * r3d_pre, all tilting about the item's own mesh (the tilt's pivot
	 * is the bottom centre of mesh). r3d_draw() and r3d_bbox() take them
	 * in. nsub 0: a plain item. */
	int nsub;
	struct r3d_sub sub[R3D_MAX_SUB];
};

/*
 * Drawing a frame with glass and glow (the settings models):
 *
 *   for each dirty row: clear lo to the page's BACKGROUND colour (not white)
 *                       and zb to 0
 *   for each item:      r3d_draw(item, dy0, dy1);   // solids; queues glass
 *   r3d_flush_glass();                              // then ALL the glass
 *
 * r3d_draw() draws the item's solid triangles (glow ones unshaded, with
 * z-write, like any solid) and QUEUES its glass triangles (flag
 * X7_TRI_GLASS, opacity N in bits 4-6) after transforming, culling nothing
 * and shading them. Only bits 0-6 of x7_tri.flags mean anything to r3d; bit
 * 7 (the settings loader's pack-time TINT mark) is ignored, and so are the
 * glass/glow bits of an image triangle's picture (an image triangle with
 * GLASS is drawn as flat glass in its colour). r3d_flush_glass()
 * sorts everything queued this frame far to near and blends it over what
 * lo holds, so glass of one item shows the solids of every item behind it.
 * A caller that never draws glass need not call r3d_flush_glass() (it is
 * harmless: an empty queue), and r3d_draw() of a mesh with no glass
 * renders the same pixels as before. The queue is
 * emptied by r3d_flush_glass() and r3d_release(); a frame whose glass
 * is never flushed would leave it queued into the next one, so every
 * frame that calls r3d_draw() must end with r3d_flush_glass().
 *
 * What glass needs from the caller (no change to r3d for any of this):
 *  - Glass blends over the pixel that is in lo at that moment. The dirty
 *    rows are cleared before the items are drawn, so the clear colour is
 *    what shows through: it must be the page's backdrop colour, and
 *    anything the UI draws into hi after gfx_double_rows() is NOT seen
 *    through the glass.
 *  - Every row a glass triangle covers must be cleared and redrawn that
 *    frame (glass accumulates on what is already in lo: redrawing it over
 *    itself would darken/tint the picture frame after frame). r3d_bbox()
 *    covers glass too (it is the mesh box), so the usual dirty-row union
 *    of this frame's and last frame's item bboxes is enough, as long as the
 *    whole union is cleared, not just the rows of the item that has glass.
 *  - r3d_draw() is clipped to the scissor rows [sy0, sy1); the queued glass
 *    keeps the scissor of the call that queued it.
 *
 * The glow halo (the "radioactive" look of a glow material):
 *
 *   r3d_flush_glass();
 *   r3d_glow_halo(strength);        // after the glass, before the doubling
 *
 * r3d_draw() also queues every visible-side glow triangle it draws. The
 * halo finds the glow pixels that are still visible (glass over them does
 * not hide them), blurs their colour into light that spills out around
 * them, in the glow's own hue, and screens it onto the pixels that are not
 * glow; inside the glow it screens a lighter tint onto the glow pixels
 * deep in it (a hot centre). It reaches R3D_HALO_MARGIN pixels beyond the
 * glow. strength is in 1/256: R3D_HALO_BASE (256) is the look the owner
 * chose (variant B of the mock-ups), 0 does nothing, up to 1024.
 *
 * The pulse is the caller's: once per frame, with t in seconds,
 *
 *   strength = R3D_HALO_BASE + 64 * sinf(2 * M_PI * t / 2.0f)
 *
 * i.e. 192 .. 320, the look-B base at the mean, a period of 2 s.
 *
 * Cost, MIPS 74K instructions per frame for the battery (the glow about 235
 * x 130 px, the halo over half the picture): r3d_glow_halo() about 2.6 M
 * (finding the glow pixels, blurring, applying), r3d_glow_halo_reuse() about
 * 1.0 M (applying only); a glow over the whole picture 4.4 M and 1.6 M. A
 * pulse frame therefore calls r3d_glow_halo_reuse(strength) in place of
 * r3d_glow_halo(strength) while the glow's pixels are the same as in the
 * last r3d_glow_halo() (same models, camera, positions, levels, and nothing
 * drawn over the glow that was not before: only the strength changed) and the
 * same rows are drawn. It uses the analysis the last full call left (the mask,
 * the blur) and drops this frame's queued glow; with no analysis it is the
 * full call. Call the full one whenever any of that changes. Either one
 * leaves the frame's other pixels as the halo's rules say.
 *
 * Because the halo is screened onto what is in lo, the frame must:
 *  - clear and redraw every row it touches, every frame the glow is shown
 *    (a halo applied twice would be brighter and brighter): the dirty rows
 *    must cover the glow items' bbox widened by R3D_HALO_MARGIN pixels (the
 *    halo is clipped to the rows r3d_draw() was given, so rows left out cut
 *    it off);
 *  - call r3d_glow_halo() once per frame that drew glow, after
 *    r3d_flush_glass(), even with strength 0 (it drops the frame's glow
 *    triangles; the queue is also dropped when the next frame's
 *    r3d_flush_glass() has run without it);
 *  - hold the glass of the frame in lo before the halo: the halo goes over
 *    glass, and glass is not part of the glow.
 * A frame without glow, or strength 0, leaves every pixel as it was.
 * The halo's memory (at most about 175 KB, grown to the glow's size and
 * freed by r3d_release()) is allocated by the first call that has glow.
 */
#define R3D_HALO_BASE	256
#define R3D_HALO_MARGIN	24
void r3d_draw(struct r3d_item *it, int sy0, int sy1);	/* scissor rows */
void r3d_flush_glass(void);		/* draw and empty the glass queue */
int  r3d_glass_pending(void);		/* glass triangles queued right now */
void r3d_glow_halo(int strength);	/* see above; 256 = look B, 0 = off */
void r3d_glow_halo_reuse(int strength);	/* the same, without the analysis */
int  r3d_glow_pending(void);		/* glow queued for this frame's halo */
void r3d_bbox(struct r3d_item *it);			/* only it->bbox */

/* The default label picture (128x64 RGB565), generated once.
 * It is malloc'd; r3d_release() gives it back before a game is launched
 * (it is built again the next time it is needed). */
const uint16_t *r3d_default_label(int *w, int *h);

/* The part of a tw x th picture a picture area of aspect `area` (width
 * over height) shows, as fractions of the picture: uv = { u0, u1, v0, v1 },
 * centred and never stretched. A picture wider than the area loses its
 * sides, one taller than it loses its top and bottom, one of the area's own
 * shape nothing (tools/frontend/mklabel.py cuts the same way). No area
 * shape (0) or no picture size: all of it. */
void r3d_crop_rect(float area, int tw, int th, float uv[4]);
/* 1 when the built-in placeholder label keeps its light title bar on a
 * label area of this aspect: only when what the crop shows holds the whole
 * bar (a wide label, about 1.53 to 2.46; on any other the bar would run
 * edge to edge or be cut across, and r3d_draw() samples the placeholder
 * without it) */
int r3d_label_bar(float area);
void r3d_release(void);

#endif