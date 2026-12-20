// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-portcfg - read a port's config.json (docs/PORTS-PLAN.md) strictly and
 * say what it is, for x7-launch --port and for the frontend's scan.
 *
 *   x7-portcfg [--root DIR] ID
 *   x7-portcfg [--root DIR] ID ID...      several ports, at most 256
 *   x7-portcfg [--root DIR] --list        every port in roms/ports
 *
 * (the last two answer each port in a block of its own, see list_all())
 *
 * reads DIR/roms/ports/ID/config.json (DIR: /share) and prints one
 * "key=value" line per field. No value ever holds a control character, so
 * a line is always one field and a shell reads it with "read -r", never
 * with eval:
 *
 *   result=ok|invalid|arch|missing
 *   reason=<why>                    (invalid, arch, missing)
 *   id=<ID>
 *   name=<name>
 *   type=libretro|native|script
 *   binary=<path in the folder>     (the core or the program; for a script
 *                                    the script's file name in roms/ports)
 *   content=<path in the folder>    (libretro, optional)
 *   argc=<n>, then n lines arg=<text> (native, optional)
 *   missing=<path in the folder>    (missing: one per file still needed
 *                                    by the most complete file set)
 *   setup_guide=<text>              (control characters made spaces)
 *   setup_guide_url=<http(s) URL>   (optional)
 *
 * Exit status: 0 the port can start, 1 it is invalid (reason=), 2 its game
 * files are missing (missing=), 3 it is not for this console (result=arch:
 * the binary's ELF class, byte order, machine, ABI or ISA, a
 * schema_version or launch.type this build does not know), 64 bad usage.
 * The id, name and type lines come before any refusal that happens after
 * they were read.
 *
 * Untrusted input: the file is at most 64 KiB, valid UTF-8, plain JSON
 * (no comments, no trailing commas, no duplicate keys, at most 16 levels
 * deep); every path is relative, made of plain names (no "." or "..", no
 * backslash, no control character) and is opened one name at a time
 * without following any symbolic link; the binary must be a 32-bit
 * little-endian MIPS ELF (o32, MIPS32r2 or older), a shared object for a
 * libretro core.
 *
 * TreeFrogUI starts a port from its launcher script, roms/ports/<Name>.sh.
 * Such a script that no config.json names as its "launcher" is a port of
 * its own, of type "script" (see the scripts' part below): its id is made
 * of its file name, and ends in ".sh", so that an id says which kind it is.
 * x7-portcfg ID with an id that ends in ".sh" looks for that script; any
 * other id is a folder, exactly as before.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "x7-script.h"
#include "x7-walk.h"

#define CFG_MAX		65536
#define DEPTH_MAX	16
#define NODES_MAX	4096
#define ID_MAX		32
#define NAME_MAX_B	128
#define PATH_MAX_B	255
#define ARGS_MAX	8
#define ARG_MAX_B	256
#define SETS_MAX	16
#define SET_PATHS_MAX	64
#define GUIDE_MAX	1024
#define URL_MAX		512
#define LIST_MAX	256	/* ports in one run */
#define PORT_SECONDS	3	/* one port's check, in a run of several */

/* the ELF a port must be; the tests build with the host's */
#ifndef X7P_MACHINE
#define X7P_MACHINE	8		/* EM_MIPS */
#endif
#ifndef X7P_CLASS
#define X7P_CLASS	1		/* ELFCLASS32 */
#endif
#ifndef X7P_FLAGS_CHECK
#define X7P_FLAGS_CHECK	1		/* the MIPS ABI and ISA in e_flags */
#endif

/* Run as root by x7-launch and the frontend, it reads what the card says
 * as the card's group instead: after the card is opened and before a byte
 * of the card's text is parsed, root goes (to uid and gid 1000, the "apps"
 * the card is mounted for: gid=1000, mode 0007). The tests build without
 * (X7P_NO_DROP) to run as any user, or with other numbers. */
#ifndef X7P_DROP_UID
#define X7P_DROP_UID	1000
#endif
#ifndef X7P_DROP_GID
#define X7P_DROP_GID	1000
#endif

enum { EXIT_OK = 0, EXIT_INVALID = 1, EXIT_MISSING = 2, EXIT_ARCH = 3,
       EXIT_USAGE = 64 };

static void __attribute__((noreturn, format(printf, 2, 3)))
refuse(int code, const char *fmt, ...)
{
	va_list ap;

	printf("result=%s\nreason=", code == EXIT_MISSING ? "missing" :
	       code == EXIT_ARCH ? "arch" : "invalid");
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	putchar('\n');
	fflush(stdout);
	exit(code);
}

/* ------------------------------------------------------------- the JSON */

enum { J_NULL, J_FALSE, J_TRUE, J_NUM, J_STR, J_ARR, J_OBJ };

struct node {
	int type;
	char *str;		/* J_STR: the decoded text; J_NUM: its text */
	size_t len;
	int first, next;	/* the first child, the next sibling (-1) */
	char *key;		/* a member's name (the parent is an object) */
};

static struct node nodes[NODES_MAX];
static int nnodes;
static const unsigned char *src, *end;
static const char *jerr;

static int jfail(const char *why)
{
	if (!jerr)
		jerr = why;
	return -1;
}

static void skip_ws(void)
{
	while (src < end && (*src == ' ' || *src == '\t' || *src == '\n' ||
			     *src == '\r'))
		src++;
}

static int new_node(int type)
{
	if (nnodes == NODES_MAX)
		return jfail("more than 4096 values");
	memset(&nodes[nnodes], 0, sizeof(nodes[nnodes]));
	nodes[nnodes].type = type;
	nodes[nnodes].first = nodes[nnodes].next = -1;
	return nnodes++;
}

static int hex4(unsigned *v)
{
	int i;

	*v = 0;
	if (end - src < 4)
		return -1;
	for (i = 0; i < 4; i++) {
		unsigned char c = *src++;

		*v <<= 4;
		if (c >= '0' && c <= '9')
			*v |= c - '0';
		else if (c >= 'a' && c <= 'f')
			*v |= c - 'a' + 10;
		else if (c >= 'A' && c <= 'F')
			*v |= c - 'A' + 10;
		else
			return -1;
	}
	return 0;
}

static void put_utf8(char *out, size_t *n, unsigned cp)
{
	if (cp < 0x80) {
		out[(*n)++] = (char)cp;
	} else if (cp < 0x800) {
		out[(*n)++] = (char)(0xC0 | cp >> 6);
		out[(*n)++] = (char)(0x80 | (cp & 0x3F));
	} else if (cp < 0x10000) {
		out[(*n)++] = (char)(0xE0 | cp >> 12);
		out[(*n)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
		out[(*n)++] = (char)(0x80 | (cp & 0x3F));
	} else {
		out[(*n)++] = (char)(0xF0 | cp >> 18);
		out[(*n)++] = (char)(0x80 | ((cp >> 12) & 0x3F));
		out[(*n)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
		out[(*n)++] = (char)(0x80 | (cp & 0x3F));
	}
}

/* one UTF-8 character at src (already known not to be ASCII): its length,
 * 0 if it is not well-formed (overlong, a surrogate, past U+10FFFF) */
static size_t utf8_len(const unsigned char *p, const unsigned char *e)
{
	unsigned cp;
	size_t n, i;

	if (*p >= 0xC2 && *p <= 0xDF)
		n = 2, cp = *p & 0x1F;
	else if (*p >= 0xE0 && *p <= 0xEF)
		n = 3, cp = *p & 0x0F;
	else if (*p >= 0xF0 && *p <= 0xF4)
		n = 4, cp = *p & 0x07;
	else
		return 0;
	if ((size_t)(e - p) < n)
		return 0;
	for (i = 1; i < n; i++) {
		if ((p[i] & 0xC0) != 0x80)
			return 0;
		cp = cp << 6 | (p[i] & 0x3F);
	}
	if ((n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) ||
	    (cp >= 0xD800 && cp <= 0xDFFF))
		return 0;
	return n;
}

/* a string at src (the opening quote): decoded into a new buffer */
static int parse_string(char **out, size_t *outlen)
{
	/* the decoded text is never longer than the string as written (an
	 * escape is longer than what it stands for): measure that, to the
	 * closing quote, so a list of thousands of short strings does not
	 * reserve the rest of the file each */
	const unsigned char *q = src + 1;
	char *buf;
	size_t n = 0;

	while (q < end && *q != '"')
		q += *q == '\\' && q + 1 < end ? 2 : 1;
	buf = malloc((size_t)(q - (src + 1)) + 1);
	if (!buf)
		return jfail("out of memory");
	src++;
	for (;;) {
		unsigned char c;

		if (src >= end) {
			free(buf);
			return jfail("a string without its end");
		}
		c = *src;
		if (c == '"') {
			src++;
			break;
		}
		if (c < 0x20) {
			free(buf);
			return jfail("a control character in a string");
		}
		if (c == '\\') {
			unsigned cp, lo;

			if (++src >= end) {
				free(buf);
				return jfail("a string without its end");
			}
			c = *src++;
			switch (c) {
			case '"': case '\\': case '/':
				buf[n++] = (char)c;
				continue;
			case 'b': buf[n++] = '\b'; continue;
			case 'f': buf[n++] = '\f'; continue;
			case 'n': buf[n++] = '\n'; continue;
			case 'r': buf[n++] = '\r'; continue;
			case 't': buf[n++] = '\t'; continue;
			case 'u':
				break;
			default:
				free(buf);
				return jfail("an unknown escape in a string");
			}
			if (hex4(&cp)) {
				free(buf);
				return jfail("a bad \\u escape");
			}
			if (cp >= 0xD800 && cp <= 0xDBFF) {
				if (end - src < 6 || src[0] != '\\' || src[1] != 'u') {
					free(buf);
					return jfail("half a surrogate pair");
				}
				src += 2;
				if (hex4(&lo) || lo < 0xDC00 || lo > 0xDFFF) {
					free(buf);
					return jfail("half a surrogate pair");
				}
				cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
			} else if ((cp >= 0xDC00 && cp <= 0xDFFF) || cp == 0) {
				free(buf);
				return jfail(cp ? "half a surrogate pair" : "a NUL in a string");
			}
			put_utf8(buf, &n, cp);
			continue;
		}
		if (c >= 0x80) {
			size_t k = utf8_len(src, end);

			if (!k) {
				free(buf);
				return jfail("text that is not UTF-8");
			}
			memcpy(buf + n, src, k);
			n += k;
			src += k;
			continue;
		}
		buf[n++] = (char)c;
		src++;
	}
	buf[n] = 0;
	*out = buf;
	*outlen = n;
	return 0;
}

static int parse_value(int depth);

static int parse_number(void)
{
	const unsigned char *s = src;
	int id;

	if (src < end && *src == '-')
		src++;
	if (src < end && *src == '0') {
		src++;
	} else if (src < end && *src >= '1' && *src <= '9') {
		while (src < end && *src >= '0' && *src <= '9')
			src++;
	} else {
		return jfail("a bad number");
	}
	if (src < end && *src == '.') {
		src++;
		if (src >= end || *src < '0' || *src > '9')
			return jfail("a bad number");
		while (src < end && *src >= '0' && *src <= '9')
			src++;
	}
	if (src < end && (*src == 'e' || *src == 'E')) {
		src++;
		if (src < end && (*src == '+' || *src == '-'))
			src++;
		if (src >= end || *src < '0' || *src > '9')
			return jfail("a bad number");
		while (src < end && *src >= '0' && *src <= '9')
			src++;
	}
	if (src - s > 32)
		return jfail("a number longer than 32 characters");
	if ((id = new_node(J_NUM)) < 0)
		return -1;
	nodes[id].str = strndup((const char *)s, (size_t)(src - s));
	if (!nodes[id].str)
		return jfail("out of memory");
	nodes[id].len = (size_t)(src - s);
	return id;
}

static int literal(const char *word, int type)
{
	size_t n = strlen(word);

	if ((size_t)(end - src) < n || memcmp(src, word, n))
		return jfail("an unknown word");
	src += n;
	return new_node(type);
}

static int parse_container(int depth, int obj)
{
	int id = new_node(obj ? J_OBJ : J_ARR), last = -1;

	if (id < 0)
		return -1;
	src++;
	skip_ws();
	if (src < end && *src == (obj ? '}' : ']')) {
		src++;
		return id;
	}
	for (;;) {
		char *key = NULL;
		size_t klen;
		int child, k;

		skip_ws();
		if (obj) {
			if (src >= end || *src != '"')
				return jfail("a member without a name");
			if (parse_string(&key, &klen))
				return -1;
			if (strlen(key) != klen) {
				free(key);
				return jfail("a NUL in a name");
			}
			for (k = nodes[id].first; k >= 0; k = nodes[k].next)
				if (!strcmp(nodes[k].key, key)) {
					free(key);
					return jfail("the same name twice in an object");
				}
			skip_ws();
			if (src >= end || *src != ':') {
				free(key);
				return jfail("a name without ':'");
			}
			src++;
			skip_ws();
		}
		child = parse_value(depth + 1);
		if (child < 0) {
			free(key);
			return -1;
		}
		nodes[child].key = key;
		if (last < 0)
			nodes[id].first = child;
		else
			nodes[last].next = child;
		last = child;
		skip_ws();
		if (src < end && *src == ',') {
			src++;
			continue;
		}
		if (src < end && *src == (obj ? '}' : ']')) {
			src++;
			return id;
		}
		return jfail(obj ? "an object without its end" : "a list without its end");
	}
}

static int parse_value(int depth)
{
	int id;

	if (depth > DEPTH_MAX)
		return jfail("more than 16 levels deep");
	skip_ws();
	if (src >= end)
		return jfail("a value missing");
	switch (*src) {
	case '{':
		return parse_container(depth, 1);
	case '[':
		return parse_container(depth, 0);
	case '"':
		if ((id = new_node(J_STR)) < 0)
			return -1;
		if (parse_string(&nodes[id].str, &nodes[id].len))
			return -1;
		return id;
	case 't':
		return literal("true", J_TRUE);
	case 'f':
		return literal("false", J_FALSE);
	case 'n':
		return literal("null", J_NULL);
	}
	return parse_number();
}

/* the member of object obj named key, or -1 */
static int member(int obj, const char *key)
{
	int k;

	if (obj < 0 || nodes[obj].type != J_OBJ)
		return -1;
	for (k = nodes[obj].first; k >= 0; k = nodes[k].next)
		if (!strcmp(nodes[k].key, key))
			return k;
	return -1;
}

/* ------------------------------------------------------------ the checks */

static int port_id_ok(const char *s)
{
	size_t n = strlen(s), i;

	if (!n || n > ID_MAX || s[0] == '.' || s[0] == '-' || s[n - 1] == '.' ||
	    strstr(s, ".."))
		return 0;
	for (i = 0; i < n; i++)
		if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') ||
		      s[i] == '.' || s[i] == '_' || s[i] == '-'))
			return 0;
	return 1;
}

/* text that has no control character (UTF-8 is already checked) */
static int no_ctl(const char *s, size_t len)
{
	size_t i;

	if (strlen(s) != len)
		return 0;		/* a NUL inside */
	for (i = 0; i < len; i++)
		if ((unsigned char)s[i] < 0x20 || s[i] == 0x7f)
			return 0;
	return 1;
}

/* A path inside the port folder: plain names joined by '/', none empty,
 * "." or "..", no backslash (a PC's separator), no control character. */
static int rel_ok(const char *s, size_t len)
{
	size_t i, start = 0;

	if (!len || len > PATH_MAX_B || !no_ctl(s, len))
		return 0;
	for (i = 0; i <= len; i++) {
		if (i < len && s[i] == '\\')
			return 0;
		if (i == len || s[i] == '/') {
			size_t n = i - start;

			if (!n || (n == 1 && s[start] == '.') ||
			    (n == 2 && s[start] == '.' && s[start + 1] == '.'))
				return 0;
			start = i + 1;
		}
	}
	return 1;
}

/* walk rel beneath dirfd, one name at a time, following no link; the last
 * name opened with flags (O_PATH, or O_RDONLY to read it). -1 with errno:
 * ELOOP for a link on the way, ENOTDIR for a file where a folder is.
 * (The walk itself is x7-walk.h, shared with x7-sandbox.) */
static int open_beneath(int dirfd, const char *rel, int flags)
{
	struct walk o = { 0, flags, 1 };

	return walk_beneath(dirfd, rel, &o);
}

/* what a path in the folder is: 'f' a plain file, 'd' a folder, 0 missing,
 * 'l' a link on the way, '?' something else */
static int kind_of(int portfd, const char *rel)
{
	struct stat st;
	int fd = open_beneath(portfd, rel, O_PATH), k;

	if (fd < 0)
		return errno == ELOOP ? 'l' : errno == ENOENT ? 0 : '?';
	k = fstat(fd, &st) ? '?' : S_ISREG(st.st_mode) ? 'f' :
	    S_ISDIR(st.st_mode) ? 'd' : '?';
	close(fd);
	return k;
}

static uint16_t le16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const unsigned char *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
	       (uint32_t)p[3] << 24;
}

/* NULL when the file is a program (or, lib, a shared object) the console
 * runs; else the reason, *arch 1 when it is a program for another machine
 * (not a damaged one) */
static const char *elf_check(int fd, int lib, int *arch)
{
	unsigned char h[52];
	ssize_t n = pread(fd, h, sizeof(h), 0);
	uint16_t type;
	uint32_t flags;

	*arch = 0;
	if (n < (ssize_t)sizeof(h) || memcmp(h, "\177ELF", 4))
		return "not an ELF program";
	*arch = 1;
	if (h[4] != X7P_CLASS || h[5] != 1 || h[6] != 1)
		return "not a 32-bit little-endian program";
	if (X7P_CLASS != 1)
		return NULL;	/* (a test build for a 64-bit host stops here) */
	type = le16(h + 16);
	if (le16(h + 18) != X7P_MACHINE)
		return "not a MIPS program";
	flags = le32(h + 36);
	if (X7P_FLAGS_CHECK) {
		uint32_t isa = flags & 0xf0000000u;

		/* n32 (EF_MIPS_ABI2) or an ABI other than o32 */
		if ((flags & 0x20u) || ((flags & 0x0000f000u) &&
					(flags & 0x0000f000u) != 0x1000u))
			return "not for the o32 ABI";
		/* MIPS I, II, 32, 32r2: what a 74K runs (not 64-bit, not r6) */
		if (isa != 0 && isa != 0x10000000u && isa != 0x50000000u &&
		    isa != 0x70000000u)
			return "not for MIPS32r2 or older";
	}
	*arch = 0;
	if (lib ? type != 3 : (type != 2 && type != 3))
		return lib ? "the core is not a shared library" : "not a program";
	return NULL;
}

/* ------------------------------------------------------------ the output */

/* a value as one line: control characters (none in checked fields) as
 * spaces, at most max bytes, not cut inside a UTF-8 character */
static void put_line(const char *key, const char *v, size_t max)
{
	size_t n = strlen(v), i;

	if (n > max) {
		n = max;
		while (n && ((unsigned char)v[n] & 0xC0) == 0x80)
			n--;
	}
	printf("%s=", key);
	for (i = 0; i < n; i++)
		putchar((unsigned char)v[i] < 0x20 || v[i] == 0x7f ? ' ' : v[i]);
	putchar('\n');
}

/* the string value of a member, checked; NULL when it is not there */
static const char *str_of(int obj, const char *key, size_t *len)
{
	int k = member(obj, key);

	if (k < 0)
		return NULL;
	if (nodes[k].type != J_STR)
		refuse(EXIT_INVALID, "%s is not a string", key);
	*len = nodes[k].len;
	return nodes[k].str;
}

static void __attribute__((noreturn)) usage(void)
{
	fprintf(stderr, "usage: x7-portcfg [--root DIR] ID\n"
		"       x7-portcfg [--root DIR] ID ID...   (at most %d)\n"
		"       x7-portcfg [--root DIR] --list\n", LIST_MAX);
	exit(EXIT_USAGE);
}

/* the card's top folder, opened once before root is dropped */
static int g_rootfd = -1;

static void drop_root(void)
{
#ifndef X7P_NO_DROP
	if (geteuid() != 0)
		return;
	if (setgroups(0, NULL) || setgid(X7P_DROP_GID) || setuid(X7P_DROP_UID) ||
	    geteuid() == 0 || getegid() != X7P_DROP_GID ||
	    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0))
		refuse(EXIT_INVALID, "cannot give up root to read the card");
#endif
}

