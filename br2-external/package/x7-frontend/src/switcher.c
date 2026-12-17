// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * switcher - the Game Switcher, see switcher.h and docs/GAME-SWITCHER.md.
 *
 * FN held alone on Home opens it over Home (a tap of FN does nothing
 * new), or launch.c asks for it on the way back from a game left with
 * the 3 s FN hold (switcher_open). The saved positions are an arc of
 * framed pictures, the newest first, the focused one in front and
 * whole: Left/Right move the arc, B closes it, A slides the focused
 * picture out and hands the game to launch_position().
 *
 * The frames are frame3d's (the model with the .x7th picture in its
 * opening, drawn into the 320x240 lo buffer and doubled as usual); the
 * names and hints are the flat UI over them. When the model cannot be
 * loaded a flat frame stands in, at the same place and size.
 *
 * Nothing floats, slides or grows with Reduce motion Max, and the
 * frames are still then: a frame is redrawn only when something moved.
 */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "display.h"
#include "ease.h"
#include "frame.h"
#include "frame3d.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "launch.h"
#include "main.h"
#include "mirror.h"
#include "motion.h"
#include "overlay.h"
#include "positions.h"
#include "r3d.h"
#include "security.h"
#include "switcher.h"
#include "sysclock.h"
#include "sysconf.h"
#include "theme.h"
#include "toast.h"
#include "views.h"

/* FN held alone this long on Home opens it. Long enough for FN + VOL (the
 * brightness, x7-hwmon's): its pill shows within 0.1 s of the VOL press,
 * and that ends the hold, so VOL may come up to about 0.7 s after FN */
#define SW_HOLD_MS	800
#define SW_OPEN_S	0.22f	/* the pictures rise in, s */
#define SW_PICK_S	0.40f	/* the cartridge slides out of the picture, s
				   (then the launch's own 2-3 s) */
#define SW_Y0		26	/* the first lo row under the header */

/* The world, in cm (frame3d.h: the eye 60 cm in front of depth 0, the
 * opening 12 x 9 at scale 1, Y up, +Z towards the viewer) */
#define SW_GAP		15.0f	/* between two openings */
#define SW_DEPTH	8.0f	/* each place further back */
#define SW_DIP		1.1f	/* and a little lower */
#define SW_YAW		0.38f	/* rad per place, turned to the centre */
#define SW_YAW_MAX	0.9f
#define SW_BOB		0.8f	/* cm, the floating */
#define SW_VIEW		2.0f	/* places either side that may reach the
				   screen (the next one is at lo x 300 or
				   so, the one after off it; frame3d's box
				   says for sure) */

#define PIC_MAX_PIX	(320 * 240)	/* the picture bound, pixels */
#define PIC_HDR		8
#define PIC_MIN		16		/* each side at least */

struct pic {
	struct position pos;
	uint16_t *tex;			/* the .x7th pixels, RGB565 */
	int tw, th;
	int sys, game;			/* where the Games tab lists it, or -1 */
	char name[128];			/* what the Games tab calls it */
	int drawn;			/* its frame was drawn once (the log) */
};

static struct pic pics[POS_MAX];
static int npics;
static int is_open;
static int focus;
static float focus_pos;			/* eases to focus */
static struct glide focus_glide;
static float open_t;			/* 0..1, the pictures rising in */
static float pick_t;			/* 0..1, the focused one leaving */
static int picking;
static long long last_ms;
static struct frame3d_cam cam;
static int cam_ok;
static int frame_ok;			/* the frame model is loaded */
static float foc_corners[4][2];		/* the focused opening, lo px */
static int foc_ok;
static float foc_bottom;		/* the focused frame's lowest lo row */
static struct r3d_cam cart_cam;		/* the picked game's cartridge */
static int cart_cam_sys = -1;		/* the system it was fitted to */
static int cart_logged;			/* this pick's cartridge was drawn */

/* FN's hold on Home (the switcher takes no K_* key for it: input.c
 * watches FN itself, and x7ui's button count stays what it was) */
static long long fn_since = -1;
static int fn_alone;
static int fn_block;		/* this hold already opened it: no reopen */

/* ------------------------------------------------------------ the open */

/* The .x7th picture: "X7TH", u16 width, u16 height (little endian), then
 * width * height RGB565 pixels. It keeps the game's aspect, fitted in
 * 320 x 240, each side 16 at least; anything else is no picture. 0 ok
 * (malloc'd, the caller frees), -1. */
static int pic_load(const char *path, uint16_t **out, int *ow, int *oh)
{
	unsigned char hdr[PIC_HDR];
	struct stat st;
	uint16_t *px;
	size_t want, got = 0;
	int fd, w, h;

	*out = NULL;
	*ow = *oh = 0;
	/* O_NONBLOCK: a FIFO would block the open; refused below */
	fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	if (fd < 0)
		return -1;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) ||
	    st.st_size < (off_t)(PIC_HDR + PIC_MIN * PIC_MIN * 2) ||
	    st.st_size > (off_t)(PIC_HDR + PIC_MAX_PIX * 2))
		goto bad;
	for (got = 0; got < sizeof(hdr); ) {
		ssize_t r = read(fd, hdr + got, sizeof(hdr) - got);

		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			goto bad;
		got += (size_t)r;
	}
	if (memcmp(hdr, "X7TH", 4))
		goto bad;
	w = hdr[4] | hdr[5] << 8;
	h = hdr[6] | hdr[7] << 8;
	if (w < PIC_MIN || w > 320 || h < PIC_MIN || h > 240)
		goto bad;
	want = (size_t)w * (size_t)h * 2;
	if ((unsigned long long)st.st_size != PIC_HDR + (unsigned long long)want)
		goto bad;
	px = malloc(want);
	if (!px)
		goto bad;
	for (got = 0; got < want; ) {
		ssize_t r = read(fd, (char *)px + got, want - got);

		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			break;
		got += (size_t)r;
	}
	close(fd);
	if (got != want) {
		free(px);
		return -1;
	}
	*out = px;
	*ow = w;
	*oh = h;
	return 0;
