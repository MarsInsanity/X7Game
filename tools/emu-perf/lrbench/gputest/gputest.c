/*
 * A self-contained PS1 GPU test for checking renderer changes: it draws a
 * fixed pseudo-random mix of every primitive type into VRAM, then reads all
 * of VRAM back through GPUREAD and stores a hash per 64x64 tile. Two builds
 * of a renderer that should draw the same pixels must give the same hashes
 * (compare the RAM dumps with tools/emu-perf/lrbench/cpucheck.py, as for cputest).
 *
 *   RES[0] = 'DONE' when finished, RES[1] = number of results,
 *   RES[2 + i] = result i. Each phase starts with a marker 0x5EC70000|n,
 *   then 128 tile hashes, row by row (16 tiles of 64 pixels per row).
 *
 * Phases:
 *   1. every polygon, line and rectangle variant, fills; textures fixed
 *   2. mostly 4- and 8-bit textures, with uploads, fills and VRAM copies
 *      landing in the texture pages between draws
 *   3. drawing into the texture pages, then texturing from them
 *   4. texture windows, mask bit set/check, dithering, draw offsets,
 *      rectangle flips, semi-transparency modes for rectangles
 *
 * Built with -DHIRES (gputest-hires.exe) it instead runs in 640x480
 * interlaced, the mode hi-res downscaling (line skipping) applies to:
 *   1. polygons, lines, rectangles and fills inside, across and outside the
 *      displayed frame (0,0 640x480); hashed with the frame's odd lines left
 *      out, since with downscaling those are never drawn or shown
 *   2. the same VRAM, every line (hash_vram)
 *
 * Needs no BIOS calls. Build with gputest/build.sh.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

typedef unsigned int u32;
typedef int s32;

#define RES ((volatile u32 *)0x801E0000)
#define GP0 (*(volatile u32 *)0x1F801810)
#define GP1 (*(volatile u32 *)0x1F801814)

static u32 n_res;

static void put(u32 v)
{
	RES[2 + n_res++] = v;
}

static void section(u32 n)
{
	put(0x5EC70000 | n);
}

/* xorshift32: the whole test follows from this seed */
static u32 seed = 0x2545F491;

static u32 rnd(void)
{
	u32 x = seed;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return seed = x;
}

static u32 rr(u32 n)
{
	return rnd() % n;
}

/* ---------------------------------------------------------------- GPU */

static void wait_cmd(void)
{
	int t = 100000;
	while (!(GP1 & (1u << 26)) && --t)
		;
}

static u32 vtx(s32 x, s32 y)
{
	return ((u32)(y & 0x7ff) << 16) | (u32)(x & 0x7ff);
}

static u32 wh(u32 w, u32 h)
{
	return (h << 16) | w;
}

static void gpu_init(void)
{
	GP1 = 0x00000000;            /* reset */
#ifdef HIRES
	GP1 = 0x08000027;            /* 640x480, NTSC, 15-bit, interlaced */
#else
	GP1 = 0x08000001;            /* 320x240, NTSC, 15-bit */
#endif
	GP1 = 0x05000000;            /* display start 0,0 */
	GP1 = 0x06C60260;            /* horizontal range */
	GP1 = 0x07042018;            /* vertical range */
	GP1 = 0x03000000;            /* display on */
	wait_cmd();
	GP0 = 0xE1000400;            /* drawing to the display area allowed */
	GP0 = 0xE2000000;            /* no texture window */
	GP0 = 0xE3000000;            /* draw area 0,0 .. */
	GP0 = 0xE4000000 | (511 << 10) | 1023;  /* .. 1023,511 */
	GP0 = 0xE5000000;            /* offset 0,0 */
	GP0 = 0xE6000000;            /* no mask bits */
}

static void draw_area(u32 x0, u32 y0, u32 x1, u32 y1)
{
	wait_cmd();
	GP0 = 0xE3000000 | (y0 << 10) | x0;
	GP0 = 0xE4000000 | (y1 << 10) | x1;
}

