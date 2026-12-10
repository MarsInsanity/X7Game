/* Host harness for the display request/state and idle logic of x7-hwmon.
 * The run-tests.sh script copies x7-hwmon.c here with the runtime paths
 * pointed at a scratch directory, so this file includes the real code. */
#define main hwmon_main
#include "x7-hwmon-test.c"
#undef main

#include <sys/wait.h>

static int fails;

/* the input grab of the test build: every call is logged; one fd can be
 * made to answer EBUSY, as when another program holds the device */
#define GRAB_LOG_MAX 32
static int grab_busy_fd = -1;
static int grab_n;
static int grab_fd[GRAB_LOG_MAX], grab_on[GRAB_LOG_MAX];

int test_grab(int fd, int on)
{
	if (grab_n < GRAB_LOG_MAX) {
		grab_fd[grab_n] = fd;
		grab_on[grab_n] = on;
		grab_n++;
	}
	if (on && fd == grab_busy_fd) {
		errno = EBUSY;
		return -1;
	}
	return 0;
}

/* how many calls for fd with this on/off */
static int grab_count(int fd, int on)
{
	int i, n = 0;

	for (i = 0; i < grab_n; i++)
		if (grab_fd[i] == fd && grab_on[i] == on)
			n++;
	return n;
}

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
	unlink(APP_PID);
	unlink(STANDBY_SAVED);
	unlink(STANDBY_SAVED_TMP);
	unlink(TROOT "/amixer.log");
	unlink(TROOT "/childpid");
	if (system("rm -rf '" PROC_DIR "'"))
		printf("could not clear the fake proc\n");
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
	standby = 0;
	standby_since = 0;
	standby_retry_at = 0;
	off_after_standby = STANDBY_OFF_DEFAULT;
	use_standby = 0;
	power_down_at = 0;
	power_woke = 0;
	npaused = 0;
	standby_volume = -1;
	grabbed = 0;
	ungrab_at = 0;
	critical_seconds = -1;
	critical_last = 0;
	battery_off_level = BATTERY_OFF_DEFAULT;
	ninputs = 0;
	grab_busy_fd = -1;
	grab_n = 0;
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
		      "brightness=200\ndim_after_s=10\noff_after_s=86400\ndimmed=0\nstandby=0\noff_after_standby_s=7200\nuse_standby=0"));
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
		      "brightness=125\ndim_after_s=0\noff_after_s=0\ndimmed=0\nstandby=0\noff_after_standby_s=7200\nuse_standby=0"));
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
	backlight_tick(1120);		/* 120 s: sleep (standby is off) */
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	CHECK(!standby);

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
		      "brightness=200\ndim_after_s=60\noff_after_s=120\ndimmed=1\nstandby=0\noff_after_standby_s=7200\nuse_standby=0"));

	activity();			/* any button */
	idle_since = 1070;
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(!dimmed);
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=200\ndim_after_s=60\noff_after_s=120\ndimmed=0\nstandby=0\noff_after_standby_s=7200\nuse_standby=0"));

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
	CHECK(file_eq(DISPLAY_SAVED, "dim_after_s=300\noff_after_s=600\noff_after_standby_s=7200\nuse_standby=0"));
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
	CHECK(file_eq(DISPLAY_SAVED, "dim_after_s=120\noff_after_s=0\noff_after_standby_s=7200\nuse_standby=0"));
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
		      "brightness=123\ndim_after_s=45\noff_after_s=200\ndimmed=0\nstandby=0\noff_after_standby_s=7200\nuse_standby=0"));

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
	CHECK(file_eq(DISPLAY_SAVED, "dim_after_s=120\noff_after_s=0\noff_after_standby_s=7200\nuse_standby=0"));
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
		      "dimmed=0\nstandby=0\noff_after_standby_s=7200\nuse_standby=0\nvolume=50"));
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

/* ------------------------------------------------------------ standby */

/* a stand-in for a game: sleeps until killed. own_group: it leads its own
 * process group (like x7-sandbox) with a second process in it */
