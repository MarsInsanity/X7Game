// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-light - the backlight and the Display and Battery settings:
 * brightness, auto-dim, Auto-sleep, the frontend's and the apps' requests.
 */
#include "hwmon.h"

/* ------------------------------------------------------------- backlight */

/*
 * FN + VOL+ / VOL- change the screen brightness; the level is saved on the
 * SD card and set again at the next start. After an idle time the screen dims,
 * and after a longer one (off_after_s, "Auto-sleep") the console switches off
 * cleanly (the same shutdown as the POWER button, so a running game can still
 * save); with "Use standby" on it goes to standby instead, and switches off
 * after off_after_standby_s in standby. Any button brings the level back.
 * Neither the dim nor Auto-sleep happens while the charger is plugged in.
 *
 * The frontend's settings pages only ask: they write /run/x7-display.req and
 * read /run/x7-display.state. The request holds any of the lines
 *   brightness=<10..255>
 *   dim_after_s=<0 = never, 10..86400 seconds>
 *   off_after_s=<0 = never, 60..86400 seconds>
 *   off_after_standby_s=<0 = never, 60..86400 seconds>
 *   use_standby=0|1      what POWER and Auto-sleep do (0: switch off)
 *   low_warn_pct=0|10|15|20  the low-battery warning (0 = off)
 *   active=1
 *   standby=1|0          go to standby now / wake up
 * and is deleted after it has been applied (the frontend writes it with a
 * temporary file and rename, so we never read half a request). "active=1"
 * changes nothing but resets the idle timers (and wakes a standby), for a
 * program that has taken the raw pad over so that we no longer see its
 * button presses. A boxed app's brightness= and active=1 come in
 * /run/x7-display.req.app (x7-sandbox relays them there, so they never
 * replace a request of the frontend's); nothing else counts in that file.
 * The state holds brightness, dim_after_s, off_after_s,
 * dimmed=0|1, standby=0|1, off_after_standby_s, use_standby and
 * low_warn_pct, volume, and while dimmed dim_visible=0|1 (0: the level was
 * at dim_floor already, the dim could not be seen), and is written the same
 * way. The settings are kept in /boot/x7game/brightness and
 * /boot/x7game/display.
 *
 * Waking a dimmed screen is visible to the game too: we never grab the input
 * devices, so the press that brings the light back reaches the emulator as
 * well.
 *
 * The backlight device (nzeus-ram's PWM) is registered early in boot, after
 * the driver has seen the AVP's memory stay quiet for one second; the
 * bootloader's level shows only until then. The memory itself is still
 * released later, after the full 10 s check.
 */
#define BL_SAVED	"/boot/x7game/brightness"
#define BL_SAVED_TMP	"/boot/x7game/brightness.tmp"
#define DISPLAY_SAVED	"/boot/x7game/display"
#define DISPLAY_SAVED_TMP "/boot/x7game/display.tmp"
#define DISPLAY_REQ	"/run/x7-display.req"
#define DISPLAY_TAKEN	(DISPLAY_REQ ".taken")
/* a boxed app's requests, relayed by x7-sandbox into a file of their own:
 * only brightness= and active=1 are taken from it */
#define DISPLAY_REQ_APP	(DISPLAY_REQ ".app")
#define DISPLAY_TAKEN_APP (DISPLAY_REQ ".app.taken")
#define DISPLAY_STATE	"/run/x7-display.state"
#define DISPLAY_STATE_TMP "/run/x7-display.state.tmp"
#define BL_STEP		25	/* about 10 % */
#define DIM_DEFAULT	60	/* auto-dim after a minute of no button press */
#define TIMER_MIN	10	/* auto-dim is never shorter than this */
#define SLEEP_MIN	60	/* auto-sleep is never shorter than a minute */
#define TIMER_MAX	86400
#define REQUEST_MAX	4096	/* more than any request needs */
#define STANDBY_OFF_DEFAULT 7200	/* power off after 2 h in standby */

