// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-perfstat - run a command and report the CPU's performance counters
 * for it and everything it starts, as JSON. No linux-tools-perf: this is
 * perf_event_open(2) and a page of arithmetic.
 *
 *   x7-perfstat [-o FILE] [--events a,b,c] [--raw NAME=0xNN]... [--user]
 *               [--best-effort] [--no-derived] -- COMMAND [ARG]...
 *   x7-perfstat --list
 *
 * docs/PERF-HARNESS.md section 6 is the contract (output format, exit
 * statuses, which 74K events are trusted). In short: the exit status is the
 * command's; 2 is bad usage; 4 is "no counter could be opened" (the
 * command is then not run, unless --best-effort says run it anyway).
 *
 * The events are the kernel's own for the MIPS 74K
 * (arch/mips/kernel/perf_event_mipsxx.c): cycles and instructions on any
 * counter, branches 0x27 (even) and mispredicts (odd), L1 instruction
 * cache accesses 0x06 (even) and misses 0x86 (odd), L1 data cache accesses
 * 0x97 and misses 0x98 (odd only); a raw config above 0x7f asks for an odd
 * counter. Off MIPS the same names are the generic cache events, so the
 * tool and its tests run on a PC.
 *
 * With more events than counters the kernel multiplexes them: each runs for
 * part of the time. Every counter is read with its enabled and running
 * times and scaled by enabled/running, and says so when it was.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/perf_event.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_EVENTS	24
#define NAME_MAX_LEN	32

enum { EXIT_USAGE = 2, EXIT_NOCOUNTERS = 4 };

/* an event the tool knows */
struct def {
	const char *name;
	unsigned type;
	unsigned long long config;
	int in_default;		/* counted without --events */
};

/* an event of this run, and what happened to it */
struct ev {
	char name[NAME_MAX_LEN];
	unsigned type;
	unsigned long long config;
	int fd;
	int err;		/* errno from perf_event_open, 0 ok */
	unsigned long long raw, enabled, running;
};

#define CACHE(id, op, res) \
	((unsigned long long)(id) | ((unsigned long long)(op) << 8) | \
	 ((unsigned long long)(res) << 16))

/* the table, in the order of the output */
static const struct def table[] = {
	{ "cycles", PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES, 1 },
	{ "instructions", PERF_TYPE_HARDWARE, PERF_COUNT_HW_INSTRUCTIONS, 1 },
	{ "branches", PERF_TYPE_HARDWARE, PERF_COUNT_HW_BRANCH_INSTRUCTIONS, 1 },
	{ "branch_misses", PERF_TYPE_HARDWARE, PERF_COUNT_HW_BRANCH_MISSES, 1 },
#ifdef __mips__
	{ "l1i_access", PERF_TYPE_RAW, 0x06, 1 },
	{ "l1i_miss", PERF_TYPE_RAW, 0x86, 1 },
	{ "l1d_access", PERF_TYPE_RAW, 0x97, 1 },
	{ "l1d_miss", PERF_TYPE_RAW, 0x98, 1 },
#else
	{ "l1i_access", PERF_TYPE_HW_CACHE,
	  CACHE(PERF_COUNT_HW_CACHE_L1I, PERF_COUNT_HW_CACHE_OP_READ,
		PERF_COUNT_HW_CACHE_RESULT_ACCESS), 1 },
	{ "l1i_miss", PERF_TYPE_HW_CACHE,
	  CACHE(PERF_COUNT_HW_CACHE_L1I, PERF_COUNT_HW_CACHE_OP_READ,
		PERF_COUNT_HW_CACHE_RESULT_MISS), 1 },
	{ "l1d_access", PERF_TYPE_HW_CACHE,
	  CACHE(PERF_COUNT_HW_CACHE_L1D, PERF_COUNT_HW_CACHE_OP_READ,
		PERF_COUNT_HW_CACHE_RESULT_ACCESS), 1 },
	{ "l1d_miss", PERF_TYPE_HW_CACHE,
	  CACHE(PERF_COUNT_HW_CACHE_L1D, PERF_COUNT_HW_CACHE_OP_READ,
		PERF_COUNT_HW_CACHE_RESULT_MISS), 1 },
#endif
	/* software events: no PMU needed, never multiplexed; by name only */
	{ "task_clock_ns", PERF_TYPE_SOFTWARE, PERF_COUNT_SW_TASK_CLOCK, 0 },
	{ "context_switches", PERF_TYPE_SOFTWARE, PERF_COUNT_SW_CONTEXT_SWITCHES, 0 },
	{ "page_faults", PERF_TYPE_SOFTWARE, PERF_COUNT_SW_PAGE_FAULTS, 0 },
	{ "cpu_migrations", PERF_TYPE_SOFTWARE, PERF_COUNT_SW_CPU_MIGRATIONS, 0 },
};

