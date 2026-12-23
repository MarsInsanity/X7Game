// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * display - the request and state files, see display.h.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "display.h"
#include "games.h"
#include "frameclock.h"

#define REQ_FILE	"/run/x7-display.req"
#define STATE_FILE	"/run/x7-display.state"

/* the keys, in the order they are written; the ones from DK_STANDBY on
 * are read only (x7-hwmon's). Every table below starts all -1 whatever
 * DK_N is: a 0 left by a short initialiser would be written as a
 * request */
enum { DK_BRIGHT, DK_DIM, DK_OFF, DK_USE_STBY, DK_OFF_STBY, DK_LOW_WARN,
       DK_STANDBY, DK_DIMMED, DK_DIM_VISIBLE, DK_N };
static const char *const key_name[DK_N] = { "brightness", "dim_after_s",
					   "off_after_s", "use_standby",
					   "off_after_standby_s",
					   "low_warn_pct", "standby",
					   "dimmed", "dim_visible" };

static int pend[DK_N] = { [0 ... DK_N - 1] = -1 };	/* asked, not taken
							   yet; -1: none */
static int pend_active;			/* "active=1" is waiting too */
static long long active_at = -1000000;	/* when it was last sent */
static int asked[DK_N] = { [0 ... DK_N - 1] = -1 };	/* the last
								   asked for */
/* taken by x7-hwmon, the state file not rewritten since: still what the
 * screen should say (x7-hwmon may delete the request before it writes the
 * new state) */
static int held[DK_N] = { [0 ... DK_N - 1] = -1 };
static int st[DK_N] = { [0 ... DK_N - 1] = -1 };	/* the state file's
							   (-1: none) */
static struct timespec st_stamp;
static int forget_taken(void);
static off_t st_size = -1;

int display_pct_of_level(int level)
{
	int p = ((level - DISP_BRIGHT_MIN) * 100 + 122) /
		(DISP_BRIGHT_MAX - DISP_BRIGHT_MIN);

	return p < 0 ? 0 : p > 100 ? 100 : p;
}

int display_level_of_pct(int pct)
{
	int l = DISP_BRIGHT_MIN + (pct * (DISP_BRIGHT_MAX - DISP_BRIGHT_MIN) +
				   50) / 100;

	return l < DISP_BRIGHT_MIN ? DISP_BRIGHT_MIN :
	       l > DISP_BRIGHT_MAX ? DISP_BRIGHT_MAX : l;
}

/* ------------------------------------------------------------- the state */

/* counts the changes display_refresh() found; display_poll() tells its
 * callers (the pages) about the ones since it last looked, whoever read
 * the file meanwhile */
static unsigned st_gen, st_told;

/* the state file read again if it changed; 1 when what is shown changed */
static int refresh(void)
{
	char path[600], line[96];
	int val[DK_N] = { [0 ... DK_N - 1] = -1 };
	struct stat sb;
	FILE *f;
	int k, i, changed;

	/* a value asked for is shown until x7-hwmon has taken it; after
	 * that the state file is the truth again, so FN+VOL moves the
	 * slider */
	changed = forget_taken();
	path_of(path, sizeof(path), STATE_FILE);
	if (stat(path, &sb)) {
		if (st_size != -1)
			changed = 1;
		st_size = -1;
		for (k = 0; k < DK_N; k++)
			st[k] = -1;
		return changed;
	}
	if (sb.st_size == st_size && sb.st_mtim.tv_sec == st_stamp.tv_sec &&
	    sb.st_mtim.tv_nsec == st_stamp.tv_nsec)
		return changed;
	f = fopen(path, "re");
	if (!f)
		return changed;	/* not read: tried again next time */
	while (fgets(line, sizeof(line), f))
		for (i = 0; i < DK_N; i++) {
			size_t n = strlen(key_name[i]);

			if (!strncmp(line, key_name[i], n) && line[n] == '=')
				val[i] = atoi(line + n + 1);
		}
	if (ferror(f)) {
		fclose(f);
		return changed;
	}
	fclose(f);
	/* the stamp only once the file was read whole */
	st_size = sb.st_size;
	st_stamp = sb.st_mtim;
	for (k = 0; k < DK_N; k++) {
		st[k] = val[k];
		held[k] = -1;
	}
	return 1;
}

void display_refresh(void)
{
	if (refresh())
		st_gen++;
}

