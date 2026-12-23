/* The frontend's side of the emulator session, taken out of ingame.c,
 * the frontend's launch files and security.c as they are (run-tests.sh makes fe_*.h):
 *
 *   fe read <info file>...	the reader's answers
 *   fe fill <patterns>		the strict filler and the menu's own
 *   fe send <work dir>		what each command writes to the FIFO
 */
#define _GNU_SOURCE
#include <limits.h>
#include <stdint.h>

#include "positions.h"
#include "security.h"
#include "session.h"

static const char *g_info = "";

/* the frontend's path_of(): here the two files it may name are ours */
static void path_of(char *dst, size_t n, const char *file)
{
	if (!strcmp(file, "/run/x7-emu.info"))
		snprintf(dst, n, "%s", g_info);
	else if (!strcmp(file, "/run/x7-emu.cmd"))
		snprintf(dst, n, "%s", x7s_fifo);
	else
		snprintf(dst, n, "%s", file);
}

#define INFO_FILE	"/run/x7-emu.info"
#define EMU_INFO	"/run/x7-emu.info"
#define CMD_FIFO	"/run/x7-emu.cmd"
#define EMU_CMD		"/run/x7-emu.cmd"
#define N_(s)		(s)
#define T(s)		(s)

#include "fe_defs.h"		/* INFO_LINE_MAX, INFO_BYTES, SEC_LIMIT_SLOT */

int sec_play_limit_slot(void) { return SEC_LIMIT_SLOT; }
int sec_play_left_s(void) { return 120; }	/* sec_play_banner() asks */

struct cheat {
	int index;
	int on, was;
	char *desc;
};

enum { DONE_NO, DONE_RESUME };

struct menu {
	char *pattern, *cheat_file;
	struct cheat *cheats;
	int ncheats;
	int last_slot, last_ok;
	int done;
	const char *toast;
};

static void say(struct menu *m, const char *msg) { m->toast = msg; }

#include "fe_security.h"
#include "fe_ingame.h"

/* the launch files' own lines come out of limit_reached() and resume_tick(); what
 * they ask of the rest of the frontend is made up here */
struct game { int term_sent; };
static int time_up, resume_pending;

#include "fe_launch_types.h"	/* struct play, RESUME_WAIT_MS */

static void game_quit(struct game *g) { g->term_sent = 1; }
int sec_resume_pending(const char *folder, const char *entry)
{
	(void)folder;
	(void)entry;
	return resume_pending;
}
const char *sec_resume_state(void)
{
	return "/share/saves/snes/Game.state10";
}
int sec_resume_done(const char *folder, const char *entry)
{
	(void)folder;
	(void)entry;
	resume_pending = 0;
	return 0;
}
int positions_clear(const char *folder, const char *entry)
{
	(void)folder;
	(void)entry;
	return 0;
}
static void place_mark_older(struct play *p, const struct position_id *id)
{
	(void)p;
	(void)id;
}
static void power_resume_settled(void) {}
static int unlink_state(const char *path) { (void)path; return 0; }

#include "fe_launch.h"

/* ------------------------------------------------------------- reading */

static void read_one(const char *file)
{
	static const char *const keys[] = { "emu=", "state=", "cheats=", "last=" };
	const char *id = x7s_name(file);
	char val[INFO_LINE_MAX], path[600];
	struct menu m;
	size_t k;
	int slot, ok;

	g_info = file;
	for (k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
		printf("%s fe.%.*s ", id, (int)strlen(keys[k]) - 1, keys[k]);
		if (x7_info_get(keys[k], val, sizeof(val)))
			fputs("-", stdout);
		else
			x7s_esc(val);
		putchar('\n');
	}
	memset(&m, 0, sizeof(m));
	read_info(&m);
	printf("%s menu.states %s\n", id, m.pattern ? "yes" : "no");
	printf("%s menu.cheat_file %s\n", id, m.cheat_file ? "yes" : "no");
	if (m.last_slot < 0)
		printf("%s menu.last -\n", id);
	else
		printf("%s menu.last %d %s\n", id, m.last_slot,
		       m.last_ok ? "ok" : "fail");
	printf("%s menu.reset_row %s\n", id, emu_has_reset(NULL) ? "yes" : "no");
	/* what x7-position's last_result() answers, for the comparison */
	ok = 0;
	slot = -1;
	if (!x7_info_get("last=", val, sizeof(val)) && parse_last(val, &slot, &ok))
		slot = -1;
	printf("%s fe.verdict99 %d\n", id, slot == 99 ? ok : -1);
	printf("%s launch.ready %s\n", id, emu_info_ready() ? "yes" : "no");
	printf("%s launch.limit_path ", id);
	if (limit_state_path(path, sizeof(path)))
		fputs("-", stdout);
	else
		x7s_esc(path);
	putchar('\n');
	free(m.pattern);
	free(m.cheat_file);
}

