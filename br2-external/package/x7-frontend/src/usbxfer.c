// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * usbxfer - "Use USB to", see usbxfer.h.
 *
 * The states (ux):
 *   UX_IDLE    nothing of it is up
 *   UX_ASK     the "Use USB to" dialog over Home
 *   UX_ON      the transfer screen: the computer has X7DATA
 *   UX_STOP    ... with the question "Stop Transfer files?" over it
 *   UX_LAUNCH  ... with the question a game or an app asked for
 *
 * Every call of x7-usb-transfer is waited for here, in the frame: the
 * transfer screen is still, so a status taken twice a second costs no
 * motion, and start and stop (a sync, an unmount) show a line first.
 */
/* rtl: mirrored */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "apps.h"
#include "bugrep.h"
#include "devopts.h"
#include "dialog.h"
#include "fb.h"
#include "frame.h"
#include "games.h"
#include "gfx.h"
#include "ginfo.h"
#include "i18n.h"
#include "input.h"
#include "launch.h"
#include "main.h"
#include "nav.h"
#include "security.h"
#include "storage.h"
#include "switcher.h"
#include "sysconf.h"
#include "syspage.h"
#include "thumb.h"
#include "ui.h"
#include "usbxfer.h"
#include "views.h"

#define XFER		"/usr/sbin/x7-usb-transfer"
#define XFER_CHECK	"/run/x7-usb-transfer.check"
#define UDC_STATE	"/sys/class/udc/*/state"
#define USB_CHARGE	"/run/x7-usb-charge"
#define STARTED		"/run/x7-usb-started"
#define CABLE_MS	250	/* the cable is looked at four times a second
				   (one read of a sysfs file): the computer's
				   "default" and "addressed" while it sets
				   the console up last well under a second */
#define STATUS_MS	500	/* the computer's hold on X7DATA, twice */
#define GAP_MS		4000	/* no frame for this long: a game ran or the
				   console slept, so a plug-in is not "seen" */
#define QUIET_MS	15000	/* the gadget changes with every command here,
				   and the computer sets it up again: its
				   state flaps, and that is no plug-in */
#define UNPLUG_MS	3000	/* "not attached" for this long ends a
				   transfer or Charge only (the gadget's own
				   change holds it unbound for 1.5 s) */
#define SLOW_MS		60000	/* start and stop sync and unmount a card */
#define QUICK_MS	5000
#define STOP_RETRY_MAX	3	/* do_stop(): retries while stop says ejected */
#define STOP_RETRY_MS	4500	/* between those tries */
#define REMOUNT_MS	15000	/* idle retry while a guard says ejected */

enum { UX_IDLE, UX_ASK, UX_ON, UX_STOP, UX_LAUNCH };
static int ux;
static int stop_tries;		/* do_stop()'s ejected retries used */
static int remount_pending;	/* guard kept, idle: retry stop-final */
static long long remount_at;	/* next idle retry */

/* the udc's states (otg_now() of x7-hwmon reads the same file) */
enum { CB_NONE = -1, CB_OUT, CB_MID, CB_UP, CB_SUSP };
static int cable = CB_NONE;
static long long cable_at;	/* when the cable was last looked at */
static long long out_since;	/* since when it says "not attached" (a
				   transfer's own clock: cleared when the
				   stop is begun) */
static long long susp_since;	/* since when the port says "suspended" (only
				   for the log: a suspend is not an unplug and
				   never a new connection on this board, which has
				   no USB VBUS sense - /sys/class/power_supply
				   holds the battery and the DC charger's ADC only) */
static long long out_run_since;	/* since when it says "not attached" without a
				   break: "unplugged" waits UNPLUG_MS */
static int out_ran;		/* "unplugged" ran for this time out */
static int conn_acted;		/* the setting/dialog/transfer already handled
				   this connection: a re-enumeration without a
				   real unplug is the same connection. Cleared
				   by "not attached" for UNPLUG_MS and by a
				   bus reset ("suspended" -> setting up) */
static int startup_plug;	/* a cable already configured at usbx_init: decide
				   once the screen state and settings are known */
static int startup_first;	/* this is the first frontend start since boot
				   (no STARTED marker yet) */
static long long quiet_until;
static char cable_raw[64];	/* the udc's own word, for the log */
static char cable_last_raw[64];
static int pc_has;		/* X7DATA is (about to be) the computer's: the
				   log lines wait */
static long long status_at;
static int was_child;
/* a connection seen while a panel, dialog, lock or transition was up:
 * it asks or applies its setting once the screen is free and the cable
 * is still configured */
static int plug_pending;
static long long plug_at;	/* when it was seen (for the log) */
static int xfer_up;		/* the transfer screen shows the attached
				   message (else it waits for a computer) */
static int xfer_seen_up;	/* this transfer has seen the cable configured:
				   only then does "not attached" stop it (a
				   manual start with no computer waits) */

/* x7-usb-transfer status */
enum { XS_UNKNOWN = -1, XS_OFF, XS_ON, XS_EJECTED, XS_BUSY };
static int xfer_last = -2;	/* the last status seen (xfer_status) */

/* the dialog's rows, in this order */
enum { ASK_FILES, ASK_DEBUG, ASK_CHARGE };

static struct dlg d_ask, d_xfer, d_conf;
static int ask_kind[3];
static char xfer_msg[400];
static void (*held)(void);	/* the launch the question is about */

/* ------------------------------------------------------------- the log */

/* The cable's and the transfer's lines go to the switcher log (launch.c's
 * fe_log, which the bug report carries) at the default log level: what the
 * udc said and when, why a connection did not open the dialog, what
 * x7-usb-transfer answered. Bounded: a line per change, never per look,
 * and CABLE_LOG_MAX of the cable's per run. While the computer has X7DATA
 * the card is not ours to write: the lines wait (LOGQ of them) until it is
 * back, and they also wait while X7DATA is not mounted or a write failed,
 * written oldest first before any newer line. A failed write backs off for
 * a second before trying again; lines past LOGQ are dropped and counted,
 * and "N log lines dropped" is written once the queue is empty. */
#define LOGQ		12
#define LOG_BACKOFF_MS	1000
#define CABLE_LOG_MAX	400
static char logq[LOGQ][300];
static int logq_n, logq_drop;
static long long logq_retry;	/* next flush try after a failed write */
static int cable_lines;

static int log_held(void)
{
	return pc_has || ux >= UX_ON;
}

/* X7DATA (/share) is mounted: its device is not the root's. Without it the
 * log path is the root file system's empty mountpoint, not the card's. */
