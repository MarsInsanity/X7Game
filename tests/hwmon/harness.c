/* Host harness for the display request/state and idle logic of x7-hwmon.
 * The run-tests.sh script joins x7-hwmon.c, hwmon.h and hwmon-*.c here with
 * the runtime paths pointed at a scratch directory, so this file includes the
 * real code. */
#define main hwmon_main
#include "x7-hwmon-test.c"
#undef main

#include "charge-data.h"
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

/* the key state of the test build (EVIOCGKEY): on held_fd the key
 * held_code is down (held_fd -2: on every device); a negative fd can't
 * say; every other device has every key up */
static int held_fd = -1, held_code;

int test_getkey(int fd, unsigned long req, void *bits)
{
	size_t len = _IOC_SIZE(req), b = 8 * sizeof(long);
	unsigned long *w = bits;

	if (fd < 0) {
		errno = EBADF;
		return -1;
	}
	memset(bits, 0, len);
	if ((fd == held_fd || held_fd == -2) && (size_t)held_code / b < len / sizeof(long))
		w[held_code / b] |= 1UL << (held_code % b);
	return 0;
}

/* The sound card's volume control of the test build (the ALSA control
 * ioctls, by name): the level is kept here, and every write is logged in
 * mixer.log as "<level> <state of the test process> <backlight>
 * <saved|none> <blsaved|->", so the order of the mute, the stop, the light
 * and the saves can be checked. fake_fail: the card refuses. */
static int fake_vol, fake_fail, fake_reads;

static void mixer_log(int v)
{
	char buf[512], path[64], *s;
	char st = '-', saved[8] = "none";
	int bl = -1;
	long pid = 0;
	FILE *f;

	if (!read_file(TROOT "/childpid", buf, sizeof(buf)))
		pid = atol(buf);
	if (pid > 0) {
		snprintf(path, sizeof(path), "/proc/%ld/status", pid);
		if (!read_file(path, buf, sizeof(buf)) && (s = strstr(buf, "State:")))
			st = s[6 + strspn(s + 6, " \t")];
		snprintf(path, sizeof(path), "pid=%ld ", pid);
		if (!read_file(STANDBY_SAVED, buf, sizeof(buf)) && strstr(buf, path))
			snprintf(saved, sizeof(saved), "saved");
	}
	if (!read_file(BACKLIGHT, buf, sizeof(buf)))
		bl = atoi(buf);
	f = fopen(TROOT "/mixer.log", "ae");
	if (f) {
		fprintf(f, "%d %c %d %s %s\n", v, st, bl, saved,
			access(BL_SAVED, F_OK) ? "-" : "blsaved");
		fclose(f);
	}
}

int test_ctl(int fd, unsigned long req, void *arg)
{
	struct snd_ctl_elem_value *ev = arg;

	(void)fd;
	if (ev->id.iface != SNDRV_CTL_ELEM_IFACE_MIXER ||
	    strcmp((const char *)ev->id.name, "Master Playback Volume")) {
		errno = ENOENT;
		return -1;
	}
	if (fake_fail) {
		errno = EIO;
		return -1;
	}
	if (req == SNDRV_CTL_IOCTL_ELEM_READ) {
		ev->value.integer.value[0] = fake_vol;
		fake_reads++;
		return 0;
	}
	if (req != SNDRV_CTL_IOCTL_ELEM_WRITE) {
		errno = ENOTTY;
		return -1;
	}
	fake_vol = (int)ev->value.integer.value[0];
	mixer_log(fake_vol);
	return 0;
}

/* the level as the card has it and as the monitor last knew it */
static void set_volume(int v)
{
	volume = v;
	fake_vol = v;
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
	unlink(DISPLAY_REQ_APP);
	unlink(DISPLAY_TAKEN_APP);
	unlink(DISPLAY_STATE);
	unlink(DISPLAY_STATE_TMP);
	unlink(BL_SAVED);
	unlink(BL_SAVED_TMP);
	unlink(DISPLAY_SAVED);
	unlink(DISPLAY_SAVED_TMP);
	unlink(MARKER);
	unlink(BACKLIGHT);
	unlink(BATTERY_STATE);
	unlink(BATTERY_STATE_TMP);
	unlink(BATTERY_SAVED);
	unlink(BATTERY_SAVED_TMP);
	unlink(BATTERY_CAPACITY);
	unlink(BATTERY_STATUS);
	unlink(TROOT "/charger_online");
	unlink(TROOT "/stock_levels");
	unlink(OVERLAY_STATE);
	unlink(OVERLAY_STATE_TMP);
	unlink(EMU_INFO);
	unlink(EMU_CMD);
	unlink(APP_PID);
	unlink(USB_TRANSFER);
	unlink(STANDBY_SAVED);
	unlink(STANDBY_SAVED_TMP);
	unlink(TROOT "/mixer.log");
	unlink(TROOT "/childpid");
	unlink(BATTLOG_PUB);
	unlink(BATTAPPS_PUB);
	unlink(BATTLOG_RUN);
	unlink(BATTLOG_SAVED);
	unlink(EMU_APP);
	unlink(POWER_RESUME);
	unlink(POWER_OFF_MARK);
	unlink(TROOT "/order.log");
	unlink(TROOT "/position-hang");
	unlink(TROOT "/position.pid");
	unlink(TROOT "/position-game-pid");
	unlink(TROOT "/position-bl");
	unlink(TROOT "/position-stop-pid");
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
	dim_floor = BL_MIN;
	dim_visible = 1;
	fn_held = 0;
	powering_off = 0;
	dc_online = 0;
	dc_candidate = 0;
	dc_feeds = 1;
	dc_before = -1;
	feed_n = 0;
	feed_at = 0;
	snprintf(stock_levels, sizeof(stock_levels), "%s/stock_levels", TROOT);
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
	fake_vol = 0;
	fake_fail = 0;
	fake_reads = 0;
	overlay_seq = 0;
	overlay_pending = 0;
	overlay_kind = OV_VOLUME;
	overlay_percent = 0;
	standby = 0;
	standby_since = 0;
	standby_retry_at = 0;
	auto_off_waiting = 0;
	off_after_standby = STANDBY_OFF_DEFAULT;
	use_standby = 0;
	power_down_at = 0;
	power_woke = 0;
	power_let_go = 0;
	npaused = 0;
	standby_volume = -1;
	grabbed = 0;
	ungrab_at = 0;
	critical_seconds = -1;
	critical_last = 0;
	trend_n = 0;
	trend_at = 0;
	trend_dc = -1;
	trend_from = 0;
	fast_n = 0;
	fast_at = 0;
	battery_off_level = BATTERY_OFF_DEFAULT;
	ninputs = 0;
	grab_busy_fd = -1;
	grab_n = 0;
	held_fd = -1;
	held_code = 0;
	low_warn_pct = LOW_WARN_DEFAULT;
	warn_seq = 0;
	warn_armed = 1;
	warn_pending = 0;
	warn_percent = 0;
	battlog_clear();
	on_ref = 0;
	log_next = 0;
	acct_t = -1;
	acct_pct = -1;
	fg_set('m', "menu", 0);
	fg_watch_reset();
	fg_scan_until = 0;
	fg_scan_next = 0;
}

/* Polls COND every 10 ms for up to 15 s and is 1 as soon as it holds:
 * generous for a loaded machine (a full parallel tests/run.sh), free when
 * the thing is quick. */
#define WAIT_MS 15000
#define WAIT_UNTIL(cond) ({						\
	int wait_i_, wait_ok_ = 0;					\
	for (wait_i_ = 0; wait_i_ <= WAIT_MS / 10; wait_i_++) {		\
		if (cond) {						\
			wait_ok_ = 1;					\
			break;						\
		}							\
		usleep(10000);						\
	}								\
	wait_ok_;							\
})

/* the detached poweroff.sh has written its marker whole: the shell makes
 * the file before echo writes "off" into it, so its mere existence is not
 * enough; and a marker still being written would land in the next test */
static void wait_powered_off(void)
{
	WAIT_UNTIL(file_eq(MARKER, "off"));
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
		      "brightness=200\ndim_after_s=10\noff_after_s=86400\ndimmed=0\nstandby=0\noff_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15"));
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

/* run-tests.sh puts test_claimed() into its copy of the source, right after
 * a request was claimed and before it is read. Armed, it says so (the
 * file "claimed") and waits until the other process has renamed a new
 * request into place ("renamed"), up to 5 s: the order, not the timing. */
static int claim_armed;

static int wait_file(const char *path)
{
	return WAIT_UNTIL(access(path, F_OK) == 0) ? 0 : -1;
}

void test_claimed(void)
{
	if (!claim_armed)
		return;
	claim_armed = 0;
	write_text(TROOT "/claimed", "");
	if (wait_file(TROOT "/renamed"))
		printf("  the new request never came\n");
}

/* a request that arrives while one is being read must survive */
static void test_request_claim(void)
{
	pid_t pid;
	int status;

	clean_files();
	reset_state();
	unlink(TROOT "/claimed");
	unlink(TROOT "/renamed");
	bl_level = 100;
	write_text(DISPLAY_REQ, "brightness=150\n");
	pid = fork();
	if (pid == 0) {
		if (wait_file(TROOT "/claimed"))
			_exit(1);
		write_text(DISPLAY_REQ ".new", "brightness=200\n");
		rename(DISPLAY_REQ ".new", DISPLAY_REQ);
		write_text(TROOT "/renamed", "");
		_exit(0);
	}
	claim_armed = 1;
	display_request(10.0);
	waitpid(pid, &status, 0);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
	unlink(TROOT "/claimed");
	unlink(TROOT "/renamed");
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
		      "brightness=125\ndim_after_s=0\noff_after_s=0\ndimmed=0\nstandby=0\noff_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15"));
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
		      "brightness=200\ndim_after_s=60\noff_after_s=120\ndimmed=1\nstandby=0\noff_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15\ndim_visible=1"));

	activity();			/* any button */
	idle_since = 1070;
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(!dimmed);
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=200\ndim_after_s=60\noff_after_s=120\ndimmed=0\nstandby=0\noff_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15"));

	backlight_tick(1150);		/* dim again after 80 s */
	CHECK(dimmed == 1);
	CHECK(file_eq(BACKLIGHT, "20"));

	backlight_tick(1190);		/* 120 s: clean power-off */
	wait_powered_off();
	CHECK(access(MARKER, F_OK) == 0);
	CHECK(file_eq(MARKER, "off"));
}

/* Transfer files (x7-usb-transfer's guard): the computer has X7DATA, a copy
 * gives no input - no dim, no Auto-sleep, and no power-off after a long
 * standby; once it is back, a full idle period again */
static void test_usb_transfer_blocks(void)
{
	clean_files();
	reset_state();
	bl_level = 200;
	bl_now = 200;
	bl_ready = 1;
	dim_after = 60;
	off_after = 120;
	idle_since = 0;
	write_text(BACKLIGHT, "200\n");
	write_text(USB_TRANSFER, "4711\n");

	backlight_tick(100000);		/* hours of copying: no dim, no off */
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(!dimmed);
	CHECK(access(MARKER, F_OK) != 0);

	/* dark by POWER (standby) while it copies: never the long
	 * standby's power-off */
	standby = 1;
	standby_since = 100000;
	off_after_standby = 7200;
	backlight_tick(100000 + 20000);
	CHECK(access(MARKER, F_OK) != 0);
	standby = 0;			/* (woken, the copy still going) */
	backlight_tick(120000);

	/* the transfer over: the timers run from now */
	unlink(USB_TRANSFER);
	backlight_tick(120000.5);
	CHECK(!dimmed);
	backlight_tick(120059);
	CHECK(!dimmed);
	CHECK(access(MARKER, F_OK) != 0);
	backlight_tick(120060);		/* auto-dim after its 60 s */
	CHECK(dimmed == 1);
	backlight_tick(120120);		/* the full sleep time after it */
	wait_powered_off();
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
	CHECK(file_eq(DISPLAY_SAVED, "dim_after_s=300\noff_after_s=600\noff_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15"));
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
	CHECK(file_eq(DISPLAY_SAVED, "dim_after_s=120\noff_after_s=0\noff_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15"));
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
		      "brightness=123\ndim_after_s=45\noff_after_s=200\ndimmed=0\nstandby=0\noff_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15"));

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
	int status = 0;

	clean_files();
	reset_state();
	bl_level = 100;
	dim_after = 60;
	off_after = 0;
	write_text(CONF, "");
	write_text(DISPLAY_REQ, "dim_after_s=120\n");
	/* left by a monitor that died while switching off */
	write_text(POWER_OFF_MARK, "");
	pid = fork();
	if (pid == 0) {
		char *argv[] = { "x7-hwmon", NULL };

		hwmon_main(1, argv);
		_exit(0);
	}
	/* the first tick takes the request (the save is due 3 s later) */
	CHECK(WAIT_UNTIL(access(DISPLAY_REQ, F_OK) != 0));
	CHECK(access(POWER_OFF_MARK, F_OK) != 0);
	kill(pid, SIGTERM);
	if (!WAIT_UNTIL(waitpid(pid, &status, WNOHANG) == pid)) {
		printf("FAIL line %d: monitor did not exit on SIGTERM\n", __LINE__);
		fails++;
		kill(pid, SIGKILL);
		waitpid(pid, &status, 0);
		return;
	}
	CHECK(WIFEXITED(status));
	CHECK(WEXITSTATUS(status) == 0);
	CHECK(file_eq(DISPLAY_SAVED, "dim_after_s=120\noff_after_s=0\noff_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15"));
}

/* the saved brightness is there with the first picture: set before the
 * monitor's first round, not half a second later */
static void test_start_brightness(void)
{
	char *argv[] = { "x7-hwmon", NULL };
	int status = 0;
	pid_t pid;

	clean_files();
	reset_state();
	write_text(BACKLIGHT, "153\n");
	write_text(BL_SAVED, "77\n");
	pid = fork();
	if (pid == 0) {
		stopping = 1;	/* it leaves before its first round */
		hwmon_main(1, argv);
		_exit(0);
	}
	CHECK(WAIT_UNTIL(waitpid(pid, &status, WNOHANG) == pid));
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
	CHECK(file_eq(BACKLIGHT, "77"));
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
		      "full_at=0\non_since_full_s=-1\nhealth=unknown\nwarn_seq=0\nwarn_armed=1"));
	CHECK(stat(BATTERY_STATE, &a) == 0);

	/* the same values again: the file is not touched */
	battery_state_update(1001.0, 500, 50, 1, 1);
	CHECK(stat(BATTERY_STATE, &b) == 0);
	CHECK(a.st_ino == b.st_ino);

	/* a changed value is written at once */
	battery_state_update(1002.0, 500, 49, 0, 1);
	CHECK(stat(BATTERY_STATE, &b) == 0);
	CHECK(a.st_ino != b.st_ino);
	CHECK(file_eq(BATTERY_STATE,
		      "percent=50\npercent_raw=49\ncharging=0\ncharger=1\n"
		      "minutes_left=-1\nminutes_to_full=-1\ncycles=0.0\n"
		      "full_at=0\non_since_full_s=-1\nhealth=unknown\nwarn_seq=0\nwarn_armed=1"));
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

