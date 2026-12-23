// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * launch_fnhold - FN held in a game: the position is saved and the Game
 * Switcher follows. Also the file POWER saves by (/run/x7-power-resume) and
 * the switcher log.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifndef X7_HEADLESS
#include <linux/input.h>	/* EVIOCGKEY, BTN_MODE: the FN hold */
#include <sys/ioctl.h>
#endif

#include "app.h"
#include "frameclock.h"
#include "games.h"
#include "i18n.h"
#include "ingame.h"
#include "input.h"
#include "launch.h"
#include "launch_int.h"
#include "sysconf.h"

#define POSITION_TOOL	"/usr/libexec/x7-position"
#define POWER_RESUME	"/run/x7-power-resume"	/* x7-hwmon reads it on
						   POWER: folder, entry,
						   profile */
/* (how long FN is held alone in a game for the Game Switcher is the
 * setting SC_GS_HOLD_MS, 0.5 s to 5 s, 3 s by default) */
#define POS_SAVE_WAIT_MS 15000	/* x7-position's bounded wait */

/* ------------------------------------------- positions and the FN hold */

/* Run a tool to its end, at most timeout_ms (a card can hang): its exit
 * status, or -1 when it could not run or had to be killed. The test
 * build's clock is virtual: it steps it as the wait goes by, so a script
 * that hangs still reaches the end. */
static int run_tool(char *const argv[], int timeout_ms)
{
	long long end;
	pid_t pid;
	int st = 0, r;

	pid = fork();
	if (pid == 0) {
		sigset_t none;

		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGQUIT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		/* the wait loop holds signals back for ppoll(): the tool
		 * must not inherit that (its own SIGTERM, its save) */
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		execv(argv[0], argv);
		_exit(127);
	}
	if (pid < 0)
		return -1;
	end = now_ms() + timeout_ms;
	for (;;) {
		r = waitpid(pid, &st, WNOHANG);
		if (r == pid)
			break;
		if (r < 0 && errno != EINTR) {
			kill(pid, SIGKILL);
			while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
				;
			return -1;
		}
		if (now_ms() >= end) {
			fprintf(stderr, "x7-frontend: a tool did not end in "
				"%d s: killed\n", timeout_ms / 1000);
			kill(pid, SIGKILL);
			while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
				;
			return -1;
		}
#ifdef X7_HEADLESS
		vm_now += 100;	/* the 100 ms below, on the script's clock */
#endif
		usleep(100000);
	}
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* The profile the running game belongs to: child mode on at its launch is
 * "child", else "main" (the emulators keep a child''s saves and states
 * apart, so a position is the profile''s own: docs/GAME-SWITCHER.md). */
char game_profile[8] = "main";

/* x7-position save --profile P <folder> <entry>: the state (slot
 * X7EMU_POS_SLOT) and the picture, written by the one writer of a position.
 * 0 saved, else not (the game goes on). */
static int position_save(const char *folder, const char *entry)
{
	const char *tool = POSITION_TOOL;
	char *argv[8];

#ifdef X7_HEADLESS
	/* the test''s stand-in, which records what it was given */
	if (getenv("X7FE_FAKE_POSITION"))
		tool = getenv("X7FE_FAKE_POSITION");
#endif
	argv[0] = (char *)tool;
	argv[1] = (char *)"save";
	argv[2] = (char *)"--profile";
	argv[3] = game_profile;
	argv[4] = (char *)folder;
	argv[5] = (char *)entry;
	argv[6] = NULL;
	return run_tool(argv, POS_SAVE_WAIT_MS);
}

/* /run/x7-power-resume: what x7-hwmon saves on POWER while the game runs
 * (folder line 1, entry line 2, profile line 3). Written whole by a
 * rename, as the state file; a name with a line break in it cannot be said
 * in lines. It is there only while a game that can be resumed runs and
 * nothing holds it: not while the FN menu is up (the game is stopped then,
 * and POWER must not wait for it - power_resume_hide), not before a start
 * (end_orphans), not for an app, and not while a saved place or the
 * time's-up state is still to be loaded (res_hold): a save then would write
 * slot 99 over the place. */
/* x7-position and x7-hwmon take a folder or entry of 255 bytes at most */
#define RESUME_NAME_MAX	255
static char res_folder[RESUME_NAME_MAX + 1], res_entry[G_ENTRY_MAX];
static char res_profile[8];
static int res_set;		/* the file is wanted while the game runs */
static int res_hold;		/* ...but a load is still to come */

static void power_resume_file(void)
{
	char path[600], tmp[620];
	FILE *f;
	int ok;

	if (res_hold)
		return;
	path_of(path, sizeof(path), POWER_RESUME);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "we");
	if (!f)
		return;
	ok = fprintf(f, "%s\n%s\n%s\n", res_folder, res_entry,
		     res_profile) > 0 &&
	     !fflush(f) && !fsync(fileno(f));
	if (fclose(f))
		ok = 0;
	if (!ok || rename(tmp, path))
		unlink(tmp);
}

