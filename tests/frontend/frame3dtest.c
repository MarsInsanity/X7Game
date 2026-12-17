/* frame3dtest - the Game Switcher's picture frame as the frontend draws it
 * (frame3d.c), from the .x7p tools/frontend/mkmodels.py packed:
 *
 *   - the file loads once, and a missing, truncated or damaged one (a
 *     vertex in the wrong corner, a bad magic) is refused and leaves
 *     nothing loaded;
 *   - stretching keeps the corners' shape: every vertex's offset from its
 *     corner of the opening is the same at every aspect, the rails
 *     lengthen by exactly the opening's change, and the opening has the
 *     picture's aspect (clamped to 1:2 .. 2:1), fitted inside 12 x 9 cm;
 *   - the projection: face-on corners have the picture's aspect and sit
 *     where the camera says; turned, the far edge is the shorter one;
 *   - drawing: the picture fills the opening in its own colours
 *     (unshaded), the moulding is round it, nothing is drawn outside the
 *     box, a frame with no picture shows the plain colour, greys are
 *     greys.
 *
 *   frame3dtest MODELSDIR SCRATCH
 *
 * MODELSDIR: what mkmodels.py wrote (switcher/frame.x7p). Built with
 * -fsanitize=address,undefined against r3d.c, binreader.c and frame3d.c
 * (included); the frame buffer is two arrays here. "ok:" / "FAIL:" lines,
 * then a summary.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "r3d.c"
#include "binreader.c"
#include "frame3d.c"

uint16_t (*gfx_lo)[320];
float (*gfx_zb)[320];

uint16_t tint_recolor(uint16_t orig, uint16_t ref, uint16_t target)
{
	(void)ref;
	(void)target;
	return orig;
}

/* games.c's: the test hands frame3d_load_file() its paths itself */
void path_of(char *dst, size_t n, const char *path)
{
	snprintf(dst, n, "%s", path);
}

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

static uint8_t *slurp(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	uint8_t *b;
	long l;

	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	l = ftell(f);
	fseek(f, 0, SEEK_SET);
	b = malloc((size_t)l);
	if (b && fread(b, 1, (size_t)l, f) != (size_t)l) {
		free(b);
		b = NULL;
	}
	fclose(f);
	*n = (size_t)l;
	return b;
}

static void spit(const char *path, const uint8_t *b, size_t n)
{
	FILE *f = fopen(path, "wb");

	if (f) {
		fwrite(b, 1, n, f);
		fclose(f);
	}
}

/* the opening's corner a vertex belongs to, at this opening */
static void corner_of(const struct x7_vert *v, float w, float h, float c[2])
{
	c[0] = (v->part & Q_XPOS) ? w / 2 : -w / 2;
	c[1] = (v->part & Q_YPOS) ? h / 2 : -h / 2;
}

static void clear_lo(uint16_t bg)
{
	for (int y = 0; y < 240; y++)
		for (int x = 0; x < 320; x++) {
			gfx_lo[y][x] = bg;
			gfx_zb[y][x] = 0;
		}
}

/* is (px, py) inside the convex quad c (either winding)? */
static int in_quad(float c[4][2], float px, float py, float tol)
{
	int pos = 0, neg = 0;

	for (int i = 0; i < 4; i++) {
		float *a = c[i], *b = c[(i + 1) % 4];
		float ex = b[0] - a[0], ey = b[1] - a[1];
		float l = sqrtf(ex * ex + ey * ey);
		float d = (ex * (py - a[1]) - ey * (px - a[0])) / (l > 0 ? l : 1);

		if (d > tol)
			pos++;
		if (d < -tol)
			neg++;
	}
	return !(pos && neg);
}

static float quad_area(float c[4][2])
{
	float s = 0;

	for (int i = 0; i < 4; i++)
		s += c[i][0] * c[(i + 1) % 4][1] - c[(i + 1) % 4][0] * c[i][1];
	return fabsf(s) * 0.5f;
}

static float dist2(const float *a, const float *b)
{
	return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]));
}

#define PIC	0xF81F		/* magenta: in no wood, no lip */