/* the first seconds after power-on, with the menu up already: single
 * readings jump, the shown value moves once, when the average is there */
static void test_battery_start(void)
{
	static const int raw[] = { 87, 91, 90, 89, 85, 88 };
	int i;

	clean_files();
	reset_state();
	bl_now = 200;
	for (i = 0; i < (int)(sizeof(raw) / sizeof(raw[0])); i++) {
		bat_n = i + 1;
		battery_state_update(1.0 + i, 880, raw[i], 0, 0);
		CHECK(bat_hyst_pct == 87);
	}
	CHECK(!bat_hyst_seeded);
	bat_n = BAT_SAMPLES;
	battery_state_update(16.0, 880, 91, 0, 0);
	CHECK(bat_hyst_pct == 88);
	CHECK(bat_hyst_seeded);

	/* no reading at first: the first one that comes is shown */
	reset_state();
	bat_n = 0;
	battery_state_update(1.0, -1, -1, 0, 0);
	CHECK(bat_hyst_pct == -1);
	battery_state_update(2.0, -1, 64, 0, 0);
	battery_state_update(3.0, -1, 69, 0, 0);
	CHECK(bat_hyst_pct == 64);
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

/* one recorded ADC reading and one second of the monitor's battery ticks */
static void charge_write_level(int level)
{
	char buf[64];

	snprintf(buf, sizeof(buf), "battery=%d\n", level);
	write_text(stock_levels, buf);
}

static void charge_step(double t)
{
	dc_tick(0);
	battery_tick(0);
	dc_feeds_tick(t);
	battery_state_tick(t);
}

/* two equal readings, as dc_tick() requires before it reports a change */
static void charge_online(int online)
{
	write_text(TROOT "/charger_online", online ? "1\n" : "0\n");
	dc_tick(0);
	dc_tick(0);
}

/* a weak charger: the kernel says Charging, the level falls as on battery,
 * so dc_feeds goes 0 and the shown percentage follows it down */
static void test_battery_dc_feeds_weak(void)
{
	int i, n = (int)(sizeof(chg_weak) / sizeof(chg_weak[0]));
	int start_pct = -1, prev = -1, up_while_off = 0;

	clean_files();
	reset_state();
	bl_now = -1;
	write_text(BATTERY_STATUS, "Charging\n");
	write_text(TROOT "/charger_online", "1\n");
	dc_tick(1);			/* the cable was in before the monitor started */
	for (i = 0; i < 2 * n; i++) {
		double t = 1.0 + i;
		int lvl = chg_weak[i % n] - (i >= n ? 2 : 0);

		charge_write_level(lvl);
		charge_step(t);
		if (i == 0) {
			CHECK(bat_written.charging == 1);
			CHECK(bat_written.charger == 1);
			start_pct = bat_hyst_pct;
		}
		if (!dc_feeds && prev >= 0 && bat_hyst_pct > prev)
			up_while_off = 1;
		prev = bat_hyst_pct;
	}
	CHECK(dc_feeds == 0);
	CHECK(bat_hyst_pct < start_pct);
	CHECK(!up_while_off);
	CHECK(bat_written.charging == 0);
	CHECK(bat_written.charger == 1);
}

/* a cable that gives nothing: no step when plugged in, so dc_feeds is 0
 * as soon as the 16-sample ring is full again */
static void test_battery_dc_feeds_idle(void)
{
	int i, n_out = (int)(sizeof(chg_idle_out) / sizeof(chg_idle_out[0]));
	int n_in = (int)(sizeof(chg_idle_in) / sizeof(chg_idle_in[0]));

	clean_files();
	reset_state();
	bl_now = -1;
	write_text(BATTERY_STATUS, "Discharging\n");
	write_text(TROOT "/charger_online", "0\n");
	for (i = 0; i < 30; i++) {
		charge_write_level(chg_idle_out[i % n_out]);
		charge_step(1.0 + i);
	}
	CHECK(bat_n == BAT_SAMPLES);
	write_text(BATTERY_STATUS, "Charging\n");
	charge_online(1);
	CHECK(bat_n == 0);
	CHECK(dc_feeds == 1);
	for (i = 0; i < n_in; i++) {
		charge_write_level(chg_idle_in[i]);
		charge_step(31.0 + i);
		if (i < BAT_SAMPLES - 1)
			CHECK(dc_feeds == 1);
	}
	CHECK(bat_n == BAT_SAMPLES);
	CHECK(dc_feeds == 0);
	CHECK(bat_written.charger == 1);
	CHECK(bat_written.charging == 0);
}

/* a power bank that carries the console: the step at plug-in and 20 min
 * of its own trace both keep dc_feeds at 1 */
static void test_battery_dc_feeds_feeds(void)
{
	int i, n, prev = -1, fell = 0;
	int n_out = (int)(sizeof(chg_feeds_out) / sizeof(chg_feeds_out[0]));
	int n_in = (int)(sizeof(chg_feeds_in) / sizeof(chg_feeds_in[0]));

	clean_files();
	reset_state();
	bl_now = -1;
	write_text(BATTERY_STATUS, "Discharging\n");
	write_text(TROOT "/charger_online", "0\n");
	for (i = 0; i < 36; i++) {
		charge_write_level(chg_feeds_out[i % n_out]);
		charge_step(1.0 + i);
	}
	write_text(BATTERY_STATUS, "Charging\n");
	charge_online(1);
	for (i = 0; i < n_in; i++) {
		charge_write_level(chg_feeds_in[i]);
		charge_step(37.0 + i);
		if (prev >= 0 && bat_hyst_pct < prev)
			fell = 1;
		prev = bat_hyst_pct;
	}
	CHECK(dc_feeds == 1);
	CHECK(bat_written.charging == 1);
	CHECK(!fell);

	clean_files();
	reset_state();
	bl_now = -1;
	n = (int)(sizeof(chg_feeds) / sizeof(chg_feeds[0]));
	write_text(BATTERY_STATUS, "Charging\n");
	write_text(TROOT "/charger_online", "1\n");
	dc_tick(1);
	for (i = 0; i < 1200; i++) {
		charge_write_level(chg_feeds[i % n]);
		charge_step(1.0 + i);
		CHECK(dc_feeds == 1);
	}
}

/* the raw readings whose average is a level between two whole ones */
static int charge_between(double level, int i)
{
	return (int)(level + i * 7 % 16 / 16.0);
}

/* the seconds until dc_feeds is no longer what it was, -1 = it stayed: a
 * cable in from the start, the level moving by per_h an hour, with one drop
 * after 40 min */
static int charge_until(int feeds, double per_h, int drop, int seconds)
{
	int i;

	clean_files();
	reset_state();
	bl_now = -1;
	write_text(BATTERY_STATUS, "Charging\n");
	write_text(TROOT "/charger_online", "1\n");
	dc_tick(1);
	dc_feeds = feeds;
	for (i = 0; i < seconds; i++) {
		charge_write_level(charge_between(158 + per_h * i / 3600 -
				   (i >= 2400 ? drop : 0), i));
		charge_step(1.0 + i);
		if (dc_feeds != feeds)
			return i;
	}
	return -1;
}

/* the slow window: a fall or a rise decides, a level that holds and a
 * single drop don't */
static void test_battery_dc_feeds_window(void)
{
	int t;

	CHECK(charge_until(1, 0, 0, 3 * 3600) == -1);
	CHECK(charge_until(1, 3, 0, 3 * 3600) == -1);
	CHECK(charge_until(1, 0, 2, 3 * 3600) == -1);	/* a brighter screen */
	CHECK(charge_until(0, 0, 0, 3 * 3600) == -1);	/* holding is no proof */
	CHECK(charge_until(0, -1.4, 0, 3 * 3600) == -1);
	t = charge_until(1, -9, 0, 3600);
	CHECK(t >= 900 && t <= 1200);
	t = charge_until(1, -1.4, 0, 2 * 3600);	/* the slowest drain there is */
	CHECK(t >= 900 && t <= 5400);
	t = charge_until(0, 3, 0, 3600);
	CHECK(t >= 900 && t <= 1800);
}

/* a good charger at 92 %: its step makes the driver say "Full" at once, but
 * it charges until the charge shown is there */
static void test_battery_dc_feeds_top(void)
{
	int i, wrong = 0;

	clean_files();
	reset_state();
	bl_now = -1;
	write_text(BATTERY_STATUS, "Discharging\n");
	write_text(TROOT "/charger_online", "0\n");
	for (i = 0; i < 30; i++) {
		charge_write_level(171);
		charge_step(1.0 + i);
	}
	CHECK(bat_hyst_pct == 91);
	write_text(BATTERY_STATUS, "Full\n");
	charge_online(1);
	for (i = 0; i < 400; i++) {
		charge_write_level(176);
		charge_step(31.0 + i);
		if (bat_written.charging != (bat_hyst_pct < 100) || !dc_feeds)
			wrong++;
	}
	CHECK(wrong == 0);
	CHECK(bat_hyst_pct == 100);
	CHECK(bat_written.charging == 0 && bat_written.charger == 1);
	/* the charge is done: the level sinks, the cable still carries it */
	for (i = 0; i < 3600; i++) {
		charge_write_level(charge_between(179 - 3.0 * i / 3600, i));
		charge_step(431.0 + i);
		if (!dc_feeds)
			wrong = 99;
	}
	CHECK(wrong != 99);
	CHECK(bat_hyst_pct == 100);
}

/* a weak cable near the top: the driver's "Full" for one high reading is no
 * power from it */
static void test_battery_dc_feeds_full_sample(void)
{
	int i;

	clean_files();
	reset_state();
	bl_now = -1;
	write_text(BATTERY_STATUS, "Discharging\n");
	write_text(TROOT "/charger_online", "0\n");
	for (i = 0; i < 30; i++) {
		charge_write_level(172);
		charge_step(1.0 + i);
	}
	charge_online(1);
	for (i = 0; i < 120; i++) {
		charge_write_level(i % 20 == 15 ? 175 : 172);
		write_text(BATTERY_STATUS, i % 20 == 15 ? "Full\n" : "Charging\n");
		charge_step(31.0 + i);
		if (i >= BAT_SAMPLES)
			CHECK(dc_feeds == 0 && !bat_written.charging);
	}
}

/* half an hour without readings is no level that holds: the fall after it is
 * found as fast as ever */
static void test_battery_dc_feeds_outage(void)
{
	int i;

	clean_files();
	reset_state();
	bl_now = -1;
	write_text(BATTERY_STATUS, "Charging\n");
	write_text(TROOT "/charger_online", "1\n");
	dc_tick(1);
	for (i = 0; i < 60; i++) {
		charge_write_level(158);
		charge_step(1.0 + i);
	}
	write_text(stock_levels, "no reading\n");
	for (i = 60; i < 1860; i++)
		charge_step(1.0 + i);
	CHECK(dc_feeds == 1);
	for (i = 0; dc_feeds && i < 3600; i++) {
		charge_write_level(charge_between(158 - 9.0 * i / 3600, i));
		charge_step(1861.0 + i);
	}
	CHECK(i >= 900 && i <= 1200);
}

/* the time without a cable counts from the cable, not from the supply */
static void test_battery_dc_feeds_off_time(void)
{
	clean_files();
	reset_state();
	bl_now = -1;
	bat_n = BAT_SAMPLES;
	battery_state_update(0.0, 1000, 100, 1, 1);
	CHECK(bat_at_full == 1);
	dc_feeds = 0;
	battery_state_update(10.0, 980, 98, 0, 1);
	dc_feeds = 1;
	battery_state_update(20.0, 980, 98, 0, 0);
	battery_state_update(20.0 + BAT_FULL_OFF_MIN, 970, 97, 0, 0);
	CHECK(bat_at_full == 1);
	battery_state_update(30.0 + BAT_FULL_OFF_MIN, 970, 97, 1, 1);
	CHECK(bat_at_full == 0);
	/* the cable in all the time: no matter how long nothing came from it */
	battery_state_update(1000.0, 1000, 100, 1, 1);
	CHECK(bat_at_full == 1);
	dc_feeds = 0;
	battery_state_update(1010.0, 990, 99, 0, 1);
	dc_feeds = 1;
	battery_state_update(1020.0 + BAT_FULL_OFF_MIN, 980, 98, 1, 1);
	CHECK(bat_at_full == 1);
}

/* the low-battery warning belongs to the drain, not to the cable */
static void test_battery_dc_feeds_warn(void)
{
	int i;

	clean_files();
	reset_state();
	bl_now = -1;
	low_warn_pct = 15;
	bat_n = BAT_SAMPLES;
	write_text(BATTERY_STATUS, "Charging\n");
	write_text(TROOT "/charger_online", "1\n");
	dc_tick(1);
	dc_feeds = 1;
	for (i = 0; i < 20; i++)
		battery_state_update(1.0 + i * 20.0, 200, 20, 1, 1);
	CHECK(warn_seq == 0);

	dc_feeds = 0;
	for (i = 0; i < 10; i++) {
		int pct10 = 140 - i * 10;

		battery_state_update(500.0 + i * 20.0, pct10, pct10 / 10, 1, 1);
	}
	CHECK(warn_seq == 1);
	CHECK(warn_armed == 0);
	CHECK(file_has(BATTERY_STATE, "charging=0\ncharger=1\n"));
}

/* the charge log writes 'b' for a cable that carries nothing, not 'f' */
static void test_battery_dc_feeds_log(void)
{
	int i;

	clean_files();
	reset_state();
	bl_now = -1;
	for (i = 0; i < BAT_SAMPLES; i++)
		bat_samples[i] = 145;
	bat_n = BAT_SAMPLES;
	write_text(BATTERY_STATUS, "Charging\n");
	write_text(TROOT "/charger_online", "1\n");
	dc_tick(1);
	dc_feeds = 0;
	battery_state_tick(10.0);
	CHECK(file_has(BATTLOG_PUB, "36bo"));

	clean_files();
	reset_state();
	bl_now = -1;
	for (i = 0; i < BAT_SAMPLES; i++)
		bat_samples[i] = 145;
	bat_n = BAT_SAMPLES;
	write_text(BATTERY_STATUS, "Charging\n");
	write_text(TROOT "/charger_online", "1\n");
	dc_tick(1);
	dc_feeds = 1;
	battery_state_tick(10.0);
	CHECK(file_has(BATTLOG_PUB, "36co"));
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
	set_volume(0);
	CHECK(volume_percent() == 0);
	set_volume(255);
	CHECK(volume_percent() == 100);
	set_volume(128);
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
	set_volume(128);
	bl_level = 100;
	bl_now = 100;
	bl_ready = 1;
	dim_after = 0;
	off_after = 0;
	display_state_write();
	CHECK(file_eq(DISPLAY_STATE,
		      "brightness=100\ndim_after_s=0\noff_after_s=0\n"
		      "dimmed=0\nstandby=0\noff_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15\nvolume=50"));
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
	return WAIT_UNTIL((real_state(pid) == 'T') == stopped);
}

/* line n (from 0) of the fake mixer's log: the level, the paused process's
 * state at that moment, the backlight */
static int mixer_line(int n, int *level, char *st, int *bl)
{
	char buf[1024], *line = buf;

	if (read_file(TROOT "/mixer.log", buf, sizeof(buf)))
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

	if (read_file(TROOT "/mixer.log", buf, sizeof(buf)))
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
	/* the console's own keys: FN, VOL+/- and POWER live here (DT:
	 * r36s-keys), and only they may set fn_held */
	snprintf(in.name, sizeof(in.name), "r36s-keys");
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

/* the line and the state of one FN+VOL step, published on its press */
static void check_osd_brightness(int rfd, unsigned long seq)
{
	char buf[64], want[64];
	ssize_t n;

	snprintf(want, sizeof(want), "seq=%lu\nkind=brightness\npercent=%d",
		 seq, brightness_percent(bl_level));
	CHECK(file_eq(OVERLAY_STATE, want));
	snprintf(want, sizeof(want), "X7_OSD brightness %d\n",
		 brightness_percent(bl_level));
	n = read(rfd, buf, sizeof(buf) - 1);
	CHECK(n > 0);
	if (n > 0) {
		buf[n] = 0;
		CHECK(!strcmp(buf, want));
	}
}

/* FN+VOL, from the pad's events in order: each brightness step reaches the
 * pill (state file and the emulator's line) on the VOL press, while FN is
 * still held, and letting FN go sends nothing. In RetroArch the pill came
 * only on FN's release because RetroArch skipped its commands while FN (its
 * hotkey enable) was held; tests/osd checks that side. */
static void test_overlay_fn_held(void)
{
	char buf[64];
	int rfd;

	clean_files();
	reset_state();
	make_emu();
	make_fifo();
	lit(100);
	rfd = open(EMU_CMD, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	CHECK(rfd >= 0);

	key(BTN_MODE, 1);
	CHECK(fn_held);
	key(KEY_VOLUMEUP, 1);
	CHECK(bl_level == 100 + BL_STEP);
	CHECK(file_eq(BACKLIGHT, "125"));
	check_osd_brightness(rfd, 1);
	key(KEY_VOLUMEUP, 0);
	key(KEY_VOLUMEDOWN, 1);
	key(KEY_VOLUMEDOWN, 2);		/* auto-repeat: no step */
	CHECK(bl_level == 100);
	check_osd_brightness(rfd, 2);
	key(KEY_VOLUMEDOWN, 0);

	key(BTN_MODE, 0);
	CHECK(!fn_held);
	CHECK(overlay_seq == 2);
	CHECK(!overlay_pending);
	CHECK(read(rfd, buf, sizeof(buf)) <= 0);
	close(rfd);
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
	set_volume(128);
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
		      "standby=1\noff_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15\nvolume=50"));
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

/* The button that put the console in standby (or was down when it began) is
 * still held: its auto-repeat is not a wake-up. Without the filter any
 * menu-entered standby came back at once, on the repeat, before the release
 * that input_grab_one() waits for. */
static void test_standby_held_repeat(void)
{
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);

	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(standby == 1);
	key(BTN_EAST, 2);		/* auto-repeat: down since before */
	CHECK(standby == 1);
	CHECK(file_eq(BACKLIGHT, "0"));
	key(BTN_EAST, 0);		/* the release: it was held from before */
	CHECK(standby == 1);
	key(BTN_EAST, 1);		/* a fresh press still wakes it */
	CHECK(!standby);
	key(BTN_EAST, 0);

	/* and POWER's repeat is no press: it must not start the hold that
	 * switches off */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	CHECK(standby_enter(20.0, "test") == 0);
	key(KEY_POWER, 2);
	CHECK(standby == 1);
	CHECK(power_down_at == 0);
	key(KEY_POWER, 1);
	CHECK(!standby);
	CHECK(power_down_at > 0);
}

/* a game the in-game menu holds stopped stays the menu's */
static void test_standby_menu_paused(void)
{
	static const char cmd[] = "/usr/bin/pcsx4all\0-iso\0x.cue";
	pid_t pid;

	clean_files();
	reset_state();
	lit(150);
	set_volume(0);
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
	CHECK(access(TROOT "/mixer.log", F_OK) != 0);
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
	set_volume(0);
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
	set_volume(0);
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
	set_volume(0);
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
	set_volume(0);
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
	set_volume(0);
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
	set_volume(0);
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
	set_volume(0);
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
	set_volume(0);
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
	/* this power-off ends the games too: the frontend must know */
	CHECK(!access(POWER_OFF_MARK, F_OK));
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
	set_volume(0);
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

	/* a benchmark (docs/PERF-HARNESS.md) holds it too; its read-only
	 * subcommands do not */
	{
		static const char bench[] = "/bin/sh\0/usr/bin/x7-bench\0--core\0x.so";
		static const char binfo[] = "/bin/sh\0/usr/bin/x7-bench\0--info";
		static const char brecv[] = "/bin/sh\0/usr/bin/x7-bench\0--receive\0x.so";

		fake_proc(4242, "sh", 'S', bench, sizeof(bench));
		CHECK(standby_enter(41.0, "test") != 0);
		fake_proc(4242, "sh", 'S', brecv, sizeof(brecv));
		CHECK(standby_enter(42.0, "test") != 0);
		fake_proc(4242, "sh", 'S', binfo, sizeof(binfo));
		CHECK(standby_enter(43.0, "test") == 0);
		standby_wake(44.0, "test");
		fake_proc(4242, "fsck.exfat", 'R', fsck, sizeof(fsck));
	}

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
	set_volume(0);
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
		      "standby=1\noff_after_standby_s=600\nuse_standby=1\nlow_warn_pct=15\nvolume=0"));
	backlight_tick(54.0);
	CHECK(file_eq(DISPLAY_SAVED,
		      "dim_after_s=60\noff_after_s=0\noff_after_standby_s=600\nuse_standby=1\nlow_warn_pct=15"));
	CHECK(standby == 1);

	/* only 0 or 1 */
	write_text(DISPLAY_REQ, "use_standby=2\nuse_standby=yes\n");
	display_request(54.5);
	CHECK(use_standby == 1);
	write_text(DISPLAY_REQ, "use_standby=0\n");
	display_request(54.6);
	CHECK(use_standby == 0);
	CHECK(file_has(DISPLAY_STATE, "use_standby=0\nlow_warn_pct=15"));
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
	set_volume(0);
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
	set_volume(0);
	use_standby = 1;
	CHECK(standby_enter(10.0, "test") == 0);
	key(KEY_POWER, 1);
	CHECK(!standby);
	CHECK(power_woke);
	power_tick(power_down_at + POWER_HOLD);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));

	/* the deadline itself, for an uptime where (t + 1.5) - t rounds to
	 * just under 1.5 (the flake: about 1 uptime in 30,000) */
	{
		/* one such uptime (2.5 s after boot); checked to be one, so
		 * the test means something */
		volatile double t = 2.504500000000031;

		CHECK((t + POWER_HOLD) - t < POWER_HOLD);
		clean_files();
		reset_state();
		lit(200);
		set_volume(0);
		use_standby = 1;
		power_down_at = t;
		power_tick(t + POWER_HOLD);
		CHECK(power_down_at == 0);
		wait_powered_off();
		CHECK(file_eq(MARKER, "off"));
	}
}

