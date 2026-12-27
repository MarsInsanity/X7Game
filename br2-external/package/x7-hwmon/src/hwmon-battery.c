// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-battery - the battery's level, the DC port, and the power-off of a
 * battery that runs out.
 */
#include "hwmon.h"

/* the charger: -1 = not read yet, 0 = on battery, 1 = plugged in */
int dc_online = -1, dc_candidate = -1;
/* 1 = the charger carries the console, 0 = a cable is in, but the battery
 * still drains; means something only while dc_online is 1 */
int dc_feeds = 1;
static long dc_before = -1;	/* the ring's average before the cable came */

/* --------------------------------------------------- battery and DC port */

char stock_levels[256];	/* .../188184d0.power/stock_levels */
int bat_samples[BAT_SAMPLES], bat_n, bat_i;
static int bat_read;		/* the last battery_tick() got a reading */
static int bat_shown = -1;	/* last percentage printed */
static int battery_off_level = BATTERY_OFF_DEFAULT;	/* read once at start; 0 = off */
static double critical_seconds = -1;	/* time spent at or below it; -1 = not low */
static double critical_last;		/* uptime of the last critical_tick() */

static int battery_level(void)
{
	char buf[128];
	char *s;

	if (!stock_levels[0] || read_file(stock_levels, buf, sizeof(buf)))
		return -1;
	s = strstr(buf, "battery=");
	return s ? atoi(s + 8) : -1;
}

/* percentage x10 from an averaged ADC level in tenths (straight line, like
 * the kernel). The boot page's battery line uses this very code, through
 * "x7-hwmon --battery-percent LEVEL", so the two can't differ. */
static int level_pct10(long avg10)
{
	long pct10 = (avg10 - LEVEL_EMPTY * 10) * 100 / (LEVEL_FULL - LEVEL_EMPTY);

	if (pct10 < 0)
		pct10 = 0;
	if (pct10 > 1000)
		pct10 = 1000;
	return (int)pct10;
}

/* the percentage shown for a percentage x10 (battery_tick's rounding) */
static int pct_shown(int pct10)
{
	return (pct10 + 5) / 10;
}

/* the ring's average in tenths of a level, -1 = no reading yet */
static long ring_avg10(void)
{
	long sum = 0;
	int i;

	for (i = 0; i < bat_n; i++)
		sum += bat_samples[i];
	return bat_n ? sum * 10 / bat_n : -1;
}

/* percentage x10 from the averaged ADC level */
int battery_pct10(void)
{
	if (!bat_n)
		return (int)read_long(BATTERY_CAPACITY, -1) * 10;
	return level_pct10(ring_avg10());
}

/* x7-hwmon --battery-percent LEVEL: the percentage the monitor would show
 * for that averaged level (x7-battery's, at power-on), for the boot page;
 * nothing and exit 2 for anything but a level 0..1000 */
int battery_percent_cli(const char *arg)
{
	char *end;
	long v;

	errno = 0;
	v = strtol(arg, &end, 10);
	if (end == arg || *end || errno || v < 0 || v > 1000 || *arg < '0' || *arg > '9')
		return 2;
	printf("%d\n", pct_shown(level_pct10(v * 10)));
	return 0;
}

const char *battery_status(void)
{
	static char status[32];

	if (read_file(BATTERY_STATUS, status, sizeof(status)))
		return "unknown";
	for (char *p = status; *p; p++)
		*p = tolower((unsigned char)*p);
	return status;
}

void battery_tick(int initial)
{
	int level = battery_level(), pct10, shown;

	bat_read = level > 0;
	if (bat_read) {
		bat_samples[bat_i] = level;
		bat_i = (bat_i + 1) % BAT_SAMPLES;
		if (bat_n < BAT_SAMPLES)
			bat_n++;
	}
	pct10 = battery_pct10();
	if (pct10 < 0)
		return;
	shown = pct_shown(pct10);
	if (bat_shown < 0 || initial) {
		bat_shown = shown;
		if (initial)
			say(C_POWER, "Battery: %d%% (%s)", shown, battery_status());
		return;
	}
	/* print only real changes: at least 0.8 % away from what was shown */
	if (shown != bat_shown && abs(pct10 - bat_shown * 10) >= 8) {
		say(C_POWER, "Battery: %d%% (%s %d%%)", shown, shown > bat_shown ? "up from" : "down from",
		    bat_shown);
		bat_shown = shown;
	}
}

