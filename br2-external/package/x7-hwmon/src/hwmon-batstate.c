// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-batstate - the battery's state file: the charge shown, the time
 * left, the cycles, the last full charge.
 */
#include "hwmon.h"

/* ------------------------------------------------------- battery state */

/*
 * The Battery settings page reads /run/x7-battery.state. It holds one
 * key=value per line and is written through a temporary file and rename, so
 * a reader never sees half of it:
 *
 *   percent=87           the charge to show: the 16-sample average with a
 *                        phone-like 1 % hysteresis (down on battery or a
 *                        cable that does not carry the console, up while
 *                        charging), -1 = not known
 *   percent_raw=86       the kernel's own single-sample capacity, for
 *                        diagnostics only, -1 = not readable
 *   charging=0|1         the charger carries the console (dc_feeds) and
 *                        the charge shown is below 100
 *   charger=0|1          a cable is in the DC port
 *   minutes_left=214     running on battery: minutes to empty from the
 *                        drain of the last 10-30 min, -1 = not known yet
 *                        or more than a day away
 *   minutes_to_full=-1   while charging: minutes to full the same way
 *   cycles=12.3          full-equivalent discharges since the card was
 *                        made, one decimal of a cycle
 *   full_at=1765900000   when the battery last reached full (wall clock,
 *                        only if the clock was set), 0 = not known
 *   on_since_full_s=...  seconds with the screen lit since that full
 *                        charge, -1 = no full charge seen yet
 *   health=unknown       there is no capacity or health reading in this
 *                        hardware; the field says so instead of a guess
 *   warn_seq=3           counts the low-battery warnings (see warn_check())
 *   warn_armed=1         0 once this discharge has been warned about
 *
 * The state file is only rewritten when a value changes; percent_raw, the
 * estimates and the seconds count are written at most every 10 s. There are
 * no extra wakeups: everything runs on the existing once-a-second battery
 * tick.
 *
 * The running cycle count, the last full time and the screen-lit time are
 * kept in /boot/x7game/battery, written through a temporary file and
 * rename. That FAT write is delayed a few seconds, limited to one scheduled
 * write per 10 min, and done when a whole cycle is completed, when the
 * battery reaches full (after it went below 95 % or was off the charger for
 * 10 min), and at a clean SIGTERM - not every tick. POWER and the
 * low-battery cutoff start the power-off first and save on the SIGTERM
 * that follows, so a slow card cannot delay them.
 *
 * Rates use CLOCK_BOOTTIME (uptime), so setting the wall clock does not
 * disturb them. The wall clock is only read for "when was it full".
 */

struct bat_values {
	int percent, percent_raw, charging, charger;
	int minutes_left, minutes_to_full;
	long cycles10;		/* tenths of a full-equivalent discharge */
	long long full_at;
	long on_since_full_s;
	unsigned long warn_seq;
	int warn_armed;
};

static long cycle_pct10;	/* charge that went out, in tenths of a percent */
static long bat_whole_seen;	/* cycle_pct10 / BAT_CYCLE_FULL already saved */
static long long full_at;	/* wall-clock time of the last full charge; 0 = none */
static double on_since_full_s = -1;	/* seconds with the screen lit since then; -1 = none */
static double bat_save_at;	/* write the saved file at this uptime; 0 = saved */
static double bat_last_save_at = -1;	/* uptime of the last actual SD write */
static double bat_last_update = -1;	/* uptime of the previous tick; -1 = not yet */
static int bat_low_pct10 = -1;	/* lowest average since the charger was last changed */
static int bat_rate_charger = -1;	/* charger state the samples belong to */
static int bat_at_full;		/* already reached full on this charge */
static double bat_charger_off_at = -1;	/* uptime the charger was unplugged; -1 = plugged */
static double bat_high_since = -1;	/* average has been >3 % above the shown value since */
static double bat_last_sample;	/* uptime of the last rate sample; 0 = none */
static double rate_t[BAT_RATE_MAX];
static int rate_p[BAT_RATE_MAX];
static int rate_head, rate_count;
static double bat_state_at;	/* uptime of the last state file write */
static struct bat_values bat_written;
static int bat_written_valid;

/* the published charge: the averaged reading, but one step at a time and
 * only in the direction the battery is going (down on battery, up while
 * charging; on battery a value more than 3 % above the shown one may climb
 * slowly after a minute, so a low start-up seed can correct itself). Seeded
 * at start once the 16-sample ring is full; before that the first raw kernel
 * value is shown. A charger change keeps the shown value and only switches the
 * allowed direction, so the charger's voltage step cannot move it. */
static int bat_hyst_pct = -1;
static int bat_hyst_seeded;
static int bat_hyst_charger = -1;
static double bat_hyst_at;

