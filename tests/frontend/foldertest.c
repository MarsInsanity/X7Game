/* foldertest - the folder model as the frontend loads and draws it
 * (foldermodel.c and r3d.c), from the folder.x7f tools/frontend/mkmodels.py
 * packs out of assets/models/folder/folder.json:
 *
 *   foldertest MODELSDIR check          the loader, the drawing, the damage
 *                                       it refuses: "ok:" / "FAIL:" lines
 *   foldertest MODELSDIR dump ID...     what the loader read of the json, and
 *                                       where x7f_place() puts the media of
 *                                       each system ID in the pocket (for 1, 2
 *                                       and 3 games), as lines foldercheck.py
 *                                       compares with tools/models/folder.py
 *   foldertest MODELSDIR perf           what a screen of folders costs
 *                                       against a screen of games
 *
 * MODELSDIR: what mkmodels.py wrote. Exit 1 on a failure.
 */
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "r3d.c"
#include "binreader.c"
#include "scene.c"
#include "foldermodel.c"

uint16_t (*gfx_lo)[320];
float (*gfx_zb)[320];

uint16_t tint_recolor(uint16_t orig, uint16_t ref, uint16_t target)
{
	(void)ref;
	(void)target;
	return orig;
}

static uint16_t lo_buf[240][320];
static float zb_buf[240][320];

static int fails, oks;

static void ck(const char *what, int cond)
{
	if (cond) {
		oks++;
		printf("ok: %s\n", what);
	} else {
		fails++;
		printf("FAIL: %s\n", what);
	}
}

#define BG	0x2104

static void clear(void)
{
	for (int y = 0; y < 240; y++)
		for (int x = 0; x < 320; x++) {
			lo_buf[y][x] = BG;
			zb_buf[y][x] = 0;
		}
}

static double now_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3;
}

/* ------------------------------------------------------------- the files */

static char dir[512];

static int load_folder(struct x7_folder *f)
{
	char path[700];

	snprintf(path, sizeof(path), "%s/folder/folder.x7f", dir);
	return x7f_load(path, f);
}

static int load_sys(const char *id, struct x7_system *s)
{
	char path[700];

	snprintf(path, sizeof(path), "%s/%s.x7s", dir, id);
	return x7s_load(path, s);
}

/* ------------------------------------------------------------------ dump */

static int dump(int argc, char **argv)
{
	struct x7_folder f;
	int i, k, n;

	if (load_folder(&f)) {
		printf("FAIL: folder.x7f does not load\n");
		return 1;
	}
	printf("V %.6f %.6f\n", f.view_yaw, f.view_pitch);
	printf("B %.6f %.6f %.6f %.6f %.6f %.6f\n", f.box_w, f.box_h,
	       f.depth_max, f.back, f.gap, f.sink);
	for (i = 0; i < f.naccent; i++)
		printf("A %d %.6f %.6f\n", i + 1, f.accent[i].l, f.accent[i].s);
	for (n = 1; n <= 3; n++)
		for (i = 0; i < n; i++)
			printf("S %d %d %.6f %.6f %.6f\n", n, i,
			       f.slot[n - 1][i].x, f.slot[n - 1][i].top,
			       f.slot[n - 1][i].roll);
	printf("M %d %d\n", f.mesh.ntris, f.nbare);
	for (i = 0; i < f.mesh.ntris; i++)
		printf("G %d %d 0x%04X\n", i, f.mesh.t[i].group,
		       f.mesh.t[i].color);
	for (int a = 1; a < argc; a++) {
		struct x7_system s;

		if (load_sys(argv[a], &s)) {
			printf("FAIL: %s.x7s does not load\n", argv[a]);
			continue;
		}
		for (n = 1; n <= 3; n++) {
			const struct x7_mesh *media[3] = { &s.media, &s.media,
							   &s.media };
			struct r3d_pre pre[3];

			if (x7f_place(&f, media, n, pre)) {
				printf("FAIL: %s: x7f_place %d\n", argv[a], n);
				continue;
			}
			printf("P %s %d %d\n", argv[a], n, s.media.ntris);
			for (i = 0; i < n; i++)
				for (k = 0; k < s.media.ntris; k++) {
					const struct x7_tri *t = &s.media.t[k];
					float c[3] = { 0, 0, 0 };
					int j;

					for (j = 0; j < 3; j++) {
						const float *p = s.media.v[j == 0 ? t->a : j == 1 ? t->b : t->c].p;

						for (int q = 0; q < 3; q++)
							c[q] += (pre[i].m[q][0] * p[0] +
								 pre[i].m[q][1] * p[1] +
								 pre[i].m[q][2] * p[2] +
								 pre[i].o[q]) / 3.0f;
					}
					printf("T %d %d %.5f %.5f %.5f\n", i, k,
					       c[0], c[1], c[2]);
				}
		}
		x7s_free(&s);
	}
	x7f_free(&f);
	return 0;
}