static pid_t spawn(int own_group, pid_t *second)
{
	int fd[2];
	pid_t pid;

	if (pipe(fd))
		return -1;
	pid = fork();
	if (pid == 0) {
		close(fd[0]);
		if (own_group) {
			pid_t c;

			setsid();
			c = fork();
			if (c == 0)
				for (;;)
					pause();
			if (write(fd[1], &c, sizeof(c)) < 0)
				_exit(1);
		}
		close(fd[1]);
		for (;;)
			pause();
	}
	close(fd[1]);
	if (own_group && second &&
	    read(fd[0], second, sizeof(*second)) != (ssize_t)sizeof(*second))
		*second = -1;
	close(fd[0]);
	return pid;
}

static void reap(pid_t pid, int group)
{
	kill(group ? -pid : pid, SIGKILL);
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);
}

/* what x7-hwmon finds in its proc directory for one process */
static void fake_proc(pid_t pid, const char *comm, char state,
		      const char *cmdline, size_t cmdlen)
{
	char path[512], text[128];
	FILE *f;

	mkdir(PROC_DIR, 0755);
	snprintf(path, sizeof(path), PROC_DIR "/%d", (int)pid);
	mkdir(path, 0755);
	snprintf(path, sizeof(path), PROC_DIR "/%d/comm", (int)pid);
	snprintf(text, sizeof(text), "%s\n", comm);
	write_text(path, text);
	snprintf(path, sizeof(path), PROC_DIR "/%d/status", (int)pid);
	snprintf(text, sizeof(text), "Name:\t%s\nState:\t%c (x)\n", comm, state);
	write_text(path, text);
	snprintf(path, sizeof(path), PROC_DIR "/%d/cmdline", (int)pid);
	f = fopen(path, "we");
	if (f) {
		fwrite(cmdline, 1, cmdlen, f);
		fclose(f);
	}
}

/* the real state of a test process: 'T' = stopped */
static char real_state(pid_t pid)
{
	char path[64], buf[512], *s;

	snprintf(path, sizeof(path), "/proc/%d/status", (int)pid);
	if (read_file(path, buf, sizeof(buf)))
		return 0;
	s = strstr(buf, "State:");
	return s ? s[6 + strspn(s + 6, " \t")] : 0;
}

static int wait_stopped(pid_t pid, int stopped)
{
	int i;

	for (i = 0; i < 100; i++) {
		if ((real_state(pid) == 'T') == stopped)
			return 1;
		usleep(10000);
	}
	return 0;
}

/* line n (from 0) of the fake mixer's log: the level, the paused process's
 * state at that moment, the backlight */
static int mixer_line(int n, int *level, char *st, int *bl)
{
	char buf[1024], *line = buf;

	if (read_file(TROOT "/amixer.log", buf, sizeof(buf)))
		return -1;
	while (n-- > 0) {
		line = strchr(line, '\n');
		if (!line)
			return -1;
		line++;
	}
	return sscanf(line, "%d %c %d", level, st, bl) == 3 ? 0 : -1;
}

/* line n: the test process was in the recovery file at that moment */
static int mixer_saved(int n)
{
	char buf[1024], *line = buf, *end;

	if (read_file(TROOT "/amixer.log", buf, sizeof(buf)))
		return 0;
	while (n-- > 0) {
		line = strchr(line, '\n');
		if (!line)
			return 0;
		line++;
	}
	end = strchr(line, '\n');
	if (end)
		*end = 0;
	return strstr(line, " saved") != NULL;
}

static void key(unsigned int code, int value)
{
	struct input in;
	struct input_event ev;

	memset(&in, 0, sizeof(in));
	in.fd = -1;
	snprintf(in.name, sizeof(in.name), "test pad");
	memset(&ev, 0, sizeof(ev));
	ev.type = EV_KEY;
	ev.code = code;
	ev.value = value;
	handle_event(&in, &ev);
}

static void lit(int level)
{
	char text[16];

	bl_level = level;
	bl_now = level;
	bl_ready = 1;
	snprintf(text, sizeof(text), "%d\n", level);
	write_text(BACKLIGHT, text);
}

static void child_pid_file(pid_t pid)
{
	char text[16];

	snprintf(text, sizeof(text), "%d\n", (int)pid);
	write_text(TROOT "/childpid", text);
}

