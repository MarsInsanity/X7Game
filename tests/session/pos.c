/* x7-position's side of the emulator session: the program itself, included
 * whole (built with -DX7P_TEST -Dmain=x7p_main), so that its parser, its
 * pattern filler and its sender are the real ones.
 *
 *   pos read <info file>...
 *   pos fill <patterns>
 *   pos send <work dir>
 *   pos save <work dir> <info file>...
 */
#define _GNU_SOURCE
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* "save" runs save_state() itself: the state files and the clock are made
 * up, and the emulator takes its turn where the program sleeps between two
 * looks */
static int x7s_stat(const char *path, struct stat *st);
static int x7s_clock(struct timespec *ts);
static int x7s_tick(long us);
#define stat(path, st)		x7s_stat(path, st)
#define clock_gettime(id, ts)	x7s_clock(ts)
#define usleep(us)		x7s_tick(us)
#include "x7-position.c"
#undef main
#undef stat
#undef clock_gettime
#undef usleep

#include "session.h"

static void read_one(const char *file)
{
	const char *id = x7s_name(file);
	struct emu_info e;
	int rc;

	setenv("X7P_EMU_INFO", file, 1);
	rc = info_read(&e);
	if (rc) {
		if (rc == -1)
			printf("%s pos.read no\n", id);
		else		/* INFO_DAMAGED */
			printf("%s pos.emu refused\n%s pos.state refused\n"
			       "%s pos.last refused\n%s pos.verdict99 refused\n",
			       id, id, id, id);
		return;
	}
	printf("%s pos.emu ", id);
	x7s_esc(e.emu);
	printf("\n%s pos.state ", id);
	x7s_esc(e.state);
	printf("\n%s pos.last ", id);
	x7s_esc(e.last);
	printf("\n%s pos.verdict99 %d\n", id, last_result(e.last));
}

static void fill(const char *corpus)
{
	static char buf[8192];
	char path[PATH_MAX_LEN], *id, *pattern;
	FILE *f = fopen(corpus, "r");

	if (!f)
		exit(2);
	while (x7s_pattern(f, buf, sizeof(buf), &id, &pattern)) {
		struct emu_info e;

		printf("%s lenient ", id);
		/* as save_state() gets it: cut to the field's size, and an
		 * empty one is no pattern */
		snprintf(e.state, sizeof(e.state), "%s", pattern);
		if (!e.state[0])
			fputs("refused (no state= line)", stdout);
		else if (state_path(path, sizeof(path), e.state, 99))
			fputs("refused", stdout);
		else
			x7s_esc(path);
		putchar('\n');
	}
	fclose(f);
}

static void names(const char *rows)
{
	static char line[16384];
	char path[PATH_MAX_LEN];
	FILE *f = fopen(rows, "r");

	if (!f)
		exit(2);
	while (fgets(line, sizeof(line), f)) {
		char *tag = strtok(line, "\t"), *slot = strtok(NULL, "\t");
		char *pattern = strtok(NULL, "\t"), *file = strtok(NULL, "\n");

		if (!file)
			exit(2);
		printf("%s slot %s lenient=%s\n", tag, slot,
		       state_path(path, sizeof(path), pattern, atoi(slot)) ?
		       "refused" : strcmp(path, file) ? "differs" : "same");
	}
	fclose(f);
}

static void send_save(void *arg)
{
	(void)arg;
	printf(" sent=%s", emu_send("SAVE_STATE_SLOT 99\n") ? "no" : "yes");
}

/* How it is when the save starts */
static const struct start {
	const char *name;
	int old_state;		/* both state files are there, from before */
	int leftover;		/* the info file's last= is an earlier "ok" */
	int clean;		/* an undamaged info file, with no last= */
	int no_stat;		/* the card gives an error for the state file
				   once, at the first look */
} starts[] = {
	{ "", 0, 0, 0, 0 },
	{ "again-", 1, 1, 0, 0 },
	{ "clean-", 0, 0, 1, 0 },
	{ "card-error-", 1, 1, 0, 1 },
};
/* What the emulator does with the command: the state file it writes (or
 * none), and whether the info file is the damaged one, with its last= */
static const struct deed {
	const char *name;
	int file;		/* of state_file[], -1 none */
	int says;
} deeds[] = {
	{ "writes-Game", 0, 0 },
	{ "writes-Other", 1, 0 },
	{ "says-only", -1, 1 },
	{ "writes-Game-and-says", 0, 1 },
};
static const char *const state_file[2] = {
	"/share/saves/snes/Game.state99", "/share/saves/snes/Other.state99"
};
static int state_time[2];	/* when each was written; 0 = not there */
static const struct deed *deed;
static int emu_fd, asked, no_stat;
static long long clock_us;
static char info_now[600], info_then[600];
static char looked[PATH_MAX_LEN];	/* the state file the program checks */

