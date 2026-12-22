// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ingame - the menu a tap of FN opens over a running game.
 *
 * The emulator is stopped while the menu is up: the pad is grabbed, the
 * menu is drawn straight into the page the emulator left on the screen, and
 * everything is put back before the emulator goes on. What was chosen goes
 * to it as text lines on its stdin, a FIFO x7-launch made; what it can do
 * it says in two files:
 *
 *   /run/x7-emu.info	state=<save state file, %d for the slot, %% for %>
 *			cheats=<its cheat file>
 *			last=save <slot> ok|fail	the last save's result
 *   /run/x7-emu.cheats	<index> TAB <0|1> TAB <description>, per cheat
 *
 * Either may be missing (no game loaded yet). A save's result is said as a
 * toast when the menu next opens: nothing else shows a failed one.
 *
 * Right to left (docs/RTL-PLAN.md 1.2) the panel docks at the right: its
 * rows, titles, counters and hints mirror; the dimmed game picture behind
 * it and the volume / brightness pill over it do not (D6). The menu has no
 * Left/Right of its own: Up/Down never change.
 */
/* rtl: mirrored */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>		/* malloc_trim() */
#endif

#include "app.h"
#include "display.h"
#include "fb.h"
#include "games.h"
#include "gfx.h"
#include "hints.h"
#include "i18n.h"
#include "ingame.h"
#include "input.h"
#include "launch.h"
#include "frameclock.h"
#include "mirror.h"
#include "overlay.h"
#include "positions.h"
#include "ripple.h"
#include "security.h"
#include "toast.h"

#define INFO_FILE	"/run/x7-emu.info"
#define CHEATS_FILE	"/run/x7-emu.cheats"
#define CMD_FIFO	"/run/x7-emu.cmd"

#define SLOTS		9
#define TU		(SLOTS + 1)	/* used[]'s place of the "Time's up"
					   state (docs/SECURITY.md 5.5) */
#define CHEATS_MAX	2000
#define DESC_MAX	200	/* bytes of a cheat's description */

/* The menu takes about 1.2 MB (a copy of the page and the frame it draws).
 * On a console nearly out of memory that can have the kernel kill the
 * biggest process, the stopped game, with what it has not saved: with less
 * than this available, better no menu */
#define MENU_MIN_FREE_KB	6144

#define PANEL_W		300
#define ROW_H		52
#define BAR_Y		440	/* the hint bar */
#define TOP_Y		24	/* the first row of the first page */
#define SUB_Y		48	/* of a page with a title */
#define SUB_ROWS	((BAR_Y - SUB_Y) / ROW_H)

enum { PAGE_TOP, PAGE_SAVE, PAGE_LOAD, PAGE_OVERWRITE, PAGE_CHEATS,
	PAGE_CONTROLS, PAGE_RESET };

enum { IT_CONTINUE, IT_SAVE, IT_LOAD, IT_RESET, IT_CHEATS, IT_CONTROLS,
	IT_NATIVE, IT_EXIT, IT_COUNT };

static const char *const item_name[IT_COUNT] = {
	N_("Continue"), N_("Save"), N_("Load"), N_("Reset Game"), N_("Cheats"),
	N_("Controls"), N_("Native Menu"), N_("Exit Game"),
};

enum { DONE_NO, DONE_RESUME, DONE_EXIT, DONE_FORCED };

struct cheat {
	int index;		/* as the emulator counts them */
	int on, was;		/* chosen here, and what it has */
	char *desc;
};

struct menu {
	int page;
	int top;		/* the selection on the first page */
	int sel;		/* on a sub-page; -1: nothing to choose */
	int first;		/* the first row shown of a long list */
	int retroarch;		/* else PCSX4All */
	int app;		/* an app runs (/run/x7-emu.app): only Continue
				   and Exit App */
	int port;		/* a native port, as an app: Continue and Exit
				   Game */
	int no_native;		/* child mode hides Native Menu (RetroArch's
				   file browser, docs/SECURITY.md 9.1) */
	int can_reset;		/* the emulator takes a RESET line: RetroArch
				   (any core) or PCSX4All; not an app or port */
	char *pattern;		/* state=, as written */
	char *cheat_file;	/* cheats= */
	struct cheat *cheats;
	int ncheats;
	/* 0 the quick save, 1..SLOTS the menu's slots, TU the state the
	 * play time's limit saved (its slot is sec_play_limit_slot()) */
	int used[SLOTS + 2];
	time_t when[SLOTS + 2];
	int slot;		/* the one to be overwritten */
	int last_slot;		/* the last save's: -1 none, else its slot */
	int last_ok;
	int done;
	int dirty;		/* draw again */
	char toast[160];	/* as toast.c's */
	long long toast_from, toast_until;	/* it fades in from, out by
						   until (toast.c) */
	long long rip_from;	/* A pressed the selected row then (the
				   ripple, ripple.h); 0: none */
};

/* ----------------------------------------------------------- the child */

/* what we hold stopped (a pid, or minus a process group), for the crash
 * handler; 0: none */
static volatile sig_atomic_t guarded_pid;

void game_check(struct game *g)
{
	int st;
	pid_t r;

	while (!g->exited) {
		r = waitpid(g->pid, &st, WNOHANG | WUNTRACED | WCONTINUED);
		if (r == 0)
			break;
		if (r < 0) {
			if (errno == EINTR)
				continue;
			g->exited = 1;	/* nothing left to wait for */
		} else if (WIFSTOPPED(st)) {
			g->stopped = 1;
		} else if (WIFCONTINUED(st)) {
			g->stopped = 0;
		} else {
			g->exited = 1;
			g->status = st;
		}
	}
	/* reaped: its pid may become another process's */
	if (g->exited)
		guarded_pid = 0;
}

void game_quit(struct game *g)
{
	/* once: RetroArch saves and quits on one and ignores repeats, and
	 * term_at times the SIGKILL from the first */
	if (g->term_sent || g->exited)
		return;
	kill(g->pid, SIGTERM);
	g->term_sent = 1;
	g->term_at = now_ms();
}

static pid_t stop_target(const struct game *g);

int game_reap(struct game *g, long long now)
{
	if (!g->group || !g->term_sent || g->exited || g->killed ||
	    now - g->term_at < GAME_KILL_MS)
		return 0;
	/* the box's whole group (x7-sandbox leads it, see stop_target()); a
	 * stopped process dies of SIGKILL too */
	fprintf(stderr, "x7-frontend: the box did not leave %d s after "
		"SIGTERM: killed\n", GAME_KILL_MS / 1000);
	kill(stop_target(g), SIGKILL);
	g->killed = 1;
	return 1;
}

/* What SIGSTOP and SIGCONT go to. An emulator is the child itself. A user
 * app is not: the child is the waiting x7-sandbox, which leads a session
 * of its own, and the app runs further down in it - stopping the
 * x7-sandbox alone would leave the app drawing and playing under the menu.
 * So the whole process group, once it is the child's own (getpgid; the
 * child is not reaped yet, so its pid cannot be another's) */
static pid_t stop_target(const struct game *g)
{
	if (g->group && getpgid(g->pid) == g->pid)
		return -g->pid;
	return g->pid;
}

