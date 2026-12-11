// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * labels - the cartridge label (.x7l) cache: the games_label*() API
 * (declared in games.h) over the LRU of slots declared in labels.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "games.h"
#include "labelfit.h"
#include "labels.h"
#include "ports.h"
#include "scene.h"
#include "thumb.h"
#include "tint.h"

struct label_slot lslot[LABELS];
unsigned long long lclock;
unsigned games_label_gen;

/* the automatic colour of a cached picture: computed when the picture is
 * loaded, so the per-frame path is just a slot lookup */
int games_label_auto(int i, int g, uint16_t *out)
{
	int j, si;

	if (i < 0 || i >= nshown)
		return 0;
	si = shown[i];
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si &&
		    lslot[j].game == g) {
			if (!lslot[j].auto_ok)
				return 0;
			if (out)
				*out = lslot[j].auto_color;
			return 1;
		}
	return 0;
}

/* ---------------------------------------------------------- the labels */

static void label_put(int si, int g, uint16_t *px, int w, int h);

/* ------------------------------------------------- a port's box art */

/* A port's boxart.png comes from the card like a photo: x7-thumb decodes
 * it (thumb.h), the frontend never does. One at a time, and only while the
 * decoder is free (Storage's photo preview is never dropped for it); the
 * loaders call games_label_load() every frame while a label is not there
 * yet, which polls it. The picture (at most THUMB_W x THUMB_H, its shape
 * kept) is the port's label then */
static struct {
	unsigned job;		/* thumb_job() of ours, 0 none */
	int si;			/* the system (own index) and the game's */
	char file[512];		/* file: found again by it once it is done
				   (its list may be built again meanwhile) */
	float aspect;		/* the card's label (the media mesh's), 0:
				   none known: the picture as it is */
	uint16_t bg;		/* the card's colour: what a transparent
				   picture lies over, and fills the label
				   round a fitted one */
} pa;
static struct thumb *pa_pic;

static int find_game(int si, const char *file)
{
	int g;

	if (si < 0 || si >= G_MAX_SYSTEMS || !lists[si])
		return -1;
	for (g = 0; g < listn[si]; g++)
		if (!strcmp(lists[si][g].file, file))
			return g;
	return -1;
}

/* our decoder's answer, if it came: 1 the game (si, g) got its picture
 * from it, else 0 */
static int port_art_poll(int si, int g)
{
	int r, k, got = 0;

	if (!pa.job)
		return 0;
	if (thumb_job() != pa.job) {
		/* dropped for Storage's photo: asked for again later */
		pa.job = 0;
		return 0;
	}
	r = thumb_poll(pa_pic);
#ifdef X7_HEADLESS
	/* the test build: as Storage's previews (X7FE_THUMB_WAIT) */
	if (getenv("X7FE_THUMB_WAIT"))
		while (r == THUMB_WAIT) {
			usleep(2000);
			r = thumb_poll(pa_pic);
		}
#endif
	if (r == THUMB_WAIT)
		return 0;
	pa.job = 0;
	k = find_game(pa.si, pa.file);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: port art %s %dx%d %s\n",
		r == THUMB_DONE ? "done" : "none",
		r == THUMB_DONE ? pa_pic->w : 0,
		r == THUMB_DONE ? pa_pic->h : 0, pa.file);
#endif
	if (k < 0)
		return 0;
	if (r == THUMB_DONE) {
		size_t sz = (size_t)pa_pic->w * pa_pic->h * 2;
		int w = pa_pic->w, h = pa_pic->h, fw, fh;
		/* a box art is a whole object (a floppy disk, square), not a
		 * cover to crop: the whole of it on the label, the rest in
		 * the card's colour (labelfit.h); NULL: close enough in
		 * shape to be cropped as any label */
		uint16_t *px = pa.aspect > 0 ?
			labelfit(pa_pic->px, w, h, pa.aspect, pa.bg, &fw,
				 &fh) : NULL;

		if (px) {
#ifdef X7_HEADLESS
			fprintf(stderr, "x7fe: port art fitted %dx%d -> label "
				"%dx%d (aspect %.3f)\n", w, h, fw, fh,
				(double)pa.aspect);
#endif
			w = fw;
			h = fh;
		} else {
			px = malloc(sz);
			if (!px)
				return 0;	/* no memory: tried again */
			memcpy(px, pa_pic->px, sz);
		}
		label_put(pa.si, k, px, w, h);
		got = pa.si == si && k == g;
	} else {
		lists[pa.si][k].label_missing = 1;	/* no picture */
	}
	return got;
}

