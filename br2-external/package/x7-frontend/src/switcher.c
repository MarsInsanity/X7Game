// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * switcher - the Game Switcher, see switcher.h and docs/GAME-SWITCHER.md.
 *
 * FN held alone on Home opens it over Home (a tap of FN does nothing
 * new), or launch.c asks for it on the way back from a game left with
 * the 3 s FN hold (switcher_open). The saved positions are an arc of
 * framed pictures, the newest first, the focused one in front and
 * whole: Left/Right move the arc, B closes it, Y removes the focused one
 * after asking, A drops the frames off the screen while the game's
 * cartridge pops up out of its frame, and hands the game to
 * launch_position() (docs/GAME-SWITCHER.md, "The switcher's UI"). On the
 * way back from a game it opens the other way round: the return stage's
 * cartridge drops back behind its picture while the frames rise into
 * place. Every key plays the UI's sound for what it did (sfx.c).
 *
 * The frames are frame3d's (the model with the .x7th picture in its
 * opening, drawn into the 320x240 lo buffer and doubled as usual); the
 * names and hints are the flat UI over them. When the model cannot be
 * loaded a flat frame stands in, at the same place and size.
 *
 * How many it shows is a setting (sysconf_gs_games()). Only the pictures
 * round the focus are in memory (pics_near()), and a game is looked up in its
 * system's list once the focus is on it or beside it (games_near()): all of
 * them at the opening would be 15 MB and many seconds of reading.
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
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "arcadedb.h"
#include "blend.h"
#include "dialog.h"
#include "display.h"
#include "ease.h"
#include "frame3d.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "input.h"
#include "launch.h"
#include "frameclock.h"
#include "mirror.h"
#include "motion.h"
#include "overlay.h"
#include "page.h"
#include "positions.h"
#include "r3d.h"
#include "scenes.h"
#include "security.h"
#include "sfx.h"
#include "switcher.h"
#include "sysclock.h"
#include "sysconf.h"
#include "theme.h"
#include "toast.h"
#include "usbxfer.h"
#include "views.h"

/* FN held alone this long on Home opens it. Long enough for FN + VOL (the
 * brightness, x7-hwmon's): its pill shows within 0.1 s of the VOL press,
 * and that ends the hold, so VOL may come up to about 0.7 s after FN */
#define SW_HOLD_MS	800
/* The open and the close are the dialogs' (dialog.c): 150 ms, the open
 * decelerating, the close accelerating; Reduce motion Mild halves them,
 * Max has none. The pictures rise a little and grow into place, as a
 * dialog's card scales in. */
#define SW_OPEN_S	0.15f
#define SW_RISE		2.5f	/* cm the pictures come up by */
#define SW_GROW		0.10f	/* and the scale they grow by */
/* A: the game's cartridge pops out of the focused picture into the Game
 * page's centre (scenes_cart_item(): where the launch starts) while the
 * frames drop off the bottom of the screen; Mild halves it, Max has none
 * (the launch at once). The drop is the slide down of Home's consoles on
 * A (scenes.c, build_home_off): ease-in over 0.35 s, the centre first and
 * the sides 0.05 s later. */
#define SW_PICK_S	0.45f	/* the cartridge's pop: the whole pick */
#define SW_DROP_S	0.35f	/* a frame's drop */
#define SW_DROP_LAG	0.05f	/* the sides' delay, per place (up to 1) */
#define SW_DROP		32.0f	/* cm the frames fall: off the screen */
/* the way back from a game (switcher_open_game): where the return stage
 * would bring the Game page back (scenes.c, R_CAR: ease-out, 0.40 s), the
 * frames rise from below instead - the drop mirrored, the sides first -
 * and the cartridge drops from above the screen back into its picture */
#define SW_ARRIVE_S	0.40f
/* Y's removal: the frames after the gap slide over (the house scroll) */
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

/* the pictures are read this near the focus while nothing moves (in a move
 * only what comes into view, SW_VIEW), and given back this far from it */
#define SW_NEAR		3.5f
#define SW_FAR		5.5f
/* the games beside the focus are looked up this long after the last move: no
 * button is read while a system's list is */
#define SW_REST_S	0.3f

#define PIC_MAX_PIX	(320 * 240)	/* the picture bound, pixels */
#define PIC_HDR		8
#define PIC_MIN		16		/* each side at least */

struct pic {
	struct position pos;
	uint16_t *tex;			/* the .x7th pixels, RGB565; NULL: not
					   read (now), its frame is empty */
	int tw, th;
	int bad;			/* they could not be read: no new try */
	/* 1: the raw framebuffer's pixels are not square: show the whole
	 * picture stretched into a 4:3 opening (not centre-cropped) */
	int stretch;
	int looked;			/* find_game() was here */
	int sys, game;			/* where the Games tab lists it, or -1 */
	char dir[G_KEY_MAX + 1];	/* ... in the folder of that path: game
					   is its place in that folder's list
					   (games_dir_goto() before it is used) */
	char name[128];			/* what the Games tab calls it */
	int drawn;			/* its frame was drawn once (the log) */
	float phase;			/* its own bob (kept when the arc
					   closes a gap) */
	float slide;			/* places it is still to slide over to
					   its place (a removed neighbour's
					   gap), eases to 0 */
};

static void pic_stretch_init(struct pic *p);

_Static_assert(SC_GS_GAMES_MAX <= POS_MAX, "every game has its place");
static struct pic pics[POS_MAX];
static int npics;
static int is_open;
static int focus;
static float focus_pos;			/* eases to focus */
static struct glide focus_glide;
static float open_t;			/* 0..1, the pictures rising in */
static float close_t;			/* 0..1, the pictures going (B) */
static int closing;
static float pick_t;			/* 0..1, the frames dropping, the
					   cartridge popping out */
static int picking;
static int cart_front;			/* the cartridge is drawn in front
					   (clear of the focused frame) */
static int pick_shown;			/* a frame at pick_t 1 was drawn */
/* where the pop starts: the focused opening when A was pressed (its
 * centre and height, lo px); pick_from 0: it was never drawn */