/* hold: a load is pending, power_resume_settled() publishes the file */
void power_resume_write(const char *folder, const char *entry,
			       const char *profile, int hold)
{
	res_set = 0;
	res_hold = hold;
	if (strpbrk(folder, "\r\n") || strpbrk(entry, "\r\n") ||
	    strlen(folder) > RESUME_NAME_MAX ||
	    strlen(entry) > RESUME_NAME_MAX)
		return;
	snprintf(res_folder, sizeof(res_folder), "%s", folder);
	snprintf(res_entry, sizeof(res_entry), "%s", entry);
	snprintf(res_profile, sizeof(res_profile), "%s", profile);
	res_set = 1;
	power_resume_file();
}

/* the FN menu is up: the file goes, so a POWER press then saves nothing and
 * waits for nothing; power_resume_show() puts it back */
void power_resume_hide(void)
{
	char path[600];

	path_of(path, sizeof(path), POWER_RESUME);
	unlink(path);
}

void power_resume_show(void)
{
	if (res_set)
		power_resume_file();
}

void power_resume_settled(void)
{
	if (!res_hold)
		return;
	res_hold = 0;
	power_resume_show();
}

void power_resume_clear(void)
{
	res_set = 0;
	res_hold = 0;
	power_resume_hide();
}
/* ------------------------------------------------------ the switcher log */

/* The frontend's stderr is on tty1, under the picture: what the FN hold does
 * - or why it does not - would be lost. One line per event is appended to
 * SW_LOG (X7DATA), which x7-position, x7-hwmon and x7-bugreport use too
 * (docs/GAME-SWITCHER.md, "The log"). Bounded: past SW_LOG_MAX the file is
 * cut to its last SW_LOG_KEEP bytes. Every failure is ignored: a card that is
 * read-only or full must cost nothing. */
#define SW_LOG		"/share/system/logs/switcher.log"
#define SW_LOG_MAX	(48 * 1024)
#define SW_LOG_KEEP	(32 * 1024)

static void swlog_trim(const char *path)
{
	char tmp[640], *buf;
	struct stat st;
	size_t skip;
	ssize_t n;
	int in, out;

	in = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (in < 0)
		return;
	if (fstat(in, &st) || st.st_size <= SW_LOG_MAX ||
	    !(buf = malloc(SW_LOG_KEEP))) {
		close(in);
		return;
	}
	n = pread(in, buf, SW_LOG_KEEP, st.st_size - SW_LOG_KEEP);
	close(in);
	if (n > 0) {
		/* from the first whole line */
		for (skip = 0; skip < (size_t)n && buf[skip] != '\n'; skip++)
			;
		skip = skip < (size_t)n ? skip + 1 : 0;
		snprintf(tmp, sizeof(tmp), "%s.tmp", path);
		out = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW |
			   O_CLOEXEC, 0644);
		if (out >= 0) {
			if (write(out, buf + skip, (size_t)n - skip) !=
			    (ssize_t)((size_t)n - skip) ||
			    rename(tmp, path))
				unlink(tmp);
			close(out);
		}
	}
	free(buf);
}

