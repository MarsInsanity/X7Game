// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7-thumb - the decoder of the Storage page's photo previews, a program
 * of its own (see thumb.h): stdin the picture (opened by the frontend),
 * stdout a pipe for the answer (struct thumb_reply). It locks itself down
 * before reading a byte of the picture.
 *
 * The decoder is stb_image (stb_image.h, v2.34 of nothings/stb at commit
 * 6b5799bae8a1fe3792691ef4b72ae26434c3e799, unmodified; MIT or public
 * domain, LICENSE.stb_image), built here for PNG and JPEG only, reading
 * through callbacks on the open file, its allocations through a capped
 * heap.
 *
 * Built with X7_THUMB_LIB: the decode alone, no main() (the host tests).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "thumb.h"

/* ------------------------------------------------------- the capped heap */

/* every block carries its size in front of it (16 bytes keep the
 * alignment malloc() gives); the decoder's whole heap stays under
 * THUMB_HEAP, a request past it fails as an out-of-memory would */
#define HDR	16
static size_t heap_used;

static void *cap_malloc(size_t n)
{
	unsigned char *p;

	if (n > THUMB_HEAP - heap_used)
		return NULL;
	p = malloc(n + HDR);
	if (!p)
		return NULL;
	memcpy(p, &n, sizeof(n));
	heap_used += n;
	return p + HDR;
}

static void cap_free(void *q)
{
	unsigned char *p = q;
	size_t n;

	if (!p)
		return;
	p -= HDR;
	memcpy(&n, p, sizeof(n));
	heap_used -= n;
	free(p);
}

static void *cap_realloc(void *q, size_t n)
{
	unsigned char *p = q, *r;
	size_t old;

	if (!p)
		return cap_malloc(n);
	p -= HDR;
	memcpy(&old, p, sizeof(old));
	if (n > old && n - old > THUMB_HEAP - heap_used)
		return NULL;
	r = realloc(p, n + HDR);
	if (!r)
		return NULL;
	memcpy(r, &n, sizeof(n));
	heap_used = heap_used - old + n;
	return r + HDR;
}

/* --------------------------------------------------------- stb_image */

/* what the console writes: RetroArch's screenshots are PNG (built with
 * its PNG writer); photos copied in are JPEG */
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
/* (STBI_ONLY_* leaves the GIF loader's declaration in; this takes it out) */
#define STBI_NO_GIF
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS	8192
#define STBI_MALLOC(sz)		cap_malloc(sz)
#define STBI_REALLOC(p, sz)	cap_realloc(p, sz)
#define STBI_FREE(p)		cap_free(p)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
/* a vendored file, kept as it comes: its own style is not checked */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wmissing-prototypes"
#pragma GCC diagnostic ignored "-Wmissing-declarations"
#pragma GCC diagnostic ignored "-Wstrict-prototypes"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wunused-value"
#include "stb_image.h"
#pragma GCC diagnostic pop

/* the file, read through stb_image's callbacks */
static int cb_fd = -1, cb_eof;

static int cb_read(void *user, char *data, int size)
{
	ssize_t k;

	(void)user;
	do
		k = read(cb_fd, data, (size_t)size);
	while (k < 0 && errno == EINTR);
	if (k <= 0) {
		cb_eof = 1;
		return 0;
	}
	return (int)k;
}

static void cb_skip(void *user, int n)
{
	(void)user;
	if (lseek(cb_fd, n, SEEK_CUR) < 0)
		cb_eof = 1;
}

static int cb_at_eof(void *user)
{
	(void)user;
	return cb_eof;
}

static const stbi_io_callbacks cbs = { cb_read, cb_skip, cb_at_eof };

/* ------------------------------------------------------------ the decode */

int thumb_decode_bg = -1;

