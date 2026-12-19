// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ports - the ports of /share/roms/ports as the games of the Ports system
 * (see ports.h; the rules of a port are x7-portcfg's).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "gmeta.h"
#include "i18n.h"
#include "ports.h"

/* one line of x7-portcfg's answer: longer ones (a missing= past this) are
 * skipped whole */
#define CHECK_LINE_MAX	1024

int ports_is(const char *folder)
{
	return folder && !strcmp(folder, PORTS_FOLDER);
}

int ports_available(void)
{
	char helper[600];

	path_of(helper, sizeof(helper), PORTS_CHECK);
	return access(helper, X_OK) == 0;
}

static long long mono_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* the id rule of x7-portcfg and x7-launch: 1-32 of a-z 0-9 . _ -, not
 * starting with . or -, no "..", not ending with ".". A folder named
 * "--list" must never reach x7-portcfg as an argument */
static int id_ok(const char *id)
{
	size_t n = strlen(id);

	return n >= 1 && n <= 32 && id[0] != '.' && id[0] != '-' &&
	       id[n - 1] != '.' && !strstr(id, "..") &&
	       strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789._-") == n;
}

/* Text of a port's own (its name, the files it asks for) is shown as it is
 * written, so what could dress it up is made a '?': control characters
 * (C0, DEL, C1 U+0080..U+009F) and the ones that reorder or hide text
 * (U+061C, U+200B..U+200F, U+202A..U+202E, U+2060..U+2064,
 * U+2066..U+206F, U+FEFF). Bytes that are no UTF-8 too. In place; the
 * length does not grow */
static void clean_text(char *s)
{
	unsigned char *p = (unsigned char *)s;

	while (*p) {
		unsigned c = *p;
		int n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 :
			(c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0;
		unsigned cp = n == 1 ? c : n == 2 ? c & 0x1f : n == 3 ? c & 0x0f :
			      c & 0x07;
		int i, bad = !n;

		for (i = 1; i < n && !bad; i++) {
			if ((p[i] & 0xc0) != 0x80)
				bad = 1;
			else
				cp = cp << 6 | (p[i] & 0x3f);
		}
		if (!bad && (c < 0x20 || c == 0x7f ||
			     (cp >= 0x80 && cp <= 0x9f) || cp == 0x61c ||
			     (cp >= 0x200b && cp <= 0x200f) ||
			     (cp >= 0x202a && cp <= 0x202e) ||
			     (cp >= 0x2060 && cp <= 0x2064) ||
			     (cp >= 0x2066 && cp <= 0x206f) || cp == 0xfeff)) {
			/* (U+0080.. in two bytes, the rest in three: one '?'
			 * for the lot, the rest of the bytes dropped) */
			*p++ = '?';
			memmove(p, p + n - 1, strlen((char *)p + n - 1) + 1);
			continue;
		}
		if (bad) {
			*p++ = '?';
			continue;
		}
		p += n;
	}
}

/* ------------------------------------------------- reading x7-portcfg */

/* what x7-portcfg's status and result= say: 0 ok, 1 invalid (damaged), 2
 * missing, 3 arch (not for this console); anything else (a signal, no
 * status, the two disagreeing) is a damaged port */
static int state_of(int status, const char *result)
{
	if (status == 0 && !strcmp(result, "ok"))
		return GPORT_OK;
	if (status == 2 && !strcmp(result, "missing"))
		return GPORT_FILES;
	if (status == 3 && !strcmp(result, "arch"))
		return GPORT_ARCH;
	return GPORT_BAD;
}

static void copy_val(char *dst, size_t n, const char *v)
{
	snprintf(dst, n, "%s", v);
}

/* the answer as it is read: the port of the block under way */
struct reader {
	struct portinfo *pi;
	char result[16];
	char folder[72];	/* port=, "" before a block */
	int blocks;		/* --list: one port a block */
	int truncated;		/* truncated=1: more than 256 */
	/* a finished port: its folder (NULL: the one port asked for) */
	void (*done)(struct reader *r, const char *folder);
	void *ctx;
	char line[CHECK_LINE_MAX];
	size_t len;
	int skip;		/* the line under way is too long */
};

static void begin(struct reader *r)
{
	memset(r->pi, 0, sizeof(*r->pi));
	r->pi->state = GPORT_BAD;
	r->result[0] = 0;
}

static void field(struct reader *r, char *line)
{
	struct portinfo *pi = r->pi;
	char *v = strchr(line, '=');

	if (!v)
		return;
	*v++ = 0;
	if (r->blocks && !strcmp(line, "port")) {
		begin(r);
		copy_val(r->folder, sizeof(r->folder), v);
	} else if (r->blocks && !strcmp(line, "end")) {
		/* a block that never began is not a port */
		if (r->folder[0]) {
			char *e;
			long st = strtol(v, &e, 10);

			pi->state = state_of(*e ? -1 : (int)st, r->result);
			r->done(r, r->folder);
		}
		r->folder[0] = 0;
	} else if (r->blocks && !strcmp(line, "truncated")) {
		r->truncated = 1;
	} else if (r->blocks && !r->folder[0]) {
		return;		/* outside a block: nobody's */
	} else if (!strcmp(line, "result")) {
		copy_val(r->result, sizeof(r->result), v);
	} else if (!strcmp(line, "reason")) {
		copy_val(pi->reason, sizeof(pi->reason), v);
	} else if (!strcmp(line, "name")) {
		copy_val(pi->name, sizeof(pi->name), v);
		clean_text(pi->name);
	} else if (!strcmp(line, "type")) {
		/* a launcher script is a program of the card too, not a
		 * RetroArch game: the in-game menu is an app's */
		pi->native = !strcmp(v, "native") || !strcmp(v, "script");
	} else if (!strcmp(line, "setup_guide_url")) {
		copy_val(pi->url, sizeof(pi->url), v);
	} else if (!strcmp(line, "missing")) {
		if (pi->nmissing < PORTS_MISSING_MAX) {
			copy_val(pi->missing[pi->nmissing],
				 sizeof(pi->missing[0]), v);
			clean_text(pi->missing[pi->nmissing]);
		}
		pi->nmissing++;
	}
}

/* the bytes read: split into lines */
static void feed(struct reader *r, const char *buf, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++) {
		if (buf[i] == '\n') {
			if (!r->skip) {
				r->line[r->len] = 0;
				field(r, r->line);
			}
			r->len = 0;
			r->skip = 0;
		} else if (r->len + 1 < sizeof(r->line)) {
			r->line[r->len++] = buf[i];
		} else {
			r->skip = 1;
		}
	}
}

/* Run x7-portcfg --root /share <args...> (no shell, an empty environment,
 * stdin and stderr /dev/null) and feed its answer to r until it ends or
 * limit_ms passes (then it is killed). Its wait status in *status (-1 none);
 * 0 it ran to its end, 1 it took too long, -1 it could not be run */
static int run_check(char **args, int nargs, struct reader *r,
		     long long limit_ms, int *status)
{
	char helper[600], root[600], *argv[8];
	char *envp[] = { NULL };
	posix_spawn_file_actions_t fa;
	long long until = mono_ms() + limit_ms;
	int p[2], rc, st = 0, late = 0, i, n = 0;
	pid_t pid;

	*status = -1;
	if (nargs > 3)
		return -1;
	path_of(helper, sizeof(helper), PORTS_CHECK);
	path_of(root, sizeof(root), "/share");
	argv[n++] = (char *)"x7-portcfg";
	argv[n++] = (char *)"--root";
	argv[n++] = root;
	for (i = 0; i < nargs; i++)
		argv[n++] = args[i];
	argv[n] = NULL;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: x7-portcfg %s\n", args[0]);
#endif
	if (pipe2(p, O_CLOEXEC))
		return -1;
	/* the answer on a pipe (the duplicate loses O_CLOEXEC) */
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
	posix_spawn_file_actions_adddup2(&fa, p[1], 1);
	posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
	rc = posix_spawn(&pid, helper, &fa, NULL, argv, envp);
	posix_spawn_file_actions_destroy(&fa);
	close(p[1]);
	if (rc) {
		close(p[0]);
		return -1;
	}
	for (;;) {
		struct pollfd pf = { .fd = p[0], .events = POLLIN };
		long long left = until - mono_ms();
		char buf[4096];
		ssize_t got;
		int k;

		if (left <= 0) {
			late = 1;
			break;
		}
		k = poll(&pf, 1, (int)left);
		if (k < 0 && errno == EINTR)
			continue;
		if (k <= 0) {
			late = 1;
			break;
		}
		got = read(p[0], buf, sizeof(buf));
		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			break;
		feed(r, buf, (size_t)got);
	}
	close(p[0]);
	if (late)
		kill(pid, SIGKILL);	/* a stalled card */
	while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
		;
	*status = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
	return late;
}

static void one_done(struct reader *r, const char *folder)
{
	(void)r;
	(void)folder;
}

int ports_check(const char *id, struct portinfo *pi)
{
	struct reader *r = calloc(1, sizeof(*r));
	char *args[] = { (char *)id };
	int st, rc;

	if (!r)
		return -1;
	r->pi = pi;
	if (!id_ok(id)) {
		/* never an argument of x7-portcfg ("--list" is a folder's
		 * name too): a damaged port */
		memset(pi, 0, sizeof(*pi));
		pi->state = GPORT_BAD;
		copy_val(pi->reason, sizeof(pi->reason),
			 "the id is not 1-32 of a-z 0-9 . _ -");
		free(r);
		return 0;
	}
	r->done = one_done;
	begin(r);
	rc = run_check(args, 1, r, PORTS_CHECK_MS, &st);
	if (rc == 0)
		pi->state = state_of(st, r->result);
	else if (rc > 0)
		copy_val(pi->reason, sizeof(pi->reason),
			 "x7-portcfg took too long");
	free(r);
	return rc < 0 ? -1 : 0;
}

/* ----------------------------------------------------------- the scan */

/* a folder name that can be shown and used as an entry key: printable,
 * not too long (a damaged port with such a name is not listed at all) */
static int name_usable(const char *s)
{
	size_t n = strlen(s), i;

	if (!n || n > 64)
		return 0;
	for (i = 0; i < n; i++)
		if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f)
			return 0;
	return 1;
}

