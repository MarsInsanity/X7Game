// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * launch_play - while the game or the app runs: waiting for it, the play
 * time and its limit, and the saved place that is loaded once the emulator
 * is up. All that launch says to the emulator is said here.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef X7_HEADLESS
#include <sys/prctl.h>
#endif
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "display.h"
#include "fb.h"
#include "frame.h"
#include "games.h"
#include "gfx.h"
#include "ingame.h"
#include "input.h"
#include "launch.h"
#include "launch_int.h"
#include "main.h"
#include "memstat.h"
#include "pinpick.h"
#include "positions.h"
#include "security.h"
#include "sysconf.h"
#include "x7emu.h"

/* ------------------------------------------------- while the game runs */

#ifdef X7_HEADLESS
pid_t fake_pid;		/* the stand-in game */
/* the FN hold the script plays: !fnhold (FN down, alone), !fnother (a
 * button pressed with it), !fnclear (that button let go), !fnrelease
 * (fn_held() in launch_fnhold.c), !fnlate (FN is let go, but the game takes
 * all the time for 5 s: 1 it begins, 2 the let-go waits to be read) */
int script_fn, script_fn_other, script_fn_late;

/* the tokens the test script sends while it runs */
void script_game(const char *token)
{
	char path[64], line[128];
	FILE *f;

	if (token[0] == 's') {
		fb_overlay_snapshot(token + 1);
		/* said as script_snapshot() says it (rtlcheck.py's traces) */
		fprintf(stderr, "x7fe: snapshot %s missing=%d\n", token + 1,
			gfx_missing);
		gfx_missing = 0;
	} else if (!strcmp(token, "!stop")) {	/* someone else stops it */
		kill(fake_pid, SIGSTOP);
	} else if (!strcmp(token, "!poweroff")) {	/* S90x7games */
		kill(fake_pid, SIGTERM);
		kill(fake_pid, SIGCONT);
	} else if (!strcmp(token, "!abort")) {	/* we crash */
		prctl(PR_SET_DUMPABLE, 0);	/* no core to clean up */
		abort();
	} else if (!strcmp(token, "!segv")) {
		prctl(PR_SET_DUMPABLE, 0);
		raise(SIGSEGV);
	} else if (!strcmp(token, "!sig")) {	/* do we catch SIGABRT? */
		f = fopen("/proc/self/status", "re");
		while (f && fgets(line, sizeof(line), f))
			if (!strncmp(line, "SigCgt:", 7))
				fprintf(stderr, "x7fe: game catches-abort %d\n",
					(int)(strtoull(line + 7, NULL, 16) >>
					      (SIGABRT - 1)) & 1);
		if (f)
			fclose(f);
	} else if (!strcmp(token, "!kill")) {	/* it dies */
		kill(fake_pid, SIGKILL);
	} else if (!strcmp(token, "!term")) {	/* the power-off script */
		kill(fake_pid, SIGTERM);
	} else if (!strcmp(token, "!cont")) {	/* someone lets it go on */
		kill(fake_pid, SIGCONT);
	} else if (!strcmp(token, "!quit")) {	/* we are asked to stop */
		raise(SIGTERM);
	} else if (!strcmp(token, "!state")) {	/* running or stopped? */
		snprintf(path, sizeof(path), "/proc/%d/status", (int)fake_pid);
		f = fopen(path, "re");
		while (f && fgets(line, sizeof(line), f))
			if (!strncmp(line, "State:", 6))
				fprintf(stderr, "x7fe: game %s", line);
		if (f)
			fclose(f);
	} else if (!strcmp(token, "!fnhold")) {	/* FN down, alone */
		script_fn = 1;
		script_fn_other = 0;
	} else if (!strcmp(token, "!fnother")) {	/* a button with FN */
		script_fn_other = 1;
	} else if (!strcmp(token, "!fnclear")) {	/* ...let go again */
		script_fn_other = 0;
	} else if (!strcmp(token, "!fnrelease")) {
		script_fn = 0;
	} else if (!strcmp(token, "!fnlate")) {
		script_fn_late = 1;
	}
}
#endif

