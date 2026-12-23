// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-arcadeset - which arcade core runs a set, for x7-launch.
 *
 *   x7-arcadeset SET CORE[,CORE...]
 *
 * SET is the game file's name without its folder and extension ("sf2" for
 * .../sf2.zip): an arcade core knows a set only by that name, and runs
 * only the sets of its driver list. The frontend's built-in arcade table
 * (arcadedb.c, made from those lists) answers:
 *
 *   exit 0  the first of the cores that runs the set, on stdout
 *   exit 1  none of the given cores runs it: one line on stdout says so,
 *           and which other arcade core of this console does, if one does
 *   exit 2  none of the given cores is an arcade core: not an arcade set,
 *           nothing to say (x7-launch goes on as for any game)
 *   exit 3  bad usage
 *
 * It reads no file and writes none: the table is built in.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "arcadedb.h"

#define MAX_CORES 8

int main(int argc, char **argv)
{
	const char *cores[MAX_CORES];
	char list[256], *tok, *save;
	struct arcade_info a;
	int n = 0, arcade = 0, i;

	if (argc != 3 || !argv[1][0] || strlen(argv[2]) >= sizeof(list)) {
		fprintf(stderr, "usage: x7-arcadeset SET CORE[,CORE...]\n");
		return 3;
	}
	snprintf(list, sizeof(list), "%s", argv[2]);
	for (tok = strtok_r(list, ",", &save); tok && n < MAX_CORES;
	     tok = strtok_r(NULL, ",", &save)) {
		cores[n++] = tok;
		arcade |= arcadedb_is_core(tok);
	}
	if (!arcade)
		return 2;
	if (!arcadedb_find_any(cores, n, argv[1], &a)) {
		printf("%s\n", a.core);
		return 0;
	}
	/* say which core would, so a wrong choice in the emulator picker
	 * can be put right (a slow walk through the table: only here) */
	for (i = 0; i < arcadedb_count(); i++)
		if (!arcadedb_get(i, &a) && !strcasecmp(a.set, argv[1])) {
			printf("the arcade set \"%s\" (%s) runs on %s, not on %s\n",
			       a.set, a.name, a.core, argv[2]);
			return 1;
		}
	printf("the arcade set \"%s\" is not one this console's arcade cores "
	       "run (FB Alpha 2012: CPS-1, CPS-2, CPS-3, Neo Geo; MAME 2000)\n",
	       argv[1]);
	return 1;
}
