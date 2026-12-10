/* Host harness for the display request/state and idle logic of x7-hwmon.
 * The run-tests.sh script copies x7-hwmon.c here with the runtime paths
 * pointed at a scratch directory, so this file includes the real code. */
#define main hwmon_main
#include "x7-hwmon-test.c"
#undef main

#include <sys/wait.h>

static int fails;

#define CHECK(cond) do { \
	if (!(cond)) { \
		printf("FAIL line %d: %s\n", __LINE__, #cond); \
		fails++; \
	} \
} while (0)

static int file_eq(const char *path, const char *want)
{
	char buf[4096];

	return !read_file(path, buf, sizeof(buf)) && !strcmp(buf, want);
}

static void write_text(const char *path, const char *text)
{
	FILE *f = fopen(path, "we");

	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

static void clean_files(void)
{
	unlink(DISPLAY_REQ);
	unlink(DISPLAY_TAKEN);
	unlink(DISPLAY_REQ ".new");
	unlink(DISPLAY_STATE);
	unlink(DISPLAY_STATE_TMP);
	unlink(BL_SAVED);
	unlink(DISPLAY_SAVED);
	unlink(MARKER);
	unlink(BACKLIGHT);
	unlink(BATTERY_STATE);
	unlink(BATTERY_STATE_TMP);
	unlink(BATTERY_SAVED);
	unlink(BATTERY_SAVED_TMP);
	unlink(BATTERY_CAPACITY);
	unlink(BATTERY_STATUS);
	unlink(OVERLAY_STATE);
	unlink(OVERLAY_STATE_TMP);
	unlink(EMU_INFO);
	unlink(EMU_CMD);
	write_text(CONF, "");
}

static void reset_state(void)
{
	bl_level = -1;
	bl_now = -1;
	bl_ready = 0;
	dimmed = 0;
	dimmed_at = 0;
	bl_save_at = 0;
	disp_save_at = 0;
	idle_since = 0;
	dim_after = DIM_DEFAULT;
	off_after = 0;
	dim_level = 20;
	fn_held = 0;
	powering_off = 0;
	dc_online = 0;
	dc_candidate = 0;
	cycle_pct10 = 0;
	bat_whole_seen = 0;
	full_at = 0;
	on_since_full_s = -1;
	bat_save_at = 0;
	bat_last_save_at = -1;
	bat_last_update = -1;
	bat_low_pct10 = -1;
	bat_rate_charger = -1;
	bat_at_full = 0;
	bat_charger_off_at = -1;
	bat_high_since = -1;
	rate_clear();
	bat_state_at = 0;
	bat_written_valid = 0;
	memset(&bat_written, 0, sizeof(bat_written));
	bat_n = 0;
	bat_i = 0;
	bat_shown = -1;
	bat_hyst_pct = -1;
	bat_hyst_seeded = 0;
	bat_hyst_charger = -1;
	bat_hyst_at = 0;
	volume = -1;
	overlay_seq = 0;
	overlay_pending = 0;
	overlay_kind = OV_VOLUME;
	overlay_percent = 0;
}

static void wait_powered_off(void)
{
	int i;

	for (i = 0; i < 200; i++) {
		if (access(MARKER, F_OK) == 0)
			return;
		usleep(10000);
	}
}

static void test_request_parsing(void)
{
	clean_files();
	reset_state();
	bl_level = 100;
	write_text(DISPLAY_REQ,
		   "garbage\n"
		   "\n"
		   "brightness=abc\n"
		   "dim_after_s=3\n"
		   "off_after_s=999999\n"
		   "brightness=200 trailing\n"
		   "unknown=7\n"
		   "brightness=200\n");
	display_request(100.0);
	CHECK(bl_level == 200);
	CHECK(dim_after == 10);		/* 3 s is below the 10 s minimum */
	CHECK(off_after == 86400);	/* a day is the maximum */
	CHECK(access(DISPLAY_REQ, F_OK) != 0);
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=200\ndim_after_s=10\noff_after_s=86400\ndimmed=0"));
	CHECK(bl_save_at == 103.0);

	/* clamps on the short side */
	write_text(DISPLAY_REQ, "brightness=-5\n");
	display_request(200.0);
	CHECK(bl_level == 10);
	write_text(DISPLAY_REQ, "brightness=999\n");
	display_request(201.0);
	CHECK(bl_level == 255);

	/* a sleep below one minute is ignored, not raised; dim keeps its 10 s
	 * floor and a long sleep is capped */
	off_after = 0;
	write_text(DISPLAY_REQ, "off_after_s=30\n");
	display_request(210.0);
	CHECK(off_after == 0);
	write_text(DISPLAY_REQ, "off_after_s=59\n");
	display_request(211.0);
	CHECK(off_after == 0);
	write_text(DISPLAY_REQ, "off_after_s=60\n");
	display_request(212.0);
	CHECK(off_after == 60);
	write_text(DISPLAY_REQ, "off_after_s=0\n");
	display_request(213.0);
	CHECK(off_after == 0);

	/* an over-long line is skipped whole, not applied half */
	clean_files();
	reset_state();
	dim_after = 60;
	{
		char big[600];
		size_t i;

		memcpy(big, "dim_after_s=", 12);
		for (i = 12; i < sizeof(big) - 2; i++)
			big[i] = '1';
		big[sizeof(big) - 2] = '\n';
		big[sizeof(big) - 1] = 0;
		write_text(DISPLAY_REQ, big);
	}
	display_request(300.0);
	CHECK(dim_after == 60);
	CHECK(access(DISPLAY_REQ, F_OK) != 0);

	/* only garbage: nothing changes, the file is still removed */
	write_text(DISPLAY_REQ, "hello\nnonsense\n=5\nbrightness=\n");
	display_request(301.0);
	CHECK(dim_after == 60);
	CHECK(off_after == 0);
	CHECK(access(DISPLAY_REQ, F_OK) != 0);
}

/* a request that arrives while one is being read must survive; run-tests.sh
 * slows the read only in its copy of the source */
static void test_request_claim(void)
{
	pid_t pid;
	int status;

	clean_files();
	reset_state();
	bl_level = 100;
	write_text(DISPLAY_REQ, "brightness=150\n");
	pid = fork();
	if (pid == 0) {
		usleep(100000);
		write_text(DISPLAY_REQ ".new", "brightness=200\n");
		rename(DISPLAY_REQ ".new", DISPLAY_REQ);
		_exit(0);
	}
	display_request(10.0);
	waitpid(pid, &status, 0);
	CHECK(bl_level == 150);			/* the claimed one was applied */
	CHECK(access(DISPLAY_TAKEN, F_OK) != 0);
	CHECK(file_eq(DISPLAY_REQ, "brightness=200"));
	display_request(11.0);
	CHECK(bl_level == 200);
	CHECK(access(DISPLAY_REQ, F_OK) != 0);
}

/* active=1 only counts as a button press */
static void test_active(void)
{
	clean_files();
	reset_state();
	bl_level = 200;
	bl_now = 20;
	bl_ready = 1;
	dimmed = 1;
	dim_after = 60;
	off_after = 0;
	idle_since = 100;
	write_text(BACKLIGHT, "20\n");
	write_text(DISPLAY_REQ, "active=1\n");
	display_request(500.0);
	CHECK(idle_since == 500.0);
	CHECK(!dimmed);
	CHECK(file_eq(BACKLIGHT, "200"));

	/* active=0 is not a button press */
	idle_since = 600.0;
	write_text(DISPLAY_REQ, "active=0\n");
	display_request(700.0);
	CHECK(idle_since == 600.0);
}

static void test_brightness_step_saves(void)
{
	clean_files();
	reset_state();
	bl_level = 100;
	bl_ready = 1;
	bl_now = 100;
	dim_after = 0;
	off_after = 0;
	idle_since = 10;
	write_text(BACKLIGHT, "100\n");
	brightness_step(1);
	CHECK(bl_level == 125);
	CHECK(file_eq(BACKLIGHT, "125"));
	CHECK(access(BL_SAVED, F_OK) != 0);	/* not saved yet */
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=125\ndim_after_s=0\noff_after_s=0\ndimmed=0"));
	backlight_tick(bl_save_at);	/* 3 s later: one card write */
	CHECK(file_eq(BL_SAVED, "125"));
	CHECK(bl_save_at == 0);
}

/* releases and stick/hat movement count as input too */
static void test_activity_events(void)
{
	struct input in;
	struct input_event ev;

	clean_files();
	reset_state();
	memset(&in, 0, sizeof(in));
	in.fd = -1;
	snprintf(in.name, sizeof(in.name), "test pad");
	bl_level = 200;
	bl_now = 20;
	bl_ready = 1;
	dimmed = 1;
	dim_after = 60;
	off_after = 0;
	write_text(BACKLIGHT, "20\n");

	/* a key release wakes the screen, not only a press */
	idle_since = 0;
	ev.type = EV_KEY;
	ev.code = BTN_EAST;
	ev.value = 0;
	handle_event(&in, &ev);
	CHECK(idle_since != 0);
	CHECK(!dimmed);
	CHECK(file_eq(BACKLIGHT, "200"));

	/* an auto-repeat means the button is still held */
	idle_since = 55;
	ev.value = 2;
	handle_event(&in, &ev);
	CHECK(idle_since != 55);

	/* a stick inside its dead zone does nothing */
	{
		struct input_absinfo stick = {
			.minimum = -1000, .maximum = 1000, .value = 0
		};

		abs_set_info(&in, 0, &stick);
	}
	in.abs_last[0] = 0;
	idle_since = 111;
	ev.type = EV_ABS;
	ev.code = ABS_X;
	ev.value = 100;
	handle_event(&in, &ev);
	CHECK(idle_since == 111);

	/* outside the dead zone it counts */
	ev.value = 600;
	handle_event(&in, &ev);
	CHECK(idle_since != 111);

	/* a hat direction counts once; the same value repeating does not */
	{
		struct input_absinfo hat = {
			.minimum = -1, .maximum = 1, .value = 0
		};

		abs_set_info(&in, 6, &hat);
	}
	in.abs_last[6] = 0;
	idle_since = 222;
	ev.code = ABS_HAT0Y;
	ev.value = -1;
	handle_event(&in, &ev);
	CHECK(idle_since != 222);
	idle_since = 333;
	handle_event(&in, &ev);
	CHECK(idle_since == 333);

	/* a trigger rests at its minimum: small jitter there is not input, a
	 * real pull is (abs_set_info is what add_input() does at open) */
	{
		struct input_absinfo trig = {
			.minimum = 0, .maximum = 255, .value = 0
		};

		abs_set_info(&in, 4, &trig);	/* ABS_Z */
	}
	in.abs_last[4] = 0;
	idle_since = 444;
	ev.code = ABS_Z;
	ev.value = 3;
	handle_event(&in, &ev);
	CHECK(idle_since == 444);
	ev.value = 200;
	handle_event(&in, &ev);
	CHECK(idle_since != 444);
}

/* the screen dims before the sleep, even when auto-dim is off or later */
static void test_dim_warning(void)
{
	clean_files();
	reset_state();
	bl_level = 200;
	bl_now = 200;
	bl_ready = 1;
	dim_after = 0;
	off_after = 120;
	dim_level = 20;
	idle_since = 1000;
	write_text(BACKLIGHT, "200\n");

	backlight_tick(1089);		/* 89 s: still bright */
	CHECK(!dimmed);
	backlight_tick(1090);		/* 30 s before the sleep: dim */
	CHECK(dimmed == 1);
	CHECK(file_eq(BACKLIGHT, "20"));
	backlight_tick(1120);		/* 120 s: sleep */
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));

	/* a later auto-dim does not push the warning out */
	clean_files();
	reset_state();
	bl_level = 200;
	bl_now = 200;
	bl_ready = 1;
	dim_after = 200;
	off_after = 120;
	dim_level = 20;
	idle_since = 1000;
	write_text(BACKLIGHT, "200\n");
	backlight_tick(1089);
	CHECK(!dimmed);
	backlight_tick(1090);
	CHECK(dimmed == 1);
}