static void dc_report(int online, int initial)
{
	if (online)
		say(C_POWER, "DC port: %s -> charging", initial ? "charger connected" : "charger PLUGGED IN");
	else
		say(C_POWER, "DC port: %s -> running on battery", initial ? "empty" : "charger UNPLUGGED");
}

void dc_tick(int initial)
{
	int online = (int)read_long("/sys/class/power_supply/charger/online", -1);

	if (online < 0)
		return;
	if (initial) {
		dc_online = dc_candidate = online;
		dc_report(online, 1);
		return;
	}
	/* two equal readings in a row (0.5 s apart) before reporting */
	if (online != dc_online) {
		if (online == dc_candidate) {
			dc_online = online;
			dc_report(online, 0);
			/* the charger shifts the level: start averaging again
			 * (dc_feeds_tick() compares the two averages) */
			dc_before = online && bat_n >= BAT_SAMPLES / 2 ?
				ring_avg10() : -1;
			dc_feeds = 1;
			bat_n = 0;
			bat_i = 0;
		}
		dc_candidate = online;
	} else {
		dc_candidate = online;
	}
}

/* battery_off_level from x7game.cfg, read once at start: empty, not a whole
 * number or outside 0..LEVEL_FULL means the default; 0 switches the
 * low-battery power-off off; 1..LEVEL_EMPTY would only switch it off too
 * (the battery never reads below LEVEL_EMPTY while the console runs), so it
 * means the default as well */
void read_battery_off_level(void)
{
	char value[256], *end;
	long v;

	if (conf_get("battery_off_level", value, sizeof(value)))
		return;
	errno = 0;
	v = strtol(value, &end, 10);
	if (end == value || *end || errno || v < 0 || v > LEVEL_FULL) {
		say(C_POWER, "battery_off_level=%s is not a level from 0 to %d: using %d",
		    value, LEVEL_FULL, BATTERY_OFF_DEFAULT);
		return;
	}
	/* higher would switch off with a third of the charge left, or at
	 * once on a full battery (a typo like 170 for 130) */
	if (v > BATTERY_OFF_MAX) {
		say(C_POWER, "battery_off_level=%ld is above %d (about a third of the charge): using %d",
		    v, BATTERY_OFF_MAX, BATTERY_OFF_MAX);
		v = BATTERY_OFF_MAX;
	}
	/* a smaller number (a percentage, or a value copied from an older
	 * config) would silently leave only the boot check: once a game
	 * runs, the console would die with X7DATA dirty and no save */
	if (v > 0 && v <= LEVEL_EMPTY) {
		say(C_POWER, "battery_off_level=%ld is below %d (the console dies at about %d): using %d",
		    v, LEVEL_EMPTY + 1, LEVEL_EMPTY, BATTERY_OFF_DEFAULT);
		v = BATTERY_OFF_DEFAULT;
	}
	battery_off_level = (int)v;
}

/* power off cleanly before the battery runs out (not while charging); the
 * hardware itself dies at about level 128. One reading jumps by about
 * +-2 levels, so this uses the average of the stored samples (in tenths of a
 * level, both sides): it counts the time while the average is at or below
 * battery_off_level, and starts again only once the average is more than one
 * level above it.
 *
 * On the charger the driver says "Charging" whatever the battery does (it
 * knows only the cable and the level: patch 0005), but a weak supply under
 * a game's drain still lets it run down to the hardware limit with X7DATA
 * dirty. So there the count runs only while the average has kept falling
 * (see window_falling()): over the long window (TREND_N averages,
 * TREND_EVERY s apart) normally, and near the cutoff over the short one.
 * "Full" or a status that can't be read holds it back.
 *
 * Near the cutoff the long window is too slow: the reading runs a level or
 * so above the true charge there (the cable's voltage step), so the
 * hardware can die while the 5-min window is still filling. Once the
 * average is within a level of battery_off_level a shorter window (FAST_N
 * averages, FAST_EVERY s apart, a half-level fall) decides instead. A
 * supply that keeps the charge up lifts the average out of that zone
 * within the minute, which empties the short window: no cutoff while a
 * working charger tops the battery up. */
