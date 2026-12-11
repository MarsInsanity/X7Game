/* labelfitest - a port's box art fitted to its label (labelfit.c), and the
 * decoder's transparency (x7thumb.c, thumb_decode_bg):
 *
 *   labelfitest [PNG BG]    PNG: an RGBA picture, 40 x 40, opaque red in
 *                           the middle 20 x 20, one corner column half
 *                           transparent white, the rest fully transparent
 *
 * "ok: ..." / "FAIL: ..." lines; exit 1 on a failure. Built with
 * -fsanitize=address,undefined against labelfit.c and x7thumb.c
 * (X7_THUMB_LIB: the decode alone). */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "labelfit.h"
#include "thumb.h"

static int fails;

static void ck(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	fails += !ok;
}

#define RED	0xF800
#define BLUE	0x001F
#define YELLOW	0xFFE0
#define BG	0x2104

static int red_of(uint16_t c)
{
	return ((c >> 11) & 31) * 255 / 31;
}

static int green_of(uint16_t c)
{
	return ((c >> 5) & 63) * 255 / 63;
}

static int blue_of(uint16_t c)
{
	return (c & 31) * 255 / 31;
}

/* a picture of w x h: yellow, a red left column, a blue right one, a
 * white top row */
static uint16_t *art(int w, int h)
{
	uint16_t *p = malloc((size_t)w * (size_t)h * 2);
	int x, y;

	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++)
			p[y * w + x] = y == 0 ? 0xFFFF : x < 2 ? RED :
				       x >= w - 2 ? BLUE : YELLOW;
	return p;
}

/* the box of the picture's own colours in the fitted label */
static void box(const uint16_t *t, int w, int h, int *x0, int *y0, int *x1,
		int *y1)
{
	int x, y;

	*x0 = w;
	*y0 = h;
	*x1 = *y1 = -1;
	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++)
			if (t[y * w + x] != BG) {
				*x0 = x < *x0 ? x : *x0;
				*y0 = y < *y0 ? y : *y0;
				*x1 = x > *x1 ? x : *x1;
				*y1 = y > *y1 ? y : *y1;
			}
}

static int near_eq(int a, int b, int tol)
{
	return a >= b - tol && a <= b + tol;
}