/* one port, as the single-id run answers it; the status (refuse() exits) */
static int check_port(const char *root, const char *id)
{
	const char *name, *type, *bin, *content = NULL, *guide, *url, *idv;
	static char buf[CFG_MAX + 1];
	char rel[64];
	size_t len, l2;
	int rootfd = g_rootfd, portfd, cfgfd, top, launch, k, lib, nargs = 0, fd;
	int best = -1, best_missing = 0;
	struct stat st;
	ssize_t n;

	if (!port_id_ok(id))
		refuse(EXIT_INVALID, "the id is not 1-32 of a-z 0-9 . _ - "
		       "(not starting with . or -, no .., not ending with .)");
	if (rootfd < 0)
		refuse(EXIT_INVALID, "cannot open %s", root);
	snprintf(rel, sizeof(rel), "roms/ports/%s", id);
	portfd = open_beneath(rootfd, rel, O_PATH | O_DIRECTORY);
	if (portfd < 0)
		refuse(EXIT_INVALID, errno == ELOOP ? "the port folder is a link" :
		       "no port folder roms/ports/%s", id);
	cfgfd = open_beneath(portfd, "config.json", O_RDONLY);
	if (cfgfd < 0)
		refuse(EXIT_INVALID, errno == ELOOP ? "config.json is a link" :
		       "no config.json");
	if (fstat(cfgfd, &st) || !S_ISREG(st.st_mode))
		refuse(EXIT_INVALID, "config.json is not a plain file");
	if (st.st_size > CFG_MAX)
		refuse(EXIT_INVALID, "config.json is larger than 64 KiB");
	n = read(cfgfd, buf, CFG_MAX + 1);
	if (n < 0)
		refuse(EXIT_INVALID, "cannot read config.json");
	if (n > CFG_MAX)
		refuse(EXIT_INVALID, "config.json is larger than 64 KiB");
	close(cfgfd);
	buf[n] = 0;
	if (memchr(buf, 0, (size_t)n))
		refuse(EXIT_INVALID, "config.json holds a NUL byte");

	src = (const unsigned char *)buf;
	end = src + n;
	if (n >= 3 && !memcmp(src, "\xEF\xBB\xBF", 3))
		src += 3;		/* a byte order mark, as Windows writes */
	top = parse_value(0);
	if (top >= 0) {
		skip_ws();
		if (src != end)
			top = jfail("more after the end");
	}
	if (top < 0)
		refuse(EXIT_INVALID, "config.json: %s", jerr ? jerr : "not JSON");
	if (nodes[top].type != J_OBJ)
		refuse(EXIT_INVALID, "config.json is not an object");

	k = member(top, "schema_version");
	if (k >= 0 && (nodes[k].type != J_NUM || strcmp(nodes[k].str, "1")))
		refuse(EXIT_ARCH, "schema_version is not 1");
	idv = str_of(top, "id", &len);
	if (!idv || strlen(idv) != len || strcmp(idv, id))
		refuse(EXIT_INVALID, "id is not the folder name");
	printf("id=%s\n", id);
	name = str_of(top, "name", &len);
	if (!name || !len || len > NAME_MAX_B || !no_ctl(name, len))
		refuse(EXIT_INVALID, "name missing, longer than 128 bytes or "
		       "with a control character");
	put_line("name", name, NAME_MAX_B);

	launch = member(top, "launch");
	if (launch < 0 || nodes[launch].type != J_OBJ)
		refuse(EXIT_INVALID, "no launch object");
	type = str_of(launch, "type", &len);
	if (!type)
		refuse(EXIT_INVALID, "no launch.type");
	if (strcmp(type, "libretro") && strcmp(type, "native"))
		refuse(EXIT_ARCH, "launch.type is not libretro or native");
	lib = !strcmp(type, "libretro");
	printf("type=%s\n", type);
	bin = str_of(launch, "binary", &len);
	if (!bin || !rel_ok(bin, len))
		refuse(EXIT_INVALID, "launch.binary is not a path inside the folder");
	if (lib) {
		content = str_of(launch, "content", &l2);
		if (content && !rel_ok(content, l2))
			refuse(EXIT_INVALID, "launch.content is not a path inside the folder");
	} else {
		k = member(launch, "args");
		if (k >= 0) {
			int a;

			if (nodes[k].type != J_ARR)
				refuse(EXIT_INVALID, "launch.args is not a list");
			for (a = nodes[k].first; a >= 0; a = nodes[a].next) {
				if (++nargs > ARGS_MAX)
					refuse(EXIT_INVALID, "more than 8 launch.args");
				if (nodes[a].type != J_STR || nodes[a].len > ARG_MAX_B ||
				    !no_ctl(nodes[a].str, nodes[a].len))
					refuse(EXIT_INVALID, "launch.args %d is not a line "
					       "of at most 256 bytes", nargs);
			}
		}
	}
	guide = str_of(top, "setup_guide", &len);
	url = str_of(top, "setup_guide_url", &l2);
	if (url) {
		size_t j;
		int good = l2 <= URL_MAX && (!strncmp(url, "https://", 8) ||
					     !strncmp(url, "http://", 7));

		for (j = 0; good && j < l2; j++)
			good = url[j] > 0x20 && url[j] < 0x7f;
		if (!good)
			url = NULL;	/* not a URL to show: left out */
	}

	/* the files the game needs: the most complete set (the first of
	 * equals), complete or not */
	k = member(top, "required_file_sets");
	if (k >= 0) {
		int s, nsets = 0;

		if (nodes[k].type != J_ARR)
			refuse(EXIT_INVALID, "required_file_sets is not a list");
		for (s = nodes[k].first; s >= 0; s = nodes[s].next) {
			int p, np = 0, miss = 0;

			if (++nsets > SETS_MAX)
				refuse(EXIT_INVALID, "more than 16 required_file_sets");
			if (nodes[s].type != J_ARR)
				refuse(EXIT_INVALID, "required_file_sets %d is not a list", nsets);
			for (p = nodes[s].first; p >= 0; p = nodes[p].next) {
				int kind;

				if (++np > SET_PATHS_MAX)
					refuse(EXIT_INVALID, "more than 64 files in a set");
				if (nodes[p].type != J_STR || !rel_ok(nodes[p].str, nodes[p].len))
					refuse(EXIT_INVALID, "required_file_sets %d: a path "
					       "that is not inside the folder", nsets);
				kind = kind_of(portfd, nodes[p].str);
				if (kind == 'l')
					refuse(EXIT_INVALID, "required file %s: a link on the way",
					       nodes[p].str);
				if (kind != 'f' && kind != 'd')
					miss++;
			}
			if (best < 0 || miss < best_missing) {
				best = s;
				best_missing = miss;
			}
		}
	}

	/* the binary: a plain file in the folder, no link on the way */
	fd = open_beneath(portfd, bin, O_RDONLY);
	if (fd < 0)
		refuse(EXIT_INVALID, errno == ELOOP ? "launch.binary: a link on the way" :
		       errno == ENOENT ? "launch.binary %s is not there" :
		       "cannot open launch.binary %s", bin);
	if (fstat(fd, &st) || !S_ISREG(st.st_mode))
		refuse(EXIT_INVALID, "launch.binary is not a plain file");
	{
		int arch;
		const char *why = elf_check(fd, lib, &arch);

		if (why)
			refuse(arch ? EXIT_ARCH : EXIT_INVALID, "launch.binary: %s", why);
	}
	close(fd);
	if (content) {
		int kind = kind_of(portfd, content);

		if (kind == 'l')
			refuse(EXIT_INVALID, "launch.content: a link on the way");
		if (kind == '?')
			refuse(EXIT_INVALID, "launch.content is not a file or a folder");
	}

	printf("binary=%s\n", bin);
	if (content)
		printf("content=%s\n", content);
	printf("argc=%d\n", nargs);
	if (nargs) {
		int a;

		for (a = nodes[member(launch, "args")].first; a >= 0; a = nodes[a].next)
			printf("arg=%s\n", nodes[a].str);
	}
	if (guide)
		put_line("setup_guide", guide, GUIDE_MAX);
	if (url)
		printf("setup_guide_url=%s\n", url);

	if (best >= 0 && best_missing) {
		int p;

		printf("result=missing\nreason=game files missing (see the setup guide)\n");
		for (p = nodes[best].first; p >= 0; p = nodes[p].next) {
			int kind = kind_of(portfd, nodes[p].str);

			if (kind != 'f' && kind != 'd')
				printf("missing=%s\n", nodes[p].str);
		}
		return EXIT_MISSING;
	}
	/* a content file named in the config but absent is a game file too */
	if (content && !kind_of(portfd, content)) {
		printf("result=missing\nreason=game files missing (see the setup guide)\n"
		       "missing=%s\n", content);
		return EXIT_MISSING;
	}
	printf("result=ok\n");
	return EXIT_OK;
}