long long wall_now(void)
{
	time_t t = time(NULL);

	/* before 2025 the clock was never set on this console */
	return (long long)t >= WALL_MIN ? (long long)t : 0;
}

/* the charge as the frontend's battery icon shows it: the kernel reads the
 * ADC once and turns it into a whole percent. Our own averaged value is only
 * a fallback while that file cannot be read. */
static int battery_percent(void)
{
	long v = read_long(BATTERY_CAPACITY, -1);

	if (v < 0 || v > 100)
		return -1;
	return (int)v;
}

static void rate_clear(void)
{
	rate_head = rate_count = 0;
	bat_last_sample = 0;
}

static void rate_push(double t, int p)
{
	if (rate_count == BAT_RATE_MAX) {
		rate_head = (rate_head + 1) % BAT_RATE_MAX;
		rate_count--;
	}
	rate_t[(rate_head + rate_count) % BAT_RATE_MAX] = t;
	rate_p[(rate_head + rate_count) % BAT_RATE_MAX] = p;
	rate_count++;
}

/* Linear fit over the samples of the last 30 min, in pct10 per minute.
 * 0 = not enough samples yet (or the console was asleep so long that the
 * newest sample is stale and says nothing about now). */
static double battery_rate(double now)
{
	double t0, tl, su = 0, sp = 0, suu = 0, sup = 0, den;
	int first = 0, n, i;

	if (rate_count < 2)
		return 0;
	while (first < rate_count) {
		t0 = rate_t[(rate_head + first) % BAT_RATE_MAX];
		if (t0 >= now - BAT_RATE_WINDOW)
			break;
		first++;
	}
	n = rate_count - first;
	if (n < 2)
		return 0;
	t0 = rate_t[(rate_head + first) % BAT_RATE_MAX];
	tl = rate_t[(rate_head + rate_count - 1) % BAT_RATE_MAX];
	if (tl - t0 < BAT_RATE_MIN_SPAN || now - tl > 120)
		return 0;
	for (i = first; i < rate_count; i++) {
		double u = rate_t[(rate_head + i) % BAT_RATE_MAX] - t0;
		double p = rate_p[(rate_head + i) % BAT_RATE_MAX];

		su += u;
		sp += p;
		suu += u * u;
		sup += u * p;
	}
	den = n * suu - su * su;
	if (den <= 0)
		return 0;
	return (n * sup - su * sp) / den * 60.0;
}

static void battery_state_text(FILE *f, const void *arg)
{
	const struct bat_values *v = arg;
	char cycles[24];

	snprintf(cycles, sizeof(cycles), "%ld.%ld", v->cycles10 / 10, v->cycles10 % 10);
	fprintf(f,
		"percent=%d\npercent_raw=%d\ncharging=%d\ncharger=%d\n"
		"minutes_left=%d\nminutes_to_full=%d\ncycles=%s\n"
		"full_at=%lld\non_since_full_s=%ld\nhealth=unknown\nwarn_seq=%lu\n"
		"warn_armed=%d\n",
		v->percent, v->percent_raw, v->charging, v->charger,
		v->minutes_left, v->minutes_to_full, cycles, v->full_at,
		v->on_since_full_s, v->warn_seq, v->warn_armed);
}

/* build the state text and write it if something changed. Changes to the
 * charge or the charger go out at once; the estimates and the seconds count
 * at most every BAT_STATE_MIN seconds. */
static void battery_state_write(double now, const struct bat_values *v)
{
	int hard, soft;

	hard = !bat_written_valid ||
	       v->percent != bat_written.percent ||
	       v->charging != bat_written.charging ||
	       v->charger != bat_written.charger ||
	       v->cycles10 != bat_written.cycles10 ||
	       v->full_at != bat_written.full_at ||
	       v->warn_seq != bat_written.warn_seq ||
	       v->warn_armed != bat_written.warn_armed;
	soft = !bat_written_valid ||
	       v->percent_raw != bat_written.percent_raw ||
	       v->minutes_left != bat_written.minutes_left ||
	       v->minutes_to_full != bat_written.minutes_to_full ||
	       v->on_since_full_s != bat_written.on_since_full_s;
	if (!hard && !soft)
		return;
	if (!hard && now - bat_state_at < BAT_STATE_MIN)
		return;
	if (write_atomic(BATTERY_STATE, BATTERY_STATE_TMP, battery_state_text, v))
		return;
	bat_written = *v;
	bat_written_valid = 1;
	bat_state_at = now;
}

/* Each key is applied on its own: a damaged line or file leaves the value
 * already in memory alone rather than dropping the cycle count to zero. */