/* a device another program holds: standby goes on without it, and only
 * what we took is given back */
static void test_grab_busy(void)
{
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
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
	set_volume(0);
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
	set_volume(128);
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
	set_volume(128);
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

/* ------------------------------------------------ charge log and app use */

static char fbuf[16384];

static const char *slurp(const char *path)
{
	if (read_file(path, fbuf, sizeof(fbuf)))
		fbuf[0] = 0;
	return fbuf;
}

/* the apps file's row for kind/name; 0 = found */
static int app_row(const char *kind, const char *name, long *active, long *drop,
		   long *share, long *ago)
{
	char *line = (char *)slurp(BATTAPPS_PUB), *next;

	for (; line && *line; line = next) {
		char k[16], n[40];

		next = strchr(line, '\n');
		if (next)
			*next++ = 0;
		if (sscanf(line, "%15s %39s %ld %ld %ld %ld", k, n, active, drop, share, ago) == 6 &&
		    !strcmp(k, kind) && !strcmp(n, name))
			return 0;
	}
	return -1;
}

/* every 5 min a sample with the screen and charger letters; a stall is a
 * new segment; no sample without a charge */
static void test_log_sampling(void)
{
	int t;

	clean_files();
	reset_state();
	on_ref = 1000;
	battlog_tick(1000, 80, 1, 0, 0);
	CHECK(log_count == 1);
	CHECK(log_at(0)->seg && log_at(0)->on == 0);
	CHECK(log_at(0)->wall >= WALL_MIN);	/* the PC's clock is set */
	CHECK(!strncmp(slurp(BATTLOG_PUB), "v=1\ninterval=300\nspan=86400\nend=0\nseg=0 ", 40));
	for (t = 1001; t < 1300; t++)
		battlog_tick(t, 80, 1, 0, 0);
	CHECK(log_count == 1);
	dimmed = 1;
	battlog_tick(1300, 79, 1, 0, 0);
	dimmed = 0;
	standby = 1;
	battlog_tick(1600.4, 79, 1, 1, 1);
	standby = 0;
	battlog_tick(1900, 100, 1, 0, 1);
	CHECK(log_count == 4);
	CHECK(log_at(3)->on == 900);		/* exactly 300 apart */
	CHECK(strstr(slurp(BATTLOG_PUB), " 80bo 79bd 79cs 100fo") != NULL);
	CHECK(strstr(slurp(BATTLOG_PUB), "\nend=900\n") != NULL);

	/* a whole interval missed: a new segment */
	battlog_tick(2500, 99, 1, 0, 0);
	CHECK(log_count == 5);
	CHECK(log_at(4)->seg && log_at(4)->on == 1500);
	CHECK(strstr(slurp(BATTLOG_PUB), " 100fo\nseg=1500 ") != NULL);
	CHECK(strstr(slurp(BATTLOG_PUB), "\nend=1500\n") != NULL);

	/* no charge known: nothing */
	battlog_tick(2800, -1, 0, 0, 0);
	CHECK(log_count == 5);
}

/* 24 h of ON time: 288 samples; a start that falls out hands its label on */
static void test_log_window(void)
{
	long long wall;
	int i;

	clean_files();
	reset_state();
	for (i = 0; i < 300; i++)
		battlog_tick(i * 300.0, 50 + i % 10, 1, 0, 0);
	CHECK(log_count == 288);
	CHECK(log_at(0)->on == 3600);
	CHECK(log_at(log_count - 1)->on == 89700);
	CHECK(log_at(0)->seg == 1);
	wall = log_at(0)->wall;
	CHECK(wall >= WALL_MIN);		/* the first start's clock + 3600 */
	CHECK(strstr(slurp(BATTLOG_PUB), "\nseg=3600 ") != NULL);
	/* one seg line only */
	CHECK(strstr(strstr(slurp(BATTLOG_PUB), "seg="), "\nseg=") == NULL);
}

/* the saved log comes back at the next start, the ON clock goes on, and
 * the start is a segment of its own; a restart in the same boot takes the
 * copy in /run */
static void test_log_restart(void)
{
	int i;

	clean_files();
	reset_state();
	for (i = 0; i < 3; i++)
		battlog_tick(i * 300.0, 70 - i, 1, 0, 0);
	battlog_tick(700, 67, 1, 0, 0);		/* no sample */
	battlog_save(700);
	CHECK(file_has(BATTLOG_SAVED, "\non=700\n"));

	/* the next boot: /run is empty, uptime starts again; the new start
	 * is strictly after everything saved */
	unlink(BATTLOG_RUN);
	reset_state();
	battlog_start(5.0);
	CHECK(on_base == 701);
	CHECK(log_count == 3);
	battlog_tick(5.0, 66, 1, 0, 0);
	CHECK(log_count == 4);
	CHECK(log_at(3)->seg && log_at(3)->on == 701);
	CHECK(strstr(slurp(BATTLOG_PUB), " 70bo 69bo 68bo\nseg=701 ") != NULL);

	/* the monitor started again in this boot: the RAM copy, newer than
	 * the card's; its first sample was saved with the copy's ON time */
	battlog_tick(305.0, 65, 1, 0, 0);
	CHECK(log_at(4)->on == 1001);
	CHECK(file_has(BATTLOG_RUN, "\non=1001\n"));
	reset_state();
	battlog_start(400.0);
	CHECK(on_base == 1002);
	CHECK(log_count == 5);
	battlog_tick(400.0, 65, 1, 0, 0);
	CHECK(log_at(5)->seg && log_at(5)->on > 1001);

	/* and that start survives the next load: save, load, save, load */
	battlog_save(400.0);
	{
		static char first[16384];

		snprintf(first, sizeof(first), "%s", slurp(BATTLOG_SAVED));
		unlink(BATTLOG_RUN);
		reset_state();
		battlog_start(1.0);
		CHECK(log_count == 6);
		CHECK(log_at(5)->seg && log_at(5)->on == 1002);
		on_ref = 2.0;	/* the same ON time as when it was saved */
		battlog_save(1.0);
		/* only on= moved on, by the second a load adds */
		CHECK(strstr(first, "\non=1002\n") != NULL);
		CHECK(file_has(BATTLOG_SAVED, "\non=1002\n"));
		CHECK(!strcmp(slurp(BATTLOG_SAVED), first));
		unlink(BATTLOG_RUN);
		reset_state();
		battlog_start(1.0);
		CHECK(log_count == 6);
		CHECK(strstr(slurp(BATTLOG_SAVED), "seg=701 ") != NULL);
		CHECK(strstr(slurp(BATTLOG_SAVED), "seg=1002 ") != NULL);
	}
}

/* two in front during one 1 % step share it by their seconds; standby gets
 * what fell in standby; the charger counts nothing */
static void test_acct_shares(void)
{
	long active, drop, share, ago;
	int t;

	clean_files();
	reset_state();
	battlog_tick(0, 50, 1, 0, 0);
	for (t = 10; t <= 100; t += 10)
		battlog_tick(t, 50, 1, 0, 0);		/* menus 100 s */
	fg_set('e', "retroarch", 0);
	for (t = 110; t <= 400; t += 10)
		battlog_tick(t, t == 400 ? 49 : 50, 1, 0, 0);	/* 300 s */
	battlog_publish(400);
	CHECK(strstr(slurp(BATTAPPS_PUB), "v=1\nspan=86400\ntotal_m=1000\nemu retroarch ") ==
	      fbuf);					/* the biggest first */
	CHECK(app_row("emu", "retroarch", &active, &drop, &share, &ago) == 0);
	CHECK(active == 300 && drop == 750 && share == 750 && ago == 0);
	CHECK(app_row("menu", "menu", &active, &drop, &share, &ago) == 0);
	CHECK(active == 100 && drop == 250 && share == 250 && ago == 300);

	/* standby: all of the next two steps */
	standby = 1;
	for (t = 410; t <= 1000; t += 10)
		battlog_tick(t, t == 1000 ? 47 : 49, 1, 0, 0);
	standby = 0;
	battlog_publish(1000);
	CHECK(app_row("standby", "standby", &active, &drop, &share, &ago) == 0);
	CHECK(active == 600 && drop == 2000 && share == 667);

	/* on the charger: no time, no drop; the pending time is forgotten */
	for (t = 1010; t <= 1100; t += 10)
		battlog_tick(t, 46, 1, 1, 1);
	battlog_tick(1110, 46, 1, 0, 0);
	battlog_publish(1110);
	CHECK(strstr(slurp(BATTAPPS_PUB), "total_m=3000\n") != NULL);
	CHECK(app_row("emu", "retroarch", &active, &drop, &share, &ago) == 0);
	CHECK(active == 310);	/* only the 10 s after the unplug */

	/* three equal parts: nothing lost to rounding */
	clean_files();
	reset_state();
	battlog_tick(0, 30, 1, 0, 0);
	fg_set('a', "one", 0);
	for (t = 10; t <= 100; t += 10)
		battlog_tick(t, 30, 1, 0, 0);
	fg_set('a', "two", 0);
	for (t = 110; t <= 200; t += 10)
		battlog_tick(t, 30, 1, 0, 0);
	fg_set('a', "three", 0);
	for (t = 210; t <= 300; t += 10)
		battlog_tick(t, t == 300 ? 29 : 30, 1, 0, 0);
	battlog_publish(300);
	{
		long d1, d2, d3;

		CHECK(app_row("app", "one", &active, &d1, &share, &ago) == 0);
		CHECK(app_row("app", "two", &active, &d2, &share, &ago) == 0);
		CHECK(app_row("app", "three", &active, &d3, &share, &ago) == 0);
		CHECK(d1 + d2 + d3 == 1000);
		CHECK(d1 >= 333 && d2 >= 333 && d3 >= 333);
	}
	/* before the average is in, a fall is not counted */
	clean_files();
	reset_state();
	for (t = 0; t <= 100; t += 10)
		battlog_tick(t, 60 - t / 10, 0, 0, 0);
	battlog_publish(100);
	CHECK(strstr(slurp(BATTAPPS_PUB), "total_m=0\n") != NULL);
	/* a stall adds no seconds */
	battlog_tick(1000, 50, 0, 0, 0);
	battlog_publish(1000);
	CHECK(app_row("menu", "menu", &active, &drop, &share, &ago) == 0);
	CHECK(active == 100);
}

/* only the last 24 hours of ON time are summed */
static void test_acct_window(void)
{
	double secs[FG_MAX];
	long drop[FG_MAX];
	int t, m;

	clean_files();
	reset_state();
	battlog_tick(0, 50, 1, 0, 0);
	for (t = 10; t <= 600; t += 10)
		battlog_tick(t, t == 600 ? 49 : 50, 1, 0, 0);
	m = fg_slot('m', "menu", 0);
	apps_totals(600, secs, drop);
	CHECK(secs[m] == 600 && drop[m] == 1000);
	apps_totals(23 * HOUR_S + 3599, secs, drop);	/* hour 0 is still in */
	CHECK(secs[m] == 600);
	apps_totals(24 * HOUR_S, secs, drop);		/* 24 hours on: out */
	CHECK(secs[m] == 0 && drop[m] == 0);
	/* a new hour in the same slot replaces it */
	hour_add(24 * HOUR_S + 5, m, 7, 0);
	apps_totals(24 * HOUR_S + 5, secs, drop);
	CHECK(secs[m] == 7);
}

/* save, load: the same files again; a damaged file costs only its bad lines */
static void test_battlog_persist(void)
{
	static char log1[16384], apps1[16384];
	int t;

	clean_files();
	reset_state();
	battlog_tick(0, 90, 1, 0, 0);
	for (t = 10; t <= 900; t += 10) {
		if (t == 300)
			fg_set('a', "demo-app", 0);
		if (t == 600)
			standby = 1;
		battlog_tick(t, t < 450 ? 90 : 89, 1, 0, 0);
	}
	standby = 0;
	battlog_publish(900);
	snprintf(log1, sizeof(log1), "%s", slurp(BATTLOG_PUB));
	snprintf(apps1, sizeof(apps1), "%s", slurp(BATTAPPS_PUB));
	battlog_save(900);
	CHECK(strlen(slurp(BATTLOG_SAVED)) < 2048);

	unlink(BATTLOG_RUN);
	reset_state();
	battlog_start(50.0);
	CHECK(on_base == 901);
	on_ref = 51.0;		/* back to the ON time it was saved at */
	battlog_publish(50.0);
	CHECK(!strcmp(slurp(BATTLOG_PUB), log1));
	CHECK(!strcmp(slurp(BATTAPPS_PUB), apps1));

	/* not ours: nothing */
	clean_files();
	reset_state();
	write_text(BATTLOG_SAVED, "garbage\nseg=0 0 50bo\non=10\n");
	CHECK(battlog_load_file(BATTLOG_SAVED) != 0);
	CHECK(log_count == 0 && on_base == 0);

	/* damaged here and there */
	write_text(BATTLOG_SAVED,
		   "v=1\n"
		   "seg=0 0 50bo 49bo 4x9bo 48bo\n"	/* stops at the bad one */
		   "seg=100 0 40bo\n"			/* back in time */
		   "seg=900 5 101bo\n"			/* no good sample */
		   "seg=1200 1700000000 45bs 44cd\n"	/* a clock from before 2025 */
		   "on=1500\n"
		   "fg=0 e retroarch 1400\n"
		   "fg=1 x bad 10\n"
		   "fg=2 a Bad-Name 10\n"
		   "fg=20 m menu 10\n"
		   "fg=4 a waytoolongnamewaytoolongnamewaytoolong 10\n"
		   "h=0 0:120:500 1:50:50 7:9:9 0:abc\n"
		   "h=99 0:10:10\n"			/* after the saved time */
		   "fg=3 m menu 99999\n"
		   "nonsense\n");
	CHECK(battlog_load_file(BATTLOG_SAVED) == 0);
	CHECK(on_base == 1501);		/* the saved time + 1 */
	CHECK(log_count == 4);
	if (log_count == 4) {
		CHECK(log_at(1)->pct == 49);
		CHECK(log_at(2)->seg && log_at(2)->on == 1200 && log_at(2)->wall == 0);
		CHECK(log_at(3)->chg == 'c' && log_at(3)->scr == 'd');
	}
	CHECK(fgs[0].kind == 'e');
	CHECK(!fgs[1].kind && !fgs[2].kind && !fgs[4].kind);
	CHECK(fgs[3].kind == 'm' && fgs[3].last_on == 1500);
	CHECK(hours[0].n == 1 && hours[0].u[0].fg == 0 && hours[0].u[0].drop_m == 500);
	CHECK(hours[99 % HOURS].n == 0);
}

/* what is in front: found after a launch, gone with its process */
static void test_foreground(void)
{
	static const char emu[] = "/usr/bin/retroarch";
	static const char box[] = "/usr/bin/x7-sandbox\0--\0demo-app\0run";
	char path[256], text[32];
	pid_t pid;

	clean_files();
	reset_state();
	pid = spawn(0, NULL);
	fake_proc(pid, "retroarch", 'S', emu, sizeof(emu));
	fg_tick(10.0);			/* no launch seen: no look */
	CHECK(fg_kind_now == 'm');
	make_fifo();			/* x7-launch's FIFO */
	fg_tick(11.0);
	CHECK(fg_kind_now == 'e' && !strcmp(fg_name_now, "retroarch") && fg_pid == pid);
	reap(pid, 0);
	snprintf(path, sizeof(path), "rm -rf '" PROC_DIR "/%d'", (int)pid);
	CHECK(system(path) == 0);
	fg_tick(12.0);
	CHECK(fg_kind_now == 'm' && fg_pid == 0);

	/* a user app: its id */
	pid = spawn(1, NULL);
	fake_proc(pid, "x7-sandbox", 'S', box, sizeof(box));
	snprintf(text, sizeof(text), "%d\n", (int)pid);
	write_text(APP_PID, text);
	write_text(EMU_APP, "demo-app\n");
	CHECK(mkfifo(EMU_CMD ".new", 0600) == 0);
	CHECK(rename(EMU_CMD ".new", EMU_CMD) == 0);	/* the next launch */
	fg_tick(20.0);
	CHECK(fg_kind_now == 'a' && !strcmp(fg_name_now, "demo-app"));
	/* an id that is not one: "app" */
	fg_set('m', "menu", 0);
	write_text(EMU_APP, "../evil\n");
	fg_tick(22.0);
	CHECK(fg_kind_now == 'a' && !strcmp(fg_name_now, "app"));
	reap(pid, 1);
}

/* once per discharge at the level; again after the charger or +5 %; off;
 * the pill in a game, only the counter in the menus */
static void test_low_warning(void)
{
	char buf[64];
	ssize_t n;
	int rfd;

	clean_files();
	reset_state();
	bat_n = BAT_SAMPLES;
	battery_state_update(0, 160, 16, 0, 0);
	CHECK(bat_hyst_pct == 16 && warn_seq == 0);
	battery_state_update(20, 150, 15, 0, 0);
	CHECK(bat_hyst_pct == 15);
	CHECK(warn_seq == 1);
	CHECK(file_has(BATTERY_STATE, "warn_seq=1"));
	battery_state_update(40, 140, 14, 0, 0);
	CHECK(bat_hyst_pct == 14 && warn_seq == 1);	/* once */

	/* the charger re-arms; the next discharge warns again */
	battery_state_update(50, 140, 14, 1, 1);
	battery_state_update(60, 140, 14, 0, 0);
	CHECK(warn_seq == 2);

	/* above the level + 5 re-arms; at + 5 it does not */
	warn_check(21, 1, 0);
	warn_check(20, 1, 0);
	CHECK(warn_seq == 2);
	warn_check(15, 1, 0);
	CHECK(warn_seq == 3);
	warn_check(20, 1, 0);
	warn_check(15, 1, 0);
	CHECK(warn_seq == 3);

	/* off; and never on the raw reading before the average */
	low_warn_pct = 0;
	warn_armed = 1;
	warn_check(5, 1, 0);
	CHECK(warn_seq == 3);
	low_warn_pct = 15;
	warn_check(10, 0, 0);
	CHECK(warn_seq == 3);

	/* the counter and the arming survive a restart that leaves /run: the
	 * file was last written at the second warning */
	CHECK(file_has(BATTERY_STATE, "warn_seq=2\nwarn_armed=0"));
	warn_seq = 0;
	warn_armed = 1;
	warn_load();
	CHECK(warn_seq == 2);
	CHECK(warn_armed == 0);

	/* in a game: the pill on the FIFO */
	clean_files();
	reset_state();
	make_emu();
	make_fifo();
	rfd = open(EMU_CMD, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	CHECK(rfd >= 0);
	warn_check(15, 1, 0);
	n = read(rfd, buf, sizeof(buf) - 1);
	CHECK(n > 0);
	if (n > 0) {
		buf[n] = 0;
		CHECK(!strcmp(buf, "X7_OSD battery 15\n"));
	}
	CHECK(!warn_pending);
	close(rfd);

	/* in the menus: only the counter */
	clean_files();
	reset_state();
	make_fifo();
	rfd = open(EMU_CMD, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	warn_check(10, 1, 0);
	CHECK(warn_seq == 1);
	CHECK(read(rfd, buf, sizeof(buf)) <= 0);
	close(rfd);
}

/* numbers too big for the sums: refused at load, and what follows still
 * lands inside the tables */
static void test_battlog_overflow(void)
{
	int i;

	CHECK(hour_slot(-5) >= 0 && hour_slot(-5) < HOURS);
	CHECK(hour_slot(-24) == 0);
	CHECK(hour_slot(0x7fffffffffffffffLL) >= 0 &&
	      hour_slot(0x7fffffffffffffffLL) < HOURS);

	clean_files();
	reset_state();
	write_text(BATTLOG_SAVED,
		   "v=1\n"
		   "seg=0 0 50bo 49bo\n"
		   "seg=99999999999999999999 0 50bo\n"	/* not even a long long */
		   "seg=1099511627777 0 40bo\n"		/* 2^40 + 1 */
		   "seg=600 1099511627777 40bo\n"	/* the clock too */
		   "on=9223372036854775807\n"
		   "on=-5\n"
		   "fg=0 m menu 9223372036854775807\n"
		   "fg=1 e retroarch 99999999999999999999\n"
		   "fg=2 s standby 300\n"
		   "h=9223372036854775807 2:10:10\n"
		   "h=-1 2:10:10\n"
		   "h=0 2:10:10 2:99999999999999999999:1 2:1:-1\n");
	CHECK(battlog_load_file(BATTLOG_SAVED) == 0);
	CHECK(log_count == 2);
	CHECK(on_base == 301);		/* the samples' and fg's times only */
	CHECK(!fgs[0].kind && !fgs[1].kind && fgs[2].kind == 's');
	CHECK(hours[0].n == 1 && hours[0].u[0].drop_m == 10);
	for (i = 1; i < HOURS; i++)
		CHECK(hours[i].n == 0);
	/* a boot after it: every write stays in the tables */
	on_ref = 0;
	log_next = 0;
	for (i = 0; i <= 20; i++)
		battlog_tick(i * 10.0, 50 - i / 10, 1, 0, 0);
	CHECK(log_count == 3);
	CHECK(log_at(2)->seg && log_at(2)->on == 301);

	/* the whole-file limit: only the first 64 KiB are read */
	clean_files();
	reset_state();
	{
		FILE *f = fopen(BATTLOG_SAVED, "we");

		CHECK(f != NULL);
		if (f) {
			fputs("v=1\non=100\n", f);
			for (i = 0; i < 20000; i++)
				fputs("nonsense line\n", f);
			fputs("fg=0 m menu 50\n", f);
			fclose(f);
		}
	}
	CHECK(battlog_load_file(BATTLOG_SAVED) == 0);
	CHECK(!fgs[0].kind);		/* beyond the limit: not read */
	CHECK(on_base == 101);
}

/* the number of the program in front now belongs to another one: back to
 * the menus; a launch is also seen by its id file, and the search lasts
 * long enough for the memory wait */
static void test_foreground_more(void)
{
	static const char emu[] = "/usr/bin/pcsx4all";
	static const char sh[] = "/bin/sh";
	pid_t pid;

	clean_files();
	reset_state();
	pid = spawn(0, NULL);
	fake_proc(pid, "pcsx4all", 'S', emu, sizeof(emu));
	make_fifo();
	fg_tick(10.0);
	CHECK(fg_kind_now == 'e' && fg_pid == pid);
	fake_proc(pid, "sh", 'S', sh, sizeof(sh));	/* the number reused */
	fg_tick(11.0);
	CHECK(fg_kind_now == 'm' && fg_pid == 0);
	reap(pid, 0);

	/* x7-launch writes /run/x7-emu.app; the program comes 80 s later */
	clean_files();
	reset_state();
	make_fifo();
	fg_tick(100.0);				/* the FIFO is seen */
	fg_tick(100.0 + FG_SCAN_S);		/* that window is over */
	write_text(EMU_APP, "retroarch\n");
	fg_tick(200.0);				/* the id file: a new window */
	CHECK(fg_kind_now == 'm');
	pid = spawn(0, NULL);
	fake_proc(pid, "retroarch", 'S', emu, sizeof(emu));
	fg_tick(280.0);
	CHECK(fg_kind_now == 'e' && !strcmp(fg_name_now, "retroarch"));
	reap(pid, 0);

	/* nothing changed: no look, even with a program there */
	clean_files();
	reset_state();
	make_fifo();
	fg_tick(10.0);
	fg_tick(10.0 + FG_SCAN_S + 1);
	pid = spawn(0, NULL);
	fake_proc(pid, "retroarch", 'S', emu, sizeof(emu));
	fg_tick(10.0 + FG_SCAN_S + 5);
	CHECK(fg_kind_now == 'm');
	reap(pid, 0);
}

/* a warning the full FIFO held back is dropped when the charger comes:
 * no stale pill reaches the game */
static void test_warn_stale_pill(void)
{
	char fill[4096], drain[8192];
	ssize_t n;
	int rfd, wfd;

	clean_files();
	reset_state();
	make_emu();
	make_fifo();
	rfd = open(EMU_CMD, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	wfd = open(EMU_CMD, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	CHECK(rfd >= 0 && wfd >= 0);
	memset(fill, 'x', sizeof(fill));
	while (write(wfd, fill, sizeof(fill)) > 0)
		;
	warn_check(15, 1, 0);
	CHECK(warn_seq == 1);
	CHECK(warn_pending);		/* the pipe is full */
	warn_check(15, 1, 1);		/* the charger */
	CHECK(!warn_pending);
	close(wfd);
	while (read(rfd, drain, sizeof(drain)) > 0)
		;
	warn_flush();			/* the next tick */
	n = read(rfd, drain, sizeof(drain));
	CHECK(n <= 0);			/* nothing came */
	close(rfd);
}

/* the setting: request, state, saved file, x7game.cfg */
static void test_low_warn_setting(void)
{
	clean_files();
	reset_state();
	lit(200);
	write_text(DISPLAY_REQ, "low_warn_pct=10\n");
	display_request(10.0);
	CHECK(low_warn_pct == 10);
	CHECK(file_has(DISPLAY_STATE, "low_warn_pct=10"));
	write_text(DISPLAY_REQ, "low_warn_pct=12\nlow_warn_pct=x\n");
	display_request(11.0);
	CHECK(low_warn_pct == 10);
	write_text(DISPLAY_REQ, "low_warn_pct=0\n");
	display_request(12.0);
	CHECK(low_warn_pct == 0);
	backlight_tick(15.0);
	CHECK(file_has(DISPLAY_SAVED, "low_warn_pct=0"));

	clean_files();
	reset_state();
	display_load();
	CHECK(low_warn_pct == 15);
	write_text(CONF, "low_warn_pct=20\n");
	display_load();
	CHECK(low_warn_pct == 20);
	write_text(CONF, "low_warn_pct=12\n");
	display_load();
	CHECK(low_warn_pct == 15);
	write_text(CONF, "low_warn_pct=20\n");
	write_text(DISPLAY_SAVED, "low_warn_pct=10\n");
	display_load();
	CHECK(low_warn_pct == 10);
}

/* ------------------------------------------------ review fixes (G1) */

/* HW-1: an automatic power-off waits while X7DATA is checked or an update
 * written (Auto-sleep without standby, and a long standby); POWER does not */
static void test_auto_off_busy(void)
{
	static const char fsck[] = "fsck.exfat\0-y\0/dev/mmcblk0p4";
	static const char update[] = "/bin/sh\0/usr/sbin/x7-update\0--boot";

	/* Auto-sleep, "Use standby" off */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	dim_after = 0;
	off_after = 120;
	idle_since = 1000;
	fake_proc(4242, "fsck.exfat", 'R', fsck, sizeof(fsck));
	backlight_tick(1120);
	CHECK(dimmed == 1);
	backlight_tick(1130);
	CHECK(!powering_off);
	CHECK(standby_retry_at == 1140);
	CHECK(dimmed == 1);
	backlight_tick(1135);
	CHECK(!powering_off);
	backlight_tick(1140);			/* still checking */
	CHECK(!powering_off);
	if (system("rm -rf '" PROC_DIR "'"))
		printf("could not clear the fake proc\n");
	backlight_tick(1145);			/* not before the retry */
	CHECK(!powering_off);
	backlight_tick(1150);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));

	/* a long standby, an update started over the USB shell meanwhile */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	off_after_standby = 600;
	CHECK(standby_enter(10.0, "test") == 0);
	fake_proc(4243, "sh", 'S', update, sizeof(update));
	backlight_tick(610);
	CHECK(!powering_off);
	CHECK(standby == 1);
	if (system("rm -rf '" PROC_DIR "'"))
		printf("could not clear the fake proc\n");
	backlight_tick(620);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));

	/* POWER does not wait */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	fake_proc(4242, "fsck.exfat", 'R', fsck, sizeof(fsck));
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
}

/* a key event from one of the monitor's devices */
static void key_from(struct input *in, unsigned int code, int value)
{
	struct input_event ev;

	memset(&ev, 0, sizeof(ev));
	ev.type = EV_KEY;
	ev.code = code;
	ev.value = value;
	handle_event(in, &ev);
}

/* HW-3: a key held as standby begins (the menu's A): its device is taken
 * only after that key's release, so the release still reaches the
 * frontend and x7-padd */
static void test_grab_held_key(void)
{
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	ninputs = 2;
	memset(inputs, 0, 2 * sizeof(inputs[0]));
	inputs[0].fd = 100;
	snprintf(inputs[0].name, sizeof(inputs[0].name), "R36S gamepad");
	inputs[1].fd = 101;
	snprintf(inputs[1].name, sizeof(inputs[1].name), "gpio-keys");
	held_fd = 100;
	held_code = BTN_SOUTH;

	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(standby == 1);
	CHECK(grab_count(100, 1) == 0);		/* A still down: not yet */
	CHECK(inputs[0].grabbed == 0 && inputs[0].grab_wait == 1);
	CHECK(inputs[1].grabbed == 1);		/* the other one at once */
	held_fd = -1;				/* A let go */
	key_from(&inputs[0], BTN_SOUTH, 0);
	CHECK(standby == 1);			/* a release does not wake */
	CHECK(grab_count(100, 1) == 1);
	CHECK(inputs[0].grabbed == 1 && inputs[0].grab_wait == 0);
	key_from(&inputs[0], BTN_EAST, 1);
	CHECK(!standby);
	key_from(&inputs[0], BTN_EAST, 0);
	CHECK(inputs[0].grabbed == 0 && inputs[1].grabbed == 0);

	/* woken while still held: never taken */
	grab_n = 0;
	held_fd = 100;
	CHECK(standby_enter(20.0, "test") == 0);
	CHECK(inputs[0].grab_wait == 1);
	write_text(DISPLAY_REQ, "standby=0\n");
	display_request(21.0);
	CHECK(!standby);
	backlight_tick(23.5);			/* the 2 s limit lets the rest go */
	CHECK(inputs[0].grab_wait == 0);
	CHECK(grab_count(100, 1) == 0);

	/* a key bit that never goes up (a stuck key): taken after 3 s */
	grab_n = 0;
	held_fd = 100;
	CHECK(standby_enter(30.0, "test") == 0);
	CHECK(inputs[0].grab_wait == 1);
	backlight_tick(32.5);
	CHECK(grab_count(100, 1) == 0);
	backlight_tick(33.0);
	CHECK(grab_count(100, 1) == 1);
	CHECK(inputs[0].grabbed == 1 && inputs[0].grab_wait == 0);
	held_fd = -1;
	key_from(&inputs[0], BTN_EAST, 1);
	CHECK(!standby);
	key_from(&inputs[0], BTN_EAST, 0);
	CHECK(inputs[0].grabbed == 0);
	ninputs = 0;

	/* a device that comes in standby with a key down: waited for within
	 * the first 3 s, taken at once after them */
	write_text(TROOT "/event9", "");
	held_fd = -2;
	held_code = BTN_SOUTH;
	CHECK(standby_enter(40.0, "test") == 0);
	add_input(TROOT "/event9");
	CHECK(ninputs == 1);
	CHECK(inputs[0].grab_wait == 1 && inputs[0].grabbed == 0);
	drop_input(0);
	backlight_tick(43.0);			/* the 3 s are over */
	CHECK(grab_force_at == 0);
	add_input(TROOT "/event9");
	CHECK(ninputs == 1);
	CHECK(inputs[0].grabbed == 1 && inputs[0].grab_wait == 0);
	held_fd = -1;
	standby_wake(44.0, "test");
	key_from(&inputs[0], BTN_EAST, 0);
	CHECK(!grabbed && inputs[0].grabbed == 0);
	drop_input(0);
	unlink(TROOT "/event9");

	/* a slot used again by a new device keeps nothing of the old one */
	write_text(TROOT "/event9", "");
	inputs[0].grab_wait = 1;
	inputs[0].grabbed = 1;
	add_input(TROOT "/event9");
	CHECK(ninputs == 1);
	CHECK(inputs[0].grab_wait == 0 && inputs[0].grabbed == 0);
	if (ninputs)
		drop_input(0);
	unlink(TROOT "/event9");
}

/* HW-4 (S1): on the charger this driver says "Charging" (or "Full"), never
 * more; the cutoff counts when the averaged level is low and has kept
 * falling (over 5 min normally, over 90 s within a level of the cutoff).
 * One level for all 16 readings every `every` s; 0 = end. */
static int charger_run_every(const char *status, const int *levels, double t0,
    int every)
{
	int i, k;

	clean_files();
	reset_state();
	dc_online = 1;
	trend_dc = 1;			/* on the charger for long: settled */
	battery_off_level = 130;
	if (status)
		write_text(BATTERY_STATUS, status);
	bat_n = BAT_SAMPLES;
	critical_last = t0;
	for (k = 0; levels[k]; k++) {
		for (i = 0; i < BAT_SAMPLES; i++)
			bat_samples[i] = levels[k];
		critical_tick_at(t0 + (double)every * k);
		if (powering_off)
			return k;
	}
	return -1;
}

static int charger_run(const char *status, const int *levels, double t0)
{
	return charger_run_every(status, levels, t0, 30);
}

static void test_cutoff_on_charger(void)
{
	/* losing to the drain: falls one level a minute and a half to 129 */
	static const int fall[] = { 132, 132, 131, 131, 131, 130, 130, 130, 129, 129,
				    129, 129, 129, 0 };
	static const int flat[] = { 129, 129, 129, 129, 129, 129, 129, 129, 129, 129,
				    129, 129, 129, 129, 129, 129, 129, 129, 129, 0 };
	/* the average's jitter around a steady level */
	static const int noisy[] = { 130, 129, 130, 129, 130, 129, 130, 129, 130, 129,
				     130, 129, 130, 129, 130, 129, 130, 129, 0 };
	static const int rising[] = { 128, 128, 128, 129, 129, 129, 129, 130, 130, 130,
				      130, 130, 130, 130, 0 };
	int k, i;

	/* a one-level fall: near the cutoff the short window sees it after
	 * 90 s (tick 8), so the count and the power-off come at tick 9,
	 * where the 5-min window alone would need tick 11 */
	k = charger_run("Charging\n", fall, 1000);
	CHECK(k == 9);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));

	CHECK(charger_run("Charging\n", flat, 1000) == -1);
	CHECK(critical_seconds < 0);
	CHECK(charger_run("Charging\n", noisy, 1000) == -1);
	CHECK(charger_run("Charging\n", rising, 1000) == -1);
	/* "Full", or a status that can't be read: held back */
	CHECK(charger_run("Full\n", fall, 1000) == -1);
	CHECK(charger_run(NULL, fall, 1000) == -1);
	/* a stall in the middle starts the window again */
	CHECK(charger_run("Charging\n", fall, 1000) == 9);
	wait_powered_off();
	clean_files();
	reset_state();
	dc_online = 1;
	write_text(BATTERY_STATUS, "Charging\n");
	bat_n = BAT_SAMPLES;
	for (k = 0; fall[k]; k++) {
		int i;

		for (i = 0; i < BAT_SAMPLES; i++)
			bat_samples[i] = fall[k];
		critical_tick_at(1000 + 30.0 * k + (k >= 6 ? 600 : 0));
	}
	CHECK(!powering_off);
	/* after the stall both windows start again: the count is at its
	 * beginning, not carried over from before it */
	CHECK(critical_seconds >= 0 && critical_seconds < 30);
	/* off the charger: as before, no trend needed */
	clean_files();
	reset_state();
	dc_online = 0;
	write_text(BATTERY_STATUS, "Discharging\n");
	bat_n = BAT_SAMPLES;
	for (k = 0; k < BAT_SAMPLES; k++)
		bat_samples[k] = 129;
	critical_last = 1000;
	critical_tick_at(1001);
	critical_tick_at(1031);
	CHECK(powering_off);
	wait_powered_off();

	/* Plugged in at a low level (the count had started): the reading
	 * jumps to 134 and relaxes to 130 within the first minute while it
	 * charges, then stays. That is no fall: no cutoff. (Trend samples
	 * taken during the jump would make the first 5 min window look like
	 * a fall of four levels, long enough for the 30 s count.) Every
	 * second as in the monitor; dc_tick has emptied the ring, it fills
	 * again one reading a second. */
	clean_files();
	reset_state();
	write_text(BATTERY_STATUS, "Discharging\n");
	bat_n = BAT_SAMPLES;
	for (k = 0; k < BAT_SAMPLES; k++)
		bat_samples[k] = 129;
	critical_last = 990;
	for (k = 990; k < 1000; k++)
		critical_tick_at(k);
	CHECK(critical_seconds >= 0 && !powering_off);	/* counting */
	dc_online = 1;
	write_text(BATTERY_STATUS, "Charging\n");
	bat_n = 0;
	bat_i = 0;
	for (k = 0; k < 900 && !powering_off; k++) {
		int lvl = k < 35 ? 134 : 130;

		if (bat_n < BAT_SAMPLES)
			bat_n++;
		bat_samples[bat_i] = lvl;
		bat_i = (bat_i + 1) % BAT_SAMPLES;
		critical_tick_at(1000 + k);
	}
	CHECK(!powering_off);
	CHECK(critical_seconds < 0);

	/* H1: a weak charger under a game's drain, one level a minute, with
	 * the reading a level above the true charge. Ticks every 15 s: the
	 * short window (90 s of fall once the average is within a level of
	 * the cutoff) starts the count at tick 6, so the power-off comes at
	 * tick 8 (2 min in), long before the 5-min window would be full. */
	static const int weak[] = { 130, 130, 130, 130, 129, 129, 129, 129,
				    129, 0 };

	k = charger_run_every("Charging\n", weak, 1000, 15);
	CHECK(k == 8);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));

	/* a good charger holds the level at the cutoff while the battery
	 * comes back: no fall in either window, so no cutoff, even with the
	 * average sitting at battery_off_level the whole time */
	static const int hold[] = { 130, 130, 130, 130, 130, 130, 130, 130,
				    130, 130, 130, 130, 130, 130, 130, 130,
				    130, 130, 130, 130, 0 };
	static const int hold_jitter[] = { 130, 129, 130, 129, 130, 129, 130,
					   129, 130, 129, 130, 129, 130, 129,
					   130, 129, 130, 129, 130, 0 };
	/* and charging lifts the average out of the zone again: the short
	 * window empties, the count is forgotten */
	static const int lift[] = { 130, 130, 130, 130, 131, 131, 131, 131,
				    132, 132, 132, 132, 0 };

	CHECK(charger_run_every("Charging\n", hold, 1000, 15) == -1);
	CHECK(critical_seconds < 0);
	CHECK(charger_run_every("Charging\n", hold_jitter, 1000, 15) == -1);
	CHECK(critical_seconds < 0);
	CHECK(charger_run_every("Charging\n", lift, 1000, 15) == -1);
	CHECK(critical_seconds < 0);

	/* the count had started on the weak charger and the cable comes
	 * out: on the battery the count goes on from where it was */
	clean_files();
	reset_state();
	dc_online = 1;
	trend_dc = 1;
	battery_off_level = 130;
	write_text(BATTERY_STATUS, "Charging\n");
	bat_n = BAT_SAMPLES;
	critical_last = 1000;
	for (k = 0; k < 7; k++) {
		for (i = 0; i < BAT_SAMPLES; i++)
			bat_samples[i] = weak[k];
		critical_tick_at(1000 + 15.0 * k);
	}
	CHECK(critical_seconds >= 0 && !powering_off);	/* counting since tick 6 */
	dc_online = 0;
	write_text(BATTERY_STATUS, "Discharging\n");
	for (i = 0; i < BAT_SAMPLES; i++)
		bat_samples[i] = 129;
	for (k = 7; k < 9; k++)
		critical_tick_at(1000 + 15.0 * k);
	CHECK(powering_off);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
}