#define NTABLE	(sizeof(table) / sizeof(table[0]))

static struct ev evs[MAX_EVENTS];
static int nevs;
static volatile pid_t child_pid;

/* Ctrl-C or a TERM for x7-perfstat is meant for the command: pass it on, and
 * go on waiting, so that the counters of what ran are still reported */
static void forward_signal(int sig)
{
	if (child_pid > 0)
		kill(child_pid, sig);
}

static void __attribute__((noreturn, format(printf, 1, 2)))
usage_error(const char *fmt, ...)
{
	va_list ap;

	fprintf(stderr, "x7-perfstat: ");
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	fprintf(stderr, "usage: x7-perfstat [-o FILE] [--events a,b,c] "
		"[--raw NAME=0xNN]... [--user] [--best-effort] [--no-derived] "
		"-- COMMAND [ARG]...\n       x7-perfstat --list\n");
	exit(EXIT_USAGE);
}

static int perf_open(struct perf_event_attr *attr, pid_t pid)
{
	return (int)syscall(__NR_perf_event_open, attr, pid, -1, -1,
			    PERF_FLAG_FD_CLOEXEC);
}

static int paranoid(void)
{
	FILE *f = fopen("/proc/sys/kernel/perf_event_paranoid", "re");
	int v = -99;

	if (f) {
		if (fscanf(f, "%d", &v) != 1)
			v = -99;
		fclose(f);
	}
	return v;
}

/* the reason an open failed, in words (docs/PERF-HARNESS.md section 6) */
static const char *why(int e, char *buf, size_t n)
{
	switch (e) {
	case ENOSYS:
		return "this kernel has no perf_event_open (CONFIG_PERF_EVENTS)";
	case EACCES:
	case EPERM:
		snprintf(buf, n, "perf_event_paranoid is %d: run as root or lower it",
			 paranoid());
		return buf;
	case ENOENT:
	case ENODEV:
	case EOPNOTSUPP:
	case EINVAL:
		return "this CPU has no hardware performance counters, or not this event";
	case EMFILE:
		return "too many open files";
	case EBUSY:
		return "the counters are in use by something else";
	}
	return strerror(e);
}

static const char *errno_name(int e)
{
	switch (e) {
	case ENOSYS: return "ENOSYS";
	case EACCES: return "EACCES";
	case EPERM: return "EPERM";
	case ENOENT: return "ENOENT";
	case ENODEV: return "ENODEV";
	case EOPNOTSUPP: return "EOPNOTSUPP";
	case EINVAL: return "EINVAL";
	case EBUSY: return "EBUSY";
	case EMFILE: return "EMFILE";
	}
	return "E?";
}

/* ------------------------------------------------------------------ JSON */

static void jstr(FILE *f, const char *s)
{
	fputc('"', f);
	for (; *s; s++) {
		unsigned char c = (unsigned char)*s;

		if (c == '"' || c == '\\')
			fprintf(f, "\\%c", c);
		else if (c < 0x20 || c == 0x7f)
			fprintf(f, "\\u%04x", c);
		else
			fputc(c, f);
	}
	fputc('"', f);
}