int display_poll(void)
{
	display_refresh();
	if (st_gen == st_told)
		return 0;
	st_told = st_gen;
	return 1;
}
static int shown(int k, int def)
{
	if (pend[k] >= 0)
		return pend[k];
	if (held[k] >= 0)
		return held[k];
	if (st[k] >= 0)
		return st[k];
	return asked[k] >= 0 ? asked[k] : def;
}

int display_brightness(void)
{
	return shown(DK_BRIGHT, DISP_BRIGHT_DEFAULT);
}

int display_dim_s(void)
{
	return shown(DK_DIM, DISP_DIM_DEFAULT);
}

int display_off_s(void)
{
	return shown(DK_OFF, DISP_OFF_DEFAULT);
}

int display_use_standby(void)
{
	return shown(DK_USE_STBY, DISP_USE_STANDBY_DEFAULT) != 0;
}

int display_off_standby_s(void)
{
	return shown(DK_OFF_STBY, DISP_OFF_STANDBY_DEFAULT);
}

int display_low_warn_pct(void)
{
	return shown(DK_LOW_WARN, DISP_LOW_WARN_DEFAULT);
}

int display_in_standby(void)
{
	return st[DK_STANDBY] == 1;
}

int display_dimmed(void)
{
	return st[DK_DIMMED] == 1;
}

/* dimmed by the idle timer, but too little to be seen (the level is at
 * x7-hwmon's dim floor): the user gets no visible warning before Auto-sleep */
int display_dim_unseen(void)
{
	return st[DK_DIMMED] == 1 && st[DK_DIM_VISIBLE] == 0;
}

/* -------------------------------------------------------------- the ask */

static int write_request(void)
{
	char path[600], tmp[620];
	FILE *f;
	int k, ok;

	path_of(path, sizeof(path), REQ_FILE);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "we");
	if (!f)
		return -1;
	ok = 1;
	if (pend_active && fprintf(f, "active=1\n") < 0)
		ok = 0;
	for (k = 0; k < DK_N; k++)
		if (pend[k] >= 0 && fprintf(f, "%s=%d\n", key_name[k],
					    pend[k]) < 0)
			ok = 0;
	if (fclose(f))
		ok = 0;
	if (!ok || rename(tmp, path)) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

/* x7-hwmon deletes the request once it has applied it: a request that is
 * gone is not waiting any more. 1 when a value was waiting. */
static int forget_taken(void)
{
	char path[600];
	struct stat sb;
	int k, was = 0;

	for (k = 0; k < DK_N; k++)
		if (pend[k] >= 0)
			was = 1;
	if (!was && !pend_active)
		return 0;
	path_of(path, sizeof(path), REQ_FILE);
	if (!stat(path, &sb))
		return 0;
	for (k = 0; k < DK_N; k++) {
		if (pend[k] >= 0)
			held[k] = pend[k];
		pend[k] = -1;
	}
	pend_active = 0;
	return was;
}

static int ask_key(int k, int value)
{
	forget_taken();
	pend[k] = value;
	asked[k] = value;
	return write_request();
}

int display_ask(const char *key, int value)
{
	int k;

	for (k = 0; k < DK_STANDBY; k++)	/* standby, dimmed: not ours */
		if (!strcmp(key, key_name[k]))
			return ask_key(k, value);
	return -1;
}

int display_active(void)
{
	long long now = now_ms();

	/* in standby nothing is sent: a button press would wake it */
	display_refresh();
	if (display_in_standby())
		return 0;
	if (now - active_at < 1000)
		return 0;
	active_at = now;
	forget_taken();
	pend_active = 1;
	return write_request();
}

int display_reset(void)
{
	forget_taken();
	pend[DK_BRIGHT] = asked[DK_BRIGHT] = DISP_BRIGHT_DEFAULT;
	pend[DK_DIM] = asked[DK_DIM] = DISP_DIM_DEFAULT;
	pend[DK_OFF] = asked[DK_OFF] = DISP_OFF_DEFAULT;
	pend[DK_USE_STBY] = asked[DK_USE_STBY] = DISP_USE_STANDBY_DEFAULT;
	pend[DK_OFF_STBY] = asked[DK_OFF_STBY] = DISP_OFF_STANDBY_DEFAULT;
	pend[DK_LOW_WARN] = asked[DK_LOW_WARN] = DISP_LOW_WARN_DEFAULT;
	return write_request();
}