/* HW-6: a POWER press whose release is still unread when the hold time
 * is up (a stall of ours) is not a hold: the kernel says the key is up */
static void test_power_stall(void)
{
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	use_standby = 1;
	ninputs = 1;
	memset(inputs, 0, sizeof(inputs[0]));
	inputs[0].fd = 100;
	snprintf(inputs[0].name, sizeof(inputs[0].name), "gpio-keys");

	/* the press wakes from standby, let go during the stall */
	CHECK(standby_enter(10.0, "test") == 0);
	held_fd = 100;
	held_code = KEY_POWER;
	key_from(&inputs[0], KEY_POWER, 1);
	CHECK(!standby);
	held_fd = -1;
	power_tick(power_down_at + POWER_HOLD + 0.5);
	CHECK(!powering_off);
	key_from(&inputs[0], KEY_POWER, 0);	/* read late: spent, as woken */
	CHECK(!standby);
	CHECK(!powering_off);

	/* awake: a short press read late still means standby */
	key_from(&inputs[0], KEY_POWER, 0);	/* the grab goes */
	held_fd = 100;
	key_from(&inputs[0], KEY_POWER, 1);
	held_fd = -1;
	power_tick(power_down_at + POWER_HOLD + 0.5);
	CHECK(!powering_off);
	key_from(&inputs[0], KEY_POWER, 0);
	CHECK(standby == 1);
	CHECK(!powering_off);
	key_from(&inputs[0], BTN_SOUTH, 1);
	CHECK(!standby);
	key_from(&inputs[0], BTN_SOUTH, 0);

	/* really held: off */
	held_fd = 100;
	key_from(&inputs[0], KEY_POWER, 1);
	power_tick(power_down_at + POWER_HOLD);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	ninputs = 0;
}

