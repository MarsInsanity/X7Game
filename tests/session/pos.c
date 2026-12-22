/* x7-position's side of the emulator session: the program itself, included
 * whole (built with -DX7P_TEST -Dmain=x7p_main), so that its parser, its
 * pattern filler and its sender are the real ones.
 *
 *   pos read <info file>...
 *   pos fill <patterns>
 *   pos send <work dir>
 */
#include "x7-position.c"
#undef main

#include "session.h"

static void read_one(const char *file)
{
	const char *id = x7s_name(file);
	struct emu_info e;

	setenv("X7P_EMU_INFO", file, 1);
	if (info_read(&e)) {
		printf("%s pos.read no\n", id);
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
	else if (argc == 3 && !strcmp(argv[1], "send")) {
		snprintf(x7s_fifo, sizeof(x7s_fifo), "%s/pos.cmd", argv[2]);
		setenv("X7P_EMU_CMD", x7s_fifo, 1);
		x7s_fifo_cases("x7-position SAVE_STATE_SLOT 99", send_save, NULL);
	} else
		return 2;
	return 0;
}