int bl_level = -1;	/* the user's level; -1 = not known yet */
int bl_now = -1;		/* what it is set to now (level or dimmed) */
int bl_ready;		/* the backlight device accepted our first write */
int dimmed;		/* showing dim_level because of the idle timer */
double dimmed_at;	/* when the current dim started */
double bl_save_at;	/* save the level at this uptime; 0 = saved */
double disp_save_at;	/* save the timers at this uptime; 0 = saved */
double idle_since;	/* uptime of the last button press */
static int dim_after, off_after, dim_level;	/* seconds, seconds, 0..255 */
static int dim_floor = BL_MIN;	/* the dim never goes darker (x7game.cfg dim_floor=) */
static int dim_visible = 1;	/* the last dim was at least DIM_SEEN darker */
#define DIM_SEEN	4	/* a smaller step is not seen */

int off_after_standby;	/* seconds in standby before power-off; 0 = never */
int use_standby;		/* "Use standby": POWER and Auto-sleep go to standby */
#define LOW_WARN_DEFAULT 15
int low_warn_pct = LOW_WARN_DEFAULT;	/* 0 = off, 10, 15 or 20 */

static void activity_at(double now);

/* KEY in x7game.cfg as a number in [lo, hi], else def */
static int conf_num(const char *key, int def, int lo, int hi)
{
	char value[32], *end;
	long v;

	if (conf_get(key, value, sizeof(value)) || !value[0])
		return def;
	v = strtol(value, &end, 10);
	return *end || v < lo || v > hi ? def : (int)v;
}

void bl_write(int v)
{
	FILE *f;

	if (v == bl_now)
		return;
	f = fopen(BACKLIGHT, "we");
	if (!f)
		return;
	fprintf(f, "%d\n", v);
	if (fclose(f) == 0)
		bl_now = v;
}

static void bl_saved_text(FILE *f, const void *arg)
{
	(void)arg;
	fprintf(f, "%d\n", bl_level);
}

/* A rewrite in place would leave the file empty or half written after a
 * power cut at that moment, and the next start would use the bootloader's
 * level instead of the user's. */
void bl_save(void)
{
	bl_save_at = 0;
	write_atomic(BL_SAVED, BL_SAVED_TMP, bl_saved_text, NULL);
}

int bl_percent(int v)
{
	return (v * 100 + BL_MAX / 2) / BL_MAX;
}

static void display_saved_text(FILE *f, const void *arg)
{
	(void)arg;
	fprintf(f, "dim_after_s=%d\noff_after_s=%d\noff_after_standby_s=%d\n"
		"use_standby=%d\nlow_warn_pct=%d\n",
		dim_after, off_after, off_after_standby, use_standby,
		low_warn_pct);
}

/* the timers are tiny and change rarely, but a slider run should not cause
 * one FAT write per step either: same short delay as the brightness */
void display_save(void)
{
	disp_save_at = 0;
	write_atomic(DISPLAY_SAVED, DISPLAY_SAVED_TMP, display_saved_text, NULL);
}

/* 0 = never, else 10..TIMER_MAX seconds */
static int timer_clamp(long v)
{
	if (v <= 0)
		return 0;
	if (v < TIMER_MIN)
		return TIMER_MIN;
	if (v > TIMER_MAX)
		return TIMER_MAX;
	return (int)v;
}

/* 0 = never, else 60..TIMER_MAX seconds; -1 = not usable, callers keep the
 * value they had (a sleep of a few seconds is almost always a typo, and
 * raising it would hide that) */
static int sleep_clamp(long v)
{
	if (v < 0)
		return -1;
	if (v == 0)
		return 0;
	if (v < SLEEP_MIN)
		return -1;
	if (v > TIMER_MAX)
		return TIMER_MAX;
	return (int)v;
}

/* when to dim: the user's auto-dim time, but never so late that the screen
 * switches off without a warning first. A 30 s warning (or half of a shorter
 * sleep) is enough to see the dim and press a button. */
static int dim_threshold(void)
{
	int warn;

	if (!off_after)
		return dim_after;
	warn = off_after - (off_after / 2 < 30 ? off_after / 2 : 30);
	if (!dim_after || dim_after > warn)
		return warn;
	return dim_after;
}

/* the Battery page's choices: Off, 10, 15, 20 % */
static int low_warn_ok(long v)
{
	return v == 0 || v == 10 || v == 15 || v == 20;
}