/* HW-5: the frontend's request and a boxed app's (x7-sandbox's file) are
 * both applied in one tick; from the app's only brightness and active */
static void test_app_request(void)
{
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	write_text(DISPLAY_REQ, "dim_after_s=30\n");
	write_text(DISPLAY_REQ_APP, "active=1\nbrightness=90\ndim_after_s=10\n"
		   "off_after_s=600\nuse_standby=1\nlow_warn_pct=0\nstandby=1\n");
	display_request(500.0);
	CHECK(dim_after == 30);			/* the frontend's, not lost */
	CHECK(bl_level == 90);			/* the app's */
	CHECK(file_eq(BACKLIGHT, "90"));
	CHECK(idle_since == 500.0);
	CHECK(off_after == 0 && use_standby == 0 && low_warn_pct == 15);
	CHECK(!standby);
	CHECK(access(DISPLAY_REQ, F_OK) && access(DISPLAY_REQ_APP, F_OK));
	CHECK(access(DISPLAY_TAKEN, F_OK) && access(DISPLAY_TAKEN_APP, F_OK));

	/* the log names who asked */
	unlink(TROOT "/events.log");
	event_log = fopen(TROOT "/events.log", "a+e");
	write_text(DISPLAY_REQ_APP, "brightness=70\n");
	display_request(501.0);
	write_text(DISPLAY_REQ, "brightness=80\n");
	display_request(502.0);
	if (event_log)
		fclose(event_log);
	event_log = NULL;
	CHECK(file_has(TROOT "/events.log", "% (app)"));
	CHECK(file_has(TROOT "/events.log", "% (Settings)"));
	unlink(TROOT "/events.log");
}