/* in: dark, muted, paused, in that order; out: the reverse */
static void test_standby_enter_wake(void)
{
	static const char cmd[] = "/usr/bin/retroarch\0-L\0core.so";
	pid_t pid;
	int level, bl;
	char st;

	clean_files();
	reset_state();
	lit(200);
	volume = 128;
	dim_after = 0;
	off_after = 0;
	pid = spawn(0, NULL);
	fake_proc(pid, "retroarch", 'S', cmd, sizeof(cmd));
	child_pid_file(pid);

	CHECK(standby_enter(100.0, "test") == 0);
	CHECK(standby == 1);
	CHECK(file_eq(BACKLIGHT, "0"));
	CHECK(npaused == 1);
	CHECK(wait_stopped(pid, 1));
	CHECK(grabbed);
	/* the mixer went to 0 with the screen already dark and the game
	 * still running */
	CHECK(mixer_line(0, &level, &st, &bl) == 0);
	CHECK(level == 0 && st != 'T' && bl == 0);
	CHECK(mixer_saved(0));		/* the recovery file came first */
	CHECK(mixer_line(1, &level, &st, &bl) != 0);
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=200\ndim_after_s=0\noff_after_s=0\ndimmed=0\n"
		      "standby=1\noff_after_standby_s=7200\nuse_standby=0\nvolume=50"));
	CHECK(file_has(STANDBY_SAVED, "volume=128\n"));
	CHECK(file_has(STANDBY_SAVED, " 0 retroarch"));
	/* the user's level is still the one published */
	CHECK(bl_level == 200);

	/* a second request changes nothing */
	CHECK(standby_enter(101.0, "again") == 0);
	CHECK(npaused == 1);

	/* VOL+ only wakes: no volume step */
	key(KEY_VOLUMEUP, 1);
	CHECK(!standby);
	CHECK(volume == 128);
	CHECK(wait_stopped(pid, 0));
	/* the mixer came back with the game already running and the screen
	 * still dark; the light came last */
	CHECK(mixer_line(1, &level, &st, &bl) == 0);
	CHECK(level == 128 && st != 'T' && bl == 0);
	CHECK(mixer_line(2, &level, &st, &bl) != 0);
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(access(STANDBY_SAVED, F_OK) != 0);
	CHECK(file_has(DISPLAY_STATE, "standby=0\n"));
	CHECK(grabbed);			/* until the key is let go */
	key(KEY_VOLUMEUP, 0);
	CHECK(!grabbed);
	CHECK(volume == 128);
	CHECK(mixer_line(2, &level, &st, &bl) != 0);

	/* a release alone in standby is not a wake-up */
	CHECK(standby_enter(200.0, "test") == 0);
	key(BTN_EAST, 0);
	CHECK(standby == 1);
	key(BTN_EAST, 1);
	CHECK(!standby);

	/* a wake without a key lets the grab go after 2 s */
	CHECK(standby_enter(300.0, "test") == 0);
	write_text(DISPLAY_REQ, "standby=0\n");
	backlight_tick(301.0);
	CHECK(!standby);
	CHECK(grabbed);
	backlight_tick(302.5);
	CHECK(grabbed);
	backlight_tick(303.0);
	CHECK(!grabbed);
	reap(pid, 0);
}

/* a game the in-game menu holds stopped stays the menu's */
static void test_standby_menu_paused(void)
{
	static const char cmd[] = "/usr/bin/pcsx4all\0-iso\0x.cue";
	pid_t pid;

	clean_files();
	reset_state();
	lit(150);
	volume = 0;
	pid = spawn(0, NULL);
	kill(pid, SIGSTOP);
	CHECK(wait_stopped(pid, 1));
	fake_proc(pid, "pcsx4all", 'T', cmd, sizeof(cmd));

	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(npaused == 0);
	activity_at(20.0);
	CHECK(!standby);
	usleep(50000);
	CHECK(real_state(pid) == 'T');	/* not continued by us */
	/* the mixer was at 0 already: never touched */
	CHECK(access(TROOT "/amixer.log", F_OK) != 0);
	reap(pid, 0);
}