static void display_state_text(FILE *f, const void *arg)
{
	int level = bl_level >= 0 ? bl_level : 153;	/* the bootloader's level */

	(void)arg;
	/* the newer keys last: an older reader that stops early still works */
	fprintf(f, "brightness=%d\ndim_after_s=%d\noff_after_s=%d\ndimmed=%d\n"
		"standby=%d\noff_after_standby_s=%d\nuse_standby=%d\nlow_warn_pct=%d\n",
		level, dim_after, off_after, dimmed, standby, off_after_standby,
		use_standby, low_warn_pct);
	if (volume >= 0)
		fprintf(f, "volume=%d\n", volume_percent());
	/* only while dimmed: 0 = the dim could not be seen (the level is at
	 * the floor already), so Auto-sleep gives no visible warning */
	if (dimmed)
		fprintf(f, "dim_visible=%d\n", dim_visible);
}

/* the current settings, for the frontend's Display page */
void display_state_write(void)
{
	write_atomic(DISPLAY_STATE, DISPLAY_STATE_TMP, display_state_text, NULL);
}

struct state_level {
	int *out;
	int found;
};

static void state_level_take(const char *key, char *value, void *arg)
{
	struct state_level *s = arg;
	long v;

	if (strcmp(key, "brightness") || parse_num(value, &v))
		return;
	if (v < BL_MIN || v > BL_MAX)
		return;		/* not a level we wrote: ignore it */
	*s->out = (int)v;
	s->found = 1;
}

/* the user's brightness from the last state file (it survives a restart of
 * this program that leaves /run alone); 0 = ok */
static int state_brightness(int *out)
{
	struct state_level s = { out, 0 };

	for_each_key(DISPLAY_STATE, state_level_take, &s);
	return s.found ? 0 : -1;
}

/* Read and apply /run/x7-display.req. The frontend renames a complete file
 * into place. We claim it the same way (rename to .taken) before reading, so
 * a request that arrives while we read is a new file and stays for the next
 * tick. Reading stops at REQUEST_MAX bytes; unknown keys and lines are
 * ignored, and every value is clamped. app: x7-sandbox's file for a boxed
 * app, from which only brightness and active count. */