/* a jump past the sleep time from full brightness still dims first */
static void test_dim_before_sleep_stall(void)
{
	clean_files();
	reset_state();
	bl_level = 200;
	bl_now = 200;
	bl_ready = 1;
	dim_after = 60;
	off_after = 120;
	dim_level = 20;
	idle_since = 0;
	write_text(BACKLIGHT, "200\n");

	backlight_tick(200.0);		/* 200 s idle: sleep due, but not dimmed */
	CHECK(dimmed == 1);
	CHECK(file_eq(BACKLIGHT, "20"));
	CHECK(access(MARKER, F_OK) != 0);
	backlight_tick(209.9);		/* fewer than 10 s of warning */
	CHECK(access(MARKER, F_OK) != 0);
	backlight_tick(210.0);		/* 10 s of warning: now it may sleep */
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
}

static void test_dim_restore_sleep(void)
{
	clean_files();
	reset_state();
	bl_level = 200;
	bl_now = 200;
	bl_ready = 1;
	dim_after = 60;
	off_after = 120;
	dim_level = 20;
	idle_since = 1000;
	write_text(BACKLIGHT, "200\n");

	backlight_tick(1059);		/* 59 s idle: still bright */
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(!dimmed);

	backlight_tick(1060);		/* 60 s idle: dim */
	CHECK(file_eq(BACKLIGHT, "20"));
	CHECK(dimmed == 1);
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=200\ndim_after_s=60\noff_after_s=120\ndimmed=1"));

	activity();			/* any button */
	idle_since = 1070;
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(!dimmed);
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=200\ndim_after_s=60\noff_after_s=120\ndimmed=0"));

	backlight_tick(1150);		/* dim again after 80 s */
	CHECK(dimmed == 1);
	CHECK(file_eq(BACKLIGHT, "20"));

	backlight_tick(1190);		/* 120 s: clean power-off */
	wait_powered_off();
	CHECK(access(MARKER, F_OK) == 0);
	CHECK(file_eq(MARKER, "off"));
}