/* ------------------------------------------------------------ the scripts */

/*
 * A launcher script of TreeFrogUI (roms/ports/<Name>.sh) is a port when it
 * is a plain file of at most 64 KiB directly in roms/ports, its name does
 * not start with '.', and no config.json of a folder in roms/ports names
 * it as its "launcher" (those ports start from their config.json). It has
 * no folder and no program to check: x7-sandbox runs the script itself.
 *
 * Its id is made of its file name by x7-script.h's rule and ends in
 * ".sh". Two scripts that make one id (Pico8.sh and pico8.sh), and a script
 * whose id is a folder's name, are damaged: none of them is chosen for the
 * other.
 */
struct ent {
	char name[256];		/* the entry's name in roms/ports */
	int script;		/* a candidate script, else a folder */
	char id[ID_MAX + 1];	/* a script's id, when its name makes one */
	int has_id;
	int hidden;		/* a script that a config.json launches, or a
				 * folder without config.json beside scripts */
	int nocfg;		/* a folder with no config.json at all */
	int dup;		/* its id is another entry's: not shown under it */
	const char *bad;	/* a script that cannot be a port, and why */
};

static struct ent ents[LIST_MAX];
static int nents, more_ents;

/* well-formed UTF-8 (no NUL inside: a C string) */
static int utf8_ok(const char *s)
{
	const unsigned char *p = (const unsigned char *)s, *e = p + strlen(s);

	while (p < e) {
		size_t k;

		if (*p < 0x80) {
			p++;
			continue;
		}
		k = utf8_len(p, e);
		if (!k)
			return 0;
		p += k;
	}
	return 1;
}