/* Sleep at most ms: a signal in the wait mask, or input, ends it */
static void nap(struct game *g, struct pollfd *fds, int nfds, int ms)
{
	struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };

	ppoll(fds, nfds, &ts, &g->wait_mask);
}

/* is the process stopped, whoever did it? */
static int is_stopped(pid_t pid)
{
	char path[64], line[128];
	int stopped = 0;
	FILE *f;

	snprintf(path, sizeof(path), "/proc/%d/status", (int)pid);
	f = fopen(path, "re");
	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f))
		if (!strncmp(line, "State:", 6)) {
			stopped = line[6 + strspn(line + 6, " \t")] == 'T';
			break;
		}
	fclose(f);
	return stopped;
}

/* While the game is stopped by us, a crash of ours would leave it so for
 * ever: give it its screen scaling back, let it go on, then die as we would
 * have. (Being killed cannot be caught: the power-off script continues it,
 * and the next frontend ends it.) */
static const int fatal_sig[] = { SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL };
#define NFATAL	((int)(sizeof(fatal_sig) / sizeof(fatal_sig[0])))
static struct sigaction fatal_old[NFATAL];

static void on_fatal(int sig)
{
	if (guarded_pid != 0) {
		fb_overlay_scale_back();
		kill(guarded_pid, SIGCONT);
	}
	signal(sig, SIG_DFL);
	raise(sig);
}

static void guard(pid_t pid)
{
	struct sigaction sa;
	int i;

	guarded_pid = pid;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_fatal;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_NODEFER;
	for (i = 0; i < NFATAL; i++)
		sigaction(fatal_sig[i], &sa, &fatal_old[i]);
}

static void unguard(void)
{
	int i;

	for (i = 0; i < NFATAL; i++)
		sigaction(fatal_sig[i], &fatal_old[i], NULL);
	guarded_pid = 0;
}

/* 0: stopped, by us and guarded; -1: no menu */
static int game_stop(struct game *g)
{
	int i;

	game_check(g);
	/* someone else has it stopped (a debugger, the USB shell): theirs
	 * to continue */
	if (g->exited || g->stopped || is_stopped(g->pid))
		return -1;
	guard(stop_target(g));
	if (!kill(stop_target(g), SIGSTOP)) {
		for (i = 0; i < 100; i++) {
			game_check(g);
			if (g->exited)
				break;
			if (g->stopped)
				return 0;
			nap(g, NULL, 0, 10);
		}
		/* also takes back the stop still pending */
		if (!g->exited)
			kill(stop_target(g), SIGCONT);
	}
	unguard();
	return -1;
}

/* The power-off script sends the emulator SIGTERM itself. A stopped process
 * only keeps it pending, and would be cut off without having saved: so look,
 * and let it go on */
static int term_pending(pid_t pid)
{
	char path[64], line[256];
	int found = 0;
	FILE *f;

	snprintf(path, sizeof(path), "/proc/%d/status", (int)pid);
	f = fopen(path, "re");
	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f)) {
		const char *v = line + 7;
		size_t n;

		if (strncmp(line, "ShdPnd:", 7) && strncmp(line, "SigPnd:", 7))
			continue;
		v += strspn(v, " \t");
		n = strcspn(v, "\n");
		/* 64 signals, or 128 on MIPS: ours is in the last 16 hex
		 * digits */
		if (n > 16)
			v += n - 16;
		if (strtoull(v, NULL, 16) & (1ULL << (SIGTERM - 1)))
			found = 1;
	}
	fclose(f);
	return found;
}

/* ------------------------------------------- what the emulator tells us */

/* Both files are the emulator's, and for a libretro port they come from
 * code on the card (x7-launch checks and copies them, the frontend checks
 * again): read with a budget (INFO_BYTES, CHEATS_BYTES), a line at most
 * INFO_LINE_MAX - 1 bytes (a longer one is skipped whole, never read in
 * parts that could pass for lines of their own) */
#define INFO_LINE_MAX	1024
#define INFO_BYTES	(16 << 10)
#define CHEATS_BYTES	(256 << 10)

/* the next line of f without its newline, into buf; *left: the bytes the
 * file may still give. 0 at the end (or the budget spent) */
static int next_line(char *buf, size_t n, FILE *f, size_t *left)
{
	for (;;) {
		size_t len;
		int whole;

		if (!*left || !fgets(buf, (int)n, f))
			return 0;
		len = strlen(buf);
		if (len >= *left) {
			*left = 0;
			return 0;	/* past the budget: the rest is not read */
		}
		*left -= len;
		whole = len && buf[len - 1] == '\n';
		if (whole || feof(f)) {
			if (whole)
				buf[len - 1] = 0;
			/* a file written on a PC, or by a port's own code,
			 * can end its lines with CR LF: the CR is no part of
			 * the value (launch_play.c reads it too) */
			len = strlen(buf);
			if (len && buf[len - 1] == '\r')
				buf[len - 1] = 0;
			return 1;
		}
		/* too long: skip to its end */
		while (fgets(buf, (int)n, f)) {
			len = strlen(buf);
			if (len >= *left) {
				*left = 0;
				return 0;
			}
			*left -= len;
			if (len && buf[len - 1] == '\n')
				break;
		}
	}
}

/* a file named in x7-emu.info (cheats=): an absolute path on the data
 * partition, plain names, no control character, not too long */
static int info_path_ok(const char *p)
{
	const char *c, *slash;

	if (strlen(p) > SEC_PATTERN_MAX ||
	    (strncmp(p, "/share/", 7) && strncmp(p, "/tmp/x7-system/", 15)))
		return 0;
	for (c = p; *c; c++)
		if ((unsigned char)*c < 0x20 || *c == 0x7f)
			return 0;
	for (c = p + 1;; c = slash + 1) {
		size_t l;

		slash = strchr(c, '/');
		l = slash ? (size_t)(slash - c) : strlen(c);
		if (!l || (l == 1 && c[0] == '.') ||
		    (l == 2 && c[0] == '.' && c[1] == '.'))
			return 0;
		if (!slash)
			return 1;
	}
}

static FILE *open_in(const char *file)
{
	char path[600];

	path_of(path, sizeof(path), file);
	return fopen(path, "re");
}

/* x7-emu.info: one line's value, as the emulator writes it ("state=",
 * "cheats=", "last="). The one reader of that file: the menu
 * (read_info()) and the play time's limit (launch_play.c: limit_state_path())
 * share it, so the budget, the line-ending rule and "the first one wins"
 * exist once.
 *
 * The file is read with a budget (INFO_BYTES) and a line at most
 * INFO_LINE_MAX - 1 bytes (a longer one is skipped whole, never read in
 * parts that could pass for lines of their own). A key with nothing after
 * it says nothing. key is the whole prefix, "state=" for that line.
 *
 * Returns: 0 with the value in dst, -1 when there is no such line or it
 * does not fit n.
 */