bad:
	close(fd);
	return -1;
}

/* the game's name as the position has it: its entry, the file's
 * extension off (a sub-folder's name has none) - for a game the Games tab
 * does not list (any more) */
static void game_name(const struct position *p, char *dst, size_t n)
{
	const char *base = strrchr(p->entry, '/');
	const char *dot;
	size_t l;

	base = base ? base + 1 : p->entry;
	l = strlen(base);
	dot = strrchr(base, '.');
	if (dot && dot != base && strlen(dot) <= 5)
		l = (size_t)(dot - base);
	if (l >= n)
		l = n - 1;
	memcpy(dst, base, l);
	dst[l] = 0;
}

/* The game as the Games tab lists it (launch_position() finds it the
 * same way): its shown system, its place in that list and its name, so
 * the switcher says what the Games tab says and the pick can show the
 * game's own cartridge. -1 in sys/game when it is not listed. */
static void find_game(struct pic *p)
{
	char key[G_ENTRY_MAX];
	const struct ggame *list;
	int i, g, n = 0;

	p->sys = p->game = -1;
	game_name(&p->pos, p->name, sizeof(p->name));
	for (i = 0; i < games_nshown(); i++) {
		const struct gsystem *s = games_get(i);

		if (s && !strcmp(s->folder, p->pos.folder))
			break;
	}
	if (i >= games_nshown())
		return;
	list = games_list(i, &n);
	if (!list)
		return;
	for (g = 0; g < n; g++)
		if (!games_entry(i, g, key, sizeof(key)) &&
		    !strcmp(key, p->pos.entry)) {
			p->sys = i;
			p->game = g;
			if (list[g].name[0])
				snprintf(p->name, sizeof(p->name), "%s",
					 list[g].name);
			return;
		}
}

void switcher_open(void)
{
	switcher_open_game(NULL, NULL);
}