/* charging stops the idle clock; unplugging starts a full idle period again */
static void test_charger_blocks(void)
{
	clean_files();
	reset_state();
	bl_level = 200;
	bl_now = 20;
	bl_ready = 1;
	dimmed = 1;
	dim_after = 60;
	off_after = 120;
	idle_since = 0;
	dc_online = 1;			/* on the charger */
	write_text(BACKLIGHT, "20\n");

	backlight_tick(100000);		/* a dimmed screen comes back */
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(!dimmed);

	backlight_tick(200000);		/* long idle: no dim, no power-off */
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(!dimmed);
	CHECK(access(MARKER, F_OK) != 0);

	/* unplug: nothing happens at once, the timers run from now */
	dc_online = 0;
	backlight_tick(200000.5);
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(!dimmed);
	CHECK(access(MARKER, F_OK) != 0);
	backlight_tick(200059);		/* 59 s after unplugging */
	CHECK(!dimmed);
	CHECK(access(MARKER, F_OK) != 0);
	backlight_tick(200060);		/* auto-dim after its configured 60 s */
	CHECK(dimmed == 1);
	CHECK(access(MARKER, F_OK) != 0);
	backlight_tick(200120);		/* full sleep time after unplugging */
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
}

static void test_timer_persistence(void)
{
	clean_files();
	reset_state();
	bl_level = 100;
	dim_after = 60;
	off_after = 0;
	write_text(BACKLIGHT, "100\n");
	write_text(DISPLAY_REQ, "dim_after_s=300\noff_after_s=600\n");
	display_request(500.0);
	CHECK(dim_after == 300);
	CHECK(off_after == 600);
	CHECK(disp_save_at == 503.0);
	backlight_tick(503.0);
	CHECK(file_eq(DISPLAY_SAVED, "dim_after_s=300\noff_after_s=600"));
	CHECK(disp_save_at == 0);

	/* a timer change is saved even when the backlight device is not there */
	clean_files();
	reset_state();
	bl_level = 100;
	bl_ready = 0;
	dim_after = 60;
	write_text(DISPLAY_REQ, "dim_after_s=120\n");
	display_request(700.0);
	backlight_tick(703.0);		/* no BACKLIGHT file: init fails */
	CHECK(!bl_ready);
	CHECK(file_eq(DISPLAY_SAVED, "dim_after_s=120\noff_after_s=0"));
	CHECK(disp_save_at == 0);
}

