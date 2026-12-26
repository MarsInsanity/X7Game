// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * labels - the cartridge label (.x7l) cache: the games_label*() API
 * (declared in games.h) over the LRU of slots declared in labels.h.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "games.h"
#include "labelfit.h"
#include "labels.h"
#include "movelog.h"
#include "perf.h"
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
	int cart;		/* a PICO-8 cart picture: its label is cut
				   out of it (p8_label()) */
	int dest;		/* 1 a label of pa.si's game pa.file, 2 a
				   folder preview's sheet (the same file) */
} pa;
static struct thumb *pa_pic;

static int find_game(int si, const char *file)
{
	int g;

	if (si < 0 || si >= G_SLOTS || !lists[si])
		return -1;
	for (g = 0; g < listn[si]; g++)
		if (!strcmp(lists[si][g].file, file))
			return g;
	return -1;
}

/* A PICO-8 cart picture (name.p8.png) is 160 x 205: the cart's frame with
 * the game's own 128 x 128 label at 16, 24, which is its box art. The
 * decoder gives the whole of it made smaller (to fit THUMB_W x THUMB_H):
 * the label is cut out of that, in place. A picture of another shape is
 * no cart's: kept whole. */
#define P8_W		160
#define P8_H		205
#define P8_LX		16
#define P8_LY		24
#define P8_L		128

static void p8_label(struct thumb *t)
{
	int x0, y0, lw, lh, y;

	/* the cart's shape, within a pixel of the scaling */
	if (abs(t->w * P8_H - t->h * P8_W) > P8_H + P8_W)
		return;
	x0 = P8_LX * t->w / P8_W;
	y0 = P8_LY * t->h / P8_H;
	lw = P8_L * t->w / P8_W;
	lh = P8_L * t->h / P8_H;
	if (lw < 1 || lh < 1 || x0 + lw > t->w || y0 + lh > t->h)
		return;
	for (y = 0; y < lh; y++)
		memmove(&t->px[(size_t)y * lw], &t->px[(size_t)(y0 + y) * t->w + x0],
			(size_t)lw * sizeof(t->px[0]));
	t->w = lw;
	t->h = lh;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: p8 label %dx%d centre %04x\n", lw, lh,
		t->px[(size_t)(lh / 2) * lw + lw / 2]);
#endif
}

/* the name of a PICO-8 cart picture */
static int p8_png(const char *name)
{
	size_t n = strlen(name);

	return n > 7 && !strcasecmp(name + n - 7, ".p8.png");
}

/* a game's file (a full path) as a path under the system folder folder,
 * the way thumb_start_bg() takes it; NULL when it is not under it */
static const char *cart_rel(const char *folder, const char *file)
{
	char tmp[300], root[600];
	size_t n;

	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, folder);
	path_of(root, sizeof(root), tmp);
	n = strlen(root);
	if (strncmp(file, root, n) || file[n] != '/' || !file[n + 1])
		return NULL;
	return file + n + 1;
}

/* a game whose own file is its picture: a PICO-8 cart (.p8.png): rel
 * receives its path under the system's folder (cart_rel()) */
static int self_art(const char *folder, const struct ggame *g, char *rel,
		    size_t n)
{
	const char *r;

	if (strcmp(folder, "pico8") || !g || g->dir || !p8_png(g->file))
		return 0;
	r = cart_rel(folder, g->file);
	if (!r || snprintf(rel, n, "%s", r) >= (int)n)
		return 0;
	return 1;
}

/* our decoder's answer, if it came: 1 the game (si, g) got its picture
 * from it, else 0 */
