// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * mkpin - the tests' way to give the File Manager a console with a PIN (or
 * with child mode on, or with a security file that cannot be read), in the
 * folder X7FE_SEC_DIR names:
 *   mkpin 1111            a PIN
 *   mkpin 1111 child      a PIN and child mode
 *   mkpin - garbage       a security file whose PIN lines do not decode: the\n *                         console reads it as unreadable (sec_unreadable())
 */
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>

#include "security.h"

int main(int argc, char **argv)
{
	const char *dir = getenv("X7FE_SEC_DIR");
	char path[600];
	FILE *f;

	if (argc < 2 || !dir)
		return 2;
	if (argc > 2 && !strcmp(argv[2], "garbage")) {
		snprintf(path, sizeof(path), "%s/security", dir);
		f = fopen(path, "wb");
		if (!f)
			return 1;
		fputs("pin_salt=zz\npin_hash=zz\n", f);
		fclose(f);
		return 0;
	}
	sec_init();
	if (sec_set_pin(argv[1]) != SEC_OK)
		return 1;
	if (argc > 2 && !strcmp(argv[2], "child") && sec_child_set(1) != SEC_OK)
		return 1;
	if (argc > 2 && !strcmp(argv[2], "unreadable")) {
		snprintf(path, sizeof(path), "%s/security", dir);
		if (chmod(path, 0))
			return 1;
		if (geteuid() == 0)
			return 77;	/* root opens it all the same */
	}
	return 0;
}
