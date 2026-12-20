// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * mkpin - the tests' way to give the File Manager a console with a PIN (or
 * with child mode on, or with a security file that cannot be read), in the
 * folder X7FE_SEC_DIR names:
 *   mkpin 1111            a PIN
 *   mkpin 1111 child      a PIN and child mode
 *   mkpin 123456 nolen    a PIN whose file has no pin_len line
 *   mkpin 1111 nultail    a PIN, and a NUL byte at the end of the file
 *   mkpin 1111 badusage   a PIN, and a playtime file with a NUL byte
 *   mkpin 1111 nosave     a PIN, and a card on which no save works later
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
	if (argc > 2 && (!strcmp(argv[2], "nultail") ||
			 !strcmp(argv[2], "badusage"))) {
		/* a file that cannot be read whole (a NUL in it): the PIN is
		 * there, but a wrong try could not be written. nultail: the
		 * security file; badusage: the playtime file */
		snprintf(path, sizeof(path), "%s/%s", dir,
			 !strcmp(argv[2], "nultail") ? "security" : "playtime");
		f = fopen(path, "ab");
		if (!f || fwrite("\0x\n", 1, 3, f) != 3)
			return 1;
		fclose(f);
	}
	if (argc > 2 && !strcmp(argv[2], "nosave")) {
		/* a card that takes no write from here on (it went read-only,
		 * or full): the file is as it was, and the temporary name the
		 * saves use is a folder, so every save fails */
		snprintf(path, sizeof(path), "%s/security.tmp", dir);
		if (mkdir(path, 0755))
			return 1;
	}
	if (argc > 2 && !strcmp(argv[2], "nolen")) {
		/* a file with no pin_len line: the length is not known */
		char *text = NULL, *out;
		long n;
		size_t o = 0;
		char *p, *e;

		snprintf(path, sizeof(path), "%s/security", dir);
		f = fopen(path, "rb");
		if (!f)
			return 1;
		fseek(f, 0, SEEK_END);
		n = ftell(f);
		rewind(f);
		text = calloc((size_t)n + 1, 1);
		out = calloc((size_t)n + 1, 1);
		if (!text || !out || fread(text, 1, (size_t)n, f) != (size_t)n)
			return 1;
		fclose(f);
		for (p = text; *p; p = e) {
			size_t l;

			e = strchr(p, '\n');
			e = e ? e + 1 : p + strlen(p);
			if (!strncmp(p, "pin_len=", 8))
				continue;
			l = (size_t)(e - p);
			memcpy(out + o, p, l);
			o += l;
		}
		f = fopen(path, "wb");
		if (!f || fwrite(out, 1, o, f) != o)
			return 1;
		fclose(f);
		free(text);
		free(out);
	}
	if (argc > 2 && !strcmp(argv[2], "unreadable")) {
		snprintf(path, sizeof(path), "%s/security", dir);
		if (chmod(path, 0))
			return 1;
		if (geteuid() == 0)
			return 77;	/* root opens it all the same */
	}
	return 0;
}
