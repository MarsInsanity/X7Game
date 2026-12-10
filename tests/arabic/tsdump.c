// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * tsdump - the frontend's shaping and bidi order (textshape.c) for each
 * line of stdin: "P<paragraph level>:" and the code points drawn, left to
 * right, in hex. test_arabic.py compares it with tools/i18n/arabic.py.
 *
 *   tsdump ltr|rtl <lines    (the direction of a line with no strong
 *                             character: the UI's)
 */
#include <stdio.h>
#include <string.h>

#include "textshape.h"

int main(int argc, char **argv)
{
	static char line[8192];
	static struct ts_char c[TS_MAX];
	static uint16_t order[TS_MAX];
	int dir = argc > 1 && !strcmp(argv[1], "rtl") ? TS_AUTO_RTL :
						      TS_AUTO_LTR;

	while (fgets(line, sizeof(line), stdin)) {
		int n, para, i;

		line[strcspn(line, "\n")] = 0;
		n = ts_shape(line, c, TS_MAX);
		para = ts_levels(c, n, dir);
		ts_reorder(c, n, order);
		printf("P%d:", para);
		for (i = 0; i < n; i++)
			if (c[order[i]].cp)
				printf(" %04X", (unsigned)c[order[i]].cp);
		printf("\n");
	}
	return 0;
}