static int vswlog(const char *fmt, va_list ap)
{
	char path[600], line[600];
	struct timespec up;
	struct tm tm;
	time_t t = time(NULL);
	struct stat st;
	int fd, n, len;

	clock_gettime(CLOCK_MONOTONIC, &up);
	localtime_r(&t, &tm);
	n = snprintf(line, sizeof(line),
		     "%04d-%02d-%02d %02d:%02d:%02d up=%ld.%ld frontend: ",
		     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
		     tm.tm_hour, tm.tm_min, tm.tm_sec,
		     (long)up.tv_sec, (long)(up.tv_nsec / 100000000));
	if (n < 0 || (size_t)n >= sizeof(line) - 2)
		return 0;
	vsnprintf(line + n, sizeof(line) - (size_t)n - 1, fmt, ap);
	len = (int)strlen(line);
	line[len++] = '\n';
	path_of(path, sizeof(path), SW_LOG);
	fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW |
		  O_CLOEXEC, 0644);
	if (fd < 0 && errno == ENOENT) {
		char dir[600], *slash;

		snprintf(dir, sizeof(dir), "%s", path);
		slash = strrchr(dir, '/');
		if (slash) {
			*slash = 0;
			mkdir(dir, 0755);
		}
		fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW |
			  O_CLOEXEC, 0644);
	}
	if (fd < 0)
		return 0;
	if (write(fd, line, (size_t)len) != (ssize_t)len) {
		/* full or read-only: the caller keeps the line for later */
		close(fd);
		return 0;
	}
	if (fstat(fd, &st) == 0 && st.st_size > SW_LOG_MAX)
		swlog_trim(path);
	close(fd);
#ifdef X7_HEADLESS
	/* the test build has no X7DATA log to read back: the checks read
	 * this line, once it is really in the file */
	line[len - 1] = 0;
	fprintf(stderr, "x7fe: log %s\n", line + n);
#endif
	return 1;
}

void swlog(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	(void)vswlog(fmt, ap);
	va_end(ap);
}

/* the same line for the other files of the frontend (usbxfer.c's cable and
 * transfer lines): "<date> up=<s> frontend: <text>" in the switcher log.
 * 1 when it was written, 0 when not. */
int fe_log(const char *fmt, ...)
{
	va_list ap;
	int ok;

	va_start(ap, fmt);
	ok = vswlog(fmt, ap);
	va_end(ap);
	return ok;
}

/* ------------------------------------------------------------ FN, held */

/* What the kernel's key bitmaps of the watched devices say, for the log (and
 * as a second opinion on "FN is down"): the device with BTN_MODE set, and
 * the first other key set anywhere. */
#ifndef X7_HEADLESS
struct fn_scan {
	int fn;
	char fn_dev[64];
	int other;		/* a key other than FN is down on some device */
	int ocode;
	char odev[64];
};

static void fn_scan(struct fn_scan *s)
{
	memset(s, 0, sizeof(*s));
	{
		struct pollfd fds[WATCH_MAX];
		unsigned char keys[(KEY_MAX + 8) / 8];
		int i, n = watch_fds(fds, WATCH_MAX), b;

		for (i = 0; i < n; i++) {
			char name[64] = "?";

			if (fds[i].fd < 0 ||
			    ioctl(fds[i].fd, EVIOCGKEY(sizeof(keys)), keys))
				continue;
			for (b = 0; b <= KEY_MAX; b++) {
				if (!(keys[b / 8] & (1 << (b % 8))))
					continue;
				ioctl(fds[i].fd, EVIOCGNAME(sizeof(name)), name);
				if (b == BTN_MODE && !s->fn) {
					s->fn = 1;
					snprintf(s->fn_dev, sizeof(s->fn_dev),
						 "%s", name);
				} else if (b != BTN_MODE && !s->other) {
					s->other = 1;
					s->ocode = b;
					snprintf(s->odev, sizeof(s->odev),
						 "%s", name);
				}
			}
		}
	}
}
#endif