static void test_stretch(void)
{
	static const float aspects[] = { 4.0f / 3, 3.0f / 2, 10.0f / 9,
		16.0f / 9, 0.5f, 2.0f, 0.3f, 5.0f, 0.0f, NAN, 1.0f, 0.75f };
	struct frame3d_cam cam = { 0, 0, 1, 1e4f };
	float base_off[X7P_MAX_VERTS][3];
	float bw = 0, bh = 0, mw = 0, mh = 0;
	int n = F.src.nverts, all_same = 1, all_rails = 1, all_aspect = 1;
	int all_fit = 1, all_z = 1;

	/* the 4:3 pose as the reference: each vertex's offset from its corner */
	{
		struct frame3d_item it = { .scale = 1, .aspect = 4.0f / 3 };

		frame3d_place(&cam, &it);
		frame3d_opening(it.aspect, &bw, &bh);
		for (int i = 0; i < n; i++) {
			float c[2];

			corner_of(&F.src.v[i], bw, bh, c);
			base_off[i][0] = F.ov[i].p[0] - c[0];
			base_off[i][1] = F.ov[i].p[1] - c[1];
			base_off[i][2] = F.ov[i].p[2];
		}
		mw = F.out.bmax[0] - F.out.bmin[0] - bw;	/* the moulding */
		mh = F.out.bmax[1] - F.out.bmin[1] - bh;
	}
	ck("the built opening is 12 x 9 cm (4:3)",
	   fabsf(bw - 12) < 1e-4f && fabsf(bh - 9) < 1e-4f);
	ck("the moulding is as wide on the sides as at the top and bottom",
	   fabsf(mw - mh) < 1e-4f && mw > 3.0f);
	for (size_t a = 0; a < sizeof(aspects) / sizeof(aspects[0]); a++) {
		struct frame3d_item it = { .scale = 1, .aspect = aspects[a] };
		float w, h, want = aspects[a];

		if (!(want > 0))
			want = 4.0f / 3;
		if (want < 0.5f)
			want = 0.5f;
		if (want > 2.0f)
			want = 2.0f;
		frame3d_place(&cam, &it);
		frame3d_opening(it.aspect, &w, &h);
		for (int i = 0; i < n; i++) {
			float c[2];

			corner_of(&F.src.v[i], w, h, c);
			if (fabsf(F.ov[i].p[0] - c[0] - base_off[i][0]) > 1e-4f ||
			    fabsf(F.ov[i].p[1] - c[1] - base_off[i][1]) > 1e-4f)
				all_same = 0;
			if (F.ov[i].p[2] != base_off[i][2])
				all_z = 0;
		}
		if (fabsf(F.out.bmax[0] - F.out.bmin[0] - (w + mw)) > 1e-4f ||
		    fabsf(F.out.bmax[1] - F.out.bmin[1] - (h + mh)) > 1e-4f)
			all_rails = 0;
		if (fabsf(w / h - want) > 1e-4f)
			all_aspect = 0;
		/* fitted inside 12 x 9: one side reaches, neither passes */
		if (w > 12 + 1e-4f || h > 9 + 1e-4f ||
		    (fabsf(w - 12) > 1e-4f && fabsf(h - 9) > 1e-4f))
			all_fit = 0;
		/* face-on, the projected corners have the same shape */
		{
			float pw = it.corners[1][0] - it.corners[0][0];
			float ph = it.corners[0][1] - it.corners[3][1];

			if (fabsf(pw / ph - want) > 1e-3f)
				all_aspect = 0;
		}
	}
	ck("every vertex keeps its offset from its corner at every aspect "
	   "(the corners keep their mitred shape)", all_same);
	ck("no vertex moves in depth when the frame stretches", all_z);
	ck("the rails lengthen by exactly the opening's change (outer size = "
	   "opening + moulding at every aspect)", all_rails);
	ck("the opening has the picture's aspect, clamped to 1:2 .. 2:1 (NaN "
	   "and 0: 4:3), in cm and as projected", all_aspect);
	ck("the opening is fitted inside 12 x 9 cm, the larger side reaching it",
	   all_fit);
}

