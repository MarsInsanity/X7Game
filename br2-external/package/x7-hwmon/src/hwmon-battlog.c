// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-battlog - the charge log and the use per app, and what is in front.
 */
#include "hwmon.h"

/* ------------------------------------------------ charge log and app use */

/*
 * The Battery page's graph and its "Estimated battery use".
 *
 * Time: there is no RTC. After a power-off the clock goes on from the time
 * S00x7boot saved, so how long the console was off is never known, and a
 * clock the user sets jumps. So both are kept in ON time: the seconds the
 * console has been on (standby included), carried across power-offs in the
 * saved file and advanced with CLOCK_BOOTTIME. "The last 24 h" is the last
 * 24 h of ON time. Every start is a new segment, so the graph shows a
 * power-off as a gap of unknown length. The wall clock is only noted at a
 * segment's start, for a label, when it was ever set.
 *
 * /run/x7-battery.log, rewritten (temporary file and rename) with every
 * sample, every 5 min of ON time:
 *   v=1
 *   interval=300            ON seconds between two samples
 *   span=86400              the window, ON seconds
 *   end=<on>                the ON time of the newest sample
 *   seg=<on> <wall> <sample> <sample> ...
 * One seg line per start, oldest first. <on> is the ON time of its first
 * sample, sample i is at <on> + i * interval. <wall> is the wall clock at
 * that first sample, 0 when the clock was never set. A sample is the
 * published charge (0..100) and two letters: b on battery, c charging,
 * f charger in but not charging (full); then o screen on, d dimmed,
 * s standby. Example: "87bo".
 *
 * /run/x7-battery.apps, written at the same times:
 *   v=1
 *   span=86400
 *   total_m=<the drop of all rows, in thousandths of a percent>
 *   <kind> <name> <active_s> <drop_m> <share_pct10> <ago_s>
 * One line per foreground, the biggest drop first. kind: menu (the X7 Game
 * menus, name "menu"), emu (name retroarch or pcsx4all), app (a user app,
 * name = its id) or standby (name "standby"). active_s: seconds in front on
 * battery; drop_m: the charge given to it; share_pct10: its part of
 * total_m in tenths of a percent; ago_s: ON seconds since it was last in
 * front, 0 = in front now.
 *
 * The estimate: on battery every second goes to what is in front. When the
 * published charge steps down, the step is shared out between everything
 * that was in front since the step before, by its seconds, so a short
 * session between two 1 % steps gets its part instead of all or nothing.
 * Time on the charger counts for nothing. Totals are kept per hour of ON
 * time, so the last 24 of them can be summed.
 *
 * All of it lives in RAM. /run/x7-battlog keeps it for a monitor started
 * again in the same boot; /boot/x7game/battlog (about 2 KB) is written only
 * at the clean shutdown, next to the battery file, and read at start.
 */
#define BATTLOG_PUB		"/run/x7-battery.log"
#define BATTLOG_PUB_TMP		"/run/x7-battery.log.tmp"
#define BATTAPPS_PUB		"/run/x7-battery.apps"
#define BATTAPPS_PUB_TMP	"/run/x7-battery.apps.tmp"
#define BATTLOG_RUN		"/run/x7-battlog"
#define BATTLOG_RUN_TMP		"/run/x7-battlog.tmp"
#define BATTLOG_SAVED		"/boot/x7game/battlog"
#define BATTLOG_SAVED_TMP	"/boot/x7game/battlog.tmp"
#define EMU_APP			"/run/x7-emu.app"	/* x7-launch: the app's id */
#define LOG_INTERVAL	300
#define LOG_SPAN	86400
#define LOG_MAX		320	/* 288 in the window, room for short starts */
#define HOUR_S		3600
#define HOURS		24
#define FG_MAX		16
#define FG_PER_HOUR	6
#define FG_NAME		32
/* no ON time or clock beyond this (some 34,000 years) is believed: a
 * damaged file must not make the sums overflow */
#define ON_MAX		(1LL << 40)
#define BATTLOG_READ_MAX (64 * 1024)	/* a saved file is about 2 KB */
#define FG_SCAN_S	90	/* the memory wait (30 s) and a slow start */

