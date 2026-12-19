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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "app.h"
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
#include "main.h"
#include "security.h"
#include "storage.h"
#include "switcher.h"
#include "sysconf.h"
#include "thumb.h"
#include "ui.h"
#include "usbxfer.h"
#include "views.h"

#define XFER		"/usr/sbin/x7-usb-transfer"
#define UDC_STATE	"/sys/class/udc/*/state"
#define CABLE_MS	1000	/* the cable is looked at once a second */
#define STATUS_MS	500	/* the computer's hold on X7DATA, twice */
#define GAP_MS		4000	/* no frame for this long: a game ran or the
				   console slept, so a plug-in is not "seen" */
#define QUIET_MS	15000	/* the gadget changes with every command here,
				   and the computer sets it up again: its
				   state flaps, and that is no plug-in */
#define UNPLUG_MS	3000	/* "not attached" for this long ends a
				   transfer (the gadget's own change is
				   shorter) */
#define SLOW_MS		60000	/* start and stop sync and unmount a card */
#define QUICK_MS	5000

enum { UX_IDLE, UX_ASK, UX_ON, UX_STOP, UX_LAUNCH };
static int ux;

/* the udc's states (otg_now() of x7-hwmon reads the same file) */
enum { CB_NONE = -1, CB_OUT, CB_MID, CB_UP, CB_SUSP };
static int cable = CB_NONE;
static long long cable_at;	/* when the cable was last looked at */
static long long out_since;	/* since when it says "not attached" */
static long long quiet_until;
static long long status_at;
static int was_child;

/* x7-usb-transfer status */
enum { XS_UNKNOWN = -1, XS_OFF, XS_ON, XS_EJECTED, XS_BUSY };

/* the dialog's rows, in this order */
enum { ASK_FILES, ASK_DEBUG, ASK_CHARGE };

static struct dlg d_ask, d_xfer, d_conf;
static int ask_kind[3];
static char xfer_msg[400];
static void (*held)(void);	/* the launch the question is about */

/* ---------------------------------------------------- x7-usb-transfer */

/* x7-usb-transfer <arg>, waited for (ms at most): its exit status, -1 when
 * it could not run, hung (it is stopped then) or was killed. out gets its
 * first line. The test build runs the stand-in X7FE_FAKE_USBXFER, or
 * nothing: no cable program, nothing to say but "off". */
static int xfer_run(const char *arg, int ms, char *out, size_t n)
{
	const char *prog = XFER;
	int fd[2], rc;
	pid_t pid;

	if (out && n)
		out[0] = 0;
#ifdef X7_HEADLESS
	prog = getenv("X7FE_FAKE_USBXFER");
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
		execl(prog, prog, arg, (char *)NULL);
		_exit(127);
	}
	close(fd[1]);
	if (pid < 0) {
		close(fd[0]);
		return -1;
	}
	setpgid(pid, pid);
	rc = child_wait(pid, ms);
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
	fprintf(stderr, "x7fe: usbx %s -> %d\n", arg, rc);
#endif
	return rc;
}

/* a command that changes the gadget: the cable's state flaps for a while */
static int xfer_change(const char *arg, int ms)
{
	int rc = xfer_run(arg, ms, NULL, 0);

	quiet_until = now_ms() + QUIET_MS;
	return rc;
}

static int xfer_status(void)
{
	char out[32];

	if (xfer_run("status", QUICK_MS, out, sizeof(out)) != 0)
		return XS_UNKNOWN;
	if (!strcmp(out, "on"))
		return XS_ON;
	if (!strcmp(out, "ejected"))
		return XS_EJECTED;
	if (!strcmp(out, "off"))
		return XS_OFF;
	/* a start or stop at work (a frontend restarted under it): asked
	 * again later, nothing done meanwhile */
	if (!strcmp(out, "busy"))
		return XS_BUSY;
	return XS_UNKNOWN;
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
	if (!f)
		return CB_NONE;
	raw[0] = 0;
	if (!fgets(raw, sizeof(raw), f))
		raw[0] = 0;
	fclose(f);
	raw[strcspn(raw, "\r\n")] = 0;
	/* i18n: no */
	if (!strcmp(raw, "not attached"))
		return CB_OUT;
	if (!strcmp(raw, "configured"))
		return CB_UP;
	if (!strcmp(raw, "suspended"))
		return CB_SUSP;
	return CB_MID;
}

/* ------------------------------------------------------------ the screens */

static void redraw(void)
{
	ui_seq++;
	force_next_full = 1;
}

/* the line the console shows while a command is waited for, straight to the
 * screen: the frame loop is not running then (as open_system()'s) */