void switcher_open_game(const char *folder, const char *entry)
{
	struct position pos[POS_MAX];
	int i, n;

	if (is_open)
		return;
	/* over Home only: never over the X7DATA repair question (Home's
	 * state, but the card is not checked yet and the question owns
	 * every button), the lock or a page */
	if (state != ST_HOME || repair_open || panel)
		return;
	if (!sysconf_get_bool(SC_GAME_SWITCHER, 1))
		return;
	n = positions_list(pos, POS_MAX);
	npics = 0;
	for (i = 0; i < n && npics < POS_MAX; i++) {
		struct pic *p = &pics[npics];
		char path[700];

		/* child mode: a game it does not allow is skipped, not
		 * deleted - its position stays for the parent */
		if (sec_child_on() &&
		    !sec_game_visible(pos[i].folder, pos[i].entry))
			continue;
		positions_thumb_path(&pos[i], path, sizeof(path));
		if (pic_load(path, &p->tex, &p->tw, &p->th))
			continue;	/* no picture, no frame */
		p->pos = pos[i];
		p->drawn = 0;
		find_game(p);
		npics++;
	}
	if (!npics)
		return;
	is_open = 1;
	focus = 0;
	/* the game just left: that one first, not whichever record's saved=
	 * is the newest (a clock set back would put another first) */
	if (folder && entry)
		for (i = 0; i < npics; i++)
			if (!strcmp(pics[i].pos.folder, folder) &&
			    !strcmp(pics[i].pos.entry, entry)) {
				focus = i;
				break;
			}
	focus_pos = (float)focus;
	memset(&focus_glide, 0, sizeof(focus_glide));
	open_t = motion_level() == MOTION_MAX ? 1.0f : 0.0f;
	pick_t = 0.0f;
	picking = 0;
	cam_ok = 0;
	cart_cam_sys = -1;	/* the shown systems may have changed */
	frame_ok = frame3d_load() == 0;
	last_ms = now_ms();
	/* FN is taken until it is let go: the hold that opened it (or the
	 * one that left the game) must not open it again after B */
	fn_since = -1;
	fn_alone = 0;
	fn_block = 1;
	force_next_full = 1;
	ui_seq++;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: switcher open n=%d\n", npics);
	for (i = 0; i < npics; i++)
		fprintf(stderr, "x7fe: switcher pic %s %dx%d\n",
			pics[i].pos.key, pics[i].tw, pics[i].th);
	fprintf(stderr, "x7fe: switcher focus %s\n", pics[focus].pos.key);
#endif
}

static void switcher_close(void)
{
	int i;

	for (i = 0; i < npics; i++) {
		free(pics[i].tex);
		pics[i].tex = NULL;
	}
	npics = 0;
	is_open = 0;
	picking = 0;
	frame3d_free();
	force_next_full = 1;
	ui_seq++;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: switcher close\n");
#endif
}

int switcher_is_open(void)
{
	return is_open;
}

/* ----------------------------------------------------------- the place */

static void sw_camera(void)
{
	if (cam_ok)
		return;
	frame3d_cam_default(&cam);
	cam_ok = 1;
}

/* the place of picture i in the world: an arc that turns the sides
 * towards the centre, the focused one in front and whole, and the
 * floating bob (none with Reduce motion Max) */
static void slot_place(int i, float *x, float *y, float *z, float *yaw,
		       float *scale)
{
	float o = (float)i - focus_pos;
	float t = fabsf(o);
	float lt = t > SW_VIEW ? SW_VIEW : t;
	float e = ease_losi(open_t);
	/* right to left the arc runs the other way on the screen, as the
	 * carousels do (docs/RTL-PLAN.md 1.2): the next picture comes in
	 * from the left */
	float side = rtl_on() ? -1.0f : 1.0f;

	*x = side * o * SW_GAP;
	*y = -lt * SW_DIP;
	*z = -lt * SW_DEPTH;
	*yaw = side * o * SW_YAW;
	if (*yaw > SW_YAW_MAX)
		*yaw = SW_YAW_MAX;
	if (*yaw < -SW_YAW_MAX)
		*yaw = -SW_YAW_MAX;
	*scale = 1.0f / (1.0f + 0.20f * lt);
	/* the floating: a slow bob of its own per picture */
	*y += SW_BOB * sinf((float)last_ms * 0.0013f + (float)i * 0.8f) *
	      motion_float();
	/* coming up: from a little lower and smaller */
	*y -= (1.0f - e) * 6.0f;
	*scale *= 0.7f + 0.3f * e;
}

/* ------------------------------------------------------- the flat frame */

/* the stand-in when the frame model cannot be loaded: the picture with a
 * plain border round it, the same opening and place the model would take
 * (its opening fitted inside 12 x 9 cm) */
