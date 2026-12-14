/* x7-remoted.c - the device daemon of the remote view and control
 * (docs/REMOTE-PLAN.md, phase A): the console's screen and pad on the PC
 * over the USB cable's network function.
 *
 *   - one TCP connection on 10.77.0.2:5001 (usb0 only; the PC is always
 *     10.77.0.1), one X7R/1 banner, then length-prefixed 'J' (JSON) and
 *     'F' (frame block) messages, per docs/REMOTE-PLAN.md 1-3 and 6 and
 *     the exact layouts in x7-remote.h;
 *   - the screen: the visible fb page with x7shot's pan-flip retry, the
 *     scale window (a scaled game's own frame, never the letterbox), the
 *     frame held in RAM, dirty 64x64 tiles, codec-1 RLE;
 *   - the input: INPUT's presses go to inject.c, the "X7 Remote Pad"
 *     uinput device this module owns while a client is served; it is
 *     created on connect, released and destroyed on disconnect and on a
 *     gate change (REMOTE-PLAN.md 3, inject.h).
 *
 * It stays out of the way of a game and of the benchmarks (REMOTE-PLAN.md
 * 1): nice 19 with SCHED_BATCH, streaming only while the PC asks for it,
 * no read and no hash of the screen while a benchmark holds
 * /run/x7-bench.lock, and one page hash per tick when the screen is
 * still (idle skip).
 *
 * Started by init and gated by itself (REMOTE-PLAN.md 2 and 4): it runs
 * exactly while the USB debug shell switch says on and child mode says
 * off - the same switch, the same fail-closed reading as x7-usb-shell's
 * child_mode(), here in C.  Every 30 s and on SIGUSR1 (x7-usb-shell
 * apply's wake) it re-reads the gate; off, it stops listening, drops its
 * client, removes the injection device and writes "off" to
 * /run/x7-remote.state - the process stays, so a switch takes effect
 * without a reboot.  The state file says off / listening / connected,
 * exactly those words, which the frontend's corner dot reads.
 *
 * Test hooks (a root shell can set them anyway; the daemon runs from
 * init with an empty environment, so on the device none of these are
 * ever set): X7R_FAKE_FB (a directory with the fb0 sysfs files - stride,
 * bits_per_pixel, pan, scale - and the page as a file named fb0),
 * X7R_STATE, X7R_BENCH_LOCK, X7R_DEVOPS, X7R_SECURITY, X7R_BATTERY,
 * X7R_EMU_INFO, X7R_EMU_LOG, X7R_LAUNCH, X7R_ROMS (other paths),
 * X7R_TEST_BIND ("ip:port", and the PC-address check is skipped with it)
 * and X7R_TEST_LIFETIME (seconds; the daemon exits after it).  The
 * injection's stand-in is inject.c's X7R_FAKE_UINPUT.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define _GNU_SOURCE	/* SCHED_BATCH, dprintf */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <netinet/in.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "x7-remote.h"
#include "inject.h"

/* ------------------------------------------------------------- tuning */
#define TILE		64		/* the dirty tiles are 64x64 */
#define MAX_IN_MSG	65536		/* longest client message (bytes) */
#define MAX_OUT_BUF	(8 << 20)	/* drop a client that reads slower */
#define MAX_TILES_TICK	64		/* a burst sends at most this many */
#define TICK_BYTES	(256 << 10)	/* ... and at most this many bytes */
#define MAX_FLIP_TRY	5		/* x7shot's pan-flip retry count */
#define MAX_FPS		30
#define DEF_FPS		10
#define GATE_RECHECK	30		/* seconds between gate re-reads */
#define HELLO_GRACE	30		/* s for the first message, then drop */
#define LAUNCH_WAIT	30		/* s for x7-launch and /run/x7-emu.info */
#define SCREEN_W	640		/* the panel, every mode */
#define SCREEN_H	480
#define MAX_ROWS	1024		/* sanity: the page read, in rows */
#define MAX_STRIDE	16384		/* sanity: the page read, in bytes */
#define STAT_WIN	10		/* the frame-stats window, in seconds */

/* --------------------------------------------------------------- paths */
struct paths {
	const char *fb_sys;	/* the fb0 sysfs directory */
	const char *fb_dev;	/* the page itself */
	const char *scale_attr;	/* the hardware scaler's attribute */
	const char *devopts;	/* the developer options (the gate) */
	const char *security;	/* the security file (child mode) */
	const char *state;	/* off / listening / connected */
	const char *bench_lock;	/* x7-bench's lock: the pause */
	const char *battery;	/* percent=, charging=, charger= */
	const char *emu_info;	/* exists while a game runs */
	const char *emu_log;	/* LOG's source, when it exists */
	const char *launch;	/* x7-launch, for LAUNCH */
	const char *roms;	/* /share/roms, LAUNCH's root */
};
static struct paths P = {
	"/sys/class/graphics/fb0",
	"/dev/fb0",
	"/sys/bus/platform/devices/1883a000.framebuffer/scale",
	"/boot/x7game/devopts",
	"/boot/x7game/security",
	"/run/x7-remote.state",
	"/run/x7-bench.lock",
	"/run/x7-battery.state",
	"/run/x7-emu.info",
	"/run/x7-emu.log",
	"/usr/bin/x7-launch",
	"/share/roms",
};
static char test_bind[64];		/* X7R_TEST_BIND: "ip:port" */
static int test_lifetime;		/* X7R_TEST_LIFETIME, seconds */

static void paths_from_env(void)
{
	const char *s;
	static char fbdev[512];

	if ((s = getenv("X7R_FAKE_FB")) != NULL && *s) {
		/* one directory stands in for the sysfs files and the
		 * page (the page is the file named fb0 in it, the scale
		 * attribute the file named scale) */
		size_t n = strlen(s);
		P.fb_sys = s;
		P.scale_attr = NULL;
		if (n < sizeof(fbdev) - 5) {
			memcpy(fbdev, s, n);
			memcpy(fbdev + n, "/fb0", 5);
			P.fb_dev = fbdev;
		}
	}
	if ((s = getenv("X7R_STATE")) != NULL && *s) P.state = s;
	if ((s = getenv("X7R_BENCH_LOCK")) != NULL && *s) P.bench_lock = s;
	if ((s = getenv("X7R_DEVOPS")) != NULL && *s) P.devopts = s;
	if ((s = getenv("X7R_SECURITY")) != NULL && *s) P.security = s;
	if ((s = getenv("X7R_BATTERY")) != NULL && *s) P.battery = s;
	if ((s = getenv("X7R_EMU_INFO")) != NULL && *s) P.emu_info = s;
	if ((s = getenv("X7R_EMU_LOG")) != NULL && *s) P.emu_log = s;
	if ((s = getenv("X7R_LAUNCH")) != NULL && *s) P.launch = s;
	if ((s = getenv("X7R_ROMS")) != NULL && *s) P.roms = s;
	if ((s = getenv("X7R_TEST_BIND")) != NULL && *s) {
		size_t n = strlen(s);
		if (n < sizeof(test_bind)) {
			memcpy(test_bind, s, n + 1);
			/* a test listener sits on the loopback, so the
			 * PC's address check cannot apply there */
		}
	}
	if ((s = getenv("X7R_TEST_LIFETIME")) != NULL && *s)
		test_lifetime = atoi(s);
}

/* --------------------------------------------------------------- misc */
static void logx(const char *what)
{
	fprintf(stderr, "x7-remoted: %s\n", what);
}

static long now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* one integer from a small sysfs or state file ("640,960" and "57\n"
 * alike: the first number is the one); -1 when there is none */
static long read_num(const char *path)
{
	char buf[64];
	int fd;
	ssize_t r;
	long v;
	char *e;

	fd = open(path, O_RDONLY);
	if (fd < 0)
		return -1;
	r = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (r <= 0)
		return -1;
	buf[r] = 0;
	v = strtol(buf, &e, 10);
	if (e == buf)
		return -1;
	return v;
}

/* a/b in one buffer, for the sysfs paths and the lock's pid file */
static const char *pjoin(char *buf, size_t cap, const char *a, const char *b)
{
	if (snprintf(buf, cap, "%s/%s", a, b) >= (int)cap)
		return NULL;
	return buf;
}

/* ----------------------------------------------------------- the gate */
/* The same switch as the shell, fail closed twice (REMOTE-PLAN.md 4):
 * a devopts check that fails for any reason is off, and any child=
 * other than empty or 0 - in an unreadable, unparsable or symlinked
 * security file too - is child mode. */

/* usb_shell=on in the devopts file, else off: the last line wins, key
 * and value are trimmed, \r is stripped (a file written on a PC). */