/* a user app: its whole process group, only while x7-sandbox is live */
static void test_standby_app_group(void)
{
	static const char cmd[] = "/usr/bin/x7-sandbox\0--\0demo\0run.sh";
	static const char other[] = "/bin/sh\0-c\0true";
	pid_t pid, second = -1;
	char text[16];

	clean_files();
	reset_state();
	lit(150);
	volume = 0;
	pid = spawn(1, &second);
	CHECK(second > 0);
	fake_proc(pid, "x7-sandbox", 'S', cmd, sizeof(cmd));
	snprintf(text, sizeof(text), "%d\n", (int)pid);
	write_text(APP_PID, text);

	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(npaused == 1);
	CHECK(paused[0].group == 1);
	CHECK(wait_stopped(pid, 1));
	CHECK(wait_stopped(second, 1));
	standby_wake(20.0, "test");
	CHECK(wait_stopped(pid, 0));
	CHECK(wait_stopped(second, 0));

	/* the pid file names something else now: left alone */
	fake_proc(pid, "sh", 'S', other, sizeof(other));
	CHECK(standby_enter(30.0, "test") == 0);
	CHECK(npaused == 0);
	standby_wake(40.0, "test");
	reap(pid, 1);
	if (second > 0)
		kill(second, SIGKILL);
}

/* "Use standby" off (the default): the press itself switches off, at once */
static void test_power_button_off(void)
{
	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	CHECK(!use_standby);

	/* a release with no press seen (held from switching on) */
	key(KEY_POWER, 0);
	CHECK(access(MARKER, F_OK) != 0);

	key(KEY_POWER, 1);
	CHECK(power_down_at == 0);	/* no hold to wait for */
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	CHECK(!standby);
	CHECK(!grabbed);
}

/* "Use standby" on: short press = standby; a press wakes; a hold
 * switches off */
static void test_power_button(void)
{
	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	use_standby = 1;

	/* a release with no press seen (held from switching on) */
	key(KEY_POWER, 0);
	CHECK(!standby);
	CHECK(access(MARKER, F_OK) != 0);

	key(KEY_POWER, 1);
	CHECK(!standby);		/* decided on the release */
	CHECK(power_down_at > 0);
	key(KEY_POWER, 0);
	CHECK(standby == 1);
	CHECK(file_eq(BACKLIGHT, "0"));

	key(KEY_POWER, 1);		/* wakes at once */
	CHECK(!standby);
	CHECK(file_eq(BACKLIGHT, "200"));
	key(KEY_POWER, 0);		/* its release does not go back */
	CHECK(!standby);
	CHECK(power_down_at == 0);

	/* held: off after 1.5 s, while still held */
	key(KEY_POWER, 1);
	power_tick(power_down_at + 1.0);
	CHECK(access(MARKER, F_OK) != 0);
	power_tick(power_down_at + POWER_HOLD);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	CHECK(!standby);

	/* held from standby: wakes, then still switches off */
	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	use_standby = 1;
	CHECK(standby_enter(10.0, "test") == 0);
	key(KEY_POWER, 1);
	CHECK(!standby);
	power_tick(power_down_at + POWER_HOLD);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));

	/* a standby the menu asked for, with the setting off: POWER wakes
	 * it like any button, it does not switch off */
	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	CHECK(standby_enter(10.0, "test") == 0);
	key(KEY_POWER, 1);
	CHECK(!standby);
	key(KEY_POWER, 0);
	CHECK(!standby);
	CHECK(access(MARKER, F_OK) != 0);
}

/* Auto-sleep: dim, standby, then a clean power-off after the standby
 * time, which a charger holds back; the game runs again before it */