int x7_info_get(const char *key, char *dst, size_t n)
{
	char line[INFO_LINE_MAX];
	size_t left = INFO_BYTES;
	size_t klen = strlen(key);
	int rc = -1;
	FILE *f = open_in(INFO_FILE);

	if (!f)
		return -1;
	while (next_line(line, sizeof(line), f, &left)) {
		size_t len;

		if (strncmp(line, key, klen))
			continue;
		len = strlen(line + klen);
		if (!len)
			continue;	/* "state=" with no value: none */
		if (len + 1 > n)
			break;
		memcpy(dst, line + klen, len + 1);
		rc = 0;
		break;
	}
	fclose(f);
	return rc;
}

/* last=save <slot> ok|fail, as the emulator writes it: the slot as digits
 * (0..999, none else), one space, "ok" or "fail" and nothing more. 0 ok,
 * -1 anything else */
static int parse_last(const char *s, int *slot, int *ok)
{
	char *end;
	long v;

	if (strncmp(s, "save ", 5) || s[5] < '0' || s[5] > '9')
		return -1;
	v = strtol(s + 5, &end, 10);
	if (v < 0 || v > 999 || *end != ' ')
		return -1;
	if (!strcmp(end + 1, "ok"))
		*ok = 1;
	else if (!strcmp(end + 1, "fail"))
		*ok = 0;
	else
		return -1;
	*slot = (int)v;
	return 0;
}

static void read_info(struct menu *m)
{
	char val[INFO_LINE_MAX];

	free(m->pattern);
	free(m->cheat_file);
	m->pattern = m->cheat_file = NULL;
	m->last_slot = -1;
	/* Each is checked before it is used (no states, the cheats' folder
	 * unknown): a line that fails means none, never a later one. A
	 * last= line that is not exactly the emulator's says nothing: it is
	 * shown as a toast, so it may not be guessed at. */
	if (!x7_info_get("state=", val, sizeof(val)) &&
	    sec_state_pattern_ok(val))
		m->pattern = strdup(val);
	if (!x7_info_get("cheats=", val, sizeof(val)) && info_path_ok(val))
		m->cheat_file = strdup(val);
	if (!x7_info_get("last=", val, sizeof(val))) {
		int slot, ok;

		if (!parse_last(val, &slot, &ok)) {
			m->last_slot = slot;
			m->last_ok = ok;
		}
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: ingame info state=%s cheats=%s\n",
		m->pattern ? "ok" : "none", m->cheat_file ? "ok" : "none");
	if (m->last_slot >= 0)
		fprintf(stderr, "x7fe: ingame last save %d %s\n", m->last_slot,
			m->last_ok ? "ok" : "fail");
#endif
}

static void add_cheat(struct menu *m, char *line)
{
	struct cheat *c;
	char *p;
	long index;
	size_t n;

	index = strtol(line, &p, 10);
	if (p == line || index < 0 || index > 999999 || p[0] != '\t' ||
	    (p[1] != '0' && p[1] != '1') || p[2] != '\t')
		return;
	c = realloc(m->cheats, (m->ncheats + 1) * sizeof(*c));
	if (!c)
		return;
	m->cheats = c;
	c += m->ncheats;
	c->index = (int)index;
	c->on = c->was = p[1] == '1';
	p += 3;
	n = strlen(p);
	if (n > DESC_MAX) {
		n = DESC_MAX;
		/* not in the middle of a UTF-8 character */
		while (n && (p[n] & 0xc0) == 0x80)
			n--;
	}
	c->desc = strndup(p, n);
	if (c->desc) {
		char *d;

		/* drawn as it is: a control character (a line break, an
		 * escape) is a space */
		for (d = c->desc; *d; d++)
			if ((unsigned char)*d < 0x20 || *d == 0x7f)
				*d = ' ';
		m->ncheats++;
	}
}

static void read_cheats(struct menu *m)
{
	char line[INFO_LINE_MAX];
	size_t left = CHEATS_BYTES;
	FILE *f = open_in(CHEATS_FILE);

	if (!f)
		return;
	while (m->ncheats < CHEATS_MAX &&
	       next_line(line, sizeof(line), f, &left))
		add_cheat(m, line);
	fclose(f);
#ifdef X7_HEADLESS
	{
		int i, ctl = 0;

		for (i = 0; i < m->ncheats; i++)
			ctl |= strpbrk(m->cheats[i].desc, "\n\r\t\033") != NULL;
		fprintf(stderr, "x7fe: ingame cheats n=%d ctl=%d\n",
			m->ncheats, ctl);
	}
#endif
}

/* the save state file with number (the slot's, or nothing) for the %d:
 * the pattern is checked (sec_state_pattern_ok()) and never given to
 * printf(). 0 ok, -1 a bad pattern or the path does not fit */
static int slot_path(const char *pattern, const char *number, char *dst,
		     size_t n)
{
	size_t m = 0;

	if (!n || !sec_state_pattern_ok(pattern))
		return -1;
	for (; *pattern; pattern++) {
		if (pattern[0] == '%' && pattern[1] == 'd') {
			const char *s = number;

			pattern++;
			while (*s) {
				if (m + 1 >= n)
					return -1;
				dst[m++] = *s++;
			}
			continue;
		}
		if (pattern[0] == '%' && pattern[1] == '%')
			pattern++;	/* an escaped percent is one */
		if (m + 1 >= n)
			return -1;
		dst[m++] = *pattern;
	}
	dst[m] = 0;
	return 0;
}

/* which slots hold a state, read each time the page opens: the emulator may
 * still have been writing one when the menu was last up */
static void read_slots(struct menu *m)
{
	char file[4200], path[4600], number[16];
	struct stat st;
	int i;

	read_info(m);
	for (i = 0; i <= TU; i++) {
		m->used[i] = 0;
		if (!m->pattern)
			continue;
		/* RetroArch's slot 0 has no number in its name; the
		 * time's-up state is slot 10 for both (5.5) */
		if (i == TU)
			snprintf(number, sizeof(number), "%d",
				 sec_play_limit_slot());
		else if (i || !m->retroarch)
			snprintf(number, sizeof(number), "%d", i);
		else
			number[0] = 0;
		if (slot_path(m->pattern, number, file, sizeof(file)))
			continue;
		path_of(path, sizeof(path), file);
		/* (lstat: a link there is no state of ours) */
		if (!lstat(path, &st) && S_ISREG(st.st_mode)) {
			m->used[i] = 1;
			m->when[i] = st.st_mtime;
		}
	}
}

/* ---------------------------------------------- what we tell the emulator */

static void say(struct menu *m, const char *msg)
{
	long long now = now_ms();
	int up = m->toast[0] && toast_alpha_at(m->toast_from,
					       m->toast_until) > 0;

	snprintf(m->toast, sizeof(m->toast), "%s", msg);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: ingame toast %s\n", msg);
#endif
	/* as on the frontend's pages: a toast that is up is replaced at
	 * once, without fading */
	m->toast_from = up ? now - toast_fade_in_ms() : now;
	m->toast_until = now + 4000;
	m->dirty = 1;
}

/* What the emulator said of its last save (x7-emu.info last=), as a toast:
 * a save that failed has nowhere else to show. Said once per game and
 * result - the line stays in the file until the next save - so that
 * opening the menu again does not repeat it */