static void test_load(void)
{
	clean_files();
	reset_state();
	write_text(BL_SAVED, "123\n");
	write_text(DISPLAY_SAVED, "dim_after_s=45\n");
	write_text(CONF, "off_after_s=200\n");
	display_load();
	CHECK(bl_level == 123);
	CHECK(dim_after == 45);
	CHECK(off_after == 200);
	CHECK(dim_level == 20);
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=123\ndim_after_s=45\noff_after_s=200\ndimmed=0"));

	/* the saved timer wins over x7game.cfg */
	write_text(CONF, "dim_after_s=90\noff_after_s=250\n");
	display_load();
	CHECK(dim_after == 45);
	CHECK(off_after == 250);

	/* nothing saved and no config: the built-in defaults */
	clean_files();
	reset_state();
	display_load();
	CHECK(dim_after == 60);
	CHECK(off_after == 0);

	/* the old screen_off_after_s is not used any more (it meant a dark
	 * screen, not switching the console off) */
	clean_files();
	reset_state();
	write_text(CONF, "screen_off_after_s=300\n");
	display_load();
	CHECK(dim_after == 60);
	CHECK(off_after == 0);

	/* a saved 0 (a dark screen) or other invalid level is ignored; the
	 * bootloader's current value is used instead */
	clean_files();
	reset_state();
	write_text(BL_SAVED, "0\n");
	write_text(BACKLIGHT, "180\n");
	display_load();
	CHECK(bl_level == 180);

	/* a saved sleep below one minute is not used: the config value wins */
	clean_files();
	reset_state();
	write_text(DISPLAY_SAVED, "dim_after_s=nonsense\noff_after_s=30\n");
	write_text(CONF, "dim_after_s=120\noff_after_s=200\n");
	display_load();
	CHECK(dim_after == 120);
	CHECK(off_after == 200);

	/* and an unusable config value falls back to "never" */
	write_text(DISPLAY_SAVED, "off_after_s=30\n");
	write_text(CONF, "off_after_s=45\n");
	reset_state();
	display_load();
	CHECK(off_after == 0);

	/* the state file from a restart holds the user's level, not the dim
	 * level: it wins over the saved brightness */
	clean_files();
	reset_state();
	write_text(DISPLAY_STATE, "brightness=123\ndim_after_s=0\noff_after_s=0\ndimmed=1\n");
	write_text(BL_SAVED, "77\n");
	write_text(BACKLIGHT, "180\n");
	display_load();
	CHECK(bl_level == 123);

	/* an invalid state level falls through to the saved brightness */
	reset_state();
	write_text(DISPLAY_STATE, "brightness=5\n");
	display_load();
	CHECK(bl_level == 77);

	/* the dim level is never below the minimum */
	clean_files();
	reset_state();
	write_text(CONF, "dim_level=0\n");
	display_load();
	CHECK(dim_level == BL_MIN);
}

/* SIGTERM writes out a save that is still waiting and then exits */
static void test_stop_flush(void)
{
	pid_t pid;
	int status = 0, i;

	clean_files();
	reset_state();
	bl_level = 100;
	dim_after = 60;
	off_after = 0;
	write_text(CONF, "");
	write_text(DISPLAY_REQ, "dim_after_s=120\n");
	pid = fork();
	if (pid == 0) {
		char *argv[] = { "x7-hwmon", NULL };

		hwmon_main(1, argv);
		_exit(0);
	}
	usleep(2000000);		/* the first tick takes the request, save due later */
	kill(pid, SIGTERM);
	for (i = 0; i < 50; i++) {
		if (waitpid(pid, &status, WNOHANG) == pid)
			break;
		usleep(100000);
	}
	if (i == 50) {
		printf("FAIL line %d: monitor did not exit on SIGTERM\n", __LINE__);
		fails++;
		kill(pid, SIGKILL);
		waitpid(pid, &status, 0);
		return;
	}
	CHECK(WIFEXITED(status));
	CHECK(WEXITSTATUS(status) == 0);
	CHECK(file_eq(DISPLAY_SAVED, "dim_after_s=120\noff_after_s=0"));
}