static int port_art_poll(int si, int g)
{
	int r, k, got = 0;

	if (!pa.job || pa.dest != 1)
		return 0;
	if (thumb_job() != pa.job) {
		/* dropped for Storage's photo: asked for again later */
		pa.job = 0;
		pa.dest = 0;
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
	pa.dest = 0;
	k = find_game(pa.si, pa.file);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: port art %s %dx%d %s\n",
		r == THUMB_DONE ? "done" : "none",
		r == THUMB_DONE ? pa_pic->w : 0,
		r == THUMB_DONE ? pa_pic->h : 0, pa.file);
#endif
	if (k < 0)
		return 0;
	/* a cartridge model shaped like the cart picture (media/pico8.obj:
	 * the picture is its face) shows it whole; any other label (or
	 * none) its own label, cut out */
	if (r == THUMB_DONE && pa.cart &&
	    !(pa.aspect > 0 && fabsf(pa.aspect - (float)P8_W / P8_H) < 0.02f))
		p8_label(pa_pic);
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

/* Start the decoder on <rel> under the system folder folder, for the game
 * file (the job's key): 0 started, 1 busy (ours for another picture, or
 * Storage's), -1 the decoder could not start (no picture there). dest:
 * pa.dest. i: the system's place on the Games page (games_label_load()'s),
 * for its model: the card's label and colour. */
static int art_job_start(int i, int si, const char *folder, const char *rel,
			 const char *file, int cart, int dest)
{
	char tmp[300], root[600], helper[600];
	const struct x7_system *model;
	uint16_t card;
	int rgb;

	if (pa.job || thumb_busy())
		return 1;
	if (!pa_pic && !(pa_pic = malloc(sizeof(*pa_pic))))
		return 1;
	PF(art_starts, 1);
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, folder);
	path_of(root, sizeof(root), tmp);
	path_of(helper, sizeof(helper), THUMB_HELPER);
	/* opened a part of the path at a time under the system folder, no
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
	if (thumb_start_bg(helper, root, rel, pa.aspect > 0 ? rgb : -1)) {
		pa.dest = 0;
		return -1;
	}
	pa.job = thumb_job();
	pa.si = si;
	pa.cart = cart;
	pa.dest = dest;
	snprintf(pa.file, sizeof(pa.file), "%s", file);
	return 0;
}

/* The picture rel (a relative path under the system folder folder) decoded
 * as the game's label; cart: a PICO-8 cart picture (its label cut out).
 * i: the system's place on the Games page (games_label_load()'s), for its
 * model: the card's label and colour. 1 the label is there, 0 not yet (or
 * none: the game is marked so) */
static int art_load(int i, int si, int g, struct ggame *gg,
		    const char *folder, const char *rel, int cart)
{
	int st;

	if (port_art_poll(si, g))
		return 1;
	st = art_job_start(i, si, folder, rel, gg->file, cart, 1);
	if (st == 1)
		return 0;	/* ours for another game, or Storage's */
	if (st < 0) {
		gg->label_missing = 1;
		return 0;
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: port art start %s\n", rel);
#endif
	return port_art_poll(si, g);
}

/* a port's boxart.png */
static int port_art_load(int i, int si, int g, struct ggame *gg)
{
	char rel[64], id[40];

	if (port_art_poll(si, g))
		return 1;
	if (pa.job || thumb_busy())
		return 0;
	if (ports_id(gg, id, sizeof(id)) ||
	    snprintf(rel, sizeof(rel), "%s/%s", id, PORTS_ART) >=
	    (int)sizeof(rel)) {
		gg->label_missing = 1;
		return 0;
	}
	return art_load(i, si, g, gg, PORTS_FOLDER, rel, 0);
}

/* a launch frees the cache: our decoder goes with it */
static void port_art_drop(void)
{
	if (pa.job && thumb_job() == pa.job)
		thumb_cancel();
	pa.job = 0;
	pa.dest = 0;
	free(pa_pic);
	pa_pic = NULL;
}

/* a folder's label: a folder in yellows on a pale card, drawn here (there
 * is no file for it); always works, or the memory is short */
static int dir_art_load(int si, int g)
{
	enum { W = 96, H = 64 };
	const uint16_t bg = 0xEF7E, tab = 0xE546, body = 0xF649, front = 0xFEED;
	uint16_t *px = malloc((size_t)W * H * sizeof(*px));
	int x, y;

	if (!px)
		return 0;	/* no memory: tried again */
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++) {
			uint16_t c = bg;

			if (x >= 10 && x < 46 && y >= 8 && y < 18)
				c = tab;	/* the folder's tab */
			if (x >= 10 && x < 86 && y >= 14 && y < 54)
				c = y < 24 ? tab : body;
			if (x >= 10 && x < 86 && y >= 24 && y < 54 &&
			    (y == 24 || x == 10 || x == 85 || y == 53))
				c = body;
			if (x >= 12 && x < 84 && y >= 26 && y < 52)
				c = front;
			px[y * W + x] = c;
		}
	label_put(si, g, px, W, H);
	return 1;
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
	/* a folder with the folder model shows its games' pictures
	 * (games_folder_preview()), no label of its own */
	if (lists[si][g].dir && games_folder())
		return 2;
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

/* one .x7l: 0 read (px is malloc'd, w x h), 1 missing or bad, 2 no
 * memory. The header is "X7L1", the width and the height (u16 LE, 1..256),
 * then the pixels; the file must hold exactly header + pixels */
static int x7l_file(const char *full, uint16_t **pxp, int *wp, int *hp)
{
	uint8_t head[8];
	uint16_t *px;
	int w, h;
	long size;
	FILE *f = fopen(full, "re");

	PF(x7l_reads, 1);
	if (!f)
		return 1;
	if (fread(head, 1, sizeof(head), f) != sizeof(head) ||
	    memcmp(head, "X7L1", 4)) {
		fclose(f);
		return 1;
	}
	w = head[4] | head[5] << 8;
	h = head[6] | head[7] << 8;
	if (w < 1 || w > 256 || h < 1 || h > 256 ||
	    fseek(f, 0, SEEK_END) || (size = ftell(f)) !=
	    (long)sizeof(head) + (long)w * h * 2) {
		fclose(f);
		return 1;
	}
	px = malloc((size_t)w * h * 2);
	if (!px) {
		fclose(f);
		return 2;
	}
	if (fseek(f, (long)sizeof(head), SEEK_SET) ||
	    fread(px, 2, (size_t)w * h, f) != (size_t)w * h) {
		free(px);
		fclose(f);
		return 1;
	}
	fclose(f);
	*pxp = px;
	*wp = w;
	*hp = h;
	return 0;
}

static int x7l_read(const char *full, uint16_t **pxp, int *wp, int *hp)
{
	long long t = mv_us();
	int r = x7l_file(full, pxp, wp, hp);

	mv_read(t);
	return r;
}

static int preview_poll(void);

int games_label_load(int i, int g)
{
	char key[512], path[1200], full[1200];
	const struct gsystem *s;
	struct ggame *gg;
	uint16_t *px;
	int w, h, st, si, ri, ms;

	preview_poll();
	st = games_label_state(i, g);
	if (st == 1) {		/* cached: just newer */
		games_label(i, g, NULL, NULL);
		return 1;
	}
	if (st == 2)
		return 0;
	PF(label_loads, 1);
	si = shown[i];
	gg = &lists[si][g];
	if (games_real(i, g, &ri, key, sizeof(key))) {
		gg->label_missing = 1;
		return 0;
	}
	s = games_get(ri);
	if (!s) {
		gg->label_missing = 1;
		return 0;
	}
	/* Favorites' entries wear their real system's cartridge */
	ms = games_game_sys(i, g);
	if (ms < 0)
		ms = i;
	if (gg->port)
		return port_art_load(i, si, g, gg);
	/* a folder has no picture on the card: it is drawn */
	if (gg->dir)
		return dir_art_load(si, g);

	/* the key is the game's entry name in the system folder: the rom
	 * file name with its extension, or the sub-folder's name; for a game
	 * in a folder that only sorts games, the path of either
	 * (media/x7/<Folder>/<file>.x7l) */
	snprintf(path, sizeof(path), "%s/%s/media/x7/%s.x7l", ROMS,
		 s->folder, key);
	path_of(full, sizeof(full), path);

	st = x7l_read(full, &px, &w, &h);
	if (st == 1 && !games_legacy_entry(i, g, key, sizeof(key))) {
		/* none under its key: the label it had as its folder's one
		 * game (a folder that became a category) */
		snprintf(path, sizeof(path), "%s/%s/media/x7/%s.x7l", ROMS,
			 s->folder, key);
		path_of(full, sizeof(full), path);
		st = x7l_read(full, &px, &w, &h);
	}
	switch (st) {
	case 0:
		break;
	case 2:
		return 0;	/* no memory: try again later */
	default:
		/* a PICO-8 cart picture with no label made for it: the
		 * picture is its box art (also for a cart alone in a folder,
		 * whose key is the folder's name) */
		if (self_art(s->folder, gg, key, sizeof(key)))
			return art_load(ms, si, g, gg, s->folder, key, 1);
		gg->label_missing = 1;	/* not tried again until opened again */
		return 0;
	}
	label_put(si, g, px, w, h);
	return 1;
}

/* ------------------------------------------- a folder's three pictures */

/* The folder model shows the box art of the folder's first three games
 * (games.h): the pictures are read here, apart from the label slots (those
 * are keyed by a game's place in the open folder's list; these games are in
 * the folder below it). FP_SLOTS folders are kept, three pictures each
 * (the labels the card holds: at most 256 x 256, mostly a good deal less),
 * the least recently drawn goes first. A picture is read the first time it
 * is asked for, one a call, so a held button never waits for three. */
#define FP_SLOTS	6
static struct fpslot {
	int live, si;
	char dir[512];		/* the folder entry's file: the key */
	char folder[32];	/* its system's roms folder */
	int n;			/* games it has (0..3) */
	const struct ggame *g[3];	/* the games (pictures of their own) */
	char path[3][1200];	/* each one's .x7l */
	char old[3][1200];	/* the label it had as its folder's one game,
				   tried when there is none under its key */
	uint16_t *px[3];
	int w[3], h[3];
	/* 0 not read yet, 1 read, 2 none or bad, 3 its own picture is
	 * being decoded (x7-thumb, one at a time) */
	unsigned char st[3];
	unsigned long long used;
	unsigned long long frame;	/* the frame it was last asked for in */
} fps[FP_SLOTS];
static unsigned long long fpclock, fpframe = 1;

/* The folder preview's own decoder job (pa.dest == 2): poll it and give
 * the picture to the live slot waiting for that file. 1 when a sheet was
 * settled (a picture or none) */
static int preview_poll(void)
{
	struct fpslot *f = NULL;
	int r, j, k, dropped;

	if (!pa.job || pa.dest != 2)
		return 0;
	dropped = thumb_job() != pa.job;	/* Storage took the decoder */
	r = dropped ? THUMB_FAIL : thumb_poll(pa_pic);
#ifdef X7_HEADLESS
	if (r == THUMB_WAIT && getenv("X7FE_THUMB_WAIT"))
		while (r == THUMB_WAIT) {
			usleep(2000);
			r = thumb_poll(pa_pic);
		}
#endif
	if (r == THUMB_WAIT)
		return 0;
	pa.job = 0;
	pa.dest = 0;
	for (j = 0; j < FP_SLOTS && !f; j++) {
		if (!fps[j].live || fps[j].si != pa.si)
			continue;
		for (k = 0; k < fps[j].n; k++)
			if (fps[j].st[k] == 3 && fps[j].g[k] &&
			    !strcmp(fps[j].g[k]->file, pa.file)) {
				f = &fps[j];
				break;
			}
	}
	if (!f)
		return 0;
	if (dropped) {
		f->st[k] = 0;	/* asked for again later */
		return 1;
	}
	if (r == THUMB_DONE) {
		size_t sz = (size_t)pa_pic->w * pa_pic->h * 2;
		int w = pa_pic->w, h = pa_pic->h, fw, fh;
		uint16_t *px = NULL;

		if (pa.cart && !(pa.aspect > 0 &&
		    fabsf(pa.aspect - (float)P8_W / P8_H) < 0.02f))
			p8_label(pa_pic);
		sz = (size_t)pa_pic->w * pa_pic->h * 2;
		w = pa_pic->w;
		h = pa_pic->h;
		if (pa.aspect > 0)
			px = labelfit(pa_pic->px, w, h, pa.aspect, pa.bg,
				      &fw, &fh);
		if (px) {
			w = fw;
			h = fh;
		} else {
			px = malloc(sz);
			if (!px) {
				f->st[k] = 0;	/* no memory: tried again */
				return 1;
			}
			memcpy(px, pa_pic->px, sz);
		}
		f->px[k] = px;
		f->w[k] = w;
		f->h[k] = h;
		f->st[k] = 1;
		games_label_gen++;
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: folder preview \"%s\" sheet %d: %dx%d "
			"0x%04X\n",
			strrchr(f->dir, '/') ? strrchr(f->dir, '/') + 1 :
			f->dir, k + 1, w, h, px[0]);
#endif
		return 1;
	}
	f->st[k] = 2;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: folder preview \"%s\" sheet %d: none\n",
		strrchr(f->dir, '/') ? strrchr(f->dir, '/') + 1 : f->dir,
		k + 1);
#endif
	return 1;
}