struct sample {
	long long on;		/* ON seconds */
	long long wall;		/* at a segment's first sample: the clock, 0 = not set */
	signed char pct;
	char chg, scr;
	char seg;		/* the first sample of a start */
};
static struct sample samples[LOG_MAX];
static int log_first, log_count;
static double log_next;		/* uptime of the next sample; 0 = now, a new segment */

static long long on_base;	/* ON seconds at on_ref */
static double on_ref;		/* the uptime on_base belongs to */

struct fg {
	char kind;		/* m menu, e emulator, a user app, s standby; 0 = free */
	char name[FG_NAME];
	long long last_on;	/* ON time it was last in front */
};
static struct fg fgs[FG_MAX];

struct hour_use {
	int fg;
	double secs;
	long drop_m;		/* thousandths of a percent */
};
struct hour {
	long long hour;		/* ON time / HOUR_S */
	int n;			/* 0 = empty */
	struct hour_use u[FG_PER_HOUR];
};
static struct hour hours[HOURS];

static double pend[FG_MAX], pend_total;	/* seconds since the last step */
static int acct_pct = -1;	/* the charge at the last step; -1 = not yet */
static double acct_t = -1;	/* uptime of the last accounting tick */

/* what is in front, as fg_tick() last found it */
static char fg_kind_now = 'm';
static char fg_name_now[FG_NAME] = "menu";
static pid_t fg_pid;
static char fg_comm[16];	/* its name when found; it must stay the same */
static double fg_scan_until, fg_scan_next;

/* the files x7-launch makes for each launch */
struct fg_watch {
	const char *path;
	ino_t ino;
	struct timespec mtime;
	int there;
};
static struct fg_watch fg_watches[] = { { EMU_CMD, 0, { 0, 0 }, 0 },
					 { EMU_APP, 0, { 0, 0 }, 0 },
					 { APP_PID, 0, { 0, 0 }, 0 } };

static long long on_now(double now)
{
	return on_base + (long long)(now - on_ref);
}

/* an app id or emulator name: [a-z0-9._-], 1..31 */
static int fg_name_ok(const char *s)
{
	size_t n = strlen(s);

	if (!n || n >= FG_NAME)
		return 0;
	return strspn(s, "abcdefghijklmnopqrstuvwxyz0123456789._-") == n;
}

static const char *fg_kind_word(char kind)
{
	switch (kind) {
	case 'e':	return "emu";
	case 'a':	return "app";
	case 's':	return "standby";
	}
	return "menu";
}

static void fg_forget(int i)
{
	int h, k, n;

	for (h = 0; h < HOURS; h++) {
		for (k = n = 0; k < hours[h].n; k++)
			if (hours[h].u[k].fg != i)
				hours[h].u[n++] = hours[h].u[k];
		hours[h].n = n;
	}
	pend_total -= pend[i];
	pend[i] = 0;
	fgs[i].kind = 0;
}

/* its slot, made if new; when all are taken the one longest out of front
 * makes room */
static int fg_slot(char kind, const char *name, long long on)
{
	int i, free_i = -1, old = -1;

	for (i = 0; i < FG_MAX; i++) {
		if (!fgs[i].kind) {
			if (free_i < 0)
				free_i = i;
			continue;
		}
		if (fgs[i].kind == kind && !strcmp(fgs[i].name, name))
			return i;
		if (old < 0 || fgs[i].last_on < fgs[old].last_on)
			old = i;
	}
	if (free_i < 0) {
		fg_forget(old);
		free_i = old;
	}
	fgs[free_i].kind = kind;
	snprintf(fgs[free_i].name, sizeof(fgs[0].name), "%s", name);
	fgs[free_i].last_on = on;
	return free_i;
}

/* the slot of an hour; never outside the table, whatever the number */
static int hour_slot(long long hour)
{
	return (int)(((hour % HOURS) + HOURS) % HOURS);
}