/* Is FN held right now, and is another button held with it?
 * The events say it (input.c reads them for the tap too, which is proven on
 * the console): FN went down and nothing else was pressed since. The key
 * bitmap (EVIOCGKEY) is only a second opinion for "FN is down" - it is
 * what a device rescan loses - and never says "another key": a bit stuck
 * on some device must not make the hold impossible. A button already held
 * when FN goes down is not seen, as a tap never saw it either. */
static int fn_held(int *other)
{
#ifdef X7_HEADLESS
	*other = script_fn_other;
	return script_fn;
#else
	struct fn_scan sc;
	long long since;
	int down, eother, code;
	const char *dev;

	fn_scan(&sc);
	watch_fn_info(&down, &eother, &since, &code, &dev);
	*other = eother;
	return down || sc.fn;
#endif
}

/* One line of what both sources say, for the log */
static void fn_describe(char *buf, size_t n)
{
#ifdef X7_HEADLESS
	snprintf(buf, n, "script: fn=%d other=%d", script_fn, script_fn_other);
#else
	struct fn_scan sc;
	long long since;
	int down, eother, code;
	const char *dev;

	fn_scan(&sc);
	watch_fn_info(&down, &eother, &since, &code, &dev);
	/* which key it was is not logged: the log goes into bug reports */
	snprintf(buf, n, "events: fn_down=%d other=%d(on '%s'); "
		 "key state: fn on '%s', other %d(on '%s')",
		 down, eother, eother ? dev : "",
		 sc.fn ? sc.fn_dev : "-", sc.other,
		 sc.other ? sc.odev : "");
#endif
}