void games_labels_frame(void)
{
	fpframe++;
	preview_poll();
}

static void fp_free(struct fpslot *s)
{
	int k;

	for (k = 0; k < 3; k++) {
		free(s->px[k]);
		s->px[k] = NULL;
	}
	s->live = 0;
}

/* the pictures of the system si are not valid any more (its list changed) */
void labels_preview_drop(int si)
{
	int j;

	if (pa.job && pa.dest == 2 && pa.si == si) {
		if (thumb_job() == pa.job)
			thumb_cancel();
		pa.job = 0;
		pa.dest = 0;
	}
	for (j = 0; j < FP_SLOTS; j++)
		if (fps[j].live && fps[j].si == si)
			fp_free(&fps[j]);
}

void games_folder_preview(int i, int g, struct gpreview *pv)
{
	const struct ggame *three[3];
	const struct gsystem *s;
	struct fpslot *f = NULL;
	int j, k, si, loaded = 0;

	memset(pv, 0, sizeof(*pv));
	preview_poll();
	if (i < 0 || i >= nshown || !(s = games_get(i)))
		return;
	PF(preview_asks, 1);
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si] || !lists[si][g].dir)
		return;
	for (j = 0; j < FP_SLOTS; j++)
		if (fps[j].live && fps[j].si == si &&
		    !strcmp(fps[j].dir, lists[si][g].file)) {
			f = &fps[j];
			break;
		}
	if (!f) {
		/* a slot for it: a free one, else the least recently drawn
		 * of those no folder of this frame is using (another folder
		 * of the frame would have its pictures taken, and take them
		 * back the next frame: all of them read again, all the time).
		 * None: nothing this time; the pictures come the next frame */
		for (j = 0; j < FP_SLOTS; j++) {
			if (!fps[j].live) {
				f = &fps[j];
				break;
			}
			if (fps[j].frame != fpframe &&
			    (!f || fps[j].used < f->used))
				f = &fps[j];
		}
		if (!f) {
			pv->more = 1;
			return;
		}
		if (f->live)
			fp_free(f);
		memset(f, 0, sizeof(*f));
		snprintf(f->folder, sizeof(f->folder), "%s", s->folder);
		f->n = games_folder_games(i, g, three);
		for (k = 0; k < f->n; k++) {
			char key[G_ENTRY_MAX], rel[1200], old[G_ENTRY_MAX];

			f->g[k] = three[k];
			if (games_key_of(s->folder, three[k], key,
					 sizeof(key))) {
				f->st[k] = 2;
				continue;
			}
			snprintf(rel, sizeof(rel), "%s/%s/media/x7/%s.x7l",
				 ROMS, s->folder, key);
			path_of(f->path[k], sizeof(f->path[k]), rel);
			if (!games_legacy_key(s->folder, key, old,
					      sizeof(old))) {
				snprintf(rel, sizeof(rel),
					 "%s/%s/media/x7/%s.x7l", ROMS,
					 s->folder, old);
				path_of(f->old[k], sizeof(f->old[k]), rel);
			}
		}
		f->live = 1;
		f->si = si;
		snprintf(f->dir, sizeof(f->dir), "%s", lists[si][g].file);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: folder preview \"%s\": %d games:",
			lists[si][g].name, f->n);
		for (k = 0; k < f->n; k++)
			fprintf(stderr, " [%s]", three[k]->name);
		fprintf(stderr, "\n");