#define FLAT_RAIL	1.2f	/* cm */

static struct x7_vert flat_v[4 + 16];
static struct x7_tri flat_t[2 + 8];
static struct x7_mesh flat_m;

static void flat_vert(struct x7_vert *v, float x, float y, float z)
{
	memset(v, 0, sizeof(*v));
	v->p[0] = x;
	v->p[1] = y;
	v->p[2] = z;
	v->part = 0xFF;
}

/* one solid quad, its corners bottom left, bottom right, top right, top
 * left as seen from the viewer */
static void flat_quad(int *nv, int *nt, const float a[2], const float b[2],
		      const float c[2], const float d[2], float z, uint16_t col)
{
	int v = *nv, t = *nt;

	flat_vert(&flat_v[v], a[0], a[1], z);
	flat_vert(&flat_v[v + 1], b[0], b[1], z);
	flat_vert(&flat_v[v + 2], c[0], c[1], z);
	flat_vert(&flat_v[v + 3], d[0], d[1], z);
	memset(&flat_t[t], 0, 2 * sizeof(flat_t[0]));
	flat_t[t].a = (uint16_t)v;
	flat_t[t].b = (uint16_t)(v + 1);
	flat_t[t].c = (uint16_t)(v + 2);
	flat_t[t].color = col;
	flat_t[t + 1].a = (uint16_t)v;
	flat_t[t + 1].b = (uint16_t)(v + 2);
	flat_t[t + 1].c = (uint16_t)(v + 3);
	flat_t[t + 1].color = col;
	*nv = v + 4;
	*nt = t + 2;
}

/* the picture quad, textured: the whole .x7th picture (r3d crops it to the
 * opening's aspect itself, as frame3d's model does) */
static void flat_pic(int *nv, int *nt, float hw, float hh)
{
	static const float corner[4][2] = {
		{ -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 },
	};
	static const float tuv[4][2] = {	/* BL, BR, TR, TL */
		{ 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 },
	};
	int v = *nv, t = *nt, k;

	for (k = 0; k < 4; k++)
		flat_vert(&flat_v[v + k], corner[k][0] * hw,
			  corner[k][1] * hh, 0.0f);
	memset(&flat_t[t], 0, 2 * sizeof(flat_t[0]));
	flat_t[t].a = (uint16_t)v;
	flat_t[t].b = (uint16_t)(v + 1);
	flat_t[t].c = (uint16_t)(v + 2);
	flat_t[t + 1].a = (uint16_t)v;
	flat_t[t + 1].b = (uint16_t)(v + 2);
	flat_t[t + 1].c = (uint16_t)(v + 3);
	for (k = 0; k < 2; k++) {
		struct x7_tri *tr = &flat_t[t + k];
		int i1 = k ? 2 : 1, i2 = k ? 3 : 2;

		tr->flags = X7_TRI_IMAGE | X7_TRI_GLOW;	/* unshaded */
		for (int j = 0; j < 3; j++) {
			int c = j == 0 ? 0 : j == 1 ? i1 : i2;

			tr->uv[2 * j] = tuv[c][0];
			tr->uv[2 * j + 1] = tuv[c][1];
		}
	}
	*nv = v + 4;
	*nt = t + 2;
}

/* a local opening corner through the pose and the camera, lo px */
static void flat_corner(const struct frame3d_cam *c, const struct x7_pose *po,
			float scale, float lx, float ly, float out[2])
{
	float a = po->rot[1] * (float)M_PI / 180.0f;
	float cs = cosf(a), sn = sinf(a);
	float wx = po->pos[0] + lx * cs;
	float wy = po->pos[1] + ly;
	float wz = po->pos[2] - lx * sn;
	float d = c->dist - wz;

	if (!(d > 1e-3f)) {
		out[0] = out[1] = 0;
		return;
	}
	out[0] = c->cx + scale * c->ppcm * c->dist * wx / d;
	out[1] = c->cy - scale * c->ppcm * c->dist * wy / d;
}