/* the "launcher" a folder's config.json names, in a new string; NULL when
 * there is none, the file cannot be read, is not JSON as check_port reads
 * it, or the member is not a plain file name. *absent: the folder has no
 * config.json at all (nothing of that name in it) */
static char *read_launcher(const char *folder, int *absent)
{
	static char buf[CFG_MAX + 1];
	char rel[300], *out = NULL;
	struct stat st;
	ssize_t n;
	int fd, top, k, i;

	*absent = 0;
	snprintf(rel, sizeof(rel), "roms/ports/%.255s/config.json", folder);
	fd = open_beneath(g_rootfd, rel, O_RDONLY);
	if (fd < 0) {
		*absent = errno == ENOENT;
		return NULL;
	}
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > CFG_MAX) {
		close(fd);
		return NULL;
	}
	n = read(fd, buf, CFG_MAX + 1);
	close(fd);
	if (n < 0 || n > CFG_MAX || memchr(buf, 0, (size_t)n))
		return NULL;
	buf[n] = 0;
	nnodes = 0;
	jerr = NULL;
	src = (const unsigned char *)buf;
	end = src + n;
	if (n >= 3 && !memcmp(src, "\xEF\xBB\xBF", 3))
		src += 3;
	top = parse_value(0);
	if (top >= 0) {
		skip_ws();
		if (src != end)
			top = -1;
	}
	if (top >= 0 && nodes[top].type == J_OBJ) {
		k = member(top, "launcher");
		/* a plain file name: a path's rules, and no folder in it */
		if (k >= 0 && nodes[k].type == J_STR &&
		    rel_ok(nodes[k].str, nodes[k].len) && !strchr(nodes[k].str, '/'))
			out = strdup(nodes[k].str);
	}
	for (i = 0; i < nnodes; i++) {
		free(nodes[i].str);
		free(nodes[i].key);
	}
	nnodes = 0;
	return out;
}

