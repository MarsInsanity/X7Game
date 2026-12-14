// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * test_padd - x7-padd reads the "X7 Remote Pad" (x7-remoted's device,
 * REMOTE-PLAN 3) as one more source: its hat and buttons merge into the
 * virtual pad, and when the device goes away only the buttons it held are
 * released. The whole daemon runs in a forked child over fake devices:
 * pipes behind wrapped open(), ioctl(), opendir(), readdir() (the link
 * flags of run-tests.sh), made before the fork so both sides see them.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

int x7_padd_main(void);		/* x7-padd.c compiled with -Dmain=x7_padd_main */

static int failed;

#define CHECK(c) do { if (!(c)) { \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
	failed = 1; } } while (0)

static void fail(const char *what)
{
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, what);
	failed = 1;
}

/* ------------------------------------------------------ the fake devices */

enum { REMOTE, RAW, PADLIKE, NDEV };

struct fake {
	const char *name;
	int keys[16];		/* the KEY codes it has, 0 ended */
	int present;
	int opened;		/* a wrap_open handed its fd out once */
	int rfd, wfd;		/* the pipe: the daemon reads rfd */
} src[NDEV];

static int ui_rfd, ui_wfd;	/* the fake /dev/uinput */

/* the console's devices and the Remote Pad; PADLIKE has the pad's own name
 * and game buttons, which the daemon must leave alone (reading it would
 * echo the virtual pad into itself) */
static void make_fakes(void)
{
	int i;

	src[REMOTE] = (struct fake){
		.name = "X7 Remote Pad",
		.keys = { BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST,
			  BTN_TL, BTN_TL2, BTN_TR, BTN_TR2,
			  BTN_START, BTN_SELECT, BTN_MODE },
		.present = 1,
	};
	src[RAW] = (struct fake){
		.name = "gpio-keys",
		.keys = { BTN_SOUTH, BTN_DPAD_UP, BTN_DPAD_DOWN },
		.present = 1,
	};
	src[PADLIKE] = (struct fake){
		.name = "X7 Game Gamepad",
		.keys = { BTN_SOUTH },
		.present = 1,
	};
	for (i = 0; i < NDEV; i++) {
		int p[2];

		if (pipe2(p, O_NONBLOCK | O_CLOEXEC)) {
			perror("pipe2");
			exit(2);
		}
		src[i].rfd = p[0];
		src[i].wfd = p[1];
	}
	{
		int u[2];

		if (pipe2(u, O_NONBLOCK | O_CLOEXEC)) {
			perror("pipe2");
			exit(2);
		}
		ui_rfd = u[0];
		ui_wfd = u[1];
	}
}

DIR *__real_opendir(const char *);
struct dirent *__real_readdir(DIR *);
int __real_closedir(DIR *);
int __real_open(const char *, int, ...);

static char dirmarker;

DIR *__wrap_opendir(const char *path)
{
	if (!strcmp(path, "/dev/input"))
		return (DIR *)&dirmarker;
	return __real_opendir(path);
}

static int next_entry;
static struct dirent ent[NDEV];

struct dirent *__wrap_readdir(DIR *d)
{
	if (d != (DIR *)&dirmarker)
		return __real_readdir(d);
	while (next_entry < NDEV) {
		int i = next_entry++;

		if (src[i].present) {
			memset(&ent[i], 0, sizeof(ent[i]));
			snprintf(ent[i].d_name, sizeof(ent[i].d_name),
				 "event%d", i);
			return &ent[i];
		}
	}
	return NULL;
}

int __wrap_closedir(DIR *d)
{
	return d == (DIR *)&dirmarker ? 0 : __real_closedir(d);
}

int __wrap_open(const char *path, int flags, ...)
{
	int i;

	if (!strcmp(path, "/dev/uinput"))
		return ui_wfd;
	if (sscanf(path, "/dev/input/event%d", &i) == 1 && i >= 0 &&
	    i < NDEV && src[i].present) {
		/* the same node again (a rescan while we watch it): a dup
		 * has the same inode, so the daemon's "read already" check
		 * skips it without touching the fd it is polling */
		if (src[i].opened)
			return dup(src[i].rfd);
		src[i].opened = 1;
		return src[i].rfd;
	}
	return __real_open(path, flags, 0);
}