/* i: the system's place on the Games page (games_label_load()'s), for its
 * model: the card's label and colour */
static int port_art_load(int i, int si, int g, struct ggame *gg)
{
	char tmp[300], root[600], rel[64], helper[600], id[40];
	const struct x7_system *model;
	uint16_t card;
	int rgb;

	if (port_art_poll(si, g))
		return 1;
	if (pa.job || thumb_busy())
		return 0;	/* ours for another port, or Storage's */
	if (ports_id(gg, id, sizeof(id)) ||
	    snprintf(rel, sizeof(rel), "%s/%s", id, PORTS_ART) >=
	    (int)sizeof(rel))
		goto none;
	if (!pa_pic && !(pa_pic = malloc(sizeof(*pa_pic))))
		return 0;
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, PORTS_FOLDER);
	path_of(root, sizeof(root), tmp);
	path_of(helper, sizeof(helper), THUMB_HELPER);
	/* opened a part of the path at a time under the ports folder, no
	 * link followed (thumb.c); no decoder, no file: no picture */
	/* the card's colour (the model's plastic: black on the microSD) for
	 * what is behind a transparent picture and round a fitted one */
	model = games_model(i);
	card = model ? tint_shell_ref(&model->media) : 0;
	pa.aspect = model && model->media.aspect > 0 ?
		    model->media.aspect : 0;
	pa.bg = card;
	rgb = (((card >> 11) & 31) * 255 / 31) << 16 |
	      (((card >> 5) & 63) * 255 / 63) << 8 |
	      ((card & 31) * 255 / 31);
	if (thumb_start_bg(helper, root, rel, pa.aspect > 0 ? rgb : -1))
		goto none;
	pa.job = thumb_job();
	pa.si = si;
	snprintf(pa.file, sizeof(pa.file), "%s", gg->file);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: port art start %s\n", rel);
#endif
	return port_art_poll(si, g);
none:
	gg->label_missing = 1;
	return 0;
}

/* a launch frees the cache: our decoder goes with it */
static void port_art_drop(void)
{
	if (pa.job && thumb_job() == pa.job)
		thumb_cancel();
	pa.job = 0;
	free(pa_pic);
	pa_pic = NULL;
}

int games_label_state(int i, int g)
{
	int j, si;

	if (i < 0 || i >= nshown)
		return 2;	/* no such system: nothing to load */
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si])
		return 2;	/* no such game: nothing to load */
	if (lists[si][g].label_missing)
		return 2;	/* missing or bad: not tried again */
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si &&
		    lslot[j].game == g)
			return 1;
	return 0;
}

const uint16_t *games_label(int i, int g, int *w, int *h)
{
	int j, si;

	if (games_label_state(i, g) != 1)
		return NULL;
	si = shown[i];
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si &&
		    lslot[j].game == g) {
			lslot[j].used = ++lclock;
			if (w)
				*w = lslot[j].w;
			if (h)
				*h = lslot[j].h;
			return lslot[j].px;
		}
	return NULL;
}

