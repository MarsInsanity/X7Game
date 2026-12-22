// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * hwmon-util - what every part of x7-hwmon uses: the clock, the event log,
 * small files (read, key=value, atomic write), numbers, starting a program.
 */
#include "hwmon.h"

static const char *const cat_name[] = { "SYSTEM", "BUTTON", "AUDIO", "POWER", "USB", "CARDS" };
static const char *const cat_color[] = { "1;37", "1;36", "1;35", "1;33", "1;34", "1;32" };

FILE *event_log;
int use_color = 1;
/* print the lines on stdout too: always for --status (x7-browser reads it
 * through a pipe); in monitor mode only on a terminal, or when the event log
 * could not be opened (init sends the monitor's stdout to /dev/null) */
int to_stdout = 1;

/* ------------------------------------------------------------------ util */

double uptime(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_BOOTTIME, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* /run is a small tmpfs in RAM and every button press is logged: once the
 * event log passes EVENT_LOG_MAX, cut it in place to its newest
 * EVENT_LOG_KEEP bytes (from the start of a line). The file is not renamed
 * and stays open in append mode, so "tail -f" (x7-console) keeps following
 * it. On any error the log simply carries on as it is. */
static void cap_event_log(void)
{
	long size = ftell(event_log);
	int fd = fileno(event_log);
	char *keep, *start;
	ssize_t n;

	if (size <= EVENT_LOG_MAX || fd < 0)
		return;
	keep = malloc(EVENT_LOG_KEEP);
	if (!keep)
		return;
	n = pread(fd, keep, EVENT_LOG_KEEP, (off_t)size - EVENT_LOG_KEEP);
	start = n > 0 ? memchr(keep, '\n', n) : NULL;
	if (start && ftruncate(fd, 0) == 0) {
		start++;
		/* O_APPEND: this lands at the start of the now empty file */
		if (write(fd, start, keep + n - start) < 0) {
			/* nothing to do: the log starts again from empty */
		}
		fseek(event_log, 0, SEEK_END);	/* stdio: the file changed under it */
	}
	free(keep);
}

void say(enum cat c, const char *fmt, ...)
{
	char msg[512];
	double t = uptime();
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	if (to_stdout) {
		if (use_color)
			printf("[%7.2f] \033[%sm%-6s\033[0m %s\n", t, cat_color[c], cat_name[c], msg);
		else
			printf("[%7.2f] %-6s %s\n", t, cat_name[c], msg);
		fflush(stdout);
	}
	if (event_log) {
		fprintf(event_log, "[%7.2f] %-6s %s\n", t, cat_name[c], msg);
		fflush(event_log);
		cap_event_log();
	}
}

/* read a small sysfs file into buf (trailing newline removed); 0 = ok */
int read_file(const char *path, char *buf, size_t len)
{
	ssize_t n;
	int fd = open(path, O_RDONLY | O_CLOEXEC);

	if (fd < 0)
		return -1;
	n = read(fd, buf, len - 1);
	close(fd);
	if (n < 0)
		return -1;
	buf[n] = 0;
	while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == ' '))
		buf[--n] = 0;
	return 0;
}

long read_long(const char *path, long fallback)
{
	char buf[64];

	if (read_file(path, buf, sizeof(buf)))
		return fallback;
	return strtol(buf, NULL, 10);
}

/* first path matching a glob pattern, or "" */
void find_path(const char *pattern, char *out, size_t len)
{
	glob_t g;

	out[0] = 0;
	if (glob(pattern, 0, NULL, &g) == 0) {
		if (g.gl_pathc > 0)
			snprintf(out, len, "%s", g.gl_pathv[0]);
		globfree(&g);
	}
}

/* Call cb for every "key=value" line of path. A line that is not one, or
 * one too long to hold, is skipped on its own: one damaged line costs only
 * itself, not the file. The last line of a key wins (cb applies each as it
 * comes). 0 = the file was read, -1 = not there. */