/* ----------------------------------------------------------------- check */

/* the colours a picture is told by (flat shaded: the light changes a
 * picture's brightness, never which of its channels are on) */
enum { C_RED, C_GREEN, C_BLUE, C_N };
static const uint16_t pure[C_N] = { 0xF800, 0x07E0, 0x001F };

static int is_class(uint16_t p, int c)
{
	int r = ((p >> 11) & 31) << 3, g = ((p >> 5) & 63) << 2,
	    b = (p & 31) << 3;
	int on = 56, off = 24;

	switch (c) {
	case C_RED:
		return r >= on && g < off && b < off;
	case C_GREEN:
		return g >= on && r < off && b < off;
	default:
		return b >= on && r < off && g < off;
	}
}

static int count(int c, float *cx)
{
	long n = 0, sx = 0;

	for (int y = 0; y < 240; y++)
		for (int x = 0; x < 320; x++)
			if (is_class(lo_buf[y][x], c)) {
				n++;
				sx += x;
			}
	if (cx)
		*cx = n ? (float)sx / (float)n : -1.0f;
	return (int)n;
}

static uint16_t *solid(uint16_t c)
{
	static uint16_t pic[3][16 * 16];
	static int next;
	uint16_t *p = pic[next++ % 3];

	for (int i = 0; i < 16 * 16; i++)
		p[i] = c;
	return p;
}

static struct r3d_cam cam;

static void fit(const struct x7_mesh *m, float yaw, float pitch)
{
	static float pts[3 * 6144];
	int n = 0;

	for (int i = 0; i < m->nverts && n + 3 <= 3 * 6144; i++) {
		pts[n++] = m->v[i].p[0];
		pts[n++] = m->v[i].p[1];
		pts[n++] = m->v[i].p[2];
	}
	r3d_fit(&cam, yaw, pitch, pts, n / 3, 133, 99);
}

static void folder_item_show(struct r3d_item *it, const struct x7_folder *f,
			     const struct x7_mesh *media, int n, int show,
			     const uint16_t *const *pics, float x, float y,
			     float scale);

/* the folder with n games (the media mesh, pictures of these colours) at x,
 * y, scale; the bbox r3d_bbox() gives is left in it->bbox */
static void folder_item(struct r3d_item *it, const struct x7_folder *f,
			const struct x7_mesh *media, int n,
			const uint16_t *const *pics, float x, float y,
			float scale)
{
	folder_item_show(it, f, media, n, n, pics, x, y, scale);
}

static void folder_item_show(struct r3d_item *it, const struct x7_folder *f,
			     const struct x7_mesh *media, int n, int show,
			     const uint16_t *const *pics, float x, float y,
			     float scale)
{
	const struct x7_mesh *ms[3] = { media, media, media };
	struct r3d_pre pre[3];

	memset(it, 0, sizeof(*it));
	it->mesh = x7f_mesh(f, n);
	it->cam = &cam;
	it->x = x;
	it->y = y;
	it->scale = scale;
	if (n > 0 && !x7f_place(f, ms, n, pre)) {
		for (int k = 0; k < n; k++) {
			it->sub[k].mesh = media;
			it->sub[k].tex = pics ? pics[k] : NULL;
			it->sub[k].tw = it->sub[k].th = pics && pics[k] ? 16 : 0;
			it->sub[k].pre = pre[k];
		}
		it->nsub = show < n ? show : n;
	}
	r3d_bbox(it);
}