static void display_request_file(double now, const char *req, const char *taken,
				 int app)
{
	char line[128];
	struct stat st;
	long v;
	int fd, changed = 0, total = 0;
	FILE *f;

	/* one stat per 0.5 s tick: the file is almost always absent */
	if (stat(req, &st) || !S_ISREG(st.st_mode))
		return;
	if (rename(req, taken))
		return;
	/* read what we claimed */
	fd = open(taken, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0) {
		unlink(taken);
		return;
	}
	if (fstat(fd, &st) || !S_ISREG(st.st_mode)) {
		close(fd);
		unlink(taken);
		return;
	}
	f = fdopen(fd, "r");
	if (!f) {
		close(fd);
		unlink(taken);
		return;
	}
	while (total < REQUEST_MAX && fgets(line, sizeof(line), f)) {
		size_t len = strlen(line);
		char *value;

		total += (int)len;
		if (len == sizeof(line) - 1 && line[len - 1] != '\n') {
			int c;		/* over-long line: drop the rest of it */

			while (total < REQUEST_MAX && (c = fgetc(f)) != EOF && c != '\n')
				total++;
			continue;
		}
		line[strcspn(line, "\r\n")] = 0;
		if ((value = value_of(line, "active"))) {
			/* not in standby: a program that reads the pad
			 * sends it on a timer too, and only a real key or
			 * standby=0 may wake the console */
			if (!parse_num(value, &v) && v == 1 && !standby)
				activity_at(now);
			continue;
		}
		if (app && !value_of(line, "brightness"))
			continue;	/* the only other thing an app may ask */
		if ((value = value_of(line, "brightness"))) {
			if (parse_num(value, &v))
				continue;
			if (v < BL_MIN)
				v = BL_MIN;
			if (v > BL_MAX)
				v = BL_MAX;
			/* in standby the level is kept for the wake-up;
			 * the screen stays dark */
			if (bl_level != (int)v) {
				bl_level = (int)v;
				if (bl_ready && !standby)
					bl_write(bl_level);
				dimmed = 0;
				dimmed_at = 0;
				bl_save_at = now + 3;
				changed = 1;
				say(C_SYS, "Brightness set to %d%% (%s)", bl_percent(bl_level),
				    app ? "app" : "Settings");
			} else if (dimmed) {	/* same level, but bring it back */
				dimmed = 0;
				dimmed_at = 0;
				if (bl_ready && !standby)
					bl_write(bl_level);
				changed = 1;
			}
			idle_since = now;	/* the user is here */
		} else if ((value = value_of(line, "dim_after_s"))) {
			if (parse_num(value, &v))
				continue;
			v = timer_clamp(v);
			if (dim_after != (int)v) {
				dim_after = (int)v;
				disp_save_at = now + 3;
				changed = 1;
			}
			idle_since = now;
		} else if ((value = value_of(line, "off_after_s"))) {
			if (parse_num(value, &v))
				continue;
			v = sleep_clamp(v);
			if (v < 0)	/* below the one minute minimum: ignored */
				continue;
			if (off_after != (int)v) {
				off_after = (int)v;
				disp_save_at = now + 3;
				changed = 1;
			}
			idle_since = now;
		} else if ((value = value_of(line, "off_after_standby_s"))) {
			if (parse_num(value, &v))
				continue;
			v = sleep_clamp(v);
			if (v < 0)
				continue;
			if (off_after_standby != (int)v) {
				off_after_standby = (int)v;
				disp_save_at = now + 3;
				changed = 1;
			}
		} else if ((value = value_of(line, "low_warn_pct"))) {
			if (parse_num(value, &v) || !low_warn_ok(v))
				continue;
			if (low_warn_pct != (int)v) {
				low_warn_pct = (int)v;
				disp_save_at = now + 3;
				changed = 1;
			}
		} else if ((value = value_of(line, "use_standby"))) {
			if (parse_num(value, &v) || (v != 0 && v != 1))
				continue;
			if (use_standby != (int)v) {
				use_standby = (int)v;
				disp_save_at = now + 3;
				changed = 1;
			}
		} else if ((value = value_of(line, "standby"))) {
			/* an explicit request works with "Use standby" off
			 * too: it only decides what POWER and Auto-sleep do */
			if (parse_num(value, &v))
				continue;
			if (v == 1)
				standby_enter(now, "asked by the menu");
			else if (v == 0)
				standby_wake(now, "asked by the menu");
		}
	}
	fclose(f);
	unlink(taken);
	if (changed)
		display_state_write();
}

static void display_request(double now)
{
	display_request_file(now, DISPLAY_REQ, DISPLAY_TAKEN, 0);
	display_request_file(now, DISPLAY_REQ_APP, DISPLAY_TAKEN_APP, 1);
}

/* once the device is there: the saved level, else the bootloader's */
static void backlight_init(void)
{
	char buf[32];
	int v = bl_level;

	if (bl_ready || access(BACKLIGHT, W_OK))
		return;
	if (v < BL_MIN || v > BL_MAX) {
		v = -1;
		if (!read_file(BL_SAVED, buf, sizeof(buf)))
			v = atoi(buf);
		if (v < BL_MIN || v > BL_MAX) {
			v = read_file(BACKLIGHT, buf, sizeof(buf)) ? -1 : atoi(buf);
			if (v < BL_MIN || v > BL_MAX)
				v = 153;	/* the bootloader's level */
		}
	}
	bl_level = v;
	bl_now = -1;
	bl_write(bl_level);
	bl_ready = 1;
	say(C_SYS, "Backlight: %d%% (FN + VOL+/VOL- to change)", bl_percent(bl_level));
	display_state_write();
}

/* one line of /boot/x7game/display: what it holds wins, -1 stays when a
 * key is absent or its value is not usable */
