// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-early - the programs the console's start needs before the menu is up,
 * in one file: x7-hwmon, x7-padd and x7-datapart are links to it, and the
 * name one is started by says which it is. Their sources know nothing of
 * it (the Makefile renames their main()).
 *
 * They ran as three files, each with its own share of the C library to read
 * from the card, one after the other, while the start waited.
 */
#include <stdio.h>
#include <string.h>

int hwmon_main(int argc, char **argv);
int padd_main(void);
int datapart_main(int argc, char **argv);

int main(int argc, char **argv)
{
	const char *name = argc > 0 ? argv[0] : "";
	const char *slash = strrchr(name, '/');

	if (slash)
		name = slash + 1;
	if (!strcmp(name, "x7-hwmon"))
		return hwmon_main(argc, argv);
	if (!strcmp(name, "x7-padd"))
		return padd_main();
	if (!strcmp(name, "x7-datapart"))
		return datapart_main(argc, argv);
	fprintf(stderr, "x7-early: started as \"%s\": x7-hwmon, x7-padd and "
		"x7-datapart are its names\n", name);
	return 127;
}