static int devopts_on(void)
{
	char *buf;
	int fd, on = 0;
	off_t sz;
	ssize_t r;
	char *line;

	fd = open(P.devopts, O_RDONLY);
	if (fd < 0)
		return 0;
	sz = lseek(fd, 0, SEEK_END);
	if (sz < 0 || sz > 65536 || lseek(fd, 0, SEEK_SET) != 0) {
		close(fd);
		return 0;
	}
	buf = malloc((size_t)sz + 1);
	if (!buf) {
		close(fd);
		return 0;	/* fail closed */
	}
	r = read(fd, buf, (size_t)sz);
	close(fd);
	if (r < 0) {
		free(buf);
		return 0;
	}
	buf[r] = 0;
	for (line = buf; line && *line; ) {
		char *e = strchr(line, '\n');
		char *k, *v;
		if (e)
			*e = 0;
		v = line + strlen(line);
		if (v > line && v[-1] == '\r')
			*--v = 0;
		k = line;
		while (*k == ' ' || *k == '\t')
			k++;
		v = k + strlen(k);
		while (v > k && (v[-1] == ' ' || v[-1] == '\t'))
			*--v = 0;
		v = strchr(k, '=');
		if (v) {
			char *val = v + 1;
			*v = 0;
			v = val + strlen(val);
			while (v > val && (v[-1] == ' ' || v[-1] == '\t'))
				*--v = 0;
			while (*val == ' ' || *val == '\t')
				val++;
			if (strcmp(k, "usb_shell") == 0)
				on = strcmp(val, "on") == 0;
		}
		line = e ? e + 1 : NULL;
	}
	free(buf);
	return on;
}

/* x7-usb-shell's child_mode(), in C (REMOTE-PLAN.md 4): any child=
 * other than empty or 0 is child mode; a file that exists but is not a
 * plain readable regular file (a directory, a symlink, a security.tmp a
 * crash left in its place), or that cannot be read, counts as child
 * mode.  Neither file: no security yet, so not child mode. */
static int child_mode(void)
{
	char buf[4096], val[2048];
	const char *s = P.security;
	struct stat st;
	int fd, vlen = 0;
	size_t got = 0;
	char *line;

	if (stat(s, &st) != 0 && lstat(s, &st) != 0) {
		/* the leftover of an interrupted write is read the same
		 * way, as sec_init does */
		size_t n = strlen(s);
		if (n + 5 > sizeof(buf))
			return 1;	/* fail closed */
		memcpy(buf, s, n);
		memcpy(buf + n, ".tmp", 5);
		s = buf;
		if (stat(s, &st) != 0 && lstat(s, &st) != 0)
			return 0;	/* neither file */
	}
	/* a plain readable regular file and nothing else */
	if (lstat(s, &st) != 0 || !S_ISREG(st.st_mode))
		return 1;
	fd = open(s, O_RDONLY);
	if (fd < 0)
		return 1;
	for (;;) {
		ssize_t r = read(fd, buf + got, sizeof(buf) - 1 - got);
		if (r < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			return 1;	/* unreadable: fail closed */
		}
		if (r == 0)
			break;
		got += (size_t)r;
		if (got >= sizeof(buf) - 1)
			break;
	}
	close(fd);
	buf[got] = 0;
	val[0] = 0;
	for (line = buf; line; ) {
		char *e = strchr(line, '\n');
		char *k;
		size_t n;
		if (e)
			*e = 0;
		n = strlen(line);
		if (n && line[n - 1] == '\r')
			line[n - 1] = 0;
		k = line;
		while (*k == ' ' || *k == '\t')
			k++;
		if (strncmp(k, "child=", 6) == 0) {
			/* the last child= line wins, its value verbatim
			 * to the end of the line */
			vlen = (int)strlen(k + 6);
			if (vlen >= (int)sizeof(val))
				vlen = (int)sizeof(val) - 1;
			memcpy(val, k + 6, (size_t)vlen);
			val[vlen] = 0;
		}
		line = e ? e + 1 : NULL;
	}
	/* empty or exactly 0: not child mode; anything else ("1", "7",
	 * "0 ", garbage) is */
	return !(val[0] == 0 || (val[0] == '0' && val[1] == 0));
}

static int gate_open(void)
{
	return devopts_on() && !child_mode();
}

/* the client must come from the PC's own address on the cable (the rule
 * PERF-HARNESS 3 already sets for x7-bench) */
static int peer_ok(const char *ip)
{
	return strcmp(ip, X7R_PEER_ADDR) == 0;
}

/* -------------------------------------------------- the bench pause */
/* A benchmark holds /run/x7-bench.lock (a folder with its pid, the same
 * lock PERF-HARNESS 5 uses): nothing of the stream runs while it does.
 * A lock whose owner has died is not held any more - x7-bench itself
 * takes such a lock over - and a folder with no readable pid is assumed
 * held (it may be mid-takeover). */
static int bench_paused(void)
{
	char buf[32];
	struct stat st;
	int fd;
	ssize_t r;
	long pid;

	if (stat(P.bench_lock, &st) != 0 || !S_ISDIR(st.st_mode))
		return 0;
	{
		char pbuf[512];
		if (!pjoin(pbuf, sizeof(pbuf), P.bench_lock, "pid"))
			return 1;
		fd = open(pbuf, O_RDONLY);
	}
	if (fd < 0)
		return 1;
	r = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (r <= 0)
		return 1;
	buf[r] = 0;
	pid = strtol(buf, NULL, 10);
	if (pid <= 0)
		return 1;
	if (kill((pid_t)pid, 0) == 0 || errno == EPERM)
		return 1;	/* its owner lives: it holds the lock */
	return 0;
}

/* ----------------------------------------------------- the framebuffer */
/* x7shot's logic in C: stride, bpp and the visible page from the fb0
 * sysfs files, the page read again when it flipped under the read, and
 * the scale attribute naming the window a scaled game uses, so only
 * those rows are read and the tiles are of the frame, not of the
 * letterboxed screen. */

static uint8_t *pagebuf;		/* the read's rows, as the fb has them */
static size_t pagebuf_cap;
static uint16_t *frame, *lastsent;	/* RGB565, native order, w*h each */
static int fw, fh;			/* the frame's size in pixels */
static uint8_t dirty[10];		/* the tile grid, at most 10x8 */
static int gw, gh, n_dirty;
static uint32_t pagehash, lasthash;	/* the idle skip: one hash a tick */
static int lasthash_valid;
static uint32_t stat_retries;		/* flip retries, all frames */
static int last_flip_retries;		/* the read the last frame came from */
static int g_scaled;			/* the capture's scale window, for SHOT */
static int g_scale[6];			/* sw sh ow oh ox oy */

static void fb_reset_buffers(void)
{
	free(pagebuf); pagebuf = NULL; pagebuf_cap = 0;
	free(frame); frame = NULL;
	free(lastsent); lastsent = NULL;
	fw = fh = gw = gh = n_dirty = 0;
	lasthash_valid = 0;
}

static uint32_t fnv1a(const uint8_t *p, size_t n)
{
	uint32_t h = 2166136261u;
	size_t i;
	for (i = 0; i < n; i++) {
		h ^= p[i];
		h *= 16777619u;
	}
	return h;
}

/* the scale attribute: "src_w src_h out_w out_h out_x out_y [sharp]" or
 * the older driver's two numbers (the whole screen).  0 = parsed, -1 =
 * absent or unreadable (the frame is then the whole screen: a bad
 * attribute must not stop the stream, only x7shot's one shot). */
static int fb_scale(int v[6])
{
	char buf[128], pbuf[512];
	int fd, n = 0;
	long x[6] = { 0, 0, 0, 0, 0, 0 };
	char *p;

	if (P.scale_attr)
		snprintf(pbuf, sizeof(pbuf), "%s", P.scale_attr);
	else if (!pjoin(pbuf, sizeof(pbuf), P.fb_sys, "scale"))
		return -1;
	fd = open(pbuf, O_RDONLY);
	if (fd < 0)
		return -1;
	{
		ssize_t r = read(fd, buf, sizeof(buf) - 1);
		close(fd);
		if (r <= 0)
			return -1;
		buf[r] = 0;
	}
	for (p = buf; n < 6; ) {
		char *e;
		while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
			p++;
		if (!*p)
			break;
		x[n] = strtol(p, &e, 10);
		if (e == p)
			return -1;	/* not a number: unreadable */
		n++;
		p = e;
	}
	if (n == 2) {
		/* an older driver: the whole screen, unstretched */
		v[0] = x[0] > 0 && x[0] <= SCREEN_W ? (int)x[0] : SCREEN_W;
		v[1] = x[1] > 0 && x[1] <= SCREEN_H ? (int)x[1] : SCREEN_H;
		v[2] = SCREEN_W;
		v[3] = SCREEN_H;
		v[4] = v[5] = 0;
		return 0;
	}
	if (n != 6)
		return -1;
	/* the frame is the top-left sw x sh of the page; a window that
	 * does not fit the panel is nonsense, the attribute is bad */
	if (x[0] <= 0 || x[0] > SCREEN_W || x[1] <= 0 || x[1] > SCREEN_H ||
	    x[2] <= 0 || x[3] <= 0 || x[4] < 0 || x[5] < 0 ||
	    x[2] + x[4] > SCREEN_W || x[3] + x[5] > SCREEN_H)
		return -1;
	v[0] = (int)x[0]; v[1] = (int)x[1]; v[2] = (int)x[2];
	v[3] = (int)x[3]; v[4] = (int)x[4]; v[5] = (int)x[5];
	return 0;
}