static int share_mounted(void)
{
	char sh[600], root[600];
	struct stat a, b;

	path_of(sh, sizeof(sh), "/share");
	path_of(root, sizeof(root), "/");
	if (stat(sh, &a) || stat(root, &b))
		return 0;
	return a.st_dev != b.st_dev;
}

static void log_queue(const char *line, long long t)
{
	if (logq_n < LOGQ)
		snprintf(logq[logq_n++], sizeof(logq[0]),
			 "%.230s (held back until X7DATA was ours, "
			 "was up=%lld.%lld)", line, t / 1000,
			 t % 1000 / 100);
	else
		logq_drop++;
}

/* Write the queued lines, oldest first, while X7DATA is mounted; stop at
 * the first one that could not be written (the rest stays queued) and back
 * off for a second. With the queue empty, record the dropped count. */
static void ulog_flush(void)
{
	int i, n = 0, old;
	long long t;

	if ((!logq_n && !logq_drop) || log_held() || !share_mounted())
		return;
	t = now_ms();
	if (logq_retry && t < logq_retry)
		return;
	old = logq_n;
	for (i = 0; i < logq_n; i++) {
		if (!fe_log("%s", logq[i]))
			break;
		n++;
	}
	if (n) {
		if (n < logq_n)
			memmove(logq, logq + n,
				(size_t)(logq_n - n) * sizeof(logq[0]));
		logq_n -= n;
	}
	if (n < old) {
		logq_retry = t + LOG_BACKOFF_MS;
		return;
	}
	if (!logq_n && logq_drop) {
		if (fe_log("usb transfer: %d log lines dropped", logq_drop)) {
			logq_drop = 0;
			logq_retry = 0;
		} else {
			logq_retry = t + LOG_BACKOFF_MS;
		}
		return;
	}
	if (!logq_n)
		logq_retry = 0;
}

static void ulog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void ulog(const char *fmt, ...)
{
	char line[240];
	va_list ap;
	long long t = now_ms();

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (log_held()) {
		log_queue(line, t);
		return;
	}
	ulog_flush();	/* older lines first */
	if (logq_n || logq_drop || !share_mounted() ||
	    !fe_log("%s", line))
		log_queue(line, t);
}

/* ---------------------------------------------------- x7-usb-transfer */

static void busy_frame(const char *s);
static int xfer_status(void);

/* x7-usb-transfer marks a running read-only check of X7DATA with
 * XFER_CHECK; the wait screen says what is happening while it lasts */
static int check_screen;
static void checking_tick(void)
{
	char p[600];

	if (check_screen)
		return;
	path_of(p, sizeof(p), XFER_CHECK);
	if (access(p, F_OK))
		return;
	check_screen = 1;
	busy_frame(T("Checking X7DATA…"));
}

/* x7-usb-transfer <arg> [arg2], waited for (ms at most): its exit status,
 * -1 when it could not run, hung (it is stopped then) or was killed. out
 * gets its first line; watch updates the wait screen when a check starts.
 * The test build runs the stand-in X7FE_FAKE_USBXFER, or nothing: no cable
 * program, nothing to say but "off". */
static int xfer_run_args(const char *arg, const char *arg2, int ms,
			 char *out, size_t n, int watch)
{
	const char *prog = XFER;
	int fd[2], rc;
	pid_t pid;

	if (out && n)
		out[0] = 0;
	if (watch) {
		char p[600];

		path_of(p, sizeof(p), XFER_CHECK);
		unlink(p);	/* (not a stale marker from a killed run) */
	}
#ifdef X7_HEADLESS
	prog = getenv("X7FE_FAKE_USBXFER");
	if (arg2)
		fprintf(stderr, "x7fe: usbx run %s %s\n", arg, arg2);
	else
		fprintf(stderr, "x7fe: usbx run %s\n", arg);
	if (!prog) {
		if (out && n)
			snprintf(out, n, "off");
		return 0;
	}
#endif
	if (pipe2(fd, O_CLOEXEC))
		return -1;
	pid = fork();
	if (pid == 0) {
		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		setpgid(0, 0);
		if (dup2(fd[1], 1) < 0)
			_exit(127);
		execl(prog, prog, arg, arg2, (char *)NULL);
		_exit(127);
	}
	close(fd[1]);
	if (pid < 0) {
		close(fd[0]);
		return -1;
	}
	setpgid(pid, pid);
	if (watch) {
		check_screen = 0;
		rc = child_wait_tick(pid, ms, checking_tick);
	} else {
		rc = child_wait(pid, ms);
	}
	if (out && n) {
		ssize_t got;

		/* it is gone: what it said is in the pipe (not read to the
		 * end: a helper it left behind may still hold it open) */
		fcntl(fd[0], F_SETFL, O_NONBLOCK);
		got = read(fd[0], out, n - 1);
		out[got > 0 ? got : 0] = 0;
		out[strcspn(out, "\r\n")] = 0;
	}
	close(fd[0]);
#ifdef X7_HEADLESS
	if (arg2)
		fprintf(stderr, "x7fe: usbx %s %s -> %d\n", arg, arg2, rc);
	else
		fprintf(stderr, "x7fe: usbx %s -> %d\n", arg, rc);
#endif
	return rc;
}

static int xfer_run(const char *arg, int ms, char *out, size_t n, int watch)
{
	return xfer_run_args(arg, NULL, ms, out, n, watch);
}

/* the gadget itself is off: a guard-only "ejected" reads off here, while a
 * PC Eject (the storage function still bound) reads ejected and its stop
 * re-enumerates the gadget */
static int gadget_off(void)
{
	char out[24];

	out[0] = 0;
	if (xfer_run("gadget-state", QUICK_MS, out, sizeof(out), 0) != 0)
		return 0;	/* no answer: assume a change, keep quiet */
	return !strcmp(out, "off");
}

/* a command that changes the gadget: the cable's state flaps for a while.
 * A stop with the gadget really off only mounts X7DATA, so it keeps no
 * quiet time: a genuine new plug must not be dropped by an idle retry. */
