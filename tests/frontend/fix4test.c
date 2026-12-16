// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * fix4test - two pieces of the frontend that do not need a screen, run on
 * the real source (fix4_apps.sh builds this with the file under test):
 *
 *   fix4test rm PATH         appstore.c's rm_tree(): print its status and
 *                            whether PATH is gone (an app of more than
 *                            ASZ_MAX_ENTRIES files, or deeper than
 *                            ASZ_MAX_DEPTH folders, must go whole)
 *   fix4test copy BYTES...   apps.c's copy_value() (the fix4_apps.sh pulls
 *                            the function's text out of apps.c): a value
 *                            ending in a UTF-8 lead byte must not be read
 *                            past its end. The value sits at the end of an
 *                            exactly sized heap block, so AddressSanitizer
 *                            sees a read of even one byte past the NUL.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "appstore.h"

#ifdef WANT_COPY
#include COPY_VALUE_C
#endif

/* the two symbols appstore.c takes from the rest of the frontend */
void path_of(char *dst, size_t n, const char *path)
{
	snprintf(dst, n, "%s", path);
}

long long now_ms(void)
{
	return 0;
}

int main(int argc, char **argv)
{
	if (argc >= 3 && !strcmp(argv[1], "rm")) {
		unsigned long long freed = 0;
		struct stat st;
		int rc = rm_tree(argv[2], &freed);

		printf("rm rc=%d gone=%d\n", rc, lstat(argv[2], &st) != 0);
		return 0;
	}
#ifdef WANT_COPY
	if (argc >= 3 && !strcmp(argv[1], "copy")) {
		/* the value: argv[2] with \xHH escapes, copied into a block
		 * of exactly its length plus the NUL */
		const char *s = argv[2];
		char val[64], *v, out[64];
		size_t n = 0;

		while (*s) {
			if (s[0] == '\\' && s[1] == 'x') {
				char h[3] = { s[2], s[3], 0 };

				val[n++] = (char)strtol(h, NULL, 16);
				s += 4;
			} else {
				val[n++] = *s++;
			}
		}
		v = malloc(n + 1);
		memcpy(v, val, n);
		v[n] = 0;
		copy_value(out, sizeof(out), v);
		printf("copy len=%zu\n", strlen(out));
		free(v);
		return 0;
	}
#endif
	return 2;
}