static void display_saved_take(const char *key, char *value, void *arg)
{
	long n;
	int v;

	(void)arg;
	if (!strcmp(key, "dim_after_s")) {
		if (!parse_num(value, &n))
			dim_after = timer_clamp(n);
	} else if (!strcmp(key, "off_after_s")) {
		if (!parse_num(value, &n)) {
			v = sleep_clamp(n);
			if (v >= 0)
				off_after = v;
		}
	} else if (!strcmp(key, "off_after_standby_s")) {
		if (!parse_num(value, &n)) {
			v = sleep_clamp(n);
			if (v >= 0)
				off_after_standby = v;
		}
	} else if (!strcmp(key, "use_standby")) {
		if (!parse_num(value, &n) && (n == 0 || n == 1))
			use_standby = (int)n;
	} else if (!strcmp(key, "low_warn_pct")) {
		if (!parse_num(value, &n) && low_warn_ok(n))
			low_warn_pct = (int)n;
	}
}

/* the saved brightness and timers, before the backlight device exists. The
 * timers in /boot/x7game/display win; then the values in x7game.cfg; then
 * the built-in defaults. */
void display_load(void)
{
	char line[128], old[32];
	int v;

	/* a leftover from before auto-sleep: it meant "make the screen dark",
	 * not "switch the console off", so it is only reported, never used */
	if (!conf_get("screen_off_after_s", old, sizeof(old)))
		say(C_SYS, "screen_off_after_s is no longer used; see dim_after_s and off_after_s");
	/* from a test image: POWER is now decided by use_standby */
	if (!conf_get("power_button", old, sizeof(old)))
		say(C_SYS, "power_button is no longer used; see use_standby");

	dim_after = -1;
	off_after = -1;
	off_after_standby = -1;
	use_standby = -1;
	low_warn_pct = -1;
	for_each_key(DISPLAY_SAVED, display_saved_take, NULL);
	if (off_after_standby < 0) {
		v = sleep_clamp(conf_num("off_after_standby_s", STANDBY_OFF_DEFAULT, 0, TIMER_MAX));
		off_after_standby = v < 0 ? STANDBY_OFF_DEFAULT : v;
	}
	/* off unless asked for: switching off saves more battery than standby,
	 * and the console starts quickly */
	if (use_standby < 0)
		use_standby = conf_num("use_standby", 0, 0, 1);
	if (low_warn_pct < 0) {
		low_warn_pct = conf_num("low_warn_pct", LOW_WARN_DEFAULT, 0, 20);
		if (!low_warn_ok(low_warn_pct))
			low_warn_pct = LOW_WARN_DEFAULT;
	}
	if (dim_after < 0)
		dim_after = timer_clamp(conf_num("dim_after_s", DIM_DEFAULT, 0, TIMER_MAX));
	if (off_after < 0) {
		char value[32], *end;
		long n = 0;

		off_after = 0;
		if (!conf_get("off_after_s", value, sizeof(value)) && value[0]) {
			n = strtol(value, &end, 10);
			if (!*end) {
				if (n > 0 && n < SLEEP_MIN) {
					say(C_SYS, "off_after_s=%ld is below 60 s: ignored (0 = never)", n);
					n = 0;
				} else {
					n = sleep_clamp(n);
					if (n < 0)
						n = 0;
				}
				off_after = (int)n;
			}
		}
	}
	dim_level = conf_num("dim_level", 20, 0, BL_MAX);
	if (dim_level < BL_MIN)
		dim_level = BL_MIN;
	/* lower only once the panel was seen to show it (0 would be dark) */
	dim_floor = conf_num("dim_floor", BL_MIN, 1, BL_MAX);

	/* a restarted monitor must not take the dimmed level for the user's
	 * one: the state file holds the user's level, then the saved file */
	if (bl_level < 0 && !state_brightness(&v))
		bl_level = v;
	if (bl_level < 0 && !read_file(BL_SAVED, line, sizeof(line))) {
		v = atoi(line);
		if (v >= BL_MIN && v <= BL_MAX)
			bl_level = v;
	}
	if (bl_level < 0 && !read_file(BACKLIGHT, line, sizeof(line))) {
		v = atoi(line);
		if (v >= BL_MIN && v <= BL_MAX)
			bl_level = v;
	}
	/* only with a real level: a guessed one would win over the saved
	 * brightness if this program restarts before the panel appears */
	if (bl_level >= 0)
		display_state_write();
}

