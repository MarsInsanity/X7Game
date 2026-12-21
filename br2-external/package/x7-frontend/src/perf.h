// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * perf - the work a frame does, counted (the test build only): the perf
 * tests pin these counts, not the clock. Every counter is reset and
 * printed by main.c's once-a-second report (the "work" line).
 */
#ifndef X7_PERF_H
#define X7_PERF_H

#ifdef X7_HEADLESS
struct x7pf {
	unsigned long long clear_px;	/* gfx_lo rows cleared (320 each) */
	unsigned long long double_px;	/* gfx_lo -> gfx_hi pixels doubled */
	unsigned long long fill_px;	/* gfx_hi pixels filled (gfx_fill) */
	unsigned long long cover_px;	/* gfx_hi pixels written through cover() */
	unsigned long long glyphs;	/* glyphs drawn (gfx_text / turned) */
	unsigned long long texts;	/* lines drawn (gfx_text) */
	unsigned long long fits;	/* gfx_text_fit / line measurements */
	unsigned long long turned;	/* gfx_text_turned calls */
	unsigned long long turned_px;	/* pixels turned text draws straight */
	unsigned long long r3d_calls;	/* r3d_draw items */
	unsigned long long r3d_verts;	/* vertices transformed */
	unsigned long long r3d_tris;	/* triangles rastered */
	unsigned long long r3d_spans;	/* scanline spans walked */
	unsigned long long r3d_px;	/* pixels depth-tested */
	unsigned long long r3d_hit;	/* pixels passing the depth test */
	unsigned long long r3d_tex;	/* textured pixels shaded */
	unsigned long long shelf_px;	/* shelf picture pixels blitted to lo */
	unsigned long long shelf_builds;/* shelf_build() calls */
	unsigned long long spines;	/* spine() calls (shelf view) */
	unsigned long long row_draws;	/* shelf row_draw() calls */
	unsigned long long ledges;	/* shelf ledge() calls */
	unsigned long long dim_px;	/* dim() pixels darkened */
	unsigned long long present_rows;/* framebuffer rows presented */
	unsigned long long label_loads;	/* games_label_load() attempts */
	unsigned long long x7l_reads;	/* .x7l files read */
	unsigned long long art_starts;	/* x7-thumb jobs started */
	unsigned long long preview_asks;/* folder preview asks */
	unsigned long long preview_reads;/* folder preview files/decodes */
};
/* weak, so every build that includes one of the drawing sources alone
 * (the unit tests) has it, and the frontend's one object is shared */
__attribute__((weak)) struct x7pf x7pf;
#define PF(c, n)	(x7pf.c += (unsigned long long)(n))
#else
#define PF(c, n)	((void)0)
#endif

#endif