static struct fake *by_fd(int fd)
{
	int i;

	for (i = 0; i < NDEV; i++)
		if (src[i].present && src[i].rfd == fd)
			return &src[i];
	return NULL;
}

int __wrap_ioctl(int fd, unsigned long req, ...)
{
	struct fake *d = by_fd(fd);
	va_list ap;
	void *arg;

	va_start(ap, req);
	arg = va_arg(ap, void *);
	va_end(ap);
	if (_IOC_TYPE(req) == 'U') {	/* the uinput ioctls: whatever the
					 * daemon asks, it gets */
		if (fd == ui_wfd)
			return 0;
		errno = ENOTTY;
		return -1;
	}
	if (!d || _IOC_TYPE(req) != 'E') {
		errno = ENOTTY;
		return -1;
	}
	switch (_IOC_NR(req)) {
	case 0x06:			/* EVIOCGNAME */
		snprintf(arg, _IOC_SIZE(req), "%s", d->name);
		return 0;
	case 0x20 + EV_KEY: {		/* EVIOCGBIT(EV_KEY) */
		unsigned long *bits = arg;
		int k;

		for (k = 0; d->keys[k]; k++)
			bits[d->keys[k] / (8 * sizeof(long))] |=
				1UL << (d->keys[k] % (8 * sizeof(long)));
		return 0;
	}
	}
	errno = ENOTTY;
	return -1;
}

/* ------------------------------------------------------------- the child */

static const char *logpath;