static void battery_saved_take(const char *key, char *value, void *arg)
{
	long n;
	long long ll;

	(void)arg;
	if (!strcmp(key, "cycles_pct10")) {
		if (!parse_num(value, &n) && n >= 0)
			cycle_pct10 = n > BAT_CYCLES_MAX ? BAT_CYCLES_MAX : n;
	} else if (!strcmp(key, "full_at")) {
		if (!parse_ll(value, &ll))
			full_at = ll >= WALL_MIN ? ll : 0;
	} else if (!strcmp(key, "on_since_full_s")) {
		if (!parse_ll(value, &ll))
			on_since_full_s = ll >= 0 ? (double)ll : -1;
	}
}

void battery_load(void)
{
	for_each_key(BATTERY_SAVED, battery_saved_take, NULL);
	bat_whole_seen = cycle_pct10 / BAT_CYCLE_FULL;
}

static void battery_saved_text(FILE *f, const void *arg)
{
	(void)arg;
	fprintf(f, "cycles_pct10=%ld\nfull_at=%lld\non_since_full_s=%ld\n",
		cycle_pct10, full_at,
		on_since_full_s < 0 ? -1L : (long)(on_since_full_s + 0.5));
}

/* Written through a temporary file and rename, like the other saved files.
 * Scheduled writes are limited to one per BAT_SAVE_MIN; shutdown (force)
 * always writes. If the card is not there the next attempt is a minute
 * later instead of every tick. */
void battery_save(double now, int force)
{
	if (!force && bat_last_save_at >= 0 && now - bat_last_save_at < BAT_SAVE_MIN) {
		bat_save_at = bat_last_save_at + BAT_SAVE_MIN;
		return;
	}
	if (write_atomic(BATTERY_SAVED, BATTERY_SAVED_TMP, battery_saved_text, NULL)) {
		bat_save_at = now + 60;
		return;
	}
	bat_save_at = 0;
	bat_last_save_at = now;
}

/* One battery tick. pct10 is the averaged charge in tenths of a percent,
 * percent the kernel's own value (or -1), charging whether the battery is
 * taking charge now and charger whether the DC port is powered. */