int for_each_key(const char *path, key_line_fn cb, void *arg)
{
	char line[256];
	FILE *f = fopen(path, "re");

	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		size_t len = strlen(line);
		char *eq;

		if (len == sizeof(line) - 1 && line[len - 1] != '\n') {
			int c;		/* over-long line: drop the rest of it */

			while ((c = fgetc(f)) != EOF && c != '\n')
				;
			continue;
		}
		line[strcspn(line, "\r\n")] = 0;
		eq = strchr(line, '=');
		if (!eq || eq == line)
			continue;	/* not key=value */
		*eq = 0;
		cb(line, eq + 1, arg);
	}
	fclose(f);
	return 0;
}

struct conf_want {
	const char *key;
	char *out;
	size_t len;
	int found;
};

static void conf_take(const char *key, char *value, void *arg)
{
	struct conf_want *w = arg;

	if (strcmp(key, w->key))
		return;
	snprintf(w->out, w->len, "%s", value);
	w->found = 0;
}

/* value of KEY=... in /run/x7game.conf (the defaults, then x7game.cfg from
 * the SD card, copied at boot: the last line wins); 0 = found */
int conf_get(const char *key, char *out, size_t len)
{
	struct conf_want w = { key, out, len, -1 };

	for_each_key(CONF, conf_take, &w);
	return w.found;
}

/* Write a state file through a temporary one and a rename, so a reader
 * never sees half of it and a power cut leaves the old file. 0 = written. */
int write_atomic(const char *path, const char *tmp,
			void (*text)(FILE *f, const void *arg), const void *arg)
{
	FILE *f = fopen(tmp, "we");

	if (!f)
		return -1;
	text(f, arg);
	if (fclose(f) || rename(tmp, path)) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

/* Start a program detached from us. A failed execv must be seen by the
 * caller: this is the power-off, so with the failure hidden the console
 * would stay on and power_off() would never try again. The pipe is closed
 * by a successful exec (O_CLOEXEC), so a byte in it is the errno of a
 * failure. The child's pid, or -1. */
pid_t run_detached(char *const argv[])
{
	int pfd[2], err;
	pid_t pid;
	ssize_t n;

	if (pipe2(pfd, O_CLOEXEC))
		return -1;
	pid = fork();
	if (pid < 0) {
		err = errno;
		close(pfd[0]);
		close(pfd[1]);
		errno = err;
		return -1;
	}
	if (pid == 0) {
		close(pfd[0]);
		execv(argv[0], argv);
		err = errno;
		if (write(pfd[1], &err, sizeof(err)) < 0) {
			/* the parent reads a closed pipe: still a failed exec */
		}
		_exit(127);
	}
	close(pfd[1]);
	do
		n = read(pfd[0], &err, sizeof(err));
	while (n < 0 && errno == EINTR);
	close(pfd[0]);
	if (n == (ssize_t)sizeof(err)) {
		errno = err;
		return -1;
	}
	return pid;
}

void format_size(unsigned long long bytes, char *out, size_t len)
{
	if (bytes >= 1000000000ULL)
		snprintf(out, len, "%llu.%llu GB", bytes / 1000000000ULL,
			 (bytes % 1000000000ULL) / 100000000ULL);
	else
		snprintf(out, len, "%llu MB", bytes / 1000000ULL);
}

/* a whole number, nothing but blanks around it; 0 = ok */
int parse_num(const char *s, long *out)
{
	char *end;
	long v;

	errno = 0;
	v = strtol(s, &end, 10);
	if (end == s || errno)
		return -1;
	while (*end == ' ' || *end == '\t')
		end++;
	if (*end)
		return -1;
	*out = v;
	return 0;
}

/* the same, but wide enough for a wall-clock time after 2038 */
int parse_ll(const char *s, long long *out)
{
	char *end;
	long long v;

	errno = 0;
	v = strtoll(s, &end, 10);
	if (end == s || errno)
		return -1;
	while (*end == ' ' || *end == '\t')
		end++;
	if (*end)
		return -1;
	*out = v;
	return 0;
}

char *value_of(char *line, const char *key)
{
	size_t n = strlen(key);

	if (strncmp(line, key, n) || line[n] != '=')
		return NULL;
	return line + n + 1;
}