static void hour_add(long long on, int fg, double secs, long drop_m)
{
	long long hour = on / HOUR_S;
	struct hour *h = &hours[hour_slot(hour)];
	int k;

	if (h->n == 0 || h->hour != hour) {
		h->hour = hour;
		h->n = 0;
	}
	for (k = 0; k < h->n; k++)
		if (h->u[k].fg == fg)
			break;
	if (k == h->n) {
		if (h->n == FG_PER_HOUR)
			return;	/* six things in one hour: the rest is lost */
		h->u[k].fg = fg;
		h->u[k].secs = 0;
		h->u[k].drop_m = 0;
		h->n++;
	}
	h->u[k].secs += secs;
	h->u[k].drop_m += drop_m;
}

/* share a step out by the seconds each one had since the step before;
 * what rounding leaves goes to the one with the most */
static void acct_share(long long on, long drop_m)
{
	long given = 0, part;
	int i, most = -1;

	for (i = 0; i < FG_MAX; i++) {
		if (pend[i] <= 0)
			continue;
		if (most < 0 || pend[i] > pend[most])
			most = i;
		part = (long)(drop_m * (pend[i] / pend_total));
		hour_add(on, i, 0, part);
		given += part;
	}
	if (most >= 0 && given < drop_m)
		hour_add(on, most, 0, drop_m - given);
	memset(pend, 0, sizeof(pend));
	pend_total = 0;
}

/* one battery tick: who is in front gets the time, a step down is shared */
static void acct_tick(double now, int pct, int seeded, int charger)
{
	long long on = on_now(now);
	double dt = acct_t < 0 ? 0 : now - acct_t;
	int i;

	acct_t = now;
	if (dt < 0 || dt > 60)
		dt = 0;		/* a stall: never seconds that did not happen */
	if (charger) {
		memset(pend, 0, sizeof(pend));
		pend_total = 0;
		acct_pct = seeded ? pct : -1;
		return;
	}
	i = standby ? fg_slot('s', "standby", on) : fg_slot(fg_kind_now, fg_name_now, on);
	fgs[i].last_on = on;
	if (dt > 0) {
		hour_add(on, i, dt, 0);
		pend[i] += dt;
		pend_total += dt;
	}
	/* before the average is in, the shown value is one raw reading */
	if (!seeded || pct < 0) {
		acct_pct = -1;
		return;
	}
	if (acct_pct >= 0 && pct < acct_pct && pend_total > 0)
		acct_share(on, (acct_pct - pct) * 1000L);
	acct_pct = pct;
}

static struct sample *log_at(int k)
{
	return &samples[(log_first + k) % LOG_MAX];
}

/* the oldest goes; if it started a segment, the next one starts it now */
static void log_drop_oldest(void)
{
	struct sample *old = log_at(0), *next;

	if (log_count > 1) {
		next = log_at(1);
		if (old->seg && !next->seg) {
			next->seg = 1;
			next->wall = old->wall ? old->wall + (next->on - old->on) : 0;
		}
	}
	log_first = (log_first + 1) % LOG_MAX;
	log_count--;
}

static void log_push(const struct sample *s)
{
	if (log_count == LOG_MAX)
		log_drop_oldest();
	*log_at(log_count) = *s;
	log_count++;
	/* the window: the last 24 h of ON time */
	while (log_count && log_at(0)->on <= s->on - LOG_SPAN)
		log_drop_oldest();
}

/* 1 = a sample was taken */
static int log_tick(double now, int pct, int charging, int charger)
{
	struct sample s;

	if (pct < 0)
		return 0;
	if (log_next > 0 && now < log_next)
		return 0;
	/* a whole interval missed (a stall): the ON times would no longer
	 * follow from the start, so this is a new segment */
	if (log_next > 0 && now - log_next >= LOG_INTERVAL)
		log_next = 0;
	memset(&s, 0, sizeof(s));
	if (log_next == 0 || !log_count) {
		s.seg = 1;
		s.on = on_now(now);
		/* always after the sample before it: a segment that does not
		 * move on in time would be dropped at the next load */
		if (log_count && s.on <= log_at(log_count - 1)->on)
			s.on = log_at(log_count - 1)->on + 1;
		s.wall = wall_now();
		log_next = now;
	} else {
		s.on = log_at(log_count - 1)->on + LOG_INTERVAL;
	}
	if (s.on < 0 || s.on > ON_MAX)
		return 0;	/* only after a damaged clock: nothing kept */
	log_next += LOG_INTERVAL;
	s.pct = (signed char)(pct > 100 ? 100 : pct);
	s.chg = !charger ? 'b' : charging ? 'c' : 'f';
	s.scr = standby ? 's' : dimmed ? 'd' : 'o';
	log_push(&s);
	return 1;
}

