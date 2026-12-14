/* hingetest - a moving part's hinge as the frontend turns it: r3d.c's
 * hinge_xf() (with xf_apply()) for any axis, and a hinge as scene.c reads
 * it back from a .x7s that tools/frontend/mkmodels.py packed. It prints;
 * hingecheck.py holds the numbers to tools/models/scene.py's _axis_rot
 * and to the JSON the pack was made from.
 *
 *   hingetest xf               the grid: four axes (x, y, z, a skewed
 *                              one) x four angles x six points, two of
 *                              them on the axis
 *   hingetest parts F.x7s      every part as scene.c reads it
 *   hingetest apply F.x7s O    every hinge part at open O (0..1) on the
 *                              grid's points
 *
 * Built with -fsanitize=address,undefined against r3d.c (included: its
 * hinge_xf() is static) and scene.c, with binreader.c (included, the
 * reader scene.c parses with). r3d.c's drawing needs the frame and
 * a tint, which the transform never touches: stubbed here. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "r3d.c"
#include "binreader.c"

uint16_t (*gfx_lo)[320];
float (*gfx_zb)[320];

uint16_t tint_recolor(uint16_t orig, uint16_t ref, uint16_t target)
{
	(void)ref;
	(void)target;
	return orig;
}

static const float pivot0[3] = { -9.0f, 5.5f, -2.5f };

/* the points: two on the axis through the pivot, four off it */
static void points(const float pivot[3], const float axis[3], float p[6][3])
{
	static const float off[4][3] = {
		{ -12.0f, 2.0f, -2.5f }, { -9.0f, 0.0f, 0.5f },
		{ 3.0f, -4.0f, 7.0f }, { 0.25f, 9.5f, -6.75f },
	};
	int k;

	for (k = 0; k < 3; k++) {
		p[0][k] = pivot[k];
		p[1][k] = pivot[k] + 4.0f * axis[k];
	}
	memcpy(p[2], off, sizeof(off));
}

static void print_xf(const char *what, const float pivot[3],
		     const float axis[3], float deg)
{
	struct r3d_xf x;
	float p[6][3], q[3];
	int i;

	hinge_xf(&x, pivot, axis, deg);
	points(pivot, axis, p);
	for (i = 0; i < 6; i++) {
		xf_apply(&x, p[i], q);
		printf("%s %.9g %.9g %.9g  %.9g %.9g %.9g  %.9g  "
		       "%.9g %.9g %.9g  %.9g %.9g %.9g\n", what,
		       pivot[0], pivot[1], pivot[2], axis[0], axis[1], axis[2],
		       deg, p[i][0], p[i][1], p[i][2], q[0], q[1], q[2]);
	}
}

int main(int argc, char **argv)
{
	static const float axes[4][3] = {
		{ 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 },
		{ 0.48f, 0.6f, 0.64f },	/* unit: .2304 + .36 + .4096 */
	};
	static const float degs[4] = { -100.0f, -37.5f, 30.0f, 180.0f };
	struct x7_system s;
	int a, d, i;

	if (argc == 2 && !strcmp(argv[1], "xf")) {
		for (a = 0; a < 4; a++)
			for (d = 0; d < 4; d++)
				print_xf("xf", pivot0, axes[a], degs[d]);
		return 0;
	}
	if (argc < 3 || x7s_load(argv[2], &s)) {
		fprintf(stderr, "usage: hingetest xf | parts F.x7s | "
			"apply F.x7s OPEN (or F.x7s does not load)\n");
		return 2;
	}
	for (i = 0; i < s.nparts; i++) {
		const struct x7_part *pt = &s.part[i];

		if (!strcmp(argv[1], "parts"))
			printf("part %s %d  %.9g %.9g %.9g  %.9g %.9g %.9g  "
			       "%.9g\n", pt->name, pt->kind, pt->pivot[0],
			       pt->pivot[1], pt->pivot[2], pt->axis[0],
			       pt->axis[1], pt->axis[2], pt->angle);
		else if (argc == 4 && pt->kind == X7_PART_KIND_HINGE)
			print_xf(pt->name, pt->pivot, pt->axis,
				 pt->angle * (float)atof(argv[3]));
	}
	x7s_free(&s);
	return 0;
}