static int x7s_stat(const char *path, struct stat *st)
{
	int i;

	snprintf(looked, sizeof(looked), "%s", path);
	if (no_stat) {
		no_stat = 0;
		errno = EIO;
		return -1;
	}
	for (i = 0; i < 2; i++) {
		if (strcmp(path, state_file[i]) || !state_time[i])
			continue;
		memset(st, 0, sizeof(*st));
		st->st_mtim.tv_sec = state_time[i];
		return 0;
	}
	errno = ENOENT;
	return -1;
}

static int x7s_clock(struct timespec *ts)
{
	ts->tv_sec = clock_us / 1000000;
	ts->tv_nsec = clock_us % 1000000 * 1000;
	return 0;
}

static int x7s_tick(long us)
{
	char buf[64];
	ssize_t n = read(emu_fd, buf, sizeof(buf));

	if (n == 19 && !memcmp(buf, "SAVE_STATE_SLOT 99\n", 19)) {
		asked = 1;
		if (deed->file >= 0)
			state_time[deed->file]++;
		if (deed->says && rename(info_then, info_now))
			exit(2);
	}
	clock_us += us;
	return 0;
}

/* the info file as it is before the command (how: the start) or, without
 * how, after it */
static void info_copy(const char *from, const char *to, const struct start *how)
{
	static char buf[200000];
	FILE *f = fopen(from, "r"), *t = fopen(to, "w");
	size_t n, i;

	if (!f || !t)
		exit(2);
	n = fread(buf, 1, sizeof(buf), f);
	if (how && how->clean)
		n = (size_t)sprintf(buf, "emu=retroarch\n"
				    "state=/share/saves/snes/Game.state%%d\n");
	for (i = 0; i < n; i++) {
		if (how && !how->leftover && i + 9 <= n &&
		    !memcmp(buf + i, "last=save", 9))
			memcpy(buf + i, "last=load", 9);
		if (how && how->leftover && i + 5 <= n &&
		    !memcmp(buf + i, " fail", 5)) {
			fputs(" ok", t);
			i += 4;
		} else {
			fputc(buf[i], t);
		}
	}
	fclose(f);
	fclose(t);
}

static void saves(const char *file)
{
	size_t s, i;

	for (s = 0; s < sizeof(starts) / sizeof(starts[0]); s++)
	for (i = 0; i < sizeof(deeds) / sizeof(deeds[0]); i++) {
		int r;

		deed = &deeds[i];
		if (starts[s].clean && !deed->says)
			continue;	/* no damage in it at all */
		state_time[0] = state_time[1] = starts[s].old_state;
		no_stat = starts[s].no_stat;
		asked = 0;
		looked[0] = 0;
		info_copy(file, info_now, &starts[s]);
		info_copy(file, info_then, NULL);
		r = save_state();
		printf("%s %s%s: %s, emulator wrote %s, checked ",
		       x7s_name(file), starts[s].name, deed->name,
		       asked ? "asked" : "not asked",
		       asked && deed->file >= 0 ? state_file[deed->file] :
		       "nothing");
		x7s_esc(looked);
		printf(", %s\n", r ? "refused" : "saved");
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
	else if (argc > 3 && !strcmp(argv[1], "save")) {
		snprintf(info_now, sizeof(info_now), "%s/save.info", argv[2]);
		snprintf(info_then, sizeof(info_then), "%s/save.then", argv[2]);
		snprintf(x7s_fifo, sizeof(x7s_fifo), "%s/save.cmd", argv[2]);
		setenv("X7P_EMU_INFO", info_now, 1);
		setenv("X7P_EMU_CMD", x7s_fifo, 1);
		if (mkfifo(x7s_fifo, 0600) ||
		    (emu_fd = open(x7s_fifo, O_RDWR | O_NONBLOCK)) < 0)
			return 2;
		for (i = 3; i < argc; i++)
			saves(argv[i]);
	} else if (argc == 3 && !strcmp(argv[1], "send")) {
		snprintf(x7s_fifo, sizeof(x7s_fifo), "%s/pos.cmd", argv[2]);
		setenv("X7P_EMU_CMD", x7s_fifo, 1);
		x7s_fifo_cases("x7-position SAVE_STATE_SLOT 99", send_save, NULL);
	} else
		return 2;
	return 0;
}
