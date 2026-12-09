// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * battery - x7-hwmon's battery state file, see battery.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "battery.h"
#include "games.h"

#define STATE_FILE	"/run/x7-battery.state"

static struct timespec stamp;
static off_t stamp_size = -1;
static int c_pct = -1, c_charging = -1, c_charger = -1;

int battery_from_state(int *pct, int *charging, int *charger)
{
	char path[600], line[96];
	struct stat sb;
	FILE *f;
	int p = -1, chg = -1, chr = -1;

	path_of(path, sizeof(path), STATE_FILE);
	if (stat(path, &sb)) {
		stamp_size = -1;
		c_pct = -1;
		return 0;
	}
	if (sb.st_size != stamp_size || sb.st_mtim.tv_sec != stamp.tv_sec ||
	    sb.st_mtim.tv_nsec != stamp.tv_nsec) {
		f = fopen(path, "re");
		if (!f)
			return 0;	/* read again next time */
		while (fgets(line, sizeof(line), f)) {
			if (!strncmp(line, "percent=", 8))
				p = atoi(line + 8);
			else if (!strncmp(line, "charging=", 9))
				chg = atoi(line + 9) != 0;
			else if (!strncmp(line, "charger=", 8))
				chr = atoi(line + 8) != 0;
		}
		fclose(f);
		stamp = sb.st_mtim;
		stamp_size = sb.st_size;
		c_pct = p >= 0 && p <= 100 ? p : -1;
		c_charging = chg;
		c_charger = chr;
	}
	if (c_pct < 0)
		return 0;
	*pct = c_pct;
	*charging = c_charging;
	*charger = c_charger;
	return 1;
}