static void test_projection(void)
{
	struct frame3d_cam cam;
	struct frame3d_item it = { .scale = 1, .aspect = 16.0f / 9 };
	float l, r, t, b, w, h;

	frame3d_cam_default(&cam);
	frame3d_place(&cam, &it);
	frame3d_opening(it.aspect, &w, &h);
	ck("face-on at the origin, the opening is centred on the camera's centre",
	   fabsf((it.corners[0][0] + it.corners[2][0]) / 2 - cam.cx) < 1e-3f &&
	   fabsf((it.corners[0][1] + it.corners[2][1]) / 2 - cam.cy) < 1e-3f);
	ck("face-on at depth 0, ppcm lo px a cm (the picture plane is 0)",
	   fabsf(it.corners[1][0] - it.corners[0][0] - w * cam.ppcm) < 1e-2f);
	ck("bottom left, bottom right, top right, top left (y down on the screen)",
	   it.corners[0][0] < it.corners[1][0] && it.corners[0][1] > it.corners[3][1] &&
	   it.corners[2][0] > it.corners[3][0] && it.corners[2][1] < it.corners[1][1]);
	/* 150 at depth 0; the moulding's front is 1.65 cm nearer: 154 */
	it.aspect = 4.0f / 3;
	frame3d_place(&cam, &it);
	ck("the default camera shows a 4:3 frame about 150 lo px across",
	   it.bbox[2] - it.bbox[0] >= 150 && it.bbox[2] - it.bbox[0] <= 157);
	it.z = 10;
	{
		float near_w;

		frame3d_place(&cam, &it);
		near_w = it.corners[1][0] - it.corners[0][0];
		ck("nearer is bigger: dist / (dist - z)", fabsf(near_w -
		   12 * cam.ppcm * cam.dist / (cam.dist - 10)) < 1e-2f);
	}
	it.z = 0;
	it.yaw = 30.0f * (float)M_PI / 180.0f;
	frame3d_place(&cam, &it);
	l = dist2(it.corners[0], it.corners[3]);
	r = dist2(it.corners[1], it.corners[2]);
	ck("turned 30 degrees (yaw > 0), its right edge goes back: shorter than "
	   "the left", r < l * 0.98f && r > l * 0.8f);
	ck("turned, it is narrower on the screen",
	   it.corners[1][0] - it.corners[0][0] < 12 * cam.ppcm * 0.9f);
	it.yaw = 0;
	it.pitch = 20.0f * (float)M_PI / 180.0f;
	frame3d_place(&cam, &it);
	t = dist2(it.corners[2], it.corners[3]);
	b = dist2(it.corners[0], it.corners[1]);
	ck("pitched back (pitch > 0), its top edge is the shorter", t < b * 0.99f);
	it.pitch = 0;
	it.x = 5;
	it.y = -3;
	it.scale = 0.5f;
	frame3d_place(&cam, &it);
	ck("moved and scaled: the opening's centre at (cx + 5 ppcm, cy + 3 ppcm), "
	   "half the size",
	   fabsf((it.corners[0][0] + it.corners[2][0]) / 2 - (cam.cx + 5 * cam.ppcm)) < 1e-2f &&
	   fabsf((it.corners[0][1] + it.corners[2][1]) / 2 - (cam.cy + 3 * cam.ppcm)) < 1e-2f &&
	   fabsf(it.corners[1][0] - it.corners[0][0] - 6 * cam.ppcm) < 1e-2f);
	it.x = 0;
	it.y = 0;
	it.scale = 1;
	it.z = cam.dist + 5;
	ck("a frame that reaches the eye: placed, its box the whole screen",
	   frame3d_place(&cam, &it) == 0 && it.bbox[0] == 0 && it.bbox[1] == 0 &&
	   it.bbox[2] == 320 && it.bbox[3] == 240);
}

static uint16_t pic[48][64];