static void test_auto_standby_then_off(void)
{
	static const char cmd[] = "/usr/bin/retroarch";
	pid_t pid;
	double t;

	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	use_standby = 1;
	dim_after = 60;
	off_after = 120;
	idle_since = 1000;
	pid = spawn(0, NULL);
	fake_proc(pid, "retroarch", 'S', cmd, sizeof(cmd));

	backlight_tick(1060);
	CHECK(dimmed == 1);
	backlight_tick(1120);
	CHECK(standby == 1);
	CHECK(wait_stopped(pid, 1));
	t = 1120;
	backlight_tick(t + 7199);
	CHECK(access(MARKER, F_OK) != 0);
	CHECK(real_state(pid) == 'T');

	/* on the charger it stays in standby, dark */
	dc_online = 1;
	backlight_tick(t + 7300);
	backlight_tick(t + 20000);
	CHECK(standby == 1);
	CHECK(file_eq(BACKLIGHT, "0"));
	CHECK(access(MARKER, F_OK) != 0);
	/* unplugged: the full standby time from then */
	dc_online = 0;
	t += 20000.5;
	backlight_tick(t);
	backlight_tick(t + 7199);
	CHECK(access(MARKER, F_OK) != 0);
	backlight_tick(t + 7200);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	/* continued before the power-off asks it to save */
	CHECK(wait_stopped(pid, 0));
	CHECK(file_eq(BACKLIGHT, "0"));
	reap(pid, 0);

	/* off_after_standby_s=0: standby for ever (until the battery cutoff) */
	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	off_after_standby = 0;
	CHECK(standby_enter(10.0, "test") == 0);
	backlight_tick(10 + 86400 * 2);
	CHECK(standby == 1);
	CHECK(access(MARKER, F_OK) != 0);
}

/* the low-battery cutoff works in standby and lets the game save */
static void test_low_battery_standby(void)
{
	static const char cmd[] = "/usr/bin/retroarch";
	pid_t pid;
	int i;

	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	pid = spawn(0, NULL);
	fake_proc(pid, "retroarch", 'S', cmd, sizeof(cmd));
	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(wait_stopped(pid, 1));

	bat_n = BAT_SAMPLES;
	for (i = 0; i < BAT_SAMPLES; i++)
		bat_samples[i] = 129;
	battery_off_level = 130;
	critical_last = uptime() - 1;
	critical_tick();
	CHECK(critical_seconds >= 0);
	CHECK(access(MARKER, F_OK) != 0);
	critical_last = uptime() - 31;
	critical_tick();
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	CHECK(wait_stopped(pid, 0));
	reap(pid, 0);
}

/* never while an update is written or X7DATA repaired */
static void test_standby_busy(void)
{
	static const char update[] = "/bin/sh\0/usr/sbin/x7-update\0--boot";
	static const char status[] = "/bin/sh\0/usr/sbin/x7-update\0--status";
	static const char repair[] = "/bin/sh\0/usr/sbin/x7-datarepair";
	static const char fsck[] = "fsck.exfat\0-y\0/dev/mmcblk0p4";

	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	use_standby = 1;
	fake_proc(4242, "sh", 'S', update, sizeof(update));
	CHECK(standby_enter(10.0, "test") != 0);
	CHECK(!standby);
	CHECK(file_eq(BACKLIGHT, "200"));
	key(KEY_POWER, 1);
	key(KEY_POWER, 0);
	CHECK(!standby);
	CHECK(access(MARKER, F_OK) != 0);	/* and not off either */

	fake_proc(4242, "sh", 'S', status, sizeof(status));
	CHECK(standby_enter(20.0, "test") == 0);
	standby_wake(21.0, "test");

	fake_proc(4242, "sh", 'S', repair, sizeof(repair));
	CHECK(standby_enter(30.0, "test") != 0);
	fake_proc(4242, "fsck.exfat", 'R', fsck, sizeof(fsck));
	CHECK(standby_enter(40.0, "test") != 0);
	CHECK(!standby);

	/* the automatic one stays dimmed and looks again 10 s later */
	dim_after = 0;
	off_after = 120;
	idle_since = 1000;
	backlight_tick(1100);
	CHECK(dimmed == 1);
	backlight_tick(1120);
	CHECK(!standby);
	CHECK(standby_retry_at == 1130);
	if (system("rm -rf '" PROC_DIR "'"))
		printf("could not clear the fake proc\n");
	backlight_tick(1125);
	CHECK(!standby);
	backlight_tick(1130);
	CHECK(standby == 1);
	CHECK(access(MARKER, F_OK) != 0);
}