#define TREND_EVERY	30
#define TREND_N		11	/* 5 min */
#define TREND_DROP	10	/* one level */
#define TREND_NOISE	5	/* half a level: the 16-reading average's jitter */
#define TREND_SETTLE	60	/* s after the charger appears: its jump relaxes */
#define FAST_EVERY	15
#define FAST_N		7	/* 90 s */
#define FAST_DROP	5	/* half a level: at the cutoff that is already
				 * more than the 16-reading average's jitter */
static long trend[TREND_N];
static int trend_n;
static double trend_at;
static int trend_dc = -1;	/* dc_online at the last tick */
static double trend_from;	/* no trend samples before (the charger's jump) */
static long fast_trend[FAST_N];
static int fast_n;
static double fast_at;

/* one sample per window at most, and a stall (the monitor was held up)
 * starts the window again */
static void window_add(double now, long avg10, int every, int size, long *win,
    int *n, double *at)
{
	if (*n && now - *at < every)
		return;
	if (*n && now - *at > 3 * every)
		*n = 0;			/* a stall: the window starts again */
	if (*n == size) {
		memmove(win, win + 1, (size - 1) * sizeof(win[0]));
		(*n)--;
	}
	win[(*n)++] = avg10;
	*at = now;
}

/* the last three averages of the window at least drop below the first
 * three (a single reading on either side would be the noise), and none
 * above the start by more than TREND_NOISE */
static int window_falling(const long *win, int n, int size, int drop)
{
	long head, tail, top;
	int i;

	if (n < size)
		return 0;
	head = (win[0] + win[1] + win[2]) / 3;
	tail = (win[size - 3] + win[size - 2] + win[size - 1]) / 3;
	if (tail > head - drop)
		return 0;
	top = win[0] > win[1] ? win[0] : win[1];
	if (win[2] > top)
		top = win[2];
	for (i = 3; i < size; i++)
		if (win[i] > top + TREND_NOISE)
			return 0;
	return 1;
}

/* Does a cable in the DC port carry the console? The driver can't tell: it
 * says "Charging" for any cable (patch 0005). The level can: a charger that
 * delivers lifts it by about 4 at once, one that doesn't leaves it where it
 * was (measured on a V2.6). After that, and when the cable was in from the
 * start, the last 15 to 60 min decide: a fall in both halves is the battery
 * draining (a single drop is a brighter screen or the like), a rise is a
 * charger at work. A level that only holds says nothing: between 60 and 80 %
 * it falls by as little as 1.4 an hour on battery alone. */
#define FEEDS_JUMP	15	/* tenths of a level, as the next three */
#define FEEDS_HALF	3	/* the least fall in each half... */
#define FEEDS_FALL	10	/* ...and in all */
#define FEEDS_RISE	8
#define FEEDS_EVERY	30
#define FEEDS_MIN	31	/* 15 min */
#define FEEDS_N		121	/* 60 min */
static long feed_win[FEEDS_N];
static int feed_n;
static double feed_at;

static void dc_feeds_set(int feeds)
{
	if (feeds == dc_feeds)
		return;
	dc_feeds = feeds;
	if (feeds)
		say(C_POWER, "DC port: the charger carries the console");
	else
		say(C_POWER, "DC port: the charger does not carry the console, the battery still drains");
}

static long feed_mean(const long *win, int n)
{
	long sum = 0;
	int i;

	for (i = 0; i < n; i++)
		sum += win[i];
	return sum / n;
}