static int by_ent_name(const void *a, const void *b)
{
	return strcmp(((const struct ent *)a)->name, ((const struct ent *)b)->name);
}

/* write all of a short buffer to a pipe (at most PIPE_BUF: one piece) */
static void put_all(int fd, const char *p, size_t n)
{
	while (n) {
		ssize_t k = write(fd, p, n);

		if (k < 0 && errno == EINTR)
			continue;
		if (k <= 0)
			_exit(1);
		p += k;
		n -= (size_t)k;
	}
}

/* what the launcher reads of every listed folder come to, as name NUL
 * launcher NUL (a name is at most 255 bytes: 512 for the pair) */
#define LAUNCHERS_MAX	(LIST_MAX * 512)

/*
 * The scripts that a config.json launches are not ports of their own: each
 * listed folder's "launcher" hides the script of that name (compared
 * without regard to case: the card's file systems do not tell Pico8.sh
 * from pico8.sh). And a folder with no config.json at all, when launcher
 * scripts are there, is one of theirs (TreeFrogUI's layout: Pico8.sh runs
 * what is in Pico8/), not a port: it is not listed. Without scripts it is
 * still listed, as damaged ("no config.json"), which says what is wrong
 * with a port copied one folder too deep. Only the listed folders are read (the first LIST_MAX),
 * and only when a script is listed at all. The reading is done by one child
 * under the time limit of a port's check, as a stalled card would otherwise
 * stall the listing: when it does not finish, or anything is wrong, nothing
 * is hidden (a script that shows twice is a smaller harm than a port that
 * vanishes).
 */
