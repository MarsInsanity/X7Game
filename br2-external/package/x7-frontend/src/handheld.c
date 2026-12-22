// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * handheld - the R36S's shell colour, see handheld.h. The colours are the
 * R36S colourways with black buttons, from the sellers' photos (see
 * R36S-COLORS research: the shell's tint, the transparent ones' opacity in
 * eighths).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "pathof.h"
#include "gfx.h"
#include "handheld.h"
#include "i18n.h"
#include "r3d.h"
#include "sysconf.h"

static const struct {
	const char *id, *name;
	uint16_t color;
	int opacity8;
} shells[HANDHELD_N] = {
	{ "transparent_purple", N_("Transparent purple"),
	  RGB(0x8C, 0x7B, 0xD6), 4 },
	{ "transparent_black", N_("Transparent black"),
	  RGB(0x3C, 0x3C, 0x44), 5 },
	{ "white", N_("White"), RGB(0xE8, 0xE8, 0xE8), 8 },
	{ "transparent_orange", N_("Transparent orange"),
	  RGB(0xF0, 0x8A, 0x4B), 4 },
	{ "transparent_red", N_("Transparent red"), RGB(0xD9, 0x45, 0x4A), 4 },
	{ "transparent_green", N_("Transparent green"),
	  RGB(0x26, 0x90, 0x7E), 4 },
	{ "transparent_blue", N_("Transparent blue"),
	  RGB(0x2F, 0x4F, 0xC0), 4 },
	{ "red", N_("Red"), RGB(0xDF, 0x3D, 0x3E), 8 },
	{ "yellow", N_("Yellow"), RGB(0xF8, 0xD4, 0x57), 8 },
};

static int ok_index(int i)
{
	return i >= 0 && i < HANDHELD_N ? i : 0;
}

const char *handheld_id(int i)
{
	return shells[ok_index(i)].id;
}

const char *handheld_name(int i)
{
	return shells[ok_index(i)].name;
}

uint16_t handheld_color(int i)
{
	return shells[ok_index(i)].color;
}

int handheld_opacity8(int i)
{
	return shells[ok_index(i)].opacity8;
}

int handheld_current(void)
{
	const char *id = sysconf_get(SC_HANDHELD, NULL);
	int i;

	for (i = 0; id && i < HANDHELD_N; i++)
		if (!strcmp(id, shells[i].id))
			return i;
	return 0;	/* unset or unknown: the first */
}

int handheld_set(int i)
{
	return sysconf_set(SC_HANDHELD, shells[ok_index(i)].id) ? -1 : 0;
}

int handheld_shell(struct x7m *m, int i, struct x7_mesh *out)
{
	i = ok_index(i);
	return x7m_shell(m, -1, shells[i].color,
			 (float)shells[i].opacity8 / 8.0f, out);
}

/* ----------------------------------------------------------- the picture */

static struct x7m *model;
static int model_bad;

void handheld_release(void)
{
	x7m_free(model);
	model = NULL;
	model_bad = 0;
}

/* The slanted band each colourway stands in on the About banner (as the
 * boot picture's, tools: board/r36sx/mklogo.py COLOURWAYS 'band', which these
 * four repeat): a deeper tone of the shell, or, for a shell that would
 * vanish on it (black, white), a mid tone the device stands out of. In
 * shells[]'s order. */
static const uint16_t bands[HANDHELD_N] = {
	RGB(0x44, 0x3A, 0x94),		/* transparent purple */
	RGB(0x4E, 0x52, 0x6C),		/* transparent black */
	RGB(0x3E, 0x45, 0x74),		/* white */
	RGB(0xE0, 0x82, 0x46),		/* transparent orange */
	RGB(0xBE, 0x3A, 0x42),		/* transparent red */
	RGB(0x15, 0x84, 0x74),		/* transparent green */
	RGB(0x2A, 0x4C, 0xC4),		/* transparent blue */
	RGB(0x9A, 0x2A, 0x30),		/* red */
	RGB(0xAE, 0x84, 0x1E),		/* yellow */
};