static void log_text(FILE *f)
{
	int k;

	fprintf(f, "v=1\ninterval=%d\nspan=%d\nend=%lld\n", LOG_INTERVAL, LOG_SPAN,
		log_count ? log_at(log_count - 1)->on : 0LL);
	for (k = 0; k < log_count; k++) {
		const struct sample *s = log_at(k);

		if (s->seg || !k)
			fprintf(f, "%sseg=%lld %lld", k ? "\n" : "", s->on, s->wall);
		fprintf(f, " %d%c%c", s->pct, s->chg, s->scr);
	}
	if (log_count)
		fputc('\n', f);
}

/* the totals of the last 24 hours of ON time */
static void apps_totals(long long on, double *secs, long *drop)
{
	long long cur = on / HOUR_S;
	int h, k;

	memset(secs, 0, FG_MAX * sizeof(*secs));
	memset(drop, 0, FG_MAX * sizeof(*drop));
	for (h = 0; h < HOURS; h++) {
		if (!hours[h].n || hours[h].hour <= cur - HOURS || hours[h].hour > cur)
			continue;
		for (k = 0; k < hours[h].n; k++) {
			secs[hours[h].u[k].fg] += hours[h].u[k].secs;
			drop[hours[h].u[k].fg] += hours[h].u[k].drop_m;
		}
	}
}

static void apps_text(FILE *f, long long on)
{
	double secs[FG_MAX];
	long drop[FG_MAX], total = 0;
	int order[FG_MAX], n = 0, i, j;

	apps_totals(on, secs, drop);
	for (i = 0; i < FG_MAX; i++) {
		if (!fgs[i].kind || (secs[i] < 0.5 && !drop[i]))
			continue;
		total += drop[i];
		/* the biggest drop first, then the longest in front */
		for (j = n++; j > 0; j--) {
			int o = order[j - 1];

			if (drop[o] > drop[i] || (drop[o] == drop[i] && secs[o] >= secs[i]))
				break;
			order[j] = o;
		}
		order[j] = i;
	}
	fprintf(f, "v=1\nspan=%d\ntotal_m=%ld\n", LOG_SPAN, total);
	for (j = 0; j < n; j++) {
		i = order[j];
		fprintf(f, "%s %s %ld %ld %ld %lld\n", fg_kind_word(fgs[i].kind),
			fgs[i].name, (long)(secs[i] + 0.5), drop[i],
			total ? (long)((drop[i] * 1000LL + total / 2) / total) : 0L,
			on - fgs[i].last_on < 0 ? 0LL : on - fgs[i].last_on);
	}
}

/* the log, then what the estimate needs to go on: the saved form */
static void battlog_text(FILE *f, long long on)
{
	int i, h, k;

	log_text(f);
	fprintf(f, "on=%lld\n", on);
	for (i = 0; i < FG_MAX; i++)
		if (fgs[i].kind)
			fprintf(f, "fg=%d %c %s %lld\n", i, fgs[i].kind, fgs[i].name,
				fgs[i].last_on);
	for (h = 0; h < HOURS; h++) {
		if (!hours[h].n)
			continue;
		fprintf(f, "h=%lld", hours[h].hour);
		for (k = 0; k < hours[h].n; k++)
			fprintf(f, " %d:%ld:%ld", hours[h].u[k].fg,
				(long)(hours[h].u[k].secs + 0.5), hours[h].u[k].drop_m);
		fputc('\n', f);
	}
}

enum { OUT_LOG, OUT_APPS, OUT_SAVE };

struct battlog_out {
	int what;
	long long on;
};