static float pick_cx, pick_cy, pick_ow, pick_oh;
static int pick_from;
static float arrive_t;			/* 0..1, back from a game: the
					   frames rising, the cartridge
					   going into its picture */
static int arriving;
static int arrive_cart;			/* the focused picture is the game
					   just left: its cartridge comes */
/* Y: "Remove <game> from the Game Switcher?" */
static struct dlg rm_dlg;
static int rm_open;
static char rm_title[300];
/* the gap a removed picture left: the ones after it slide over one place
 * (the house scroll's time and curve); gap_t 1: closed */
static int gap_at = -1;
static float gap_t = 1.0f;
static long long last_ms;
static float bob_s;			/* the floating's clock: a list that
					   took long to read is no jump */
static float rest_s;			/* since the last move */
static struct frame3d_cam cam;
static int cam_ok;
static int frame_ok;			/* the frame model is loaded */
static float foc_corners[4][2];		/* the focused opening, lo px */
static int foc_ok;
static float foc_bottom;		/* the focused frame's lowest lo row */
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
 * (malloc'd, the caller frees; out NULL: only its size), -1. */
static int pic_load(const char *path, uint16_t **out, int *ow, int *oh)
{
	unsigned char hdr[PIC_HDR];
	struct stat st;
	uint16_t *px;
	size_t want, got = 0;
	int fd, w, h;

	/* O_NONBLOCK: a FIFO would block the open; refused below */
	fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	if (fd < 0)
		return -1;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) ||
	    st.st_size < (off_t)(PIC_HDR + PIC_MIN * PIC_MIN * 2) ||
	    st.st_size > (off_t)(PIC_HDR + PIC_MAX_PIX * 2))
		goto bad;
	if (!out)		/* the head alone: nothing read ahead */
		posix_fadvise(fd, 0, 0, POSIX_FADV_RANDOM);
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
	*ow = w;
	*oh = h;
	if (!out) {
		close(fd);
		return 0;
	}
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
	return 0;
bad:
	close(fd);
	return -1;
}

/* The nearest picture that is not there yet is read, one a call, and those
 * far off are given back. rest: nothing moves, so the next ones, too - a move
 * finds them there. 1 when one was read */
static int pics_near(int rest)
{
	float most = rest ? SW_NEAR : SW_VIEW;
	struct pic *p = NULL;
	char path[700];
	int i;

	for (i = 0; i < npics; i++) {
		float d = fabsf((float)i - focus_pos);

		if (d > SW_FAR) {
			free(pics[i].tex);
			pics[i].tex = NULL;
		} else if (d < most && !pics[i].tex && !pics[i].bad) {
			most = d;
			p = &pics[i];
		}
	}
	if (!p)
		return 0;
	positions_thumb_path(&p->pos, path, sizeof(path));
	p->bad = pic_load(path, &p->tex, &p->tw, &p->th) != 0;
#ifdef X7_HEADLESS
	{
		int have = 0;

		for (i = 0; i < npics; i++)
			have += pics[i].tex != NULL;
		fprintf(stderr, "x7fe: switcher read %s%s have=%d\n",
			p->pos.key, p->bad ? " failed" : "", have);
	}
#endif
	return 1;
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
	/* a PICO-8 cart picture: both extensions off (games.c) */
	if (l > 3 && !strcasecmp(base + l, ".png") &&
	    !strncasecmp(base + l - 3, ".p8", 3))
		l -= 3;
	if (l >= n)
		l = n - 1;
	memcpy(dst, base, l);
	dst[l] = 0;
}

/* The game as the Games tab lists it (launch_position() finds it the
 * same way): its shown system, its place in that list and its name, so
 * the switcher says what the Games tab says and the pick can show the
 * game's own cartridge. -1 in sys/game when it is not listed. wait 0: only
 * when that system's list is in memory already - to read one can take a
 * second */
static void find_game(struct pic *p, int wait)
{
	char prev[G_KEY_MAX + 1];
	const struct ggame *list;
	int i, g, n = 0;

	if (p->looked)
		return;
	for (i = 0; i < games_nshown(); i++) {
		const struct gsystem *s = games_get(i);

		if (s && !strcmp(s->folder, p->pos.folder))
			break;
	}
	if (!wait && i < games_nshown() && !games_loaded(i))
		return;
	p->looked = 1;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: switcher look %s\n", p->pos.key);
#endif
	if (i >= games_nshown())
		return;
	list = games_list(i, &n);
	if (!list)
		return;
	/* the game may be in a folder of the system: its place is in that
	 * folder's list; the folder the system had open stays open */
	snprintf(prev, sizeof(prev), "%s", games_dir_path(i));
	g = games_find(i, p->pos.entry);
	if (g >= 0) {
		list = games_list(i, &n);
		p->sys = i;
		p->game = g;
		snprintf(p->dir, sizeof(p->dir), "%s", games_dir_path(i));
		if (list[g].name[0])
			snprintf(p->name, sizeof(p->name), "%s",
				 list[g].name);
	}
	games_dir_goto(i, prev);
}

/* The focused picture's game, then the one on either side of it, is looked
 * up, one a call; 1 when one was */
static int games_near(void)
{
	static const int at[] = { 0, 1, -1 };
	int k;

	for (k = 0; k < 3; k++) {
		int i = focus + at[k];

		if (i >= 0 && i < npics && !pics[i].looked) {
			find_game(&pics[i], 1);
			return 1;
		}
	}
	return 0;
}

/* the folder the picture's game is listed in is the open one, so its place
 * (p->game) is the right index */
static void pic_folder(const struct pic *p)
{
	if (p->sys >= 0 && p->game >= 0)
		games_dir_goto(p->sys, p->dir);
}

/* back: 1 on the way back from a game (the arrival, not the open) */
static void open_at(const char *folder, const char *entry, int back);

void switcher_open(void)
{
	open_at(NULL, NULL, 0);
}

void switcher_open_game(const char *folder, const char *entry)
{
	open_at(folder, entry, 1);
}

/* the place can be shown: child mode allows its game and its picture can
 * be read (only its head: the frame's shape). 0 ok */