static void flat_draw(const struct frame3d_cam *c, float x, float y, float z,
		      float yaw, float scale, const struct pic *p,
		      int sy0, int sy1, float corners[4][2])
{
	struct r3d_item it;
	struct r3d_cam rc;
	struct x7_pose pose;
	float a = (float)p->tw / (float)p->th;
	float w, h, hw, hh, r = FLAT_RAIL;
	float q[4][2];
	int nv = 0, nt = 0, k;

	/* frame3d clamps the aspect to what its model takes and crops the
	 * picture; the stand-in does the same */
	if (a < 0.5f)
		a = 0.5f;
	if (a > 2.0f)
		a = 2.0f;
	if (a > 4.0f / 3.0f) {
		w = 12.0f;
		h = 12.0f / a;
	} else {
		h = 9.0f;
		w = 9.0f * a;
	}
	hw = w * 0.5f;
	hh = h * 0.5f;
	flat_pic(&nv, &nt, hw, hh);
	{
		/* the rails stand in front of the picture: their inner edge
		 * reaches a little over it, or the perspective would show a
		 * gap of background between the two */
		const float o = 0.15f, iw = hw - o, ih = hh - o;
		const float ba[2] = { -hw - r, -hh - r };
		const float bb[2] = { hw + r, -hh - r };
		const float bc[2] = { hw + r, -ih };
		const float bd[2] = { -hw - r, -ih };
		const float ta[2] = { -hw - r, ih };
		const float tb[2] = { hw + r, ih };
		const float tc[2] = { hw + r, hh + r };
		const float td[2] = { -hw - r, hh + r };
		const float la[2] = { -hw - r, -ih };
		const float lb[2] = { -iw, -ih };
		const float lc[2] = { -iw, ih };
		const float ld[2] = { -hw - r, ih };
		const float ra[2] = { iw, -ih };
		const float rb[2] = { hw + r, -ih };
		const float rcc[2] = { hw + r, ih };
		const float rd[2] = { iw, ih };

		flat_quad(&nv, &nt, ba, bb, bc, bd, 0.8f, C_SEL);
		flat_quad(&nv, &nt, ta, tb, tc, td, 0.8f, C_SEL);
		flat_quad(&nv, &nt, la, lb, lc, ld, 0.8f, C_SEL);
		flat_quad(&nv, &nt, ra, rb, rcc, rd, 0.8f, C_SEL);
	}
	flat_m.nverts = nv;
	flat_m.ntris = nt;
	flat_m.v = flat_v;
	flat_m.t = flat_t;
	flat_m.aspect = w / h;
	flat_m.fallback = C_SEL;
	flat_m.nshell = 0;
	flat_m.shell_key = 0;
	flat_m.bmin[0] = -hw - r;
	flat_m.bmin[1] = -hh - r;
	flat_m.bmin[2] = 0.0f;
	flat_m.bmax[0] = hw + r;
	flat_m.bmax[1] = hh + r;
	flat_m.bmax[2] = 0.8f;

	memset(&pose, 0, sizeof(pose));
	pose.pos[0] = x;
	pose.pos[1] = y;
	pose.pos[2] = z;
	pose.rot[1] = yaw * 180.0f / (float)M_PI;
	memset(&rc, 0, sizeof(rc));
	rc.cyw = 1.0f;
	rc.cp = 1.0f;
	rc.dist = c->dist;
	rc.f = 1.0f;
	rc.s = c->ppcm * c->dist;
	memset(&it, 0, sizeof(it));
	it.mesh = &flat_m;
	it.cam = &rc;
	it.x = c->cx;
	it.y = c->cy;
	it.scale = scale;
	it.pose = &pose;
	it.tex = p->tex;
	it.tw = p->tw;
	it.th = p->th;
	r3d_draw(&it, sy0, sy1);

	q[0][0] = -hw; q[0][1] = -hh;	/* bottom left */
	q[1][0] = hw;  q[1][1] = -hh;	/* bottom right */
	q[2][0] = hw;  q[2][1] = hh;	/* top right */
	q[3][0] = -hw; q[3][1] = hh;	/* top left */
	for (k = 0; k < 4; k++)
		flat_corner(c, &pose, scale, q[k][0], q[k][1], corners[k]);
}

/* ------------------------------------------------------------ the frame */

/* "Now", "12 minutes ago", "2 hours ago", "3 days ago": plurals, so each
 * language says 1 and 5 its own way */