static int xfer_change_args(const char *arg, const char *arg2, int ms,
			    int watch)
{
	int rc, gadget = 1;

	if (!strcmp(arg, "stop") && gadget_off())
		gadget = 0;
	rc = xfer_run_args(arg, arg2, ms, NULL, 0, watch);
	if (gadget)
		quiet_until = now_ms() + QUIET_MS;
	/* (start: 0 the computer has it, 1 check found problems or the
	 * probe failed and it was not given (repair offered), 2 in use
	 * here, 3 child mode, 4 no X7DATA to give, 5 refused, 6 a stop to
	 * finish first, 7 another one at work, 9 check/probe failed and
	 * mount back failed (repair offered); stop: 0 mounted clean, 1
	 * mounted but the check found problems or the probe failed (repair
	 * offered), 2 not mounted (guard kept, status ejected), 3 the
	 * computer still has it, 7 busy, 9 not mounted and repair offered
	 * (or stop final after the clean card kept failing to mount); -1 it
	 * could not run, hung or was killed) */
	if (gadget) {
		if (arg2)
			ulog("usb transfer: x7-usb-transfer %s %s -> exit %d "
			     "(the cable's own changes are quiet for %d s)",
			     arg, arg2, rc, QUIET_MS / 1000);
		else
			ulog("usb transfer: x7-usb-transfer %s -> exit %d "
			     "(the cable's own changes are quiet for %d s)",
			     arg, rc, QUIET_MS / 1000);
	} else {
		if (arg2)
			ulog("usb transfer: x7-usb-transfer %s %s -> exit %d "
			     "(the gadget was off: no cable quiet time)",
			     arg, arg2, rc);
		else
			ulog("usb transfer: x7-usb-transfer %s -> exit %d "
			     "(the gadget was off: no cable quiet time)",
			     arg, rc);
	}
	return rc;
}

static int xfer_change(const char *arg, int ms, int watch)
{
	return xfer_change_args(arg, NULL, ms, watch);
}

static int xfer_status(void)
{
	/* i18n: no */	/* (log words, not UI text) */
	static const char *const words[] = { "unknown", "off", "on",
					     /* i18n: no */
					     "ejected", "busy" };
	char out[32];
	int xs;

	xs = XS_UNKNOWN;
	if (xfer_run("status", QUICK_MS, out, sizeof(out), 0) == 0) {
		if (!strcmp(out, "on"))
			xs = XS_ON;
		else if (!strcmp(out, "ejected"))
			xs = XS_EJECTED;
		else if (!strcmp(out, "off"))
			xs = XS_OFF;
		/* a start or stop at work (a frontend restarted under it):
		 * asked again later, nothing done meanwhile */
		else if (!strcmp(out, "busy"))
			xs = XS_BUSY;
	}
	if (xs != xfer_last) {
		xfer_last = xs;
		ulog("usb transfer: status is now %s", words[xs + 1]);
	}
	return xs;
}

/* ------------------------------------------------------------- the cable */

/* the udc's state: CB_*, CB_NONE when there is no controller or no file.
 * The path is looked up once (and again every 30 s while there is none) */
static int read_cable(void)
{
	static char path[600];
	static long long looked;
	char raw[64];
	FILE *f;

	if (!path[0]) {
		char pat[600];
		glob_t g;
		long long t = now_ms();

		if (looked && t - looked < 30000)
			return CB_NONE;
		looked = t;
		path_of(pat, sizeof(pat), UDC_STATE);
		if (glob(pat, 0, NULL, &g))
			return CB_NONE;
		if (g.gl_pathc)
			snprintf(path, sizeof(path), "%s", g.gl_pathv[0]);
		globfree(&g);
		if (!path[0])
			return CB_NONE;
	}
	f = fopen(path, "re");
	if (!f) {
		cable_raw[0] = 0;
		return CB_NONE;
	}
	raw[0] = 0;
	if (!fgets(raw, sizeof(raw), f))
		raw[0] = 0;
	fclose(f);
	raw[strcspn(raw, "\r\n")] = 0;
	snprintf(cable_raw, sizeof(cable_raw), "%s", raw);
	/* i18n: no */
	if (!strcmp(raw, "not attached"))
		return CB_OUT;
	if (!strcmp(raw, "configured"))
		return CB_UP;
	if (!strcmp(raw, "suspended"))
		return CB_SUSP;
	return CB_MID;
}

static int marker_exists(const char *rel)
{
	char p[600];

	path_of(p, sizeof(p), rel);
	return access(p, F_OK) == 0;
}

/* the setting in sysconf's own words (the file is plain text a person may
 * edit); values this build does not know read as Ask */
int usbx_connect_get(void)
{
	const char *v = sysconf_get(SC_USB_CONNECT, "ask");

	if (!strcmp(v, "files"))
		return USB_CONNECT_FILES;
	if (!strcmp(v, "debug"))
		return devopts_get(DEVOPT_USB_SHELL) ? USB_CONNECT_DEBUG :
						       USB_CONNECT_ASK;
	if (!strcmp(v, "charge"))
		return USB_CONNECT_CHARGE;
	return USB_CONNECT_ASK;
}

/* the words the boot partition's mirror holds (devopts.h) */
static const char *const connect_words[] = {
	/* i18n: no */
	"ask",
	/* i18n: no */
	"files",
	/* i18n: no */
	"debug",
	/* i18n: no */
	"charge"
};

int usbx_connect_set(int mode)
{
	const char *w;

	if ((unsigned)mode > USB_CONNECT_CHARGE)
		return -1;
	w = connect_words[mode];
	if (sysconf_set(SC_USB_CONNECT, w))
		return -1;
	/* mirror it where the boot scripts and the USB shell read it */
	return devopts_set_usb_connect(w);
}

/* ------------------------------------------------------------ the screens */

static void redraw(void)
{
	ui_seq++;
	force_next_full = 1;
}

/* the line the console shows while a command is waited for, straight to the
 * screen: the frame loop is not running then (as open_system()'s) */
static void busy_frame(const char *s)
{
	int w = gfx_text_width(20, s) + 60;

#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: wait %s\n", s);
#endif
	gfx_set_clip(0, 0, 640, 480);
	draw_panel_chrome(320 - w / 2, 205, w, 70);
	gfx_text_center(320, 228, 20, C_INK, s);
	fb_present(gfx_hi[0], 0, 480);
	/* every row changed behind draw_frame()'s back */
	prev_hy0 = 0;
	prev_hy1 = 480;
	force_next_full = 1;
}

/* everything the frontend holds of X7DATA is let go before the computer
 * gets it: what waits to be written is written, the picture helper stops,
 * the pages' scans and the box art (read from it) are dropped */
static void release_share(void)
{
	sysconf_flush();
	sec_play_flush();
	thumb_cancel();
	storage_release();
	games_label_free();
	views_release();
}

static void build_xfer(void)
{
	if (xfer_up)
		snprintf(xfer_msg, sizeof(xfer_msg), "%s\n%s",
			 T("X7DATA is on the computer as a USB drive."),
			 T("Copy your files to it, then eject it on the computer "
			   "when you are done."));
	else
		snprintf(xfer_msg, sizeof(xfer_msg), "%s\n%s",
			 T("Connect the USB cable to a computer."),
			 T("X7DATA will appear there as a USB drive."));
	dlg_begin(&d_xfer, T("Transfer files"), xfer_msg, DLG_NOANIM);
}

