/* croptest - r3d.c's label crop, r3d_crop_rect(): which part of a picture
 * a label area of a given aspect shows. Prints one line per case
 * ("crop AREA TW TH u0 u1 v0 v1") for croptest's checker in labelfit.sh,
 * which holds the numbers to the rule tools/frontend/mklabel.py cuts by
 * (a wider picture loses its sides, a taller one its top and bottom).
 *
 * Built against r3d.c (included, so the test stands on the very function
 * the renderer calls); the frame, the depth buffer and the tint r3d.c's
 * drawing needs are stubbed, the crop never touches them. */
#include <stdio.h>
#include <stdlib.h>

#include "r3d.c"

uint16_t (*gfx_lo)[320];
float (*gfx_zb)[320];

uint16_t tint_recolor(uint16_t orig, uint16_t ref, uint16_t target)
{
	(void)ref;
	(void)target;
	return orig;
}

int main(void)
{
	/* picture sizes: the label sizes the frontend meets, the decoder's
	 * pictures, the default label (128 x 64), squares and slivers */
	static const int sizes[][2] = {
		{ 128, 64 }, { 128, 96 }, { 96, 128 }, { 100, 100 },
		{ 192, 144 }, { 144, 144 }, { 256, 112 }, { 109, 128 },
		{ 1, 1 }, { 1, 100 }, { 100, 1 }, { 99, 144 },
	};
	/* label areas: wide, tall, square, the models' (media/*.obj) */
	static const float areas[] = {
		0.5f, 0.685f, 0.8241f, 1.0f, 1.1088f, 1.3333f, 2.0f, 2.2857f,
		3.274f,
	};
	unsigned i, k;
	float uv[4];

	for (k = 0; k < sizeof(areas) / sizeof(areas[0]); k++)
		for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
			r3d_crop_rect(areas[k], sizes[i][0], sizes[i][1], uv);
			printf("crop %.4f %d %d %.6f %.6f %.6f %.6f\n", areas[k],
			       sizes[i][0], sizes[i][1], uv[0], uv[1], uv[2],
			       uv[3]);
		}
	/* the placeholder's title bar: kept on the labels it fits */
	{
		static const float all[] = {
			0.685f, 0.8156f, 0.8241f, 0.8444f, 1.0f, 1.0952f,
			1.1088f, 1.127f, 1.1667f, 1.1899f, 1.2963f, 1.3333f,
			1.3664f, 1.3691f, 1.425f, 1.4421f, 1.5f, 1.55f,
			1.7037f, 1.8943f, 1.993f, 2.0f, 2.1579f, 2.2857f,
			2.4f, 2.5f, 2.6154f, 3.274f,
		};
		const uint16_t *tex;
		int w, h;
		const uint16_t *plain;

		for (i = 0; i < sizeof(all) / sizeof(all[0]); i++)
			printf("bar %.4f %d\n", all[i], r3d_label_bar(all[i]));
		/* what r3d_draw() samples: the default label with its bar on a
		 * wide label, the copy without it otherwise, any other picture
		 * as it is */
		tex = r3d_default_label(&w, &h);
		plain = label_for(tex, 1.0f);
		printf("label %d %d %d\n", tex != NULL, w, h);
		printf("same_wide %d\n", label_for(tex, 2.2857f) == tex);
		printf("plain_other %d\n", plain != NULL && plain != tex);
		{
			static const uint16_t other[4];

			printf("same_pic %d\n", label_for(other, 1.0f) == other);
		}
		printf("null %d\n", label_for(NULL, 1.0f) == NULL);
		if (tex && plain && plain != tex) {
			int x, y, diff = 0, bar_diff = 0, in_bar;

			for (y = 0; y < h; y++)
				for (x = 0; x < w; x++) {
					in_bar = x >= BAR_X0 && x <= BAR_X1 &&
						 y >= BAR_Y0 && y <= BAR_Y1;
					if (tex[y * w + x] != plain[y * w + x]) {
						diff++;
						bar_diff += in_bar;
					}
				}
			/* the two differ in the bar and nowhere else */
			printf("barpx %d %d %d\n", diff, bar_diff,
			       (BAR_X1 - BAR_X0 + 1) * (BAR_Y1 - BAR_Y0 + 1));
		}
		r3d_release();
	}
	/* no shape to match, no picture: all of it */
	r3d_crop_rect(0, 128, 64, uv);
	printf("crop 0 128 64 %.6f %.6f %.6f %.6f\n", uv[0], uv[1], uv[2], uv[3]);
	r3d_crop_rect(1.5f, 0, 64, uv);
	printf("crop 1.5 0 64 %.6f %.6f %.6f %.6f\n", uv[0], uv[1], uv[2], uv[3]);
	r3d_crop_rect(-1.0f, 64, 64, uv);
	printf("crop -1 64 64 %.6f %.6f %.6f %.6f\n", uv[0], uv[1], uv[2], uv[3]);
	return 0;
}