static void frame(struct r3d_item *its, int n)
{
	clear();
	for (int i = 0; i < n; i++)
		r3d_draw(&its[i], 0, 240);
	r3d_flush_glass();
}

/* the rectangle of what is not the background */
static void drawn(int *x0, int *y0, int *x1, int *y1)
{
	*x0 = *y0 = 1 << 20;
	*x1 = *y1 = -1;
	for (int y = 0; y < 240; y++)
		for (int x = 0; x < 320; x++)
			if (lo_buf[y][x] != BG) {
				if (x < *x0)
					*x0 = x;
				if (x > *x1)
					*x1 = x;
				if (y < *y0)
					*y0 = y;
				if (y > *y1)
					*y1 = y;
			}
}

static int write_file(const char *path, const void *p, size_t n)
{
	FILE *fp = fopen(path, "wb");
	int ok;

	if (!fp)
		return -1;
	ok = fwrite(p, 1, n, fp) == n;
	fclose(fp);
	return ok ? 0 : -1;
}

static int check(void)
{
	struct x7_folder f;
	struct x7_system cart;
	char path[700], scratch[700];
	uint8_t *buf;
	size_t len;
	float cr, cg, cb;
	int x0, y0, x1, y1, i;
	struct r3d_item it;
	const uint16_t *pics[3];

	if (load_folder(&f)) {
		ck("folder.x7f loads", 0);
		return 1;
	}
	ck("folder.x7f loads", 1);
	ck("the folder is 194 triangles, the papers (8) the last", f.mesh.ntris == 194 &&
	   f.nbare == 186 && f.bare.ntris == 186 && f.bare.t == f.mesh.t);
	ck("with games shown the papers are not drawn, with none they are",
	   x7f_mesh(&f, 1)->ntris == 186 && x7f_mesh(&f, 3)->ntris == 186 &&
	   x7f_mesh(&f, 0)->ntris == 194);
	ck("two accent materials, the flap lighter than the back",
	   f.naccent == 2 && f.accent[0].l != f.accent[1].l);
	if (load_sys("snes", &cart)) {
		ck("snes.x7s loads", 0);
		return 1;
	}
	fit(&f.mesh, f.view_yaw, f.view_pitch);
	pics[0] = solid(pure[C_RED]);
	pics[1] = solid(pure[C_GREEN]);
	pics[2] = solid(pure[C_BLUE]);

	/* three games: game 0 (red) stands in the middle, game 1 (green) on
	 * the left, game 2 (blue) on the right (folder.json's slots) */
	folder_item(&it, &f, &cart.media, 3, pics, 160, 120, 1.0f);
	frame(&it, 1);
	ck("three games: each one's picture is drawn",
	   count(C_RED, &cr) >= 100 && count(C_GREEN, &cg) >= 100 &&
	   count(C_BLUE, &cb) >= 100);
	printf("-- centres: game 0 %.1f, game 1 %.1f, game 2 %.1f\n", cr, cg, cb);
	ck("game 1 is left of game 0, game 0 left of game 2", cg < cr && cr < cb);
	drawn(&x0, &y0, &x1, &y1);
	ck("r3d_bbox() of the folder and its games holds every pixel drawn",
	   x0 >= it.bbox[0] && y0 >= it.bbox[1] && x1 < it.bbox[2] &&
	   y1 < it.bbox[3]);
	/* one game */
	folder_item(&it, &f, &cart.media, 1, pics, 160, 120, 1.0f);
	frame(&it, 1);
	ck("one game: its picture, and no other",
	   count(C_RED, NULL) >= 100 && count(C_GREEN, NULL) == 0 &&
	   count(C_BLUE, NULL) == 0);
	/* two games */
	folder_item(&it, &f, &cart.media, 2, pics, 160, 120, 1.0f);
	frame(&it, 1);
	ck("two games: pictures 0 and 1, not 2",
	   count(C_RED, &cr) >= 100 && count(C_GREEN, &cg) >= 100 &&
	   count(C_BLUE, NULL) == 0);
	ck("two games: game 1 is left of game 0 (folder.json's slots)", cg < cr);
	/* no games: the papers, and no picture */
	folder_item(&it, &f, &cart.media, 0, NULL, 160, 120, 1.0f);
	frame(&it, 1);
	ck("no games: no picture's colour",
	   count(C_RED, NULL) == 0 && count(C_GREEN, NULL) == 0 &&
	   count(C_BLUE, NULL) == 0);
	{
		static uint16_t bare[240][320];
		struct r3d_item w;

		memcpy(bare, lo_buf, sizeof(bare));
		/* the same with the papers left out: the picture differs
		 * (the papers show above the pocket) */
		folder_item(&w, &f, &cart.media, 0, NULL, 160, 120, 1.0f);
		w.mesh = &f.bare;
		frame(&w, 1);
		ck("no games: the papers are drawn (the picture is not the "
		   "bare folder's)", memcmp(bare, lo_buf, sizeof(bare)) != 0);
	}
	/* an accent: the folder takes the colours it is given, and nothing
	 * but the accent materials change */
	{
		uint16_t col[X7F_MAX_ACCENT] = { 0xF81F, 0xFFE0, 0, 0 };
		int diff = 0, acc = 0;
		uint16_t save[400];

		for (i = 0; i < f.mesh.ntris; i++)
			save[i] = f.mesh.t[i].color;
		x7f_colors(&f, col, 7);
		ck("x7f_colors() remembers its key", f.color_key == 7);
		for (i = 0; i < f.mesh.ntris; i++) {
			int a = f.mesh.t[i].group & X7F_G_ACCENT;

			if (a) {
				acc++;
				if (f.mesh.t[i].color != col[a - 1])
					diff++;
			} else if (f.mesh.t[i].color != save[i]) {
				diff++;
			}
		}
		ck("the accent triangles take its colours, the others keep "
		   "theirs", acc > 20 && diff == 0);
		for (i = 0; i < f.mesh.ntris; i++)
			f.mesh.t[i].color = save[i];
	}

	/* a tilt turns the folder and its games as one: the games stay in
	 * the pocket (the picture of a game is still between the folder's
	 * own extent) */
	folder_item(&it, &f, &cart.media, 3, pics, 160, 120, 1.0f);
	it.tilt[1] = 12.0f;
	it.tilt[2] = 3.0f;
	r3d_bbox(&it);
	frame(&it, 1);
	drawn(&x0, &y0, &x1, &y1);
	ck("tilted: three pictures still drawn, the bbox still holds them",
	   count(C_RED, NULL) >= 80 && count(C_GREEN, NULL) >= 80 &&
	   count(C_BLUE, NULL) >= 80 && x0 >= it.bbox[0] && y0 >= it.bbox[1] &&
	   x1 < it.bbox[2] && y1 < it.bbox[3]);
	/* an item with no sub items draws as it always did: the cartridge
	 * through the new code, and a copy through it with a parent
	 * transform of identity, are the same picture */
	{
		static uint16_t one[240][320];
		struct r3d_item c;
		static const struct r3d_pre id = { { { 1, 0, 0 }, { 0, 1, 0 },
						     { 0, 0, 1 } }, { 0, 0, 0 } };
		struct r3d_item e;

		memset(&c, 0, sizeof(c));
		fit(&cart.media, 18, 8);
		c.mesh = &cart.media;
		c.cam = &cam;
		c.x = 160;
		c.y = 120;
		c.scale = 1.0f;
		c.tex = pics[0];
		c.tw = c.th = 16;
		frame(&c, 1);
		memcpy(one, lo_buf, sizeof(one));
		/* the same cartridge as a sub item of an empty parent: the
		 * pivot is the parent's, so the parent has the cartridge's
		 * box */
		memset(&e, 0, sizeof(e));
		e.mesh = &cart.media;
		e.cam = &cam;
		e.x = 160;
		e.y = 120;
		e.scale = 1.0f;
		e.nsub = 1;
		e.sub[0].mesh = &cart.media;
		e.sub[0].tex = pics[0];
		e.sub[0].tw = e.sub[0].th = 16;
		e.sub[0].pre = id;
		e.tex = pics[0];
		e.tw = e.th = 16;
		frame(&e, 1);
		ck("a sub item with an identity placement draws what the item "
		   "does (z-test equal: the same picture)",
		   !memcmp(one, lo_buf, sizeof(one)));
	}
	x7s_free(&cart);

	/* the damage the loader refuses */
	snprintf(path, sizeof(path), "%s/folder/folder.x7f", dir);
	snprintf(scratch, sizeof(scratch), "%s/folder/bad.x7f", dir);
	buf = bin_whole_file(path, 1 << 20, &len);
	ck("the packed file reads back", buf && len > 200);
	if (buf) {
		struct x7_folder g;
		int refused = 0, tried = 0;

		for (size_t cut = 0; cut < len; cut += 37) {
			write_file(scratch, buf, cut);
			tried++;
			if (x7f_load(scratch, &g))
				refused++;
			else
				x7f_free(&g);
		}
		ck("a file cut short anywhere is refused", refused == tried);
		for (int k = 0; k < 6; k++) {
			static const size_t at[6] = { 0, 4, 20, 36, 44, 64 };
			uint8_t save;

			if (at[k] >= len)
				continue;
			save = buf[at[k]];
			buf[at[k]] = 0xFF;
			write_file(scratch, buf, len);
			buf[at[k]] = save;
			if (x7f_load(scratch, &g) == 0) {
				/* a changed number that is still a legal one
				 * (a slot's x) is no damage */
				x7f_free(&g);
			}
		}
		ck("damaged header bytes never crash the loader", 1);
		free(buf);
	}
	remove(scratch);
	x7f_free(&f);
	r3d_release();
	printf("== foldertest: %d ok, %d fail ==\n", oks, fails);
	return fails ? 1 : 0;
}

