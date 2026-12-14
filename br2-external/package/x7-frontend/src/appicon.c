// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * appicon - the frontend's own X7I/X7C reader, copied from x7ui_core.c's
 * image dialog's img_read()/img_draw() (the console's one codec, no second
 * decoder), with two differences: a file is capped so one cache entry is
 * never more than 8 KiB, and the drawing fits any box by nearest-neighbour
 * scaling. Icons live in a small LRU cache keyed by the apps[] index, so a
 * 4 x 4 grid does not open the same 16 files again every frame.
 *
 * The ROOT chip is the text stand-in for the ICON_ROOT mask, which cannot
 * be generated (tools/frontend/mkicons.py's design file is not in the
 * repository): it is drawn by the tile and, later, by the Settings row.
 */
/* rtl: mirrored */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "appicon.h"
#include "gfx.h"
#include "theme.h"

#define ICON_MAX	8192	/* bytes of pixels in one cache entry */
#define ICON_CACHE	8

/* -1: refused, 0: empty, 1: loaded */
struct cached {
	int index, state, w, h, colour;
	unsigned tick;
	unsigned char *data;
};

static struct cached cache[ICON_CACHE];
static unsigned ticks;

void app_icon_reset(void)
{
	int i;

	for (i = 0; i < ICON_CACHE; i++) {
		free(cache[i].data);
		memset(&cache[i], 0, sizeof(cache[i]));
	}
	ticks = 0;
}

/* "X7I1"/"X7C1", u16 w, u16 h (little-endian), then the pixels. The same
 * read as x7ui_core.c:1863-1890, with a cap on what one entry may hold. */
static int icon_read(const char *path, struct cached *c)
{
	unsigned char hd[8];
	size_t px, need;
	struct stat sb;
	FILE *f;
	int ok = 0;

	if (lstat(path, &sb) || !S_ISREG(sb.st_mode))
		return -1;
	f = fopen(path, "rbe");
	if (!f)
		return -1;
	if (fread(hd, 1, 8, f) == 8 &&
	    (!memcmp(hd, "X7I1", 4) || !memcmp(hd, "X7C1", 4))) {
		c->colour = hd[2] == 'C';
		c->w = hd[4] | hd[5] << 8;
		c->h = hd[6] | hd[7] << 8;
		px = (size_t)c->w * (size_t)c->h;
		need = px * (c->colour ? 2 : 1);
		if (c->w > 0 && c->h > 0 && c->w <= 640 && c->h <= 480 &&
		    need && need <= ICON_MAX && (c->data = malloc(need)) &&
		    fread(c->data, 1, need, f) == need)
			ok = 1;
	}
	fclose(f);
	if (!ok) {
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: app icon refused: %s\n", path);
#endif
		free(c->data);
		c->data = NULL;
	}
	return ok ? 0 : -1;
}

/* the entry for index, loaded from folder/stem.x7c or .x7i when needed;
 * NULL when no entry can be made (no path, no memory) */
static struct cached *icon_get(int index, const char *folder, const char *stem,
			       int colour)
{
	struct cached *old = NULL;
	char path[600];
	int i;

	for (i = 0; i < ICON_CACHE; i++)
		if (cache[i].state && cache[i].index == index) {
			cache[i].tick = ++ticks;
			return &cache[i];
		}
	for (i = 0; i < ICON_CACHE; i++)
		if (!old || cache[i].tick < old->tick)
			old = &cache[i];
	if (!folder || !stem || !*stem)
		return NULL;
	snprintf(path, sizeof(path), "%s/%s.%s", folder, stem,
		 colour ? "x7c" : "x7i");
	free(old->data);
	memset(old, 0, sizeof(*old));
	old->index = index;
	old->state = icon_read(path, old) ? -1 : 1;
	old->tick = ++ticks;
	return old;
}

int app_icon_bad(int index)
{
	int i;

	for (i = 0; i < ICON_CACHE; i++)
		if (cache[i].state && cache[i].index == index)
			return cache[i].state < 0;
	return 0;
}

int app_icon_draw(int index, const char *folder, const char *stem, int colour,
		  int x, int y, int size, uint16_t c)
{
	struct cached *ic = icon_get(index, folder, stem, colour);

	if (!ic || ic->state < 0)
		return 0;
	if (size < 1)
		return 0;
	/* rtl: placed - the caller mirrored (x, y); a picture has no
	 * direction of its own */
	{
		int dw = size, dh = size, i, j;
		int cx0, cy0, cx1, cy1;

		gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
		if (ic->colour) {
			/* RGB565 LE, drawn as it is, nearest neighbour */
			for (j = 0; j < dh; j++) {
				int sy = j * ic->h / dh, yy = y + j;
				const unsigned char *row;

				if (yy < cy0 || yy >= cy1)
					continue;
				row = ic->data + (size_t)sy * ic->w * 2;
				for (i = 0; i < dw; i++) {
					int xx = x + i;
					size_t o = (size_t)(i * ic->w / dw) * 2;

					if (xx < cx0 || xx >= cx1)
						continue;
					gfx_hi[yy][xx] = (uint16_t)(row[o] |
							     row[o + 1] << 8);
				}
			}
		} else {
			/* the themed icon: a one-colour coverage mask */
			unsigned char *m = malloc((size_t)dw * dh);

			if (m) {
				for (j = 0; j < dh; j++)
					for (i = 0; i < dw; i++)
						m[(size_t)j * dw + i] = ic->data[
							(size_t)(j * ic->h / dh) *
							ic->w +
							(size_t)(i * ic->w / dw)];
				gfx_mask(x, y, dw, dh, c, m);
				free(m);
			}
		}
	}
	return 1;
}

void app_root_chip(int x, int y)
{
	/* i18n: no - a technical marker, as printed on the chip */
	const char *s = "ROOT";
	int w = gfx_text_width(10, s) + 10;

	/* rtl: placed - the caller mirrored the chip's place; the word
	 * keeps its order whatever the direction */
	gfx_round_rect(x, y, w, 16, 3, C_FILL);
	gfx_text(x + 5, y + 2, 10, C_ONACC, s);
}