int thumb_decode_fd(int fd, struct thumb *out)
{
	unsigned char *img;
	int w = 0, h = 0, n = 0, tw, th, x, y;
	int comp = 3;		/* channels of img */

	heap_used = 0;
	cb_fd = fd;
	cb_eof = 0;
	/* the size first, from the header: a picture too big for the heap
	 * is not worth seconds of decoding to find out */
	if (!stbi_info_from_callbacks(&cbs, NULL, &w, &h, &n) || w <= 0 ||
	    h <= 0 || (uint64_t)w * (uint64_t)h > THUMB_PIXELS_MAX)
		return -1;
	if (lseek(fd, 0, SEEK_SET) != 0)
		return -1;
	cb_eof = 0;
	/* a picture with transparency, when told what to lay it over (a
	 * port's box art on its label): four channels, mixed below; any
	 * other picture three, as it always was */
	if (thumb_decode_bg >= 0 && (n == 2 || n == 4))
		comp = 4;
	img = stbi_load_from_callbacks(&cbs, NULL, &w, &h, &n, comp);
	if (!img)
		return -1;
	if (w <= 0 || h <= 0 || (uint64_t)w * (uint64_t)h > THUMB_PIXELS_MAX) {
		stbi_image_free(img);
		return -1;
	}
	/* fit the box, never larger than the picture */
	tw = w;
	th = h;
	if (tw > THUMB_W || th > THUMB_H) {
		if ((uint64_t)w * THUMB_H > (uint64_t)h * THUMB_W) {
			tw = THUMB_W;
			th = (int)(((uint64_t)h * THUMB_W + (uint64_t)w / 2) /
				   (uint64_t)w);
		} else {
			th = THUMB_H;
			tw = (int)(((uint64_t)w * THUMB_H + (uint64_t)h / 2) /
				   (uint64_t)h);
		}
		if (tw < 1)
			tw = 1;
		if (th < 1)
			th = 1;
	}
	/* each pixel of the thumbnail the mean of its block of the picture */
	for (y = 0; y < th; y++) {
		int y0 = (int)((uint64_t)y * (uint64_t)h / (uint64_t)th);
		int y1 = (int)((uint64_t)(y + 1) * (uint64_t)h / (uint64_t)th);

		if (y1 <= y0)
			y1 = y0 + 1;
		for (x = 0; x < tw; x++) {
			int x0 = (int)((uint64_t)x * (uint64_t)w / (uint64_t)tw);
			int x1 = (int)((uint64_t)(x + 1) * (uint64_t)w /
				       (uint64_t)tw);
			uint32_t s[3] = { 0, 0, 0 }, cnt;
			int i, j;

			if (x1 <= x0)
				x1 = x0 + 1;
			for (j = y0; j < y1; j++) {
				const unsigned char *p = img +
					((size_t)j * (size_t)w + (size_t)x0) *
					(size_t)comp;

				for (i = x0; i < x1; i++, p += comp) {
					if (comp == 4) {
						/* over the colour: a + (255 -
						 * a) of it, in 255ths */
						uint32_t a = p[3], b = 255 - a;

						s[0] += (p[0] * a + (uint32_t)((thumb_decode_bg >> 16) & 255) * b + 127) / 255;
						s[1] += (p[1] * a + (uint32_t)((thumb_decode_bg >> 8) & 255) * b + 127) / 255;
						s[2] += (p[2] * a + (uint32_t)(thumb_decode_bg & 255) * b + 127) / 255;
						continue;
					}
					s[0] += p[0];
					s[1] += p[1];
					s[2] += p[2];
				}
			}
			cnt = (uint32_t)(x1 - x0) * (uint32_t)(y1 - y0);
			out->px[y * tw + x] = (uint16_t)(
				((s[0] / cnt) >> 3) << 11 |
				((s[1] / cnt) >> 2) << 5 |
				((s[2] / cnt) >> 3));
		}
	}
	out->w = tw;
	out->h = th;
	stbi_image_free(img);
	return 0;
}

#ifndef X7_THUMB_LIB

/* ------------------------------------------------------- the lock-down */

/* the sanitizers of the test build: their reports need stderr, and their
 * runtime needs more address space than the decoder */
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_UNDEFINED__)
#define SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SANITIZED 1
#endif
#endif
#ifndef SANITIZED
#define SANITIZED 0
#endif

static int set_limit(int what, rlim_t v)
{
	struct rlimit r = { v, v };

	return setrlimit(what, &r);
}