/* the frontend's keys: standby=1|0, off_after_standby_s, and a brightness
 * change in standby keeps the screen dark */
static void test_standby_request(void)
{
	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	write_text(DISPLAY_REQ, "standby=1\n");
	display_request(50.0);
	CHECK(standby == 1);
	CHECK(file_eq(BACKLIGHT, "0"));

	write_text(DISPLAY_REQ, "brightness=150\noff_after_standby_s=600\nuse_standby=1\n");
	display_request(51.0);
	CHECK(bl_level == 150);
	CHECK(file_eq(BACKLIGHT, "0"));
	CHECK(off_after_standby == 600);
	CHECK(use_standby == 1);
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=150\ndim_after_s=60\noff_after_s=0\ndimmed=0\n"
		      "standby=1\noff_after_standby_s=600\nuse_standby=1\nvolume=0"));
	backlight_tick(54.0);
	CHECK(file_eq(DISPLAY_SAVED,
		      "dim_after_s=60\noff_after_s=0\noff_after_standby_s=600\nuse_standby=1"));
	CHECK(standby == 1);

	/* only 0 or 1 */
	write_text(DISPLAY_REQ, "use_standby=2\nuse_standby=yes\n");
	display_request(54.5);
	CHECK(use_standby == 1);
	write_text(DISPLAY_REQ, "use_standby=0\n");
	display_request(54.6);
	CHECK(use_standby == 0);
	CHECK(file_has(DISPLAY_STATE, "use_standby=0"));
	CHECK(disp_save_at > 54.6);
	CHECK(standby == 1);		/* the setting does not wake it */

	/* below a minute is ignored; 0 = never */
	write_text(DISPLAY_REQ, "off_after_standby_s=30\n");
	display_request(55.0);
	CHECK(off_after_standby == 600);
	write_text(DISPLAY_REQ, "off_after_standby_s=0\n");
	display_request(56.0);
	CHECK(off_after_standby == 0);

	write_text(DISPLAY_REQ, "standby=0\n");
	display_request(60.0);
	CHECK(!standby);
	CHECK(file_eq(BACKLIGHT, "150"));
	CHECK(idle_since == 60.0);

	/* active=1 (a program reading the pad, also on a timer) does not
	 * wake it: only a real key or standby=0 */
	write_text(DISPLAY_REQ, "standby=1\n");
	display_request(70.0);
	CHECK(standby == 1);
	idle_since = 70.0;
	write_text(DISPLAY_REQ, "active=1\n");
	display_request(71.0);
	CHECK(standby == 1);
	CHECK(file_eq(BACKLIGHT, "0"));
	CHECK(idle_since == 70.0);
	write_text(DISPLAY_REQ, "standby=0\n");
	display_request(72.0);
	CHECK(!standby);
	/* awake, it counts as a press again */
	write_text(DISPLAY_REQ, "active=1\n");
	display_request(73.0);
	CHECK(idle_since == 73.0);

	/* standby=2 or garbage: nothing */
	write_text(DISPLAY_REQ, "standby=2\nstandby=x\n");
	display_request(74.0);
	CHECK(!standby);
}

/* a monitor started again finds what the last one paused */
static void test_standby_recover(void)
{
	static const char cmd[] = "/usr/bin/retroarch";
	char text[128];
	pid_t pid, other;
	int level, bl;
	char st;

	clean_files();
	reset_state();
	write_text(BACKLIGHT, "0\n");		/* as the dead monitor left it */
	pid = spawn(0, NULL);
	other = spawn(0, NULL);
	kill(pid, SIGSTOP);
	kill(other, SIGSTOP);
	CHECK(wait_stopped(pid, 1));
	CHECK(wait_stopped(other, 1));
	fake_proc(pid, "retroarch", 'T', cmd, sizeof(cmd));
	/* this number belongs to another program by now */
	fake_proc(other, "bash", 'T', cmd, sizeof(cmd));
	child_pid_file(pid);
	snprintf(text, sizeof(text), "volume=100\npid=%d 0 retroarch\npid=%d 0 retroarch\n",
		 (int)pid, (int)other);
	write_text(STANDBY_SAVED, text);

	standby_recover();
	CHECK(wait_stopped(pid, 0));
	usleep(50000);
	CHECK(real_state(other) == 'T');
	CHECK(mixer_line(0, &level, &st, &bl) == 0);
	CHECK(level == 100);
	CHECK(access(STANDBY_SAVED, F_OK) != 0);
	CHECK(!standby);
	reap(pid, 0);
	reap(other, 0);
}

