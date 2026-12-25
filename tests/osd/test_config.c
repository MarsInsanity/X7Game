/* RetroArch's config files written atomically (0012): the patched
 * config_file_write() (config_write.h, taken from config_file.c by
 * run-tests.sh, with x7_atomic.h) on a real file system. A write that fails
 * (a card full: RLIMIT_FSIZE here) or a process killed in the middle of it
 * leaves the old file.
 *   test_config <dir> */
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#define PATH_MAX_LENGTH 4096
#define CONF_FILE_FLG_MODIFIED (1 << 0)
#define RARCH_WARN(...) ((void)0)
#define fopen_utf8 fopen

typedef struct { unsigned flags; } config_file_t;

static const char *body;

static bool string_is_empty(const char *s)
{
	return !s || !*s;
}

static void config_file_dump(config_file_t *conf, FILE *file, bool sort)
{
	(void)conf;
	(void)sort;
	fputs(body, file);
}

#include "x7_atomic.h"
#include "config_write.h"

static char path[PATH_MAX_LENGTH], tmp[PATH_MAX_LENGTH + 8];
static int fails;

static void check(bool ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		fails++;
}

static void old(void)
{
	FILE *f = fopen(path, "w");

	fputs("old", f);
	fclose(f);
}

static bool holds(const char *want)
{
	static char b[32768];
	FILE *f = fopen(path, "r");
	size_t n = 0;

	if (f) {
		n = fread(b, 1, sizeof(b) - 1, f);
		fclose(f);
	}
	b[n] = 0;
	return f && !strcmp(b, want);
}

int main(int argc, char **argv)
{
	static char big[20000];
	struct rlimit lim = { 100, RLIM_INFINITY }, was;
	config_file_t conf = { CONF_FILE_FLG_MODIFIED };
	int st = 0;
	bool ret;
	pid_t pid;

	(void)argc;
	snprintf(path, sizeof(path), "%s/retroarch.cfg", argv[1]);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	memset(big, 'a', sizeof(big) - 1);
	body = big;

	old();
	check(config_file_write(&conf, path, true) && holds(big) &&
		access(tmp, F_OK) && !(conf.flags & CONF_FILE_FLG_MODIFIED),
		"a whole write replaces the file");

	old();
	conf.flags = CONF_FILE_FLG_MODIFIED;
	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		setrlimit(RLIMIT_FSIZE, &lim);
		config_file_write(&conf, path, true);
		_exit(0);
	}
	waitpid(pid, &st, 0);
	check(WIFSIGNALED(st) && holds("old"),
		"killed in the middle of the write: the old file");

	getrlimit(RLIMIT_FSIZE, &was);
	signal(SIGXFSZ, SIG_IGN);
	setrlimit(RLIMIT_FSIZE, &lim);
	ret = config_file_write(&conf, path, true);
	setrlimit(RLIMIT_FSIZE, &was);
	check(!ret && holds("old") && access(tmp, F_OK) &&
		(conf.flags & CONF_FILE_FLG_MODIFIED),
		"a card full: false, the old file, no temporary one, still to be saved");

	body = "";
	check(config_file_write(&conf, path, true) && holds(""),
		"an empty list is written too");
	return fails != 0;
}