/* its limit: a port's check, or less inside one (one_block()) */
static unsigned launcher_secs = PORT_SECONDS;

static void hide_launched(void)
{
	static char buf[LAUNCHERS_MAX];
	size_t have = 0;
	int p[2], i, any = 0, st;
	pid_t pid;
	char *q, *stop;

	for (i = 0; i < nents; i++)
		any |= ents[i].script;
	if (!any || pipe2(p, O_CLOEXEC))
		return;
	fflush(stdout);
	pid = fork();
	if (pid < 0) {
		close(p[0]);
		close(p[1]);
		return;
	}
	if (pid == 0) {
		alarm(launcher_secs);
		for (i = 0; i < nents; i++) {
			char *launcher, pair[600];
			int n, absent;

			if (ents[i].script)
				continue;
			launcher = read_launcher(ents[i].name, &absent);
			if (!launcher && !absent)
				continue;
			/* no config.json: an empty launcher stands for it */
			n = snprintf(pair, sizeof(pair), "%s%c%s", ents[i].name, 0,
				     launcher ? launcher : "");
			free(launcher);
			if (n > 0 && (size_t)n + 1 < sizeof(pair))
				put_all(p[1], pair, (size_t)n + 1);
		}
		_exit(0);
	}
	close(p[1]);
	for (;;) {
		ssize_t k = read(p[0], buf + have, sizeof(buf) - have);

		if (k < 0 && errno == EINTR)
			continue;
		if (k <= 0)
			break;
		have += (size_t)k;
		if (have == sizeof(buf))
			break;
	}
	close(p[0]);
	if (waitpid(pid, &st, 0) != pid || !WIFEXITED(st) || WEXITSTATUS(st) ||
	    have == sizeof(buf))
		return;
	stop = buf + have;
	for (q = buf; q < stop; ) {
		char *launcher = q + strlen(q) + 1;

		if (launcher >= stop)
			break;
		for (i = 0; i < nents; i++) {
			if (!*launcher) {
				/* a folder without config.json, beside launcher
				 * scripts (scan_ports() decides) */
				if (!ents[i].script && !strcmp(ents[i].name, q))
					ents[i].nocfg = 1;
			} else if (ents[i].script &&
				   !strcasecmp(ents[i].name, launcher)) {
				ents[i].hidden = 1;
			}
		}
		q = launcher + strlen(launcher) + 1;
	}
}