static void fmt_ago(char *dst, size_t n, long long saved)
{
	struct tm tm;
	long long now, s;

	sysclock_now(&tm);
	now = (long long)mktime(&tm);
	s = now - saved;
	if (saved <= 0 || s < 60)
		snprintf(dst, n, "%s", T("Now"));
	else if (s < 3600) {
		long m = s < 90 ? 1 : (long)((s + 30) / 60);

		/* plurals of their own: the Battery page's "%d min ago" is a
		 * T() key, and one key cannot be both */
		snprintf(dst, n, i18n_ntr("%d minutes ago", m), (int)m);
	} else if (s < 86400) {
		long h = (long)((s + 1800) / 3600);

		snprintf(dst, n, i18n_ntr("%d hours ago", h), (int)h);
	} else
		snprintf(dst, n, i18n_ntr("%d days ago", (long)((s + 43200) / 86400)),
			 (int)((s + 43200) / 86400));
}

/* ------------------------------------------------------- the cartridge */

/* A: the game's own cartridge (its system's media, its colour and label)
 * slides out of the framed picture - out of the opening's middle,
 * growing towards the viewer and rising - before launch_position() runs
 * the usual launch (the cartridge into the console). It has a camera of
 * its own (the Game page's: yaw 18, pitch 8), so the depth buffer always
 * puts it in front of the frames: it comes out of the picture. A game
 * with no model (or not listed) shows no cartridge; the slide still
 * takes its time. */

static void draw_cart(const struct pic *p, int y0, int y1)
{
	struct x7_system *s;
	struct r3d_item it;
	float e = ease_foli(pick_t);
	float ox, oy, pts[8 * 3];
	int k;

	if (p->sys < 0 || p->game < 0 || !foc_ok)
		return;
	s = games_model(p->sys);
	if (!s || !s->media.nverts)
		return;
	if (cart_cam_sys != p->sys) {
		for (k = 0; k < 8; k++) {
			pts[k * 3] = (k & 1) ? s->media.bmax[0] : s->media.bmin[0];
			pts[k * 3 + 1] = (k & 2) ? s->media.bmax[1] : s->media.bmin[1];
			pts[k * 3 + 2] = (k & 4) ? s->media.bmax[2] : s->media.bmin[2];
		}
		r3d_fit(&cart_cam, 18, 8, pts, 8, 133, 99);
		cart_cam_sys = p->sys;
	}
	/* the opening's middle on the screen */
	ox = (foc_corners[0][0] + foc_corners[2][0]) * 0.5f;
	oy = (foc_corners[0][1] + foc_corners[2][1]) * 0.5f;
	memset(&it, 0, sizeof(it));
	it.mesh = &s->media;
	it.cam = &cart_cam;
	it.x = ox;
	it.y = oy - 34.0f * e;
	it.scale = 0.15f + 0.85f * e;
	views_game_look(&it, p->sys, p->game);
	it.tex = games_label(p->sys, p->game, &it.tw, &it.th);
	if (!it.tex && games_label_state(p->sys, p->game) == 0 &&
	    games_label_load(p->sys, p->game) == 1)
		it.tex = games_label(p->sys, p->game, &it.tw, &it.th);
	if (!it.tex)
		it.tex = r3d_default_label(&it.tw, &it.th);
	r3d_draw(&it, y0, y1);
#ifdef X7_HEADLESS
	/* once a pick: the cartridge was drawn */
	if (!cart_logged)
		fprintf(stderr, "x7fe: switcher cart %s\n", p->pos.key);
#endif
	cart_logged = 1;
}

/* The framed pictures into lo, within the dirty rows: frame.c's render()
 * has cleared them (the page colour, the depth) and calls this in place of
 * Home's 3D, which is not drawn under the switcher at all; it flushes the
 * glass and doubles the rows itself afterwards. Only the frames that reach
 * the screen are drawn (the arc's next one either side, and the one
 * coming in during a move). */