/* the standby time: saved, from x7game.cfg, the default */
static void test_standby_load(void)
{
	clean_files();
	reset_state();
	display_load();
	CHECK(off_after_standby == STANDBY_OFF_DEFAULT);

	write_text(CONF, "off_after_standby_s=0\n");
	display_load();
	CHECK(off_after_standby == 0);

	write_text(CONF, "off_after_standby_s=30\n");	/* below a minute */
	display_load();
	CHECK(off_after_standby == STANDBY_OFF_DEFAULT);

	write_text(CONF, "off_after_standby_s=900\n");
	write_text(DISPLAY_SAVED, "off_after_standby_s=600\n");
	display_load();
	CHECK(off_after_standby == 600);	/* the saved one wins */

	/* "Use standby": off by default, x7game.cfg can turn it on for the
	 * image, the saved setting wins, anything but 0/1 is ignored */
	clean_files();
	reset_state();
	use_standby = 1;
	display_load();
	CHECK(use_standby == 0);
	write_text(CONF, "use_standby=1\n");
	display_load();
	CHECK(use_standby == 1);
	write_text(CONF, "use_standby=2\n");
	display_load();
	CHECK(use_standby == 0);
	write_text(CONF, "use_standby=1\n");
	write_text(DISPLAY_SAVED, "use_standby=0\n");
	display_load();
	CHECK(use_standby == 0);
	write_text(DISPLAY_SAVED, "use_standby=7\n");
	display_load();
	CHECK(use_standby == 1);		/* a bad saved value: the cfg's */
}

/* POWER pressed and never released (the release lost, or the 7 s hold on
 * its way): the hold timer alone switches off */
static void test_power_no_release(void)
{
	/* "Use standby" on, awake */
	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	use_standby = 1;
	key(KEY_POWER, 1);
	CHECK(!standby);
	power_tick(power_down_at + POWER_HOLD - 0.1);
	CHECK(access(MARKER, F_OK) != 0);
	power_tick(power_down_at + POWER_HOLD);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	CHECK(!standby);
	CHECK(power_down_at == 0);

	/* from standby: the press wakes, the hold still switches off */
	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	use_standby = 1;
	CHECK(standby_enter(10.0, "test") == 0);
	key(KEY_POWER, 1);
	CHECK(!standby);
	CHECK(power_woke);
	power_tick(power_down_at + POWER_HOLD);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
}

/* a device another program holds: standby goes on without it, and only
 * what we took is given back */
static void test_grab_busy(void)
{
	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	ninputs = 2;
	memset(inputs, 0, 2 * sizeof(inputs[0]));
	inputs[0].fd = 100;
	snprintf(inputs[0].name, sizeof(inputs[0].name), "R36S gamepad");
	inputs[1].fd = 101;
	snprintf(inputs[1].name, sizeof(inputs[1].name), "gpio-keys");
	grab_busy_fd = 101;

	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(standby == 1);
	CHECK(inputs[0].grabbed == 1);
	CHECK(inputs[1].grabbed == 0);
	CHECK(grab_count(101, 1) == 1);
	key(BTN_EAST, 1);
	CHECK(!standby);
	key(BTN_EAST, 0);
	CHECK(!grabbed);
	CHECK(grab_count(100, 0) == 1);
	CHECK(grab_count(101, 0) == 0);	/* never ours */
	CHECK(inputs[0].grabbed == 0);

	/* the headphone jack is never taken */
	grab_n = 0;
	grab_busy_fd = -1;
	snprintf(inputs[1].name, sizeof(inputs[1].name), "R36S headphone jack");
	CHECK(standby_enter(20.0, "test") == 0);
	CHECK(grab_count(100, 1) == 1);
	CHECK(grab_count(101, 1) == 0);
	standby_wake(21.0, "test");
	ninputs = 0;
}