uint16_t handheld_band(int i)
{
	return bands[ok_index(i)];
}

int handheld_render(int i, uint16_t *dst, int w, int h, uint16_t bg)
{
	return handheld_render_scene(i, dst, w, h, bg, NULL);
}

int handheld_render_scene(int i, uint16_t *dst, int w, int h, uint16_t bg,
			  const struct handheld_scene *sc)
{
	uint16_t (*save_lo)[320] = gfx_lo, (*cv)[320];
	float (*save_zb)[320] = gfx_zb, (*zb)[320], *pts;
	struct x7_mesh out;
	struct r3d_cam cam;
	struct r3d_item it;
	char path[600];
	int x, y, n, k, x0, y0;
#ifdef X7_HEADLESS
	struct timespec t0, t1;

	clock_gettime(CLOCK_MONOTONIC, &t0);
#endif
	if (w <= 0 || h <= 0 || w > 320 || h > 240)
		return -1;
	if (!model && !model_bad) {
		path_of(path, sizeof(path), HANDHELD_MODEL);
		model = x7m_load(path);
		model_bad = !model;
	}
	if (!model || handheld_shell(model, i, &out))
		return -1;
	n = model->mesh.nverts;
	cv = malloc(240 * sizeof(*cv));
	zb = malloc(240 * sizeof(*zb));
	pts = malloc((size_t)(n > 0 ? n : 1) * 3 * sizeof(*pts));
	if (!cv || !zb || !pts) {
		free(cv);
		free(zb);
		free(pts);
		return -1;
	}
	for (k = 0; k < n; k++) {
		pts[3 * k] = model->mesh.v[k].p[0];
		pts[3 * k + 1] = model->mesh.v[k].p[1];
		pts[3 * k + 2] = model->mesh.v[k].p[2];
	}
	/* the model's own view, fitted with a margin for its glow */
	r3d_fit(&cam, model->view_yaw, model->view_pitch, pts, n,
		sc && sc->fit_w > 0 ? sc->fit_w : (float)w * 0.82f,
		sc && sc->fit_h > 0 ? sc->fit_h : (float)h * 0.86f);
	free(pts);
	/* the canvas's middle is the picture's */
	x0 = 160 - w / 2;
	y0 = 120 - h / 2;
	for (y = 0; y < 240; y++)
		for (x = 0; x < 320; x++) {
			cv[y][x] = bg;	/* the glass shows the card through */
			zb[y][x] = 0;
		}
	if (sc && sc->paint)
		sc->paint(cv, x0, y0, w, h, sc->ctx);
	gfx_lo = cv;
	gfx_zb = zb;
	memset(&it, 0, sizeof(it));
	it.mesh = &out;
	it.cam = &cam;
	/* where the model's middle lands (the picture's middle, or the
	 * scene's own place for it, in the picture's pixels) */
	it.x = (float)(x0 + (sc ? sc->cx : w / 2));
	it.y = (float)(y0 + (sc ? sc->cy : h / 2));
	it.scale = 1;
	if (sc) {
		it.tilt[2] = sc->tilt;
		it.tex = sc->tex;
		it.tw = sc->tw;
		it.th = sc->th;
	}
	r3d_draw(&it, 0, 240);
	r3d_flush_glass();
	r3d_glow_halo(R3D_HALO_BASE / 2);	/* the power light */
	gfx_lo = save_lo;
	gfx_zb = save_zb;
	for (y = 0; y < h; y++)
		memcpy(&dst[y * w], &cv[y0 + y][x0], (size_t)w * sizeof(*dst));
	free(cv);
	free(zb);
#ifdef X7_HEADLESS
	clock_gettime(CLOCK_MONOTONIC, &t1);
	fprintf(stderr, "x7fe: handheld render %s %dx%d %.1f ms\n",
		handheld_id(i), w, h,
		(double)(t1.tv_sec - t0.tv_sec) * 1e3 +
		(double)(t1.tv_nsec - t0.tv_nsec) / 1e6);
#endif
	return 0;
}