static int is_folder(const char *id);

/* the scripts' candidates, looked at in the order the folder lists them */
#define SCRIPT_CAND	1024
static struct ent sents[SCRIPT_CAND];

/*
 * What roms/ports holds: its folders (not hidden, not "media"; a link and
 * an entry of unknown kind count as one, as they always did), the first
 * LIST_MAX the folder lists, sorted by name - and then, in the room left,
 * its scripts, sorted by name (a script never takes a folder's place; of
 * the files that end in ".sh" at most SCRIPT_CAND are looked at, in the
 * order the folder lists them). Then each script's verdict (.bad, .dup and
 * .hidden). A name ending in ".sh" that is not a folder is a script,
 * whatever else it is: a link, a FIFO, a device are damaged ones, not left
 * out.
 */
static void scan_ports(void)
{
	int fd, i, j, nsents = 0, room;
	struct dirent *e;
	DIR *d;

	nents = more_ents = 0;
	fd = g_rootfd < 0 ? -1 : open_beneath(g_rootfd, "roms/ports",
					      O_RDONLY | O_DIRECTORY);
	d = fd < 0 ? NULL : fdopendir(fd);
	if (!d)
		return;			/* no ports folder: no ports */
	while ((e = readdir(d)) != NULL) {
		int folder = 0, script = 0;
		struct stat st;
		struct ent *to;

		if (e->d_name[0] == '.' || !strcmp(e->d_name, "media"))
			continue;
		if (e->d_type == DT_DIR) {
			folder = 1;
		} else if (e->d_type == DT_LNK || e->d_type == DT_UNKNOWN) {
			if (script_name(e->d_name)) {
				if (e->d_type == DT_UNKNOWN &&
				    !fstatat(fd, e->d_name, &st, AT_SYMLINK_NOFOLLOW) &&
				    S_ISDIR(st.st_mode))
					folder = 1;
				else
					script = 1;
			} else {
				folder = 1;
			}
		} else if (script_name(e->d_name)) {
			script = 1;
		}
		if (!folder && !script)
			continue;
		if (folder ? nents == LIST_MAX : nsents == SCRIPT_CAND) {
			more_ents = 1;
			continue;
		}
		to = folder ? &ents[nents++] : &sents[nsents++];
		memset(to, 0, sizeof(*to));
		snprintf(to->name, sizeof(to->name), "%s", e->d_name);
		to->script = script;
	}
	closedir(d);
	qsort(ents, (size_t)nents, sizeof(ents[0]), by_ent_name);
	qsort(sents, (size_t)nsents, sizeof(sents[0]), by_ent_name);
	room = LIST_MAX - nents;
	if (nsents > room) {
		more_ents = 1;
		nsents = room;
	}
	memcpy(&ents[nents], sents, (size_t)nsents * sizeof(sents[0]));
	nents += nsents;

	hide_launched();
	for (i = 0; i < nents; i++) {
		struct ent *s = &ents[i];
		const unsigned char *p;

		if (!s->script || s->hidden)
			continue;
		for (p = (const unsigned char *)s->name; *p; p++)
			if (*p < 0x20 || *p == 0x7f)
				s->bad = "the file name has a control character";
		if (!s->bad && !utf8_ok(s->name))
			s->bad = "the file name is not UTF-8 text";
		if (!s->bad) {
			s->has_id = script_id(s->name, s->id);
			if (!s->has_id)
				s->bad = "no id can be made of the file name "
					 "(1-32 of a-z 0-9 . _ -)";
		}
	}
	/* an id is one port's: a folder of that name is the port (a folder
	 * always wins), another script's id is nobody's; the script is
	 * damaged, and shown by its file name, never under the id */
	for (i = 0; i < nents; i++) {
		if (!ents[i].script || ents[i].hidden || !ents[i].has_id)
			continue;
		for (j = 0; j < nents; j++) {
			if (j == i)
				continue;
			if (ents[j].script && !ents[j].hidden && ents[j].has_id &&
			    !strcmp(ents[i].id, ents[j].id) && !ents[i].bad) {
				ents[i].bad = "another script makes the same id";
				ents[i].dup = 1;
			}
			if (!ents[j].script && !strcmp(ents[i].id, ents[j].name) &&
			    !ents[i].bad) {
				ents[i].bad = "a folder in roms/ports has the same name";
				ents[i].dup = 1;
			}
		}
		/* a folder of that name that is not in the list (any), which
		 * check_id() would start in its place: asked of the card */
		if (!ents[i].bad && is_folder(ents[i].id)) {
			ents[i].bad = "a folder in roms/ports has the same name";
			ents[i].dup = 1;
		}
	}
	/* a folder with no config.json beside script ports is one of theirs
	 * (TreeFrogUI's layout: Pico8.sh runs what is in Pico8/), not a port:
	 * not listed. Only when a script is a port of its own (the
	 * collection's launchers, hidden by their config.json, are not).
	 * Unless a script's id names it: that folder is the port of the id
	 * (it wins) and is shown, damaged, so the clash is seen. */
	for (i = j = 0; i < nents; i++)
		j |= ents[i].script && !ents[i].hidden;
	for (i = 0; j && i < nents; i++) {
		int k;

		if (ents[i].script || !ents[i].nocfg)
			continue;
		ents[i].hidden = 1;
		for (k = 0; k < nents; k++)
			if (ents[k].script && ents[k].has_id &&
			    !strcmp(ents[k].id, ents[i].name))
				ents[i].hidden = 0;
	}
}
/* the script ents[i] as one port's lines; the status (refuse() exits) */
static int check_script(int i)
{
	char rel[300], stem[256];
	struct ent *s = &ents[i];
	struct stat st;
	int fd;

	if (s->has_id && !s->dup)
		printf("id=%s\n", s->id);
	if (s->bad)
		refuse(EXIT_INVALID, "%s", s->bad);
	snprintf(rel, sizeof(rel), "roms/ports/%.255s", s->name);
	fd = open_beneath(g_rootfd, rel, O_RDONLY);
	if (fd < 0)
		refuse(EXIT_INVALID, errno == ELOOP ? "the script is a link" :
		       "cannot open the script");
	if (fstat(fd, &st) || !S_ISREG(st.st_mode))
		refuse(EXIT_INVALID, "the script is not a plain file");
	if (st.st_size > SCRIPT_MAX)
		refuse(EXIT_INVALID, "the script is larger than 64 KiB");
	close(fd);
	snprintf(stem, sizeof(stem), "%s", s->name);
	stem[strlen(stem) - 3] = 0;
	printf("result=ok\n");
	put_line("name", stem, NAME_MAX_B);
	printf("type=script\nbinary=%s\n", s->name);
	return EXIT_OK;
}