/* the visible page's y from the pan file ("x,y", in rows) */
static int fb_pan_y(long *y)
{
	char buf[64], pbuf[512];
	int fd;
	ssize_t r;
	char *p, *e;
	long v;

	if (!pjoin(pbuf, sizeof(pbuf), P.fb_sys, "pan"))
		return -1;
	fd = open(pbuf, O_RDONLY);
	if (fd < 0)
		return -1;
	r = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (r <= 0)
		return -1;
	buf[r] = 0;
	/* "x,y": what follows the comma is the page; a bare number is
	 * the whole value, as dd's skip takes it */
	p = strchr(buf, ',');
	p = p ? p + 1 : buf;
	v = strtol(p, &e, 10);
	if (e == p || v < 0)
		return -1;
	*y = v;
	return 0;
}

/* one capture: the visible page with the flip retry, converted to the
 * RGB565 frame.  0 ok, -1 the screen is not there yet.  *retries gets
 * how often the page flipped under the read. */
static int capture_frame(int *retries)
{
	long bpp, stride;
	int v[6], scaled = 0, rr = 0, attempt;
	long page_w, rows, pan_y, want, got = 0;
	char pbuf[512];
	int fd;

	if (!pjoin(pbuf, sizeof(pbuf), P.fb_sys, "bits_per_pixel"))
		return -1;
	bpp = read_num(pbuf);
	if (!pjoin(pbuf, sizeof(pbuf), P.fb_sys, "stride"))
		return -1;
	stride = read_num(pbuf);
	*retries = 0;
	if (bpp != 16 && bpp != 32)
		return -1;		/* only the two known packings */
	if (stride < bpp / 8 || stride > MAX_STRIDE || stride % (bpp / 8) != 0)
		return -1;
	page_w = stride * 8 / bpp;
	if (fb_scale(v) == 0)
		scaled = 1;
	rows = scaled ? v[1] : SCREEN_H;
	if (rows < 1 || rows > MAX_ROWS)
		return -1;
	if (fb_pan_y(&pan_y) != 0)
		return -1;
	want = stride * rows;
	if (want > (long)(8 << 20))
		return -1;		/* absurd geometry: refuse */

	fd = open(P.fb_dev, O_RDONLY);
	if (fd < 0)
		return -1;
	for (attempt = 0; attempt < MAX_FLIP_TRY; attempt++) {
		long pan1 = pan_y;
		ssize_t r;

		if (!pagebuf || pagebuf_cap < (size_t)want) {
			uint8_t *nb = realloc(pagebuf, (size_t)want);
			if (!nb) {
				close(fd);
				return -1;
			}
			pagebuf = nb;
			pagebuf_cap = (size_t)want;
		}
		if (pan1 > (long)1 << 20)
			break;		/* absurd pan: nothing sane to read */
		r = pread(fd, pagebuf, (size_t)want, stride * pan1);
		/* X7RTEST-PAGE-READ */
		if (r < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			return -1;
		}
		got = (long)r;
		if (fb_pan_y(&pan_y) != 0) {
			close(fd);
			return -1;
		}
		if (pan_y == pan1)
			break;		/* the page stayed put */
		rr++;			/* the retry reads the new page */
	}
	close(fd);
	if (got <= 0)
		return -1;		/* the screen is not up to this yet */
	if (got < want) {
		/* a short read (the fb grew since the geometry was
		 * read): pad the tail black rather than fail a running
		 * stream; the next capture gets the whole page */
		memset(pagebuf + got, 0, (size_t)(want - got));
	}
	*retries = rr;
	stat_retries += (uint32_t)rr;
	last_flip_retries = rr;

	{
		int nw = scaled ? v[0] : (int)(page_w < SCREEN_W ? page_w : SCREEN_W);
		int nh = (int)rows;
		if (nw < 1 || nh < 1 || nw > SCREEN_W || nh > SCREEN_H) {
			fb_reset_buffers();
			return -1;
		}
		if (nw != fw || nh != fh || !frame || !lastsent) {
			uint16_t *nf = realloc(frame, (size_t)nw * nh * 2);
			uint16_t *nl = realloc(lastsent, (size_t)nw * nh * 2);
			if (!nf || !nl) {
				free(nf);
				free(nl);
				fb_reset_buffers();
				return -1;
			}
			frame = nf;
			lastsent = nl;
			fw = nw;
			fh = nh;
			gw = (fw + TILE - 1) / TILE;
			gh = (fh + TILE - 1) / TILE;
			if (gw * gh > (int)sizeof(dirty) * 8) {
				/* cannot happen with the clamps above */
				fb_reset_buffers();
				return -1;
			}
			/* a new size: the PC's copy means nothing now,
			 * every tile differs from the old one */
			memset(lastsent, 0xff, (size_t)nw * nh * 2);
			memset(dirty, 0, sizeof(dirty));
			n_dirty = 0;
			lasthash_valid = 0;
		}
	}
	{
		int y, x;
		if (page_w < fw)
			return -1;	/* narrower than the frame: refuse */
		for (y = 0; y < fh; y++) {
			const uint8_t *row = pagebuf + (size_t)y * stride;
			uint16_t *out = frame + (size_t)y * fw;
			if (bpp == 16) {
				for (x = 0; x < fw; x++)
					out[x] = (uint16_t)(row[2 * x] |
							    (row[2 * x + 1] << 8));
			} else {
				/* 32 bits: B, G, R, X, as fb.c writes it */
				for (x = 0; x < fw; x++) {
					unsigned b = row[4 * x];
					unsigned g = row[4 * x + 1];
					unsigned r = row[4 * x + 2];
					out[x] = (uint16_t)(((r >> 3) << 11) |
							    ((g >> 2) << 5) |
							    (b >> 3));
				}
			}
		}
	}
	pagehash = fnv1a(pagebuf, (size_t)want);
	g_scaled = scaled;
	memcpy(g_scale, v, sizeof(g_scale));
	return 0;
}

/* ------------------------------------------------- tiles, RLE, blocks */
/* One tile's run stream (codec 1): pairs of u16s, count then pixel,
 * little-endian on the wire (the byte order the PC's decoder tries
 * first, and the fb's own order).  The scratch holds the worst case, 4
 * bytes a pixel (a tile of noise RLEs larger than it is raw; real
 * content does not, and the budget accounts for it). */
static uint8_t rle_scratch[TILE * TILE * 4];

/* the tile at (tx, ty) as runs; 0 = impossible (cannot happen) */
static size_t rle_tile(int tx, int ty)
{
	int tw = fw - tx * TILE < TILE ? fw - tx * TILE : TILE;
	int th = fh - ty * TILE < TILE ? fh - ty * TILE : TILE;
	size_t n = 0;
	uint16_t prev = 0;
	int run = 0;
	int y, x;

	for (y = 0; y < th; y++) {
		const uint16_t *row = frame + (size_t)(ty * TILE + y) * fw +
				      tx * TILE;
		for (x = 0; x < tw; x++) {
			uint16_t c = row[x];
			if (run > 0 && c == prev && run < 65535) {
				run++;
				continue;
			}
			if (run > 0) {
				rle_scratch[n++] = (uint8_t)run;
				rle_scratch[n++] = (uint8_t)(run >> 8);
				rle_scratch[n++] = (uint8_t)prev;
				rle_scratch[n++] = (uint8_t)(prev >> 8);
			}
			prev = c;
			run = 1;
		}
	}
	if (run > 0) {
		rle_scratch[n++] = (uint8_t)run;
		rle_scratch[n++] = (uint8_t)(run >> 8);
		rle_scratch[n++] = (uint8_t)prev;
		rle_scratch[n++] = (uint8_t)(prev >> 8);
	}
	return n;
}