/* ------------------------------------------------------------- filling */

static void fill(const char *corpus)
{
	static char buf[8192];
	char path[4200], *id, *pattern;
	FILE *f = fopen(corpus, "r");

	if (!f)
		exit(2);
	while (x7s_pattern(f, buf, sizeof(buf), &id, &pattern)) {
		printf("%s strict ", id);
		if (sec_state_path(path, sizeof(path), pattern, 99))
			fputs("refused", stdout);
		else
			x7s_esc(path);
		printf("\n%s menu-slot_path ", id);
		if (slot_path(pattern, "99", path, sizeof(path)))
			fputs("refused", stdout);
		else
			x7s_esc(path);
		printf("\n%s menu-quick-save ", id);
		if (slot_path(pattern, "", path, sizeof(path)))
			fputs("refused", stdout);
		else
			x7s_esc(path);
		putchar('\n');
	}
	fclose(f);
}

/* the writers' own names for their slots (rows of pattern and file): does
 * each filler arrive at them? */
static void names(const char *rows)
{
	static char line[16384];
	char path[4200];
	FILE *f = fopen(rows, "r");

	if (!f)
		exit(2);
	while (fgets(line, sizeof(line), f)) {
		char *tag = strtok(line, "\t"), *slot = strtok(NULL, "\t");
		char *pattern = strtok(NULL, "\t"), *file = strtok(NULL, "\n");

		if (!file)
			exit(2);
		/* RetroArch's slot 0 has no number: the menu gives none
		 * (PCSX4All's has one, as every other slot) */
		printf("%s slot %s strict=%s menu=%s", tag, slot,
		       sec_state_path(path, sizeof(path), pattern, atoi(slot)) ?
		       "refused" : strcmp(path, file) ? "differs" : "same",
		       slot_path(pattern, slot, path, sizeof(path)) ?
		       "refused" : strcmp(path, file) ? "differs" : "same");
		if (!strcmp(slot, "0"))
			printf(" menu-with-no-number=%s",
			       slot_path(pattern, "", path, sizeof(path)) ?
			       "refused" : strcmp(path, file) ? "differs" : "same");
		putchar('\n');
	}
	fclose(f);
}

/* ------------------------------------------------------------- sending */

struct act {
	const char *what;	/* the slot command, or the whole action */
	int slot;		/* -1: what is the whole line, NULL = none */
	int ncheats;		/* changed cheats to send with it */
};

static void send_menu(void *arg)
{
	const struct act *a = arg;
	static struct cheat c[1000];
	struct menu m;
	int i, taken = 0;

	memset(&m, 0, sizeof(m));
	m.cheats = c;
	m.ncheats = a->ncheats;
	for (i = 0; i < a->ncheats; i++) {
		c[i].index = i;
		c[i].on = i % 2 ? 0 : 1;
		c[i].was = !c[i].on;
	}
	if (a->slot >= 0)
		slot_command(&m, a->what, a->slot);
	else
		resume_with(&m, a->what);
	for (i = 0; i < a->ncheats; i++)
		/* was moves only when the line went out */
		taken += c[i].was == (i % 2 ? 0 : 1);
	printf(" menu=%s", m.done == DONE_RESUME ? "closes" : "stays");
	if (m.toast)
		printf(" toast=\"%s\"", m.toast);
	if (a->ncheats)
		printf(" cheats-sent=%d/%d", taken, a->ncheats);
}

enum { L_SAVE_LIMIT, L_LOAD_LIMIT, L_LOAD_POS, L_BOTH, L_BANNER };