/* nothing to do: a SIGCHLD only has to end ppoll() */
static void on_child(int sig)
{
	(void)sig;
}

/* ------------------------------ the play time (security.h, SECURITY.md 5) */

#define POWER_OFF_MARK	"/run/x7-power-off"	/* x7-hwmon: switching off */
#define RESUME_WAIT_MS	30000	/* how long the resume's load waits for an
				   emulator that has described itself to take
				   commands */

int time_up;		/* the allowance ran out in the last game or
				   app: the lock screen, not the page */
static int after_lock;		/* the state the play-time lock gives back */

/* One whole line to the emulator's command FIFO, the channel ingame.c's
 * menu uses (x7emu.h). The test build's stand-in game may have none. 0
 * sent, -1 not */
static int emu_send(const char *line)
{
	char path[600];
	int r;

	path_of(path, sizeof(path), X7EMU_CMD);
	r = x7emu_send(path, line, 0);
#ifdef X7_HEADLESS
	/* what the emulator took (a line not taken is tried again) */
	if (r == X7EMU_SENT)
		fprintf(stderr, "x7fe: t=%lld ms: to the emulator: %s",
			vm_now, line);
#endif
	return r == X7EMU_SENT ? 0 : -1;
}

/* The time's-up slot's file of the emulator that runs, from the state=
 * pattern of /run/x7-emu.info (ingame.c's x7_info_get is the one reader,
 * with the budget and CRLF handling), as this build finds it (path_of).
 * 0 ok, -1 no pattern yet or one that does not pass x7emu_state_path() */
static int limit_state_path(char *dst, size_t n)
{
	char file[600], pattern[600];

	if (x7_info_get("state=", pattern, sizeof(pattern)) ||
	    x7emu_state_path(file, sizeof(file), pattern, X7EMU_LIMIT_SLOT))
		return -1;
	path_of(dst, n, file);
	return 0;
}

/* Remove the time's-up slot's old file: path is a checked pattern's
 * (x7emu_state_pattern_ok(): under /share/ or /tmp/x7-system/, plain names)
 * as path_of() gives it. Below the data partition no link is followed (the
 * save folders are the games' to write: a port could put a link there); a
 * plain file or a link goes, nothing else. 0 removed or not there, -1 not */
static int unlink_state(const char *path)
{
	static const char *const roots[] = { "/share", "/tmp/x7-system" };
	char root[600], part[600];
	const char *p = NULL;
	size_t i, l;
	int fd = -1;

	for (i = 0; i < sizeof(roots) / sizeof(roots[0]) && !p; i++) {
		path_of(root, sizeof(root), roots[i]);
		l = strlen(root);
		if (!strncmp(path, root, l) && path[l] == '/')
			p = path + l + 1;
	}
	if (!p || (fd = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) < 0)
		return -1;
	for (;;) {
		const char *slash = strchr(p, '/');
		struct stat st;
		int nfd;

		l = slash ? (size_t)(slash - p) : strlen(p);
		if (!l || l >= sizeof(part)) {
			close(fd);
			return -1;
		}
		memcpy(part, p, l);
		part[l] = 0;
		if (!slash) {
			int rc = 0;

			/* a link itself goes (its target is not touched) */
			if (!fstatat(fd, part, &st, AT_SYMLINK_NOFOLLOW)) {
				rc = S_ISREG(st.st_mode) || S_ISLNK(st.st_mode) ?
				     unlinkat(fd, part, 0) : -1;
			}
			close(fd);
			return rc;
		}
		nfd = openat(fd, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW |
			     O_CLOEXEC);
		close(fd);
		if (nfd < 0)
			return errno == ENOENT ? 0 : -1;
		fd = nfd;
		p = slash + 1;
	}
}

