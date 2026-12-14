// SPDX-License-Identifier: GPL-3.0-or-later
// offsettest - the yoffset checks patch 0020 (hc16xx-gma page flipping)
// puts on check_var, set_par and pan_display: any yoffset whose page
// would reach past yres_virtual must be rejected, checked by subtraction
// (a row offset up to yres_virtual - HEIGHT is legal panning, like the
// fbdev core allows). The old `yoffset + HEIGHT > yres_virtual` overflows in
// unsigned int and passes huge values (0xFFFFFFF0..0xFFFFFFFF wrap to
// 464..479), and hc_set_par builds the descriptor's pixel address
// (pixels_dma + yoffset * pitch) from whatever passes, so the GMA layer
// would point at an arbitrary physical address. The three expressions
// are not copied here: the suite extracts them from the patch and
// compiles them, so this test dies when the patch's check moves, and
// exercises the check the firmware will actually run. The fields are
// unsigned int, as fb_var_screeninfo has them, so the arithmetic wraps
// the way it does in the kernel.
#include <stdio.h>
#include <string.h>

#include "checks.h"

#define HEIGHT 480

struct fbv {			/* the fields the checks read */
	unsigned int xoffset, yoffset, yres_virtual;
};
struct fbi {			/* the piece of fb_info the checks read */
	struct fbv var;
};

static int fails;

static void must_reject(const char *what, int rejected, unsigned int yoff,
			unsigned int vyres)
{
	if (!rejected) {
		printf("FAIL: %s accepts yoffset %08x at yres_virtual %u\n",
		       what, yoff, vyres);
		fails++;
	}
}

static void must_accept(const char *what, int rejected, unsigned int yoff,
			unsigned int vyres)
{
	if (rejected) {
		printf("FAIL: %s rejects yoffset %u at yres_virtual %u\n",
		       what, yoff, vyres);
		fails++;
	}
}

int main(void)
{
	static const unsigned int bad[] = {
		481, 959, 960, 961,
		0x7FFFFFFFu, 0x80000000u, 0xC0000000u,
		0xFFFFFFF0u, 0xFFFFFFF1u, 0xFFFFFFFEu, 0xFFFFFFFFu,
	};
	static const unsigned int vyres[] = { HEIGHT, 2 * HEIGHT };
	struct fbi iv;
	struct fbv v;
	struct fbv *pv = &v, *piv = &iv.var;	/* the checks read v->: pass
						 * plain pointers, so the
						 * extracted text needs no
						 * parenthesizing */
	unsigned int old_bug = 0;	/* the overflowed form's victims */
	unsigned int i, j;

	for (j = 0; j < sizeof(vyres) / sizeof(vyres[0]); j++) {
		for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
			memset(&v, 0, sizeof(v));
			memset(&iv, 0, sizeof(iv));
			v.yres_virtual = vyres[j];
			iv.var.yres_virtual = vyres[j];
			v.yoffset = bad[i];
			iv.var.yoffset = bad[i];
			must_reject("check_var", CK_CHECKVAR(pv), bad[i],
				    vyres[j]);
			must_reject("set_par", CK_SETPAR(piv), bad[i],
				    vyres[j]);
			must_reject("pan_display", CK_PAN(pv, piv), bad[i],
				    vyres[j]);
			/* xoffset is refused outright by both */
			v.xoffset = 1;
			v.yoffset = 0;
			must_reject("check_var xoffset", CK_CHECKVAR(pv), 1,
				    vyres[j]);
			must_reject("pan_display xoffset", CK_PAN(pv, piv), 1,
				    vyres[j]);
			v.xoffset = 0;
			v.yoffset = bad[i];
			/* the overflowed form the review found: it must
			 * accept at least one value the fixed form
			 * refuses, or this test's premise is wrong */
			if (!CK_OLD_ADD(bad[i], vyres[j]) && CK_CHECKVAR(pv))
				old_bug++;
		}
		/* the offsets that are right: 0, and HEIGHT when the
		 * buffer holds two pages */
		memset(&v, 0, sizeof(v));
		memset(&iv, 0, sizeof(iv));
		v.yres_virtual = vyres[j];
		iv.var.yres_virtual = vyres[j];
		must_accept("check_var 0", CK_CHECKVAR(pv), 0, vyres[j]);
		must_accept("set_par 0", CK_SETPAR(piv), 0, vyres[j]);
		must_accept("pan_display 0", CK_PAN(pv, piv), 0, vyres[j]);
		if (vyres[j] == 2 * HEIGHT) {
			/* row-granular panning stays legal: the last
			 * rows that still fit (1, 479) and the page
			 * boundary (480) are accepted */
			static const unsigned int ok[] = { 1, 479, HEIGHT };
			for (i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) {
				v.yoffset = ok[i];
				iv.var.yoffset = ok[i];
				must_accept("check_var", CK_CHECKVAR(pv),
					    ok[i], vyres[j]);
				must_accept("set_par", CK_SETPAR(piv), ok[i],
					    vyres[j]);
				must_accept("pan_display", CK_PAN(pv, piv),
					    ok[i], vyres[j]);
			}
		}
	}

	if (!old_bug) {
		printf("FAIL: the overflowed addition form refused every value the fixed one refuses - the test's premise is wrong\n");
		fails++;
	} else {
		printf("ok: the overflowed addition form accepted %u yoffset(s) the fixed form refuses\n",
		       old_bug);
	}

	if (fails) {
		printf("SOME OFFSET CHECKS FAILED\n");
		return 1;
	}
	printf("ALL OFFSET CHECKS PASSED\n");
	return 0;
}