static void test_battery_state_contents(void)
{
	struct stat a, b;

	clean_files();
	reset_state();
	bl_now = -1;
	battery_state_update(1000.0, 500, 50, 1, 1);
	CHECK(file_eq(BATTERY_STATE,
		      "percent=50\npercent_raw=50\ncharging=1\ncharger=1\n"
		      "minutes_left=-1\nminutes_to_full=-1\ncycles=0.0\n"
		      "full_at=0\non_since_full_s=-1\nhealth=unknown"));
	CHECK(stat(BATTERY_STATE, &a) == 0);

	/* the same values again: the file is not touched */
	battery_state_update(1001.0, 500, 50, 1, 1);
	CHECK(stat(BATTERY_STATE, &b) == 0);
	CHECK(a.st_ino == b.st_ino);

	/* a changed value is written at once */
	battery_state_update(1002.0, 500, 49, 1, 1);
	CHECK(stat(BATTERY_STATE, &b) == 0);
	CHECK(a.st_ino != b.st_ino);
	CHECK(file_eq(BATTERY_STATE,
		      "percent=49\npercent_raw=49\ncharging=1\ncharger=1\n"
		      "minutes_left=-1\nminutes_to_full=-1\ncycles=0.0\n"
		      "full_at=0\non_since_full_s=-1\nhealth=unknown"));
}

/* a steady discharge gives a minutes-left estimate after ten minutes */
static void test_battery_est_drain(void)
{
	int i;

	clean_files();
	reset_state();
	bl_now = 200;
	for (i = 0; i < 30; i++)
		battery_state_update(i * 30.0, 800 - i * 5, 80 - i / 2, 0, 0);
	CHECK(bat_written_valid);
	CHECK(bat_written.charger == 0);
	CHECK(bat_written.minutes_to_full == -1);
	CHECK(bat_written.minutes_left >= 64 && bat_written.minutes_left <= 68);

	/* the last pct10 is 655, the drain 10 pct10/min: 65.5 min left */
	CHECK(bat_written.minutes_left == 66);

	/* the charger starts a new direction: no estimate until it has data */
	battery_state_update(900.0, 655, 65, 0, 1);
	CHECK(bat_written.minutes_left == -1);
	CHECK(bat_written.minutes_to_full == -1);
}

/* a steady charge gives a time to full; unplugging forgets it */
static void test_battery_est_charge(void)
{
	int i;

	clean_files();
	reset_state();
	bl_now = -1;
	for (i = 0; i < 30; i++)
		battery_state_update(i * 30.0, 500 + i * 5, 50 + i / 2, 1, 1);
	CHECK(bat_written.charger == 1);
	CHECK(bat_written.minutes_left == -1);
	/* last pct10 645, rising 10/min: 35.5 min to full */
	CHECK(bat_written.minutes_to_full >= 34 && bat_written.minutes_to_full <= 38);

	battery_state_update(900.0, 645, 64, 0, 0);
	CHECK(bat_written.minutes_left == -1);
	CHECK(bat_written.minutes_to_full == -1);
}

/* a full discharge adds a cycle; the total survives a restart */
static void test_battery_cycles(void)
{
	int i;

	clean_files();
	reset_state();
	bl_now = 0;
	for (i = 0; i <= 100; i++)
		battery_state_update(i * 30.0, 1000 - i * 10, 100 - i / 10, 0, 0);
	CHECK(cycle_pct10 == 1000);
	CHECK(bat_whole_seen == 1);
	CHECK(bat_save_at > 0);
	CHECK(access(BATTERY_SAVED, F_OK) != 0);	/* still waiting for the delay */

	/* at the due time the count reaches the card */
	battery_state_update(3000.0 + BAT_SAVE_DELAY + 1, 0, 0, 0, 0);
	CHECK(bat_save_at == 0);
	CHECK(file_eq(BATTERY_SAVED,
		      "cycles_pct10=1000\nfull_at=0\non_since_full_s=-1"));

	/* a restart loads the count, the full time and the screen-on time */
	full_at = WALL_MIN + 100;
	on_since_full_s = 500;
	battery_save(4000.0, 1);
	reset_state();
	battery_load();
	CHECK(cycle_pct10 == 1000);
	CHECK(bat_whole_seen == 1);
	CHECK(full_at == WALL_MIN + 100);
	CHECK(on_since_full_s == 500);

	/* rising values on battery are not counted as discharge */
	{
		long before = cycle_pct10;

		battery_state_update(4000.0, 500, 50, 0, 0);
		battery_state_update(4030.0, 510, 51, 0, 0);
		CHECK(cycle_pct10 == before);
	}

	/* a damaged saved file keeps the values already in memory */
	reset_state();
	cycle_pct10 = 123;
	full_at = WALL_MIN + 5;
	on_since_full_s = 7;
	write_text(BATTERY_SAVED,
		   "cycles_pct10=nonsense\nfull_at=also\non_since_full_s=no\n");
	battery_load();
	CHECK(cycle_pct10 == 123);
	CHECK(full_at == WALL_MIN + 5);
	CHECK(on_since_full_s == 7);
}

/* an hour of ADC noise on a steady pack must not count as discharges */
static void test_battery_cycles_noise(void)
{
	int ring[16], sum = 0, i;
	unsigned int seed = 12345;

	clean_files();
	reset_state();
	bl_now = 0;
	bat_n = BAT_SAMPLES;
	for (i = 0; i < 16; i++) {
		ring[i] = 164;
		sum += 164;
	}
	for (i = 0; i < 3600; i++) {
		int level, pct10;

		seed = seed * 1103515245u + 12345u;
		level = 164 + (int)((seed >> 16) % 5) - 2;	/* +-2 levels */
		sum += level - ring[i % 16];
		ring[i % 16] = level;
		pct10 = (sum * 10 / 16 - LEVEL_EMPTY * 10) * 100 /
			(LEVEL_FULL - LEVEL_EMPTY);
		battery_state_update(i, pct10,
				     (sum / 16 - LEVEL_EMPTY) * 100 /
				     (LEVEL_FULL - LEVEL_EMPTY), 0, 0);
	}
	/* the old count added about three cycles an hour */
	CHECK(cycle_pct10 < 100);	/* less than 0.1 cycle */
}