/* a fresh program: its whole address space is bounded (the test build's
 * sanitizers reserve far more than that for their own shadow memory: there
 * the capped heap is the bound) */
static int limits(void)
{
	int bad = 0;

	if (!SANITIZED)
		bad |= set_limit(RLIMIT_AS, THUMB_AS);
	bad |= set_limit(RLIMIT_CPU, THUMB_CPU_S);
	bad |= set_limit(RLIMIT_FSIZE, 0);
	bad |= set_limit(RLIMIT_CORE, 0);
	bad |= set_limit(RLIMIT_NOFILE, 3);
	return bad ? -1 : 0;
}

/* every file but stdin and stdout (and stderr, in the test build: the
 * sanitizers write their reports there) */
static void close_others(void)
{
	int from = SANITIZED ? 3 : 2;

#ifdef SYS_close_range
	if (syscall(SYS_close_range, (unsigned)from, ~0u, 0u) == 0)
		return;
#endif
	{
		struct rlimit r;
		long max = 1024, fd;

		if (!getrlimit(RLIMIT_NOFILE, &r) &&
		    r.rlim_cur != RLIM_INFINITY && r.rlim_cur < 65536)
			max = (long)r.rlim_cur;
		for (fd = from; fd < max; fd++)
			close((int)fd);
	}
}

/* root becomes nobody, with no other group; checked, every id. Not root
 * already (the host tests), it only checks it is not. */
static int drop_root(void)
{
	uid_t r, e, s;
	gid_t gr, ge, gs;

	if (getuid() == 0 || geteuid() == 0) {
		if (setgroups(0, NULL) ||
		    setresgid(THUMB_GID, THUMB_GID, THUMB_GID) ||
		    setresuid(THUMB_UID, THUMB_UID, THUMB_UID))
			return -1;
		if (getgroups(0, NULL) != 0)
			return -1;
	}
	if (getresuid(&r, &e, &s) || getresgid(&gr, &ge, &gs) ||
	    !r || !e || !s || !gr || !ge || !gs)
		return -1;
	/* and no way back */
	if (setuid(0) == 0 || setgid(0) == 0)
		return -1;
	return 0;
}

/* seccomp: the architecture it was built for (on another, the first
 * call ends it: the frontend logs why), the calls the decode needs, read
 * only on stdin, write only on stdout, no memory ever executable */
#if defined(__x86_64__)
#define SC_ARCH	AUDIT_ARCH_X86_64
#elif defined(__i386__)
#define SC_ARCH	AUDIT_ARCH_I386
#elif defined(__aarch64__)
#define SC_ARCH	AUDIT_ARCH_AARCH64
#elif defined(__arm__) && defined(__ARMEL__)
#define SC_ARCH	AUDIT_ARCH_ARM
#elif defined(__mips__) && defined(__MIPSEL__) && _MIPS_SIM == _ABIO32
#define SC_ARCH	AUDIT_ARCH_MIPSEL
#endif

#ifdef SECCOMP_RET_KILL_PROCESS
#define SC_KILL	SECCOMP_RET_KILL_PROCESS
#else
#define SC_KILL	SECCOMP_RET_KILL
#endif

/* the low words of the arguments (the targets are little-endian) */
#define SC_NR	offsetof(struct seccomp_data, nr)
#define SC_ARG(i)	offsetof(struct seccomp_data, args[i])
#define ALLOW(n)						\
	BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (n), 0, 1),		\
	BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
/* call n only on file fd; otherwise on to the next rule, nr reloaded */
#define ALLOW_FD(n, fd)						\
	BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (n), 0, 4),		\
	BPF_STMT(BPF_LD | BPF_W | BPF_ABS, SC_ARG(0)),		\
	BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (fd), 0, 1),	\
	BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),		\
	BPF_STMT(BPF_LD | BPF_W | BPF_ABS, SC_NR)
/* call n only without PROT_EXEC in its third argument (mmap, mmap2,
 * mprotect): allowed, or refused, never on to another rule */
