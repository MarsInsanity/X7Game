/* The sandbox's relay for a libretro port: under_saves(), one_slot_pattern()
 * and relay_emu_file(), taken out of x7-sandbox.c as they are (run-tests.sh
 * makes relay.h). The box's /run is SB_RUN (given on the compile line).
 *
 *   relay file <saves dir> <real /run> <in> <out>	one info file through
 *   relay show <saves dir> <real /run> <in>...		the same, printed
 *   relay fill <saves dir> <patterns>			would state= pass?
 */
#define _GNU_SOURCE
#include <limits.h>
#include <stdint.h>

#include "session.h"

static char saves_dir[256];
static int run_dir;

#include "relay_defs.h"		/* INFO_MAX, CHEATS_MAX, INFO_NAME */
#include "relay.h"

static size_t slurp_file(const char *path, char *buf, size_t n)
{
	FILE *f = fopen(path, "r");
	size_t got = 0;

	if (f) {
		got = fread(buf, 1, n - 1, f);
		fclose(f);
	}
	buf[got] = 0;
	return got;
}

/* in as the box's x7-emu.info, relayed: its bytes outside in buf, or -1
 * when there is none */
static long relay_one(const char *real_run, const char *in, char *buf, size_t n)
{
	static char data[65536];
	char box[600], out[600];
	FILE *f;
	size_t len;

	f = fopen(in, "r");
	if (!f)
		exit(2);
	len = fread(data, 1, sizeof(data), f);
	fclose(f);
	snprintf(box, sizeof(box), SB_RUN "/%s", INFO_NAME);
	f = fopen(box, "w");
	if (!f || fwrite(data, 1, len, f) != len || fclose(f))
		exit(2);
	snprintf(out, sizeof(out), "%s/%s", real_run, INFO_NAME);
	unlink(out);
	relay_emu_file(INFO_NAME, INFO_MAX, 0);
	if (access(out, F_OK))
		return -1;
	return (long)slurp_file(out, buf, n);
}

int main(int argc, char **argv)
{
	static char buf[65536];
	long len;
	int i;

	if (argc < 4)
		return 2;
	snprintf(saves_dir, sizeof(saves_dir), "%s", argv[2]);
	if (!strcmp(argv[1], "fill") && argc == 4) {
		static char line[8192];
		char *id, *pattern;
		FILE *f = fopen(argv[3], "r");

		if (!f)
			return 2;
		while (x7s_pattern(f, line, sizeof(line), &id, &pattern))
			printf("%s sandbox one_slot=%s under_saves=%s\n", id,
			       one_slot_pattern(pattern) ? "yes" : "no",
			       under_saves(pattern) ? "yes" : "no");
		fclose(f);
		return 0;
	}
	run_dir = open(argv[3], O_RDONLY | O_DIRECTORY);
	if (run_dir < 0)
		return 2;
	if (!strcmp(argv[1], "file") && argc == 6) {
		FILE *f;

		len = relay_one(argv[3], argv[4], buf, sizeof(buf));
		if (len < 0)
			return 1;
		f = fopen(argv[5], "w");
		if (!f || fwrite(buf, 1, (size_t)len, f) != (size_t)len ||
		    fclose(f))
			return 2;
		return 0;
	}
	if (!strcmp(argv[1], "show"))
		for (i = 4; i < argc; i++) {
			len = relay_one(argv[3], argv[i], buf, sizeof(buf));
			printf("%s relay ", x7s_name(argv[i]));
			if (len < 0)
				fputs("no file", stdout);
			else
				x7s_esc_n(buf, (size_t)len);
			putchar('\n');
		}
	else
		return 2;
	return 0;
}