static int place_shape(const struct position *pos, int *w, int *h)
{
	char path[700];

	/* child mode: a game it does not allow is skipped, not deleted - its
	 * position stays for the parent */
	if (sec_child_on() && !sec_game_visible(pos->folder, pos->entry))
		return -1;
	positions_thumb_path(pos, path, sizeof(path));
	return pic_load(path, NULL, w, h);
}

/* positions_list_where()'s: a place the switcher can show */
static int place_ok(const struct position *pos, void *ctx)
{
	int w, h;

	(void)ctx;
	return !place_shape(pos, &w, &h);
}

/* A frame for the place <pos>: the next one - or with left, the game just
 * left, the last one when there is no more room */
static void pic_add(const struct position *pos, int left)
{
	int max = sysconf_gs_games(), w, h;
	struct pic *p = &pics[npics < max ? npics : max - 1];

	if (npics == max && !left)
		return;
	if (place_shape(pos, &w, &h))
		return;		/* not allowed, or no picture: no frame */
	memset(p, 0, sizeof(*p));
	p->pos = *pos;
	p->tw = w;
	p->th = h;
	p->phase = (float)(p - pics) * 0.8f;
	p->sys = p->game = -1;
	game_name(&p->pos, p->name, sizeof(p->name));
	pic_stretch_init(p);
	if (npics < max)
		npics++;
	if (left) {
		focus = (int)(p - pics);
		arrive_cart = 1;
	}
}