/* The allowance ran out (5.5): the timer banner has gone out; a game saves
 * a state into the time's-up slot, then quits (play_tick() waits for the
 * file). Only the dedicated slot's old file is removed, so "the file is
 * there" then means "this save wrote it". An app has no state to keep: it
 * is asked to quit at once. */
static void limit_reached(struct play *p, struct game *g, long long now)
{
	char cmd[32];

	p->over_at = now > 0 ? now : 1;
	time_up = 1;
	fprintf(stderr, "x7-frontend: the play time is used up\n");
	if (!p->folder) {
		game_quit(g);
		return;
	}
	/* the place is not loaded yet: a save now would be of the game's
	 * start, and would replace it (or take the state that waits) */
	if (p->pos_pending ||
	    (!p->resumed && sec_resume_pending(p->folder, p->entry))) {
		p->state[0] = 0;
		return;
	}
	if (limit_state_path(p->state, sizeof(p->state))) {
		p->state[0] = 0;	/* no pattern: the banner, then out */
		return;
	}
	if (unlink_state(p->state))
		fprintf(stderr, "x7-frontend: the time's-up slot's old file "
			"was left (a link or no plain file): %s\n", p->state);
	snprintf(cmd, sizeof(cmd), "SAVE_STATE_SLOT %d\n",
		 X7EMU_LIMIT_SLOT);
	emu_send(cmd);
}

/* The time's-up save is on its way: out once the file is there and the
 * banner had its time, or when the wait is over (a save that does not
 * confirm still ends the game: the one SIGTERM still flushes the SRAM) */
static void limit_wait(struct play *p, struct game *g, long long now)
{
	int r;

	if (!p->state[0]) {
		if (now - p->over_at >= SEC_LIMIT_BANNER_MS)
			game_quit(g);
		return;
	}
	r = sec_wait_state(p->state, p->over_at, now);
	if (r == 0 || (r == 1 && now - p->over_at < SEC_LIMIT_BANNER_MS))
		return;
	if (r == 1)
		sec_resume_note(p->folder, p->entry, p->state);
	else
		fprintf(stderr, "x7-frontend: the time's-up state did not "
			"appear: %s\n", p->state);
	game_quit(g);
}

/* The place gets the ".stale" mark, written through to the card: the
 * switcher still offers it, a plain start and the boot resume leave its
 * state 99 alone (it may be older than the in-game saves by then). What
 * cannot be marked is dropped (positions_drop_unmarked()). */
static void place_mark_older(struct play *p, const struct position_id *id)
{
	struct position_id left;

	/* (a slow card can answer twice) */
	if (!positions_mark_stale(p->folder, p->entry, id) ||
	    !positions_mark_stale(p->folder, p->entry, id))
		return;
	positions_drop_unmarked(p->folder, p->entry, id);
	/* a record that has its mark stays (positions.c): the switcher can
	 * still go back to it */
	p->pos_dropped = positions_record_id(p->folder, p->entry, &left) != 0;
	swlog("could not mark %s %s as older: the mark was not written; %s",
	      p->folder, p->entry, p->pos_dropped ?
	      "no record of it can be read now" : "a record is still there");
}

/* The state the time ran out on, loaded once (5.5): when the emulator
 * says where its states go and takes commands. Its slot file must be the
 * one noted (a /run/x7-emu.info left from before is another game's, or
 * says nothing yet). The record goes whether or not the load works: a
 * state that cannot be read is not tried at every start.
 *
 * A position picked in the switcher (launch_position) is slot X7EMU_POS_SLOT:
 * nothing in a record to check, so it is sent as soon as the emulator
 * takes commands; if it never does, the game runs from its start. */
/* An emulator writes its description only once its own start is over:
 * PCSX4All after the BIOS boot and the disc load, at the same point as
 * write_status_files(). A LOAD_STATE_SLOT sent before that is consumed by
 * the pad poll inside psxExecuteBios(); LoadState() there leaves the BIOS
 * waiting for the shell PC forever, so main() never reaches that write and
 * the game never describes itself. Do not send a load until the file is
 * there, however long that takes (a Neo Geo game's first start is over a
 * minute, and the menu's and standby's time pass too): giving up would let
 * the next FN hold or POWER save over a place that was never loaded. */