/* a real 10 % drain is a tenth of a cycle */
static void test_battery_cycles_real_drain(void)
{
	int i;

	clean_files();
	reset_state();
	bl_now = 0;
	bat_n = BAT_SAMPLES;
	for (i = 0; i <= 600; i++) {
		int pct10 = 770 - i / 6;	/* 10 % over the ten minutes */

		battery_state_update(i, pct10, (pct10 + 5) / 10, 0, 0);
	}
	CHECK(cycle_pct10 == 100);
}

/* a charger flapping at 100 % writes the card at most once */
static void test_battery_full_flap_saves(void)
{
	struct stat a, b;
	int i;

	clean_files();
	reset_state();
	bl_now = -1;
	bat_n = BAT_SAMPLES;
	battery_state_update(0.0, 1000, 100, 1, 1);
	CHECK(bat_at_full == 1);
	CHECK(bat_save_at > 0);
	battery_state_update(5.0, 1000, 100, 1, 1);	/* the delayed save fires */
	CHECK(bat_save_at == 0);
	CHECK(stat(BATTERY_SAVED, &a) == 0);

	for (i = 0; i < 20; i++) {
		double t = 10.0 + i * 10.0;

		battery_state_update(t, 1000, 100, 0, 0);	/* unplug */
		battery_state_update(t + 1.0, 1000, 100, 1, 1);	/* plug again */
	}
	CHECK(bat_at_full == 1);	/* never went below 95 % */
	CHECK(stat(BATTERY_SAVED, &b) == 0);
	CHECK(a.st_ino == b.st_ino);
}

/* reaching full records the wall clock and starts the screen-on count */
static void test_battery_full(void)
{
	clean_files();
	reset_state();
	bl_now = 200;
	battery_state_update(100.0, 1000, 100, 1, 1);
	CHECK(bat_at_full == 1);
	CHECK(on_since_full_s == 0);
	CHECK(full_at == 0 || full_at >= WALL_MIN);
	CHECK(bat_save_at > 0);

	battery_state_update(110.0, 1000, 100, 1, 1);
	CHECK(on_since_full_s >= 9 && on_since_full_s <= 11);
	/* a second tick at full does not restart it */
	battery_state_update(120.0, 1000, 100, 1, 1);
	CHECK(on_since_full_s >= 19 && on_since_full_s <= 21);
}

static int file_has(const char *path, const char *needle)
{
	char buf[4096];

	return !read_file(path, buf, sizeof(buf)) && strstr(buf, needle) != NULL;
}

/* one ADC level as x7-hwmon's own averaged number would be */
static int pct10_of_level(int level)
{
	return (level * 10 - LEVEL_EMPTY * 10) * 100 / (LEVEL_FULL - LEVEL_EMPTY);
}

static int raw_pct_of_level(int level)
{
	return (level - LEVEL_EMPTY) * 100 / (LEVEL_FULL - LEVEL_EMPTY);
}

/* the owner's steady reading: the raw kernel value jumps 72..78, the
 * published one stays at the average (77) */
static void test_battery_hysteresis_steady(void)
{
	static const int levels[] = {
		164, 163, 164, 165, 164, 165, 164, 165, 164, 164, 166, 165
	};
	int i;

	clean_files();
	reset_state();
	bl_now = 200;
	bat_n = BAT_SAMPLES;		/* the ring is full: seed from the average */
	for (i = 0; i < (int)(sizeof(levels) / sizeof(levels[0])); i++)
		battery_state_update(i * 5.0, pct10_of_level(levels[i]),
				     raw_pct_of_level(levels[i]), 0, 0);
	CHECK(bat_hyst_pct == 77);
	CHECK(bat_hyst_seeded);
	CHECK(file_has(BATTERY_STATE, "percent=77\n"));
	CHECK(file_has(BATTERY_STATE, "percent_raw="));
}

/* a 1 %/min drain with the same noise is followed one step at a time */
static void test_battery_hysteresis_drain(void)
{
	int i, published;

	clean_files();
	reset_state();
	bl_now = 200;
	bat_n = BAT_SAMPLES;
	battery_state_update(0.0, 800, 80, 0, 0);
	CHECK(bat_hyst_pct == 80);
	published = bat_hyst_pct;
	for (i = 1; i <= 60; i++) {
		int pct10 = 800 - i * 10 / 6 + ((i * 7) % 11) - 5;

		battery_state_update(i * 10.0, pct10, raw_pct_of_level(164), 0, 0);
		CHECK(bat_hyst_pct <= published);	/* never up on battery */
		published = bat_hyst_pct;
	}
	CHECK(published >= 69 && published <= 71);	/* 80 % - 10 min at 1 %/min */
}