static void battlog_text_for(FILE *f, const void *arg)
{
	const struct battlog_out *o = arg;

	if (o->what == OUT_LOG)
		log_text(f);
	else if (o->what == OUT_APPS)
		apps_text(f, o->on);
	else
		battlog_text(f, o->on);
}

static int battlog_write(const char *path, const char *tmp, int what, long long on)
{
	struct battlog_out o = { what, on };

	return write_atomic(path, tmp, battlog_text_for, &o);
}

static void battlog_publish(double now)
{
	long long on = on_now(now);

	battlog_write(BATTLOG_PUB, BATTLOG_PUB_TMP, OUT_LOG, on);
	battlog_write(BATTAPPS_PUB, BATTAPPS_PUB_TMP, OUT_APPS, on);
	battlog_write(BATTLOG_RUN, BATTLOG_RUN_TMP, OUT_SAVE, on);
}

/* "87bo": the charge and the two letters */
static int sample_parse(const char *t, struct sample *s)
{
	int pct = 0, digits = 0;

	while (*t >= '0' && *t <= '9') {
		if (++digits > 3)
			return -1;
		pct = pct * 10 + (*t++ - '0');
	}
	if (!digits || pct > 100 || !t[0] || !strchr("bcf", t[0]) ||
	    !t[1] || !strchr("ods", t[1]) || t[2])
		return -1;
	s->pct = (signed char)pct;
	s->chg = t[0];
	s->scr = t[1];
	return 0;
}

static void battlog_clear(void)
{
	log_first = log_count = 0;
	memset(fgs, 0, sizeof(fgs));
	memset(hours, 0, sizeof(hours));
	memset(pend, 0, sizeof(pend));
	pend_total = 0;
	on_base = 0;
}

/* a whole number from 0 to hi and nothing else; 0 = ok. Out of range,
 * including what does not fit in a long long, is refused, never cut. */
static int num_in(const char *s, long long hi, long long *out)
{
	long long v;

	if (!s || parse_ll(s, &v) || v < 0 || v > hi)
		return -1;
	*out = v;
	return 0;
}

/* "fg:secs:drop" of an h= line; 0 = ok */
static int use_parse(char *t, struct hour_use *u)
{
	char *secs = strchr(t, ':'), *drop;
	long long v;

	if (!secs)
		return -1;
	*secs++ = 0;
	drop = strchr(secs, ':');
	if (!drop)
		return -1;
	*drop++ = 0;
	if (num_in(t, FG_MAX - 1, &v))
		return -1;
	u->fg = (int)v;
	if (num_in(secs, HOUR_S * 2, &v))
		return -1;
	u->secs = (double)v;
	if (num_in(drop, 100000, &v))	/* more than 100 % in an hour: no */
		return -1;
	u->drop_m = (long)v;
	return 0;
}

/* Read the saved form. Every line is checked on its own and a bad one is
 * skipped: a damaged file costs what is damaged, not the whole day. A
 * segment must not go back in time, nothing may lie after the saved ON
 * time, no number may pass ON_MAX, and reading stops after 64 KiB (the
 * file is about 2 KB). 0 = a log was there. */