static void test_draw(void)
{
	struct frame3d_cam cam;
	struct frame3d_item it = { .scale = 1, .aspect = 4.0f / 3 };
	const uint16_t bg = 0x0841;
	int npic = 0, outside = 0, inbox = 1, nwood = 0;
	float area;

	for (int y = 0; y < 48; y++)
		for (int x = 0; x < 64; x++)
			pic[y][x] = PIC;
	frame3d_cam_default(&cam);
	it.pic = &pic[0][0];
	it.pw = 64;
	it.ph = 48;
	clear_lo(bg);
	ck("drawn", frame3d_draw(&cam, &it, 0, 240) == 0);
	for (int y = 0; y < 240; y++)
		for (int x = 0; x < 320; x++) {
			uint16_t p = gfx_lo[y][x];

			if (p == PIC) {
				npic++;
				if (!in_quad(it.corners, x + 0.5f, y + 0.5f, 1.0f))
					outside++;
			}
			if (p != bg && (x < it.bbox[0] || x >= it.bbox[2] ||
					y < it.bbox[1] || y >= it.bbox[3]))
				inbox = 0;
		}
	area = quad_area(it.corners);
	ck("face-on, the picture fills its opening in its own colour (unshaded)",
	   npic > area * 0.95f && npic < area * 1.05f && outside == 0);
	ck("nothing is drawn outside the box frame3d_place gives", inbox);
	/* the moulding: a ring of wood round the opening, not the picture,
	 * not the background */
	for (int x = (int)it.corners[0][0] - 15; x < (int)it.corners[0][0] - 3; x++) {
		uint16_t p = gfx_lo[120][x];
		int r = (p >> 11) << 3, g = ((p >> 5) & 63) << 2, b = (p & 31) << 3;

		if (p != bg && p != PIC && r > b && r >= g)
			nwood++;
	}
	ck("left of the opening is the frame's brown moulding", nwood >= 10);

	it.yaw = 30.0f * (float)M_PI / 180.0f;
	clear_lo(bg);
	frame3d_draw(&cam, &it, 0, 240);
	npic = outside = 0;
	for (int y = 0; y < 240; y++)
		for (int x = 0; x < 320; x++)
			if (gfx_lo[y][x] == PIC) {
				npic++;
				if (!in_quad(it.corners, x + 0.5f, y + 0.5f, 1.0f))
					outside++;
			}
	area = quad_area(it.corners);
	ck("turned 30 degrees, the picture stays inside the projected corners, "
	   "the lip covering only its edge",
	   outside == 0 && npic > area * 0.8f && npic < area * 1.02f);

	it.yaw = 0;
	it.pic = NULL;
	clear_lo(bg);
	frame3d_draw(&cam, &it, 0, 240);
	ck("no picture: the opening's plain colour, unshaded",
	   gfx_lo[120][160] == F.src.fallback && F.src.fallback != 0);
	it.pic = &pic[0][0];
	it.grey = 1;
	clear_lo(bg);
	frame3d_draw(&cam, &it, 0, 240);
	{
		uint16_t p = gfx_lo[120][160];
		int r = (p >> 11) << 3, g = ((p >> 5) & 63) << 2, b = (p & 31) << 3;

		ck("grey: the picture in greys", abs(r - g) <= 8 && abs(g - b) <= 8);
	}
	it.grey = 0;
	clear_lo(bg);
	frame3d_draw(&cam, &it, 0, 120);
	ck("the scissor rows hold: nothing below the band",
	   gfx_lo[121][160] == bg && gfx_lo[119][160] == PIC);
}

static void test_refused(const char *good, const char *scratch)
{
	char path[1024];
	size_t n;
	uint8_t *b = slurp(good, &n), *c;
	/* the header (magic, version, 9 floats), then the mesh's own
	 * (nverts, ntris, aspect, fallback, pad): vertex 0 */
	int vert0 = 4 + 4 + 9 * 4 + 16;

	if (!b) {
		ck("the packed frame reads", 0);
		return;
	}
	c = malloc(n);
	snprintf(path, sizeof(path), "%s/bad.x7p", scratch);

	spit(path, b, n / 2);
	ck("a truncated file is refused", frame3d_load_file(path) == -1 &&
	   !frame3d_loaded());
	memcpy(c, b, n);
	c[0] = 'Y';
	spit(path, c, n);
	ck("a bad magic is refused", frame3d_load_file(path) == -1 &&
	   !frame3d_loaded());
	memcpy(c, b, n);
	c[vert0 + 12] ^= (Q_XPOS | Q_XNEG);	/* vertex 0 in the other corner */
	spit(path, c, n);
	ck("a vertex in the wrong corner is refused",
	   frame3d_load_file(path) == -1 && !frame3d_loaded());
	memcpy(c, b, n);
	c[vert0 + 12] = 0;			/* vertex 0 in no corner */
	spit(path, c, n);
	ck("a vertex in no corner is refused",
	   frame3d_load_file(path) == -1 && !frame3d_loaded());
	ck("a missing file is refused",
	   frame3d_load_file("/nonexistent/frame.x7p") == -1 && !frame3d_loaded());
	{
		struct frame3d_cam cam;
		struct frame3d_item it = { .scale = 1, .aspect = 1 };

		frame3d_cam_default(&cam);
		ck("nothing loaded: nothing placed or drawn",
		   frame3d_place(&cam, &it) == -1 &&
		   frame3d_draw(&cam, &it, 0, 240) == -1 && it.bbox[2] == 0);
	}
	free(c);
	free(b);
}