static int emu_info_ready(void)
{
	char path[600];

	path_of(path, sizeof(path), X7EMU_INFO);
	return access(path, F_OK) == 0;
}

static void resume_tick(struct play *p, long long now)
{
	char want[600], cmd[32];

	if (!p->resumed && !sec_resume_pending(p->folder, p->entry))
		p->resumed = 1;
	if (p->resumed && !p->pos_pending)
		return;
	if (!emu_info_ready()) {
		p->info_at = 0;
		if (!p->info_late && now - p->started >= RESUME_WAIT_MS) {
			p->info_late = 1;
			fprintf(stderr, "x7-frontend: no emulator info after "
				"%d ms: the saved place waits for it\n",
				RESUME_WAIT_MS);
		}
		return;
	}
	if (!p->info_at)
		p->info_at = now > 0 ? now : 1;
	if (!p->resumed) {
		snprintf(cmd, sizeof(cmd), "LOAD_STATE_SLOT %d\n",
			 X7EMU_LIMIT_SLOT);
		if (!limit_state_path(want, sizeof(want)) &&
		    !strcmp(want, sec_resume_state()) && !emu_send(cmd)) {
			p->resumed = 1;
			/* the time's-up state is the newer: a position of
			 * this game is behind it, and is dropped (also one
			 * still waiting to be loaded) */
			p->pos_pending = 0;
			positions_clear(p->folder, p->entry);
			/* the note goes last, and POWER may save from just
			 * before: cut off in between, it is loaded again */
			power_resume_settled();
			sec_resume_done(p->folder, p->entry);
		} else if (now - p->info_at >= RESUME_WAIT_MS) {
			fprintf(stderr, "x7-frontend: the time's-up state was not "
				"loaded: the emulator did not take it\n");
			sec_resume_done(p->folder, p->entry);
			p->resumed = 1;
		}
	}
	/* after the play-time state is settled: when a switcher pick or the
	 * boot resume has both pending, the play-time one is loaded and the
	 * position dropped above - the newer state wins, deterministically,
	 * not by which line the emulator happened to take second */
	if (p->pos_pending && p->resumed) {
		snprintf(cmd, sizeof(cmd), "LOAD_STATE_SLOT %d\n",
			 X7EMU_POS_SLOT);
		if (!emu_send(cmd)) {
			p->pos_pending = 0;
			/* The place is used once: marked older now, so a plain
			 * start or the boot resume cannot load it over newer
			 * saves, and not when the game ends (a crash or a flat
			 * battery never gets there). The record and picture
			 * stay for the switcher: a game may leave through its
			 * own menu with no fresh save, and the load may be cut
			 * off by a power-off. The next FN hold or POWER writes
			 * a fresh one. No identity to check: nothing could
			 * save over it before this */
			place_mark_older(p, NULL);
		} else if (now - p->info_at >= RESUME_WAIT_MS) {
			fprintf(stderr, "x7-frontend: the position was not loaded: "
				"the emulator did not take it\n");
			p->pos_pending = 0;
			p->pos_given_up = 1;
			/* the game runs from its start: what is saved in it
			 * from now on is newer than the place */
			place_mark_older(p, NULL);
		}
	}
}

/* x7-hwmon is switching the console off: the games end */
static int power_going_off(void)
{
	char path[600];

	path_of(path, sizeof(path), POWER_OFF_MARK);
	return access(path, F_OK) == 0;
}

/* about twice a second while it runs: the count, the warnings as the
 * emulator's timer banner (5.4), the limit, the resume. x7-hwmon's standby
 * (its state file) holds the count: a game stopped in standby is not
 * played (5.1) - what came before it counts, the standby does not */