static int battlog_load_file(const char *path)
{
	char line[4096];
	long long saved_on = -1, last_on = -1;
	FILE *f = fopen(path, "re");
	size_t total = 0;
	int first = 1, h, k, n;

	if (!f)
		return -1;
	battlog_clear();
	while (fgets(line, sizeof(line), f)) {
		char *value, *tok, *save;
		long long a, b;

		total += strlen(line);
		if (total > BATTLOG_READ_MAX)
			break;
		line[strcspn(line, "\r\n")] = 0;
		if (first) {
			first = 0;
			if (strcmp(line, "v=1"))
				break;	/* not ours, or another version */
			saved_on = 0;
			continue;
		}
		if ((value = value_of(line, "on"))) {
			if (!num_in(value, ON_MAX, &a))
				saved_on = a;
		} else if ((value = value_of(line, "seg"))) {
			struct sample s;
			char *ton = strtok_r(value, " ", &save);
			char *twall = strtok_r(NULL, " ", &save);
			int i = 0;

			if (num_in(ton, ON_MAX, &a) || num_in(twall, ON_MAX, &b) ||
			    a <= last_on)
				continue;
			memset(&s, 0, sizeof(s));
			while (i < LOG_MAX && (tok = strtok_r(NULL, " ", &save))) {
				if (sample_parse(tok, &s))
					break;	/* the rest of a damaged line goes */
				/* a <= ON_MAX and i < LOG_MAX: no overflow */
				s.on = a + (long long)i * LOG_INTERVAL;
				if (s.on > ON_MAX)
					break;
				s.seg = !i;
				s.wall = !i && b >= WALL_MIN ? b : 0;
				if (log_count == LOG_MAX)
					log_drop_oldest();
				*log_at(log_count) = s;
				log_count++;
				last_on = s.on;
				i++;
			}
		} else if ((value = value_of(line, "fg"))) {
			char *ti = strtok_r(value, " ", &save);
			char *tk = strtok_r(NULL, " ", &save);
			char *tn = strtok_r(NULL, " ", &save);
			char *tl = strtok_r(NULL, " ", &save);

			if (num_in(ti, FG_MAX - 1, &a) || !tk || strlen(tk) != 1 ||
			    !strchr("meas", tk[0]) || !tn || !fg_name_ok(tn) ||
			    num_in(tl, ON_MAX, &b) || strtok_r(NULL, " ", &save))
				continue;
			fgs[a].kind = tk[0];
			snprintf(fgs[a].name, sizeof(fgs[0].name), "%s", tn);
			fgs[a].last_on = b;
		} else if ((value = value_of(line, "h"))) {
			struct hour hr;

			memset(&hr, 0, sizeof(hr));
			tok = strtok_r(value, " ", &save);
			if (num_in(tok, ON_MAX / HOUR_S, &a))
				continue;
			hr.hour = a;
			while ((tok = strtok_r(NULL, " ", &save)) && hr.n < FG_PER_HOUR)
				if (!use_parse(tok, &hr.u[hr.n]))
					hr.n++;
			if (hr.n)
				hours[hour_slot(a)] = hr;
		}
	}
	fclose(f);
	if (saved_on < 0) {
		battlog_clear();
		return -1;
	}
	if (last_on > saved_on)
		saved_on = last_on;	/* never before its own samples */
	/* what refers to nothing, or lies ahead of the saved time, goes */
	for (h = 0; h < HOURS; h++) {
		if (hours[h].hour > saved_on / HOUR_S) {
			hours[h].n = 0;
			continue;
		}
		for (k = n = 0; k < hours[h].n; k++)
			if (fgs[hours[h].u[k].fg].kind)
				hours[h].u[n++] = hours[h].u[k];
		hours[h].n = n;
	}
	for (k = 0; k < FG_MAX; k++)
		if (fgs[k].kind && fgs[k].last_on > saved_on)
			fgs[k].last_on = saved_on;
	while (log_count && log_at(0)->on <= saved_on - LOG_SPAN)
		log_drop_oldest();
	/* one second on: the start that follows is a segment of its own,
	 * strictly after everything saved, so the next load keeps it */
	on_base = saved_on + 1;
	return 0;
}

static void fg_watch_reset(void);

/* at start: this boot's copy if the monitor was started again, else the
 * one saved at the last shutdown */
void battlog_start(double now)
{
	if (battlog_load_file(BATTLOG_RUN) && battlog_load_file(BATTLOG_SAVED))
		battlog_clear();
	on_ref = now;
	log_next = 0;		/* the first sample starts a new segment */
	acct_t = -1;
	acct_pct = -1;
	fg_watch_reset();		/* the launch files that are there count */
	fg_scan_until = now + 1;	/* look once for a game already running */
}

/* at the clean shutdown, with the battery file */
void battlog_save(double now)
{
	battlog_write(BATTLOG_SAVED, BATTLOG_SAVED_TMP, OUT_SAVE, on_now(now));
}