/* a device plugged in during standby is taken too, and given back */
static void test_grab_new_device(void)
{
	int fd;

	clean_files();
	reset_state();
	lit(200);
	volume = 0;
	write_text(TROOT "/event9", "");
	CHECK(standby_enter(10.0, "test") == 0);
	add_input(TROOT "/event9");
	CHECK(ninputs == 1);
	if (ninputs != 1)
		return;
	fd = inputs[0].fd;
	CHECK(inputs[0].grabbed == 1);
	CHECK(grab_count(fd, 1) == 1);
	key(BTN_SOUTH, 1);
	CHECK(!standby);
	key(BTN_SOUTH, 0);
	CHECK(grab_count(fd, 0) == 1);
	CHECK(inputs[0].grabbed == 0);

	/* added while awake: not taken */
	drop_input(0);
	add_input(TROOT "/event9");
	CHECK(ninputs == 1);
	CHECK(inputs[0].grabbed == 0);
	CHECK(grab_count(inputs[0].fd, 1) == (inputs[0].fd == fd ? 1 : 0));
	drop_input(0);
	unlink(TROOT "/event9");
}

/* the monitor stops (SIGTERM) during a power-off from standby: the game
 * runs again, but the screen stays dark and the mixer untouched; stopped
 * without a power-off of ours, the console wakes fully */
static void test_standby_exit(void)
{
	static const char cmd[] = "/usr/bin/retroarch";
	pid_t pid;
	int level, bl;
	char st;

	clean_files();
	reset_state();
	lit(200);
	volume = 128;
	use_standby = 1;
	pid = spawn(0, NULL);
	fake_proc(pid, "retroarch", 'S', cmd, sizeof(cmd));
	child_pid_file(pid);
	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(wait_stopped(pid, 1));
	power_off("test");
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	CHECK(wait_stopped(pid, 0));
	kill(pid, SIGSTOP);		/* as if still paused at the SIGTERM */
	CHECK(wait_stopped(pid, 1));
	npaused = 1;
	paused[0].pid = pid;
	paused[0].group = 0;
	snprintf(paused[0].comm, sizeof(paused[0].comm), "retroarch");
	standby_exit();
	CHECK(wait_stopped(pid, 0));
	CHECK(file_eq(BACKLIGHT, "0"));
	CHECK(mixer_line(1, &level, &st, &bl) != 0);	/* only the mute */

	/* not our power-off (init restarting us, a shell poweroff): wake */
	clean_files();
	reset_state();
	lit(200);
	volume = 128;
	fake_proc(pid, "retroarch", 'S', cmd, sizeof(cmd));
	child_pid_file(pid);
	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(wait_stopped(pid, 1));
	standby_exit();
	CHECK(!standby);
	CHECK(wait_stopped(pid, 0));
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(mixer_line(1, &level, &st, &bl) == 0);
	CHECK(level == 128);
	reap(pid, 0);
}

/* an old power_button= line is reported, not used */
static void test_power_button_cfg(void)
{
	clean_files();
	reset_state();
	unlink(TROOT "/events.log");
	event_log = fopen(TROOT "/events.log", "a+e");
	write_text(CONF, "power_button=off\n");
	display_load();
	if (event_log)
		fclose(event_log);
	event_log = NULL;
	CHECK(file_has(TROOT "/events.log", "power_button is no longer used"));
	CHECK(use_standby == 0);
	unlink(TROOT "/events.log");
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
	test_standby_enter_wake();
	test_standby_menu_paused();
	test_standby_app_group();
	test_power_button_off();
	test_power_button();
	test_auto_standby_then_off();
	test_low_battery_standby();
	test_standby_busy();
	test_standby_request();
	test_standby_recover();
	test_standby_load();
	test_power_no_release();
	test_grab_busy();
	test_grab_new_device();
	test_standby_exit();
	test_power_button_cfg();
	test_stop_flush();

	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}