static void child(void)
{
	int i, lf;

	lf = __real_open(logpath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	dup2(lf, 2);
	for (i = 0; i < NDEV; i++)
		close(src[i].wfd);	/* the parent's ends of the sources */
	close(ui_rfd);			/* and of the pad */
	x7_padd_main();			/* never returns */
	_exit(0);
}

/* ------------------------------------------------------------- the tests */

static void src_send(int i, int type, int code, int value)
{
	struct input_event e;

	memset(&e, 0, sizeof(e));
	e.type = type;
	e.code = code;
	e.value = value;
	CHECK(write(src[i].wfd, &e, sizeof(e)) == (ssize_t)sizeof(e));
}

/* one report of the virtual pad: everything up to and including a SYN */
static struct { int type, code, value; } got[64];
static int ngot;

static void read_report(void)
{
	struct pollfd p = { .fd = ui_rfd, .events = POLLIN };
	struct input_event e;

	ngot = 0;
	for (;;) {
		if (poll(&p, 1, 5000) <= 0) {
			fail("no report from the virtual pad (5 s)");
			return;
		}
		if (read(ui_rfd, &e, sizeof(e)) != (ssize_t)sizeof(e)) {
			fail("short read from the virtual pad");
			return;
		}
		got[ngot].type = e.type;
		got[ngot].code = e.code;
		got[ngot].value = e.value;
		if (++ngot >= 64)
			ngot = 63;
		if (e.type == EV_SYN)
			return;
	}
}

static int has(int type, int code, int value)
{
	int i;

	for (i = 0; i < ngot; i++)
		if (got[i].type == type && got[i].code == code &&
		    got[i].value == value)
			return 1;
	return 0;
}

/* nothing came for ms: the device is left alone (a device the daemon must
 * not read answers nothing however much it is pressed) */
static void silence(int ms)
{
	struct pollfd p = { .fd = ui_rfd, .events = POLLIN };
	struct input_event e;

	if (poll(&p, 1, ms) != 0) {
		fail("an event came where none was due");
		while (read(ui_rfd, &e, sizeof(e)) == (ssize_t)sizeof(e))
			;
	}
}

int main(void)
{
	const char *dir = getenv("X7R_TEST_DIR");
	static char logbuf[512], *log;
	FILE *f;
	pid_t pid;
	int st, i;

	if (!dir || !*dir)
		dir = getenv("TMPDIR");
	if (!dir || !*dir)
		dir = ".";
	snprintf(logbuf, sizeof(logbuf), "%s/padd.log", dir);
	unlink(logbuf);
	logpath = logbuf;

	make_fakes();
	pid = fork();
	if (pid < 0) {
		perror("fork");
		return 2;
	}
	if (pid == 0)
		child();
	/* the child's ends are of no use here */
	for (i = 0; i < NDEV; i++)
		close(src[i].rfd);
	close(ui_wfd);

	/* the Remote Pad's D-pad is a hat, and it merges into the virtual
	 * pad's hat - the change this phase adds to x7-padd */
	src_send(REMOTE, EV_ABS, ABS_HAT0X, 1);
	src_send(REMOTE, EV_SYN, SYN_REPORT, 0);
	read_report();
	/* both hat axes are re-reported when one changes: the report shape
	 * x7-padd's sync_pad has always had */
	CHECK(ngot == 3);
	CHECK(has(EV_ABS, ABS_HAT0X, 1));

	/* its buttons merge as any source's do */
	src_send(REMOTE, EV_KEY, BTN_SOUTH, 1);
	src_send(REMOTE, EV_SYN, SYN_REPORT, 0);
	read_report();
	CHECK(has(EV_KEY, BTN_SOUTH, 1));

	/* the console's raw keys still merge (BTN_DPAD_* to the hat) */
	src_send(RAW, EV_KEY, BTN_DPAD_UP, 1);
	src_send(RAW, EV_SYN, SYN_REPORT, 0);
	read_report();
	CHECK(has(EV_ABS, ABS_HAT0Y, -1));

	/* hat and key of one axis from different sources: the pad shows
	 * both held together (the hat's value is the sum) */
	src_send(REMOTE, EV_ABS, ABS_HAT0Y, 1);
	src_send(REMOTE, EV_SYN, SYN_REPORT, 0);
	read_report();
	CHECK(has(EV_ABS, ABS_HAT0Y, 0));
	CHECK(has(EV_ABS, ABS_HAT0X, 1));	/* X kept, only re-reported */

	/* the Remote Pad goes away (the client disconnected): everything
	 * it held is released, and only that - the raw device still holds
	 * D-pad up, so the hat keeps Y = -1 while X and B go */
	close(src[REMOTE].wfd);
	read_report();
	CHECK(has(EV_KEY, BTN_SOUTH, 0));
	CHECK(has(EV_ABS, ABS_HAT0X, 0));
	CHECK(has(EV_ABS, ABS_HAT0Y, -1));
	CHECK(!has(EV_KEY, BTN_SOUTH, 1));
	CHECK(ngot <= 5);

	/* the pad-named device is not a source: the daemon has closed it
	 * (the write gives EPIPE) and nothing of it reaches the virtual pad
	 * (no echo loop) */
	{
		struct input_event e;
		__sighandler_t old = signal(SIGPIPE, SIG_IGN);
		ssize_t r;

		memset(&e, 0, sizeof(e));
		e.type = EV_KEY;
		e.code = BTN_SOUTH;
		e.value = 1;
		r = write(src[PADLIKE].wfd, &e, sizeof(e));
		CHECK(r == (ssize_t)sizeof(e) || (r < 0 && errno == EPIPE));
		e.type = EV_SYN;
		r = write(src[PADLIKE].wfd, &e, sizeof(e));
		CHECK(r == (ssize_t)sizeof(e) || (r < 0 && errno == EPIPE));
		signal(SIGPIPE, old);
	}
	silence(300);

	/* the daemon stops quietly on TERM */
	kill(pid, SIGTERM);
	waitpid(pid, &st, 0);
	CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);

	/* and the log says the Remote Pad was taken as a source */
	log = NULL;
	f = fopen(logpath, "re");
	CHECK(f != NULL);
	if (f) {
		long size;

		fseek(f, 0, SEEK_END);
		size = ftell(f);
		rewind(f);
		log = malloc(size + 1);
		CHECK(log != NULL);
		if (log) {
			CHECK(fread(log, 1, size, f) == (size_t)size);
			log[size] = 0;
		}
		fclose(f);
	}
	if (log)
		CHECK(strstr(log, "X7 Remote Pad"));
	free(log);
	unlink(logpath);

	printf("test_padd: %s\n", failed ? "FAIL" : "ok");
	return failed;
}