/* HW-13: a level at or below the dim level still dims (to half), never
 * below dim_floor (BL_MIN: a lower PWM level may be black on the panel);
 * a dim too small to see (under DIM_SEEN) is still a dim, and the state
 * says dim_visible=0 for the frontend's warning */
static void test_dim_low_level(void)
{
	static const int lv[] = { 30, 20, 13, 12, 10 }, want[] = { 15, 10, 10, 10, 10 },
			 seen[] = { 1, 1, 0, 0, 0 };
	char text[16];
	int k;

	for (k = 0; k < 5; k++) {
		clean_files();
		reset_state();
		lit(lv[k]);
		dim_level = 40;
		dim_after = 60;
		off_after = 0;
		idle_since = 1000;
		backlight_tick(1060);
		CHECK(dimmed == 1);
		snprintf(text, sizeof(text), "%d", want[k]);
		CHECK(file_eq(BACKLIGHT, text));
		snprintf(text, sizeof(text), "dimmed=1\n");
		CHECK(file_has(DISPLAY_STATE, text));
		snprintf(text, sizeof(text), "dim_visible=%d", seen[k]);
		CHECK(file_has(DISPLAY_STATE, text));
		activity_at(1061);
		snprintf(text, sizeof(text), "%d", lv[k]);
		CHECK(file_eq(BACKLIGHT, text));
		CHECK(!file_has(DISPLAY_STATE, "dim_visible"));	/* only while dimmed */
	}

	/* dim_floor= in x7game.cfg, once the panel was seen to show it */
	clean_files();
	reset_state();
	write_text(CONF, "dim_floor=2\n");
	display_load();
	CHECK(dim_floor == 2);
	lit(10);
	dim_level = 40;
	idle_since = 1000;
	backlight_tick(1060);
	CHECK(file_eq(BACKLIGHT, "5"));
	CHECK(file_has(DISPLAY_STATE, "dim_visible=1"));
	/* 0 would be dark: not taken */
	clean_files();
	reset_state();
	write_text(CONF, "dim_floor=0\n");
	display_load();
	CHECK(dim_floor == BL_MIN);
	/* above the dim level: the dim level, as before */
	clean_files();
	reset_state();
	lit(200);
	dim_level = 40;
	idle_since = 1000;
	backlight_tick(1060);
	CHECK(file_eq(BACKLIGHT, "40"));
}

/* HW-14: battery_off_level above LEVEL_EMPTY + 15 is taken as that; values
 * from 1 to LEVEL_EMPTY would only switch the cutoff off (the battery never
 * reads below LEVEL_EMPTY while the console runs), so they mean the
 * default, with a word in the log like the clamp above the range */
static void test_battery_off_level_cap(void)
{
	static const char *const cfg[] = {
		"battery_off_level=175\n", "battery_off_level=144\n",
		"battery_off_level=143\n", "battery_off_level=131\n",
		"battery_off_level=0\n", "battery_off_level=176\n",
		"battery_off_level=127\n", "battery_off_level=100\n",
		"battery_off_level=1\n", "battery_off_level=128\n"
	};
	static const int want[] = { 143, 143, 143, 131, 0, BATTERY_OFF_DEFAULT,
				    BATTERY_OFF_DEFAULT, BATTERY_OFF_DEFAULT,
				    BATTERY_OFF_DEFAULT, BATTERY_OFF_DEFAULT };
	int k;

	for (k = 0; k < 10; k++) {
		clean_files();
		reset_state();
		write_text(CONF, cfg[k]);
		read_battery_off_level();
		CHECK(battery_off_level == want[k]);
	}
	/* the low clamp is logged, so the setting's owner can see it */
	clean_files();
	reset_state();
	unlink(TROOT "/events.log");
	event_log = fopen(TROOT "/events.log", "a+e");
	write_text(CONF, "battery_off_level=64\n");
	read_battery_off_level();
	if (event_log)
		fclose(event_log);
	event_log = NULL;
	CHECK(battery_off_level == BATTERY_OFF_DEFAULT);
	CHECK(file_has(TROOT "/events.log", "battery_off_level=64 is below"));
	unlink(TROOT "/events.log");
}

/* HW-9: a stop signal that came before the poll (during the ticks) still
 * ends its wait at once */
static void test_stop_wakes_poll(void)
{
	struct pollfd fds[2];
	struct sigaction dfl = { .sa_handler = SIG_DFL };
	double t0, took;

	stopping = 0;
	stop_setup();
	CHECK(stop_pipe[0] >= 0);
	raise(SIGTERM);			/* as if during the ticks */
	CHECK(stopping);
	t0 = uptime();
	wait_events(fds, 0, 2000);
	took = uptime() - t0;
	CHECK(took < 0.5);
	if (took >= 0.5)
		printf("  the wait took %.2f s\n", took);
	sigaction(SIGTERM, &dfl, NULL);
	sigaction(SIGINT, &dfl, NULL);
	sigaction(SIGHUP, &dfl, NULL);
	sigaction(SIGQUIT, &dfl, NULL);
	close(stop_pipe[0]);
	close(stop_pipe[1]);
	stop_pipe[0] = stop_pipe[1] = -1;
	stopping = 0;
}

/* HW-9: stopped in standby: the game goes on, the waiting saves reach
 * the card, and only then the mixer and the light of the wake */
static void test_stop_order(void)
{
	static const char cmd[] = "/usr/bin/retroarch";
	char log[1024];
	pid_t pid;

	clean_files();
	reset_state();
	lit(200);
	set_volume(128);
	pid = spawn(0, NULL);
	fake_proc(pid, "retroarch", 'S', cmd, sizeof(cmd));
	child_pid_file(pid);
	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(wait_stopped(pid, 1));
	write_text(DISPLAY_REQ, "brightness=150\n");
	display_request(11.0);
	CHECK(bl_save_at > 0);
	CHECK(access(BL_SAVED, F_OK) != 0);
	monitor_stop();
	CHECK(!standby);
	CHECK(wait_stopped(pid, 0));
	CHECK(file_eq(BL_SAVED, "150"));
	CHECK(file_eq(BACKLIGHT, "150"));
	/* line 0: the mute going in; line 1: the wake's, after the save */
	CHECK(!read_file(TROOT "/mixer.log", log, sizeof(log)));
	CHECK(strstr(log, "128 ") && strstr(strstr(log, "128 "), "blsaved"));
	reap(pid, 0);
	unlink(BATTERY_SAVED);
	unlink(BATTLOG_SAVED);
}

/* HW-10: the power-off starts without writing the card first; the change
 * still waiting is written by the stop that follows */
static void test_power_off_no_save(void)
{
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	write_text(DISPLAY_REQ, "brightness=120\ndim_after_s=30\n");
	display_request(5.0);
	CHECK(bl_save_at > 0 && disp_save_at > 0);
	power_off("test");
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	CHECK(access(BL_SAVED, F_OK) != 0);
	CHECK(access(DISPLAY_SAVED, F_OK) != 0);
	CHECK(bl_save_at > 0 && disp_save_at > 0);
	monitor_stop();				/* init's SIGTERM */
	CHECK(file_eq(BL_SAVED, "120"));
	CHECK(file_has(DISPLAY_SAVED, "dim_after_s=30\n"));
	unlink(BATTERY_SAVED);
	unlink(BATTLOG_SAVED);
}

/* POWER with power_resume: /run/x7-power-resume (folder, entry) makes the
 * monitor save the position before the power-off; a stuck save is killed
 * after POSITION_WAIT, a damaged file is ignored, and a game paused in
 * standby runs again before the save. The stand-in x7-position appends
 * what it was run with to order.log, as the stand-in poweroff does. */