void brightness_step(int up)
{
	if (!bl_ready) {
		say(C_BTN, "FN+VOL%c: brightness not ready yet, a second or two after power-on (the press is ignored)",
		    up ? '+' : '-');
		return;
	}
	bl_level += up ? BL_STEP : -BL_STEP;
	if (bl_level > BL_MAX)
		bl_level = BL_MAX;
	if (bl_level < BL_MIN)
		bl_level = BL_MIN;
	bl_write(bl_level);
	dimmed = 0;
	bl_save_at = uptime() + 3;	/* one SD card write per adjustment */
	display_state_write();
	overlay_publish(OV_BRIGHTNESS, brightness_percent(bl_level));
	say(C_BTN, "FN+VOL%c  (brightness %d%%)", up ? '+' : '-', bl_percent(bl_level));
}

/* a button or stick moved: the idle timers start again, a dimmed screen comes
 * back. The press itself still reaches the game: the devices are not grabbed. */
static void activity_at(double now)
{
	/* the power-off is under way: a button then must not light the screen
	 * the POWER press has made dark */
	if (powering_off)
		return;
	if (standby) {
		standby_wake(now, "input");
		return;
	}
	idle_since = now;
	if (bl_ready && (dimmed || bl_now != bl_level)) {
		bl_write(bl_level);
		if (dimmed) {
			dimmed = 0;
			dimmed_at = 0;
			display_state_write();
		}
	}
}

void activity(void)
{
	activity_at(uptime());
}

/* put the screen at the dim level and remember when, so a sleep that is due
 * at the same time still leaves a visible warning first */
static void dim_now(double now)
{
	/* A level at or below the dim level still dims, to half, or the
	 * warning before Auto-sleep would not show; never below dim_floor
	 * (BL_MIN unless x7game.cfg says less: the PWM rounds a low level
	 * to a few ticks, or none, and a black screen would make the POWER
	 * press meant to wake it a switch-off). A dim too small to see is
	 * still a dim: dim_visible=0 tells the frontend to say so. */
	int level = dim_level < bl_level ? dim_level : bl_level / 2;

	if (level < dim_floor)
		level = dim_floor;
	if (level > bl_level)
		level = bl_level;
	dim_visible = bl_level - level >= DIM_SEEN;
	dimmed = 1;
	dimmed_at = now;
	bl_write(level);
	display_state_write();
	if (dim_visible)
		say(C_SYS, "Screen dimmed (idle); any button brings it back");
	else
		say(C_SYS, "Idle: the screen is too dark to dim visibly (level %d, floor %d)",
		    bl_level, dim_floor);
}

void backlight_tick(double now)
{
	double idle;
	int dim_in;

	display_request(now);
	/* save even before the backlight device is there: a timer change must
	 * not be lost just because the panel is late */
	if (bl_save_at && now >= bl_save_at)
		bl_save();
	if (disp_save_at && now >= disp_save_at)
		display_save();
	if (!bl_ready) {
		backlight_init();
		if (!bl_ready)
			return;
	}
	if (standby_tick(now))
		return;		/* dark and waiting: no dim, no idle timers */
	idle = now - idle_since;
	/* on the charger, or the computer has X7DATA (Transfer files): no
	 * dimming, no sleep */
	if (dc_online == 1 || access(USB_TRANSFER, F_OK) == 0) {
		/* the idle clock stops here; otherwise a long charge would
		 * count as idle and switch the console off the moment the
		 * cable is pulled */
		idle_since = now;
		if (dimmed) {
			dimmed = 0;
			dimmed_at = 0;
			bl_write(bl_level);
			display_state_write();
		}
		return;
	}
	dim_in = dim_threshold();
	if (off_after && idle >= off_after) {
		/* never go dark straight from full brightness: if the sleep
		 * time was reached without a dim (a long stall, or no auto-dim),
		 * dim now and come back 10 s later */
		if (!dimmed) {
			dim_now(now);
			return;
		}
		if (now - dimmed_at < 10)
			return;
		if (!use_standby) {
			if (!auto_off_held(now))
				power_off("Auto-sleep");
			return;
		}
		/* refused (an update is being written...): stay dimmed and
		 * look again a little later, not every tick */
		if (now >= standby_retry_at && standby_enter(now, "Auto-sleep"))
			standby_retry_at = now + STANDBY_RETRY;
		return;
	}
	if (dim_in && idle >= dim_in && !dimmed)
		dim_now(now);
}