static void busy_frame(void)
{
	const char *s = T("Please wait...");
	int w = gfx_text_width(20, s) + 60;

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
	snprintf(xfer_msg, sizeof(xfer_msg), "%s\n%s",
		 T("X7DATA is on the computer as a USB drive."),
		 T("Copy your files to it, then eject it on the computer "
		   "when you are done."));
	dlg_begin(&d_xfer, T("Transfer files"), xfer_msg, DLG_NOANIM);
}

static void go_on(void)
{
	ux = UX_ON;
	out_since = 0;
	status_at = now_ms();
	held = NULL;
	build_xfer();
	redraw();
}

/* the computer has let go (or the cable is out, or Stop was answered):
 * X7DATA is taken back and mounted. go: what Continue asked for, started
 * once the card is back */
static void do_stop(void (*go)(void))
{
	int rc;

	held = NULL;
	busy_frame();
	rc = xfer_change("stop", SLOW_MS);
	switch (rc) {
	case 0:
	case 1:
		/* 1: mounted, but the computer did not close it cleanly: the
		 * repair is asked first, as after a power cut (the launch
		 * waits for another try) */
		ux = UX_IDLE;
		share_back(rc == 1);
		if (rc == 0 && go)
			go();
		return;
	case 2:
		/* not mounted: Home as with no X7DATA, not a list read from
		 * a card that is not there */
		ux = UX_IDLE;
		share_back(0);
		set_toast(T("X7DATA could not be mounted again"));
		return;
	case 3:
		set_toast(T("The computer still has X7DATA. Eject it there "
			    "first."));
		break;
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
	busy_frame();
	rc = xfer_change("start", SLOW_MS);
	if (rc == 0) {
		go_on();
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
		return;
	}
	/* 2 in use here, 3 child mode, 4 no X7DATA to give, 5 the computer
	 * refused the drive (mounted here again), 7 another one at work.
	 * 2 may also be a check of X7DATA started meanwhile that let go of it
	 * unmounted: stop mounts it again (and does nothing when it is) */
	if (rc == 2 && xs == XS_OFF)
		xfer_change("stop", SLOW_MS);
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
	if (kind == ASK_FILES)
		do_start();
	else
		xfer_change(kind == ASK_DEBUG ? "debug" : "charge", QUICK_MS);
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

/* a computer set the console up (the first "configured" since it was out
 * or in between): on Home, with nothing else open, the question */
static void plugged(void)
{
	if (state != ST_HOME || panel || repair_open || switcher_is_open() ||
	    ginfo_is_open() || ux != UX_IDLE || sec_child_on())
		return;
	ask_open();
}

static void cable_tick(long long t)
{
	int s, was, fresh;

	if (cable_at && t - cable_at < CABLE_MS)
		return;
	/* the first look, or a long time since the last (a game ran, the
	 * console slept): what changed meanwhile was not seen on Home */
	fresh = !cable_at || t - cable_at > GAP_MS;
	cable_at = t;
	s = read_cable();
	if (s == CB_NONE)
		return;
	was = cable;
	cable = s;
	if (s == CB_OUT) {
		if (!out_since)
			out_since = t;
		/* once, when it goes out: the charge-only mode ends, and the
		 * question of a cable that is not there closes */
		if (was != CB_OUT && was != CB_NONE) {
			xfer_run("unplugged", QUICK_MS, NULL, 0);
			if (ux == UX_ASK) {
				ux = UX_IDLE;
				ui_seq++;
			}
		}
		return;
	}
	out_since = 0;
	if (s == CB_UP && was != CB_UP && was != CB_SUSP && was != CB_NONE &&
	    !fresh && t >= quiet_until)
		plugged();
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
	if (out_since && t - out_since >= UNPLUG_MS) {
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
	hold_tick(t);
}

void usbx_init(void)
{
	int xs = xfer_status();

	was_child = sec_child_on();
	if ((xs == XS_ON && !was_child) || xs == XS_BUSY) {
		/* busy: a start or stop of the frontend before this one
		 * still runs - the screen waits for it (hold_tick) */
		go_on();
	} else if (xs == XS_ON || xs == XS_EJECTED) {
		int rc;

		/* the computer let go while the frontend was away, or child
		 * mode forbids it: X7DATA comes back before it is read (a
		 * "not closed cleanly" is main()'s own repair question) */
		rc = xfer_change("stop", SLOW_MS);
		if (rc > 1 || rc < 0)
			set_toast(T("X7DATA could not be mounted again"));
	}
	cable = read_cable();
	cable_at = now_ms();
	if (cable == CB_OUT)
		out_since = cable_at;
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