#define ALLOW_NOEXEC(n)						\
	BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (n), 0, 4),		\
	BPF_STMT(BPF_LD | BPF_W | BPF_ABS, SC_ARG(2)),		\
	BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, PROT_EXEC, 1, 0),	\
	BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),		\
	BPF_STMT(BPF_RET | BPF_K, NO)

/* the test build lets a refused call fail (EPERM) rather than end the
 * process, so a sanitizer's report still gets out */
#define NO	(SANITIZED ? SECCOMP_RET_ERRNO | EPERM : SC_KILL)

static int lock_down(void)
{
#ifdef SC_ARCH
	struct sock_filter f[] = {
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
			 offsetof(struct seccomp_data, arch)),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SC_ARCH, 1, 0),
		BPF_STMT(BPF_RET | BPF_K, SC_KILL),
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS, SC_NR),
#if defined(__x86_64__)
		/* no x32 calls in an x86-64 program */
		BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1),
		BPF_STMT(BPF_RET | BPF_K, SC_KILL),
#endif
		ALLOW_FD(__NR_read, 0),
		ALLOW_FD(__NR_write, 1),
#if SANITIZED
		ALLOW_FD(__NR_write, 2),
#endif
		ALLOW_FD(__NR_lseek, 0),
#ifdef __NR__llseek
		ALLOW_FD(__NR__llseek, 0),
#endif
#ifdef __NR_mmap
		ALLOW_NOEXEC(__NR_mmap),
#endif
#ifdef __NR_mmap2
		ALLOW_NOEXEC(__NR_mmap2),
#endif
		ALLOW_NOEXEC(__NR_mprotect),
		ALLOW(__NR_close),
		ALLOW(__NR_munmap),
		ALLOW(__NR_mremap),
		ALLOW(__NR_brk),
		ALLOW(__NR_madvise),
#ifdef __NR_futex
		ALLOW(__NR_futex),
#endif
#ifdef __NR_clock_gettime
		ALLOW(__NR_clock_gettime),
#endif
#ifdef __NR_clock_gettime64
		ALLOW(__NR_clock_gettime64),
#endif
		ALLOW(__NR_rt_sigreturn),
#ifdef __NR_sigreturn
		ALLOW(__NR_sigreturn),
#endif
		ALLOW(__NR_exit),
		ALLOW(__NR_exit_group),
		BPF_STMT(BPF_RET | BPF_K, NO),
	};
	struct sock_fprog prog = {
		.len = (unsigned short)(sizeof(f) / sizeof(f[0])),
		.filter = f,
	};

	return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog, 0, 0);
#else
	/* an architecture the filter does not know: no decoding at all */
	return -1;
#endif
}

static int write_all(int fd, const void *p, size_t n)
{
	const unsigned char *b = p;

	while (n) {
		ssize_t k = write(fd, b, n);

		if (k < 0 && errno == EINTR)
			continue;
		if (k <= 0)
			return -1;
		b += k;
		n -= (size_t)k;
	}
	return 0;
}

#ifdef X7_THUMB_TEST
#include <sys/ptrace.h>
#include <sys/socket.h>

