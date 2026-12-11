// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * labelfit - see labelfit.h.
 */
#include <math.h>
#include <stdlib.h>

#include "labelfit.h"
#include "thumb.h"

static void unpack(uint16_t c, int *r, int *g, int *b)
{
	*r = ((c >> 11) & 31) * 255 / 31;
	*g = ((c >> 5) & 63) * 255 / 63;
	*b = (c & 31) * 255 / 31;
}

uint16_t *labelfit(const uint16_t *src, int sw, int sh, float aspect,
		   uint16_t bg, int *ow, int *oh)
{
	int dw, dh, fw, fh, fx, fy, x, y, i;
	float sa, scale;
	uint16_t *dst;

	if (!src || sw <= 0 || sh <= 0 || !(aspect > 0.05f) ||
	    aspect > 20.0f || !ow || !oh)
		return NULL;
	sa = (float)sw / (float)sh;
	if (sa / aspect < LABELFIT_MARGIN && aspect / sa < LABELFIT_MARGIN)
		return NULL;
	/* the label's texture: the decoder's size at most */
	if (aspect >= (float)THUMB_W / (float)THUMB_H) {
		dw = THUMB_W;
		dh = (int)lroundf((float)THUMB_W / aspect);
	} else {
		dh = THUMB_H;
		dw = (int)lroundf((float)THUMB_H * aspect);
	}
	if (dw < 1)
		dw = 1;
	if (dh < 1)
		dh = 1;
	/* the whole picture inside it, centred */
	scale = fminf((float)dw / (float)sw, (float)dh / (float)sh);
	fw = (int)lroundf((float)sw * scale);
	fh = (int)lroundf((float)sh * scale);
	if (fw < 1)
		fw = 1;
	if (fh < 1)
		fh = 1;
	if (fw > dw)
		fw = dw;
	if (fh > dh)
		fh = dh;
	fx = (dw - fw) / 2;
	fy = (dh - fh) / 2;
	dst = malloc((size_t)dw * (size_t)dh * sizeof(*dst));
	if (!dst)
		return NULL;
	for (i = 0; i < dw * dh; i++)
		dst[i] = bg;
	/* each pixel of the fitted picture the mean of its block of src */
	for (y = 0; y < fh; y++) {
		int y0 = (int)((long long)y * sh / fh);
		int y1 = (int)((long long)(y + 1) * sh / fh);

		if (y1 <= y0)
			y1 = y0 + 1;
		for (x = 0; x < fw; x++) {
			int x0 = (int)((long long)x * sw / fw);
			int x1 = (int)((long long)(x + 1) * sw / fw);
			long s[3] = { 0, 0, 0 };
			int cnt, i2, j2;

			if (x1 <= x0)
				x1 = x0 + 1;
			for (j2 = y0; j2 < y1; j2++)
				for (i2 = x0; i2 < x1; i2++) {
					int r, g, b;

					unpack(src[(size_t)j2 * (size_t)sw +
						   (size_t)i2], &r, &g, &b);
					s[0] += r;
					s[1] += g;
					s[2] += b;
				}
			cnt = (x1 - x0) * (y1 - y0);
			dst[(fy + y) * dw + fx + x] = (uint16_t)(
				((s[0] / cnt) >> 3) << 11 |
				((s[1] / cnt) >> 2) << 5 | ((s[2] / cnt) >> 3));
		}
	}
	*ow = dw;
	*oh = dh;
	return dst;
}