static void last_toast(struct menu *m, pid_t game)
{
	static pid_t said_for;
	static char said[48];
	char line[48], msg[160];

	if (m->last_slot < 0)
		return;
	/* i18n: no */	/* the dedupe token, not shown */
	snprintf(line, sizeof(line), "save %d %s", m->last_slot,
		 m->last_ok ? "ok" : "fail");
	if (game == said_for && !strcmp(line, said))
		return;
	snprintf(said, sizeof(said), "%s", line);
	said_for = game;
	if (!m->last_slot) {
		say(m, m->last_ok ? T("Saved (quick save)") :
				    T("Could not save (quick save)"));
		return;
	}
	if (m->last_ok)
		snprintf(msg, sizeof(msg), T("Saved to slot %d"), m->last_slot);
	else
		snprintf(msg, sizeof(msg), T("Could not save to slot %d"),
			 m->last_slot);
	say(m, msg);
}

/* Whole lines, at most PIPE_BUF at a time: such a write to a pipe happens
 * entirely or not at all, so a full pipe never gets half a command */
static int write_lines(int fd, const char *buf, size_t len)
{
	while (len) {
		size_t n = len;
		ssize_t r;

		if (n > PIPE_BUF)
			for (n = PIPE_BUF; n && buf[n - 1] != '\n'; n--)
				;
		r = n ? write(fd, buf, n) : -1;
		if (r < 0 && n && errno == EINTR)
			continue;
		if (r != (ssize_t)n || !n)
			return -1;	/* full: nobody is reading */
		buf += n;
		len -= n;
	}
	return 0;
}

/* The changed cheats and then action (or NULL) as lines to the emulator;
 * -1: it cannot take them. Nothing to say is success. The cheats are all
 * or nothing; the action is not part of that batch and is sent on its own
 * even when the cheats are refused, so a big toggle set never takes a save
 * or load with it. A refused batch leaves the emulator's cheats as they
 * were, so the was flags are left as they were too. */
static int send_commands(struct menu *m, const char *action)
{
	char path[600], *buf = NULL;
	struct stat st;
	size_t len = 0;
	int i, fd, ret = -1, cheat_ret = 0;
	FILE *f;

	f = open_memstream(&buf, &len);
	if (!f)
		return -1;
	for (i = 0; i < m->ncheats; i++)
		if (m->cheats[i].on != m->cheats[i].was)
			fprintf(f, "CHEAT_SET %d %d\n", m->cheats[i].index,
				m->cheats[i].on);
	if (fclose(f))
		goto out;
	if (!len && !action) {
		ret = 0;
		goto out;
	}
	/* All of it or none: a batch larger than one PIPE_BUF could be
	 * half-delivered (the first lines reached the emulator, a later
	 * chunk found the pipe full), and the menu would then show the
	 * cheats as unchanged while the emulator has them on. A whole menu
	 * session's toggles are a few kilobytes at most; more is a fault in
	 * what the file said, not something to send by halves. */
	if (len > PIPE_BUF) {
		cheat_ret = -1;
		len = 0;
	}
	if (!len && !action) {
		ret = cheat_ret;
		goto out;
	}
	path_of(path, sizeof(path), CMD_FIFO);
	/* no O_CREAT: a FIFO that is not there must stay not there, and
	 * O_NONBLOCK fails at once when nobody has it open */
	fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		goto out;
	if (!fstat(fd, &st) && S_ISFIFO(st.st_mode)) {
		if (len) {
			cheat_ret = write_lines(fd, buf, len);
			if (!cheat_ret)
				for (i = 0; i < m->ncheats; i++)
					m->cheats[i].was = m->cheats[i].on;
		}
		if (action)
			ret = write_lines(fd, action, strlen(action));
		else
			ret = cheat_ret;
	}
	close(fd);
out:
	free(buf);
	return ret;
}

/* The running emulator names itself in /run/x7-emu.info: "retroarch" for
 * every libretro core (pcsx_remipsed included), "pcsx4all" for the standalone
 * one. Only those two take a RESET line; an unknown name gets no Reset row.
 * A positive list, not "anything that is not PCSX4All". The file is rewritten
 * atomically, but a FN tap just after launch can beat the emulator's first
 * write; pcsx4all's own name is then the one unambiguous fallback (a core
 * name is not - wait for RetroArch's file). */
static int emu_has_reset(const char *emu)
{
	char name[64];

	if (x7_info_get("emu=", name, sizeof(name)) == 0)
		return !strcmp(name, "retroarch") || !strcmp(name, "pcsx4all");
	return emu && !strcmp(emu, "pcsx4all");
}

/* leave the menu with action sent; stay and say so if that fails */
static void resume_with(struct menu *m, const char *action)
{
	int i;

	if (!send_commands(m, action)) {
		m->done = DONE_RESUME;
		return;
	}
	if (action) {
		say(m, T("The game can't take commands yet."));
		return;
	}
	/* Continue must always work: drop the changes, and say it */
	for (i = 0; i < m->ncheats; i++)
		m->cheats[i].on = m->cheats[i].was;
	say(m, T("The game can't take commands: cheats unchanged."));
}

/* ------------------------------------------------------------- drawing */

/* The game's picture as it was on the screen, darkened to 40 %, under the
 * panel on the left (the right, right to left) and the hint bar */
static void draw_background(void)
{
	/* the panel's columns: the picture stays as it is, only the tint's
	 * side follows the panel */
	const int px0 = rtl_x(0, PANEL_W), px1 = px0 + PANEL_W;
	const uint16_t *page = fb_overlay_page();
	const struct fb_scale *s = fb_overlay_scale();
	/* dim and under the panel: the theme's tint (#1E1E2A in the light
	 * theme) at 90 % over the dimmed */
	const int tint[3] = { pal->ovl_tint[0] >> 3, pal->ovl_tint[1] >> 2,
			      pal->ovl_tint[2] >> 3 };
	uint16_t dim[3][64], under[3][64];
	int xmap[640];
	int c, v, x, y;

	for (c = 0; c < 3; c++)
		for (v = 0; v < 64; v++) {
			int shift = c == 0 ? 11 : c == 1 ? 5 : 0;
			int d = v * 2 / 5;

			dim[c][v] = (uint16_t)(d << shift);
			under[c][v] = (uint16_t)((d + tint[c] * 9 + 5) / 10
						 << shift);
		}
	/* with the scaler on, the screen showed the page's top left part
	 * stretched into a window: do the same */
	for (x = 0; x < 640; x++) {
		if (!s->on)
			xmap[x] = x;
		else if (x >= s->out_x && x < s->out_x + s->out_w)
			xmap[x] = (x - s->out_x) * s->src_w / s->out_w;
		else
			xmap[x] = -1;
	}
	for (y = 0; y < 480; y++) {
		const uint16_t *src = NULL;

		if (!s->on)
			src = &page[(size_t)y * 640];
		else if (y >= s->out_y && y < s->out_y + s->out_h)
			src = &page[(size_t)((y - s->out_y) * s->src_h /
					     s->out_h) * 640];
		for (x = 0; x < 640; x++) {
			uint16_t p = src && xmap[x] >= 0 ? src[xmap[x]] : 0;
			uint16_t (*t)[64] = x >= px0 && x < px1 ? under : dim;

			gfx_hi[y][x] = t[0][p >> 11] | t[1][(p >> 5) & 63] |
				       t[2][p & 31];
		}
	}
	gfx_fill(0, BAR_Y, 640, 480 - BAR_Y, pal->ovl_bar);
}