/* is the tile at (tx, ty) different from the last sent frame? */
static int tile_differs(int tx, int ty)
{
	int tw = fw - tx * TILE < TILE ? fw - tx * TILE : TILE;
	int th = fh - ty * TILE < TILE ? fh - ty * TILE : TILE;
	int y;

	for (y = 0; y < th; y++) {
		const uint16_t *a = frame + (size_t)(ty * TILE + y) * fw +
				    tx * TILE;
		const uint16_t *b = lastsent + (size_t)(ty * TILE + y) * fw +
				    tx * TILE;
		if (memcmp(a, b, (size_t)tw * 2) != 0)
			return 1;
	}
	return 0;
}

static void compute_dirty(void)
{
	int tx, ty;

	n_dirty = 0;
	memset(dirty, 0, sizeof(dirty));
	for (ty = 0; ty < gh; ty++)
		for (tx = 0; tx < gw; tx++)
			if (tile_differs(tx, ty)) {
				dirty[(ty * gw + tx) / 8] |=
					(uint8_t)(1u << ((ty * gw + tx) % 8));
				n_dirty++;
			}
}

/* a sent tile becomes the PC's (and the delta's) new baseline */
static void tile_mark_sent(int tx, int ty)
{
	int tw = fw - tx * TILE < TILE ? fw - tx * TILE : TILE;
	int th = fh - ty * TILE < TILE ? fh - ty * TILE : TILE;
	int idx = ty * gw + tx;
	int y;

	dirty[idx / 8] &= (uint8_t)~(1u << (idx % 8));
	for (y = 0; y < th; y++)
		memcpy(lastsent + (size_t)(ty * TILE + y) * fw + tx * TILE,
		       frame + (size_t)(ty * TILE + y) * fw + tx * TILE,
		       (size_t)tw * 2);
}

/* ------------------------------------------------- the client connection */
static int lfd = -1;		/* the listener (the gate is on) */
static int cfd = -1;		/* the one client */
static char caddr[64];		/* its address, for the state file */
static uint8_t *inbuf;
static size_t in_len, in_cap;
static uint8_t *outbuf;
static size_t out_len, out_pos, out_cap;
static long connect_ms;		/* for the first-message grace */
static int got_msg;		/* the client has said something */

static uint32_t frame_id = 1;	/* increments on every block */

/* the frame-stats window */
static int sec_changed[STAT_WIN];	/* ticks with a change, per second */
static long sec_tiles[STAT_WIN];	/* changed tiles, per second */
static uint32_t stat_blocks[STAT_WIN];	/* blocks sent, per second */
static int sec_pos;
static long sec_start = -1;
static long last_change_ms = -1;	/* the last tick with a change */
static long dirty_since;		/* tiles changed since the last SHOT
					 * or FRAME_STATS reply - the PC's
					 * wait_change reads it */
static int resync;			/* the stream restarted: send all */
static uint64_t stat_bytes;		/* frame bytes sent */
static int paused;			/* under x7-bench right now */
static int stream_on, stream_fps = DEF_FPS;

static void stats_roll(long now)
{
	long sec = now / 1000;
	long step;
	int i;

	if (sec_start < 0) {
		sec_start = sec;
		return;
	}
	step = sec - sec_start;
	if (step <= 0)
		return;
	if (step >= STAT_WIN) {
		memset(sec_changed, 0, sizeof(sec_changed));
		memset(sec_tiles, 0, sizeof(sec_tiles));
		memset(stat_blocks, 0, sizeof(stat_blocks));
		sec_pos = 0;
	} else {
		for (i = 0; i < (int)step; i++) {
			sec_pos = (sec_pos + 1) % STAT_WIN;
			sec_changed[sec_pos] = 0;
			sec_tiles[sec_pos] = 0;
			stat_blocks[sec_pos] = 0;
		}
	}
	sec_start = sec;
}

static void out_reset(void)
{
	out_len = out_pos = 0;
}

static int out_grow(size_t need)
{
	size_t want = out_cap ? out_cap : 4096;
	uint8_t *nb;

	if (out_len + need <= out_cap)
		return 1;
	while (want < out_len + need)
		want *= 2;
	if (want > MAX_OUT_BUF)
		return 0;
	nb = realloc(outbuf, want);
	if (!nb)
		return 0;
	outbuf = nb;
	out_cap = want;
	return 1;
}

/* everything or nothing: the queue must never hold half a message */
static int out_send(const void *a, size_t an, const void *b, size_t bn,
		    const void *c, size_t cn)
{
	uint8_t len[4];
	size_t total = an + bn + cn + 4;

	if (!out_grow(total))
		return -1;
	len[0] = (uint8_t)((an + bn + cn) >> 24);
	len[1] = (uint8_t)((an + bn + cn) >> 16);
	len[2] = (uint8_t)((an + bn + cn) >> 8);
	len[3] = (uint8_t)(an + bn + cn);
	memcpy(outbuf + out_len, len, 4);
	out_len += 4;
	if (an) {
		memcpy(outbuf + out_len, a, an);
		out_len += an;
	}
	if (bn) {
		memcpy(outbuf + out_len, b, bn);
		out_len += bn;
	}
	if (cn) {
		memcpy(outbuf + out_len, c, cn);
		out_len += cn;
	}
	return 0;
}

static void send_msg(const void *payload, size_t n)
{
	(void)out_send(payload, n, NULL, 0, NULL, 0);
}

/* replies are small; LOG has its own builder */
static void send_json(const char *json)
{
	uint8_t msg[1700];
	size_t n = strlen(json);

	if (n + 1 > sizeof(msg))
		return;
	msg[0] = (uint8_t)'J';
	memcpy(msg + 1, json, n);
	send_msg(msg, n + 1);
}

/* flush what is queued; 0 = the client is gone or too slow */
static int out_flush(void)
{
	while (out_pos < out_len) {
		ssize_t w = write(cfd, outbuf + out_pos, out_len - out_pos);
		if (w < 0) {
			if (errno == EINTR)
				continue;
			if (errno == EAGAIN || errno == EWOULDBLOCK)
				return 1;	/* drained as far as it goes */
			return 0;
		}
		out_pos += (size_t)w;
	}
	out_reset();
	return 1;
}

/* --------------------------------------------------------- state file */
static void state_write(const char *text)
{
	char tmp[512];
	int fd;
	size_t n = strlen(text);

	if (snprintf(tmp, sizeof(tmp), "%s.tmp", P.state) >= (int)sizeof(tmp))
		return;
	fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return;
	if (write(fd, text, n) == (ssize_t)n) {
		/* the newline keeps "cat" usable by hand; a failed one
		 * costs nothing but a bare state word */
		if (write(fd, "\n", 1) != 1)
			logx("the state file's newline did not go out");
	}
	close(fd);
	rename(tmp, P.state);
}

/* ------------------------------------------------------- the injection */
/* inject.c owns /dev/uinput and the test stand-in; the daemon only says
 * which pad holds which button, and lets go of everything when the
 * connection ends (the fail-closed rule, REMOTE-PLAN.md 3).  The pad's
 * button names are the wire's (REMOTE-PLAN.md 6); the D-pad moves the
 * hat as x7-padd would, FN is BTN_MODE, and nothing carries VOL or
 * POWER, so volume, brightness and power-off stay x7-hwmon's. */
static const char *const BTNS[] = {
	"up", "down", "left", "right",
	"a", "b", "x", "y",
	"l1", "r1", "l2", "r2",
	"start", "select", "fn",
};

static int btn_find(const char *name)
{
	unsigned i;
	for (i = 0; i < sizeof(BTNS) / sizeof(BTNS[0]); i++)
		if (strcmp(BTNS[i], name) == 0)
			return (int)i;
	return -1;
}

static void drop_client(void)
{
	if (cfd >= 0) {
		close(cfd);
		cfd = -1;
	}
	in_len = 0;
	got_msg = 0;
	/* a client's STREAM setting is its own; the next one starts
	 * quiet, and a fresh stream resyncs anyway */
	stream_on = 0;
	resync = 0;
	out_reset();
	/* the injection follows the connection, and fails closed first:
	 * every held button up before the pad goes away */
	inject_release_all();
	inject_close();
	state_write(lfd >= 0 ? "listening" : "off");
}

/* the frame block for the dirty set (all: a SHOT), within the tick's
 * budget; what does not fit stays dirty for the next tick.  `fid` is
 * this block's frame id (the caller has promised it in JSON already);
 * frame_id advances past it only when the block actually went out.
 * Returns the block's id, or -1 when nothing was sent. */