/* the forbidden calls, once locked down: 1 if one went through */
static int escape(int which, pid_t parent)
{
	int got = 0;

	if (which == 1 || which == 10)
		got |= open("/etc/hostname", O_RDONLY) >= 0;
	if (which == 2 || which == 10)
		got |= socket(AF_UNIX, SOCK_STREAM, 0) >= 0;
	if (which == 3 || which == 10)
		got |= kill(parent, 0) == 0;
	if (which == 4 || which == 10)
		got |= ptrace(PTRACE_ATTACH, parent, NULL, NULL) == 0;
	if (which == 5 || which == 10) {
		char *const argv[] = { (char *)"sh", NULL };

		got |= execve("/bin/sh", argv, argv + 1) == 0;
	}
	if (which == 6 || which == 10) {
		pid_t p = fork();

		if (p == 0)
			_exit(0);
		got |= p > 0;
	}
	/* (the test build may write its reports to stderr) */
	if (which == 7 || (which == 10 && !SANITIZED))
		got |= write(2, "x", 1) == 1;
	if (which == 8 || which == 10)
		got |= mmap(NULL, 4096, PROT_READ | PROT_EXEC,
			    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) != MAP_FAILED;
	if (which == 9 || which == 10) {
		void *m = mmap(NULL, 4096, PROT_READ | PROT_WRITE,
			       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

		got |= m != MAP_FAILED &&
		       mprotect(m, 4096, PROT_READ | PROT_EXEC) == 0;
	}
	/* (not in 10) 40 MB past the capped heap: the address space limit
	 * must refuse it */
	if (which == 11) {
		/* volatile: a block only written is no block to GCC 15 (it
		 * drops the malloc() and takes it as a success); kept in a
		 * volatile it is really asked for, its pages really touched */
		char *volatile m = malloc(40u << 20);

		if (m) {
			memset(m, 1, 40u << 20);
			got = m[(40u << 20) - 1] == 1;
		}
	}
	/* (not in 10) the control: 8 MB fits in the limit, and is said to */
	if (which == 12) {
		char *volatile m = malloc(8u << 20);

		if (m) {
			memset(m, 1, 8u << 20);
			got = m[(8u << 20) - 1] == 1;
		}
	}
	return got;
}
#endif

int main(int argc, char **argv)
{
	static struct thumb_reply rp;
	struct thumb *t;
	struct stat st;
	int spin = 0, esc = 0, uid;
	pid_t parent = getppid();

#ifdef X7_THUMB_TEST
	{
		int i;

		for (i = 1; i < argc; i++) {
			if (!strncmp(argv[i], "--sleep=", 8))
				sleep((unsigned)atoi(argv[i] + 8));
			else if (!strcmp(argv[i], "--spin"))
				spin = 1;
			else if (!strncmp(argv[i], "--escape=", 9))
				esc = atoi(argv[i] + 9);
		}
	}
#else
	(void)spin;
	(void)esc;
	(void)parent;
#endif
	/* the one option of the real decoder: what a picture with
	 * transparency is laid over (6 hex digits, nothing else) */
	{
		int i;

		for (i = 1; i < argc; i++)
			if (!strncmp(argv[i], "--bg=", 5) &&
			    strlen(argv[i]) == 11 &&
			    strspn(argv[i] + 5, "0123456789ABCDEFabcdef") == 6)
				thumb_decode_bg = (int)strtol(argv[i] + 5,
							      NULL, 16);
	}
	signal(SIGALRM, SIG_DFL);
	signal(SIGXCPU, SIG_DFL);
	/* stdin the picture, as the frontend opened it */
	if (fstat(0, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 ||
	    (uint64_t)st.st_size > THUMB_FILE_MAX)
		return THUMB_EXIT_FILE;
	close_others();
	t = calloc(1, sizeof(*t));
	if (!t || limits() || drop_root() ||
	    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) ||
	    prctl(PR_SET_DUMPABLE, 0, 0, 0, 0))
		return THUMB_EXIT_LOCK;
	uid = (int)getuid();
	/* the single core goes to the menus first; a wall clock too */
	if (nice(10) == -1)
		errno = 0;
	alarm(THUMB_TIMEOUT_MS / 1000 + 1);
	if (lock_down())
		return THUMB_EXIT_LOCK;
#ifdef X7_THUMB_TEST
	if (spin)
		for (;;)
			;
#endif
	rp.magic = THUMB_MAGIC;
	rp.uid = uid;
	if (thumb_decode_fd(0, t) == 0) {
		rp.ok = 1;
		rp.w = t->w;
		rp.h = t->h;
		memcpy(rp.px, t->px, (size_t)t->w * (size_t)t->h * 2);
	}
#ifdef X7_THUMB_TEST
	if (esc && escape(esc, parent))
		rp.w = 7;
#endif
	write_all(1, &rp, sizeof(rp));
	/* the call itself: a sanitizer's _exit() makes calls of its own
	 * the filter refuses */
	syscall(__NR_exit_group, 0);
	return 0;
}

#endif /* X7_THUMB_LIB */