static void play_tick(struct play *p, struct game *g)
{
	long long now = now_ms();
	int events, sb;

	display_refresh();
	sb = display_in_standby();
	if (!sb && p->standby) {
		p->standby = 0;
		sec_play_hold(0, now);
	}
	events = sec_play_tick(now);
	if (sb && !p->standby) {
		p->standby = 1;
		sec_play_hold(1, now);
	}

	/* a warning due at the launch (little time left) comes before the
	 * emulator listens: it is sent again until it is taken; a newer
	 * one replaces it */
	sec_play_banner(p->banner, sizeof(p->banner), events);
	if (p->banner[0] && !emu_send(p->banner))
		p->banner[0] = 0;
	if ((events & SEC_OVER) && !p->over_at)
		limit_reached(p, g, now);
	if (p->over_at && !g->term_sent)
		limit_wait(p, g, now);
	/* a game on its way out takes no load: it would be used up and lost */
	if (!p->over_at && !g->term_sent && !power_going_off())
		resume_tick(p, now);
	/* nothing left to load: POWER may save over slot 99 from here */
	if (p->resumed && !p->pos_pending)
		power_resume_settled();
}

/* the play-time lock is over: the parent's PIN and "New day" (pinpick.c)
 * lifted it - no waiting does. B does not end it: there is nothing behind
 * it */
static void play_lock_done(int ok, void *ctx)
{
	(void)ok;
	(void)ctx;
	state = after_lock;
	trans_t = 0;
	force_next_full = 1;
	ui_seq++;
}

/* after a game or an app the time ran out in: the lock screen (5.4);
 * back is the state it gives back */
void play_lock(int back)
{
	time_up = 0;
	after_lock = back;
	launch_msg[0] = 0;	/* the exit was ours */
	state = ST_LOCK;
	trans_t = 0;
	pinpick_lock_start(PP_LOCK_PLAY, play_lock_done, NULL);
	force_next_full = 1;
	clock_reset = 1;
}

/* The game's environment for child mode's saves (6.1): x7-launch takes
 * X7_SAVE_PROFILE=child to the separate folders. Outside child mode it is
 * not set at all, as before */
void save_profile_env(void)
{
	const char *p = sec_save_profile();

	if (*p)
		setenv("X7_SAVE_PROFILE", p, 1);
	else
		unsetenv("X7_SAVE_PROFILE");
}

/* Wait for the game, watching the buttons beside it for a tap of FN and
 * for FN held alone (the Game Switcher); returns its wait status. group: a
 * user app, whose x7-sandbox leads the process group the in-game menu stops
 * (struct game). folder and entry: the game's (its resume, position and
 * time's-up save), NULL for an app. position: load slot X7EMU_POS_SLOT once the
 * emulator is up. */
