// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon.h - what the parts of x7-hwmon (x7-hwmon.c and hwmon-*.c, one
 * program) share: the paths and limits, the types, and the variables and
 * functions of one part that another uses.
 */
#ifndef X7_HWMON_H
#define X7_HWMON_H

#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <sound/asound.h>

#include "x7emu.h"

#define MAX_INPUTS	16
#define EVENT_LOG	"/run/x7-events.log"
#define EVENT_LOG_MAX	(256 * 1024)	/* cut the log when it passes this... */
#define EVENT_LOG_KEEP	(64 * 1024)	/* ...to its newest 64 KiB */
#define CONF		"/run/x7game.conf"

/* battery: stock-scale ADC level (241 * raw / reference), measured by NZEUS
 * Deck: about 128 = empty (the console died at 128-129), 175 = full */
#define LEVEL_EMPTY	128
#define LEVEL_FULL	175
#define BAT_SAMPLES	16
#define BATTERY_OFF_DEFAULT	130	/* battery_off_level without a valid setting */
#define BATTERY_OFF_MAX		(LEVEL_EMPTY + 15)	/* higher is taken as this */

/* the kernel battery and charger, and the files this program keeps for the
 * frontend and across a restart */
#define BATTERY_CAPACITY	"/sys/class/power_supply/battery/capacity"
#define BATTERY_STATUS		"/sys/class/power_supply/battery/status"
#define BATTERY_STATE		"/run/x7-battery.state"
#define BATTERY_STATE_TMP	"/run/x7-battery.state.tmp"
#define BATTERY_SAVED		"/boot/x7game/battery"
#define BATTERY_SAVED_TMP	"/boot/x7game/battery.tmp"

#define BAT_RATE_SAMPLE		10	/* one reading kept every 10 s */
#define BAT_RATE_WINDOW		1800	/* estimate over the last 30 min... */
#define BAT_RATE_MIN_SPAN	600	/* ...but only once there are 10 min */
#define BAT_RATE_MAX		192	/* 32 min of samples at 10 s */
#define BAT_RATE_EPS		1.0	/* pct10 per minute: a flat pack's noise stays -1 */
#define BAT_EST_MAX		1440	/* never show an estimate beyond a day */
#define BAT_STATE_MIN		10	/* shortest gap between two state writes */
#define BAT_SAVE_DELAY		3	/* wait this long before writing the SD card */
#define BAT_SAVE_MIN		600	/* at most one scheduled SD write per 10 min */
#define BAT_FULL_DROP		950	/* below 95 % a new full charge may be counted */
#define BAT_FULL_OFF_MIN	600	/* ...or after this long off the charger */
#define BAT_CYCLE_FULL		1000	/* pct10 of charge in one full discharge */
#define BAT_CYCLES_MAX		100000000L
#define BAT_HYST_STEP		20	/* s between two 1 % steps of the published charge */
#define WALL_MIN		1735689600LL	/* 2025-01-01 UTC: a clock that was set */

/* the volume/brightness overlay the frontend and the emulators show */
#define OVERLAY_STATE		"/run/x7-overlay.state"
#define OVERLAY_STATE_TMP	"/run/x7-overlay.state.tmp"
#define EMU_INFO		X7EMU_INFO	/* exists while a game runs */
#define EMU_CMD			X7EMU_CMD	/* FIFO x7-launch made */
#define OVERLAY_LINE_MAX	32	/* one X7_OSD line, well under PIPE_BUF */

/* POWER with "power_resume" on: the frontend left the game's folder and
 * entry here while the game runs, so it can be saved and come back */
#define POWER_RESUME		"/run/x7-power-resume"
#define POSITION_BIN		"/usr/libexec/x7-position"
/* the console is switching off. The games end before the frontend's own
 * SIGTERM, so this is how it tells that from a game that just ended, and
 * that a load sent now would be lost */
#define POWER_OFF_MARK		"/run/x7-power-off"
/* The whole position step is bounded well under the 7 s after which the
 * hardware cuts the power by itself: x7-position is told to give up after
 * POSITION_WAIT_MS, and is killed at POSITION_WAIT s whatever it does. The
 * game's own save (its SIGTERM flush, after this) must still fit in what is
 * left, so a slow or stuck position costs the player the position and
 * nothing else. */
#define POSITION_WAIT		4	/* s: the kill */
#define POSITION_WAIT_MS	"3000"	/* x7-position's own wait for the state */
/* A power-off that is still "under way" this long after it was started was
 * ignored (init did not stop the system): the screen comes back and the
 * next try may start, so the console never stays on and dark */
#define POWER_OFF_WATCH		30	/* s */
/* ... which does not run while the card is being written (rcK waits for a
 * repair): but not for longer than this, a hung check would take POWER and
 * the low-battery cutoff with it */
#define POWER_OFF_BUSY_MAX	240	/* s */

/* standby: what it pauses and how it puts things back */
#define PROC_DIR		"/proc"
#define APP_PID			"/run/x7-app.pid"	/* x7-launch: a user app runs */
#define STANDBY_SAVED		"/run/x7-standby.paused"
#define STANDBY_SAVED_TMP	"/run/x7-standby.paused.tmp"
/* x7-usb-transfer's guard: X7DATA is on the computer as a USB drive
 * ("Transfer files"). A copy gives no input for as long as it takes:
 * Auto-sleep must not end it, as on the charger */
#define USB_TRANSFER		"/run/x7-usb-transfer"

/* the sound card's volume (kernel patch 0008): 0..255, and at 0 the driver
 * switches the speaker amp off (patch 0014) */