static void battery_state_update(double now, int pct10, int percent,
				 int charging, int charger)
{
	struct bat_values v;
	double slope, dt;
	long whole;
	int m, avg, up_ok, supply = charger && dc_feeds;

	if (bat_save_at && now >= bat_save_at)
		battery_save(now, 0);

	/* the current has turned around: the old slope says nothing about
	 * the new direction, so start collecting again. The lowest average
	 * starts over too, so the first reading on the new side is not
	 * counted as a drop. */
	if (bat_rate_charger != supply) {
		rate_clear();
		bat_low_pct10 = -1;
		bat_high_since = -1;
		bat_rate_charger = supply;
	}
	/* a new full charge only counts after a real drop, or after a while
	 * without a cable */
	if (charger == 0) {
		if (bat_charger_off_at < 0)
			bat_charger_off_at = now;
	} else if (bat_charger_off_at >= 0) {
		if (now - bat_charger_off_at >= BAT_FULL_OFF_MIN)
			bat_at_full = 0;
		bat_charger_off_at = -1;
	}

	avg = pct10 >= 0 ? (pct10 + 5) / 10 : -1;

	/* A phone-like charge for the header: the 16-sample average, not the
	 * kernel's single noisy sample, and only one 1 % step every
	 * BAT_HYST_STEP seconds, down while on battery (or on a cable that
	 * doesn't carry the console) and up on the charger.
	 * A charger change keeps the shown value (the cable makes the ADC
	 * step) and only switches the allowed direction. At start the first
	 * raw value stays until the ring has enough samples to average: the
	 * menu is up by then, and single readings jump by a few percent. */
	if (bat_hyst_charger != supply) {
		if (bat_hyst_charger < 0) {
			bat_hyst_seeded = 0;
			bat_hyst_pct = percent >= 0 ? percent : avg;
		} else {
			bat_high_since = -1;
			bat_hyst_at = now;	/* the usual one-step delay */
		}
		bat_hyst_charger = supply;
	}
	if (!bat_hyst_seeded) {
		if (bat_n >= BAT_SAMPLES && avg >= 0) {
			bat_hyst_pct = avg;
			bat_hyst_seeded = 1;
			bat_hyst_at = now;
		} else if (bat_hyst_pct < 0) {
			bat_hyst_pct = percent;
		}
	}
	if (bat_hyst_pct < 0 && avg >= 0)
		bat_hyst_pct = avg;
	/* a low start-up seed may correct itself slowly: on battery, an
	 * average more than 3 % above the shown value for a full minute
	 * allows the usual 1 % step up */
	up_ok = supply;
	if (!up_ok && bat_hyst_seeded && avg >= 0 && bat_hyst_pct >= 0 &&
	    avg > bat_hyst_pct + 3) {
		if (bat_high_since < 0)
			bat_high_since = now;
		if (now - bat_high_since >= 60)
			up_ok = 1;
	} else {
		bat_high_since = -1;
	}
	if (bat_hyst_seeded && avg >= 0 && bat_hyst_pct >= 0 &&
	    now - bat_hyst_at >= BAT_HYST_STEP) {
		int next = bat_hyst_pct;

		if (avg > bat_hyst_pct && up_ok)
			next++;
		else if (avg < bat_hyst_pct && !supply)
			next--;
		if (next != bat_hyst_pct) {
			bat_hyst_pct = next < 0 ? 0 : next > 100 ? 100 : next;
			bat_hyst_at = now;
		}
	}

	warn_check(bat_hyst_pct, bat_hyst_seeded, supply);

	/* Only a new low since the supply was last changed is charge that
	 * went out. The 16-sample average wanders by a fraction of a level
	 * from ADC noise; summing every downward flicker added several fake
	 * cycles an hour, while the running low only follows a real drain. */
	if (pct10 >= 0 && supply == 0) {
		if (bat_low_pct10 < 0) {
			bat_low_pct10 = pct10;
		} else if (pct10 < bat_low_pct10) {
			cycle_pct10 += bat_low_pct10 - pct10;
			bat_low_pct10 = pct10;
			if (cycle_pct10 > BAT_CYCLES_MAX)
				cycle_pct10 = BAT_CYCLES_MAX;
			whole = cycle_pct10 / BAT_CYCLE_FULL;
			if (whole > bat_whole_seen) {
				bat_whole_seen = whole;
				bat_save_at = now + BAT_SAVE_DELAY;
			}
		}
	}

	if (pct10 >= 0 &&
	    (bat_last_sample == 0 || now - bat_last_sample >= BAT_RATE_SAMPLE)) {
		rate_push(now, pct10);
		bat_last_sample = now;
	}

	/* below 95 % a new full charge may be counted (a charger that flaps
	 * at the top must not rewrite the card every few seconds) */
	if (pct10 >= 0 && pct10 < BAT_FULL_DROP)
		bat_at_full = 0;

	/* on the charger at the top of the scale; the kernel's status already
	 * says "Full" by then, so this does not look at "charging" */
	if (charger == 1 && pct10 >= 995 && !bat_at_full) {
		bat_at_full = 1;
		on_since_full_s = 0;
		full_at = wall_now();
		bat_save_at = now + BAT_SAVE_DELAY;
		say(C_POWER, "Battery: fully charged");
	}

	/* time with the backlight on since that charge; ignore a long stall
	 * so a resume can not add minutes that never happened */
	if (bat_last_update >= 0 && on_since_full_s >= 0 && bl_now > 0) {
		dt = now - bat_last_update;
		if (dt > 0 && dt < 60)
			on_since_full_s += dt;
	}

	memset(&v, 0, sizeof(v));
	v.percent = bat_hyst_pct;
	v.percent_raw = percent;
	v.charging = charging && supply;
	v.charger = !!charger;
	v.minutes_left = -1;
	v.minutes_to_full = -1;
	slope = battery_rate(now);
	if (supply == 0 && pct10 >= 0 && slope < -BAT_RATE_EPS) {
		m = (int)(pct10 / -slope + 0.5);
		if (m < 0)
			m = 0;
		if (m > BAT_EST_MAX)
			m = -1;	/* defence in depth; cannot fire at this epsilon */
		v.minutes_left = m;
	}
	if (v.charging && pct10 >= 0 && slope > BAT_RATE_EPS) {
		m = (int)((1000 - pct10) / slope + 0.5);
		if (m < 0)
			m = 0;
		if (m > BAT_EST_MAX)
			m = -1;
		v.minutes_to_full = m;
	}
	v.cycles10 = cycle_pct10 / 100;
	v.full_at = full_at;
	v.on_since_full_s = on_since_full_s < 0 ? -1 : (long)(on_since_full_s + 0.5);
	v.warn_seq = warn_seq;
	v.warn_armed = warn_armed;

	battery_state_write(now, &v);

	bat_last_update = now;
}

void battery_state_tick(double now)
{
	int charger = dc_online < 0 ? 0 : dc_online;
	int supply = charger && dc_feeds;
	int percent = battery_percent();
	/* until the charge shown is there, not until the driver says "Full":
	 * one reading at the top is enough for that, and the step a good
	 * charger makes gives one from about 92 % on */
	int charging = supply &&
		(bat_hyst_pct < 0 ? percent : bat_hyst_pct) < 100;

	battery_state_update(now, battery_pct10(), percent, charging, charger);
	/* the graph and the estimate follow the charge the header shows */
	battlog_tick(now, bat_hyst_pct, bat_hyst_seeded, charging, supply);
}