void switcher_draw_lo(int dy0, int dy1)
{
	int i, y0 = dy0 < SW_Y0 ? SW_Y0 : dy0, y1 = dy1 > 240 ? 240 : dy1;
#ifdef X7_HEADLESS
	int ndrawn = 0;
#endif

	if (!is_open || y0 >= y1)
		return;
	sw_camera();
	foc_ok = 0;
	for (i = 0; i < npics; i++) {
		float x, y, z, yaw, scale, corners[4][2], bottom;

		if (fabsf((float)i - focus_pos) > SW_VIEW)
			continue;
		slot_place(i, &x, &y, &z, &yaw, &scale);
		if (frame_ok) {
			struct frame3d_item it;

			memset(&it, 0, sizeof(it));
			it.x = x;
			it.y = y;
			it.z = z;
			it.yaw = yaw;
			it.pitch = 0.0f;
			it.scale = scale;
			it.aspect = (float)pics[i].tw / (float)pics[i].th;
			it.pic = pics[i].tex;
			it.pw = pics[i].tw;
			it.ph = pics[i].th;
			frame3d_place(&cam, &it);
			memcpy(corners, it.corners, sizeof(corners));
			bottom = (float)it.bbox[3];
			/* the focused one's place whether or not its rows are
			 * drawn: the title under it is placed by it, and a
			 * frame whose dirty rows reach the title but not the
			 * frame (a toast fading) must put it where it was */
			if (i == focus) {
				memcpy(foc_corners, corners, sizeof(foc_corners));
				foc_bottom = bottom;
				foc_ok = 1;
			}
			/* off the screen (or off these rows): not drawn */
			if (it.bbox[2] <= it.bbox[0] || it.bbox[3] <= y0 ||
			    it.bbox[1] >= y1)
				continue;
			frame3d_draw_placed(&cam, &it, y0, y1);
		} else {
			flat_draw(&cam, x, y, z, yaw, scale, &pics[i],
				  y0, y1, corners);
			bottom = (corners[0][1] > corners[1][1] ?
				  corners[0][1] : corners[1][1]) +
				 FLAT_RAIL * cam.ppcm * scale;
			if (i == focus) {
				memcpy(foc_corners, corners, sizeof(foc_corners));
				foc_bottom = bottom;
				foc_ok = 1;
			}
		}
#ifdef X7_HEADLESS
		/* once a picture: the frame it is drawn in takes its shape */
		if (!pics[i].drawn)
			fprintf(stderr, "x7fe: switcher frame %s %s aspect=%.3f\n",
				pics[i].pos.key, frame_ok ? "3d" : "flat",
				(double)((float)pics[i].tw / (float)pics[i].th));
#endif
		pics[i].drawn = 1;
#ifdef X7_HEADLESS
		ndrawn++;
#endif
	}
	if (picking)
		draw_cart(&pics[focus], y0, y1);
#ifdef X7_HEADLESS
	/* the test build, asked: what each drawing of the frames cost */
	if (getenv("X7FE_SWITCHER_TRACE"))
		fprintf(stderr, "x7fe: switcher lo rows %d-%d frames=%d\n",
			y0, y1, ndrawn);
#endif
}

void switcher_draw(void)
{
	static const char *const letters[] = { HINT_DPAD_H, "B", "A" };
	static const char *const labels[] = { N_("MOVE"), N_("BACK"),
					      N_("RESUME") };
	char name[160], ago[64];

	if (!is_open)
		return;
	/* under the caller's clip (the dirty rows): text drawn again over
	 * itself would thicken its edges */
	{
		int ty = 380;

		/* under the focused frame's moulding, not on it */
		if (foc_ok)
			ty = (int)(foc_bottom * 2.0f) + 12;
		if (ty < 280)
			ty = 280;
		if (ty > 404)
			ty = 404;
		gfx_text_fit(name, sizeof(name), 20, 560, pics[focus].name);
		gfx_text_center(320, ty, 20, C_INK, name);
		fmt_ago(ago, sizeof(ago), pics[focus].pos.saved);
		gfx_text_center(320, ty + 30, 15, C_INK2, ago);
	}
	draw_hints(letters, labels, 3);
}

/* ------------------------------------------------------------- the keys */

static void focus_changed(void)
{
	if (motion_level() == MOTION_MAX)
		focus_pos = (float)focus;
	force_next_full = 1;
	ui_seq++;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: switcher focus %s\n", pics[focus].pos.key);
#endif
}