static void test_power_position(void)
{
	static const char cmd[] = "/usr/bin/retroarch";
	char text[64], longline[400];
	pid_t game;
	double t0, took;

	/* without the file: exactly as before */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	CHECK(file_eq(TROOT "/order.log", "off"));
	/* ...and the frontend can tell that the games end for this */
	CHECK(!access(POWER_OFF_MARK, F_OK));

	/* with it: the position first, then the power-off */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(POWER_RESUME, "RPG\nGame.cue\nmain\n");
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	CHECK(file_eq(TROOT "/order.log", "pos save --profile main --wait-ms 3000 --banner RPG Game.cue --boot\noff"));

	/* a file written on a PC: the CR of CRLF is not part of the entry */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(POWER_RESUME, "RPG\r\nGame.cue\r\nchild\r\n");
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(TROOT "/order.log", "pos save --profile child --wait-ms 3000 --banner RPG Game.cue --boot\noff"));

	/* damaged: an empty folder, a control character, an over-long line */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(POWER_RESUME, "\nGame.cue\nmain\n");
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(TROOT "/order.log", "off"));
	CHECK(access(MARKER, F_OK) == 0);

	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(POWER_RESUME, "RPG\nGa\001me\nmain\n");
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(TROOT "/order.log", "off"));

	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	memset(longline, 'a', sizeof(longline) - 2);
	longline[sizeof(longline) - 2] = '\n';
	longline[sizeof(longline) - 1] = 0;
	write_text(POWER_RESUME, longline);
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(TROOT "/order.log", "off"));

	/* a save that never finishes does not hold the console on: killed
	 * after the bound, and the power-off still happens */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(TROOT "/position-hang", "");
	write_text(POWER_RESUME, "A\nB\nmain\n");
	t0 = uptime();
	key(KEY_POWER, 1);
	wait_powered_off();
	took = uptime() - t0;
	CHECK(file_eq(MARKER, "off"));
	CHECK(took >= POSITION_WAIT - 0.1);
	CHECK(took < POSITION_WAIT + 5);
	if (!read_file(TROOT "/position.pid", text, sizeof(text))) {
		game = (pid_t)atoi(text);

		CHECK(game <= 0 || kill(game, 0) != 0);	/* it was killed */
	}
	unlink(TROOT "/position-hang");

	/* a game paused in standby is run again before it is asked to save:
	 * a stopped process would never read the command */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	game = spawn(0, NULL);
	fake_proc(game, "retroarch", 'S', cmd, sizeof(cmd));
	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(wait_stopped(game, 1));
	snprintf(text, sizeof(text), "%d", (int)game);
	write_text(TROOT "/position-game-pid", text);
	write_text(POWER_RESUME, "S\nRPG.cue\nmain\n");
	power_off("test");
	wait_powered_off();
	CHECK(file_eq(TROOT "/order.log",
		      "pos save --profile main --wait-ms 3000 --banner S RPG.cue --boot\nrunning\noff"));
	reap(game, 0);
}

/* POWER must never cost the game's own save: what the position step skips,
 * and what it does to the screen */
static void test_power_position_safety(void)
{
	static const char cmd[] = "/usr/bin/retroarch";
	int i;

	/* a missing or unknown profile line: no save (the 2-line file of an
	 * older frontend, and a profile this does not know) */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(POWER_RESUME, "RPG\nGame.cue\n");
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(TROOT "/order.log", "off"));

	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(POWER_RESUME, "RPG\nGame.cue\nother\n");
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(TROOT "/order.log", "off"));

	/* the game is stopped by someone else (the FN menu holds it): not
	 * saved, not waited for, and the screen is not darkened for it */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	fake_proc(4343, "retroarch", 'T', cmd, sizeof(cmd));
	write_text(POWER_RESUME, "RPG\nGame.cue\nmain\n");
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(TROOT "/order.log", "off"));
	CHECK(file_eq(BACKLIGHT, "200"));

	/* ...a running one beside it is not that: it saves */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	fake_proc(4343, "retroarch", 'S', cmd, sizeof(cmd));
	write_text(POWER_RESUME, "RPG\nGame.cue\nmain\n");
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(TROOT "/order.log",
		      "pos save --profile main --wait-ms 3000 --banner RPG Game.cue --boot\noff"));

	/* the light stays on while the position is saved: x7-position says
	 * what is happening on the screen (--banner), the backlight is the
	 * user's */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(TROOT "/position-bl", "");
	write_text(POWER_RESUME, "RPG\nGame.cue\nmain\n");
	key(KEY_POWER, 1);
	wait_powered_off();
	CHECK(file_eq(TROOT "/order.log",
		      "pos save --profile main --wait-ms 3000 --banner RPG Game.cue --boot\nbl 60\noff"));
	/* the first sign the press was taken is a dim to 30 %, not black (a
	 * black screen reads as standby): the game shows until x7-position
	 * draws its bar; the picture is read from memory, the light is no
	 * part of it */
	CHECK(file_eq(BACKLIGHT, "60"));
	unlink(TROOT "/position-bl");

	/* the critical-battery power-off takes no position at all, and darkens
	 * nothing it did not have to */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(POWER_RESUME, "RPG\nGame.cue\nmain\n");
	bat_n = BAT_SAMPLES;
	for (i = 0; i < BAT_SAMPLES; i++)
		bat_samples[i] = 129;
	battery_off_level = 130;
	critical_last = uptime() - 1;
	critical_tick();
	critical_last = uptime() - 31;
	critical_tick();
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
	CHECK(file_eq(TROOT "/order.log", "off"));

	/* the whole step is bounded: run-tests.sh checks the real POSITION_WAIT
	 * (here it is 1 s) and that x7-position is told less (the --wait-ms
	 * in the order.log lines above); the hung one is killed at the bound */
}

/* the power-off that does not happen: /sbin/poweroff cannot be started, or
 * init ignores it. Either way the console stays on, so the screen the
 * POWER press made dark comes back and the next press works. */
static void test_power_off_not_done(void)
{
	/* it cannot be started (not executable): dark for the save, then lit */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(POWER_RESUME, "RPG\nGame.cue\nmain\n");
	CHECK(chmod(POWERED_OFF, 0644) == 0);
	power_off("test");
	CHECK(chmod(POWERED_OFF, 0755) == 0);
	CHECK(access(MARKER, F_OK) != 0);
	CHECK(!powering_off);
	CHECK(file_eq(BACKLIGHT, "200"));
	CHECK(file_eq(TROOT "/order.log", "pos save --profile main --wait-ms 3000 --banner RPG Game.cue --boot"));
	/* ...and the next try works */
	power_off("test");
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));

	/* init ignored it: after POWER_OFF_WATCH s the screen is back and the
	 * power-off may be asked for again */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	write_text(POWER_RESUME, "RPG\nGame.cue\nmain\n");
	power_off("test");
	wait_powered_off();
	CHECK(powering_off);
	power_off_watch(uptime() + POWER_OFF_WATCH - 0.5);	/* not yet */
	CHECK(powering_off);
	power_off_watch(uptime() + POWER_OFF_WATCH + 0.5);
	CHECK(!powering_off);
	CHECK(file_eq(BACKLIGHT, "200"));
	unlink(MARKER);
	power_off("again");
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));

	/* rcK waits for a repair of X7DATA (S90x7games): not late, and the
	 * mark that says the console goes off stays */
	{
		static const char repair[] = "/bin/sh\0/usr/sbin/x7-datarepair";

		clean_files();
		reset_state();
		lit(200);
		set_volume(0);
		power_off("test");
		wait_powered_off();
		fake_proc(4242, "sh", 'S', repair, sizeof(repair));
		power_off_watch(uptime() + POWER_OFF_WATCH + 5);
		CHECK(powering_off);
		CHECK(access(POWER_OFF_MARK, F_OK) == 0);
		/* the repair over, the time runs again */
		CHECK(unlink(PROC_DIR "/4242/cmdline") == 0);
		power_off_watch(uptime() + POWER_OFF_WATCH + 5.5);
		CHECK(powering_off);
		power_off_watch(uptime() + 2 * POWER_OFF_WATCH + 7);
		CHECK(!powering_off);

		/* a check that hangs: waited for POWER_OFF_BUSY_MAX, then
		 * the screen is back and the mark gone, as for any other */
		fake_proc(4242, "sh", 'S', repair, sizeof(repair));
		power_off("test");
		wait_powered_off();
		power_off_watch(uptime() + POWER_OFF_BUSY_MAX - 1);
		CHECK(powering_off);
		power_off_watch(uptime() + POWER_OFF_BUSY_MAX + 0.5);
		CHECK(powering_off);
		power_off_watch(uptime() + POWER_OFF_BUSY_MAX + 2);
		CHECK(!powering_off);
		CHECK(access(POWER_OFF_MARK, F_OK) != 0);
	}
}

/* The power-off that did not happen continues the game x7-position stopped
 * (its bar), and only that one: a game the FN menu holds stays held. */
static void test_power_off_undo_continues(void)
{
	static const char cmd[] = "/usr/bin/retroarch";
	pid_t game;
	char text[32];

	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	game = spawn(0, NULL);
	fake_proc(game, "retroarch", 'S', cmd, sizeof(cmd));
	snprintf(text, sizeof(text), "%d", (int)game);
	write_text(TROOT "/position-stop-pid", text);
	write_text(POWER_RESUME, "RPG\nGame.cue\nmain\n");
	CHECK(chmod(POWERED_OFF, 0644) == 0);
	power_off("test");
	CHECK(chmod(POWERED_OFF, 0755) == 0);
	CHECK(!powering_off);
	CHECK(wait_stopped(game, 0));		/* it runs again */
	CHECK(file_eq(BACKLIGHT, "200"));
	reap(game, 0);

	/* held by the FN menu: no position step, and not continued */
	clean_files();
	reset_state();
	lit(200);
	set_volume(0);
	make_emu();
	game = spawn(0, NULL);
	kill(game, SIGSTOP);
	CHECK(wait_stopped(game, 1));
	fake_proc(game, "retroarch", 'T', cmd, sizeof(cmd));
	write_text(POWER_RESUME, "RPG\nGame.cue\nmain\n");
	CHECK(chmod(POWERED_OFF, 0644) == 0);
	power_off("test");
	CHECK(chmod(POWERED_OFF, 0755) == 0);
	CHECK(!powering_off);
	usleep(100000);
	CHECK(real_state(game) == 'T');
	kill(game, SIGCONT);
	reap(game, 0);
}

/* HW-8: the volume goes through the card's control, by name, at once and
 * from the card's own level; a refused write is seen */
static void test_mixer_control(void)
{
	char buf[512];
	pid_t pid;
	static const char cmd[] = "/usr/bin/retroarch";

	clean_files();
	reset_state();
	lit(200);
	fake_vol = 77;
	CHECK(volume_read() == 77);

	/* VOL+ from the card's level (a boxed app with "settings" moved it),
	 * written before the step returns */
	set_volume(100);
	fake_vol = 200;
	volume_step(1);
	CHECK(fake_vol == 216 && volume == 216);
	CHECK(file_has(DISPLAY_STATE, "volume=85"));
	volume_step(0);
	CHECK(fake_vol == 200);
	CHECK(!read_file(TROOT "/mixer.log", buf, sizeof(buf)) &&
	      !strncmp(buf, "216 ", 4) && strstr(buf, "\n200 "));

	/* standby mutes from the card's level and puts that back */
	unlink(TROOT "/mixer.log");
	set_volume(100);
	fake_vol = 180;
	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(fake_vol == 0);
	CHECK(file_eq(STANDBY_SAVED, "volume=180"));
	standby_wake(11.0, "test");
	CHECK(fake_vol == 180);

	/* the card refuses: nothing to put back, the recovery file says so,
	 * and the wake leaves the mixer alone */
	clean_files();
	reset_state();
	lit(200);
	set_volume(128);
	pid = spawn(0, NULL);
	fake_proc(pid, "retroarch", 'S', cmd, sizeof(cmd));
	child_pid_file(pid);
	fake_fail = 1;
	CHECK(standby_enter(10.0, "test") == 0);
	CHECK(file_has(STANDBY_SAVED, "volume=-1\n"));
	CHECK(wait_stopped(pid, 1));
	fake_fail = 0;
	standby_wake(11.0, "test");
	CHECK(wait_stopped(pid, 0));
	CHECK(access(TROOT "/mixer.log", F_OK) != 0);
	CHECK(fake_vol == 128);
	reap(pid, 0);

	/* no sound card: no volume, no step */
	clean_files();
	reset_state();
	unlink(MIXER_DEV);
	CHECK(volume_read() == -1);
	volume_step(1);
	CHECK(volume == -1);
	CHECK(access(TROOT "/mixer.log", F_OK) != 0);
	write_text(MIXER_DEV, "");
}

/* ------------------------------------------- the round-2 review (G7) */

/* F Low 4: only the console's own keys set FN. A USB pad's guide button is
 * BTN_MODE too, and holding it must not turn VOL+/- into the brightness. */
static void test_fn_console_keys_only(void)
{
	struct input pad;
	struct input_event ev;

	clean_files();
	reset_state();
	lit(100);
	set_volume(128);
	memset(&pad, 0, sizeof(pad));
	pad.fd = -1;
	snprintf(pad.name, sizeof(pad.name), "USB Gamepad");
	memset(&ev, 0, sizeof(ev));
	ev.type = EV_KEY;

	ev.code = BTN_MODE;
	ev.value = 1;
	handle_event(&pad, &ev);
	CHECK(!fn_held);
	ev.code = KEY_VOLUMEUP;
	ev.value = 1;
	handle_event(&pad, &ev);
	CHECK(bl_level == 100);		/* not the brightness */
	CHECK(volume == 144);		/* the volume, as without FN */
	ev.code = BTN_MODE;
	ev.value = 0;
	handle_event(&pad, &ev);
	CHECK(!fn_held);

	/* the serializer's keys count as the console's too; a release from a
	 * device that never set it does not clear a held FN */
	memset(&pad, 0, sizeof(pad));
	pad.fd = -1;
	snprintf(pad.name, sizeof(pad.name), "serializer-keys");
	ev.code = BTN_MODE;
	ev.value = 1;
	handle_event(&pad, &ev);
	CHECK(fn_held);
	key(BTN_MODE, 0);		/* r36s-keys: the real one */
	CHECK(!fn_held);

	/* so does the device with the volume keys, whatever it is called:
	 * that is how the console's own key device is known (x7-sandbox) */
	memset(&pad, 0, sizeof(pad));
	pad.fd = -1;
	pad.vol_keys = 1;
	snprintf(pad.name, sizeof(pad.name), "r36s-keypad");
	ev.code = BTN_MODE;
	ev.value = 1;
	handle_event(&pad, &ev);
	CHECK(fn_held);
	ev.value = 0;
	handle_event(&pad, &ev);
	CHECK(!fn_held);
}

/* R2: the app pid file counts only while it is an x7-sandbox (it stays the
 * app's parent, also for a root app) or the app's own process, under
 * /share/apps (x7-sandbox writes the child's pid there when x7-launch was
 * a process group leader). This is x7-launch's app_running and S90x7games'
 * copy (x7-launch: "THE rule for reading the file"). */