/* CPU to VRAM: random pixels */
static void upload(u32 x, u32 y, u32 w, u32 h)
{
	u32 n = (w * h + 1) / 2;

	wait_cmd();
	GP0 = 0xA0000000;
	GP0 = vtx(x, y);
	GP0 = wh(w, h);
	while (n--)
		GP0 = rnd();
}

static void fill(u32 x, u32 y, u32 w, u32 h)
{
	wait_cmd();
	GP0 = 0x02000000 | (rnd() & 0xffffff);
	GP0 = vtx(x, y);
	GP0 = wh(w, h);
}

static void copy(u32 sx, u32 sy, u32 dx, u32 dy, u32 w, u32 h)
{
	wait_cmd();
	GP0 = 0x80000000;
	GP0 = vtx(sx, sy);
	GP0 = vtx(dx, dy);
	GP0 = wh(w, h);
}

/* VRAM to CPU, hashed (FNV-1a over the words) */
static u32 hash_rect(u32 x, u32 y, u32 w, u32 h)
{
	u32 n = (w * h + 1) / 2, hsh = 2166136261u;
	int t = 100000;

	wait_cmd();
	GP0 = 0x01000000;            /* clear texture cache */
	GP0 = 0xC0000000;
	GP0 = vtx(x, y);
	GP0 = wh(w, h);
	while (!(GP1 & (1u << 27)) && --t)
		;
	while (n--)
		hsh = (hsh ^ GP0) * 16777619u;
	return hsh;
}

static void hash_vram(u32 phase)
{
	u32 tx, ty;

	section(phase);
	for (ty = 0; ty < 8; ty++)
		for (tx = 0; tx < 16; tx++)
			put(hash_rect(tx * 64, ty * 64, 64, 64));
}

/* ------------------------------------------------------ texture setup */

/* Textures live in pages 10..15 (x 640..1023), both rows; CLUTs in
 *  lines 480..511 at x 0..639. */
static u32 clut_word(void)
{
	return (480 + rr(32)) << 6 | rr(40);   /* x/16 in 0..39 */
}

static u32 tpage_bits(u32 depth)
{
	/* page x 10..15, y 0/1, semi mode random, depth */
#ifdef HIRES
	/* an 8-bit page at x 15 (960) is 128 wide and wraps into the frame,
	 *  whose odd lines aren't drawn or filled with hi-res downscaling */
	if (depth == 1)
		return (10 + rr(5)) | (rr(2) << 4) | (rr(4) << 5) | (depth << 7);
#endif
	return (10 + rr(6)) | (rr(2) << 4) | (rr(4) << 5) | (depth << 7);
}

static u32 rnd_depth(void)
{
	u32 d = rr(8);
	return d < 4 ? 0 : d < 7 ? 1 : 2;   /* mostly 4-bit, as games */
}

/* ----------------------------------------------------------- drawing */

static s32 cx, cy, rad;

static void pick_spot(s32 x0, s32 y0, s32 w, s32 h, s32 maxr)
{
	rad = 4 + rr(maxr);
	cx = x0 + rr(w);
	cy = y0 + rr(h);
}

static void point(s32 *x, s32 *y)
{
	*x = cx + (s32)rr(2 * rad + 1) - rad;
	*y = cy + (s32)rr(2 * rad + 1) - rad;
}

static u32 uv_for(s32 x, s32 y, u32 u0, u32 v0, int mapped)
{
	if (!mapped)
		return rnd() & 0xffff;
	return ((u32)(v0 + y - cy) & 0xff) << 8 | ((u32)(u0 + x - cx) & 0xff);
}