/* the longest start of s, in whole characters, that is at most w wide */
static size_t fit_len(const char *s, int size, int w)
{
	char buf[256];
	size_t n = 0, next;

	while (s[n]) {
		for (next = n + 1; (s[next] & 0xc0) == 0x80; next++)
			;
		if (next >= sizeof(buf))
			break;
		memcpy(buf, s, next);
		buf[next] = 0;
		if (gfx_text_width(size, buf) > w)
			break;
		n = next;
	}
	return n;
}

/* s on up to lines lines of width w, broken after a space or a slash where
 * there is one; what does not fit ends in "...". Each line starts at x on
 * the start side. Returns the lines used */
static int draw_wrapped(int x, int top, int step, int size, uint16_t col,
			int w, int lines, const char *s)
{
	char buf[256];
	int line;

	for (line = 0; line < lines && *s; line++) {
		size_t n = fit_len(s, size, w), cut;

		if (!s[n] || line == lines - 1) {
			gfx_text_fit(buf, sizeof(buf), size, w, s);
			rtl_text_start(x, top + line * step, size, col, buf);
			return line + 1;
		}
		for (cut = n; cut > n / 2; cut--)
			if (s[cut - 1] == ' ' || s[cut - 1] == '/')
				break;
		if (cut <= n / 2)
			cut = n;
		if (!cut)
			break;
		memcpy(buf, s, cut);
		buf[cut] = 0;
		rtl_text_start(x, top + line * step, size, col, buf);
		for (s += cut; *s == ' '; s++)
			;
	}
	return line;
}

/* one row of the panel: its background, if it is the selected one, and
 * the press on it */
static void draw_row(const struct menu *m, int y, int selected)
{
	float grow;
	int a;

	if (!selected)
		return;
	gfx_fill(rtl_x(0, PANEL_W), y, PANEL_W, ROW_H, C_FILL);
	if (m->rip_from && ripple_at(now_ms() - m->rip_from, &grow, &a))
		ripple_paint(rtl_x(0, PANEL_W), y, PANEL_W, ROW_H, 0, grow, a,
			     C_OVL_TEXT, 0, 480);
}

static void draw_title(const char *title, int sel, int n)
{
	char pos[32];

	rtl_text_start(20, 14, 16, C_OVL_TEXT2, title);
	/* a list longer than the screen: where we are in it */
	if (n > SUB_ROWS && sel >= 0) {
		snprintf(pos, sizeof(pos), "%d/%d", sel + 1, n);
		rtl_text_end(PANEL_W - 15, 14, 16, C_OVL_TEXT2, pos);
	}
}

/* the first row to show, so that the selected one is on the screen */
static int scroll_to(struct menu *m, int n)
{
	if (m->sel >= 0 && m->sel < m->first)
		m->first = m->sel;
	if (m->sel >= m->first + SUB_ROWS)
		m->first = m->sel - SUB_ROWS + 1;
	if (m->first > n - SUB_ROWS)
		m->first = n - SUB_ROWS;
	if (m->first < 0)
		m->first = 0;
	return m->first;
}

/* the first page's rows: in an app there is no content to save, load or
 * cheat on, and its own menu is what is up anyway */
static const int app_items[] = { IT_CONTINUE, IT_EXIT };

/* Rows hidden from the first page: Native Menu in child mode, Reset when
 * the emulator cannot take a RESET command. */
static int top_hidden(const struct menu *m, int it)
{
	return (it == IT_NATIVE && m->no_native) ||
	       (it == IT_RESET && !m->can_reset);
}

static int top_count(const struct menu *m)
{
	int n, it;

	if (m->app)
		return (int)(sizeof(app_items) / sizeof(app_items[0]));
	for (n = 0, it = 0; it < IT_COUNT; it++)
		if (!top_hidden(m, it))
			n++;
	return n;
}

/* the i-th row's item: the rows after a hidden one move up, so what is
 * drawn and what the buttons see stay the IT_* items */
static int top_item(const struct menu *m, int i)
{
	int it, k = 0;

	if (m->app)
		return app_items[i];
	for (it = 0; it < IT_COUNT; it++) {
		if (top_hidden(m, it))
			continue;
		if (k++ == i)
			return it;
	}
	return IT_EXIT;
}

/* what A does on the focused row: OPEN where a page opens, CONFIRM on the
 * overwrite question (Yes/No), TOGGLE where it switches the row (a cheat),
 * SELECT where it acts at once (Continue, Native Menu, Exit Game, a slot) */
static const char *a_label(const struct menu *m)
{
	int it;

	switch (m->page) {
	case PAGE_TOP:
		it = top_item(m, m->top);
		return it == IT_SAVE || it == IT_LOAD || it == IT_RESET ||
		       it == IT_CHEATS || it == IT_CONTROLS ?
		       N_("OPEN") : N_("SELECT");
	case PAGE_OVERWRITE:
	case PAGE_RESET:
		return N_("CONFIRM");
	case PAGE_CHEATS:
		return N_("TOGGLE");
	default:
		return N_("SELECT");
	}
}

static void draw_top(struct menu *m)
{
	int i;

	for (i = 0; i < top_count(m); i++) {
		int y = TOP_Y + i * ROW_H, it = top_item(m, i);

		draw_row(m, y, i == m->top);
		rtl_text_start(20, y + 14, 20, C_OVL_TEXT,
			       m->app && !m->port && it == IT_EXIT ?
			       T("Exit App") : T(item_name[it]));
		/* ">" is a bidi-mirrored character: right to left the text
		 * engine draws it as "<", pointing on */
		if (it >= IT_SAVE && it <= IT_CONTROLS)
			rtl_text_end(PANEL_W - 15, y + 14, 20, C_OVL_TEXT, ">");
	}
}

/* Slot 0 is the quick save, the emulator's own: it can only be loaded here,
 * and has a row, the first one, only while there is one */
static int quick_row(const struct menu *m)
{
	return m->page == PAGE_LOAD && m->used[0];
}

/* The state the play time's limit saved has its own row on the Load page,
 * after the slots, while it is there (docs/SECURITY.md 5.5) */
static int tu_row(const struct menu *m)
{
	return m->page == PAGE_LOAD && m->used[TU];
}

static int slot_rows(const struct menu *m)
{
	return SLOTS + quick_row(m) + tu_row(m);
}

/* the row's place in used[]: 0 the quick save, 1..SLOTS, TU */
static int row_slot(const struct menu *m, int row)
{
	return row + 1 - quick_row(m);
}

/* the slot number the emulator knows the row's state by */
static int slot_number(int slot)
{
	return slot == TU ? sec_play_limit_slot() : slot;
}