static void test_app_pid_rule(void)
{
	static const char box[] = "/usr/bin/x7-sandbox\0--\0demo\0run.sh";
	static const char raw[] = "/share/apps/demo/run.sh\0";
	static const char other[] = "/bin/sh\0";
	char comm[16];

	clean_files();
	reset_state();
	fake_proc(4711, "x7-sandbox", 'S', box, sizeof(box));
	write_text(APP_PID, "4711\n");
	CHECK(app_pid_live(comm, sizeof(comm)) == 4711);
	CHECK(!strcmp(comm, "x7-sandbox"));

	fake_proc(4711, "run.sh", 'S', raw, sizeof(raw));
	CHECK(app_pid_live(comm, sizeof(comm)) == 4711);
	CHECK(!strcmp(comm, "run.sh"));

	fake_proc(4711, "sh", 'S', other, sizeof(other));
	CHECK(app_pid_live(comm, sizeof(comm)) == 0);

	write_text(APP_PID, "nonsense\n");
	CHECK(app_pid_live(comm, sizeof(comm)) == 0);
	write_text(APP_PID, "1\n");
	CHECK(app_pid_live(comm, sizeof(comm)) == 0);
	if (system("rm -rf '" PROC_DIR "'"))
		printf("could not clear the fake proc\n");
}

/* A Low 3: the brightness and the timers go through a temporary file and a
 * rename, never in place: a power cut can not leave them empty or half
 * written. The inode changing says the file was replaced whole. */
static void test_save_atomic(void)
{
	struct stat a, b;

	clean_files();
	reset_state();
	bl_level = 100;
	bl_save();
	CHECK(stat(BL_SAVED, &a) == 0);
	CHECK(file_eq(BL_SAVED, "100"));
	CHECK(access(BL_SAVED_TMP, F_OK) != 0);
	bl_level = 120;
	bl_save();
	CHECK(stat(BL_SAVED, &b) == 0);
	CHECK(a.st_ino != b.st_ino);
	CHECK(file_eq(BL_SAVED, "120"));
	CHECK(access(BL_SAVED_TMP, F_OK) != 0);

	dim_after = 60;
	off_after = 0;
	display_save();
	CHECK(stat(DISPLAY_SAVED, &a) == 0);
	dim_after = 90;
	display_save();
	CHECK(stat(DISPLAY_SAVED, &b) == 0);
	CHECK(a.st_ino != b.st_ino);
	CHECK(file_eq(DISPLAY_SAVED, "dim_after_s=90\noff_after_s=0\n"
		      "off_after_standby_s=7200\nuse_standby=0\nlow_warn_pct=15"));
	CHECK(access(DISPLAY_SAVED_TMP, F_OK) != 0);
}

/* F Low 3: a power-off that could not start is said so and can be tried
 * again; powering_off must not stay set with nothing happening */
static void test_poweroff_exec_fails(void)
{
	clean_files();
	reset_state();
	/* the path is no program any more: execv says EACCES */
	CHECK(rename(POWERED_OFF, POWERED_OFF ".away") == 0);
	CHECK(mkdir(POWERED_OFF, 0755) == 0);
	power_off("test");
	CHECK(!powering_off);
	CHECK(access(MARKER, F_OK) != 0);
	/* put the script back, whatever the checks above said */
	rmdir(POWERED_OFF);
	rename(POWERED_OFF ".away", POWERED_OFF);

	/* and the next try still works */
	power_off("test");
	CHECK(powering_off);
	wait_powered_off();
	CHECK(file_eq(MARKER, "off"));
}

/* R4 L2: any argument other than the two forms prints usage and exits 2;
 * an unknown one used to start a second monitor */
static void test_bad_args(void)
{
	static const char *const bad[][4] = {
		{ "x7-hwmon", "--battery-percent", NULL },	/* its level missing */
		{ "x7-hwmon", "--bogus", NULL },
		{ "x7-hwmon", "--status", "extra" },		/* not the one argument */
		{ "x7-hwmon", "", NULL },
	};
	static const char *const good[] = { "x7-hwmon", "--battery-percent", "150" };
	size_t i;

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		char *argv[4];
		pid_t pid;
		int status = 0, st, n = 0;

		while (bad[i][n]) {
			argv[n] = (char *)bad[i][n];
			n++;
		}
		argv[n] = NULL;
		pid = fork();
		if (pid == 0) {
			int null = open("/dev/null", O_WRONLY);

			if (null >= 0) {
				dup2(null, 1);
				dup2(null, 2);
			}
			_exit(hwmon_main(n, argv));
		}
		if (!WAIT_UNTIL(waitpid(pid, &status, WNOHANG) == pid)) {
			printf("FAIL line %d: \"%s\" started the monitor\n",
			       __LINE__, bad[i][1]);
			fails++;
			kill(pid, SIGKILL);
			waitpid(pid, &status, 0);
			continue;
		}
		st = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
		if (st != 2) {
			printf("FAIL line %d: \"%s\" exited %d, not 2\n",
			       __LINE__, bad[i][1], st);
			fails++;
		}
	}

	/* the known form is still accepted */
	{
		char *argv[4] = { (char *)good[0], (char *)good[1], (char *)good[2], NULL };
		pid_t pid = fork();
		int status = 0;

		if (pid == 0) {
			int null = open("/dev/null", O_WRONLY);

			if (null >= 0) {
				dup2(null, 1);
				dup2(null, 2);
			}
			_exit(hwmon_main(3, argv));
		}
		CHECK(WAIT_UNTIL(waitpid(pid, &status, WNOHANG) == pid));
		CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
	}
}

/* one bad line of a saved file costs only itself: a line too long to hold,
 * or one without '=', is skipped and the next one still counts */
static void test_saved_bad_lines(void)
{
	char text[512];
	size_t i;

	clean_files();
	reset_state();
	/* a long line that starts like the key, then the real one */
	memcpy(text, "dim_after_s=", 12);
	for (i = 12; i < 400; i++)
		text[i] = '7';
	text[400] = '\n';
	snprintf(text + 401, sizeof(text) - 401, "junk\nno key here\ndim_after_s=120\n");
	write_text(DISPLAY_SAVED, text);
	display_load();
	CHECK(dim_after == 120);

	/* the same for the battery file: the count survives a damaged line */
	clean_files();
	reset_state();
	memcpy(text, "cycles_pct10=", 13);
	for (i = 13; i < 400; i++)
		text[i] = '9';
	text[400] = '\n';
	snprintf(text + 401, sizeof(text) - 401, "cycles_pct10=250\n");
	write_text(BATTERY_SAVED, text);
	battery_load();
	CHECK(cycle_pct10 == 250);
}

/* the boot page's battery line: "x7-hwmon --battery-percent LEVEL" gives
 * what the running monitor shows for 16 readings of that level */
static void test_battery_percent_cli(void)
{
	int l, i, out, fd[2], saved;
	char buf[16];
	ssize_t n;

	for (l = 0; l <= 260; l++) {
		bat_n = BAT_SAMPLES;
		for (i = 0; i < BAT_SAMPLES; i++)
			bat_samples[i] = l;
		CHECK(pct_shown(level_pct10(l * 10L)) == pct_shown(battery_pct10()));
	}
	CHECK(pct_shown(level_pct10(1280)) == 0 && pct_shown(level_pct10(1750)) == 100);
	CHECK(pct_shown(level_pct10(1500)) == 47);	/* 46.8 rounded */
	/* what the command prints, and what it refuses */
	fflush(stdout);
	saved = dup(1);
	if (pipe(fd) == 0) {
		dup2(fd[1], 1);
		out = battery_percent_cli("150");
		fflush(stdout);
		dup2(saved, 1);
		close(fd[1]);
		n = read(fd[0], buf, sizeof(buf) - 1);
		close(fd[0]);
		buf[n > 0 ? n : 0] = 0;
		CHECK(out == 0 && !strcmp(buf, "47\n"));
	}
	close(saved);
	CHECK(battery_percent_cli("") == 2 && battery_percent_cli("-1") == 2 &&
	      battery_percent_cli("1001") == 2 && battery_percent_cli("15x") == 2 &&
	      battery_percent_cli(" 15") == 2 && battery_percent_cli("+15") == 2);
	bat_n = 0;
}

/* A scripted PIN entry leaves no trace in the event log: the wheel moves
 * one digit per press, so a line per D-pad, A or START press (or one that
 * only says "a button") would spell the PIN in a bug report. FN, the volume
 * keys and POWER stay, for diagnosis. */
static void test_pin_presses_unlogged(void)
{
	static const unsigned int pin[] = {
		BTN_DPAD_UP, BTN_DPAD_UP, BTN_DPAD_UP, BTN_EAST,
		BTN_DPAD_DOWN, BTN_DPAD_RIGHT, BTN_DPAD_UP, BTN_DPAD_LEFT,
		BTN_DPAD_RIGHT, BTN_DPAD_UP, BTN_DPAD_UP, BTN_EAST,
		BTN_SOUTH, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_TL2,
		BTN_TR2, BTN_SELECT, BTN_START, KEY_1, KEY_ENTER
	};
	char line[256];
	unsigned int i;
	int lines = 0;
	FILE *f;

	clean_files();
	reset_state();
	unlink(TROOT "/events.log");
	event_log = fopen(TROOT "/events.log", "a+e");
	CHECK(event_log != NULL);
	for (i = 0; i < sizeof(pin) / sizeof(pin[0]); i++) {
		key(pin[i], 1);
		key(pin[i], 2);
		key(pin[i], 0);
	}
	CHECK(event_log && ftell(event_log) == 0);
	key(BTN_MODE, 1);
	key(BTN_MODE, 0);
	CHECK(file_has(TROOT "/events.log", "FN pressed"));
	CHECK(file_has(TROOT "/events.log", "FN released"));
	f = fopen(TROOT "/events.log", "re");
	while (f && fgets(line, sizeof(line), f))
		lines++;
	if (f)
		fclose(f);
	CHECK(lines == 2);
	if (event_log)
		fclose(event_log);
	event_log = NULL;
	unlink(TROOT "/events.log");
}

/* how many lines of the event log hold <text>; the log is emptied */
static int event_lines(const char *text)
{
	char line[256];
	int n = 0;

	fflush(event_log);
	rewind(event_log);
	while (fgets(line, sizeof(line), event_log))
		n += strstr(line, text) != NULL;
	CHECK(ftruncate(fileno(event_log), 0) == 0);
	return n;
}

/* the start took what the frontend writes with its first picture, not what
 * this program needed for its own */
static void test_menu_line(void)
{
	FILE *f;

	unlink(MENU_UP);
	unlink(TROOT "/events.log");
	event_log = fopen(TROOT "/events.log", "a+e");
	CHECK(event_log != NULL);
	if (!event_log)
		return;
	menu_due = 0;
	status_lines(1);
	CHECK(menu_due == 1);
	CHECK(event_lines("Started in") == 0);
	menu_tick(2.0);
	menu_tick(59.9);
	CHECK(event_lines("") == 0);
	f = fopen(MENU_UP, "we");
	if (f) {
		fputs("3.21\n", f);
		fclose(f);
	}
	menu_tick(4.0);
	menu_tick(5.0);		/* once */
	CHECK(event_lines("Started in 3.2 s") == 1);
	/* a file that says nothing (yet) is looked at again */
	menu_due = 1;
	f = fopen(MENU_UP, "we");
	if (f)
		fclose(f);
	menu_tick(4.0);
	CHECK(menu_due == 1);
	/* no menu within a minute is said, once */
	unlink(MENU_UP);
	menu_tick(60.0);
	menu_tick(61.0);
	CHECK(event_lines("did not come up") == 1);
	/* started again by init: that is no start of the console */
	status_lines(2);
	CHECK(menu_due == 0);
	fclose(event_log);
	event_log = NULL;
	unlink(TROOT "/events.log");
}

/* the start volume is volume_percent in x7game.cfg, and is there before the
 * first line about it and the first display state */
static void test_volume_start(void)
{
	static const struct { const char *conf; int level; } t[] = {
		{ "volume_percent=25\n", 63 },
		{ "volume_percent=25\nvolume_percent=40\n", 102 },	/* the last one wins */
		{ "volume_percent=0\n", 0 },
		{ "volume_percent=100\n", 255 },
		{ "volume_percent=101\n", 255 },
		{ "", 63 },
		{ "volume_percent=\n", 63 },
		{ "volume_percent=-5\n", 63 },
		{ "volume_percent=loud\n", 63 },
		{ "volume_percent=30%\n", 63 },
		{ "volume_percent=99999999999999999999999\n", 63 },
	};
	size_t i;

	clean_files();
	reset_state();
	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
		write_text(CONF, t[i].conf);
		set_volume(77);
		volume_start();
		if (fake_vol != t[i].level) {
			printf("FAIL line %d: \"%s\" gives %d\n", __LINE__, t[i].conf, fake_vol);
			fails++;
		}
	}
	/* a card that refuses is no reason to stop */
	write_text(CONF, "volume_percent=40\n");
	set_volume(77);
	fake_fail = 1;
	volume_start();
	fake_fail = 0;
	CHECK(fake_vol == 77);
	write_text(CONF, "");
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
	test_pin_presses_unlogged();
	test_dim_warning();
	test_dim_before_sleep_stall();
	test_dim_restore_sleep();
	test_charger_blocks();
	test_usb_transfer_blocks();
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
	test_battery_start();
	test_battery_hysteresis_steady();
	test_battery_hysteresis_drain();
	test_battery_hysteresis_charge();
	test_battery_hysteresis_reseed();
	test_battery_low_seed_correction();
	test_battery_flat_no_estimate();
	test_battery_slow_drain();
	test_battery_dc_feeds_weak();
	test_battery_dc_feeds_idle();
	test_battery_dc_feeds_feeds();
	test_battery_dc_feeds_window();
	test_battery_dc_feeds_top();
	test_battery_dc_feeds_full_sample();
	test_battery_dc_feeds_outage();
	test_battery_dc_feeds_off_time();
	test_battery_dc_feeds_warn();
	test_battery_dc_feeds_log();
	test_overlay_state();
	test_overlay_display_volume();
	test_overlay_fifo();
	test_overlay_fifo_full();
	test_overlay_fn_held();
	test_standby_enter_wake();
	test_standby_held_repeat();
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
	test_log_sampling();
	test_log_window();
	test_log_restart();
	test_acct_shares();
	test_acct_window();
	test_battlog_persist();
	test_foreground();
	test_low_warning();
	test_low_warn_setting();
	test_battlog_overflow();
	test_foreground_more();
	test_warn_stale_pill();
	test_stop_flush();
	test_start_brightness();
	test_auto_off_busy();
	test_grab_held_key();
	test_cutoff_on_charger();
	test_power_stall();
	test_app_request();
	test_dim_low_level();
	test_battery_off_level_cap();
	test_stop_wakes_poll();
	test_stop_order();
	test_power_off_no_save();
	test_power_position();
	test_power_position_safety();
	test_power_off_not_done();
	test_power_off_undo_continues();
	test_mixer_control();
	test_volume_start();
	test_fn_console_keys_only();
	test_app_pid_rule();
	test_save_atomic();
	test_poweroff_exec_fails();
	test_bad_args();
	test_saved_bad_lines();
	test_battery_percent_cli();
	test_menu_line();

	if (fails) {
		printf("FAILED: %d check(s)\n", fails);
		return 1;
	}
	printf("all checks passed\n");
	return 0;
}
