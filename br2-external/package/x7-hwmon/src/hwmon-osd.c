// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-osd - what is shown over the picture: the volume, brightness and
 * low-battery pills. The only part that writes to the emulator's FIFO.
 */
#include "hwmon.h"

/* --------------------------------------- volume/brightness overlay */

/*
 * On every VOL+/- and FN+VOL+/- step we publish what changed for the pill
 * the frontend and the emulators draw. /run/x7-overlay.state (temporary file
 * and rename) holds
 *   seq=<n>              counts up with every step
 *   kind=volume|brightness
 *   percent=<0..100>
 * Rolling the volume also updates volume= in /run/x7-display.state; the
 * Display page shows its own slider, so a brightness request does not make
 * an overlay event.
 *
 * While a game runs (/run/x7-emu.info exists) one line goes to the emulator's
 * stdin FIFO /run/x7-emu.cmd, which x7-launch made and the emulator opened:
 *   X7_OSD <volume|brightness> <percent>
 * The FIFO is opened O_NONBLOCK and never created here: a missing FIFO or a
 * stopped emulator must never hold up a key, POWER included. If the pipe is
 * full the line stays pending, coalesced with newer steps, and is retried on
 * the next 0.5 s tick, so the last value arrives without blocking.
 */
static const char *const overlay_name[] = { "volume", "brightness" };
static unsigned long overlay_seq;
static int overlay_pending;
static enum overlay_kind overlay_kind;
static int overlay_percent;

/* the same mapping as the frontend's Display page: 0..100 over 10..255 */
int brightness_percent(int level)
{
	int p = ((level - BL_MIN) * 100 + (BL_MAX - BL_MIN) / 2) /
		(BL_MAX - BL_MIN);

	return p < 0 ? 0 : p > 100 ? 100 : p;
}

static void overlay_state_text(FILE *f, const void *arg)
{
	(void)arg;
	fprintf(f, "seq=%lu\nkind=%s\npercent=%d\n",
		overlay_seq, overlay_name[overlay_kind], overlay_percent);
}

static void overlay_state_write(void)
{
	write_atomic(OVERLAY_STATE, OVERLAY_STATE_TMP, overlay_state_text, NULL);
}

int emu_running(void)
{
	return access(EMU_INFO, F_OK) == 0;
}

/* One line to the running emulator: 0 = sent or nobody to send it to (no
 * game, no FIFO, a broken pipe: it is dropped), 1 = the pipe is full, try
 * again on the next tick. Never blocks. */
static int emu_cmd_send(const char *line)
{
	struct stat st;
	int fd, n, len = (int)strlen(line);

	if (!emu_running())
		return 0;	/* nothing to show it */
	/* no O_CREAT: without a FIFO there is no emulator to talk to;
	 * O_NOFOLLOW + the S_ISFIFO check keep a planted file or link from
	 * being written */
	fd = open(EMU_CMD, O_WRONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return 0;
	if (fstat(fd, &st) || !S_ISFIFO(st.st_mode)) {
		close(fd);
		return 0;
	}
	n = write(fd, line, len);
	close(fd);
	return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
}

void overlay_flush(void)
{
	char line[OVERLAY_LINE_MAX];

	if (!overlay_pending)
		return;
	snprintf(line, sizeof(line), "X7_OSD %s %d\n",
		 overlay_name[overlay_kind], overlay_percent);
	/* full pipe: kept (a newer step replaces it) and retried next tick */
	overlay_pending = emu_cmd_send(line);
}

void overlay_publish(enum overlay_kind kind, int percent)
{
	overlay_kind = kind;
	overlay_percent = percent;
	overlay_seq++;
	overlay_state_write();
	overlay_pending = 1;
	overlay_flush();
}

/* the last sequence number survives a restart of this program that leaves
 * /run alone, so the frontend never sees the count go backwards */
static void overlay_state_take(const char *key, char *value, void *arg)
{
	long n;

	(void)arg;
	if (!strcmp(key, "seq") && !parse_num(value, &n) && n >= 0)
		overlay_seq = (unsigned long)n;
}

void overlay_load(void)
{
	for_each_key(OVERLAY_STATE, overlay_state_take, NULL);
}

/* The low-battery warning: once per discharge, when the published charge
 * reaches low_warn_pct on battery. warn_seq in the state file counts up
 * (the frontend turns a new value into a toast) and a running game gets
 *   X7_OSD battery <percent>
 * on its command FIFO, like the volume pill. It is armed again when the
 * charger is plugged in or the charge is back above the level + 5 %.
 * warn_armed sits in the state file too, so a monitor started again in
 * the same discharge does not warn a second time. */
unsigned long warn_seq;
int warn_armed = 1;
static int warn_pending;	/* the FIFO was full: send on the next tick */
static int warn_percent;

void warn_flush(void)
{
	char line[OVERLAY_LINE_MAX];

	if (!warn_pending)
		return;
	snprintf(line, sizeof(line), "X7_OSD battery %d\n", warn_percent);
	warn_pending = emu_cmd_send(line);
}

void warn_check(int pct, int seeded, int charger)
{
	if (charger || (pct >= 0 && pct > low_warn_pct + 5)) {
		warn_armed = 1;
		/* a pill the FIFO refused is old news now: it must not
		 * reach a game after the charger came */
		warn_pending = 0;
		return;
	}
	/* before the 16-sample average is in, the shown value is one raw
	 * reading: too noisy to warn on */
	if (!warn_armed || !low_warn_pct || !seeded || pct < 0 || pct > low_warn_pct)
		return;
	warn_armed = 0;
	warn_seq++;
	warn_percent = pct;
	warn_pending = 1;
	warn_flush();
	say(C_POWER, "Battery low: %d%% (the warning is set at %d%%)", pct, low_warn_pct);
}

/* the count and the arming go on after a restart that leaves /run alone,
 * so the frontend never sees the count go back (and toast again), and a
 * warning already given in this discharge is not given twice */
static void warn_state_take(const char *key, char *value, void *arg)
{
	long n;

	(void)arg;
	if (!strcmp(key, "warn_seq")) {
		if (!parse_num(value, &n) && n >= 0)
			warn_seq = (unsigned long)n;
	} else if (!strcmp(key, "warn_armed")) {
		if (!parse_num(value, &n) && (n == 0 || n == 1))
			warn_armed = (int)n;
	}
}

void warn_load(void)
{
	for_each_key(BATTERY_STATE, warn_state_take, NULL);
}