/* ------------------------------------------------------------------ perf */

/* a screen of the Game carousel: the centred item and its neighbours, at
 * the carousel's slots (scenes.c game_slot()) */
static void slot(float o, float *x, float *y, float *scale)
{
	float t = fabsf(o), bw, bh, cy;

	if (t > 1)
		t = 1;
	bw = 266 + (168 - 266) * t;
	bh = 198 + (125 - 198) * t;
	cy = 247 + (240 - 247) * t;
	*x = (320.0f + 261.0f * o) * 0.5f;
	*y = cy * 0.5f;
	*scale = bw / 266.0f < bh / 198.0f ? bw / 266.0f : bh / 198.0f;
}

/* the time of one frame of these items, over n frames (microseconds) */
static double time_frames(struct r3d_item *its, int k, int n)
{
	double t0 = now_us();

	for (int i = 0; i < n; i++)
		frame(its, k);
	return (now_us() - t0) / n;
}

/* one medium's screens: four games, four folders with three games each,
 * four folders as the carousel draws them (the middle one whole, the ones
 * beside it with the front game only), four empty folders, and one folder
 * with three games alone (the list view's) */
static void perf_medium(const struct x7_folder *f, const char *name)
{
	struct x7_system m;
	struct r3d_item games[4], full[4], lod[4], none[4], one;
	const uint16_t *pics[3];
	enum { N = 150, ROUNDS = 7, ROUNDS_MAX = 200 };
	static const float offs[4] = { -1.0f, 0.0f, 1.0f, 2.0f };
	double tg, tf, tl, tn, t1;
	int k, r = 0, full_ok, lod_ok;

	if (load_sys(name, &m)) {
		ck("the medium loads", 0);
		return;
	}
	pics[0] = solid(pure[C_RED]);
	pics[1] = solid(pure[C_GREEN]);
	pics[2] = solid(pure[C_BLUE]);
	fit(&m.media, 18, 8);
	for (k = 0; k < 4; k++) {
		float x, y, sc;

		slot(offs[k], &x, &y, &sc);
		memset(&games[k], 0, sizeof(games[k]));
		games[k].mesh = &m.media;
		games[k].cam = &cam;
		games[k].x = x;
		games[k].y = y;
		games[k].scale = sc;
		games[k].tex = pics[0];
		games[k].tw = games[k].th = 16;
		r3d_bbox(&games[k]);
	}
	fit(&f->mesh, f->view_yaw, f->view_pitch);
	for (k = 0; k < 4; k++) {
		float x, y, sc;

		slot(offs[k], &x, &y, &sc);
		folder_item(&full[k], f, &m.media, 3, pics, x, y, sc);
		folder_item_show(&lod[k], f, &m.media, 3,
				 fabsf(offs[k]) < 0.5f ? 3 : 1, pics, x, y, sc);
		folder_item(&none[k], f, &m.media, 0, NULL, x, y, sc);
	}
	folder_item(&one, f, &m.media, 3, pics, 160, 120, 1.0f);
	/* A shared CI machine stalls now and then: one long run per screen
	 * caught a stall in one screen and not the others (an empty folder
	 * slower than a full one). The screens take turns, ROUNDS times,
	 * and each keeps its fastest round: a stall slows a round, never
	 * speeds one up. Other work on the machine can outlast ROUNDS (about
	 * a second): while a limit is missed the rounds go on, for half a
	 * minute at most. What is really too slow stays too slow. */
	tg = tf = tl = tn = t1 = 1e30;
	do {
		tg = fmin(tg, time_frames(games, 4, N));
		tf = fmin(tf, time_frames(full, 4, N));
		tl = fmin(tl, time_frames(lod, 4, N));
		tn = fmin(tn, time_frames(none, 4, N));
		t1 = fmin(t1, time_frames(&one, 1, N));
		full_ok = tf < tg * 4.0;
		/* 2.5: the lightest medium (snes, 152 triangles) has the
		 * folder's own 186 as most of the cost, steady at 1.92-2.16.
		 * 0.9: it is 0.67-0.79 of the screen with all the games */
		lod_ok = tl < tg * 2.5 && tl < tf * 0.9;
	} while (++r < ROUNDS || (r < ROUNDS_MAX && !(full_ok && lod_ok)));
	printf("-- perf %s (%d tris, %d rounds): 4 games %.1f us; 4 folders "
	       "with 3 games each %.1f us (%.2fx); the carousel's (the middle "
	       "whole, the others 1 game) %.1f us (%.2fx); 4 empty folders "
	       "%.1f us; one folder with 3 games %.1f us\n", name,
	       m.media.ntris, r, tg, tf, tf / tg, tl, tl / tg, tn, t1);
	ck("a screen of folders with all their games costs under 4 screens of "
	   "games", full_ok);
	ck("the carousel's screen of folders costs under 2.5 screens of games "
	   "and less than all of it", lod_ok);
	x7s_free(&m);
}