/* op: 0x20..0x3f */
static void poly(u32 op, u32 depth)
{
	int quad = op & 8, tex = op & 4, gour = op & 0x10;
	int nv = quad ? 4 : 3, i;
	int mapped = rr(2);
	u32 u0 = rr(256), v0 = rr(256);
	u32 clut = clut_word(), tpage = tpage_bits(depth);

	wait_cmd();
	for (i = 0; i < nv; i++) {
		s32 x, y;
		point(&x, &y);
		if (i == 0)
			GP0 = (op << 24) | (rnd() & 0xffffff);
		else if (gour)
			GP0 = rnd() & 0xffffff;
		GP0 = vtx(x, y);
		if (tex) {
			u32 uv = uv_for(x, y, u0, v0, mapped);
			if (i == 0)
				uv |= clut << 16;
			else if (i == 1)
				uv |= tpage << 16;
			GP0 = uv;
		}
	}
}

/* op: 0x40..0x5f */
static void line(u32 op)
{
	int gour = op & 0x10, multi = op & 8;
	int nv = multi ? 2 + rr(5) : 2, i;

	wait_cmd();
	for (i = 0; i < nv; i++) {
		s32 x, y;
		point(&x, &y);
		if (i == 0)
			GP0 = (op << 24) | (rnd() & 0xffffff);
		else if (gour)
			GP0 = rnd() & 0xffffff;
		GP0 = vtx(x, y);
	}
	if (multi)
		GP0 = 0x55555555;
}

/* draw mode for rectangles (E1): random page, depth, semi mode, dither,
 *  flips when 'flips' */
static void draw_mode(u32 depth, int flips)
{
	u32 m = tpage_bits(depth) | (rr(2) << 9) | 0x400;

	if (flips)
		m |= rr(4) << 12;
	wait_cmd();
	GP0 = 0xE1000000 | m;
}

/* op: 0x60..0x7f */
static void rect(u32 op)
{
	u32 size = (op >> 3) & 3;
	s32 x, y;

	point(&x, &y);
	wait_cmd();
	GP0 = (op << 24) | (rnd() & 0xffffff);
	GP0 = vtx(x, y);
	if (op & 4)
		GP0 = clut_word() << 16 | (rnd() & 0xffff);
	if (size == 0)
		GP0 = wh(1 + rr(rad * 2), 1 + rr(rad * 2));
}

static void any_prim(u32 depth, int flips)
{
	u32 k = rr(16);

	if (k < 9)
		poly(0x20 + rr(32), depth);
	else if (k < 12)
		line(0x40 + rr(32));
	else {
		if (rr(4) == 0)
			draw_mode(depth, flips);
		rect(0x60 + rr(32));
	}
}

/* ------------------------------------------------------------ phases */

static void phase_basic(void)
{
	int i;

	draw_area(0, 0, 639, 479);
	for (i = 0; i < 1500; i++) {
		pick_spot(0, 0, 640, 480, 60);
		if (rr(40) == 0)
			fill(rr(600), rr(440), 1 + rr(128), 1 + rr(96));
		else
			any_prim(rnd_depth(), 0);
	}
}

static void phase_tex_updates(void)
{
	int i;

	draw_area(0, 0, 639, 479);
	for (i = 0; i < 1500; i++) {
		u32 k = rr(64);

		pick_spot(0, 0, 640, 480, 60);
		if (k == 0)
			upload(640 + rr(380), rr(500), 1 + rr(16), 1 + rr(12));
		else if (k == 1)
			fill(640 + rr(360), rr(500), 1 + rr(32), 1 + rr(12));
		else if (k == 2)
			copy(640 + rr(360), rr(480), 640 + rr(360), rr(480), 1 + rr(32), 1 + rr(32));
		else if (k == 3)
			copy(rr(600), rr(440), 640 + rr(360), rr(480), 1 + rr(32), 1 + rr(32));
		else if (k < 40)
			poly(0x24 + (rr(8) & ~4) + (rr(2) << 4) + (rr(2) << 3), rr(4) ? 0 : 1);
		else
			any_prim(rr(3) ? 0 : 1, 0);
	}
}