static void go_on(void)
{
	ux = UX_ON;
	stop_tries = 0;
	remount_pending = 0;
	out_since = 0;
	status_at = now_ms();
	held = NULL;
	xfer_up = cable == CB_UP;
	xfer_seen_up = xfer_up;
	build_xfer();
	redraw();
}

/* the transfer screen says whether a computer has it; a manual start
 * with no computer attached says it waits for one */
static void xfer_msg_tick(void)
{
	int up;

	if (ux < UX_ON)
		return;
	up = cable == CB_UP;
	if (up)
		xfer_seen_up = 1;
	if (up == xfer_up)
		return;
	xfer_up = up;
	build_xfer();
	redraw();
}

/* a repair or transfer check holds the repair lock right now: the folder's
 * pid is alive and is one of the lock's owners (x7-lock.sh's rule; a stale
 * folder is left for x7-usb-transfer stop to take over) */
static int repair_running(void)
{
	char p[600], q[620], buf[300];
	int fd;
	ssize_t n;
	long pid;

	path_of(p, sizeof(p), "/run/x7-datarepair.lock/pid");
	fd = open(p, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return 0;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return 0;
	buf[n] = 0;
	pid = strtol(buf, NULL, 10);
	if (pid <= 0 || kill((pid_t)pid, 0) != 0)
		return 0;
	snprintf(p, sizeof(p), "/proc/%ld/cmdline", pid);
	path_of(q, sizeof(q), p);
	fd = open(q, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return 0;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return 0;
	buf[n] = 0;
	for (pid = 0; pid < n; pid++)
		if (buf[pid] == 0)
			buf[pid] = ' ';
	return strstr(buf, "x7-datarepair") || strstr(buf, "x7-usb-transfer");
}

/* a stop that returned 2 still needs the retry loop unless X7DATA is
 * mounted now (healthy: reload the lists and end) or the PC has it.
 * Status ejected, off with the card still unmounted, unknown or busy:
 * keep retrying whether a repair lock is running or not. */
static int stop_retry_wanted(void)
{
	int xs = xfer_status();

	if (xs == XS_ON)
		return 0;
	if (xs == XS_OFF && share_mounted())
		return 0;
	return 1;
}

/* stop returned 2 with the guard kept and status ejected: retry a few
 * times; the last try is "stop final" (a clean card that still does not
 * mount is marked dirty and gets the repair prompt). After the cap leave
 * the screen with a toast and keep a quiet idle retry going (remount_tick). */
static void stop_ejected_retry(void)
{
	if (stop_tries < STOP_RETRY_MAX) {
		stop_tries++;
		ux = UX_ON;
		status_at = now_ms() + STOP_RETRY_MS;
		redraw();
		return;
	}
	stop_tries = 0;
	ux = UX_IDLE;
	share_back(0);
	remount_pending = 1;
	remount_at = now_ms() + REMOUNT_MS;
	set_toast(T("X7DATA could not be mounted again"));
}

/* the idle retry of a guard left behind when the stop retries hit their cap.
 * Only on a resting screen, never during a game or transition, and never
 * while a repair holds the repair lock (stop would block its 4 tries, ~3 s).
 * When the card mounts (or needs the repair) the lists are read again under
 * the page that is up (share_back_keep). Only a mount or a repair prompt
 * ends the retry: an unknown or busy status, the PC still having the card,
 * or a stop that still says 2 keeps it pending for the next beat. */
static int remount_resting(void)
{
	if (state != ST_HOME && state != ST_GAME && state != ST_PAGE)
		return 0;
	if (ux != UX_IDLE || repair_open || panel || ginfo_is_open() ||
	    switcher_is_open() || nav_dialog_open() || nav_keyboard_open() ||
	    syspage_busy() || apps_modal())
		return 0;
	return 1;
}

static void remount_tick(long long t)
{
	int rc, xs;

	if (!remount_pending || t < remount_at)
		return;
	if (!remount_resting()) {
		remount_at = t + REMOUNT_MS;
		return;
	}
	if (repair_running()) {
		remount_at = t + REMOUNT_MS;
		return;
	}
	xs = xfer_status();
	if (xs == XS_OFF) {
		if (share_mounted()) {
			remount_pending = 0;
			share_back_keep(0);
			return;
		}
	} else if (xs != XS_EJECTED) {
		remount_at = t + REMOUNT_MS;
		return;
	}
	rc = xfer_change_args("stop", "final", SLOW_MS, 0);
	switch (rc) {
	case 0:
		remount_pending = 0;
		share_back_keep(0);
		break;
	case 1:
	case 9:
		remount_pending = 0;
		share_back_keep(1);
		break;
	case 2:
		xs = xfer_status();
		if (xs == XS_OFF && share_mounted()) {
			remount_pending = 0;
			share_back_keep(0);
		} else {
			remount_at = now_ms() + REMOUNT_MS;
		}
		break;
	default:
		remount_at = now_ms() + REMOUNT_MS;
		break;
	}
}

/* the computer has let go (or the cable is out, or Stop was answered):
 * X7DATA is taken back and mounted. go: what Continue asked for, started
 * once the card is back */
static void do_stop(void (*go)(void))
{
	int rc, final = stop_tries >= STOP_RETRY_MAX;

	held = NULL;
	busy_frame(T("Please wait..."));
	rc = xfer_change_args("stop", final ? "final" : NULL, SLOW_MS, 1);
	switch (rc) {
	case 0:
	case 1:
		/* 1: mounted, but the computer did not close it cleanly or
		 * the card could not be read: the repair is asked first, as
		 * after a power cut (the launch waits for another try) */
		stop_tries = 0;
		remount_pending = 0;
		ux = UX_IDLE;
		share_back(rc == 1);
		if (rc == 0 && go)
			go();
		return;
	case 2:
		/* not mounted. A repair holds the repair lock, or the card
		 * was not mounted back yet: retry a bounded number of times
		 * (the last try final); the screen stays up meanwhile. When
		 * the card is mounted now (a check mounted it itself) the
		 * lists are read again and the retry ends. */
		if (stop_retry_wanted()) {
			stop_ejected_retry();
			return;
		}
		{
			int mounted = share_mounted();

			stop_tries = 0;
			remount_pending = 0;
			ux = UX_IDLE;
			share_back(0);
			if (!mounted && !repair_running())
				set_toast(T("X7DATA could not be mounted "
					    "again"));
		}
		return;
	case 3:
		set_toast(T("The computer still has X7DATA. Eject it there "
			    "first."));
		break;
	case 9:
		/* stop left X7DATA unmounted with /run/x7-data.dirty set:
		 * ask for the repair (which mounts it), no list read */
		stop_tries = 0;
		remount_pending = 0;
		ux = UX_IDLE;
		share_back(1);
		return;
	default:
		set_toast(T("Transfer files could not be stopped"));
		break;
	}
	/* still the computer's: the screen stays, the next status decides
	 * (not at once: a stop that fails fails again) */
	ux = UX_ON;
	status_at = now_ms() + 4500;
	redraw();
}

static void do_start(void)
{
	int rc, xs;

	if (sec_child_on())
		return;
	release_share();
	busy_frame(T("Please wait..."));
	pc_has = 1;		/* the log waits from here (see ulog) */
	rc = xfer_change("start", SLOW_MS, 1);
	if (rc == 0) {
		go_on();
		pc_has = 0;	/* (the screen holds the log from now on) */
		return;
	}
	if (rc == 1) {
		/* not closed cleanly and its check found problems, or the
		 * probe failed after the unmount: X7DATA was mounted back
		 * and not exported; the repair is asked first, as at the
		 * start */
		pc_has = 0;
		remount_pending = 0;
		ux = UX_IDLE;
		share_back(1);
		return;
	}
	if (rc == 9) {
		/* the check found problems or the probe failed, and even
		 * the mount back failed: X7DATA is unmounted,
		 * /run/x7-data.dirty is set; ask for the repair (which
		 * mounts it), no list read and no second stop check */
		pc_has = 0;
		remount_pending = 0;
		ux = UX_IDLE;
		share_back(1);
		return;
	}
	/* Whatever failed (it hung and was stopped, the drive could not be
	 * taken back, another start or stop was at work), X7DATA may still
	 * not be ours: the status says. Then the transfer screen stays up,
	 * and its tick finishes it (stop on ejected, waits on busy). */
	xs = xfer_status();
	if (xs == XS_ON || xs == XS_EJECTED || xs == XS_BUSY) {
		if (rc > 0)
			set_toast(T("Transfer files could not start"));
		go_on();
		pc_has = 0;
		return;
	}
	pc_has = 0;		/* X7DATA is ours: the lines are written */
	/* 2 in use here, 3 child mode, 4 no X7DATA to give, 5 the computer
	 * refused the drive (mounted here again), 7 another one at work.
	 * 2 may also be a check of X7DATA started meanwhile that let go of it
	 * unmounted: stop mounts it again (and does nothing when it is).
	 * If that stop leaves the card dirty or unmounted, open the repair
	 * question instead of saying it is merely in use. */
	if (rc == 2 && xs == XS_OFF) {
		int s = xfer_change("stop", SLOW_MS, 0);

		if (s == 1 || s == 9) {
			remount_pending = 0;
			ux = UX_IDLE;
			share_back(1);
			return;
		}
		if (s == 2 && stop_retry_wanted()) {
			/* not mounted and not the PC's: retry, whether a
			 * repair lock is running or has just let go */
			go_on();
			stop_ejected_retry();
			return;
		}
		if (s == 2 && share_mounted()) {
			/* the check mounted X7DATA itself: read the lists
			 * again, no retry needed */
			remount_pending = 0;
			ux = UX_IDLE;
			share_back_keep(0);
			set_toast(T("Transfer files could not start"));
			return;
		}
	}
	if (rc == 2)
		set_toast(T("X7DATA is in use: Transfer files could not "
			    "start"));
	else
		set_toast(T("Transfer files could not start"));
	redraw();
}

/* the dialog over Home */
static void ask_open(void)
{
	int dbg = devopts_get(DEVOPT_USB_SHELL), n = 0, pre, focus = 0, i;
	static const char *const names[] = { N_("Transfer files"),
		N_("USB debugging"), N_("Charge only") };

	/* USB debugging is what the console does until it is told otherwise,
	 * when the switch is on; else it only charges */
	pre = dbg ? ASK_DEBUG : ASK_CHARGE;
	ask_kind[n++] = ASK_FILES;
	if (dbg)
		ask_kind[n++] = ASK_DEBUG;
	ask_kind[n++] = ASK_CHARGE;
	dlg_begin(&d_ask, T("Use USB to"), NULL, 0);
	for (i = 0; i < n; i++) {
		dlg_radio(&d_ask, T(names[ask_kind[i]]), NULL,
			  ask_kind[i] == pre);
		if (ask_kind[i] == pre)
			focus = i;
	}
	dlg_focus(&d_ask, focus);
	ux = UX_ASK;
	ui_seq++;
}

static void ask_pick(int kind)
{
	ux = UX_IDLE;
	ui_seq++;
	conn_acted = 1;
	ulog("usb dialog: %s picked", kind == ASK_FILES ? "Transfer files" :
	     kind == ASK_DEBUG ? "USB debugging" : "Charge only");
	if (kind == ASK_FILES)
		do_start();
	else
		xfer_change(kind == ASK_DEBUG ? "debug" : "charge", QUICK_MS, 0);
}

static void conf_stop(void)
{
	dlg_begin(&d_conf, T("Stop Transfer files?"),
		  T("Eject X7DATA on the computer first, or files being "
		    "copied may be damaged."), DLG_DESTRUCTIVE);
	dlg_button(&d_conf, T("Cancel"));
	dlg_button(&d_conf, T("Stop"));
	dlg_default_focus(&d_conf);
	ux = UX_STOP;
	redraw();
}

void usbx_ask_launch(void (*go)(void))
{
	if (ux != UX_ON)
		return;		/* a question is up already: this one is lost */
	dlg_begin(&d_conf, T("Transfer files"),
		  T("Transfer files will be turned off if you open a game or "
		    "an app."), DLG_DESTRUCTIVE);
	dlg_button(&d_conf, T("Cancel"));
	dlg_button(&d_conf, T("Continue"));
	dlg_default_focus(&d_conf);
	held = go;
	ux = UX_LAUNCH;
	redraw();
}

int usbx_open(void)
{
	return ux != UX_IDLE;
}

int usbx_full(void)
{
	return ux >= UX_ON;
}

/* ------------------------------------------------------------- the clock */

/* a line added to a reason list (the switcher log only) */
static void why_add(char *buf, size_t n, size_t *len, const char *fmt, ...)
	__attribute__((format(printf, 4, 5)));
static void why_add(char *buf, size_t n, size_t *len, const char *fmt, ...)
{
	va_list ap;
	int w;

	if (*len >= n)
		return;
	va_start(ap, fmt);
	w = vsnprintf(buf + *len, n - *len, fmt, ap);
	va_end(ap);
	if (w > 0) {
		*len += (size_t)w;
		if (*len >= n)
			*len = n - 1;
	}
}

/* The setting's name in the switcher log (not UI text). */
/* i18n: no */
static const char *const connect_names[] = {
	/* i18n: no */
	"Ask",
	/* i18n: no */
	"Transfer files",
	/* i18n: no */
	"USB debugging",
	/* i18n: no */
	"Charge only"
};

/* Why a new connection cannot ask or run its setting now. 0 free, 1 a
 * temporary blocker (the screen will be free again), 2 refused for good
 * (child mode: never). buf gets the reasons for the switcher log. */
static int plug_blocked(char *buf, size_t n)
{
	size_t len = 0;
	int hard = 0;
	int k = 0;
	int safe = state == ST_HOME || state == ST_GAME || state == ST_PAGE;

	buf[0] = 0;
	if (sec_child_on()) {
		why_add(buf, n, &len, "child mode");
		hard = 1;
		k++;
	}
	if (state == ST_SEARCH) {
		why_add(buf, n, &len, "%son-screen keyboard open",
			k ? ", " : "");
		k++;
	} else if (!safe) {
		why_add(buf, n, &len, "%sstate=%d (%s)", k ? ", " : "",
			(int)state, state == ST_LOCK ? "lock" : "transition");
		k++;
	}
	if (panel) {
		why_add(buf, n, &len, "%spanel=%d", k ? ", " : "", (int)panel);
		k++;
	}
	if (repair_open) {
		why_add(buf, n, &len, "%srepair question open",
			k ? ", " : "");
		k++;
	}
	if (switcher_is_open()) {
		why_add(buf, n, &len, "%sGame Switcher open", k ? ", " : "");
		k++;
	}
	if (ginfo_is_open()) {
		why_add(buf, n, &len, "%sgame info open", k ? ", " : "");
		k++;
	}
	if (nav_dialog_open()) {
		why_add(buf, n, &len, "%sa dialog is open", k ? ", " : "");
		k++;
	}
	if (nav_keyboard_open()) {
		why_add(buf, n, &len, "%son-screen keyboard open",
			k ? ", " : "");
		k++;
	}
	if (syspage_busy()) {
		why_add(buf, n, &len, "%sDeveloper options busy",
			k ? ", " : "");
		k++;
	}
	if (apps_modal()) {
		why_add(buf, n, &len, "%san Apps dialog is open",
			k ? ", " : "");
		k++;
	}
	if (ux != UX_IDLE) {
		why_add(buf, n, &len, "%sux=%d (a USB screen is up)",
			k ? ", " : "", ux);
		k++;
	}
	return hard ? 2 : k ? 1 : 0;
}

/* the setting's action, once the screen is free: ask, start the transfer,
 * USB debugging or Charge only (the same as picking it in the dialog) */
static void plug_go(int later)
{
	int mode = usbx_connect_get();
	long long since = plug_at;

	plug_pending = 0;
	if (mode == USB_CONNECT_ASK) {
		if (later)
			ulog("usb cable: asked later (pending since up=%lld.%lld): "
			     "the Use USB to dialog opens", since / 1000,
			     since % 1000 / 100);
		else
			ulog("usb cable: configured, the Use USB to dialog "
			     "opens");
		ask_open();
		return;
	}
	if (later)
		ulog("usb cable: setting %s applied later (pending since "
		     "up=%lld.%lld)", connect_names[mode], since / 1000,
		     since % 1000 / 100);
	else
		ulog("usb cable: configured, setting %s applied",
		     connect_names[mode]);
	if (mode != USB_CONNECT_ASK)
		conn_acted = 1;
	switch (mode) {
	case USB_CONNECT_FILES:
		do_start();
		break;
	case USB_CONNECT_DEBUG:
		xfer_change("debug", QUICK_MS, 0);
		break;
	case USB_CONNECT_CHARGE:
		xfer_change("charge", QUICK_MS, 0);
		break;
	}
}

/* a computer set the console up (configured after it was out or in
 * between): ask or apply the setting unless something blocks it then;
 * a blocker keeps the connection pending while the cable stays configured */
static void plugged(long long t)
{
	char why[260];
	int mode, blocked;

	if (ux == UX_ASK) {
		ulog("usb cable: configured, no dialog: already asking");
		return;
	}
	if (ux != UX_IDLE) {
		conn_acted = 1;
		ulog("usb cable: configured, no dialog: the transfer screen is up (ux=%d)",
		     ux);
		return;
	}
	blocked = plug_blocked(why, sizeof(why));
	if (blocked == 2) {
		ulog("usb cable: configured, no dialog: %s", why);
		return;
	}
	if (blocked) {
		plug_pending = 1;
		plug_at = t;
		mode = usbx_connect_get();
		if (mode != USB_CONNECT_ASK)
			conn_acted = 1;
		if (mode == USB_CONNECT_ASK)
			ulog("usb cable: configured, pending: the question "
			     "waits for the screen: %s", why);
		else
			ulog("usb cable: configured, pending: setting %s waits "
			     "for the screen: %s", connect_names[mode], why);
		return;
	}
	plug_go(0);
}

static const char *cable_name(int c)
{
	switch (c) {
	case CB_OUT:
		return "out";
	case CB_MID:
		return "setting up";
	case CB_UP:
		return "configured";
	case CB_SUSP:
		return "suspended";
	}
	return "none";
}

/* one line for each word the udc says (it is not logged again while it
 * stays): what changed, when, and what the dialog's gates were */
static void cable_log_change(long long t, int fresh)
{
	long long left = quiet_until > t ? quiet_until - t : 0;

	if (!strcmp(cable_raw, cable_last_raw))
		return;
	if (cable_lines == CABLE_LOG_MAX)
		ulog("usb cable: %d lines logged: no more of them in this run",
		     CABLE_LOG_MAX);
	if (cable_lines++ < CABLE_LOG_MAX)
		ulog("usb cable: '%s' -> '%s' (up=%lld.%lld, fresh=%d, "
		     "quiet %lld ms left, ux=%d, state=%d)",
		     cable_last_raw[0] ? cable_last_raw : "-", cable_raw,
		     t / 1000, t % 1000 / 100, fresh, left, ux, (int)state);
	snprintf(cable_last_raw, sizeof(cable_last_raw), "%s", cable_raw);
}

static void cable_tick(long long t)
{
	int s, was, fresh;
	long long susp_ms = 0;

	if (cable_at && t - cable_at < CABLE_MS)
		return;
	/* the first look, or a long time since the last (a game ran, the
	 * console slept): what changed meanwhile was not seen then; a
	 * cable configured during the gap and still configured is a new
	 * connection now (plugged() decides, not fresh) */
	fresh = !cable_at || t - cable_at > GAP_MS;
	cable_at = t;
	s = read_cable();
	if (s == CB_NONE)
		return;
	was = cable;
	cable = s;
	cable_log_change(t, fresh);
	/* How long the port was suspended, for the log only: there is no
	 * USB VBUS signal on this board to tell a suspend from an unplug,
	 * so a suspend never counts as an unplug or as a new connection. */
	if (s == CB_SUSP) {
		if (!susp_since)
			susp_since = t;
	} else {
		if (susp_since)
			susp_ms = t - susp_since;
		susp_since = 0;
	}
	/* Passing through "default"/"addressed" after a suspend is the host
	 * resetting the bus: a new connection. A host resume goes straight
	 * "suspended" -> "configured". Charge only is the safe direction and
	 * stays until the user picks again. */
	if (was == CB_SUSP && s == CB_MID) {
		conn_acted = 0;
		quiet_until = 0;
		ulog("usb cable: 'suspended' for %lld ms -> '%s': setting up "
		     "again, a new connection (bus reset); Charge only kept",
		     susp_ms, cable_name(s));
	}
	if (s == CB_OUT) {
		if (plug_pending) {
			ulog("usb cable: pending cancelled (cable is now "
			     "'out')");
			plug_pending = 0;
		}
		if (!out_since)
			out_since = t;
		if (was != CB_OUT && was != CB_NONE) {
			ulog("usb cable: out (it was '%s' before)",
			     cable_name(was));
			/* "not attached" for UNPLUG_MS without a break: the
			 * gadget's own re-plug (unbound for 1.5 s) reads the
			 * same for a moment, and must not end Charge only */
			out_run_since = t;
			out_ran = 0;
		}
		/* the quiet time after our own gadget change ends on a real
		 * unplug ("not attached" for UNPLUG_MS), never on a suspend */
		if (quiet_until > t && out_run_since &&
		    t - out_run_since >= UNPLUG_MS) {
			ulog("usb cable: 'not attached' for %lld ms: the quiet "
			     "time after our own gadget change ends (%lld ms "
			     "were left)", t - out_run_since, quiet_until - t);
			quiet_until = 0;
		}
		return;
	}
	out_since = 0;
	out_run_since = 0;
	out_ran = 0;
	if (s == CB_UP && was != CB_UP && was != CB_NONE) {
		if (was == CB_SUSP) {
			ulog("usb cable: 'suspended' for %lld ms: the port "
			     "resumed (no new connection)", susp_ms);
			return;
		}
		if (t < quiet_until) {
			ulog("usb cable: configured, no dialog: quiet (the "
			     "gadget's own re-plug after our command, %lld ms "
			     "left)", quiet_until - t);
			return;
		}
		if (conn_acted) {
			ulog("usb cable: configured, no dialog: already "
			     "handled for this connection");
			return;
		}
		plugged(t);
	}
}

/* a connection kept back while a panel, dialog, lock or transition was
 * up asks (or applies its setting) as soon as the screen is free, while
 * the cable is still configured */
static void pending_tick(long long t)
{
	char why[260];

	if (!plug_pending)
		return;
	if (cable == CB_OUT || cable == CB_NONE) {
		ulog("usb cable: pending cancelled (cable is now '%s')",
		     cable_name(cable));
		plug_pending = 0;
		return;
	}
	if (cable != CB_UP)
		return;		/* suspended or setting up: still this cable */
	if (sec_child_on()) {
		ulog("usb cable: pending cancelled: child mode");
		plug_pending = 0;
		return;
	}
	if (ux != UX_IDLE) {
		ulog("usb cable: pending cancelled: a USB screen is up "
		     "(ux=%d)", ux);
		plug_pending = 0;
		return;
	}
	if (plug_blocked(why, sizeof(why)))
		return;
	plug_go(1);
}

/* "not attached" for UNPLUG_MS without a break: the gadget's own re-plug
 * (unbound for 1.5 s) reads the same for a moment, and must not end Charge
 * only. Only then does "unplugged" run and the question of a cable that is
 * not there close. */
static void unplug_tick(long long t)
{
	if (cable != CB_OUT || !out_run_since || out_ran ||
	    t - out_run_since < UNPLUG_MS)
		return;
	out_ran = 1;
	conn_acted = 0;
	xfer_run("unplugged", QUICK_MS, NULL, 0, 0);
	if (ux == UX_ASK) {
		ux = UX_IDLE;
		ui_seq++;
	}
}

/* the computer let go, or the cable is out for good, or child mode came on
 * under a transfer */
static void auto_stop(void)
{
	do_stop(NULL);
}

static void hold_tick(long long t)
{
	int xs;

	if (ux < UX_ON)
		return;
	if (xfer_seen_up && out_since && t - out_since >= UNPLUG_MS) {
		out_since = 0;
		auto_stop();
		return;
	}
	if (t - status_at < STATUS_MS)
		return;
	status_at = t;
	xs = xfer_status();
	/* "off" says the same as "ejected" for us: it is not the computer's.
	 * A screen put up while busy, in child mode: never left with the
	 * computer once the start it waited for is done */
	if (xs == XS_EJECTED || xs == XS_OFF || (xs == XS_ON && sec_child_on()))
		auto_stop();
}

void usbx_tick(void)
{
	long long t = now_ms();
	int child;

	/* the lock owns the screen: nothing is asked or said behind it */
	if (state == ST_LOCK)
		return;
	cable_tick(t);
	if (startup_plug) {
		/* the cable was already configured at start-up: treat it as
		 * already handled, except on the first frontend start since
		 * boot with the Ask setting, which asks once (never auto-start
		 * Transfer files, or re-ask after Charge only) */
		if (cable == CB_UP) {
			int mode = usbx_connect_get();

			startup_plug = 0;
			if (startup_first && mode == USB_CONNECT_ASK &&
			    !marker_exists(USB_CHARGE)) {
				if (t >= quiet_until && !conn_acted)
					plugged(t);
			} else {
				conn_acted = 1;
				if (!startup_first)
					ulog("usb cable: configured at start-up: "
					     "already handled (not the first "
					     "frontend start since boot)");
				else if (mode != USB_CONNECT_ASK)
					ulog("usb cable: configured at start-up: "
					     "already handled (setting %s: no "
					     "automatic start)",
					     connect_names[mode]);
				else
					ulog("usb cable: configured at start-up: "
					     "already handled (Charge only for "
					     "this cable)");
			}
		} else if (cable == CB_OUT) {
			startup_plug = 0;
		}
	}
	unplug_tick(t);
	xfer_msg_tick();
	ulog_flush();
	/* child mode came on: the question closes, a transfer ends */
	child = sec_child_on();
	if (child && !was_child) {
		if (ux == UX_ASK) {
			ux = UX_IDLE;
			ui_seq++;
		} else if (ux >= UX_ON) {
			auto_stop();
		}
	}
	was_child = child;
	pending_tick(t);
	hold_tick(t);
	remount_tick(t);
}

void usbx_init(void)
{
	int xs, fd, retry_stop = 0;
	char p[600];

	pc_has = 1;	/* a transfer the frontend before left may be on */
	plug_pending = 0;
	xs = xfer_status();
	was_child = sec_child_on();
	if ((xs == XS_ON && !was_child) || xs == XS_BUSY) {
		/* busy: a start or stop of the frontend before this one
		 * still runs - the screen waits for it (hold_tick) */
		go_on();
		conn_acted = 1;
	} else if (xs == XS_ON || xs == XS_EJECTED) {
		int rc;

		/* the computer let go while the frontend was away, or child
		 * mode forbids it: X7DATA comes back before it is read (a
		 * "not closed cleanly" is main()'s own repair question) */
		rc = xfer_change("stop", SLOW_MS, 0);
		if (rc == 9) {
			/* the marker is set: the repair question opens
			 * before anything is read */
			repair_open = 1;
		} else if (rc == 2 && stop_retry_wanted()) {
			/* not mounted and not the PC's: retry on the screen
			 * with the same bounded loop do_stop() uses, child
			 * mode too (remounting is not starting a transfer) */
			retry_stop = 1;
		} else if (rc == 2 && share_mounted()) {
			/* the check mounted X7DATA itself: main() reads the
			 * lists below, no retry and no toast */
		} else if (rc > 1 || rc < 0) {
			set_toast(T("X7DATA could not be mounted again"));
		}
	}
	pc_has = 0;
	/* the first frontend start since boot (the marker is in the /run
	 * tmpfs, gone at the next boot) */
	path_of(p, sizeof(p), STARTED);
	startup_first = access(p, F_OK) != 0;
	if (startup_first) {
		fd = open(p, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
		if (fd >= 0) {
			if (write(fd, "1\n", 2) < 0) {
				/* (only the next start's rule) */
			}
			close(fd);
		}
	}
	cable = read_cable();
	cable_at = now_ms();
	if (cable == CB_OUT)
		out_since = cable_at;
	else if (cable == CB_UP && ux == UX_IDLE)
		startup_plug = 1;
	ulog("usb cable: at start-up '%s' (up=%lld.%lld)",
	     cable_raw[0] ? cable_raw : "no controller", cable_at / 1000,
	     cable_at % 1000 / 100);
	snprintf(cable_last_raw, sizeof(cable_last_raw), "%s", cable_raw);
	if (retry_stop) {
		go_on();
		stop_ejected_retry();
	}
}

/* The settings file was read (or read again): keep the boot partition's
 * usb_connect mirror in step with sysconf (a card saved by a build before
 * the mirror, a /boot replaced since, or the key gone again). Only a read
 * that really came from a mounted X7DATA may change the mirror: when the
 * card is not mounted or the settings file could not be read whole,
 * sysconf's empty store is no evidence the key is gone, and removing a
 * standing Charge only would fail open. */
void usbx_settings_loaded(void)
{
	const char *v;
	char cur[16];

	if (!sysconf_loaded() || !share_mounted())
		return;
	v = sysconf_get(SC_USB_CONNECT, NULL);
	if (!v) {
		devopts_set_usb_connect(NULL);
		return;
	}
	if (!devopts_usb_connect(cur, sizeof(cur)) || strcmp(cur, v))
		devopts_set_usb_connect(v);
}

/* Settings > System > Transfer files: start it by hand, independent of
 * the cable detection; the same gates and path as the dialog's start */
void usbx_manual(void)
{
	char why[260];

	if (ux != UX_IDLE)
		return;
	if (sec_child_on()) {
		ulog("usb transfer: Transfer files row refused: child mode");
		set_toast(T("Transfer files could not start"));
		return;
	}
	if (plug_blocked(why, sizeof(why))) {
		/* the row is only on a resting page, never beside a game,
		 * app, panel or dialog */
		ulog("usb transfer: Transfer files row refused: %s", why);
		set_toast(T("Transfer files could not start"));
		return;
	}
	if (plug_pending) {
		ulog("usb cable: pending cancelled: Transfer files chosen "
		     "by hand");
		plug_pending = 0;
	}
	ulog("usb transfer: Transfer files row: starting by hand");
	do_start();
	if (ux >= UX_ON && cable == CB_UP)
		conn_acted = 1;
}

/* -------------------------------------------------------------- the keys */

int usbx_key(int k)
{
	if (ux == UX_IDLE)
		return 0;
	switch (ux) {
	case UX_ASK:
		switch (dlg_key(&d_ask, k)) {
		case DLG_MOVED:
			ui_seq++;
			break;
		case DLG_SELECT:
			ask_pick(ask_kind[d_ask.pick]);
			break;
		case DLG_CANCEL:
			/* B: as it is, nothing run */
			ux = UX_IDLE;
			ui_seq++;
			break;
		}
		break;
	case UX_ON:
		if (k == K_B)
			conf_stop();
		break;
	case UX_STOP:
	case UX_LAUNCH:
		switch (dlg_key(&d_conf, k)) {
		case DLG_MOVED:
			ui_seq++;
			break;
		case DLG_PRESS:
			if (d_conf.pick == 1) {
				void (*go)(void) = ux == UX_LAUNCH ? held : NULL;

				do_stop(go);
			} else {
				ux = UX_ON;
				held = NULL;
				redraw();
			}
			break;
		case DLG_CANCEL:
			ux = UX_ON;
			held = NULL;
			redraw();
			break;
		}
		break;
	}
	return 1;
}

/* ------------------------------------------------------------ the drawing */

/* the drive the card is: a body, its label strip and its light, all about
 * the middle of the screen */
static void draw_drive(void)
{
	gfx_round_rect(280, 70, 80, 46, 8, C_ACCENT);
	gfx_round_rect(296, 82, 48, 8, 4, C_ONACC);
	gfx_circle(320, 104, 3.0f, C_ONACC);
}

void usbx_draw(void)
{
	static const char *const stop_l[] = { "B" };
	static const char *const stop_n[] = { N_("STOP") };
	const char *const *l, *const *n;
	int k;

	if (ux == UX_ASK) {
		dlg_draw(&d_ask);
		k = dlg_hints(&d_ask, &l, &n);
		draw_hints(l, n, k);
		return;
	}
	/* the whole screen is ours: no page, no box art, nothing of /share */
	gfx_fill(0, 0, 640, 480, C_BG);
	draw_drive();
	dlg_draw(&d_xfer);
	if (ux == UX_ON) {
		draw_hints(stop_l, stop_n, 1);
		return;
	}
	dlg_draw(&d_conf);
	k = dlg_hints(&d_conf, &l, &n);
	draw_hints(l, n, k);
}
