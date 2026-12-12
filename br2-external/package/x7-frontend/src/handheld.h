// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * handheld - the colour of the R36S as the frontend draws it (the Easter
 * egg, the card in Settings > Customization > Colors): one of the shells
 * the R36S is really sold in, the ones with black buttons (the model's
 * buttons are black). A transparent shell stays see-through (the model's
 * glass); a solid one is the same material at full opacity.
 */
#ifndef X7_HANDHELD_H
#define X7_HANDHELD_H

#include <stdint.h>

#include "scene.h"
#include "setmodel.h"

/* the setting in x7-settings.cfg: an id below; the first when unset */
#define SC_HANDHELD	"handheld_color"
#define HANDHELD_N	9
#define HANDHELD_MODEL	"/usr/share/x7game/frontend/models/settings/r36s.x7m"

const char *handheld_id(int i);		/* "transparent_purple", ... */
const char *handheld_name(int i);	/* N_(): "Transparent purple", ... */
uint16_t handheld_color(int i);		/* the shell's colour */
int  handheld_opacity8(int i);		/* in eighths, 8 = solid */

int  handheld_current(void);		/* the one set */
int  handheld_set(int i);		/* saved: 0, or -1 not saved */

/* the R36S m in shell i (x7m_shell()); 0 ok */
int  handheld_shell(struct x7m *m, int i, struct x7_mesh *out);

/* the R36S in shell i drawn into dst (w x h, w and h at most 320 and 240,
 * the screen's resolution), on bg; the model is loaded on first use. 0 ok */
int  handheld_render(int i, uint16_t *dst, int w, int h, uint16_t bg);
/* The same with a scene of its own (the About banner): the canvas is
 * painted first (paint: the 320 x 240 lo canvas, the picture's window in
 * it at x0, y0, w x h), the model is fitted in a fit_w x fit_h box (0: the
 * default), its middle lands at cx, cy of the picture, leaned tilt degrees
 * about the screen's depth, with the picture tex (tw x th, RGB565) on its
 * screen. handheld_render() is this with sc = NULL. 0 ok */
struct handheld_scene {
	void (*paint)(uint16_t (*cv)[320], int x0, int y0, int w, int h,
		      void *ctx);
	void *ctx;
	float fit_w, fit_h;
	int cx, cy;
	float tilt;
	const uint16_t *tex;
	int tw, th;
};
int  handheld_render_scene(int i, uint16_t *dst, int w, int h, uint16_t bg,
			   const struct handheld_scene *sc);
/* the slanted band shell i stands in on the About banner (a deeper tone of
 * the shell, the boot picture's for the four it shows) */
uint16_t handheld_band(int i);
/* the model and the canvases go (the page that drew it went) */
void handheld_release(void);

#endif