/* ---------------------------------------------------------------- events */

static const struct def *find_event(const char *name, size_t n)
{
	size_t i;

	for (i = 0; i < NTABLE; i++)
		if (strlen(table[i].name) == n && !strncmp(table[i].name, name, n))
			return &table[i];
	return NULL;
}

static void add_event(const char *name, unsigned type, unsigned long long config)
{
	int i;

	for (i = 0; i < nevs; i++)
		if (!strcmp(evs[i].name, name))
			return;
	if (nevs == MAX_EVENTS)
		usage_error("more than %d events", MAX_EVENTS);
	memset(&evs[nevs], 0, sizeof(evs[nevs]));
	snprintf(evs[nevs].name, sizeof(evs[nevs].name), "%s", name);
	evs[nevs].type = type;
	evs[nevs].config = config;
	evs[nevs].fd = -1;
	nevs++;
}

static void add_raw(const char *spec)
{
	const char *eq = strchr(spec, '=');
	char *end, name[NAME_MAX_LEN];
	size_t n;
	unsigned long long v;

	if (!eq || eq == spec)
		usage_error("--raw wants NAME=0xNN, not \"%s\"", spec);
	n = (size_t)(eq - spec);
	if (n >= NAME_MAX_LEN || strspn(spec, "abcdefghijklmnopqrstuvwxyz"
					"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") < n)
		usage_error("a --raw name is letters, digits and _ (at most %d)",
			    NAME_MAX_LEN - 1);
	errno = 0;
	v = strtoull(eq + 1, &end, 0);
	if (errno || end == eq + 1 || *end || v > 0x3ff)
		usage_error("--raw %s: the event number must be 0..0x3ff", spec);
	memcpy(name, spec, n);
	name[n] = 0;
	add_event(name, PERF_TYPE_RAW, v);
}