static void draw_slots(struct menu *m)
{
	int i, first, n = slot_rows(m);

	draw_title(m->page == PAGE_SAVE ? T("Save") : T("Load"), m->sel, n);
	if (!m->pattern) {
		rtl_text_start(20, SUB_Y + 14, 16, C_OVL_TEXT2,
			       T("Not available yet"));
		return;
	}
	first = scroll_to(m, n);
	for (i = first; i < n && i < first + SUB_ROWS; i++) {
		int slot = row_slot(m, i), y = SUB_Y + (i - first) * ROW_H;
		int grey = m->page == PAGE_LOAD && !m->used[slot];
		char name[64], when[32];
		struct tm tm;

		snprintf(when, sizeof(when), "%s", T("Empty"));
		draw_row(m, y, i == m->sel);
		if (slot == TU)
			snprintf(name, sizeof(name), "%s", T("Time's up"));
		else if (slot)
			snprintf(name, sizeof(name), T("Slot %d"), slot);
		else
			snprintf(name, sizeof(name), "%s", T("Quick save"));
		rtl_text_start(20, y + 14, 20, grey ? C_OVL_TEXT3 : C_OVL_TEXT,
			       name);
		if (m->used[slot]) {
			localtime_r(&m->when[slot], &tm);
			/* without a clock battery the time may never have
			 * been set: no date rather than a wrong one */
			if (tm.tm_year + 1900 < 2025)
				snprintf(when, sizeof(when), "%s", T("Saved"));
			else
				strftime(when, sizeof(when), "%d %b %H:%M",
					 &tm);
		}
		rtl_text_end(PANEL_W - 15, y + 17, 15,
			     i == m->sel ? C_OVL_TEXT :
			     m->used[slot] ? C_OVL_HI : C_OVL_TEXT3, when);
		/* the quick save's "slot 0", on the name's baseline (15 px
		 * on 20) - only where it fits before the date */
		if (!slot) {
			const char *s0 = T("slot 0");
			int x = 28 + gfx_text_width(20, name);

			if (x + gfx_text_width(15, s0) + 10 <=
			    PANEL_W - 15 - gfx_text_width(15, when))
				rtl_text_start(x, y + 19, 15,
					       i == m->sel ? C_OVL_HI :
					       C_OVL_TEXT2, s0);
		}
	}
}

static void draw_confirm(struct menu *m)
{
	static const char *const answer[2] = { N_("No"), N_("Yes") };
	char title[64];
	int i;

	if (m->page == PAGE_RESET)
		snprintf(title, sizeof(title), "%s", T("Restart this game?"));
	else
		snprintf(title, sizeof(title), T("Overwrite slot %d?"), m->slot);
	draw_title(title, -1, 0);
	for (i = 0; i < 2; i++) {
		int y = SUB_Y + i * ROW_H;

		draw_row(m, y, i == m->sel);
		rtl_text_start(20, y + 14, 20, C_OVL_TEXT, T(answer[i]));
	}
}

/* a file on the data partition, as it is found on a PC */
static void pc_path(const char *path, char *dst, size_t n)
{
	if (!strncmp(path, "/share/", 7))
		snprintf(dst, n, "X7DATA/%s", path + 7);
	else
		snprintf(dst, n, "%s", path);
}

static void draw_no_cheats(struct menu *m)
{
	char path[4200];
	size_t n;

	rtl_text_start(20, SUB_Y + 14, 16, C_OVL_TEXT2,
		       T("No cheats for this game"));
	rtl_text_start(20, SUB_Y + 54, 15, C_OVL_TEXT2,
		       T("Cheat files go here:"));
	if (!m->cheat_file) {
		snprintf(path, sizeof(path), "%s", m->retroarch ?
			 "X7DATA/cheats/<core name>/<game>.cht" :
			 "X7DATA/system/pcsx4all/cheats/");
	} else {
		pc_path(m->cheat_file, path, sizeof(path));
		n = strlen(path);
		/* PCSX4All names the folder while there is no file; the file
		 * is <disc ID>.txt, and the state files carry the ID */
		if (!m->retroarch && m->pattern &&
		    (n < 4 || strcmp(path + n - 4, ".txt"))) {
			const char *id = strrchr(m->pattern, '/');
			const char *end = id ? strstr(id, ".%d.sav") : NULL;

			if (end)
				snprintf(path + n, sizeof(path) - n,
					 "/%.*s.txt", (int)(end - id - 1),
					 id + 1);
		}
	}
	draw_wrapped(20, SUB_Y + 76, 20, 15, C_OVL_TEXT2, PANEL_W - 35, 12, path);
}

static void draw_cheats(struct menu *m)
{
	int i, first;

	draw_title(T("Cheats"), m->sel, m->ncheats);
	if (!m->ncheats) {
		draw_no_cheats(m);
		return;
	}
	first = scroll_to(m, m->ncheats);
	for (i = first; i < m->ncheats && i < first + SUB_ROWS; i++) {
		const struct cheat *c = &m->cheats[i];
		int y = SUB_Y + (i - first) * ROW_H;
		int w = PANEL_W - 70;

		draw_row(m, y, i == m->sel);
		/* two lines: names often differ only at their ends */
		if (gfx_text_width(15, c->desc) <= w)
			rtl_text_start(20, y + 17, 15, C_OVL_TEXT, c->desc);
		else
			draw_wrapped(20, y + 7, 20, 15, C_OVL_TEXT, w, 2,
				     c->desc);
		rtl_text_end(PANEL_W - 15, y + 17, 15,
			     c->on || i == m->sel ? C_OVL_TEXT : C_OVL_TEXT2,
			     c->on ? T("On") : T("Off"));
	}
}

static void draw_controls(struct menu *m)
{
	static const char *const ra[][2] = {
		{ N_("FN (tap)"), N_("this menu") },
		{ N_("FN + X"), N_("RetroArch menu") },
		{ N_("FN + START"), N_("quit the game") },
		{ N_("FN + R1"), N_("save state") },
		{ N_("FN + L1"), N_("load state") },
		{ N_("FN + left / right"), N_("state slot - / +") },
		{ N_("FN + R2"), N_("fast forward") },
		{ N_("FN + Y"), N_("screenshot") },
		{ N_("FN + B"), N_("pause") },
		{ N_("FN + SELECT"), N_("reset") },
		{ NULL, NULL },
	};
	static const char *const psx[][2] = {
		{ N_("FN (tap)"), N_("this menu") },
		{ "B", N_("Cross") },
		{ "A", N_("Circle") },
		{ "X", N_("Triangle") },
		{ "Y", N_("Square") },
		{ N_("L1 / R1"), N_("L1 / R1") },
		{ N_("L2 / R2"), N_("L2 / R2") },
		{ "SELECT", "SELECT" },
		{ "START", "START" },
		{ "D-pad", "D-pad" },
		{ NULL, NULL },
	};
	const char *const (*line)[2] = m->retroarch ? ra : psx;
	int i, row = 0;

	draw_title(T("Controls"), -1, 0);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: controls:");
#endif
	for (i = 0; line[i][0]; i++) {
		int y = SUB_Y + 8 + row * 28;

		/* child mode: x7-launch's child profile takes RetroArch's
		 * own menu away (FN + X does nothing), as Native Menu is
		 * gone from the first page */
		if (line == ra && m->no_native &&
		    !strcmp(line[i][1], "RetroArch menu"))
			continue;
		rtl_text_start(20, y, 15, C_OVL_TEXT, T(line[i][0]));
		rtl_text_end(PANEL_W - 15, y, 15, C_OVL_HI, T(line[i][1]));
		row++;
#ifdef X7_HEADLESS
		fprintf(stderr, " [%s]", line[i][0]);
#endif
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "\n");
#endif
}