#define MIXER_DEV		"/dev/snd/controlC0"
#define MIXER_CTL		"Master Playback Volume"
#define VOLUME_DEFAULT		25	/* the start volume in %, without a valid setting */

enum cat { C_SYS, C_BTN, C_AUDIO, C_POWER, C_USB, C_CARDS };

struct input {
	int fd;
	char node[32];
	char name[96];
	/* the last value of the sticks and hats, the axis range and its rest
	 * value read once from the device, so a resting stick or trigger does
	 * not reset idle */
	int abs_seen[8];
	int abs_last[8];
	int abs_rest[8];
	int abs_min[8];
	int abs_max[8];
	int grabbed;		/* we hold it (standby) */
	int grab_wait;		/* standby wants it, a key on it is still down */
	int vol_keys;		/* it has VOL+/VOL-: the console's own key device */
};

/* One key=value line of a config file, for for_each_key(): key without its
 * '=', value after it, both NUL-terminated in place. */
typedef void (*key_line_fn)(const char *key, char *value, void *arg);

/* the key bitmap of EVIOCGKEY()/EVIOCGBIT(EV_KEY) */
#define KEY_LONGS ((KEY_MAX + 1 + 8 * sizeof(long) - 1) / (8 * sizeof(long)))

/* what the overlay is showing; the kind is only used for the state file and
 * the emulator line, the level is already a percent */
enum overlay_kind { OV_VOLUME, OV_BRIGHTNESS };

#define BACKLIGHT	"/sys/class/backlight/r36s-pwm/brightness"
#define BL_MIN		10	/* FN+VOL never goes darker than this (0 = dark) */
#define BL_MAX		255
#define STANDBY_RETRY	10	/* automatic standby refused: look again after this */
#define POWER_HOLD	1.5	/* POWER held this long turns the console off */

/* hwmon-util.c */
extern FILE *event_log;
extern int use_color;
extern int to_stdout;
double uptime(void);
void say(enum cat c, const char *fmt, ...);
int read_file(const char *path, char *buf, size_t len);
long read_long(const char *path, long fallback);
void find_path(const char *pattern, char *out, size_t len);
int for_each_key(const char *path, key_line_fn cb, void *arg);
int conf_get(const char *key, char *out, size_t len);
int write_atomic(const char *path, const char *tmp,
			void (*text)(FILE *f, const void *arg), const void *arg);
pid_t run_detached(char *const argv[]);
void format_size(unsigned long long bytes, char *out, size_t len);
int parse_num(const char *s, long *out);
int parse_ll(const char *s, long long *out);
char *value_of(char *line, const char *key);

/* hwmon-input.c */
extern struct input inputs[MAX_INPUTS];
extern int ninputs;
extern double power_down_at;
void scan_inputs(void);
void drop_input(int i);
void power_tick(double now);
void handle_event(struct input *in, const struct input_event *ev);

/* hwmon-audio.c */
extern int volume;
extern char audio_sysfs[256];
int volume_read(void);
int mixer_set(int v);
int volume_percent(void);
void volume_start(void);
void volume_step(int up);
void report_headphones(int in, int initial);
int headphones_now(void);

/* hwmon-light.c */
extern int bl_level;
extern int bl_now;
extern int bl_ready;
extern int dimmed;
extern double dimmed_at;
extern double bl_save_at;
extern double disp_save_at;
extern double idle_since;
extern int off_after_standby;
extern int use_standby;
extern int low_warn_pct;
void bl_write(int v);
void bl_save(void);
int bl_percent(int v);
void display_save(void);
void display_state_write(void);
void display_load(void);
void brightness_step(int up);
void activity(void);
void backlight_tick(double now);

/* hwmon-osd.c */
extern unsigned long warn_seq;
extern int warn_armed;
int brightness_percent(int level);
int emu_running(void);
void overlay_flush(void);
void overlay_publish(enum overlay_kind kind, int percent);
void overlay_load(void);
void warn_flush(void);
void warn_check(int pct, int seeded, int charger);
void warn_load(void);

/* hwmon-power.c */
extern int powering_off;
void power_off_with(const char *why, int save);
void power_off_watch(double now);
void power_off(const char *why);

/* hwmon-standby.c */
extern int standby;
extern double standby_retry_at;
extern int grabbed;
int proc_comm(pid_t pid, char *out, size_t len);
char proc_state(pid_t pid);
const char *standby_busy(void);
int auto_off_held(double now);
int input_key_down(struct input *in, int code);
void input_grab_one(struct input *in, int on);
void inputs_grab(int on);
void input_grab_new(struct input *in);
pid_t app_pid_live(char *comm, size_t len);
void standby_resume(void);
void standby_recover(void);
int standby_enter(double now, const char *why);
void standby_wake(double now, const char *why);
void standby_exit(void);
int standby_tick(double now);

/* hwmon-battery.c */
extern int dc_online;
extern int dc_feeds;
extern char stock_levels[256];
extern int bat_n;
int battery_pct10(void);
int battery_percent_cli(const char *arg);
const char *battery_status(void);
void battery_tick(int initial);
void dc_tick(int initial);
void dc_feeds_tick(double now);
void read_battery_off_level(void);
void critical_tick(void);

/* hwmon-batstate.c */
long long wall_now(void);
void battery_load(void);
void battery_save(double now, int force);
void battery_state_tick(double now);

/* hwmon-battlog.c */
void battlog_start(double now);
void battlog_save(double now);
void battlog_tick(double now, int pct, int seeded, int charging, int charger);
void fg_tick(double now);

/* hwmon-ports.c */
void otg_tick(int initial);
void cards_tick(int initial);

/* x7-hwmon.c */
extern volatile sig_atomic_t stopping;

#endif