/* charging only goes up, with the same little noise */
static void test_battery_hysteresis_charge(void)
{
	int i, published;

	clean_files();
	reset_state();
	bl_now = -1;
	bat_n = BAT_SAMPLES;
	battery_state_update(0.0, 400, 40, 1, 1);
	CHECK(bat_hyst_pct == 40);
	published = bat_hyst_pct;
	for (i = 1; i <= 60; i++) {
		int pct10 = 400 + i * 10 / 6 + ((i * 5) % 9) - 4;

		battery_state_update(i * 10.0, pct10, raw_pct_of_level(164), 1, 1);
		CHECK(bat_hyst_pct >= published);
		published = bat_hyst_pct;
	}
	CHECK(published >= 49 && published <= 51);
}

/* plugging with the charger's voltage step keeps the shown value; only the
 * allowed direction changes */
static void test_battery_hysteresis_reseed(void)
{
	clean_files();
	reset_state();
	bl_now = 200;
	bat_n = BAT_SAMPLES;
	battery_state_update(0.0, 400, 40, 0, 0);
	CHECK(bat_hyst_pct == 40);
	battery_state_update(30.0, 380, 38, 0, 0);
	CHECK(bat_hyst_pct == 39);		/* one step down after 30 s */

	/* the cable makes the average jump to 55: no jump in the shown value */
	battery_state_update(40.0, 550, 55, 1, 1);
	CHECK(bat_hyst_pct == 39);
	battery_state_update(60.0, 550, 55, 1, 1);
	CHECK(bat_hyst_pct == 40);		/* the usual 1 % step up */

	/* unplugging steps the average down to 30: still no jump */
	battery_state_update(70.0, 300, 30, 0, 0);
	CHECK(bat_hyst_pct == 40);
	battery_state_update(90.0, 300, 30, 0, 0);
	CHECK(bat_hyst_pct == 39);

	/* at start the raw kernel value is shown until the ring is full */
	clean_files();
	reset_state();
	bat_n = 1;
	battery_state_update(0.0, 765, 76, 0, 0);
	CHECK(bat_hyst_pct == 76);
	CHECK(!bat_hyst_seeded);
	bat_n = BAT_SAMPLES;
	battery_state_update(1.0, 765, 76, 0, 0);
	CHECK(bat_hyst_pct == 77);		/* now the average can seed it */
	CHECK(bat_hyst_seeded);
}

/* a low start-up seed climbs slowly when the average stays well above it */
static void test_battery_low_seed_correction(void)
{
	clean_files();
	reset_state();
	bl_now = -1;
	bat_n = BAT_SAMPLES;
	battery_state_update(0.0, 400, 40, 0, 0);
	CHECK(bat_hyst_pct == 40);
	battery_state_update(20.0, 460, 46, 0, 0);
	CHECK(bat_hyst_pct == 40);	/* more than 3 % above, but only 20 s */
	battery_state_update(40.0, 460, 46, 0, 0);
	CHECK(bat_hyst_pct == 40);
	battery_state_update(60.0, 460, 46, 0, 0);
	CHECK(bat_hyst_pct == 40);
	battery_state_update(80.0, 460, 46, 0, 0);
	CHECK(bat_hyst_pct == 41);	/* a full minute, then one step up */
}

/* 48 steady samples: the slope stays inside the noise band, so no estimate */
static void test_battery_flat_no_estimate(void)
{
	int i;

	clean_files();
	reset_state();
	bl_now = -1;
	bat_n = BAT_SAMPLES;
	for (i = 0; i < 48; i++) {
		battery_state_update(i * 15.0, 770, 77, 0, 0);
		CHECK(bat_written.minutes_left == -1);
		CHECK(bat_written.minutes_to_full == -1);
	}
}

/* 0.15 %/min (about 11 h from full) is still followed */
static void test_battery_slow_drain(void)
{
	int i;

	clean_files();
	reset_state();
	bl_now = -1;
	bat_n = BAT_SAMPLES;
	for (i = 0; i < 48; i++) {
		double t = i * 15.0;
		int pct10 = 1000 - (int)(t / 60.0 * 1.5);	/* 1.5 pct10/min */

		battery_state_update(t, pct10, pct10 / 10, 0, 0);
	}
	CHECK(bat_written.minutes_left > 0);
	CHECK(bat_written.minutes_left <= BAT_EST_MAX);
	/* last pct10 983 at a 1.5 pct10/min drain: about 655 min */
	CHECK(bat_written.minutes_left >= 600 && bat_written.minutes_left <= 720);
}

static void make_emu(void)
{
	write_text(EMU_INFO, "emu=retroarch\nstate=x\ncheats=\n");
}

static void make_fifo(void)
{
	CHECK(mkfifo(EMU_CMD, 0600) == 0);
}