/* the pick is over: the game goes to launch_position(), which runs the
 * usual launch. The pictures go first: a game needs nearly all of the
 * memory */
static void pick_done(void)
{
	struct position pos = pics[focus].pos;
	/* the Games tab lists it: a refused start is the launch's to
	 * explain (an unsupported game, the play time over, a game already
	 * running, a port's missing files), never "gone" */
	int listed = pics[focus].game >= 0;

	picking = 0;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: switcher pick %s|%s\n", pos.folder, pos.entry);
#endif
	switcher_close();
	/* a game no longer on the card (its record outlived it): say so,
	 * Home stays */
	if (launch_position(pos.folder, pos.entry) && !listed &&
	    state == ST_HOME)
		set_toast(T("This game is no longer on the card"));
}

int switcher_key(int key)
{
	if (!is_open) {
		/* FN held on Home: another button ends "alone" - also one
		 * that comes before the tick has seen FN at all (the same
		 * frame): the hold starts here then, not alone */
		if (input_fn_held()) {
			if (fn_since < 0)
				fn_since = now_ms();
			fn_alone = 0;
		}
		return 0;
	}
	if (picking)
		return 1;
	switch (rtl_key_side(key)) {
	case K_LEFT:
		if (focus > 0) {
			focus--;
			focus_changed();
		}
		break;
	case K_RIGHT:
		if (focus < npics - 1) {
			focus++;
			focus_changed();
		}
		break;
	case K_A:
		pick_t = 0.0f;
		picking = 1;
		cart_logged = 0;
		force_next_full = 1;
		ui_seq++;
		if (motion_level() == MOTION_MAX) {
			pick_t = 1.0f;
			pick_done();
		}
		break;
	case K_B:
		switcher_close();
		break;
	default:
		break;
	}
	return 1;
}

/* ------------------------------------------------------------ the frame */

void switcher_tick(long long now)
{
	float dt;
	int moving = 0;

	dt = last_ms > 0 && now > last_ms ?
	     (float)(now - last_ms) / 1000.0f : 0.0f;
	if (dt > 0.1f)
		dt = 0.1f;
	last_ms = now;
	if (!is_open) {
		/* FN held alone on Home opens it (no panel over Home, and
		 * never over the X7DATA repair question: Home's state, the
		 * card not checked, every button the question's) */
		if (state != ST_HOME || panel || repair_open ||
		    !input_fn_held() || fn_block) {
			if (!input_fn_held()) {
				fn_since = -1;
				fn_alone = 0;
				fn_block = 0;
			}
			return;
		}
		if (fn_since < 0) {
			fn_since = now;
			fn_alone = 1;
		}
		/* FN + VOL is the brightness (x7-hwmon's, the frontend never
		 * sees VOL): its pill coming up means FN is not alone */
		{
			int oy0, oy1;

			if (overlay_shown_rows(&oy0, &oy1))
				fn_alone = 0;
		}
		if (fn_alone && now - fn_since >= SW_HOLD_MS) {
			fn_block = 1;
			switcher_open();
			/* nothing to show: say so once, or the hold looks
			 * like a button that does nothing (the feature is
			 * found by a hold in a game first) */
			if (!is_open && sysconf_get_bool(SC_GAME_SWITCHER, 1))
				set_toast(T("No saved positions yet. In a game, hold FN for 3 seconds."));
		}
		return;
	}
	if (open_t < 1.0f) {
		open_t += dt * motion_speed() / SW_OPEN_S;
		if (open_t > 1.0f)
			open_t = 1.0f;
		moving = 1;
	}
	if (picking) {
		pick_t += dt * motion_speed() / SW_PICK_S;
		if (pick_t >= 1.0f) {
			pick_t = 1.0f;
			pick_done();
			return;
		}
		moving = 1;
	}
	if (glide_step(&focus_glide, &focus_pos, (float)focus,
		       (double)dt * (double)motion_speed(), EASE_SCROLL))
		moving = 1;
	/* the floating bob moves every frame unless Reduce motion Max (or
	 * nobody is looking: the screen dimmed) */
	if (motion_float() > 0.0f && !display_dimmed())
		moving = 1;
	if (moving) {
		force_next_full = 1;
		ui_seq++;
	}
}