static void send_launch(void *arg)
{
	int what = *(int *)arg;
	struct game g = { 0 };
	struct play p;
	char banner[48];
	int ev;

	memset(&p, 0, sizeof(p));
	p.folder = "snes";
	p.entry = "Game";
	resume_pending = what == L_LOAD_LIMIT || what == L_BOTH;
	p.resumed = !resume_pending;
	p.pos_pending = what == L_LOAD_POS || what == L_BOTH;
	if (what == L_SAVE_LIMIT) {
		limit_reached(&p, &g, 1000);
	} else if (what >= L_BANNER) {
		ev = what == L_BANNER ? SEC_WARN_10 :
		     what == L_BANNER + 1 ? SEC_WARN_2 : SEC_OVER;
		if (!sec_play_banner(banner, sizeof(banner), ev))
			exit(2);
		printf(" sent=%s", emu_send(banner) ? "no" : "yes");
	} else {
		resume_tick(&p, 1000);
		printf(" resume=%s position=%s",
		       p.resumed ? "settled" : "waits",
		       p.pos_pending ? "waits" : "none");
	}
}

static void send(const char *dir)
{
	static const struct act main_cases[] = {
		{ "SAVE_STATE_SLOT", 1, 0 },
		{ NULL, -1, 0 },		/* Continue, nothing changed */
		{ NULL, -1, 3 },		/* Continue, three cheats */
		{ "RESET\n", -1, 2 },
		{ NULL, -1, 300 },		/* more than one PIPE_BUF */
		{ "LOAD_STATE_SLOT", 2, 300 },
	};
	static const char *const main_names[] = {
		"menu Save-slot-1", "menu Continue", "menu Continue+3-cheats",
		"menu Reset+2-cheats", "menu Continue+300-cheats",
		"menu Load-slot-2+300-cheats"
	};
	static const struct { const char *what; int slot; } plain[] = {
		{ "SAVE_STATE_SLOT", 0 }, { "SAVE_STATE_SLOT", 9 },
		{ "LOAD_STATE_SLOT", 0 }, { "LOAD_STATE_SLOT", 9 },
		{ "LOAD_STATE_SLOT", 10 },	/* the Time's-up row */
		{ "MENU_TOGGLE\n", -1 }, { "RESET\n", -1 },
	};
	static const char *const launch_names[] = {
		"launch time-up save", "launch time-up state load",
		"launch position load", "launch both pending",
		"launch banner 10 min", "launch banner 2 min",
		"launch banner time up"
	};
	static char info[600];
	size_t i;
	FILE *f;

	snprintf(x7s_fifo, sizeof(x7s_fifo), "%s/fe.cmd", dir);
	for (i = 0; i < sizeof(main_cases) / sizeof(main_cases[0]); i++)
		x7s_fifo_cases(main_names[i], send_menu, (void *)&main_cases[i]);
	/* the other lines: the bytes, with a reader */
	for (i = 0; i < sizeof(plain) / sizeof(plain[0]); i++) {
		struct act a = { plain[i].what, plain[i].slot, 0 };
		char got[256];
		int rfd;

		unlink(x7s_fifo);
		if (mkfifo(x7s_fifo, 0600))
			exit(2);
		rfd = open(x7s_fifo, O_RDONLY | O_NONBLOCK);
		printf("menu %.*s %d:", (int)strcspn(a.what, "\n"), a.what,
		       a.slot);
		send_menu(&a);
		printf(" bytes=");
		x7s_drain(rfd, got, sizeof(got));
		x7s_esc(got);
		putchar('\n');
		close(rfd);
	}
	/* launch_play.c: a game whose info file is there */
	snprintf(info, sizeof(info), "%s/fe.info", dir);
	f = fopen(info, "w");
	if (!f || fputs("state=/share/saves/snes/Game.state%d\n", f) < 0 ||
	    fclose(f))
		exit(2);
	g_info = info;
	for (i = 0; i < sizeof(launch_names) / sizeof(launch_names[0]); i++) {
		int what = (int)i;

		x7s_fifo_cases(launch_names[i], send_launch, &what);
	}
	/* and before the file: nothing is loaded yet */
	unlink(info);
	{
		int what = L_LOAD_POS;

		x7s_fifo_cases("launch position load, no info file",
			       send_launch, &what);
	}
}

int main(int argc, char **argv)
{
	int i;

	if (argc > 2 && !strcmp(argv[1], "read"))
		for (i = 2; i < argc; i++)
			read_one(argv[i]);
	else if (argc == 3 && !strcmp(argv[1], "fill"))
		fill(argv[2]);
	else if (argc == 3 && !strcmp(argv[1], "names"))
		names(argv[2]);
	else if (argc == 3 && !strcmp(argv[1], "send"))
		send(argv[2]);
	else
		return 2;
	return 0;
}