/* the overlay state file, the seq, and both percent mappings */
static void test_overlay_state(void)
{
	clean_files();
	reset_state();

	CHECK(brightness_percent(BL_MIN) == 0);
	CHECK(brightness_percent(BL_MAX) == 100);
	CHECK(brightness_percent(153) == 58);	/* the frontend's mapping */
	volume = 0;
	CHECK(volume_percent() == 0);
	volume = 255;
	CHECK(volume_percent() == 100);
	volume = 128;
	CHECK(volume_percent() == 50);

	overlay_publish(OV_VOLUME, volume_percent());
	CHECK(file_eq(OVERLAY_STATE, "seq=1\nkind=volume\npercent=50"));
	overlay_publish(OV_BRIGHTNESS, brightness_percent(BL_MAX));
	CHECK(file_eq(OVERLAY_STATE, "seq=2\nkind=brightness\npercent=100"));

	/* the count resumes after a restart that left /run in place */
	overlay_seq = 0;
	overlay_load();
	CHECK(overlay_seq == 2);
	overlay_publish(OV_VOLUME, 0);
	CHECK(file_eq(OVERLAY_STATE, "seq=3\nkind=volume\npercent=0"));
}

/* volume is also readable in the display state the Display page uses */
static void test_overlay_display_volume(void)
{
	clean_files();
	reset_state();
	volume = 128;
	bl_level = 100;
	bl_now = 100;
	bl_ready = 1;
	dim_after = 0;
	off_after = 0;
	display_state_write();
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=100\ndim_after_s=0\noff_after_s=0\n"
		      "dimmed=0\nvolume=50"));
}

/* with an emulator and a reader the line arrives; no emulator or no reader
 * leaves the state file alone and never blocks */
static void test_overlay_fifo(void)
{
	char buf[64];
	ssize_t n;
	int rfd;

	clean_files();
	reset_state();
	make_emu();
	make_fifo();
	rfd = open(EMU_CMD, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	CHECK(rfd >= 0);
	overlay_publish(OV_VOLUME, 37);
	n = read(rfd, buf, sizeof(buf) - 1);
	CHECK(n > 0);
	if (n > 0) {
		buf[n] = 0;
		CHECK(!strcmp(buf, "X7_OSD volume 37\n"));
	}
	CHECK(!overlay_pending);

	overlay_publish(OV_BRIGHTNESS, 100);
	n = read(rfd, buf, sizeof(buf) - 1);
	CHECK(n > 0);
	if (n > 0) {
		buf[n] = 0;
		CHECK(!strcmp(buf, "X7_OSD brightness 100\n"));
	}
	close(rfd);

	/* a FIFO nobody reads: O_NONBLOCK fails at once, nothing is kept */
	clean_files();
	reset_state();
	make_emu();
	make_fifo();
	overlay_publish(OV_VOLUME, 42);
	CHECK(!overlay_pending);
	CHECK(file_eq(OVERLAY_STATE, "seq=1\nkind=volume\npercent=42"));

	/* no emulator info: nothing is sent and no FIFO is created */
	clean_files();
	reset_state();
	make_fifo();
	overlay_publish(OV_VOLUME, 42);
	CHECK(!overlay_pending);
	CHECK(file_eq(OVERLAY_STATE, "seq=1\nkind=volume\npercent=42"));
}

/* a full pipe keeps only the newest value; the next tick sends it */
static void test_overlay_fifo_full(void)
{
	char fill[4096], drain[8192], buf[64];
	ssize_t n;
	long total = 0;
	int rfd, wfd;

	clean_files();
	reset_state();
	make_emu();
	make_fifo();
	rfd = open(EMU_CMD, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	CHECK(rfd >= 0);
	wfd = open(EMU_CMD, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	CHECK(wfd >= 0);
	memset(fill, 'x', sizeof(fill));
	for (;;) {
		n = write(wfd, fill, sizeof(fill));
		if (n <= 0)
			break;
		total += n;
		if (total > 1000000)
			break;
	}
	CHECK(total > 0);
	CHECK(n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK));

	overlay_publish(OV_VOLUME, 37);
	CHECK(overlay_pending);
	overlay_publish(OV_BRIGHTNESS, 88);	/* replaces the pending one */
	CHECK(overlay_pending);
	CHECK(file_eq(OVERLAY_STATE, "seq=2\nkind=brightness\npercent=88"));

	close(wfd);
	while (read(rfd, drain, sizeof(drain)) > 0)
		;
	overlay_flush();			/* the next tick */
	CHECK(!overlay_pending);
	n = read(rfd, buf, sizeof(buf) - 1);
	CHECK(n > 0);
	if (n > 0) {
		buf[n] = 0;
		CHECK(!strcmp(buf, "X7_OSD brightness 88\n"));
	}
	close(rfd);
}

int main(void)
{
	to_stdout = 0;
	use_color = 0;
	event_log = NULL;

	test_request_parsing();
	test_request_claim();
	test_active();
	test_brightness_step_saves();
	test_activity_events();
	test_dim_warning();
	test_dim_before_sleep_stall();
	test_dim_restore_sleep();
	test_charger_blocks();
	test_timer_persistence();
	test_load();
	test_battery_state_contents();
	test_battery_est_drain();
	test_battery_est_charge();
	test_battery_cycles();
	test_battery_cycles_noise();
	test_battery_cycles_real_drain();
	test_battery_full();
	test_battery_full_flap_saves();
	test_battery_hysteresis_steady();
	test_battery_hysteresis_drain();
	test_battery_hysteresis_charge();
	test_battery_hysteresis_reseed();
	test_battery_low_seed_correction();
	test_battery_flat_no_estimate();
	test_battery_slow_drain();
	test_overlay_state();
	test_overlay_display_volume();
	test_overlay_fifo();
	test_overlay_fifo_full();
	test_stop_flush();

	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}