int wait_game(pid_t pid, const char *emu, int group, int app,
		     const char *folder, const char *entry, int position)
{
	struct game g = { .pid = pid, .emu = emu, .group = group,
			  .app = app, .folder = folder, .entry = entry };
	struct sigaction sa, old_sa;
	sigset_t block, old_mask;
	struct fn_hold hold;
	struct play p;
	struct position_id pos_id;
	int have_pos_id, fn, cut;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_child;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGCHLD, &sa, &old_sa);
	/* held back except inside ppoll(): a signal between looking and
	 * sleeping would otherwise not be seen until the next one */
	sigemptyset(&block);
	sigaddset(&block, SIGCHLD);
	sigaddset(&block, SIGTERM);
	sigaddset(&block, SIGHUP);
	sigprocmask(SIG_BLOCK, &block, &old_mask);
	g.wait_mask = old_mask;
	sigdelset(&g.wait_mask, SIGCHLD);
	sigdelset(&g.wait_mask, SIGTERM);
	sigdelset(&g.wait_mask, SIGHUP);

	/* the play time counts from the launch (docs/SECURITY.md 5.1);
	 * nothing is counted or written without an allowance in force */
	memset(&p, 0, sizeof(p));
	p.folder = folder;
	p.entry = entry;
	p.resumed = !folder || !entry;
	p.pos_pending = position && folder && entry;
	p.pos_given_up = place_left_out && folder && entry;
	/* remember the record we picked: a POWER save during this game
	 * replaces it (and writes boot-resume), and must not be marked older */
	have_pos_id = p.pos_pending &&
		      !positions_record_id(folder, entry, &pos_id);
	p.pos_id = have_pos_id ? &pos_id : NULL;
	p.started = now_ms();
	/* a start that does not load the saved place (a safe start, the Game
	 * Switcher off, the time's-up state, a record or mark the card does
	 * not give) plays on: what is saved in the game from here is newer.
	 * Marked now, as a crash or a flat battery never gets to the end; the
	 * switcher still offers it */
	if (!p.pos_pending && folder && entry &&
	    positions_unmarked(folder, entry)) {
		positions_boot_drop(folder, entry);
		place_mark_older(&p, NULL);
	}
	memset(&hold, 0, sizeof(hold));
	time_up = 0;
	sec_play_start(p.started);
	watch_open();
	/* a tap of FN must end before the hold begins, whatever the time set */
	watch_set_tap_ms(sysconf_gs_hold_ms());
	swlog("game started: %s / %s (%s, profile %s, Game Switcher %s, "
	      "power resume %s)", folder ? folder : "(app)",
	      entry ? entry : "-", emu, game_profile,
	      sysconf_get_bool(SC_GAME_SWITCHER, 1) ? "on" : "off",
	      sysconf_get_bool(SC_POWER_RESUME, 1) ? "on" : "off");
	swlog_devices();
	for (;;) {
		struct pollfd fds[WATCH_MAX];
		struct timespec ts = { 0, 500 * 1000000L };
		int n;

#ifdef X7_HEADLESS
		if (script_fn_late) {
			vm_now += 5000;
			script_fn_late = 2;
		}
#endif
		game_check(&g);
		if (g.exited)
			break;
		/* asked to stop while the game runs (also just before it
		 * started): pass it on once, so it saves and quits */
		if (quit_sig)
			game_quit(&g);
		play_tick(&p, &g);
		/* a box that ignores the SIGTERM (Exit Game, the time's-up
		 * save): ended, or nothing could (SF1) */
		game_reap(&g, now_ms());
		mem_note_game(pid);	/* the Memory page: the game's peak */
		/* before the wait too, so that the hold's own 3 seconds
		 * start at once and the wait is short while it runs */
		fn_hold_tick(&hold, &g, &p, folder, entry, 0);
		n = watch_fds(fds, WATCH_MAX);
#ifdef X7_HEADLESS
		ts.tv_nsec = 16 * 1000000L;
		vm_now += 16;
#else
		/* the 3-second hold is timed to the 100 ms it needs, not
		 * the half second the loop waits at most; and a saved place
		 * is loaded as soon as the emulator takes it: until then the
		 * game's own start is on the screen */
		if ((hold.on || p.pos_pending) && ts.tv_nsec > 100 * 1000000L)
			ts.tv_nsec = 100 * 1000000L;
#endif
		ppoll(fds, n, &ts, &g.wait_mask);
		/* no menu once the time is up: the save and the exit are
		 * under way (FN is taken and dropped). The play up to the
		 * press counts first - its warnings, the limit itself (then
		 * no menu) - and the menu's own time does not (5.1): the
		 * count is held while it is up */
		fn = watch_read();
#ifdef X7_HEADLESS
		if (script_fn_late == 2)
			script_fn = script_fn_late = 0;
#endif
		if (g.notice)		/* a refused hold */
			fn = 1;
		if (fn && !quit_sig && !p.over_at) {
			play_tick(&p, &g);
			if (!p.over_at) {
				sec_play_hold(1, now_ms());
				/* the game is stopped while the menu is up: no
				 * POWER save then (x7-hwmon would wait for a
				 * game that cannot answer) */
				power_resume_hide();
				/* one whose load was given up is not lost with
				 * Exit Game; a new one (its record has no
				 * mark) is that game's own, as ever */
				g.place_pending = !p.resumed || p.pos_pending ||
						  (p.pos_given_up &&
						   !positions_unmarked(folder, entry)) ||
						  getenv("X7FE_SAFE");
				ingame_menu(&g);
				g.notice = NULL;
				if (!g.term_sent && !g.exited)
					power_resume_show();
				if (!p.standby)
					sec_play_hold(0, now_ms());
				fn_hold_after_menu(&hold);
			}
		} else {
			fn_hold_tick(&hold, &g, &p, folder, entry, 1);
		}
#ifdef X7_HEADLESS
		if (script_done())
			kill(pid, SIGKILL);	/* the test is over */
#endif
	}
	/* The power went off before the place was loaded (S90x7games ends
	 * the games before it stops us). The place is as it was: the next
	 * start goes back to it (POWER wrote nothing, as the load was
	 * pending; the boot resume's own marker was used up as it started).
	 * Not after Exit Game: that game was left. */
	cut = p.pos_pending && !g.left && power_going_off();
	if (cut && sysconf_get_bool(SC_POWER_RESUME, 1) &&
	    positions_has(folder, entry) &&
	    positions_boot_mark(folder, entry))
		swlog("could not point the next start at %s %s", folder, entry);
	/* A switcher pick keeps its position, marked older when the load was
	 * sent (resume_tick); a game that ends without a fresh save (its own
	 * Quit/Exit, a crash, a kill) is marked again. A no-op when the hold
	 * saved, the time's-up state cleared it, a POWER save replaced it,
	 * or a boot marker names it. One never loaded is left as it was:
	 * marked, the next save would take its place. None without the
	 * record's identity from the launch (it could not be read then):
	 * nothing would tell POWER's save from the old place, which the
	 * load has already marked or dropped. */
	if (from_switcher && !p.saved && folder && entry) {
		if (!p.pos_pending && !p.pos_dropped && p.pos_id)
			place_mark_older(&p, p.pos_id);
		if (!p.pos_dropped) {
			/* Exit from either menu keeps the position; come back
			 * to the switcher on it, not to the game's cartridge
			 * or page. The FN hold's fresh save set this already
			 * (p.saved). Use the record's entry: a legacy record
			 * names the folder, not the game now inside it. */
			char rec_entry[sizeof(switcher_entry)];

			switcher_after_game = 1;
			snprintf(switcher_folder, sizeof(switcher_folder),
				 "%s", folder);
			if (!positions_record_entry(folder, entry, rec_entry,
						    sizeof(rec_entry)))
				snprintf(switcher_entry, sizeof(switcher_entry),
					 "%s", rec_entry);
			else
				snprintf(switcher_entry, sizeof(switcher_entry),
					 "%s", entry);
		}
	}
	watch_close();
	mem_game_end();
	sec_play_stop(now_ms());
	/* an app may have made wrong PIN tries (the File Manager asks for the
	 * PIN itself): the count and the wait are on the card, and the lock
	 * screens that follow show them */
	sec_refresh_fail();
	/* the limit reached in the last count, as the game ended by
	 * itself: the lock screen all the same */
	if (sec_limit_locked())
		time_up = 1;
	sigprocmask(SIG_SETMASK, &old_mask, NULL);
	sigaction(SIGCHLD, &old_sa, NULL);
	/* Exit Game before the emulator could catch it (x7-launch still
	 * waiting for memory): asked for, not a crash */
	fb_wc_restore();
	if (g.term_sent && WIFSIGNALED(g.status) &&
	    (WTERMSIG(g.status) == SIGTERM ||
	     (g.killed && WTERMSIG(g.status) == SIGKILL)))
		return 0;
	return g.status;
}