int games_label_load(int i, int g)
{
	char base[600], key[512], path[1200], full[1200];
	const struct gsystem *s;
	struct ggame *gg;
	uint8_t head[8];
	uint16_t *px;
	int w, h, st, si;
	long size;
	FILE *f;

	st = games_label_state(i, g);
	if (st == 1) {		/* cached: just newer */
		games_label(i, g, NULL, NULL);
		return 1;
	}
	if (st == 2)
		return 0;
	si = shown[i];
	s = games_get(i);
	gg = &lists[si][g];
	if (gg->port)
		return port_art_load(i, si, g, gg);

	/* the key is the game's entry name in the system folder: the rom
	 * file name with its extension, or the sub-folder's name */
	{
		char tmp[600];

		snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
		path_of(base, sizeof(base), tmp);
	}
	if (strncmp(gg->file, base, strlen(base)) ||
	    gg->file[strlen(base)] != '/') {
		gg->label_missing = 1;
		return 0;
	}
	{
		const char *rel = gg->file + strlen(base) + 1;
		const char *slash = strchr(rel, '/');

		if (slash)
			snprintf(key, sizeof(key), "%.*s",
				 (int)(slash - rel), rel);
		else
			snprintf(key, sizeof(key), "%s", rel);
	}
	snprintf(path, sizeof(path), "%s/%s/media/x7/%s.x7l", ROMS,
		 s->folder, key);
	path_of(full, sizeof(full), path);

	f = fopen(full, "re");
	if (!f)
		goto missing;
	/* the header: "X7L1", the width and the height (u16 LE, 1..256),
	 * then the pixels; the file must hold exactly header + pixels */
	if (fread(head, 1, sizeof(head), f) != sizeof(head) ||
	    memcmp(head, "X7L1", 4)) {
		fclose(f);
		goto missing;
	}
	w = head[4] | head[5] << 8;
	h = head[6] | head[7] << 8;
	if (w < 1 || w > 256 || h < 1 || h > 256 ||
	    fseek(f, 0, SEEK_END) || (size = ftell(f)) !=
	    (long)sizeof(head) + (long)w * h * 2) {
		fclose(f);
		goto missing;
	}
	px = malloc((size_t)w * h * 2);
	if (!px) {
		fclose(f);
		return 0;	/* no memory: try again later */
	}
	if (fseek(f, (long)sizeof(head), SEEK_SET) ||
	    fread(px, 2, (size_t)w * h, f) != (size_t)w * h) {
		free(px);
		fclose(f);
		goto missing;
	}
	fclose(f);

	label_put(si, g, px, w, h);
	return 1;

missing:
	gg->label_missing = 1;	/* not tried again until opened again */
	return 0;
}

/* a picture into the cache as the label of the game g of the system si
 * (its own index); px is the cache's now */
static void label_put(int si, int g, uint16_t *px, int w, int h)
{
	uint16_t auto_c = 0;
	int j, k, auto_ok;

	/* the automatic colour is read once, here */
	auto_ok = tint_from_picture(px, w, h, &auto_c);

	/* room for it: a free slot when there is one, else the least
	 * recently used slot out. A free slot must never lose to a
	 * cached one, so step to k when k is free, or (only while j
	 * holds a label) when k is less recently used than j. */
	j = 0;
	for (k = 1; k < LABELS; k++)
		if (!lslot[k].live ||
		    (lslot[j].live && lslot[k].used < lslot[j].used))
			j = k;
	if (lslot[j].live)
		free(lslot[j].px);
	lslot[j].live = 1;
	lslot[j].sys = si;
	lslot[j].game = g;
	lslot[j].px = px;
	lslot[j].w = w;
	lslot[j].h = h;
	lslot[j].auto_color = auto_c;
	lslot[j].auto_ok = auto_ok;
	lslot[j].used = ++lclock;
	games_label_gen++;	/* new pixels, maybe at a freed one's address */
}

void games_label_free(void)
{
	int j;

	port_art_drop();
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live) {
			free(lslot[j].px);
			lslot[j].live = 0;
		}
}

void games_label_forget(int i)
{
	int g, si;

	if (i < 0 || i >= nshown)
		return;
	si = shown[i];
	if (!lists[si])
		return;
	for (g = 0; g < listn[si]; g++)
		lists[si][g].label_missing = 0;
}