static const char *state_word(int s)
{
	switch (s) {
	case GPORT_OK:
		return "ok";
	case GPORT_FILES:
		return "files";
	case GPORT_ARCH:
		return "arch";
	default:
		return "bad";
	}
}

struct scan {
	const char *base;
	struct ggame *g;
	size_t n, cap;
	int oom;
};

/* a port of --list's answer as a game of the list */
static void scan_done(struct reader *r, const char *folder)
{
	struct scan *s = r->ctx;
	struct portinfo *pi = r->pi;
	struct ggame *e;

	if (s->oom || !name_usable(folder) || strchr(folder, '/'))
		return;
	if (s->n == s->cap) {
		size_t ncap = s->cap ? s->cap * 2 : 16;
		struct ggame *ng = realloc(s->g, ncap * sizeof(*ng));

		if (!ng) {
			s->oom = 1;
			return;
		}
		s->g = ng;
		s->cap = ncap;
	}
	e = &s->g[s->n];
	memset(e, 0, sizeof(*e));
	if (snprintf(e->file, sizeof(e->file), "%s/%s/config.json", s->base,
		     folder) >= (int)sizeof(e->file))
		return;
	/* (a folder's name is at most 64 bytes: name_usable()) */
	snprintf(e->name, sizeof(e->name), "%.127s",
		 pi->name[0] ? pi->name : folder);
	clean_text(e->name);
	gmeta_clear(&e->meta);
	e->port = (unsigned char)pi->state;
	e->port_native = pi->native != 0;
	if (pi->state == GPORT_ARCH || pi->state == GPORT_BAD)
		e->meta.flags |= GMETA_UNSUPPORTED;
	/* why a port does not start goes to the log (the test build says
	 * every one) */
#ifndef X7_HEADLESS
	if (pi->state != GPORT_OK)
#endif
		fprintf(stderr, "x7fe: port %s %s%s%s\n", folder,
			state_word(pi->state), pi->reason[0] ? ": " : "",
			pi->reason);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: port name %s [%s]\n", folder, e->name);
#endif
	s->n++;
}