static void add_event_list(char *list)
{
	char *tok, *save = NULL;

	for (tok = strtok_r(list, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
		const struct def *d = find_event(tok, strlen(tok));

		if (!d)
			usage_error("unknown event \"%s\" (x7-perfstat --list)", tok);
		add_event(d->name, d->type, d->config);
	}
}

static int open_event(struct ev *e, pid_t pid, int user_only, int on_exec)
{
	struct perf_event_attr a;

	memset(&a, 0, sizeof(a));
	a.size = sizeof(a);
	a.type = e->type;
	a.config = e->config;
	a.read_format = PERF_FORMAT_TOTAL_TIME_ENABLED | PERF_FORMAT_TOTAL_TIME_RUNNING;
	a.disabled = 1;
	a.inherit = 1;
	a.enable_on_exec = on_exec;
	a.exclude_hv = 1;
	a.exclude_kernel = user_only;
	e->fd = perf_open(&a, pid);
	e->err = e->fd < 0 ? errno : 0;
	return e->fd;
}

/* ------------------------------------------------------------------ main */

static int cmd_list(void)
{
	size_t i;
	char buf[96];
	struct ev e;

	printf("{\"tool\":\"x7-perfstat\",\"version\":1,\"pmu\":");
#ifdef __mips__
	printf("\"mips\"");
#else
	printf("\"generic\"");
#endif
	printf(",\"perf_event_paranoid\":%d,\"events\":{", paranoid());
	for (i = 0; i < NTABLE; i++) {
		memset(&e, 0, sizeof(e));
		snprintf(e.name, sizeof(e.name), "%s", table[i].name);
		e.type = table[i].type;
		e.config = table[i].config;
		/* open it on this very process, only to see whether it can be */
		open_event(&e, 0, 0, 0);
		printf("%s\"%s\":", i ? "," : "", e.name);
		if (e.fd >= 0) {
			printf("\"ok\"");
			close(e.fd);
		} else {
			printf("{\"errno\":\"%s\",\"reason\":", errno_name(e.err));
			jstr(stdout, why(e.err, buf, sizeof(buf)));
			printf("}");
		}
	}
	printf("}}\n");
	return 0;
}

static double now_s(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static unsigned long long scaled(const struct ev *e)
{
	if (!e->running)
		return 0;
	if (e->running >= e->enabled)
		return e->raw;
	return (unsigned long long)llround((long double)e->raw *
					   (long double)e->enabled / (long double)e->running);
}

static const struct ev *by_name(const char *name)
{
	int i;

	for (i = 0; i < nevs; i++)
		if (!strcmp(evs[i].name, name) && evs[i].fd >= 0)
			return &evs[i];
	return NULL;
}

static void print_result(FILE *out, int argc, char **cmd, int exit_code,
			 double wall, const struct rusage *ru, int derived,
			 const char *notes)
{
	int i, first = 1, any = 0;
	char buf[96];
	const struct ev *cy, *in, *b, *bm, *li, *ld;

	(void)argc;
	fprintf(out, "{\"tool\":\"x7-perfstat\",\"version\":1,\"command\":");
	{
		char line[1024];
		size_t used = 0;

		line[0] = 0;
		for (i = 0; cmd[i] && used < sizeof(line) - 1; i++) {
			int n = snprintf(line + used, sizeof(line) - used, "%s%s",
					 i ? " " : "", cmd[i]);

			if (n < 0 || (size_t)n >= sizeof(line) - used)
				break;		/* cut: the line is only a label */
			used += (size_t)n;
		}
		jstr(out, line);
	}
	fprintf(out, ",\"exit\":%d,\"wall_s\":%.6f,\"user_s\":%.6f,\"sys_s\":%.6f,"
		"\"maxrss_kb\":%ld,\"minor_faults\":%ld,\"major_faults\":%ld,"
		"\"ctx_voluntary\":%ld,\"ctx_involuntary\":%ld,",
		exit_code, wall,
		(double)ru->ru_utime.tv_sec + (double)ru->ru_utime.tv_usec / 1e6,
		(double)ru->ru_stime.tv_sec + (double)ru->ru_stime.tv_usec / 1e6,
		ru->ru_maxrss, ru->ru_minflt, ru->ru_majflt, ru->ru_nvcsw,
		ru->ru_nivcsw);
#ifdef __mips__
	fprintf(out, "\"pmu\":\"mips/74K\",");
#else
	fprintf(out, "\"pmu\":null,");
#endif
	/* the flat totals, scaled */
	fprintf(out, "\"counters\":{");
	for (i = 0; i < nevs; i++) {
		if (evs[i].fd < 0)
			continue;
		fprintf(out, "%s\"%s\":%llu", first ? "" : ",", evs[i].name, scaled(&evs[i]));
		first = 0;
		any = 1;
	}
	fprintf(out, "},\"counter_detail\":{");
	first = 1;
	for (i = 0; i < nevs; i++) {
		if (evs[i].fd < 0)
			continue;
		fprintf(out, "%s\"%s\":{\"value\":%llu,\"raw\":%llu,\"enabled_ns\":%llu,"
			"\"running_ns\":%llu,\"scaled\":%s}", first ? "" : ",", evs[i].name,
			scaled(&evs[i]), evs[i].raw, evs[i].enabled, evs[i].running,
			evs[i].running && evs[i].running < evs[i].enabled ? "true" : "false");
		first = 0;
	}
	fprintf(out, "},\"counters_missing\":{");
	first = 1;
	for (i = 0; i < nevs; i++) {
		if (evs[i].fd >= 0)
			continue;
		fprintf(out, "%s\"%s\":", first ? "" : ",", evs[i].name);
		jstr(out, why(evs[i].err, buf, sizeof(buf)));
		first = 0;
	}
	fprintf(out, "}");
	if (derived && any) {
		cy = by_name("cycles");
		in = by_name("instructions");
		b = by_name("branches");
		bm = by_name("branch_misses");
		li = by_name("l1i_miss");
		ld = by_name("l1d_miss");
		fprintf(out, ",\"derived\":{");
		first = 1;
		if (cy && in && scaled(cy)) {
			fprintf(out, "\"ipc\":%.4f", (double)scaled(in) / (double)scaled(cy));
			first = 0;
		}
		if (in && li && scaled(in)) {
			fprintf(out, "%s\"l1i_mpki\":%.3f", first ? "" : ",",
				1000.0 * (double)scaled(li) / (double)scaled(in));
			first = 0;
		}
		if (in && ld && scaled(in)) {
			fprintf(out, "%s\"l1d_mpki\":%.3f", first ? "" : ",",
				1000.0 * (double)scaled(ld) / (double)scaled(in));
			first = 0;
		}
		if (b && bm && scaled(b)) {
			fprintf(out, "%s\"branch_miss_pct\":%.3f", first ? "" : ",",
				100.0 * (double)scaled(bm) / (double)scaled(b));
			first = 0;
		}
		fprintf(out, "}");
	}
	fprintf(out, ",\"notes\":[%s]}\n", notes);
}

static void print_error(FILE *out, int e, const char *what)
{
	char buf[96];

	fprintf(out, "{\"tool\":\"x7-perfstat\",\"error\":");
	jstr(out, what && *what ? what : why(e, buf, sizeof(buf)));
	fprintf(out, ",\"errno\":%d,\"errno_name\":\"%s\"}\n", e, errno_name(e));
}

int main(int argc, char **argv)
{
	const char *outfile = NULL;
	int user_only = 0, best_effort = 0, derived = 1, i, opened = 0;
	int have_events = 0;
	char **cmd = NULL;
	int sync_pipe[2], exec_pipe[2], st = 0;
	pid_t pid;
	struct rusage ru;
	double t0, wall;
	FILE *out = stdout;
	int code = 0, first_err = 0;
	char notes[256] = "";
	sigset_t chld;

	for (i = 1; i < argc; i++) {
		const char *a = argv[i];

		if (!strcmp(a, "--")) {
			cmd = argv + i + 1;
			break;
		} else if (!strcmp(a, "--list")) {
			return cmd_list();
		} else if (!strcmp(a, "-o") && i + 1 < argc) {
			outfile = argv[++i];
		} else if (!strcmp(a, "--events") && i + 1 < argc) {
			char *copy = strdup(argv[++i]);

			if (!copy)
				usage_error("out of memory");
			add_event_list(copy);
			free(copy);
			have_events = 1;
		} else if (!strcmp(a, "--raw") && i + 1 < argc) {
			add_raw(argv[++i]);
			have_events = 1;
		} else if (!strcmp(a, "--user")) {
			user_only = 1;
		} else if (!strcmp(a, "--best-effort")) {
			best_effort = 1;
		} else if (!strcmp(a, "--no-derived")) {
			derived = 0;
		} else {
			usage_error("what is \"%s\"?", a);
		}
	}
	if (!cmd || !cmd[0])
		usage_error("no command given after --");
	if (!have_events) {
		size_t k;

		for (k = 0; k < NTABLE; k++)
			if (table[k].in_default)
				add_event(table[k].name, table[k].type, table[k].config);
	}
	if (outfile) {
		out = fopen(outfile, "we");
		if (!out) {
			fprintf(stderr, "x7-perfstat: cannot write %s: %s\n", outfile,
				strerror(errno));
			return EXIT_USAGE;
		}
	}

	sigemptyset(&chld);
	sigaddset(&chld, SIGCHLD);
	sigprocmask(SIG_BLOCK, &chld, NULL);
	if (pipe2(sync_pipe, O_CLOEXEC) || pipe2(exec_pipe, O_CLOEXEC)) {
		perror("x7-perfstat: pipe");
		return EXIT_USAGE;
	}
	pid = fork();
	if (pid < 0) {
		perror("x7-perfstat: fork");
		return EXIT_USAGE;
	}
	if (pid == 0) {
		char c;
		int e;

		sigprocmask(SIG_UNBLOCK, &chld, NULL);
		/* wait until the counters are set up on this pid, then exec:
		 * they switch on at the exec (enable_on_exec) */
		if (read(sync_pipe[0], &c, 1) != 1 || c != 'g')
			_exit(127);
		execvp(cmd[0], cmd);
		e = errno;
		if (write(exec_pipe[1], &e, sizeof(e)) < 0)
			_exit(127);
		_exit(127);
	}
	close(sync_pipe[0]);
	close(exec_pipe[1]);
	child_pid = pid;
	{
		struct sigaction sa;
		static const int fwd[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT };
		size_t k;

		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = forward_signal;
		sigemptyset(&sa.sa_mask);
		for (k = 0; k < sizeof(fwd) / sizeof(fwd[0]); k++)
			sigaction(fwd[k], &sa, NULL);
	}

	for (i = 0; i < nevs; i++) {
		if (open_event(&evs[i], pid, user_only, 1) >= 0)
			opened++;
		else if (!first_err)
			first_err = evs[i].err;
	}
	if (!opened && !best_effort) {
		char what[160], buf[96];

		kill(pid, SIGKILL);
		waitpid(pid, &st, 0);
		snprintf(what, sizeof(what), "no counter could be opened: %s",
			 why(first_err, buf, sizeof(buf)));
		print_error(out, first_err, what);
		fprintf(stderr, "x7-perfstat: %s\n", what);
		if (outfile)
			fclose(out);
		return EXIT_NOCOUNTERS;
	}
	if (!opened)
		snprintf(notes, sizeof(notes), "\"no counter could be opened: the "
			 "command ran without them\"");

	t0 = now_s();
	if (write(sync_pipe[1], "g", 1) != 1) {
		kill(pid, SIGKILL);
		waitpid(pid, &st, 0);
		return EXIT_USAGE;
	}
	close(sync_pipe[1]);
	/* The 74K's counters are 32 bits wide: at 900 MHz "cycles" wraps every
	 * 4.7 s, and the kernel only notices a wrap when it reads the counter
	 * (always, with a PMU interrupt; at a context switch or a read without
	 * one). So the counters are read twice a second while the command
	 * runs; the read costs a few system calls. SIGCHLD wakes the wait at
	 * once when the command ends. */
	for (;;) {
		struct timespec half = { 0, 500000000 };
		pid_t r = wait4(pid, &st, WNOHANG, &ru);

		if (r == pid)
			break;
		if (r < 0 && errno != EINTR) {
			perror("x7-perfstat: wait");
			return EXIT_USAGE;
		}
		sigtimedwait(&chld, NULL, &half);
		for (i = 0; i < nevs; i++) {
			unsigned long long dummy[3];

			if (evs[i].fd >= 0 && read(evs[i].fd, dummy, sizeof(dummy)) < 0)
				continue;
		}
	}
	wall = now_s() - t0;

	for (i = 0; i < nevs; i++) {
		struct { unsigned long long v, en, run; } r;

		if (evs[i].fd < 0)
			continue;
		if (read(evs[i].fd, &r, sizeof(r)) != (ssize_t)sizeof(r)) {
			evs[i].err = errno ? errno : EIO;
			close(evs[i].fd);
			evs[i].fd = -1;
			continue;
		}
		evs[i].raw = r.v;
		evs[i].enabled = r.en;
		evs[i].running = r.run;
	}
	if (WIFEXITED(st))
		code = WEXITSTATUS(st);
	else if (WIFSIGNALED(st))
		code = 128 + WTERMSIG(st);
	{
		int e = 0;

		if (read(exec_pipe[0], &e, sizeof(e)) == (ssize_t)sizeof(e) && e) {
			fprintf(stderr, "x7-perfstat: cannot run %s: %s\n", cmd[0], strerror(e));
			code = 127;
		}
	}
	print_result(out, argc, cmd, code, wall, &ru, derived, notes);
	if (outfile)
		fclose(out);
	return code;
}