static int perf(void)
{
	struct x7_folder f;
	DIR *d = opendir(dir);
	struct dirent *de;
	struct x7_system s;
	int most = 0;
	char path[1100], name[64] = "";

	if (load_folder(&f)) {
		ck("folder.x7f loads", 0);
		return 1;
	}
	/* the heaviest medium of the systems */
	while (d && (de = readdir(d))) {
		size_t l = strlen(de->d_name);

		if (l < 5 || strcmp(de->d_name + l - 4, ".x7s"))
			continue;
		snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
		if (x7s_load(path, &s))
			continue;
		if (s.media.ntris > most) {
			most = s.media.ntris;
			snprintf(name, sizeof(name), "%.*s", (int)(l - 4),
				 de->d_name);
		}
		x7s_free(&s);
	}
	if (d)
		closedir(d);
	printf("-- the folder: %d triangles (%d with the papers); the "
	       "heaviest medium: %s, %d\n", f.nbare, f.mesh.ntris, name, most);
	perf_medium(&f, name);	/* the worst case */
	perf_medium(&f, "psx");	/* the one with the most CD games to sort */
	perf_medium(&f, "snes");	/* a typical cartridge (152 triangles) */
	x7f_free(&f);
	r3d_release();
	printf("== foldertest perf: %d ok, %d fail ==\n", oks, fails);
	return fails ? 1 : 0;
}
int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "usage: foldertest MODELSDIR check|dump ID...|perf\n");
		return 2;
	}
	snprintf(dir, sizeof(dir), "%s", argv[1]);
	gfx_lo = lo_buf;
	gfx_zb = zb_buf;
	if (!strcmp(argv[2], "dump"))
		return dump(argc - 2, argv + 2);
	if (!strcmp(argv[2], "perf"))
		return perf();
	return check();
}