/* a button and what it does, ending at x right; returns where the next one
 * to its left ends. Laid out left to right, then mirrored as hints.c's
 * groups are: right to left they run from the left edge, each label left
 * of its button */
static int draw_hint(int right, const char *button, const char *label)
{
	int x = right - 25 - gfx_text_width(HINT_TEXT, label);

	gfx_circle((float)rtl_px(x + 10), 460, 10, C_OVL_PILL);
	gfx_text_center(rtl_px(x + 10), HINT_TOP, HINT_TEXT, C_INK, button);
	rtl_text_start(x + 25, HINT_TOP, HINT_TEXT, C_OVL_TEXT, label);
	return x - 10;
}

static void draw_menu(struct menu *m)
{
	int right = 630;

#ifdef X7_HEADLESS
	gfx_drawlog_frame();	/* each menu frame is drawn whole */
#endif
	draw_background();
	switch (m->page) {
	case PAGE_TOP:		draw_top(m);		break;
	case PAGE_SAVE:
	case PAGE_LOAD:		draw_slots(m);		break;
	case PAGE_OVERWRITE:
	case PAGE_RESET:	draw_confirm(m);	break;
	case PAGE_CHEATS:	draw_cheats(m);		break;
	case PAGE_CONTROLS:	draw_controls(m);	break;
	}
	if (m->page != PAGE_CONTROLS)
		right = draw_hint(right, "A", T(a_label(m)));
	draw_hint(right, "B", T("BACK"));
	if (m->toast[0]) {
		gfx_set_clip(0, 0, 640, 480);
		toast_draw_at(m->toast, toast_alpha_at(m->toast_from,
						       m->toast_until),
			      C_OVL_PILL, C_INK);
	}
	overlay_menu_draw();
	fb_overlay_show(gfx_hi[0]);
	m->dirty = 0;
}

/* ------------------------------------------------------------- buttons */

/* the next row with a state from row i going by step, or -1 */
static int used_from(const struct menu *m, int i, int step)
{
	for (; i >= 0 && i < slot_rows(m); i += step)
		if (m->used[row_slot(m, i)])
			return i;
	return -1;
}

static void open_page(struct menu *m, int page)
{
	m->page = page;
	m->sel = 0;
	m->first = 0;
	if (page == PAGE_SAVE || page == PAGE_LOAD) {
		read_slots(m);
		if (!m->pattern)
			m->sel = -1;
		else if (page == PAGE_LOAD)
			m->sel = used_from(m, 0, 1);
	} else if (page == PAGE_CHEATS && !m->ncheats) {
		m->sel = -1;
	}
}

static void slot_command(struct menu *m, const char *what, int slot)
{
	char line[32];

	snprintf(line, sizeof(line), "%s %d\n", what, slot);
	resume_with(m, line);
}

static void top_key(struct menu *m, int k)
{
	int it = top_item(m, m->top);

	if (k == K_UP && m->top > 0)
		m->top--;
	else if (k == K_DOWN && m->top < top_count(m) - 1)
		m->top++;
	else if (k == K_B || (k == K_A && it == IT_CONTINUE))
		resume_with(m, NULL);
	else if (k != K_A)
		return;
	else if (it == IT_SAVE)
		open_page(m, PAGE_SAVE);
	else if (it == IT_LOAD)
		open_page(m, PAGE_LOAD);
	else if (it == IT_RESET)
		open_page(m, PAGE_RESET);
	else if (it == IT_CHEATS)
		open_page(m, PAGE_CHEATS);
	else if (it == IT_CONTROLS)
		open_page(m, PAGE_CONTROLS);
	else if (it == IT_NATIVE)
		resume_with(m, "MENU_TOGGLE\n");
	else if (it == IT_EXIT)
		m->done = DONE_EXIT;
}

static void slots_key(struct menu *m, int k)
{
	int load = m->page == PAGE_LOAD;

	if (k == K_B) {
		m->page = PAGE_TOP;
		return;
	}
	if (m->sel < 0)
		return;
	if (k == K_UP || k == K_DOWN) {
		int step = k == K_UP ? -1 : 1;
		int i = m->sel + step;

		/* empty slots cannot be loaded: pass over them */
		if (load)
			i = used_from(m, i, step);
		if (i >= 0 && i < slot_rows(m))
			m->sel = i;
	} else if (k == K_A && load) {
		slot_command(m, "LOAD_STATE_SLOT",
			     slot_number(row_slot(m, m->sel)));
	} else if (k == K_A && !m->used[row_slot(m, m->sel)]) {
		slot_command(m, "SAVE_STATE_SLOT", row_slot(m, m->sel));
	} else if (k == K_A) {
		m->slot = row_slot(m, m->sel);
		m->page = PAGE_OVERWRITE;
		m->sel = 0;		/* No */
	}
}

static void overwrite_key(struct menu *m, int k)
{
	if (k == K_UP) {
		m->sel = 0;
	} else if (k == K_DOWN) {
		m->sel = 1;
	} else if (k == K_A && m->sel == 1) {
		slot_command(m, "SAVE_STATE_SLOT", m->slot);
	} else if (k == K_A || k == K_B) {
		m->page = PAGE_SAVE;
		m->sel = m->slot - 1;
	}
}

static void menu_key(struct menu *m, int k)
{
	int page = m->page;

	m->rip_from = 0;
	switch (m->page) {
	case PAGE_TOP:
		top_key(m, k);
		break;
	case PAGE_SAVE:
	case PAGE_LOAD:
		slots_key(m, k);
		break;
	case PAGE_OVERWRITE:
		overwrite_key(m, k);
		break;
	case PAGE_RESET:
		if (k == K_UP)
			m->sel = 0;
		else if (k == K_DOWN)
			m->sel = 1;
		else if (k == K_A && m->sel == 1)
			resume_with(m, "RESET\n");
		else if (k == K_A || k == K_B)
			m->page = PAGE_TOP;
		break;
	case PAGE_CHEATS:
		if (k == K_B)
			m->page = PAGE_TOP;
		else if (k == K_UP && m->sel > 0)
			m->sel--;
		else if (k == K_DOWN && m->sel >= 0 &&
			 m->sel < m->ncheats - 1)
			m->sel++;
		else if (k == K_A && m->sel >= 0)
			m->cheats[m->sel].on = !m->cheats[m->sel].on;
		break;
	case PAGE_CONTROLS:
		if (k == K_B)
			m->page = PAGE_TOP;
		break;
	}
#ifdef X7_HEADLESS
	/* a page change is otherwise only visible in the pixels */
	if (m->page != page)
		fprintf(stderr, "x7fe: ingame page %d\n", m->page);
#endif
	/* A that left the menu where it is (a cheat on or off): the press
	 * shows on the row. One that opened a page or closed the menu
	 * shows the result at once */
	if (k == K_A && m->page == page && !m->done && m->page != PAGE_CONTROLS)
		m->rip_from = now_ms();
	m->dirty = 1;
}