static long send_frame_block(int all, size_t budget, uint32_t fid)
{
	uint8_t hdr[16];
	size_t payload = 0, pl_cap;
	int ntiles = 0, tx, ty;
	uint8_t *pl;

	if (cfd < 0 || fw <= 0)
		return -1;
	pl_cap = (size_t)gw * gh * sizeof(rle_scratch) + 64;
	pl = malloc(pl_cap);
	if (!pl)
		return -1;
	for (ty = 0; ty < gh; ty++) {
		for (tx = 0; tx < gw; tx++) {
			size_t rn;
			int idx = ty * gw + tx;
			if (!all && !(dirty[idx / 8] & (1u << (idx % 8))))
				continue;
			rn = rle_tile(tx, ty);
			if (rn == 0)
				continue;
			if (!all && (ntiles >= MAX_TILES_TICK ||
				     payload + rn + 10 > budget))
				goto build;	/* the rest waits */
			if (payload + rn + 10 > pl_cap)
				goto build;
			pl[payload++] = (uint8_t)((tx * TILE) >> 8);
			pl[payload++] = (uint8_t)(tx * TILE);
			pl[payload++] = (uint8_t)((ty * TILE) >> 8);
			pl[payload++] = (uint8_t)(ty * TILE);
			{
				int tw = fw - tx * TILE < TILE ?
					 fw - tx * TILE : TILE;
				int th = fh - ty * TILE < TILE ?
					 fh - ty * TILE : TILE;
				pl[payload++] = (uint8_t)(tw >> 8);
				pl[payload++] = (uint8_t)tw;
				pl[payload++] = (uint8_t)(th >> 8);
				pl[payload++] = (uint8_t)th;
			}
			pl[payload++] = (uint8_t)(rn >> 8);
			pl[payload++] = (uint8_t)rn;
			memcpy(pl + payload, rle_scratch, rn);
			payload += rn;
			tile_mark_sent(tx, ty);
			ntiles++;
		}
	}
build:
	if (ntiles > 0) {
		uint8_t tag = (uint8_t)'F';
		memset(hdr, 0, sizeof(hdr));
		hdr[0] = (uint8_t)(fid >> 24);
		hdr[1] = (uint8_t)(fid >> 16);
		hdr[2] = (uint8_t)(fid >> 8);
		hdr[3] = (uint8_t)fid;
		hdr[4] = (uint8_t)(fw >> 8);
		hdr[5] = (uint8_t)fw;
		hdr[6] = (uint8_t)(fh >> 8);
		hdr[7] = (uint8_t)fh;
		hdr[8] = X7R_CODEC_RLE;
		hdr[9] = (uint8_t)ntiles;
		hdr[10] = (uint8_t)(payload >> 24);
		hdr[11] = (uint8_t)(payload >> 16);
		hdr[12] = (uint8_t)(payload >> 8);
		hdr[13] = (uint8_t)payload;
		/* hdr[14..15]: pad, so the fields sit exactly as
		 * REMOTE-PLAN.md 2 lists them and the tiles start at a
		 * 16-byte offset either reader agrees on */
		if (out_send(&tag, 1, hdr, sizeof(hdr), pl, payload) == 0) {
			frame_id = fid + 1;
			stat_bytes += 1 + sizeof(hdr) + payload;
			stats_roll(now_ms());
			stat_blocks[sec_pos]++;
			free(pl);
			return (long)fid;
		}
		drop_client();	/* it cannot keep up */
	}
	free(pl);
	return -1;
}

/* ---------------------------------------------------------- JSON (in) */
/* Just enough for the control commands: a flat object of strings and
 * numbers.  Anything it cannot parse comes back as no value. */

static const char *jfind(const char *s, size_t n, const char *key,
			 size_t *vlen, int *quoted)
{
	size_t kn = strlen(key);
	size_t i = 0;

	while (i < n) {
		size_t vs, ve;
		if (s[i] != '"') {
			i++;
			continue;
		}
		/* a string: the key, or somebody's value */
		vs = i + 1;
		ve = vs;
		while (ve < n && s[ve] != '"') {
			if (s[ve] == '\\' && ve + 1 < n)
				ve++;
			ve++;
		}
		if (ve >= n)
			return NULL;
		if (ve - vs == kn && memcmp(s + vs, key, kn) == 0) {
			size_t j = ve + 1;
			while (j < n && (s[j] == ' ' || s[j] == '\t' ||
					 s[j] == '\n' || s[j] == '\r'))
				j++;
			if (j >= n || s[j] != ':')
				return NULL;
			j++;
			while (j < n && (s[j] == ' ' || s[j] == '\t' ||
					 s[j] == '\n' || s[j] == '\r'))
				j++;
			if (j >= n)
				return NULL;
			if (s[j] == '"') {
				size_t a = j + 1, b = a;
				while (b < n && s[b] != '"') {
					if (s[b] == '\\' && b + 1 < n)
						b++;
					b++;
				}
				if (b >= n)
					return NULL;
				*quoted = 1;
				*vlen = b - a;
				return s + a;
			}
			*quoted = 0;
			*vlen = 0;
			while (j + *vlen < n && s[j + *vlen] != ',' &&
			       s[j + *vlen] != '}' && s[j + *vlen] != ']')
				*vlen += 1;
			while (*vlen && (s[j + *vlen - 1] == ' ' ||
					 s[j + *vlen - 1] == '\t'))
				*vlen -= 1;
			return s + j;
		}
		i = ve + 1;
	}
	return NULL;
}

/* a string value, unescaped, into dst; -1 when the key is not a string */
static int jstr(const char *s, size_t n, const char *key, char *dst,
		size_t cap)
{
	size_t vl, i, o = 0;
	int q;
	const char *v = jfind(s, n, key, &vl, &q);

	if (!v || !q)
		return -1;
	for (i = 0; i < vl && o + 4 < cap; i++) {
		char c = v[i];
		if (c != '\\') {
			dst[o++] = c;
			continue;
		}
		if (++i >= vl)
			return -1;
		switch (v[i]) {
		case '"': dst[o++] = '"'; break;
		case '\\': dst[o++] = '\\'; break;
		case '/': dst[o++] = '/'; break;
		case 'b': dst[o++] = '\b'; break;
		case 'f': dst[o++] = '\f'; break;
		case 'n': dst[o++] = '\n'; break;
		case 'r': dst[o++] = '\r'; break;
		case 't': dst[o++] = '\t'; break;
		case 'u': {
			unsigned cp = 0;
			int k;
			if (i + 4 >= vl)
				return -1;
			for (k = 1; k <= 4; k++) {
				char h = v[i + k];
				unsigned d;
				if (h >= '0' && h <= '9')
					d = (unsigned)(h - '0');
				else if (h >= 'a' && h <= 'f')
					d = (unsigned)(h - 'a' + 10);
				else if (h >= 'A' && h <= 'F')
					d = (unsigned)(h - 'A' + 10);
				else
					return -1;
				cp = cp * 16 + d;
			}
			i += 4;
			if (cp < 0x80) {
				dst[o++] = (char)cp;
			} else if (cp < 0x800) {
				dst[o++] = (char)(0xc0 | (cp >> 6));
				dst[o++] = (char)(0x80 | (cp & 0x3f));
			} else {
				dst[o++] = (char)(0xe0 | (cp >> 12));
				dst[o++] = (char)(0x80 | ((cp >> 6) & 0x3f));
				dst[o++] = (char)(0x80 | (cp & 0x3f));
			}
			break;
		}
		default:
			return -1;
		}
	}
	dst[o] = 0;
	return (int)o;
}

static long jnum(const char *s, size_t n, const char *key, long def)
{
	size_t vl;
	int q;
	const char *v = jfind(s, n, key, &vl, &q);
	char buf[32];

	if (!v || q || vl == 0 || vl >= sizeof(buf))
		return def;
	memcpy(buf, v, vl);
	buf[vl] = 0;
	return strtol(buf, NULL, 10);
}

static int jbool(const char *s, size_t n, const char *key, int def)
{
	size_t vl;
	int q;
	const char *v = jfind(s, n, key, &vl, &q);

	if (!v)
		return def;
	if (q)
		return vl == 4 && memcmp(v, "true", 4) == 0;
	/* a bare number, or a bare true/false */
	return (vl == 4 && memcmp(v, "true", 4) == 0) || (vl >= 1 && v[0] == '1');
}