int ports_scan(const char *base, struct ggame **out)
{
	struct scan s = { .base = base };
	struct reader *r = NULL;
	struct portinfo *pi = NULL;
	char *args[] = { (char *)"--list" };
	int st, rc;

	*out = NULL;
	/* no validator, no port: nothing could start one either. One
	 * x7-portcfg for every folder of roms/ports (sorted, hidden ones
	 * and media left out, at most 256, each checked within its own 3 s) */
	if (ports_available() && (r = calloc(1, sizeof(*r))) &&
	    (pi = malloc(sizeof(*pi)))) {
		r->pi = pi;
		r->blocks = 1;
		r->done = scan_done;
		r->ctx = &s;
		rc = run_check(args, 1, r, PORTS_LIST_MS, &st);
		if (rc)
			fprintf(stderr, "x7fe: ports: x7-portcfg --list %s\n",
				rc < 0 ? "could not be run" :
				"took too long: the ports read so far");
		if (r->truncated)
			fprintf(stderr, "x7fe: ports: more than 256, the "
				"first 256 listed\n");
	}
	free(r);
	free(pi);
	if (s.oom) {
		free(s.g);
		return -1;
	}
	if (!s.g)
		s.g = calloc(1, sizeof(*s.g));
	if (!s.g)
		return -1;
	*out = s.g;
	return (int)s.n;
}

const char *ports_note(const struct ggame *g)
{
	switch (g->port) {
	case GPORT_FILES:
		return T("Needs game files");
	case GPORT_ARCH:
		return T("Not a port for this console");
	case GPORT_BAD:
		return T("Damaged port");
	default:
		return NULL;
	}
}

int ports_id(const struct ggame *g, char *dst, size_t n)
{
	const char *end, *start;

	if (!g->port)
		return -1;
	/* <base>/<id>/config.json */
	end = strrchr(g->file, '/');
	if (!end)
		return -1;
	for (start = end; start > g->file && start[-1] != '/'; start--)
		;
	if (end == start || (size_t)(end - start) >= n)
		return -1;
	memcpy(dst, start, (size_t)(end - start));
	dst[end - start] = 0;
	return 0;
}