/* ------------------------------------------------------------- the menu */

/* until something ends it: a choice, or the game or the console */
static void menu_loop(struct menu *m, struct game *g)
{
	while (!m->done) {
		struct pollfd fds[WATCH_MAX];
		int k, wait = 200;	/* to look for a pending SIGTERM */

		game_check(g);
		/* it died, or someone else let it go on */
		if (g->exited || !g->stopped) {
			m->done = DONE_FORCED;
			break;
		}
		if (term_pending(g->pid)) {
			g->term_sent = 1;	/* never add a second */
			if (!g->term_at)
				g->term_at = now_ms();
			m->done = DONE_FORCED;
			break;
		}
		if (quit_sig) {
			m->done = DONE_FORCED;
			break;
		}
		/* a VOL or FN+VOL step while the menu is up: the pill, as
		 * the frontend and the emulators show it */
		if (overlay_menu_tick(&wait))
			m->dirty = 1;
		if (m->dirty)
			draw_menu(m);
		k = watch_wait_ms();
		if (k >= 0 && k < wait)
			wait = k;
		/* the toast fades: the menu is drawn again at 60 fps (it is
		 * all 2D, over a still picture) */
		if (m->toast[0] && now_ms() < m->toast_until &&
		    toast_alpha_at(m->toast_from, m->toast_until) < 32) {
			m->dirty = 1;
			if (wait > 16)
				wait = 16;
		}
		/* the same while a press shows, and once more as it ends */
		if (m->rip_from) {
			float grow;
			int a;

			if (!ripple_at(now_ms() - m->rip_from, &grow, &a))
				m->rip_from = 0;
			m->dirty = 1;
			if (wait > 16)
				wait = 16;
		}
#ifdef X7_HEADLESS
		wait = 16;
		vm_now += 16;
#endif
		nap(g, fds, watch_fds(fds, WATCH_MAX), wait);
		if (watch_read()) {	/* FN again: Continue */
			resume_with(m, NULL);
			continue;
		}
		while (!m->done && (k = watch_key()) >= 0) {
			/* with the raw pad grabbed x7-hwmon sees no button:
			 * keep the screen from dimming under the menu */
			if (watch_raw_grab())
				display_active();
			menu_key(m, k);
		}
		if (m->toast[0] && now_ms() >= m->toast_until) {
			m->toast[0] = 0;
			m->dirty = 1;
		}
#ifdef X7_HEADLESS
		if (script_done())
			m->done = DONE_FORCED;
#endif
	}
}

static int memory_short(void)
{
	char path[600], line[128];
	long kb = -1;
	FILE *f;

	path_of(path, sizeof(path), "/proc/meminfo");
	f = fopen(path, "re");
	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f))
		if (sscanf(line, "MemAvailable: %ld", &kb) == 1)
			break;
	fclose(f);
	if (kb < 0 || kb >= MENU_MIN_FREE_KB)
		return 0;
	fprintf(stderr, "x7-frontend: only %ld kB of memory available: "
		"no menu over the game\n", kb);
	return 1;
}

void ingame_menu(struct game *g)
{
	struct menu m;
	int i;

	/* none over a game that is already on its way out (Exit Game, the
	 * power-off script): stopped, it could not finish saving */
	if (g->term_sent || term_pending(g->pid) || memory_short() ||
	    game_stop(g))
		return;
	/* before anything is drawn: from here on the buttons are ours */
	watch_menu(1);

	memset(&m, 0, sizeof(m));
	m.retroarch = strcmp(g->emu, "pcsx4all") != 0;
	{
		char path[600];

		/* x7-launch writes it when it starts an app */
		path_of(path, sizeof(path), "/run/x7-emu.app");
		m.app = g->app || !access(path, F_OK);
		m.port = g->app == GAME_PORT;
	}
	m.no_native = !sec_native_menu_allowed();
	/* RESET is a command-line on the emulator's channel: RetroArch takes
	 * it for every core (pcsx_remipsed included), PCSX4All takes it too.
	 * A port or an app has the short menu and no reset command. */
	m.can_reset = !m.app && !m.port && emu_has_reset(g->emu);
	m.dirty = 1;
#ifdef X7_HEADLESS
	/* the test build says which menu it is (a native port's is an
	 * app's: Continue, Exit Game) */
	fprintf(stderr, "x7fe: ingame menu rows=%d app=%d port=%d reset=%d\n",
		top_count(&m), m.app, m.port, m.can_reset);
#endif
	if (!fb_overlay_open()) {
		/* only the composed frame, not all of gfx_alloc(): the
		 * game needs its memory */
		gfx_hi = malloc(480 * sizeof(*gfx_hi));
		if (gfx_hi) {
			gfx_set_clip(0, 0, 640, 480);
			read_info(&m);
			read_cheats(&m);
			/* the save the player made as this menu last closed
			 * (an app has no state of its own) */
			if (!m.app)
				last_toast(&m, g->pid);
			if (g->notice)
				say(&m, g->notice);
			overlay_menu_open();
			menu_loop(&m, g);
			overlay_menu_close();
		}
	}

	/* the one way out: whatever ended the menu, everything goes back */
	if (m.done == DONE_FORCED && !g->exited)
		send_commands(&m, NULL);	/* the cheats, if it can */
	if (m.done == DONE_EXIT && !m.app && g->folder && g->entry &&
	    !g->place_pending && !launch_from_switcher()) {
		/* Exit Game leaves the game as before, but its old position
		 * would be stale: the switcher must not offer it. A game
		 * opened from the switcher is different: Exit must keep the
		 * entry and the state it was opened with (wait_game marks it
		 * older, so only a switcher pick loads it). A place not yet
		 * loaded is not stale: nothing was played from it */
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: position cleared %s %s\n",
			g->folder, g->entry);
#endif
		positions_clear(g->folder, g->entry);
	}
	if (m.done == DONE_EXIT)
		g->left = 1;
	if (m.done == DONE_EXIT || quit_sig)
		game_quit(g);		/* delivered when it goes on */
	/* A game that is gone has left the screen to others, and one that
	 * runs again is drawing: its old picture is only put back while it
	 * is still stopped. The scaler we switched off is switched back on
	 * unless it is gone */
	game_check(g);
	fb_overlay_close(!g->exited && g->stopped, !g->exited);
	watch_menu(0);
	if (!g->exited) {
		kill(stop_target(g), SIGCONT);
		g->stopped = 0;
	}
	unguard();

	free(gfx_hi);
	gfx_hi = NULL;
	for (i = 0; i < m.ncheats; i++)
		free(m.cheats[i].desc);
	free(m.cheats);
	free(m.pattern);
	free(m.cheat_file);
#ifdef __GLIBC__
	malloc_trim(0);
#endif
}