/* a string made safe inside JSON quotes (x7-bench's jesc, in C) */
static void jesc(char *dst, size_t cap, const char *src)
{
	size_t o = 0;

	for (; *src && o + 7 < cap; src++) {
		unsigned char c = (unsigned char)*src;
		if (c == '"' || c == '\\') {
			dst[o++] = '\\';
			dst[o++] = (char)c;
		} else if (c < 0x20 || c == 0x7f) {
			o += (size_t)snprintf(dst + o, cap - o, "\\u%04x", c);
		} else {
			dst[o++] = (char)c;
		}
	}
	dst[o] = 0;
}

/* ------------------------------------------------------------ commands */
static long reply_id;	/* the request's id, echoed */

/* the child x7-launch was forked for; it becomes the emulator and is
 * reaped whenever it exits (the game quits) */
static pid_t launch_pid = -1;
static char last_launch[512];

static void reply(const char *body)
{
	char msg[1600];

	snprintf(msg, sizeof(msg), "{\"id\":%ld,%s,\"v\":1}", reply_id, body);
	send_json(msg);
}

static void reply_err(const char *what)
{
	char msg[128];

	snprintf(msg, sizeof(msg), "{\"id\":%ld,\"error\":\"%s\",\"v\":1}",
		 reply_id, what);
	send_json(msg);
}

static void cmd_stream(const char *j, size_t n)
{
	char body[96];
	size_t vl;
	int q;

	{
		int was = stream_on;
		stream_on = jbool(j, n, "on", stream_on);
		/* a stream that starts sends everything that differs from
		 * its baseline, so a PC that joined now gets a whole
		 * frame over the next ticks instead of deltas against a
		 * frame it never saw */
		if (stream_on && !was)
			resync = 1;
	}
	if (jfind(j, n, "fps", &vl, &q) && !q)
		stream_fps = (int)jnum(j, n, "fps", stream_fps);
	if (stream_fps < 1)
		stream_fps = 1;
	if (stream_fps > MAX_FPS)
		stream_fps = MAX_FPS;
	snprintf(body, sizeof(body), "\"ok\":true,\"on\":%s",
		 stream_on ? "true" : "false");
	reply(body);
}

/* SHOT {raw}: one frame now, as one full frame block the PC composes;
 * the JSON ahead of it carries what the block cannot: the scale window
 * the frame came from and the read's flip-retry count.  raw has nothing
 * to change on the device - the frame is always the scale window's when
 * the hardware scaler is on. */
static void cmd_shot(void)
{
	int retries = 0;
	char buf[192];
	uint32_t fid = frame_id;
	int n;

	if (cfd < 0)
		return;
	if (capture_frame(&retries) != 0) {
		reply_err("nofb");
		return;
	}
	last_change_ms = now_ms();
	if (g_scaled)
		n = snprintf(buf, sizeof(buf),
			     "{\"id\":%ld,\"ok\":true,\"frame\":%u,"
			     "\"w\":%d,\"h\":%d,\"scale\":[%d,%d,%d,%d,%d,%d],"
			     "\"retries\":%d}",
			     reply_id, (unsigned)fid, fw, fh,
			     g_scale[0], g_scale[1], g_scale[2],
			     g_scale[3], g_scale[4], g_scale[5], retries);
	else
		n = snprintf(buf, sizeof(buf),
			     "{\"id\":%ld,\"ok\":true,\"frame\":%u,"
			     "\"w\":%d,\"h\":%d,\"scale\":\"none\","
			     "\"retries\":%d}",
			     reply_id, (unsigned)fid, fw, fh, retries);
	if (n > 0 && (size_t)n < sizeof(buf))
		send_json(buf);
	/* every tile, no budget; the block carries the promised id */
	if (send_frame_block(1, 0, fid) < 0 && cfd >= 0)
		reply_err("nofb");
	dirty_since = 0;
}

static void cmd_frame_stats(void)
{
	char body[320];
	long now = now_ms();
	unsigned blocks = 0, changed = 0, fps;
	int i;

	stats_roll(now);
	for (i = 0; i < STAT_WIN; i++) {
		blocks += stat_blocks[i];
		changed += sec_changed[i];
	}
	fps = (blocks + STAT_WIN / 2) / STAT_WIN;
	snprintf(body, sizeof(body),
		 "\"cps\":%u,\"retries\":%u,\"fps\":%u,\"bytes\":%llu,"
		 "\"dirty\":%ld",
		 (changed + STAT_WIN / 2) / STAT_WIN, stat_retries, fps,
		 (unsigned long long)stat_bytes, dirty_since);
	reply(body);
	/* the count is what changed since the last answer, either kind */
	dirty_since = 0;
}

static void cmd_input(const char *j, size_t n)
{
	char op[16], btn[16];
	int bi, ms, down;

	if (jstr(j, n, "op", op, sizeof(op)) < 0 ||
	    jstr(j, n, "btn", btn, sizeof(btn)) < 0) {
		reply_err("badinput");
		return;
	}
	bi = btn_find(btn);
	if (bi < 0) {
		reply_err("badbtn");
		return;
	}
	ms = (int)jnum(j, n, "ms", 120);
	if (ms < 1)
		ms = 1;
	if (ms > 5000)
		ms = 5000;
	if (strcmp(op, "down") == 0) {
		down = 1;
	} else if (strcmp(op, "up") == 0) {
		down = 0;
	} else if (strcmp(op, "tap") == 0) {
		if (inject_btn(BTNS[bi], 1) != 0) {
			reply_err("noinject");
			return;
		}
		usleep((useconds_t)ms * 1000);
		inject_btn(BTNS[bi], 0);
		reply("\"ok\":true");
		return;
	} else {
		reply_err("badop");
		return;
	}
	if (inject_btn(BTNS[bi], down) != 0) {
		/* not open, or the pad would not take it */
		reply_err("noinject");
		return;
	}
	reply("\"ok\":true");
}

static void cmd_state(void)
{
	/* the facts the PC's state() starts from: gate, child mode,
	 * client, stream, the last launch's game - plus the battery and
	 * load the PC's serial side may add its own of */
	char body[1024], esc[512], load[80];
	long percent = -1, charging = -1, charger = -1;
	int running = access(P.emu_info, F_OK) == 0;
	char who[128], game[560];

	/* the battery lines x7-bench --info's system_json reads */
	{
		char b[256];
		char *line, *e;
		int fd = open(P.battery, O_RDONLY);
		if (fd >= 0) {
			ssize_t r = read(fd, b, sizeof(b) - 1);
			close(fd);
			if (r > 0) {
				b[r] = 0;
				for (line = b; line; line = e ? e + 1 : NULL) {
					e = strchr(line, '\n');
					if (e)
						*e = 0;
					{
						size_t n = strlen(line);
						if (n && line[n - 1] == '\r')
							line[n - 1] = 0;
					}
					if (strncmp(line, "percent=", 8) == 0)
						percent = strtol(line + 8, NULL, 10);
					else if (strncmp(line, "charging=", 9) == 0)
						charging = strtol(line + 9, NULL, 10);
					else if (strncmp(line, "charger=", 8) == 0)
						charger = strtol(line + 8, NULL, 10);
				}
			}
		}
	}
	load[0] = 0;
	{
		char b[128];
		char *sp;
		long k;
		int fd = open("/proc/loadavg", O_RDONLY);
		if (fd >= 0) {
			ssize_t r = read(fd, b, sizeof(b) - 1);
			close(fd);
			if (r > 0) {
				b[r] = 0;
				sp = b;
				/* the first three fields */
				for (k = 0; k < 3 && sp; k++)
					sp = strchr(sp + 1, ' ');
				if (sp)
					*sp = 0;
				jesc(load, sizeof(load), b);
			}
		}
	}
	if (caddr[0])
		snprintf(who, sizeof(who), "\"client\":\"%s\"", caddr);
	else
		snprintf(who, sizeof(who), "\"client\":null");
	if (last_launch[0]) {
		jesc(esc, sizeof(esc), last_launch);
		snprintf(game, sizeof(game), "\"last_launch\":\"%s\"", esc);
	} else
		snprintf(game, sizeof(game), "\"last_launch\":null");
	snprintf(body, sizeof(body),
		 "\"gate\":\"%s\",\"child\":\"%d\",%s,"
		 "\"stream\":%s,\"fps\":%d,%s,\"running\":%d,\"paused\":%d,"
		 "\"battery\":{\"percent\":%ld,\"charging\":%ld,"
		 "\"charger\":%ld},\"load\":\"%s\"",
		 lfd >= 0 ? "on" : "off", child_mode() ? 1 : 0,
		 who, stream_on ? "true" : "false", stream_fps, game,
		 running, paused, percent, charging, charger, load);
	reply(body);
}

