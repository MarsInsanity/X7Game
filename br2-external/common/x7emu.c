// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7emu - the session with the emulator that runs, see x7emu.h.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "x7emu.h"

#define RETRY_MS	50		/* between two tries of a full FIFO */

/* ------------------------------------------------------------- sending */

int x7emu_open(const char *path, int how)
{
	struct stat st;
	int fd;

	/* no O_CREAT: a FIFO that is not there must stay not there, and
	 * O_NONBLOCK fails at once when nobody has it open */
	fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC |
		  (how & X7EMU_FOLLOW ? 0 : O_NOFOLLOW));
	if (fd < 0)
		return -1;
	/* a planted file is not written */
	if (fstat(fd, &st) || !S_ISFIFO(st.st_mode)) {
		close(fd);
		return -1;
	}
	return fd;
}

int x7emu_write(int fd, const char *text, int wait_ms)
{
	size_t len = strlen(text);

	if (len > PIPE_BUF) {
		errno = EMSGSIZE;
		return X7EMU_NOBODY;
	}
	for (;;) {
		ssize_t n = write(fd, text, len);

		if (n == (ssize_t)len)
			return X7EMU_SENT;
		if (n < 0 && errno == EINTR)
			continue;
		if (n >= 0 || errno != EAGAIN)
			return X7EMU_NOBODY;
		if (wait_ms <= 0)
			return X7EMU_FULL;
		usleep(RETRY_MS * 1000);
		wait_ms -= RETRY_MS;
	}
}

int x7emu_send(const char *path, const char *text, int wait_ms, int how)
{
	int fd = x7emu_open(path, how), rc, err;

	if (fd < 0)
		return X7EMU_NOBODY;
	rc = x7emu_write(fd, text, wait_ms);
	err = errno;
	close(fd);
	errno = err;
	return rc;
}

/* ------------------------------------------------------- the info file */

/* fgets(), but every byte it read is taken off *left, a NUL byte too: a
 * file of those is not read to its end. 0 at the end, or the budget spent */
static int read_part(char *buf, size_t n, FILE *f, size_t *left)
{
	size_t len = 0;
	int c = 0;

	if (!*left)
		return 0;
	while (len + 1 < n && c != '\n' && (c = getc(f)) != EOF)
		buf[len++] = (char)c;
	buf[len] = 0;
	if (len >= *left) {
		*left = 0;
		return 0;	/* past the budget: the rest is not read */
	}
	*left -= len;
	return len > 0;
}

int x7emu_next_line(char *buf, size_t n, FILE *f, size_t *left)
{
	while (read_part(buf, n, f, left)) {
		size_t len = strlen(buf);
		int whole = len && buf[len - 1] == '\n';

		if (whole || feof(f)) {
			if (whole)
				buf[len - 1] = 0;
			/* a file written on a PC, or by a port's own code,
			 * can end its lines with CR LF: the CR is no part of
			 * the value */
			len = strlen(buf);
			if (len && buf[len - 1] == '\r')
				buf[len - 1] = 0;
			return 1;
		}
		/* too long: skip to its end */
		while (read_part(buf, n, f, left)) {
			len = strlen(buf);
			if (len && buf[len - 1] == '\n')
				break;
		}
	}
	return 0;
}

int x7emu_info_find(FILE *f, const char *key, char *dst, size_t n)
{
	char line[X7EMU_LINE_MAX];
	size_t left = X7EMU_INFO_BYTES;
	size_t klen = strlen(key);

	while (x7emu_next_line(line, sizeof(line), f, &left)) {
		size_t len;

		if (strncmp(line, key, klen))
			continue;
		len = strlen(line + klen);
		if (!len)
			continue;	/* "state=" with no value: none */
		if (len + 1 > n)
			break;
		memcpy(dst, line + klen, len + 1);
		return 0;
	}
	return -1;
}

int x7emu_info_get(const char *path, const char *key, char *dst, size_t n)
{
	FILE *f = fopen(path, "re");
	int rc;

	if (!f)
		return -1;
	rc = x7emu_info_find(f, key, dst, n);
	fclose(f);
	return rc;
}

int x7emu_last_save(const char *s, int *slot, int *ok)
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

/* -------------------------------------------------- the state's file */

int x7emu_state_pattern_ok(const char *p)
{
	const char *c, *d = NULL, *slash;
	size_t n = p ? strlen(p) : 0;

	if (!n || n > X7EMU_PATTERN_MAX ||
	    (strncmp(p, "/share/", 7) && strncmp(p, "/tmp/x7-system/", 15)))
		return 0;
	for (c = p; *c; c++) {
		if ((unsigned char)*c < 0x20 || *c == 0x7f)
			return 0;
		if (*c != '%')
			continue;
		if (c[1] == '%') {
			c++;
		} else if (c[1] == 'd' && !d) {
			d = c++;
		} else {
			return 0;	/* another conversion, or a second %d */
		}
	}
	slash = strrchr(p, '/');
	if (!d || d < slash)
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

int x7emu_state_path(char *dst, size_t n, const char *pattern, int slot)
{
	char number[16];
	size_t used = 0;

	if (!dst || !n || !pattern || !x7emu_state_pattern_ok(pattern))
		return -1;
	number[0] = 0;
	if (slot != X7EMU_NO_NUMBER)
		snprintf(number, sizeof(number), "%d", slot);
	for (; *pattern; pattern++) {
		if (pattern[0] == '%' && pattern[1] == 'd') {
			const char *s = number;

			pattern++;
			while (*s) {
				if (used + 1 >= n)
					return -1;
				dst[used++] = *s++;
			}
			continue;
		}
		if (pattern[0] == '%' && pattern[1] == '%')
			pattern++;	/* an escaped percent is one */
		if (used + 1 >= n)
			return -1;
		dst[used++] = *pattern;
	}
	dst[used] = 0;
	return 0;
}

int x7emu_state_path_lenient(char *out, size_t len, const char *pattern,
			     int slot)
{
	const char *s;
	size_t o = 0;

	for (s = pattern; *s; s++) {
		char num[16];
		const char *ins;
		size_t n;

		if (*s == '%' && s[1] == '%') {
			ins = "%";
			s++;
		} else if (*s == '%' && s[1] == 'd') {
			snprintf(num, sizeof(num), "%d", slot);
			ins = num;
			s++;
		} else if (*s == '%') {
			ins = "%";	/* the next character is a plain one */
		} else {
			if (o + 2 > len)
				return -1;
			out[o++] = *s;
			continue;
		}
		n = strlen(ins);
		if (o + n + 1 > len)
			return -1;
		memcpy(out + o, ins, n);
		o += n;
	}
	out[o] = 0;
	return 0;
}