/* the one script an id ending in ".sh" stands for */
static int check_script_id(const char *root, const char *id)
{
	int i, first = -1;

	if (!port_id_ok(id))
		refuse(EXIT_INVALID, "the id is not 1-32 of a-z 0-9 . _ - "
		       "(not starting with . or -, no .., not ending with .)");
	if (g_rootfd < 0)
		refuse(EXIT_INVALID, "cannot open %s", root);
	scan_ports();
	for (i = 0; i < nents; i++)
		if (ents[i].script && !ents[i].hidden && ents[i].has_id &&
		    !strcmp(ents[i].id, id)) {
			first = i;
			break;
		}
	if (first < 0)
		refuse(EXIT_INVALID, "no script in roms/ports has the id %s", id);
	return check_script(first);
}

/* is roms/ports/<id> a folder (not a link to one)? */
static int is_folder(const char *id)
{
	char rel[64];
	int fd;

	if (g_rootfd < 0 || !port_id_ok(id))
		return 0;
	snprintf(rel, sizeof(rel), "roms/ports/%.40s", id);
	fd = open_beneath(g_rootfd, rel, O_PATH | O_DIRECTORY);
	if (fd < 0)
		return 0;
	close(fd);
	return 1;
}

/* a port by its id: a folder when there is one of that name, whatever it
 * is called (a folder always wins), else a script when the id says so */
static int check_id(const char *root, const char *id)
{
	if (script_name(id) && !is_folder(id))
		return check_script_id(root, id);
	return check_port(root, id);
}

/* --------------------------------------------------- several ports at once */

/*
 * Several ids, or --list (every folder of roms/ports but hidden ones and
 * "media", sorted, then its scripts in the room left of LIST_MAX, sorted;
 * each id once): one process for the
 * frontend's scan. Each port is answered by a child of its own, so its
 * lines and status are exactly a single run's, framed:
 *
 *   port=<the folder's name, a script's id>   (control characters as '?')
 *   ...the single run's lines...
 *   end=<its exit status>         (1 for a check that did not finish)
 *
 * and "truncated=1" after the last block when --list found more. A check
 * that takes longer than PORT_SECONDS is ended (a card that hangs). The
 * run's own status is 0, 64 for bad usage.
 */
enum { BLOCK_ID, BLOCK_FOLDER, BLOCK_SCRIPT };

/* ent: the script's place in ents, for BLOCK_SCRIPT */
static void one_block(const char *root, const char *id, int kind, int ent)
{
	pid_t pid;
	int st, code;
	const char *p;

	fputs("port=", stdout);
	for (p = id; *p; p++)
		putchar((unsigned char)*p < 0x20 || *p == 0x7f ? '?' : *p);
	putchar('\n');
	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		alarm(PORT_SECONDS);
		/* the launcher reads of an id's check are inside its limit: they
		 * are given less, and hide nothing when they run out */
		launcher_secs = PORT_SECONDS > 1 ? PORT_SECONDS / 2 : 1;
		exit(kind == BLOCK_SCRIPT ? check_script(ent) :
		     kind == BLOCK_FOLDER ? check_port(root, id) :
		     check_id(root, id));
	}
	if (pid < 0 || waitpid(pid, &st, 0) != pid)
		st = -1;
	code = pid > 0 && st >= 0 && WIFEXITED(st) ? WEXITSTATUS(st) : -1;
	if (code < 0) {
		printf("result=invalid\nreason=the check did not finish\n");
		code = EXIT_INVALID;
	}
	printf("end=%d\n", code);
	fflush(stdout);
}

static int list_all(const char *root)
{
	int i;

	scan_ports();
	for (i = 0; i < nents; i++) {
		struct ent *e = &ents[i];

		if (e->hidden)
			continue;
		if (e->script)
			one_block(root, e->has_id && !e->dup ? e->id : e->name, BLOCK_SCRIPT, i);
		else
			one_block(root, e->name, BLOCK_FOLDER, -1);
	}
	if (more_ents)
		printf("truncated=1\n");
	return EXIT_OK;
}

/* the card's top folder, then no more root */
static void open_card(const char *root)
{
	g_rootfd = open(root, O_PATH | O_DIRECTORY | O_CLOEXEC);
	drop_root();
}

int main(int argc, char **argv)
{
	const char *root = "/share";
	int i = 1;

	if (argc > 2 && !strcmp(argv[1], "--root")) {
		root = argv[2];
		i = 3;
	}
	if (argc - i == 1 && !strcmp(argv[i], "--list")) {
		open_card(root);
		return list_all(root);
	}
	if (argc - i < 1 || argc - i > LIST_MAX)
		usage();
	/* no id starts with '-' (a folder of that name is only ever found by
	 * --list, which refuses it as an id): never an option in disguise */
	for (int j = i; j < argc; j++)
		if (argv[j][0] == '-')
			usage();
	open_card(root);
	if (argc - i == 1)
		return check_id(root, argv[i]);
	for (; i < argc; i++)
		one_block(root, argv[i], BLOCK_ID, -1);
	return EXIT_OK;
}