static void cmd_log(const char *j, size_t n)
{
	long want = jnum(j, n, "n", 100);
	int fd;
	struct stat st;
	char *buf;
	size_t take, i, start = 0, o, bn, total;
	long seen = 0;
	char pre[48];
	size_t pn;
	uint8_t *m;

	if (want < 1)
		want = 1;
	if (want > 1000)
		want = 1000;
	fd = open(P.emu_log, O_RDONLY);
	if (fd < 0 || fstat(fd, &st) != 0 || st.st_size <= 0) {
		if (fd >= 0)
			close(fd);
		reply_err("nolog");
		return;
	}
	take = (size_t)st.st_size > (256u << 10) ? (256u << 10)
						 : (size_t)st.st_size;
	buf = malloc(take + 1);
	if (!buf) {
		close(fd);
		reply_err("nolog");
		return;
	}
	if (pread(fd, buf, take, st.st_size - (off_t)take) != (ssize_t)take) {
		free(buf);
		close(fd);
		reply_err("nolog");
		return;
	}
	close(fd);
	buf[take] = 0;
	/* the last want lines: everything from the (want+1)-th newline
	 * counted from the end */
	for (i = take; i > 0; i--) {
		if (buf[i - 1] == '\n') {
			seen++;
			if (seen == want + 1) {
				start = i;
				break;
			}
		}
	}
	pn = (size_t)snprintf(pre, sizeof(pre), "{\"id\":%ld,\"ok\":true,\"log\":\"",
			      reply_id);
	bn = take - start;
	total = pn + bn * 6 + 24;
	m = malloc(total);
	if (!m) {
		free(buf);
		reply_err("nolog");
		return;
	}
	memcpy(m, pre, pn);
	o = pn;
	for (i = start; i < take; i++) {
		unsigned char c = (unsigned char)buf[i];
		if (c == '"' || c == '\\' || c == '\n' || c == '\t') {
			m[o++] = '\\';
			m[o++] = c == '\n' ? 'n' : c == '\t' ? 't' : c;
		} else if (c == '\r') {
			/* dropped: the line ends anyway */
		} else if (c < 0x20 || c == 0x7f) {
			o += (size_t)snprintf((char *)m + o, total - o,
					      "\\u%04x", c);
		} else {
			m[o++] = (uint8_t)c;
		}
	}
	o += (size_t)snprintf((char *)m + o, total - o, "\",\"v\":1}");
	send_msg(m, o);
	free(m);
	free(buf);
}

static void cmd_launch(const char *j, size_t n)
{
	char system_[64], rom[256], path[512];
	char *argv[3];
	pid_t pid;
	int i, ok = 0;
	long deadline;

	if (jstr(j, n, "system", system_, sizeof(system_)) < 0 ||
	    jstr(j, n, "rom", rom, sizeof(rom)) < 0) {
		reply_err("badlaunch");
		return;
	}
	/* the path is built, never taken apart: the system a plain word,
	 * the rom a file name with no directory of its own */
	if (!system_[0]) {
		reply_err("badsystem");
		return;
	}
	for (i = 0; system_[i]; i++)
		if (!((system_[i] >= 'a' && system_[i] <= 'z') ||
		      (system_[i] >= 'A' && system_[i] <= 'Z') ||
		      (system_[i] >= '0' && system_[i] <= '9') ||
		      system_[i] == '-' || system_[i] == '_')) {
			reply_err("badsystem");
			return;
		}
	if (!rom[0] || rom[0] == '.') {
		reply_err("badrom");
		return;
	}
	for (i = 0; rom[i]; i++)
		if (rom[i] < 0x20 || rom[i] == 0x7f || rom[i] == '"' ||
		    rom[i] == '\\' || rom[i] == '/') {
			reply_err("badrom");
			return;
		}
	if (strstr(rom, "..")) {
		reply_err("badrom");
		return;
	}
	if (access(P.launch, X_OK) != 0) {
		reply_err("nolauncher");
		return;
	}
	snprintf(path, sizeof(path), "%s/%s/%s", P.roms, system_, rom);
	strncpy(last_launch, path, sizeof(last_launch) - 1);
	last_launch[sizeof(last_launch) - 1] = 0;
	pid = fork();
	if (pid < 0) {
		reply_err("fork");
		return;
	}
	if (pid == 0) {
		argv[0] = (char *)P.launch;
		argv[1] = path;
		argv[2] = NULL;
		execv(P.launch, argv);
		_exit(127);
	}
	launch_pid = pid;
	/* it returns when the emulator's x7-emu.info is there, or when
	 * x7-launch has refused or died (REMOTE-PLAN.md 6); the loop
	 * holds the connection, and the stream with it, for at most
	 * LAUNCH_WAIT seconds */
	deadline = now_ms() + LAUNCH_WAIT * 1000;
	for (;;) {
		int st;
		pid_t r = waitpid(pid, &st, WNOHANG);

		if (access(P.emu_info, F_OK) == 0) {
			ok = 1;
			break;
		}
		if (r == pid) {
			launch_pid = -1;	/* refused or died */
			break;
		}
		if (r < 0 && errno != EINTR) {
			launch_pid = -1;
			break;
		}
		if (now_ms() > deadline)
			break;
		usleep(100000);
	}
	if (ok)
		reply("\"launched\":1");
	else
		reply_err("launch failed");
}

static void handle_json(const char *j, size_t n)
{
	char cmd[24];

	reply_id = jnum(j, n, "id", 0);
	if (jstr(j, n, "cmd", cmd, sizeof(cmd)) < 0) {
		reply_err("badjson");
		return;
	}
	if (strcmp(cmd, "HELLO") == 0)
		reply("\"ok\":true");
	else if (strcmp(cmd, "SHOT") == 0)
		cmd_shot();
	else if (strcmp(cmd, "STREAM") == 0)
		cmd_stream(j, n);
	else if (strcmp(cmd, "INPUT") == 0)
		cmd_input(j, n);
	else if (strcmp(cmd, "STATE") == 0)
		cmd_state();
	else if (strcmp(cmd, "LOG") == 0)
		cmd_log(j, n);
	else if (strcmp(cmd, "LAUNCH") == 0)
		cmd_launch(j, n);
	else if (strcmp(cmd, "FRAME_STATS") == 0)
		cmd_frame_stats();
	else if (strcmp(cmd, "BYE") == 0) {
		reply("\"ok\":true");
		drop_client();
	} else
		reply_err("unknown");
}

/* the in buffer: messages are parsed as they arrive */
static void in_grow(size_t need)
{
	size_t want = in_cap ? in_cap : 4096;
	uint8_t *nb;

	if (in_len + need <= in_cap)
		return;
	while (want < in_len + need)
		want *= 2;
	nb = realloc(inbuf, want);
	if (!nb) {
		drop_client();
		return;
	}
	inbuf = nb;
	in_cap = want;
}

static void in_pump(void)
{
	uint8_t tmp[8192];

	for (;;) {
		ssize_t r = read(cfd, tmp, sizeof(tmp));

		if (r < 0) {
			if (errno == EINTR || errno == EAGAIN ||
			    errno == EWOULDBLOCK)
				return;
			drop_client();
			return;
		}
		if (r == 0) {
			drop_client();
			return;
		}
		got_msg = 1;
		in_grow((size_t)r);
		if (cfd < 0)
			return;
		memcpy(inbuf + in_len, tmp, (size_t)r);
		in_len += (size_t)r;
		for (;;) {
			uint32_t L;
			if (in_len < 4)
				break;
			L = ((uint32_t)inbuf[0] << 24) |
			    ((uint32_t)inbuf[1] << 16) |
			    ((uint32_t)inbuf[2] << 8) |
			    (uint32_t)inbuf[3];
			if (L < 1 || L > MAX_IN_MSG) {
				/* a length that cannot be right: close;
				 * the client resyncs by reconnecting */
				drop_client();
				return;
			}
			if (in_len < 4 + L)
				break;
			if (inbuf[4] == (uint8_t)'J') {
				handle_json((const char *)inbuf + 5, L - 1);
				if (cfd < 0)
					return;	/* BYE, or a full queue */
			} else {
				/* 'F' from a client, or a tag that is
				 * neither: close (REMOTE-PLAN.md 2) */
				drop_client();
				return;
			}
			memmove(inbuf, inbuf + 4 + L, in_len - 4 - L);
			in_len -= 4 + L;
		}
		if (in_len > MAX_IN_MSG + 4) {
			drop_client();	/* a message that never ends */
			return;
		}
	}
}