static void open_at(const char *folder, const char *entry, int back)
{
	struct position pos[POS_MAX];
	int i, n;

	if (is_open)
		return;
	/* back from a game: the FN press that left it is spent, also when
	 * nothing opens here - still held, it must not open the switcher
	 * again (or say there are no positions) after the hold time */
	if (back) {
		fn_since = -1;
		fn_alone = 0;
		fn_block = 1;
	}
	/* over Home only: never over the X7DATA repair question (Home's
	 * state, but the card is not checked yet and the question owns
	 * every button), the lock or a page */
	if (state != ST_HOME || repair_open || panel || usbx_open())
		return;
	if (!sysconf_get_bool(SC_GAME_SWITCHER, 1))
		return;
	n = positions_list_where(pos, POS_MAX, place_ok, NULL);
	npics = focus = arrive_cart = 0;
	/* the game just left: that one first, not whichever record's saved=
	 * is the newest (a clock set back would put another first, or this
	 * one past the last place: it takes that one then). Not among them
	 * (its picture would not load): the newest, and the arrival brings no
	 * cartridge - the one the stage lifted is not that game's */
	for (i = 0; i < n; i++)
		pic_add(&pos[i], folder && entry &&
				 !strcmp(pos[i].folder, folder) &&
				 !strcmp(pos[i].entry, entry));
	/* (behind the POS_MAX newest places it can show it is not in the
	 * list) */
	if (n == POS_MAX && folder && entry && !arrive_cart &&
	    !positions_get(folder, entry, &pos[0]))
		pic_add(&pos[0], 1);
	if (!npics)
		return;
	is_open = 1;
	focus_pos = (float)focus;
	/* what its first frame shows; the rest while it is open
	 * (switcher_tick()) */
	find_game(&pics[focus], 1);
	while (pics_near(0))
		;
	bob_s = rest_s = 0.0f;
	memset(&focus_glide, 0, sizeof(focus_glide));
	/* from a game the arrival stands in for the open (Max: neither) */
	arriving = back && motion_level() != MOTION_MAX;
	arrive_t = arriving ? 0.0f : 1.0f;
	open_t = motion_level() == MOTION_MAX || arriving ? 1.0f : 0.0f;
	close_t = 0.0f;
	closing = 0;
	pick_t = 0.0f;
	picking = 0;
	cart_front = 0;
	cart_logged = 0;
	foc_ok = 0;		/* no opening of an earlier open is used */
	rm_open = 0;
	gap_at = -1;
	gap_t = 1.0f;
	cam_ok = 0;
	frame_ok = frame3d_load() == 0;
	/* it opens as the other overlays do: their sound (whether a key or
	 * the hold opened it, or the way back from a game) */
	sfx_play(SFX_OPEN);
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
	if (arriving)
		fprintf(stderr, "x7fe: switcher arrive\n");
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
	arriving = 0;
	closing = 0;
	rm_open = 0;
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

/* how long one of the switcher's moves takes with Reduce motion: as
 * designed (Off), half (Mild), none (Max: 0, done in its first frame) */
static float sw_dur(float off_s)
{
	if (motion_level() == MOTION_MAX)
		return 0.0f;
	return motion_level() == MOTION_MILD ? off_s * 0.5f : off_s;
}

/* one of the switcher's clocks on by dt (0..1, sw_dur() long); 1 when it
 * has reached its end */
static int advance(float *t, float off_s, float dt)
{
	float d = sw_dur(off_s);

	*t = d > 0.0f ? *t + dt / d : 1.0f;
	if (*t >= 1.0f) {
		*t = 1.0f;
		return 1;
	}
	return 0;
}

/* B: the pictures go as they came (the close plays, then Home) */
static void begin_close(void)
{
	sfx_play(SFX_BACK);
	closing = 1;
	close_t = 0.0f;
	if (sw_dur(SW_OPEN_S) <= 0.0f)
		switcher_close();
	force_next_full = 1;
	ui_seq++;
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
	float o = (float)i - focus_pos + pics[i].slide;
	float t = fabsf(o);
	float lt = t > SW_VIEW ? SW_VIEW : t;
	/* in: the dialogs' decelerate; out (B): its mirror, accelerating */
	float e = 1.0f - (1.0f - open_t) * (1.0f - open_t);
	/* right to left the arc runs the other way on the screen, as the
	 * carousels do (docs/RTL-PLAN.md 1.2): the next picture comes in
	 * from the left */
	float side = rtl_on() ? -1.0f : 1.0f;

	if (closing)
		e *= 1.0f - close_t * close_t;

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
	*y += SW_BOB * sinf(bob_s * 1.3f + pics[i].phase) * motion_float();
	/* coming up (and going): from a little lower and smaller */
	*y -= (1.0f - e) * SW_RISE;
	*scale *= 1.0f - SW_GROW + SW_GROW * e;
	/* A: every frame drops off the bottom of the screen as Home's
	 * consoles do on A: ease-in, the focused one first, the sides a
	 * little later */
	if (picking) {
		float s = pick_t * SW_PICK_S - SW_DROP_LAG * (lt < 1.0f ? lt : 1.0f);
		float p = s <= 0.0f ? 0.0f : s >= SW_DROP_S ? 1.0f : s / SW_DROP_S;

		*y -= SW_DROP * p * p;
	}
	/* back from a game: the drop mirrored - they rise from below the
	 * screen, decelerating (the Game page's return), the sides first and
	 * the focused one last */
	if (arriving) {
		float d = SW_DROP_LAG * (1.0f - (lt < 1.0f ? lt : 1.0f));
		float s = arrive_t * SW_ARRIVE_S - d;
		float span = SW_ARRIVE_S - SW_DROP_LAG;
		float p = s <= 0.0f ? 0.0f : s >= span ? 1.0f : s / span;

		*y -= SW_DROP * (1.0f - p) * (1.0f - p);
	}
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

/* Neo Geo sets also live in the Arcade and FB Alpha folders (systems.txt):
 * ask the arcade table whether this set belongs to that core. A retained
 * position may no longer be in the Games tab's list (find_game() then left
 * sys/game at -1), so go by the position's own folder and entry, not by a
 * list lookup that would miss it. */
static int pic_neogeo_game(const struct pic *p)
{
	struct arcade_info a;
	char set[32];

	if (strcmp(p->pos.folder, "mame") && strcmp(p->pos.folder, "fbneo"))
		return 0;
	return !arcadedb_set_of(p->pos.entry, set, sizeof(set)) &&
	       !arcadedb_find("fbalpha2012_neogeo", set, &a);
}

/* Several classic systems render to pixels that are not square: PSX
 * (640x240, 512x240, 368x240 - pcsx4all and pcsx_remipsed alike), SNES
 * (256x224), Mega Drive / Genesis, PC Engine and Neo Geo (320x224) all
 * display as 4:3. Their frame is 4:3 and the whole raw picture is
 * stretched into it, not centre-cropped (docs/GAME-SWITCHER.md). Done
 * once per picture at open, from the position's folder and entry alone: a
 * game no longer in the card's lists is still framed right. */
static void pic_stretch_init(struct pic *p)
{
	static const char *const four3[] = {
		/* i18n: no */
		"psx", "snes", "megadrive", "segacd", "sega32x",
		/* i18n: no */
		"pcengine", "pcenginecd", "neogeo", NULL
	};
	int i;

	for (i = 0; four3[i]; i++)
		if (!strcmp(p->pos.folder, four3[i])) {
			p->stretch = 1;
			return;
		}
	p->stretch = pic_neogeo_game(p);
}

static float pic_aspect(const struct pic *p)
{
	return p->stretch ? 4.0f / 3.0f : (float)p->tw / (float)p->th;
}

/* the stand-in's opening, half its width and height, cm: frame3d clamps
 * the aspect to what its model takes and crops the picture; the stand-in
 * does the same */
static void flat_half(const struct pic *p, float *hw, float *hh)
{
	float a = pic_aspect(p);

	if (a < 0.5f)
		a = 0.5f;
	if (a > 2.0f)
		a = 2.0f;
	if (a > 4.0f / 3.0f) {
		*hw = 6.0f;
		*hh = 6.0f / a;
	} else {
		*hh = 4.5f;
		*hw = 4.5f * a;
	}
}

static void flat_draw(const struct frame3d_cam *c, float x, float y, float z,
		      float yaw, float scale, const struct pic *p,
		      int sy0, int sy1, float corners[4][2])
{
	struct r3d_item it;
	struct r3d_cam rc;
	struct x7_pose pose;
	float w, h, hw, hh, r = FLAT_RAIL;
	float q[4][2];
	int nv = 0, nt = 0, k;

	flat_half(p, &hw, &hh);
	w = hw * 2.0f;
	h = hh * 2.0f;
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
	it.stretch_picture = p->stretch;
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

/* A: the game's own cartridge (its system's media, its colour, label and
 * floating) pops up out of the focused frame - from behind its picture,
 * out over its top - while the frames drop off the screen, and comes down
 * into exactly where the launch stage starts (scenes_cart_item(): the Game
 * page's centred cartridge, which the launch then lifts off and inserts),
 * so launch_position() goes on from it without a jump. It hops: fast up at
 * first, highest a third of the way, then easing down to a stop.
 *
 * Back from a game it goes the other way: from above the screen, where the
 * return stage's cartridge rose to (the Game page's centred cartridge
 * OUT_Y up, scenes.c), it drops behind the focused picture as that rises
 * into place, and is put away in it.
 *
 * Its camera is the Game page's, not the frames', so their depths cannot
 * be compared: the order does it. While the focused frame covers it, the
 * cartridge is drawn first and the frames over it (behind); on A, once it
 * is clear of the frame, after them (in front, and from then on). A game
 * with no model (or not listed) shows no cartridge; the frames still take
 * their time. */
#define CART_IN		0.8f	/* its height in the frame, of the opening's:
				   wholly behind the picture */
#define CART_HOP	48.0f	/* lo px it hops up by, at the highest */
#define CART_TOP	(-200.0f) /* lo px above its place: off the screen
				   (scenes.c's OUT_Y) */

/* the hop: 0 at both ends, 1 at u = 1/3, still at the end (it lands
 * without a bump into the launch's lift-off) */
static float hop(float u)
{
	return 6.75f * u * (1.0f - u) * (1.0f - u);
}

/* an opening's centre, width and height, lo px, from its corners (bottom
 * left, bottom right, top right, top left) */
static void opening_of(float c[4][2], float *cx, float *cy, float *w,
		       float *h)
{
	*cx = (c[0][0] + c[1][0] + c[2][0] + c[3][0]) * 0.25f;
	*cy = (c[0][1] + c[1][1] + c[2][1] + c[3][1]) * 0.25f;
	*w = ((c[1][0] - c[0][0]) + (c[2][0] - c[3][0])) * 0.5f;
	*h = ((c[0][1] - c[3][1]) + (c[1][1] - c[2][1])) * 0.5f;
}

/* the focused opening where it comes to rest (its place once arrived, the
 * bob as it is now), lo px: centre, width and height; 0 ok, -1. Placed
 * before the frames are (frame3d_place() keeps the last placing for the
 * drawing that follows it) */
static int rest_opening(float *cx, float *cy, float *w, float *h)
{
	float x, y, z, yaw, scale, c[4][2];
	int was = arriving;

	arriving = 0;
	slot_place(focus, &x, &y, &z, &yaw, &scale);
	arriving = was;
	if (frame_ok) {
		struct frame3d_item it;

		memset(&it, 0, sizeof(it));
		it.x = x;
		it.y = y;
		it.z = z;
		it.yaw = yaw;
		it.scale = scale;
		it.aspect = pic_aspect(&pics[focus]);
		it.stretch_picture = pics[focus].stretch;
		if (frame3d_place(&cam, &it))
			return -1;
		memcpy(c, it.corners, sizeof(c));
	} else {
		struct x7_pose po;
		float hw, hh;

		memset(&po, 0, sizeof(po));
		po.pos[0] = x;
		po.pos[1] = y;
		po.pos[2] = z;
		po.rot[1] = yaw * 180.0f / (float)M_PI;
		flat_half(&pics[focus], &hw, &hh);
		flat_corner(&cam, &po, scale, -hw, -hh, c[0]);
		flat_corner(&cam, &po, scale, hw, -hh, c[1]);
		flat_corner(&cam, &po, scale, hw, hh, c[2]);
		flat_corner(&cam, &po, scale, -hw, hh, c[3]);
	}
	opening_of(c, cx, cy, w, h);
	return 0;
}

/* the scale at which the cartridge (end: its place in the Game page, its
 * bbox taken) is frac of an opening w x h lo px: its height, or its width
 * when that is the narrower fit (a tall picture: it stays within it) */
static float cart_scale_in(const struct r3d_item *end, float w, float h,
			   float frac)
{
	float bw = (float)(end->bbox[2] - end->bbox[0]);
	float bh = (float)(end->bbox[3] - end->bbox[1]);
	float f;

	if (bw < 1.0f || bh < 1.0f || w < 1.0f || h < 1.0f)
		return end->scale * frac;
	f = h / bh < w / bw ? h / bh : w / bw;
	return end->scale * frac * f;
}

/* the cartridge's item at this moment of the pick or the arrival; 0 ok,
 * -1 none (no model, or it is put away in its picture). Its x, y are where
 * its box's centre lands (r3d.h), so it is placed by the opening's. */
static int cart_item(struct r3d_item *it, const struct pic *p)
{
	struct r3d_item end;

	if (p->sys < 0 || p->game < 0)
		return -1;
	pic_folder(p);
	/* the label, if it is on the card: the launch shows it too */
	if (!games_label(p->sys, p->game, &end.tw, &end.th) &&
	    games_label_state(p->sys, p->game) == 0)
		games_label_load(p->sys, p->game);
	/* where the launch starts: the Game page's centred cartridge */
	if (scenes_cart_item(&end, p->sys, p->game))
		return -1;
	r3d_bbox(&end);
	*it = end;
	if (picking) {
		/* from behind the picture (its middle, its size) to its
		 * place (LinearOutSlowIn: coming in), hopping up over the
		 * frame's top on the way; a frame never drawn (none to come
		 * out of): from a little smaller, in place */
		float e = ease_losi(pick_t), s0 = end.scale * 0.85f;

		if (pick_from) {
			s0 = cart_scale_in(&end, pick_ow, pick_oh, CART_IN);
			it->x = pick_cx + (end.x - pick_cx) * e;
			it->y = pick_cy + (end.y - pick_cy) * e;
		}
		it->y -= CART_HOP * hop(pick_t);
		it->scale = s0 + (end.scale - s0) * e;
	} else {
		/* from above the screen down to where the focused opening
		 * comes to rest, to its size there (LinearOutSlowIn: it
		 * comes in and settles), while the frame rises from below
		 * over it; at the end it is put away */
		float cx, cy, ow, oh, x0 = end.x, y0 = end.y + CART_TOP;
		float e = ease_losi(arrive_t), s1;

		if (!arrive_cart || arrive_t >= 1.0f ||
		    rest_opening(&cx, &cy, &ow, &oh))
			return -1;
		s1 = cart_scale_in(&end, ow, oh, CART_IN);
		it->x = x0 + (cx - x0) * e;
		it->y = y0 + (cy - y0) * e;
		it->scale = end.scale + (s1 - end.scale) * e;
	}
	r3d_bbox(it);
	return 0;
}

/* the rows [y0, y1) of the depth buffer cleared: what is drawn next goes
 * over what is there, whatever the cameras' depths (the frames' and the
 * cartridge's are not one camera's) */
static void zb_clear(int y0, int y1)
{
	for (int y = y0; y < y1; y++)
		memset(&gfx_zb[y][0], 0, 320 * sizeof(float));
}

/* front: over the frames, drawn after them (their depths cleared first);
 * else under them, drawn before them (its depths cleared after) */
static void draw_cart(const struct r3d_item *it0, const struct pic *p,
		      int y0, int y1, int front)
{
	struct r3d_item it = *it0;
	int how = !picking ? 3 : front ? 2 : 1;

	if (front)
		zb_clear(y0, y1);
	r3d_draw(&it, y0, y1);
	if (!front)
		zb_clear(y0, y1);
#ifdef X7_HEADLESS
	/* the order it was really drawn in, each time that changes (back
	 * from a game: "in", behind the frames all along) */
	if (cart_logged != how)
		fprintf(stderr, "x7fe: switcher cart %s %s\n", p->pos.key,
			how == 3 ? "in" : how == 2 ? "front" : "behind");
#else
	(void)p;
#endif
	cart_logged = how;
}

/* the focused frame's box on the screen now, lo px (x0, y0, x1, y1).
 * Placed before the frames are (frame3d_place() keeps the last placing for
 * the drawing that follows it) */
static void focus_box(int box[4])
{
	float x, y, z, yaw, scale;

	slot_place(focus, &x, &y, &z, &yaw, &scale);
	if (frame_ok) {
		struct frame3d_item it;

		memset(&it, 0, sizeof(it));
		it.x = x;
		it.y = y;
		it.z = z;
		it.yaw = yaw;
		it.scale = scale;
		it.aspect = pic_aspect(&pics[focus]);
		it.stretch_picture = pics[focus].stretch;
		frame3d_place(&cam, &it);
		memcpy(box, it.bbox, sizeof(it.bbox));
		return;
	}
	/* the flat frame: its opening as last drawn, the rail round it (at
	 * its scale); never drawn yet: the whole screen (the cartridge stays
	 * behind until a frame says it is clear) */
	{
		float r = FLAT_RAIL * cam.ppcm * scale;
		float lx = 1e9f, hx = -1e9f, ty = 1e9f;

		if (!foc_ok) {
			box[0] = 0;
			box[1] = 0;
			box[2] = 320;
			box[3] = 240;
			return;
		}
		for (int k = 0; k < 4; k++) {
			if (foc_corners[k][0] < lx)
				lx = foc_corners[k][0];
			if (foc_corners[k][0] > hx)
				hx = foc_corners[k][0];
			if (foc_corners[k][1] < ty)
				ty = foc_corners[k][1];
		}
		box[0] = (int)(lx - r);
		box[1] = (int)(ty - r);
		box[2] = (int)(hx + r);
		box[3] = (int)foc_bottom;
	}
}

static int boxes_meet(const int a[4], const int b[4])
{
	return a[2] > a[0] && b[2] > b[0] && a[0] < b[2] && b[0] < a[2] &&
	       a[1] < b[3] && b[1] < a[3];
}

/* The framed pictures into lo, within the dirty rows: frame.c's render()
 * has cleared them (the page colour, the depth) and calls this in place of
 * Home's 3D, which is not drawn under the switcher at all; it flushes the
 * glass and doubles the rows itself afterwards. Only the frames that reach
 * the screen are drawn (the arc's next one either side, and the one
 * coming in during a move); the cartridge of a pick or an arrival goes
 * under them, or over them once it is clear of them. */
void switcher_draw_lo(int dy0, int dy1)
{
	int i, y0 = dy0 < SW_Y0 ? SW_Y0 : dy0, y1 = dy1 > 240 ? 240 : dy1;
	struct r3d_item cart;
	int have_cart = 0, front = 0;
#ifdef X7_HEADLESS
	int ndrawn = 0;
#endif

	if (!is_open || y0 >= y1)
		return;
	sw_camera();
	/* the cartridge, placed by the focused opening as it was at A (the
	 * pick) or where it comes to rest (the arrival): behind the focused
	 * frame while that covers it
	 * (drawn first, the frames over it); on A in front once it is clear,
	 * and from then on */
	if ((picking || arriving) && !cart_item(&cart, &pics[focus])) {
		have_cart = 1;
		if (picking) {
			int fb[4];

			focus_box(fb);
			if (!boxes_meet(fb, cart.bbox))
				cart_front = 1;
			front = cart_front;
		}
		if (!front)
			draw_cart(&cart, &pics[focus], y0, y1, 0);
	}
	foc_ok = 0;
	for (i = 0; i < npics; i++) {
		float x, y, z, yaw, scale, corners[4][2], bottom;

		if (fabsf((float)i - focus_pos + pics[i].slide) > SW_VIEW)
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
			it.aspect = pic_aspect(&pics[i]);
			it.stretch_picture = pics[i].stretch;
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
			fprintf(stderr, "x7fe: switcher frame %s %s aspect=%.3f%s\n",
				pics[i].pos.key, frame_ok ? "3d" : "flat",
				(double)pic_aspect(&pics[i]),
				pics[i].tex ? "" : " empty");
#endif
		pics[i].drawn = 1;
#ifdef X7_HEADLESS
		ndrawn++;
#endif
	}
	if (have_cart) {
		if (front)
			draw_cart(&cart, &pics[focus], y0, y1, 1);
#ifdef X7_HEADLESS
		/* the test build, asked: its place and size each frame, and
		 * the focused opening's (lo px) */
		if (getenv("X7FE_SWITCHER_TRACE")) {
			float cx = 0, cy = 0, ow = 0, oh = 0;

			if (foc_ok)
				opening_of(foc_corners, &cx, &cy, &ow, &oh);
			fprintf(stderr, "x7fe: switcher cart at x=%.1f y=%.1f "
				"s=%.3f h=%d opening x=%.1f y=%.1f h=%.1f "
				"cw=%d ow=%.1f\n",
				(double)cart.x, (double)cart.y,
				(double)cart.scale, cart.bbox[3] - cart.bbox[1],
				(double)cx, (double)cy, (double)oh,
				cart.bbox[2] - cart.bbox[0], (double)ow);
		}
		/* where the launch must start (scenes.c logs its first) */
		if (picking && pick_t >= 1.0f)
			fprintf(stderr, "x7fe: switcher cart end x=%.1f y=%.1f "
				"s=%.3f\n", (double)cart.x, (double)cart.y,
				(double)cart.scale);
#endif
	}
	if (picking && pick_t >= 1.0f)
		pick_shown = 1;
#ifdef X7_HEADLESS
	/* the test build, asked: what each drawing of the frames cost, and
	 * where the focused frame is (its top row: it drops on A) */
	if (getenv("X7FE_SWITCHER_TRACE"))
		fprintf(stderr, "x7fe: switcher lo rows %d-%d frames=%d "
			"focustop=%d\n", y0, y1, ndrawn,
			foc_ok ? (int)(foc_corners[3][1] < foc_corners[2][1] ?
				       foc_corners[3][1] : foc_corners[2][1]) :
				 -1);
#endif
}

#define SW_HINT_Y0	444	/* the hint line's band (hints.h: 450..470) */

/* hi rows [y0, y1) of what is drawn moved a/32 of the way to the page
 * colour, within the clip: the title's and the hints' bands hold only
 * them on the page colour, so this fades them */
static void fade_band(int y0, int y1, int a)
{
	int cx0, cy0, cx1, cy1, x, y;

	if (a <= 0)
		return;
	gfx_get_clip(&cx0, &cy0, &cx1, &cy1);
	if (y0 < cy0)
		y0 = cy0;
	if (y1 > cy1)
		y1 = cy1;
	for (y = y0; y < y1; y++)
		for (x = cx0; x < cx1; x++)
			gfx_hi[y][x] = mix565(gfx_hi[y][x], C_BG, (uint32_t)a);
}

/* Y: child mode keeps the switcher read-only, as it does every other
 * removal (no Y, and no hint for it) */
static int can_remove(void)
{
	return !sec_child_on();
}

void switcher_draw(void)
{
	/* the house order: the page's own buttons, then B, A last */
	static const char *const letters[] = { HINT_DPAD_H, "Y", "B", "A" };
	static const char *const labels[] = { N_("MOVE"), N_("REMOVE"),
					      N_("BACK"), N_("RESUME") };
	static const char *const cletters[] = { HINT_DPAD_H, "B", "A" };
	static const char *const clabels[] = { N_("MOVE"), N_("BACK"),
					       N_("RESUME") };
	char name[160], ago[64];
	int title_y = 380;

	if (!is_open)
		return;
	/* A: the frames are on their way down and the launch takes the
	 * screen next - its pages have no title or hints either. Back from
	 * a game they come once the frames are in place, as a page's text
	 * comes when its items land */
	if (picking || arriving)
		return;
	/* under the caller's clip (the dirty rows): text drawn again over
	 * itself would thicken its edges. Under the focused frame's
	 * moulding, not on it */
	if (foc_ok)
		title_y = (int)(foc_bottom * 2.0f) + 12;
	if (title_y < 280)
		title_y = 280;
	if (title_y > 404)
		title_y = 404;
	gfx_text_fit(name, sizeof(name), 20, 560, pics[focus].name);
	gfx_text_center(320, title_y, 20, C_INK, name);
	fmt_ago(ago, sizeof(ago), pics[focus].pos.saved);
	gfx_text_center(320, title_y + 30, 15, C_INK2, ago);
	if (rm_open) {
		const char *const *dl, *const *dn;
		int n;

		dlg_draw(&rm_dlg);
		n = dlg_hints(&rm_dlg, &dl, &dn);
		draw_hints(dl, dn, n);
	} else if (can_remove()) {
		draw_hints(letters, labels, 4);
	} else {
		draw_hints(cletters, clabels, 3);
	}
	/* B: the title and the hints fade with the frames going (a
	 * dialog's close fades its card), on the same accelerating curve */
	if (closing) {
		int a = (int)(32.0f * close_t * close_t + 0.5f);

		fade_band(title_y, title_y + 54, a);
		fade_band(SW_HINT_Y0, 480, a);
#ifdef X7_HEADLESS
		if (getenv("X7FE_SWITCHER_TRACE"))
			fprintf(stderr, "x7fe: switcher fade a=%d/32\n", a);
#endif
	}
}

/* ------------------------------------------------------------- the keys */

static void focus_changed(void)
{
	sfx_play(SFX_MOVE);
	if (motion_level() == MOTION_MAX)
		focus_pos = (float)focus;
	rest_s = 0.0f;
	find_game(&pics[focus], 0);
	force_next_full = 1;
	ui_seq++;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: switcher focus %s\n", pics[focus].pos.key);
#endif
}


/* Y, confirmed: the focused game's position goes - its record and its
 * picture, and a boot marker naming it (positions_clear(), the current
 * profile's). The emulator's slot-99 state stays where it is: x7-position
 * owns it, no Load page lists it, the next position of the game
 * overwrites it, and a normal start of the game never loads it. */
static void remove_focused(void)
{
	struct pic gone = pics[focus];
	int i;

	/* the card refused (X7DATA read-only, a damaged folder): the entry
	 * stays - gone from the screen it would only come back next time -
	 * and the UI's "no" says so */
	if (positions_clear(gone.pos.folder, gone.pos.entry)) {
		char msg[200];

		sfx_play(SFX_BUMP);
		snprintf(msg, sizeof(msg), T("Could not delete %s"), gone.name);
		set_toast(msg);
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: switcher remove failed %s\n",
			gone.pos.key);
#endif
		return;
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: switcher remove %s %s|%s\n", gone.pos.key,
		gone.pos.folder, gone.pos.entry);
#endif
	free(gone.tex);
	for (i = focus; i < npics - 1; i++)
		pics[i] = pics[i + 1];
	npics--;
	pics[npics].tex = NULL;
	if (!npics) {
		/* nothing left to show: Home */
		switcher_close();
		return;
	}
	/* the next one slides into the gap; the last one gone, the focus
	 * moves back to the one before it (the scroll eases there) */
	gap_at = focus;
	gap_t = sw_dur(EASE_SCROLL) > 0.0f ? 0.0f : 1.0f;
	if (focus >= npics) {
		focus = npics - 1;
		if (motion_level() == MOTION_MAX)
			focus_pos = (float)focus;
	}
	for (i = 0; i < npics; i++)
		pics[i].slide = i >= gap_at && gap_t < 1.0f ? 1.0f : 0.0f;
	rest_s = 0.0f;
	find_game(&pics[focus], 0);
	force_next_full = 1;
	ui_seq++;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: switcher focus %s\n", pics[focus].pos.key);
#endif
}

/* Y: the house confirmation, destructive (it opens on Cancel) */
static void ask_remove(void)
{
	snprintf(rm_title, sizeof(rm_title),
		 T("Remove %s from the Game Switcher?"), pics[focus].name);
	dlg_begin(&rm_dlg, rm_title,
		  T("Its saved position goes. The game, its saves and its "
		    "save states stay."), DLG_DESTRUCTIVE);
	dlg_button(&rm_dlg, T("Cancel"));
	dlg_button(&rm_dlg, T("Remove"));
	dlg_default_focus(&rm_dlg);
	rm_open = 1;
	force_next_full = 1;
	ui_seq++;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: switcher ask remove %s\n", pics[focus].pos.key);
#endif
}

/* the dialog's keys; its sounds are the ones every dialog has (sfx.c's,
 * from what the key changed) */
static void remove_key(int key)
{
	switch (dlg_key(&rm_dlg, key)) {
	case DLG_PRESS:
		rm_open = 0;
		if (rm_dlg.pick == 1)
			remove_focused();
		break;
	case DLG_CANCEL:
		rm_open = 0;
		break;
	case DLG_NONE:
		return;
	default:
		break;
	}
	force_next_full = 1;
	ui_seq++;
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
	if (!launch_position(pos.folder, pos.entry))
		return;
	/* refused: the end-of-the-line tick the UI has for "no" */
	sfx_play(SFX_BUMP);
	/* a game no longer on the card (its record outlived it): say so,
	 * Home stays */
	if (!listed && state == ST_HOME)
		set_toast(T("This game is no longer on the card"));
}

/* A on a game the launch would refuse at its first checks: "no" at once -
 * the UI's end-of-the-line sound and the reason - instead of the whole
 * drop and slide first. The same checks as launch_position()'s, in its
 * order; anything it refuses later still says so after the slide. 1 when
 * refused here. */
static int pick_refused(void)
{
	struct pic *p = &pics[focus];
	const char *why = NULL;

	find_game(p, 1);
	if (p->game >= 0)
		pic_folder(p);
	if (p->game < 0)
		why = T("This game is no longer on the card");
	else if (views_game_unsupported(p->sys, p->game))
		why = views_game_why(p->sys, p->game);
	else if (sec_limit_locked())
		why = T("Play time is over for today");
	if (!why)
		return 0;
	sfx_play(SFX_BUMP);
	set_toast(why);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: switcher pick refused %s|%s\n", p->pos.folder,
		p->pos.entry);
#endif
	return 1;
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
	if (picking || closing || arriving)
		return 1;
	if (rm_open) {
		remove_key(key);
		return 1;
	}
	/* every key says itself here (sfx_play), as the pages' do: a move,
	 * the end of the row, an opening, back */
	switch (rtl_key_side(key)) {
	case K_LEFT:
		if (focus > 0) {
			focus--;
			focus_changed();
		} else {
			sfx_play(SFX_BUMP);
		}
		break;
	case K_RIGHT:
		if (focus < npics - 1) {
			focus++;
			focus_changed();
		} else {
			sfx_play(SFX_BUMP);
		}
		break;
	case K_A:
		if (pick_refused())
			break;
		/* the Games tab's A on a game: an opening, then the
		 * launch's own slide and click */
		sfx_play(SFX_OPEN);
		pick_t = 0.0f;
		picking = 1;
		pick_shown = 0;
		cart_logged = 0;
		cart_front = 0;
		/* the hop starts from behind the focused picture as last
		 * drawn */
		pick_from = foc_ok;
		if (foc_ok)
			opening_of(foc_corners, &pick_cx, &pick_cy, &pick_ow,
				   &pick_oh);
		force_next_full = 1;
		ui_seq++;
		if (sw_dur(SW_PICK_S) <= 0.0f) {
			pick_t = 1.0f;
			pick_done();
		}
		break;
	case K_Y:
		if (can_remove()) {
			sfx_play(SFX_OPEN);
			ask_remove();
		}
		break;
	case K_B:
		begin_close();
		break;
	default:
		break;
	}
	return 1;
}

/* ------------------------------------------------------------ the frame */

/* the FN hold's open, and what it says when there is nothing to show: the
 * hold looks like a button that does nothing otherwise (the feature is
 * found by a hold in a game first) */
static void hold_open(void)
{
	switcher_open();
	if (!is_open && sysconf_get_bool(SC_GAME_SWITCHER, 1))
		set_toast(T("No saved positions yet. Hold FN in a game to save one."));
}

void switcher_tick(long long now)
{
	float dt;
	int moving = 0;
	/* the computer has X7DATA: the positions are in it, so the hold is
	 * a game asked for - the transfer's question comes first */
	int xfer = usbx_full();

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
		    (usbx_open() && !xfer) || !input_fn_held() || fn_block) {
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
			if (xfer)
				usbx_ask_launch(hold_open);
			else
				hold_open();
		}
		return;
	}
	if (open_t < 1.0f) {
		advance(&open_t, SW_OPEN_S, dt);
		moving = 1;
	}
	if (arriving) {
		if (advance(&arrive_t, SW_ARRIVE_S, dt)) {
			arriving = 0;
#ifdef X7_HEADLESS
			fprintf(stderr, "x7fe: switcher arrive done\n");
#endif
		}
		/* the last frame too: the title and the hints come */
		moving = 1;
	}
	if (closing) {
		if (advance(&close_t, SW_OPEN_S, dt)) {
			switcher_close();
			return;
		}
		moving = 1;
	}
	if (picking) {
		/* the end pose is drawn once before the launch takes over
		 * from it: its first frame starts exactly there */
		if (pick_t >= 1.0f && pick_shown) {
			pick_done();
			return;
		}
		advance(&pick_t, SW_PICK_S, dt);
		moving = 1;
	}
	/* a removed picture's gap closing */
	if (gap_t < 1.0f) {
		int i;

		advance(&gap_t, EASE_SCROLL, dt);
		for (i = 0; i < npics; i++)
			pics[i].slide = i >= gap_at ?
					1.0f - ease_fosi(gap_t) : 0.0f;
		moving = 1;
	}
	if (glide_step(&focus_glide, &focus_pos, (float)focus,
		       (double)dt * (double)motion_speed(), EASE_SCROLL))
		moving = 1;
	bob_s += dt;
	rest_s = moving ? 0.0f : rest_s + dt;
	if (pics_near(!moving) || (rest_s > SW_REST_S && games_near()))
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
