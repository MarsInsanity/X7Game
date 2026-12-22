/* Shared by the emulator-session programs: printing a value so that a
 * golden file shows every byte of it, and the six states of the command
 * FIFO every sender is tried against. */
#ifndef X7_SESSION_H
#define X7_SESSION_H

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* s with everything that is not plain printable ASCII written \xNN; a long
 * run of one character as c{n}, so an over-long value stays readable */
static inline void x7s_esc_n(const char *s, size_t n)
{
	size_t i, run;

	putchar('"');
	for (i = 0; i < n; i += run) {
		unsigned char c = (unsigned char)s[i];

		for (run = 1; i + run < n && s[i + run] == s[i]; run++)
			;
		if (run < 8)
			run = 1;
		if (c == '\n')
			fputs("\\n", stdout);
		else if (c == '\r')
			fputs("\\r", stdout);
		else if (c == '"' || c == '\\')
			printf("\\%c", c);
		else if (c < 0x20 || c >= 0x7f)
			printf("\\x%02x", c);
		else
			putchar(c);
		if (run > 1)
			printf("{%zu}", run);
	}
	putchar('"');
}

static inline void x7s_esc(const char *s)
{
	x7s_esc_n(s, strlen(s));
}

/* the last part of a path: the name a golden file gives an input */
static inline const char *x7s_name(const char *path)
{
	const char *slash = strrchr(path, '/');

	return slash ? slash + 1 : path;
}

/* One line of a corpus of patterns: "<id> TAB <pattern>". 0 at the end */
static inline int x7s_pattern(FILE *f, char *buf, size_t n, char **id,
			      char **pattern)
{
	char *tab;

	if (!fgets(buf, (int)n, f))
		return 0;
	buf[strcspn(buf, "\n")] = 0;
	tab = strchr(buf, '\t');
	if (!tab) {
		fprintf(stderr, "a pattern line with no tab: %s\n", buf);
		exit(2);
	}
	*tab = 0;
	*id = buf;
	*pattern = tab + 1;
	return 1;
}

/* ------------------------------------------------------------- the FIFO */

/* where the sender under test is pointed */
static char x7s_fifo[600];

/* sends once; prints what the sender itself would know of the outcome */
typedef void (*x7s_send_fn)(void *arg);

static inline long x7s_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

/* everything waiting in fd; how much of it is not the filler 'x' is left
 * at the start of buf */
static inline size_t x7s_drain(int fd, char *buf, size_t n)
{
	char chunk[4096];
	size_t got = 0;
	ssize_t r, i;

	while ((r = read(fd, chunk, sizeof(chunk))) > 0)
		for (i = 0; i < r; i++)
			if (chunk[i] != 'x' && got + 1 < n)
				buf[got++] = chunk[i];
	buf[got] = 0;
	return got;
}

static inline void x7s_call(x7s_send_fn send, void *arg)
{
	long t0 = x7s_ms(), t;

	alarm(10);		/* a sender that blocks ends the run */
	send(arg);
	alarm(0);
	t = x7s_ms() - t0;
	if (t < 500)
		printf(" at-once");
	else if (t >= 800 && t < 5000)
		printf(" waits-about-1s");
	else
		printf(" took-%ld-ms", t);
}

static inline void x7s_fifo_cases(const char *name, x7s_send_fn send, void *arg)
{
	static const char *const cases[] = {
		"reader", "missing", "no-reader", "full", "plain-file",
		"link-to-fifo"
	};
	char other[640], got[16384], fill[4096];
	size_t i, n;

	signal(SIGPIPE, SIG_IGN);
	snprintf(other, sizeof(other), "%s.other", x7s_fifo);
	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const char *c = cases[i];
		int rfd = -1, wfd = -1;
		struct stat st;
		FILE *f;

		unlink(x7s_fifo);
		unlink(other);
		printf("%s [%s]:", name, c);
		if (!strcmp(c, "reader") || !strcmp(c, "full") ||
		    !strcmp(c, "no-reader")) {
			if (mkfifo(x7s_fifo, 0600))
				exit(2);
		}
		if (!strcmp(c, "reader") || !strcmp(c, "full"))
			rfd = open(x7s_fifo, O_RDONLY | O_NONBLOCK);
		if (!strcmp(c, "full")) {
			wfd = open(x7s_fifo, O_WRONLY | O_NONBLOCK);
			memset(fill, 'x', sizeof(fill));
			while (write(wfd, fill, sizeof(fill)) > 0)
				;
			while (write(wfd, fill, 1) > 0)
				;
		}
		if (!strcmp(c, "plain-file")) {
			f = fopen(x7s_fifo, "w");
			if (!f)
				exit(2);
			fclose(f);
		}
		if (!strcmp(c, "link-to-fifo")) {
			if (mkfifo(other, 0600) || symlink(other, x7s_fifo))
				exit(2);
			rfd = open(other, O_RDONLY | O_NONBLOCK);
		}
		fflush(stdout);
		x7s_call(send, arg);
		if (rfd >= 0) {
			if (wfd >= 0)
				close(wfd);
			n = x7s_drain(rfd, got, sizeof(got));
			printf(" bytes=");
			x7s_esc_n(got, n);
			close(rfd);
		}
		if (!strcmp(c, "missing") && !lstat(x7s_fifo, &st))
			printf(" CREATED-THE-PATH");
		if (!strcmp(c, "plain-file") && !stat(x7s_fifo, &st) &&
		    st.st_size)
			printf(" WROTE-THE-PLAIN-FILE");
		putchar('\n');
	}
	unlink(x7s_fifo);
	unlink(other);
}

#endif