/* ------------------------------------------------- the listener, client */
static int listen_open(void)
{
	char ip[64];
	long port = X7R_PORT;
	struct sockaddr_in sa;
	int fd, one = 1;
	char *colon;

	if (test_bind[0]) {
		strncpy(ip, test_bind, sizeof(ip) - 1);
		ip[sizeof(ip) - 1] = 0;
		colon = strchr(ip, ':');
		if (colon) {
			*colon = 0;
			port = strtol(colon + 1, NULL, 10);
		}
	} else {
		strncpy(ip, X7R_BIND_ADDR, sizeof(ip) - 1);
		ip[sizeof(ip) - 1] = 0;
	}
	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0)
		return -1;
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons((uint16_t)port);
	if (inet_pton(AF_INET, ip, &sa.sin_addr) != 1 ||
	    bind(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0 ||
	    listen(fd, 1) != 0) {
		/* usb0 not up yet, most likely: the next gate check
		 * tries again */
		close(fd);
		return -1;
	}
	lfd = fd;
	return 0;
}

static void accept_client(void)
{
	int fd = accept(lfd, NULL, NULL);
	struct sockaddr_in sa;
	socklen_t sl = sizeof(sa);
	char ip[INET_ADDRSTRLEN] = "";

	if (fd < 0)
		return;
	if (cfd >= 0) {
		/* one client at a time: the second connect is refused
		 * with no banner line, no session */
		close(fd);
		return;
	}
	if (getpeername(fd, (struct sockaddr *)&sa, &sl) == 0)
		inet_ntop(AF_INET, &sa.sin_addr, ip, sizeof(ip));
	if (!test_bind[0] && !peer_ok(ip)) {
		close(fd);
		logx("a connection from a stranger refused");
		return;
	}
	fcntl(fd, F_SETFL, O_NONBLOCK);
	cfd = fd;
	strncpy(caddr, ip, sizeof(caddr) - 1);
	caddr[sizeof(caddr) - 1] = 0;
	in_len = 0;
	got_msg = 0;
	out_reset();
	connect_ms = now_ms();
	/* the banner is a line, not a message: no length prefix, the PC
	 * reads a line and only then starts framing */
	if (write(cfd, X7R_BANNER, strlen(X7R_BANNER)) < 0)
		drop_client();
	out_flush();
	{
		char st[80];
		snprintf(st, sizeof(st), "connected");
		state_write(st);
	}
	/* the pad lives exactly as long as the connection */
	if (inject_open() != 0)
		logx("the remote pad is not up (INPUT will refuse)");
}

/* ------------------------------------------------------------- signals */
static volatile sig_atomic_t g_wake, g_quit, g_chld;

static void on_wake(int s) { (void)s; g_wake = 1; }
static void on_quit(int s) { (void)s; g_quit = 1; }
static void on_chld(int s) { (void)s; g_chld = 1; }

static void reap_children(void)
{
	for (;;) {
		int st;
		pid_t r = waitpid(-1, &st, WNOHANG);

		if (r <= 0)
			return;
		if (r == launch_pid)
			launch_pid = -1;
	}
}

/* ------------------------------------------------------------ the tick */
static long last_tick;

static void client_tick(void)
{
	long now = now_ms();
	int pnow = bench_paused();
	int retries;

	stats_roll(now);
	if (pnow != paused) {
		paused = pnow;
		send_json(paused ? "{\"event\":\"paused\"}"
				 : "{\"event\":\"resumed\"}");
	}
	if (paused)
		return;		/* nothing of the stream runs against a
				 * timed run - not even the page hash */
	if (capture_frame(&retries) != 0)
		return;
	if (pagehash == lasthash && lasthash_valid && n_dirty == 0 && !resync)
		return;		/* idle skip: one hash, no compare (a
				 * resync still goes out) */
	lasthash = pagehash;
	lasthash_valid = 1;
	if (resync) {
		/* the stream is starting: the PC's copy means nothing,
		 * every tile goes out */
		resync = 0;
		if (lastsent && fw > 0)
			memset(lastsent, 0xff, (size_t)fw * fh * 2);
	}
	compute_dirty();
	if (n_dirty > 0) {
		last_change_ms = now;
		dirty_since += n_dirty;
		sec_changed[sec_pos]++;
		sec_tiles[sec_pos] += n_dirty;
	}
	if (stream_on) {
		if (n_dirty > 0)
			send_frame_block(0, TICK_BYTES, frame_id);
	} else if (lastsent && fw > 0) {
		/* nothing sends while the stream is off, so the change
		 * is taken as seen: otherwise the same tiles would
		 * re-count into `dirty` every tick and wait_stable
		 * would never settle */
		memcpy(lastsent, frame, (size_t)fw * fh * 2);
		memset(dirty, 0, sizeof(dirty));
		n_dirty = 0;
	}
}

/* --------------------------------------------------------------- main */
int main(void)
{
	long last_gate = -1;

	paths_from_env();
	/* staying out of the way: nice 19 with SCHED_BATCH, so an
	 * emulator at normal priority always wins the CPU */
	if (setpriority(PRIO_PROCESS, 0, 19) != 0)
		logx("nice 19 refused");
	{
		struct sched_param sp;
		memset(&sp, 0, sizeof(sp));
		if (sched_setscheduler(0, SCHED_BATCH, &sp) != 0)
			logx("SCHED_BATCH refused");
	}
	signal(SIGUSR1, on_wake);
	signal(SIGTERM, on_quit);
	signal(SIGINT, on_quit);
	signal(SIGALRM, on_quit);
	signal(SIGCHLD, on_chld);
	signal(SIGPIPE, SIG_IGN);
	if (test_lifetime > 0)
		alarm((unsigned)test_lifetime);

	state_write("off");
	for (;;) {
		long now = now_ms(), timeout = 1000;
		struct pollfd pf[3];
		int np = 0, rc;

		if (g_quit)
			break;
		if (g_chld) {
			g_chld = 0;
			reap_children();
		}
		/* the gate: every 30 s, or now on x7-usb-shell's wake */
		if (g_wake || last_gate < 0 ||
		    now - last_gate >= GATE_RECHECK * 1000) {
			g_wake = 0;
			last_gate = now;
			if (gate_open()) {
				if (lfd < 0 && listen_open() == 0)
					state_write("listening");
			} else if (lfd >= 0) {
				if (cfd >= 0)
					drop_client();
				close(lfd);
				lfd = -1;
				state_write("off");
			}
		}
		if (lfd >= 0) {
			pf[np].fd = lfd;
			pf[np].events = POLLIN;
			pf[np].revents = 0;
			np++;
		}
		if (cfd >= 0) {
			pf[np].fd = cfd;
			pf[np].events = (short)(POLLIN |
			    (out_len > out_pos ? POLLOUT : 0));
			pf[np].revents = 0;
			np++;
		}
		/* the poll deadline: the gate's next check, then the
		 * tick's (the stream's fps, or a slow beat for change
		 * detection with the stream off) */
		if (now + timeout > last_gate + GATE_RECHECK * 1000)
			timeout = last_gate + GATE_RECHECK * 1000 - now;
		if (cfd >= 0) {
			long iv = paused ? 100 :
				  (stream_on ? 1000 / stream_fps : 100);
			long due = last_tick + iv;
			if (due - now < timeout)
				timeout = due - now > 1 ? due - now : 1;
		}
		if (timeout < 1)
			timeout = 1;
		rc = poll(pf, (nfds_t)np, (int)timeout);
		if (rc < 0 && errno != EINTR) {
			logx("poll failed");
			break;
		}
		now = now_ms();
		if (rc > 0) {
			int i;
			for (i = 0; i < np; i++) {
				if (!pf[i].revents)
					continue;
				if (pf[i].fd == lfd) {
					accept_client();
				} else if (pf[i].fd == cfd) {
					if (pf[i].revents & (POLLIN | POLLHUP |
							     POLLERR))
						in_pump();
					if (cfd >= 0 && out_len > out_pos)
						out_flush();
				}
			}
		}
		if (cfd < 0)
			continue;
		if (out_len > MAX_OUT_BUF) {
			/* the PC reads slower than the stream: drop it
			 * rather than grow without end */
			drop_client();
			continue;
		}
		if (!got_msg && now - connect_ms > HELLO_GRACE * 1000) {
			drop_client();	/* a PC that never speaks */
			continue;
		}
		if (now >= last_tick + (paused ? 100 :
		    (stream_on ? 1000 / stream_fps : 100))) {
			last_tick = now;
			client_tick();
		}
		if (cfd >= 0 && out_len > out_pos)
			out_flush();
	}
	if (cfd >= 0)
		drop_client();
	if (lfd >= 0)
		close(lfd);
	inject_close();
	state_write("off");
	return 0;
}