/* after every battery_tick() */
void dc_feeds_tick(double now)
{
	long avg10 = ring_avg10(), a, b, c, d;
	int q;

	/* a cable that comes or goes empties the ring, too (dc_tick()) */
	if (dc_online != 1 || bat_n < BAT_SAMPLES) {
		feed_n = 0;
		return;
	}
	if (dc_before >= 0) {
		dc_feeds_set(avg10 >= dc_before + FEEDS_JUMP);
		dc_before = -1;
	}
	/* a charger that has filled the battery lets the level sink a little */
	if (dc_feeds && !strcmp(battery_status(), "full")) {
		feed_n = 0;
		return;
	}
	if (!bat_read)		/* the old average again is no level that holds */
		return;
	window_add(now, avg10, FEEDS_EVERY, FEEDS_N, feed_win, &feed_n,
	    &feed_at);
	if (feed_n < FEEDS_MIN)
		return;
	/* the window's quarters */
	q = feed_n / 4;
	a = feed_mean(feed_win, q);
	b = feed_mean(feed_win + q, q);
	c = feed_mean(feed_win + feed_n - 2 * q, q);
	d = feed_mean(feed_win + feed_n - q, q);
	if (a - b >= FEEDS_HALF && c - d >= FEEDS_HALF && a - d >= FEEDS_FALL)
		dc_feeds_set(0);
	else if (d - a >= FEEDS_RISE && a - b < FEEDS_HALF && c - d < FEEDS_HALF)
		dc_feeds_set(1);
}

static void critical_tick_at(double now)
{
	long sum = 0, avg10;
	int i, n = 0;
	double elapsed = now - critical_last;

	critical_last = now;
	if (battery_off_level <= 0) {
		critical_seconds = -1;
		return;
	}
	for (i = 0; i < bat_n; i++)
		if (bat_samples[i] > 0) {
			sum += bat_samples[i];
			n++;
		}
	if (!n)
		return;
	avg10 = sum * 10 / n;
	/* the charger just came (or was there at start): its jump in the
	 * reading relaxes over the first minute, which is no fall */
	if (dc_online == 1 && trend_dc != 1) {
		trend_n = 0;
		fast_n = 0;
		trend_from = now + TREND_SETTLE;
	}
	trend_dc = dc_online;
	if (dc_online == 1) {
		const char *st = battery_status();

		if (strcmp(st, "charging") && strcmp(st, "discharging")) {
			critical_seconds = -1;	/* full, or not known */
			trend_n = 0;
			fast_n = 0;
			return;
		}
		/* no samples until the ring (restarted by dc_tick) is full
		 * again and the jump has settled */
		if (bat_n < BAT_SAMPLES || now < trend_from) {
			critical_seconds = -1;
			return;
		}
		window_add(now, avg10, TREND_EVERY, TREND_N, trend, &trend_n,
		    &trend_at);
		/* the short window only fills within a level of the cutoff;
		 * higher up a charger is clearly keeping up */
		if (avg10 <= (battery_off_level + 1) * 10L)
			window_add(now, avg10, FAST_EVERY, FAST_N, fast_trend,
			    &fast_n, &fast_at);
		else
			fast_n = 0;
		if (!window_falling(trend, trend_n, TREND_N, TREND_DROP) &&
		    !(avg10 <= battery_off_level * 10L &&
		    window_falling(fast_trend, fast_n, FAST_N, FAST_DROP))) {
			critical_seconds = -1;
			return;
		}
	} else {
		trend_n = 0;
		fast_n = 0;
	}
	if (avg10 <= battery_off_level * 10L) {
		if (critical_seconds < 0) {
			critical_seconds = 0;
			if (dc_online == 1)
				say(C_POWER, "Battery critically low (level %ld.%ld) and still falling on the charger: turning off in 30 s",
				    avg10 / 10, avg10 % 10);
			else
				say(C_POWER, "Battery critically low (level %ld.%ld): turning off in 30 s unless a charger is plugged in",
				    avg10 / 10, avg10 % 10);
		} else {
			critical_seconds += elapsed;
		}
		if (critical_seconds >= 30)
			/* no position: the game's own save is all it can
			 * afford, with the cells nearly empty */
			power_off_with("Battery critically low", 0);
	} else if (avg10 > (battery_off_level + 1) * 10L) {
		critical_seconds = -1;		/* clearly above it again */
	}
}

void critical_tick(void)
{
	critical_tick_at(uptime());
}