/* the devices the game is watched with, once per game */
void swlog_devices(void)
{
#ifndef X7_HEADLESS
	struct pollfd fds[WATCH_MAX];
	char list[400] = "";
	int i, n = watch_fds(fds, WATCH_MAX);
	size_t o = 0;

	for (i = 0; i < n && o < sizeof(list) - 80; i++) {
		unsigned long keys[(KEY_MAX + 8 * sizeof(long)) /
				   (8 * sizeof(long))];
		char name[64] = "?";
		int fn = 0;

		if (fds[i].fd < 0)
			continue;
		ioctl(fds[i].fd, EVIOCGNAME(sizeof(name)), name);
		memset(keys, 0, sizeof(keys));
		if (ioctl(fds[i].fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0)
			fn = (keys[BTN_MODE / (8 * sizeof(long))] >>
			      (BTN_MODE % (8 * sizeof(long)))) & 1;
		/* i18n: no */
		o += (size_t)snprintf(list + o, sizeof(list) - o, "%s'%s'%s",
				      o ? ", " : "", name, fn ? " (FN)" : "");
	}
	swlog("watching %d device(s): %s", n, list);
#endif
}

#define HL_DOWN		1
#define HL_OTHER	2
#define HL_WHY		4

/* One loop: FN held alone for the set time in a game saves the position,
 * ends the game as Exit Game does and opens the switcher on the way back.
 * A tap is input.c's (the menu); anything else held with FN cancels it, and
 * so does a failure: the game goes on. Every step is in the switcher log. */
void fn_hold_tick(struct fn_hold *h, struct game *g, struct play *p,
			 const char *folder, const char *entry)
{
	int other, held = fn_held(&other);
	const char *why = NULL;
	long long t0;
	int rc, hold_ms;

	if (held && !(h->logged & HL_DOWN)) {
		char d[320];

		h->logged |= HL_DOWN;
		h->t_down = now_ms();
		fn_describe(d, sizeof(d));
		swlog("FN down. %s", d);
	}
	/* FN, VOL+ for the brightness, VOL+ let go: the press stays void until
	 * FN itself is let go, or the timer would start again and end the game
	 * (easy at 0.5 s). The events forget the other key at a rescan too */
	if (held && other)
		h->voided = 1;
	if (held && h->voided)
		other = 1;
	if (held && other && !(h->logged & HL_OTHER)) {
		char d[320];

		h->logged |= HL_OTHER;
		fn_describe(d, sizeof(d));
		swlog("FN with another key: this is no hold. %s", d);
	}
	if (p->over_at)
		why = "the play-time limit is up";
	else if (p->standby)
		why = "the console is in standby";
	else if (g->term_sent)
		why = "the game is already ending";
	else if (quit_sig)
		why = "the console is going down";
	if (held && !other && why && !(h->logged & HL_WHY)) {
		h->logged |= HL_WHY;
		swlog("FN held but not acted on: %s", why);
	}
	if (!held || other || why) {
		h->on = 0;
		h->since = 0;
		if (!held) {
			if (h->logged & HL_DOWN)
				swlog("FN up after %lld ms%s", now_ms() - h->t_down,
				      h->done ? " (the hold had acted)" :
				      " (shorter than the hold time: no hold)");
			h->done = 0;
			h->logged = 0;
			h->voided = 0;
		}
		return;
	}
	if (h->done)
		return;
	if (!h->on) {
		h->on = 1;
		h->since = now_ms();
		return;
	}
	hold_ms = sysconf_gs_hold_ms();
	if (now_ms() - h->since < hold_ms)
		return;
	h->done = 1;
	swlog("FN held alone for %d ms: the hold is complete (game %s / %s, "
	      "app=%d, Game Switcher setting %s)", hold_ms,
	      folder ? folder : "(none)", entry ? entry : "(none)",
	      g->app != 0, sysconf_get_bool(SC_GAME_SWITCHER, 1) ? "on" : "off");
	if (!folder || !entry) {
		swlog("skipped: this game has no folder/entry to keep a "
		      "position under");
		return;
	}
	if (g->app) {
		swlog("skipped: an app has no state to save");
		return;
	}
	if (!sysconf_get_bool(SC_GAME_SWITCHER, 1)) {
		swlog("skipped: the Game Switcher setting is off");
		return;
	}
	if (getenv("X7FE_SAFE")) {
		/* slot 99 would be saved over the place never loaded */
		swlog("skipped: a safe start saves no position");
		g->notice = T("Safe start: settings and game positions are "
			      "not saved");
		return;
	}
	if (!p->resumed || p->pos_pending) {
		/* slot 99 would be saved over a place not yet loaded. The
		 * FN menu says so: nothing else of ours shows over a game,
		 * and Exit Game is there if the emulator never gets ready */
		swlog("skipped: the saved place is not loaded yet");
		g->notice = T("The game can't take commands yet.");
		return;
	}
	t0 = now_ms();
	rc = position_save(folder, entry);
	swlog("x7-position save %s %s (profile %s): exit %d after %lld ms "
	      "(0 saved, 1 it failed - its own line says why, 2 usage, "
	      "127 could not be run, -1 killed after %d s)", folder, entry,
	      game_profile, rc, now_ms() - t0, POS_SAVE_WAIT_MS / 1000);
	if (rc) {
		/* The save is the only copy of this session's progress: a
		 * card full or a write error must never be turned into a
		 * quit, boot resume or not. Say why and keep playing. */
		fprintf(stderr, "x7-frontend: the position was not saved: "
			"the game goes on\n");
		/* said by the FN menu, as a refusal above: a toast of ours
		 * is not drawn over a running game */
		g->notice = T("Could not save the position: the game goes on");
		return;
	} else
		p->saved = 1;		/* a fresh position: no older mark to keep */
	game_check(g);
	if (g->exited) {
		swlog("the game had ended meanwhile: no switcher");
		return;
	}
	switcher_after_game = 1;
	snprintf(switcher_folder, sizeof(switcher_folder), "%s", folder);
	snprintf(switcher_entry, sizeof(switcher_entry), "%s", entry);
	swlog("the game is asked to quit (SIGTERM, as Exit Game); the "
	      "switcher follows");
	game_quit(g);		/* as Exit Game: one SIGTERM, its save */
}

/* The menu was up: FN's presses in it are the menu's, not a hold. One still
 * held when it closes (Continue) starts nothing. */
void fn_hold_after_menu(struct fn_hold *h)
{
	int other;

	h->on = 0;
	h->since = 0;
	h->done = fn_held(&other);
}