/* frame3dtest MODELSDIR SCRATCH OUT.ppm: a switcher-like row of frames as
 * r3d draws them (4:3 in front, 16:9 and 1:2 turned to the sides, 10:9
 * and 2:1 further back), doubled to 640x480, for looking at */
static void dump(const char *out)
{
	static const struct { float x, z, yaw, aspect; } row[] = {
		{ -16, -14, 0.55f, 10.0f / 9 }, { 16, -14, -0.55f, 2.0f },
		{ -10, -5, 0.5f, 16.0f / 9 }, { 10, -5, -0.5f, 0.5f },
		{ 0, 0, 0, 4.0f / 3 },
	};
	struct frame3d_cam cam;
	FILE *f;

	frame3d_cam_default(&cam);
	for (int y = 0; y < 48; y++)
		for (int x = 0; x < 64; x++)
			pic[y][x] = (uint16_t)(y < 24 ? (x < 32 ? 0xD8C6 : 0x35AC) :
					       (x < 32 ? 0x32DB : 0xF645));
	for (int y = 0; y < 240; y++)
		for (int x = 0; x < 320; x++) {
			gfx_lo[y][x] = (uint16_t)(0x18E4 + ((y / 40) << 5));
			gfx_zb[y][x] = 0;
		}
	for (size_t i = 0; i < sizeof(row) / sizeof(row[0]); i++) {
		struct frame3d_item it = { .x = row[i].x, .z = row[i].z,
			.yaw = row[i].yaw, .scale = 1, .aspect = row[i].aspect,
			.pic = &pic[0][0], .pw = 64, .ph = 48 };

		frame3d_draw(&cam, &it, 0, 240);
	}
	f = fopen(out, "wb");
	if (!f)
		return;
	fprintf(f, "P6\n640 480\n255\n");
	for (int y = 0; y < 480; y++)
		for (int x = 0; x < 640; x++) {
			uint16_t p = gfx_lo[y / 2][x / 2];
			int r5 = p >> 11, g6 = (p >> 5) & 63, b5 = p & 31;

			fputc((r5 << 3) | (r5 >> 2), f);
			fputc((g6 << 2) | (g6 >> 4), f);
			fputc((b5 << 3) | (b5 >> 2), f);
		}
	fclose(f);
}

int main(int argc, char **argv)
{
	char path[1024];

	if (argc != 3 && argc != 4) {
		fprintf(stderr, "usage: frame3dtest MODELSDIR SCRATCH [OUT.ppm]\n");
		return 2;
	}
	gfx_lo = calloc(240, sizeof(*gfx_lo));
	gfx_zb = calloc(240, sizeof(*gfx_zb));
	snprintf(path, sizeof(path), "%s/switcher/frame.x7p", argv[1]);

	test_refused(path, argv[2]);
	ck("the packed frame loads", frame3d_load_file(path) == 0 &&
	   frame3d_loaded());
	if (!frame3d_loaded())
		goto out;
	ck("loading again is a no-op", frame3d_load_file("/nonexistent") == 0);
	ck("one small mesh: at most 300 triangles",
	   F.src.ntris > 0 && F.src.ntris <= 300);
	test_stretch();
	test_projection();
	test_draw();
	if (argc == 4)
		dump(argv[3]);
	frame3d_free();
	ck("freed: nothing loaded", !frame3d_loaded());
out:
	r3d_release();
	free(gfx_lo);
	free(gfx_zb);
	printf("frame3dtest: %d ok, %d failed: %s\n", oks, fails,
	       fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
}