/* every battery tick */
void battlog_tick(double now, int pct, int seeded, int charging, int charger)
{
	acct_tick(now, pct, seeded, charger);
	if (log_tick(now, pct, charging, charger))
		battlog_publish(now);
}

/* ---- what is in front */

static void fg_set(char kind, const char *name, pid_t pid)
{
	fg_kind_now = kind;
	snprintf(fg_name_now, sizeof(fg_name_now), "%s", name);
	fg_pid = pid;
	fg_comm[0] = 0;		/* the finder notes the name it saw */
}

/* the first emulator found, the way standby finds them; 0 = none */
static pid_t emu_find(char *comm, size_t len)
{
	DIR *d = opendir(PROC_DIR);
	struct dirent *e;
	pid_t found = 0;

	if (!d)
		return 0;
	while (!found && (e = readdir(d))) {
		pid_t pid;

		if (e->d_name[0] < '0' || e->d_name[0] > '9')
			continue;
		pid = (pid_t)atoi(e->d_name);
		if (!proc_comm(pid, comm, len) &&
		    (!strcmp(comm, "retroarch") || !strcmp(comm, "pcsx4all") ||
		     !strcmp(comm, "x7-files")))
			found = pid;
	}
	closedir(d);
	return found;
}

/* a user app (x7-launch: /run/x7-app.pid, its id in /run/x7-emu.app), else
 * an emulator (a built-in app like "retroarch" is the emulator itself) */
static void fg_scan(void)
{
	char comm[16], id[64];
	pid_t pid = app_pid_live(comm, sizeof(comm));

	if (pid > 0) {
		if (read_file(EMU_APP, id, sizeof(id)) || !fg_name_ok(id))
			snprintf(id, sizeof(id), "app");
		fg_set('a', id, pid);
		snprintf(fg_comm, sizeof(fg_comm), "%s", comm);
		return;
	}
	pid = emu_find(comm, sizeof(comm));
	if (pid > 0) {
		fg_set('e', comm, pid);
		snprintf(fg_comm, sizeof(fg_comm), "%s", comm);
	}
}

/* one of the files x7-launch makes or removes for every launch: a change
 * (made, replaced, rewritten or gone) since the last look? */
static int fg_watch_changed(struct fg_watch *w)
{
	struct stat st;
	int changed;

	if (stat(w->path, &st)) {
		changed = w->there;
		w->there = 0;
		return changed;
	}
	changed = !w->there || st.st_ino != w->ino ||
		  st.st_mtim.tv_sec != w->mtime.tv_sec ||
		  st.st_mtim.tv_nsec != w->mtime.tv_nsec;
	w->there = 1;
	w->ino = st.st_ino;
	w->mtime = st.st_mtim;
	return changed;
}

static void fg_watch_reset(void)
{
	size_t i;

	for (i = 0; i < sizeof(fg_watches) / sizeof(fg_watches[0]); i++) {
		fg_watches[i].there = 0;
		fg_watches[i].ino = 0;
		memset(&fg_watches[i].mtime, 0, sizeof(fg_watches[i].mtime));
	}
}

/* Every second, without a look through /proc: the program found is
 * checked by its name, so a number the kernel gave to another process
 * since does not count. /proc is searched only for FG_SCAN_S after
 * x7-launch made its command FIFO, wrote the app's id or its pid file, or
 * removed the last game's files, which it does for every launch (it may
 * wait 30 s for the memory before the program starts). */
void fg_tick(double now)
{
	char comm[16];
	size_t i;
	int changed = 0;

	if (fg_pid > 0 && (proc_comm(fg_pid, comm, sizeof(comm)) ||
			   (fg_comm[0] && strcmp(comm, fg_comm))))
		fg_set('m', "menu", 0);
	for (i = 0; i < sizeof(fg_watches) / sizeof(fg_watches[0]); i++)
		changed |= fg_watch_changed(&fg_watches[i]);
	if (changed) {
		fg_scan_until = now + FG_SCAN_S;
		fg_scan_next = 0;
	}
	if (fg_pid <= 0 && now < fg_scan_until && now >= fg_scan_next) {
		fg_scan_next = now + 2;
		fg_scan();
	}
}