int main(int argc, char **argv)
{
	uint16_t *a, *t;
	int w, h, x0, y0, x1, y1, i, sizes_ok = 1;
	const float label = 0.685f;

	setvbuf(stdout, NULL, _IONBF, 0);

	/* a square picture on the portrait label: the whole of it, as wide as
	 * the label, centred, bars above and below in the card's colour */
	a = art(100, 100);
	t = labelfit(a, 100, 100, label, BG, &w, &h);
	ck(t && h == THUMB_H && w == 99,
	   "a square picture: the texture has the label's shape (99 x 144)");
	if (t) {
		box(t, w, h, &x0, &y0, &x1, &y1);
		ck(x0 == 0 && x1 == w - 1,
		   "square: as wide as the label, nothing cut at the sides");
		ck(y1 - y0 + 1 == 99 && near_eq(y0, h - 1 - y1, 1),
		   "square: 99 high (not stretched), centred between its bars");
		/* (99 of its 100 pixels each way: an edge two pixels wide
		 * keeps its own colour in the outermost column) */
		ck(red_of(t[y0 * w + w / 2]) > 200 &&
		   blue_of(t[y0 * w + w / 2]) > 200 &&	/* white */
		   red_of(t[(y0 + 50) * w]) > 150 &&
		   green_of(t[(y0 + 50) * w]) < 120 &&	/* red */
		   blue_of(t[(y0 + 50) * w + w - 1]) > 150 &&
		   red_of(t[(y0 + 50) * w + w - 1]) < 120 &&	/* blue */
		   t[(y0 + 50) * w + w / 2] == YELLOW,
		   "square: the picture's top row, its red and blue edge columns "
		   "and its middle are all there");
		ck(t[0] == BG && t[(h - 1) * w + w - 1] == BG &&
		   t[(y0 - 1) * w + w / 2] == BG && t[(y1 + 1) * w + w / 2] == BG,
		   "square: the label round it is the card's colour");
	}
	free(t);
	free(a);

	/* a wide one: a band; a tall one: bars at the sides */
	a = art(300, 100);
	t = labelfit(a, 300, 100, label, BG, &w, &h);
	ck(t != NULL, "a 3:1 picture is fitted");
	if (t) {
		box(t, w, h, &x0, &y0, &x1, &y1);
		ck(x0 == 0 && x1 == w - 1 && y1 - y0 + 1 >= 32 &&
		   y1 - y0 + 1 <= 34 && near_eq(y0, h - 1 - y1, 1),
		   "wide: all of it across the label, a third as high, centred");
	}
	free(t);
	free(a);
	a = art(40, 200);
	t = labelfit(a, 40, 200, label, BG, &w, &h);
	ck(t != NULL, "a 1:5 picture is fitted");
	if (t) {
		box(t, w, h, &x0, &y0, &x1, &y1);
		ck(y0 == 0 && y1 == h - 1 && x1 - x0 + 1 >= 28 &&
		   x1 - x0 + 1 <= 30 && near_eq(x0, w - 1 - x1, 1),
		   "tall: all of it from top to bottom, narrower, centred");
	}
	free(t);
	free(a);

	/* close to the label's own shape: left to the crop, as before */
	a = art(137, 200);
	ck(!labelfit(a, 137, 200, label, BG, &w, &h),
	   "a picture of the label's own shape is left to the crop (NULL)");
	free(a);
	a = art(100, 140);
	ck(!labelfit(a, 100, 140, label, BG, &w, &h),
	   "within the margin (aspect 0.71 on 0.685): NULL");
	free(a);
	a = art(100, 115);
	t = labelfit(a, 100, 115, label, BG, &w, &h);
	ck(t != NULL, "past the margin (aspect 0.87): fitted");
	free(t);
	free(a);

	/* odd arguments: nothing breaks, the answer is NULL or a texture */
	ck(!labelfit(NULL, 10, 10, label, BG, &w, &h) &&
	   !labelfit((uint16_t[1]){ 0 }, 0, 10, label, BG, &w, &h) &&
	   !labelfit((uint16_t[1]){ 0 }, 10, 0, label, BG, &w, &h) &&
	   !labelfit((uint16_t[1]){ 0 }, 1, 1, 0.0f, BG, &w, &h) &&
	   !labelfit((uint16_t[1]){ 0 }, 1, 1, label, BG, NULL, &h),
	   "no picture, no size, no aspect, no place for the answer: NULL");
	for (i = 0; i < 4; i++) {
		static const int dims[4][2] = { { 1, 1 }, { 1, 144 },
						{ 192, 1 }, { 192, 144 } };
		int sw = dims[i][0], sh = dims[i][1];

		a = art(sw, sh);
		t = labelfit(a, sw, sh, label, BG, &w, &h);
		if (t) {
			box(t, w, h, &x0, &y0, &x1, &y1);
			sizes_ok &= x1 >= x0 && y1 >= y0;
		}
		free(t);
		free(a);
	}
	ck(sizes_ok, "1 x 1, 1 x 144, 192 x 1 and 192 x 144 pictures all "
	   "come out with their pixels in the label");
	/* the memory: never more than the decoder's own picture */
	for (i = 1; i <= 100; i++) {
		float asp = (float)i / 10.0f;	/* 0.1 .. 10 */

		a = art(64, 64);
		t = labelfit(a, 64, 64, asp, BG, &w, &h);
		if (t && (w < 1 || h < 1 || w > THUMB_W || h > THUMB_H))
			sizes_ok = 0;
		free(t);
		free(a);
	}
	ck(sizes_ok, "labels of aspect 0.1 .. 10: every texture within "
	   "THUMB_W x THUMB_H (the memory a label took)");

	/* the decoder: transparency over the colour it is given */
	if (argc == 3) {
		struct thumb *th = calloc(1, sizeof(*th));
		int fd;

		thumb_decode_bg = (int)strtol(argv[2], NULL, 16);
		fd = open(argv[1], O_RDONLY);
		ck(fd >= 0 && thumb_decode_fd(fd, th) == 0 && th->w == 40 &&
		   th->h == 40, "x7-thumb decodes the RGBA picture (40 x 40)");
		if (fd >= 0 && th->w == 40) {
			uint16_t bg = (uint16_t)(
				(((thumb_decode_bg >> 16) & 255) >> 3) << 11 |
				(((thumb_decode_bg >> 8) & 255) >> 2) << 5 |
				((thumb_decode_bg & 255) >> 3));

			ck(th->px[0] == bg && th->px[39 * 40 + 39] == bg,
			   "--bg: fully transparent pixels are the colour");
			ck(th->px[20 * 40 + 20] == RED,
			   "--bg: an opaque pixel keeps its own");
			ck(th->px[5 * 40] != bg && th->px[5 * 40] != 0xFFFF &&
			   th->px[5 * 40] != 0,
			   "--bg: a half-transparent one is between the two");
		}
		if (fd >= 0) {
			lseek(fd, 0, SEEK_SET);
			thumb_decode_bg = -1;
			ck(thumb_decode_fd(fd, th) == 0 && th->px[0] == 0 &&
			   th->px[20 * 40 + 20] == RED,
			   "without --bg: the alpha is dropped as before (the "
			   "colours under it: black)");
			close(fd);
		}
		free(th);
	}
	printf("labelfitest: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
}