static void phase_render_to_texture(void)
{
	int i;

	for (i = 0; i < 1200; i++) {
		if (i % 100 == 0) {
			/* draw into the texture pages for a while */
			draw_area(640, 0, 1023, 511);
		} else if (i % 100 == 50) {
			draw_area(0, 0, 639, 479);
		}
		if (i % 100 < 50)
			pick_spot(640, 0, 384, 512, 40);
		else
			pick_spot(0, 0, 640, 480, 60);
		any_prim(rnd_depth(), 0);
	}
	draw_area(0, 0, 639, 479);
}

static void phase_modes(void)
{
	int i;

	draw_area(0, 0, 639, 479);
	for (i = 0; i < 1200; i++) {
		u32 k = rr(32);

		pick_spot(0, 0, 640, 480, 50);
		wait_cmd();
		if (k == 0)
			GP0 = 0xE2000000 | (rnd() & 0xfffff);   /* texture window */
		else if (k == 1)
			GP0 = 0xE2000000;
		else if (k == 2)
			GP0 = 0xE6000000 | rr(4);              /* mask set/check */
		else if (k == 3)
			GP0 = 0xE5000000 | ((rr(64) - 32) & 0x7ff) |
				(((rr(64) - 32) & 0x7ff) << 11); /* draw offset */
		else if (k == 4)
			GP0 = 0xE5000000;
		else if (k < 12) {
			draw_mode(rnd_depth(), 1);
			rect(0x60 + rr(32));
		} else
			any_prim(rnd_depth(), 1);
	}
	wait_cmd();
	GP0 = 0xE2000000;
	GP0 = 0xE5000000;
	GP0 = 0xE6000000;
}

#ifdef HIRES
/* 640x480 frame: draws and fills inside it, across its edges and outside */
static void phase_hires(void)
{
	int i;

	draw_area(0, 0, 1023, 511);
	for (i = 0; i < 1500; i++) {
		u32 k = rr(16);

		if (k < 3)
			fill(rr(640), rr(480), 1 + rr(200), 1 + rr(120));
		else if (k < 5)
			fill(rr(1024), rr(512), 1 + rr(200), 1 + rr(120));
		else if (k < 6)
			fill(640 + rr(360), rr(500), 1 + rr(32), 1 + rr(12));
		else {
			if (rr(4))
				pick_spot(0, 0, 640, 480, 80);
			else
				pick_spot(0, 0, 1024, 512, 80);
			any_prim(rr(3) ? 0 : 1, 0);
		}
	}
}

/* every 64x64 tile; inside the frame only its even lines */
static void hash_vram_even(u32 phase)
{
	u32 tx, ty, y;

	section(phase);
	for (ty = 0; ty < 8; ty++)
		for (tx = 0; tx < 16; tx++) {
			u32 hsh = 2166136261u;
			for (y = ty * 64; y < ty * 64 + 64; y++) {
				if (tx * 64 < 640 && y < 480 && (y & 1))
					continue;
				hsh = (hsh ^ hash_rect(tx * 64, y, 64, 1)) * 16777619u;
			}
			put(hsh);
		}
}
#endif

void main(void)
{
	u32 y;

	gpu_init();

	/* all of VRAM starts as known random pixels */
	for (y = 0; y < 512; y += 32)
		upload(0, y, 1024, 32);

#ifdef HIRES
	phase_hires();
	hash_vram_even(1);
	hash_vram(2);
	section(0xff);
	RES[1] = n_res;
	RES[0] = 0x454E4F44;   /* 'DONE' */
	return;
#endif
	phase_basic();
	hash_vram(1);
	phase_tex_updates();
	hash_vram(2);
	phase_render_to_texture();
	hash_vram(3);
	phase_modes();
	hash_vram(4);

	section(0xff);
	RES[1] = n_res;
	RES[0] = 0x454E4F44;   /* 'DONE' */
}