#endif
	}
	f->used = ++fpclock;
	f->frame = fpframe;
	for (k = 0; k < f->n; k++) {
		if (f->st[k] == 0 && !loaded) {
			uint16_t *px;
			int w, h;
			char rel[1200];

			loaded = 1;
			PF(preview_reads, 1);
			switch (x7l_read(f->path[k], &px, &w, &h)) {
			case 0:
				f->px[k] = px;
				f->w[k] = w;
				f->h[k] = h;
				f->st[k] = 1;
				games_label_gen++;
#ifdef X7_HEADLESS
				fprintf(stderr, "x7fe: folder preview \"%s\" "
					"sheet %d: %dx%d 0x%04X\n",
					strrchr(f->dir, '/') ?
					strrchr(f->dir, '/') + 1 : f->dir,
					k + 1, w, h, px[0]);
#endif
				break;
			case 2:
				break;		/* no memory: asked again */
			default:
				if (f->old[k][0]) {
					/* its folder's label, next call */
					memcpy(f->path[k], f->old[k],
					       sizeof(f->path[k]));
					f->old[k][0] = 0;
					break;
				}
				/* a game whose own file is its picture (a
				 * PICO-8 cart, inside a folder as anywhere) */
				if (self_art(f->folder, f->g[k], rel,
					     sizeof(rel))) {
					int ii, started;

					for (ii = 0; ii < nshown; ii++)
						if (shown[ii] == si)
							break;
					if (ii < nshown) {
						started = art_job_start(ii,
							si, f->folder, rel,
							f->g[k]->file, 1, 2);
						if (started == 0) {
							f->st[k] = 3;
							break;
						}
						if (started == 1)
							break;	/* busy */
					}
				}
				f->st[k] = 2;
#ifdef X7_HEADLESS
				fprintf(stderr, "x7fe: folder preview \"%s\" "
					"sheet %d: none\n",
					strrchr(f->dir, '/') ?
					strrchr(f->dir, '/') + 1 : f->dir,
					k + 1);
#endif
			}
		}
		if (f->st[k] == 1) {
			pv->px[k] = f->px[k];
			pv->w[k] = f->w[k];
			pv->h[k] = f->h[k];
		}
	}
	pv->n = f->n;
	/* pictures still to read: the page asks again (a frame each) */
	for (k = 0; k < f->n; k++)
		if (f->st[k] == 0 || f->st[k] == 3)
			pv->more = 1;
}

void games_label_free(void)
{
	int j;

	port_art_drop();
	for (j = 0; j < FP_SLOTS; j++)
		if (fps[j].live)
			fp_free(&fps[j]);
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live) {
			free(lslot[j].px);
			lslot[j].live = 0;
		}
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
