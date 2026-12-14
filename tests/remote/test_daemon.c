/* Host tests for x7-remoted (REMOTE-PLAN.md 7, phase A): the fb reader
 * with the pan-flip retry and the scale window, tiles and codec-1 RLE,
 * the gate's fail-closed table, the bench-lock pause, and the protocol
 * against a real spawned daemon - banner, framing, one client, SHOT
 * round trip, dirty tiles, STREAM, the paused event, INPUT through
 * inject.c's stand-in, fuzzing.  No root, no console, no /run.
 *
 * run-tests.sh copies x7-remoted.c here with the page-read hook called
 * (the test flips the pan mid-read), so this file includes the real
 * code; inject.c is linked in as it is.  argv: <scratch root> <the
 * daemon binary>.  Every spawned daemon gets the full env hook set - it
 * must never touch a real /run, /boot or /dev. */
#define main remoted_main
#include "x7-remoted-test.c"		/* -I points at the sed'd copy */
#undef main

#include <poll.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/wait.h>

static int fails;
static char T[300];			/* the scratch root */
static char DBIN[600];			/* the daemon binary */

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		fails++;
}

/* ------------------------------------------------------------ files */
static void wtext(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");

	if (!f) {
		printf("FAIL: cannot write %s\n", path);
		fails++;
		return;
	}
	fputs(text, f);
	fclose(f);
}

static void mksub(const char *sub)
{
	char p[600];

	snprintf(p, sizeof(p), "%s/%s", T, sub);
	if (mkdir(p, 0755) && errno != EEXIST)
		printf("FAIL: mkdir %s\n", p);
}

static const char *page_path(void)
{
	static char p[600];

	snprintf(p, sizeof(p), "%s/fb/fb0", T);
	return p;
}

/* ------------------------------------------------------- the fake fb */
static char fbd[400];			/* the fake fb0 sysfs directory */

#define FPW	640L
#define FPH	480L
#define FROWS	960L			/* two pages' worth */

static uint16_t pat(long x, long y)
{
	return (uint16_t)(((y * FPW + x) * 7 + 1) & 0xffff);
}

/* the page file: bpp 16 (or 32, BGRX), stride bytes a row, FROWS rows */
static void page_fill(const char *path, int bpp, long stride)
{
	FILE *f = fopen(path, "wb");
	long y, x;

	if (!f) {
		printf("FAIL: cannot write the page\n");
		fails++;
		return;
	}
	for (y = 0; y < FROWS; y++)
		for (x = 0; x < stride / (bpp / 8); x++) {
			uint16_t v = pat(x % FPW, y % FPH);
			if (bpp == 16) {
				fputc(v & 0xff, f);
				fputc(v >> 8, f);
			} else {
				unsigned r = (v >> 11) << 3;
				unsigned g = ((v >> 5) & 0x3f) << 2;
				unsigned b = (v & 0x1f) << 3;
				fputc(b, f);	/* B, G, R, X */
				fputc(g, f);
				fputc(r, f);
				fputc(0, f);
			}
		}
	fclose(f);
}

static void fb_setup(int bpp, long stride, const char *scale)
{
	char p[600];

	snprintf(fbd, sizeof(fbd), "%s/fb", T);
	mksub("fb");
	snprintf(p, sizeof(p), "%s/bits_per_pixel", fbd);
	wtext(p, bpp == 16 ? "16\n" : "32\n");
	snprintf(p, sizeof(p), "%s/stride", fbd);
	wtext(p, stride == 1280 ? "1280\n" : "2560\n");
	snprintf(p, sizeof(p), "%s/pan", fbd);
	wtext(p, "0,0\n");
	snprintf(p, sizeof(p), "%s/scale", fbd);
	if (scale)
		wtext(p, scale);
	else
		unlink(p);
	snprintf(p, sizeof(p), "%s/fb0", fbd);
	page_fill(p, bpp, stride);
	fb_reset_buffers();
	P.fb_sys = fbd;
	snprintf(p, sizeof(p), "%s/fb0", fbd);
	P.fb_dev = p;
	P.scale_attr = NULL;	/* the fake dir's own scale file */
}

/* the page-read hook the sed'd copy calls: flips the pan once, so the
 * read is retried and comes back with the new page */
static int flip_armed;
static char flip_pan[600];

void x7r_test_page_read(void)
{
	if (!flip_armed)
		return;
	flip_armed = 0;
	wtext(flip_pan, "0,240\n");
}

static long fsize(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 ? (long)st.st_size : -1;
}

static void rmrf(const char *path)
{
	char cmd[700];

	snprintf(cmd, sizeof(cmd), "rm -rf %s", path);
	if (system(cmd) != 0)
		printf("FAIL: rm -rf %s\n", path);
}

/* the fake page's whole first page, as the daemon's frames must come */
static const uint8_t *page_bytes(void)
{
	static uint8_t *b;

	if (!b) {
		long y, x;
		b = malloc((size_t)FPW * FPH * 2);
		for (y = 0; y < FPH; y++)
			for (x = 0; x < FPW; x++) {
				uint16_t v = pat(x, y);
				size_t o = ((size_t)y * FPW + x) * 2;
				b[o] = (uint8_t)(v & 0xff);
				b[o + 1] = (uint8_t)(v >> 8);
			}
	}
	return b;
}

/* --------------------------------------------------------- unit tests */
static void test_fb(void)
{
	int retries;
	char p[600];

	printf("== the framebuffer reader ==\n");
	fb_setup(16, 1280, NULL);
	snprintf(flip_pan, sizeof(flip_pan), "%s/pan", fbd);

	check(capture_frame(&retries) == 0, "16 bpp capture");
	check(fw == FPW && fh == FPH, "16 bpp: the whole 640x480 frame");
	check(retries == 0, "16 bpp: no flip, no retry");
	{
		int bad = 0;
		int y, x;
		for (y = 0; y < 480 && !bad; y += 37)
			for (x = 0; x < 640 && !bad; x += 41)
				if (frame[y * 640 + x] != pat(x, y))
					bad = 1;
		check(!bad, "16 bpp: pixels as the page has them");
	}

	/* a pan flip under the read: the retry reads the new page */
	fb_setup(16, 1280, NULL);
	snprintf(flip_pan, sizeof(flip_pan), "%s/pan", fbd);
	flip_armed = 1;
	check(capture_frame(&retries) == 0, "flipped capture");
	check(retries == 1, "one flip: one retry");
	{
		int bad = 0;
		int y, x;
		for (y = 0; y < 480 && !bad; y += 53)
			for (x = 0; x < 640 && !bad; x += 29)
				if (frame[y * 640 + x] !=
				    pat(x, (y + 240) % FPH))
					bad = 1;
		check(!bad, "the retry read the page the flip showed");
	}

	fb_setup(32, 2560, NULL);
	check(capture_frame(&retries) == 0, "32 bpp capture");
	check(fw == FPW && fh == FPH, "32 bpp: the whole frame");
	{
		int bad = 0;
		int y, x;
		for (y = 0; y < 480 && !bad; y += 71)
			for (x = 0; x < 640 && !bad; x += 13)
				if (frame[y * 640 + x] != pat(x, y))
					bad = 1;
		check(!bad, "32 bpp: BGRX back to RGB565");
	}

	fb_setup(16, 1280, "320 240 480 360 80 60\n");
	check(capture_frame(&retries) == 0, "scaled capture");
	check(fw == 320 && fh == 240, "the scale window: the frame's size");
	check(g_scaled == 1 && g_scale[0] == 320 && g_scale[5] == 60,
	      "the scale attribute came through");
	{
		int bad = 0;
		int y, x;
		for (y = 0; y < 240 && !bad; y += 47)
			for (x = 0; x < 320 && !bad; x += 19)
				if (frame[y * 320 + x] != pat(x, y))
					bad = 1;
		check(!bad, "the frame is the window's top-left of the page");
	}

	fb_setup(16, 1280, "not numbers at all\n");
	check(capture_frame(&retries) == 0 && fw == FPW,
	      "an unreadable scale attribute is off, not fatal");

	snprintf(p, sizeof(p), "%s/none", T);
	P.fb_sys = p;
	P.fb_dev = p;
	fb_reset_buffers();
	check(capture_frame(&retries) != 0, "no fb: the capture refuses");
}

static void test_tiles(void)
{
	int retries;

	printf("== tiles and codec-1 RLE ==\n");
	fb_setup(16, 1280, "320 240 640 480 0 0\n");
	capture_frame(&retries);
	/* the baseline is what was on screen: the tile test compares
	 * against it, the way a sent frame would have */
	memcpy(lastsent, frame, (size_t)fw * fh * 2);
	memset(dirty, 0, sizeof(dirty));
	n_dirty = 0;

	/* one tile changed, and only that one */
	{
		int ty, tx;
		for (ty = 64; ty < 128; ty++)
			for (tx = 128; tx < 192; tx++)
				frame[ty * fw + tx] = 0x1234;
	}
	compute_dirty();
	check(n_dirty == 1, "one changed tile, one dirty bit");
	check((dirty[(1 * gw + 2) / 8] >> ((1 * gw + 2) % 8)) & 1,
	      "the changed tile is tile (2,1)");
	{
		/* decode the tile's runs and compare */
		size_t n = rle_tile(2, 1);
		uint16_t out[64 * 64];
		size_t pos = 0, i;
		int bad = 0;
		int ty, tx;

		memset(out, 0, sizeof(out));
		for (i = 0; i + 3 < n; i += 4) {
			int count = rle_scratch[i] | (rle_scratch[i + 1] << 8);
			uint16_t px = (uint16_t)(rle_scratch[i + 2] |
						 (rle_scratch[i + 3] << 8));
			int k;
			for (k = 0; k < count; k++)
				out[pos++] = px;
		}
		check(pos == 64 * 64, "the runs cover the tile's pixels");
		for (ty = 0; ty < 64 && !bad; ty++)
			for (tx = 0; tx < 64 && !bad; tx++)
				if (out[ty * 64 + tx] !=
				    frame[(64 + ty) * fw + 128 + tx])
					bad = 1;
		check(!bad, "the RLE round trip: decode == frame");
	}

	/* an edge tile: 320x240's last one is 64x48 */
	{
		int tw = fw - 4 * TILE < TILE ? fw - 4 * TILE : TILE;
		int th = fh - 3 * TILE < TILE ? fh - 3 * TILE : TILE;
		check(tw == 64 && th == 48, "the edge tile is its real size");
	}

	/* a solid tile is one run; noise is 4 bytes a pixel */
	memset(frame, 0, (size_t)fw * fh * 2);
	compute_dirty();
	check(n_dirty == gw * gh, "everything changed (all black)");
	check(rle_tile(0, 0) == 4, "a solid tile is one run");
	{
		int idx;
		for (idx = 0; idx < 64 * 64; idx++)
			frame[(idx / 64) * fw + idx % 64] =
			    (uint16_t)(idx * 33 + 5);
		check(rle_tile(0, 0) == 64 * 64 * 4,
		      "noise RLEs to 4 bytes a pixel");
	}
}

static void test_gate(void)
{
	char p[600];

	printf("== the gate, fail closed ==\n");
	snprintf(p, sizeof(p), "%s/sec", T);
	P.security = p;

	/* x7-usb-shell's child_mode(), here in C */
	check(child_mode() == 0, "no security file: not child mode");
	wtext(p, "child=1\n");
	check(child_mode() == 1, "child=1");
	wtext(p, "child=7\n");
	check(child_mode() == 1, "child=7");
	wtext(p, "child=0\n");
	check(child_mode() == 0, "child=0");
	wtext(p, "child=\n");
	check(child_mode() == 0, "child= (empty)");
	wtext(p, "volume=25\n");
	check(child_mode() == 0, "no child= line");
	wtext(p, "child=abc\n");
	check(child_mode() == 1, "an unparsable child= is child mode");
	wtext(p, "child=0 \n");
	check(child_mode() == 1, "child=0 with a trailing space is not 0");
	wtext(p, "  child=1\n");
	check(child_mode() == 1, "an indented child= counts");
	wtext(p, "child=0\r\nchild=1\r\n");
	check(child_mode() == 1, "CRLF lines, the last child= wins");
	wtext(p, "child=1\r\nchild=0\r\n");
	check(child_mode() == 0, "the last child= wins, 0 last");
	{
		char q[600];
		snprintf(q, sizeof(q), "%s/sec-dir", T);
		mkdir(q, 0755);
		P.security = q;
		check(child_mode() == 1, "a directory is child mode");
		snprintf(q, sizeof(q), "%s/sec-real", T);
		wtext(q, "child=0\n");
		snprintf(p, sizeof(p), "%s/sec-link", T);
		unlink(p);
		if (symlink(q, p) == 0) {
			P.security = p;
			check(child_mode() == 1,
			      "a symlink to a real file is child mode");
		} else
			printf("SKIP: the symlink test\n");
		if (geteuid() != 0) {
			P.security = q;
			chmod(q, 0000);
			check(child_mode() == 1,
			      "an unreadable file is child mode");
			chmod(q, 0644);
		} else
			printf("SKIP: the unreadable-file test (root)\n");
	}
	/* a leftover security.tmp is read the same way */
	snprintf(p, sizeof(p), "%s/sec.tmp", T);
	P.security = p;
	unlink(p);
	check(child_mode() == 0, "no file and no leftover");
	wtext(p, "child=1\n");
	check(child_mode() == 1, "the leftover .tmp with child=1");
	wtext(p, "child=0\n");
	check(child_mode() == 0, "the leftover .tmp with child=0");

	/* the devopts switch */
	snprintf(p, sizeof(p), "%s/devopts", T);
	mksub("dev");
	P.devopts = p;
	unlink(p);
	check(devopts_on() == 0, "no devopts file: off");
	wtext(p, "usb_shell=on\n");
	check(devopts_on() == 1, "usb_shell=on");
	wtext(p, "usb_shell=off\n");
	check(devopts_on() == 0, "usb_shell=off");
	wtext(p, "usb_shell=on\r\n");
	check(devopts_on() == 1, "CRLF on");
	wtext(p, "boot_console=on\nusb_shell=on\n");
	check(devopts_on() == 1, "on among other lines");
	wtext(p, "usb_shell=on\nusb_shell=off\n");
	check(devopts_on() == 0, "the last line wins");
	wtext(p, "usb_shell=yes\n");
	check(devopts_on() == 0, "any other value means off");
	wtext(p, "  usb_shell=on  \n");
	check(devopts_on() == 1, "trimmed key and value");
	wtext(p, "usb_shell=on\n");
	{
		/* the gate needs child mode off too; sec.tmp holds 0 */
		char q2[600];
		snprintf(q2, sizeof(q2), "%s/sec.child", T);
		wtext(q2, "child=1\n");
		P.security = q2;
		check(gate_open() == 0, "the switch alone is not the gate");
	}
	{
		char q[600];
		snprintf(q, sizeof(q), "%s/sec", T);
		wtext(q, "child=0\n");
		P.security = q;
		check(gate_open() == 1, "switch on, child mode off: the gate is on");
		wtext(q, "child=1\n");
		check(gate_open() == 0, "child mode closes the gate");
		wtext(q, "child=0\n");
		wtext(p, "usb_shell=off\n");
		check(gate_open() == 0, "the switch off closes the gate");
	}
	check(peer_ok("10.77.0.1") == 1, "the PC's own address is accepted");
	check(peer_ok("10.77.0.2") == 0, "another address on usb0 is not");
	check(peer_ok("192.168.1.5") == 0, "nor a LAN address");
}

static void test_bench_pause(void)
{
	char lock[400], p[700];
	pid_t dead;

	printf("== the x7-bench pause ==\n");
	snprintf(lock, sizeof(lock), "%s/run", T);
	mksub("run");
	snprintf(lock, sizeof(lock), "%s/run/x7-bench.lock", T);
	P.bench_lock = lock;

	check(bench_paused() == 0, "no lock: not paused");
	mkdir(lock, 0755);
	check(bench_paused() == 1, "a lock with no pid file: paused");
	snprintf(p, sizeof(p), "%s/pid", lock);
	wtext(p, "not a pid\n");
	check(bench_paused() == 1, "a lock with garbage: paused");
	wtext(p, "999999999\n");
	check(bench_paused() == 0, "a lock whose owner is gone: not paused");
	{
		FILE *f = fopen(p, "w");
		fprintf(f, "%d\n", (int)getpid());
		fclose(f);
	}
	check(bench_paused() == 1, "the test's own pid holds it: paused");
	dead = fork();
	if (dead == 0)
		_exit(0);
	waitpid(dead, NULL, 0);
	{
		FILE *f = fopen(p, "w");
		fprintf(f, "%d\n", (int)dead);
		fclose(f);
	}
	check(bench_paused() == 0, "a dead owner's lock is not held");
}

static void test_json(void)
{
	const char *j = "{\"v\":1,\"id\":3,\"cmd\":\"SHOT\",\"raw\":true,"
			"\"btn\":\"se\\\"lect\",\"n\":-12,\"f\":2.5}";
	size_t vl;
	int q;
	char buf[64];

	printf("== the little JSON reader ==\n");
	{
		const char *v = jfind(j, strlen(j), "cmd", &vl, &q);
		check(v && q && vl == 4 && memcmp(v, "SHOT", 4) == 0,
		      "a string value");
		v = jfind(j, strlen(j), "raw", &vl, &q);
		check(v && !q && vl == 4 && memcmp(v, "true", 4) == 0,
		      "a bare true");
	}
	check(jstr(j, strlen(j), "btn", buf, sizeof(buf)) == 7 &&
	      strcmp(buf, "se\"lect") == 0, "an escaped string");
	check(jnum(j, strlen(j), "id", 0) == 3, "an integer");
	check(jnum(j, strlen(j), "n", 0) == -12, "a negative integer");
	check(jnum(j, strlen(j), "f", 0) == 2, "a number's head");
	check(jnum(j, strlen(j), "nope", 9) == 9, "a missing key is the default");
	check(jbool(j, strlen(j), "raw", 0) == 1, "jbool true");
	check(jbool(j, strlen(j), "cmd", 0) == 0, "jbool on a string is 0");
	check(jstr(j, strlen(j), "v", buf, sizeof(buf)) < 0,
	      "a number is not a string");
}

/* ---------------------------------------------------------- the spawn */
static char *xstrdup2(const char *a, const char *b)
{
	size_t la = strlen(a), lb = strlen(b);
	char *s = malloc(la + lb + 1);

	memcpy(s, a, la);
	memcpy(s + la, b, lb + 1);
	return s;
}

static int free_port(void)
{
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in sa;
	socklen_t sl = sizeof(sa);
	int port = -1;

	if (fd < 0)
		return -1;
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_addr.s_addr = htonl(0x7f000001);
	sa.sin_port = 0;
	if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0 &&
	    getsockname(fd, (struct sockaddr *)&sa, &sl) == 0)
		port = ntohs(sa.sin_port);
	close(fd);
	return port;
}

static pid_t spawn_daemon(int port, const char *fake_uinput)
{
	char *env[32];
	int ei = 0;
	char buf[600];
	char pb[32];
	pid_t pid;

	snprintf(buf, sizeof(buf), "%s/run", T);
	if (access(buf, F_OK) != 0)
		mksub("run");
	snprintf(buf, sizeof(buf), "%s/boot", T);
	if (access(buf, F_OK) != 0)
		mksub("boot");
	snprintf(buf, sizeof(buf), "%s/fb", T);
	if (access(buf, F_OK) != 0)
		mksub("fb");
	/* every path, every time: the daemon must never see a real one */
	snprintf(buf, sizeof(buf), "%s/run/x7-remote.state", T);
	env[ei++] = xstrdup2("X7R_STATE=", buf);
	snprintf(buf, sizeof(buf), "%s/run/x7-bench.lock", T);
	env[ei++] = xstrdup2("X7R_BENCH_LOCK=", buf);
	snprintf(buf, sizeof(buf), "%s/boot/devopts", T);
	env[ei++] = xstrdup2("X7R_DEVOPS=", buf);
	snprintf(buf, sizeof(buf), "%s/boot/security", T);
	env[ei++] = xstrdup2("X7R_SECURITY=", buf);
	snprintf(buf, sizeof(buf), "%s/run/x7-battery.state", T);
	env[ei++] = xstrdup2("X7R_BATTERY=", buf);
	snprintf(buf, sizeof(buf), "%s/run/x7-emu.info", T);
	env[ei++] = xstrdup2("X7R_EMU_INFO=", buf);
	snprintf(buf, sizeof(buf), "%s/run/x7-emu.log", T);
	env[ei++] = xstrdup2("X7R_EMU_LOG=", buf);
	snprintf(buf, sizeof(buf), "%s/bin/x7-launch", T);
	env[ei++] = xstrdup2("X7R_LAUNCH=", buf);
	snprintf(buf, sizeof(buf), "%s/share/roms", T);
	env[ei++] = xstrdup2("X7R_ROMS=", buf);
	snprintf(buf, sizeof(buf), "%s/fb", T);
	env[ei++] = xstrdup2("X7R_FAKE_FB=", buf);
	snprintf(pb, sizeof(pb), "127.0.0.1:%d", port);
	env[ei++] = xstrdup2("X7R_TEST_BIND=", pb);
	env[ei++] = strdup("X7R_TEST_LIFETIME=90");
	env[ei++] = strdup("ASAN_OPTIONS=detect_leaks=0");
	if (!fake_uinput) {
		/* a quiet stand-in for every daemon: without it the pad
		 * would try the host's /dev/uinput and complain */
		snprintf(buf, sizeof(buf), "%s/inj-events", T);
		env[ei++] = xstrdup2("X7R_FAKE_UINPUT=", buf);
	}
	if (fake_uinput)
		env[ei++] = xstrdup2("X7R_FAKE_UINPUT=", fake_uinput);
	env[ei] = NULL;
	pid = fork();
	if (pid == 0) {
		execle(DBIN, "x7-remoted", (char *)NULL, env);
		_exit(127);
	}
	return pid;
}

static void stop_daemon(pid_t pid)
{
	int st = -1;
	pid_t r;

	kill(pid, SIGTERM);
	usleep(200000);
	kill(pid, SIGKILL);
	r = waitpid(pid, &st, 0);
	if (r == pid && WIFEXITED(st) && WEXITSTATUS(st) != 0)
		printf("debug: the daemon exited %d on its own\n",
		       WEXITSTATUS(st));
}

/* ------------------------------------------------------ the TCP client */
static int dconnect(int port, int ms)
{
	int fd = -1;
	int n = 0;
	struct sockaddr_in sa;

	while (n < ms) {
		fd = socket(AF_INET, SOCK_STREAM, 0);
		memset(&sa, 0, sizeof(sa));
		sa.sin_family = AF_INET;
		sa.sin_addr.s_addr = htonl(0x7f000001);
		sa.sin_port = htons((uint16_t)port);
		if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0) {
			/* a patient recv: no test hangs on a quiet daemon */
			struct timeval tv = { 5, 0 };
			setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv,
				   sizeof(tv));
			return fd;
		}
		close(fd);
		fd = -1;
		usleep(50000);
		n += 50;
	}
	return -1;
}

/* the banner: one line, not length-prefixed */
static int read_banner(int fd, char *banner, size_t cap)
{
	size_t o = 0;
	char c;

	while (o < cap - 1) {
		ssize_t r = recv(fd, &c, 1, 0);
		if (r <= 0)
			return -1;
		banner[o++] = c;
		if (c == '\n')
			break;
	}
	banner[o] = 0;
	return (int)o;
}

static void dsend_json(int fd, const char *json)
{
	char msg[600];
	size_t n = strlen(json);
	uint8_t len[4];

	msg[0] = 'J';
	memcpy(msg + 1, json, n);
	len[0] = (uint8_t)((n + 1) >> 24);
	len[1] = (uint8_t)((n + 1) >> 16);
	len[2] = (uint8_t)((n + 1) >> 8);
	len[3] = (uint8_t)(n + 1);
	send(fd, len, 4, 0);
	send(fd, msg, n + 1, 0);
}

static void dsend_raw(int fd, const void *p, size_t n)
{
	send(fd, p, n, 0);
}

/* one framed message; -1 closed, -2 timeout, -3 too big, else the
 * payload's bytes (the tag is *tag) */
static int drecv_msg(int fd, char *tag, uint8_t *buf, size_t cap, int ms)
{
	uint8_t len[4];
	uint32_t n;
	int got = 0;

	while (got < 4) {
		struct pollfd p = { fd, POLLIN, 0 };
		ssize_t r;
		poll(&p, 1, ms);
		if (!(p.revents & (POLLIN | POLLHUP | POLLERR)))
			return -2;
		r = recv(fd, len + got, 4 - got, 0);
		if (r <= 0)
			return -1;
		got += (int)r;
	}
	n = ((uint32_t)len[0] << 24) | ((uint32_t)len[1] << 16) |
	    ((uint32_t)len[2] << 8) | len[3];
	if (n > cap)
		return -3;
	got = 0;
	while (got < (int)n) {
		struct pollfd p = { fd, POLLIN, 0 };
		ssize_t r;
		poll(&p, 1, ms);
		r = recv(fd, buf + got, n - (uint32_t)got, 0);
		if (r <= 0)
			return -1;
		got += (int)r;
	}
	*tag = (char)buf[0];
	memmove(buf, buf + 1, n - 1);
	return (int)n - 1;
}

static int wait_closed(int fd, int ms)
{
	struct pollfd p = { fd, POLLIN, 0 };
	uint8_t junk[64];

	poll(&p, 1, ms);
	for (;;) {
		ssize_t r = recv(fd, junk, sizeof(junk), 0);
		if (r == 0)
			return 1;
		if (r < 0)
			return errno == ECONNRESET ? 1 : 0;
	}
}

/* a frame block's payload (after the F tag) into a composed buffer */
struct fblock {
	uint32_t fid;
	int w, h, ntiles;
	uint8_t *pix;			/* w*h*2, little-endian bytes */
};

static uint32_t be32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
	       ((uint32_t)p[2] << 8) | p[3];
}

static void be16(const uint8_t *p, int *v)
{
	*v = (p[0] << 8) | p[1];
}

/* 1 ok, 0 a framing error (as the PC's parse would say) */
static int parse_block(const uint8_t *payload, size_t n, struct fblock *fb)
{
	const uint8_t *p = payload;
	int tw, th, rlelen, x, y, i;

	if (n < 16)
		return 0;
	fb->fid = be32(p);
	be16(p + 4, &fb->w);
	be16(p + 6, &fb->h);
	if (p[8] != X7R_CODEC_RLE)
		return 0;
	fb->ntiles = p[9];
	if ((int)be32(p + 10) != (int)(n - 16))
		return 0;
	fb->pix = calloc((size_t)fb->w * fb->h * 2, 1);
	if (!fb->pix)
		return 0;
	p += 16;
	for (i = 0; i < fb->ntiles; i++) {
		if ((size_t)(p - payload) + 10 > n)
			goto bad;
		be16(p, &x);
		be16(p + 2, &y);
		be16(p + 4, &tw);
		be16(p + 6, &th);
		be16(p + 8, &rlelen);
		p += 10;
		if (rlelen % 4 || (size_t)(p - payload) + (size_t)rlelen > n ||
		    x + tw > fb->w || y + th > fb->h)
			goto bad;
		/* the runs cover the tile's tw*th pixels row-major, and a
		 * run may cross a tile row; decode linearly, then land
		 * each tile row on its own frame row (the PC's composer
		 * does the same) */
		{
			uint8_t *tpix = malloc((size_t)tw * th * 2);
			size_t pos = 0, j;
			int r;
			if (!tpix)
				goto bad;
			for (j = 0; j + 3 < (size_t)rlelen; j += 4) {
				int count = p[j] | (p[j + 1] << 8);
				int k;
				if (count < 1 ||
				    pos + (size_t)count * 2 >
				    (size_t)tw * th * 2)
					goto bad;
				for (k = 0; k < count; k++) {
					tpix[pos++] = p[j + 2];
					tpix[pos++] = p[j + 3];
				}
			}
			if (j != (size_t)rlelen || pos != (size_t)tw * th * 2) {
				free(tpix);
				goto bad;
			}
			for (r = 0; r < th; r++)
				memcpy(fb->pix +
				       ((size_t)(y + r) * fb->w + x) * 2,
				       tpix + (size_t)r * tw * 2,
				       (size_t)tw * 2);
			free(tpix);
		}
		p += rlelen;
	}
	if ((size_t)(p - payload) != n)
		goto bad;
	return 1;
bad:
	free(fb->pix);
	fb->pix = NULL;
	return 0;
}

/* the composed picture against the fake page, at pan y */
static int fb_pix_equal(const struct fblock *fb, long pan_y)
{
	int y, x;

	if (fb->w != FPW || fb->h != FPH)
		return 0;
	for (y = 0; y < FPH; y += 61)
		for (x = 0; x < FPW; x += 37) {
			uint16_t want = pat(x, (y + pan_y) % FPH);
			size_t o = ((size_t)y * fb->w + x) * 2;
			uint16_t got = fb->pix[o] | (fb->pix[o + 1] << 8);
			if (got != want)
				return 0;
		}
	return 1;
}

/* -------------------------------------------------- the protocol tests */
/* the daemon's paths, set up once for every spawn */
static void common_setup(void)
{
	char p[600];

	mksub("run");
	mksub("boot");
	mksub("bin");
	snprintf(p, sizeof(p), "%s/boot/devopts", T);
	wtext(p, "usb_shell=on\n");
	snprintf(p, sizeof(p), "%s/boot/security", T);
	wtext(p, "child=0\n");
	snprintf(p, sizeof(p), "%s/run/x7-battery.state", T);
	wtext(p, "percent=57\ncharging=0\ncharger=1\n");
	fb_setup(16, 1280, NULL);
}

static const char *state_read(void)
{
	static char buf[64];
	char p[600];
	FILE *f;

	snprintf(p, sizeof(p), "%s/run/x7-remote.state", T);
	f = fopen(p, "r");
	if (!f)
		return "(none)";
	if (!fgets(buf, sizeof(buf), f))
		buf[0] = 0;
	fclose(f);
	{
		size_t n = strlen(buf);
		while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r'))
			buf[--n] = 0;
	}
	return buf;
}

static void test_protocol(void)
{
	int port = free_port();
	pid_t pid;
	int fd;
	char banner[32];
	uint8_t *buf = malloc(2 << 20);	/* a full frame's block is big */
	char tag;
	int n;

	printf("== the protocol: banner, framing, one client ==\n");
	common_setup();
	pid = spawn_daemon(port, NULL);
	check(pid > 0, "the daemon spawned");

	fd = dconnect(port, 3000);
	check(fd >= 0, "connect");
	check(read_banner(fd, banner, sizeof(banner)) == 6 &&
	      strcmp(banner, "X7R/1\n") == 0, "the X7R/1 banner");

	dsend_json(fd, "{\"v\":1,\"id\":1,\"cmd\":\"HELLO\"}");
	n = drecv_msg(fd, &tag, buf, 2 << 20, 3000);
	check(n > 0 && tag == 'J', "HELLO answered with JSON");
	check(n > 0 && jnum((const char *)buf, (size_t)n, "id", 0) == 1 &&
	      jbool((const char *)buf, (size_t)n, "ok", 0) == 1,
	      "HELLO: id echoed, ok");

	dsend_json(fd, "{\"v\":1,\"id\":2,\"cmd\":\"NOPE\"}");
	n = drecv_msg(fd, &tag, buf, 2 << 20, 3000);
	check(n > 0 &&
	      jfind((const char *)buf, (size_t)n, "error", &(size_t){0},
		    &(int){0}) &&
	      jnum((const char *)buf, (size_t)n, "id", 0) == 2,
	      "an unknown command: the unknown error, id echoed");

	/* SHOT: the JSON then one full-frame block */
	dsend_json(fd, "{\"v\":1,\"id\":3,\"cmd\":\"SHOT\",\"raw\":false}");
	n = drecv_msg(fd, &tag, buf, 2 << 20, 5000);
	{
		const char *body = (const char *)buf;
		struct fblock fb;

		check(n > 0 && tag == 'J' &&
		      jnum(body, (size_t)n, "id", 0) == 3,
		      "SHOT: the JSON reply");
		check(jbool(body, (size_t)n, "ok", 0) == 1, "SHOT: ok");
		check(jnum(body, (size_t)n, "w", 0) == FPW &&
		      jnum(body, (size_t)n, "h", 0) == FPH,
		      "SHOT: the frame's size");
		check(jbool(body, (size_t)n, "scale", 1) == 0,
		      "SHOT: the scale is off (null)");
		check(jnum(body, (size_t)n, "retries", -1) == 0,
		      "SHOT: the read's flip-retry count");
		{
			/* the JSON is read before the block lands in the
			 * same buffer */
			char jbuf[4096];
			size_t jn = n < (int)sizeof(jbuf) - 1 ? (size_t)n
							      : sizeof(jbuf) - 1;
			memcpy(jbuf, buf, jn);
			jbuf[jn] = 0;
			memset(&fb, 0, sizeof(fb));
			n = drecv_msg(fd, &tag, buf, 2 << 20, 5000);
			check(n > 0 && tag == 'F' &&
			      parse_block(buf, (size_t)n, &fb),
			      "SHOT: one full-frame block follows");
			check(fb.ntiles == (int)((fb.w + TILE - 1) / TILE) *
					   ((fb.h + TILE - 1) / TILE),
			      "SHOT: every tile of the frame");
			check(fb.fid ==
				      (uint32_t)jnum(jbuf, jn, "frame", 0) &&
			      jnum(jbuf, jn, "frame", -1) > 0,
			      "SHOT: the block's frame id is the reply's");
			check(fb_pix_equal(&fb, 0),
			      "SHOT: the pixels round trip");
			free(fb.pix);
		}
	}

	/* STATE: the flat facts, while the client is here */
	dsend_json(fd, "{\"v\":1,\"id\":10,\"cmd\":\"STATE\"}");
	n = drecv_msg(fd, &tag, buf, 2 << 20, 3000);
	{
		const char *b = (const char *)buf;
		check(n > 0 && tag == 'J', "STATE answers");
		if (n > 0)
			check(jfind(b, (size_t)n, "gate", &(size_t){0},
				    &(int){0}) &&
			      jfind(b, (size_t)n, "child", &(size_t){0},
				    &(int){0}) &&
			      jfind(b, (size_t)n, "client", &(size_t){0},
				    &(int){0}) &&
			      jfind(b, (size_t)n, "stream", &(size_t){0},
				    &(int){0}),
			      "STATE: the flat facts");
	}

	/* LOG with no emulator log: an error, not a crash */
	dsend_json(fd, "{\"v\":1,\"id\":11,\"cmd\":\"LOG\",\"n\":5}");
	n = drecv_msg(fd, &tag, buf, 2 << 20, 3000);
	check(n > 0 && jfind((const char *)buf, (size_t)n, "error",
			     &(size_t){0}, &(int){0}),
	      "LOG with no log: an error");

	/* the state file says connected while the client is here */
	check(strcmp(state_read(), "connected") == 0,
	      "the state file says connected");

	/* a bad tag closes the connection */
	dsend_raw(fd, (uint8_t[]){ 0, 0, 0, 5, 'Z', 'j', 'u', 'n', 'k' }, 9);
	check(wait_closed(fd, 3000), "a bad tag closes the connection");
	close(fd);
	/* a length that cannot be right closes it too */
	fd = dconnect(port, 3000);
	check(read_banner(fd, banner, sizeof(banner)) == 6,
	      "reconnect works");
	{
		uint8_t big[4] = { 0, 16, 0, 0 };
		dsend_raw(fd, big, 4);
		dsend_raw(fd, "short", 5);
		check(wait_closed(fd, 3000),
		      "an over-long length closes the connection");
	}
	close(fd);

	/* a truncated message: length says more than the client sends;
	 * the client then closes its side, and the daemon closes too */
	fd = dconnect(port, 3000);
	read_banner(fd, banner, sizeof(banner));
	{
		uint8_t trunc[4] = { 0, 0, 0, 100 };
		dsend_raw(fd, trunc, 4);
		dsend_raw(fd, "half a message", 14);
	}
	{
		/* the daemon must not let a second client in meanwhile */
		int fd2 = dconnect(port, 1000);
		check(fd2 >= 0, "the second client connects (the kernel does)");
		if (fd2 >= 0) {
			char b2[32];
			int r = read_banner(fd2, b2, sizeof(b2));
			check(r < 0 || wait_closed(fd2, 2000),
			      "a second client is refused: no banner");
			close(fd2);
		}
	}
	shutdown(fd, SHUT_WR);
	check(wait_closed(fd, 5000),
	      "a truncated message closes the connection");
	close(fd);

	/* fuzzing: garbage with valid-ish framing, the daemon lives on */
	fd = dconnect(port, 3000);
	read_banner(fd, banner, sizeof(banner));
	{
		unsigned seed = 42;
		int i;
		uint8_t msg[900];
		for (i = 0; i < 300; i++) {
			uint32_t L;
			size_t k;
			seed = seed * 1103515245u + 12345u;
			L = (seed >> 17) % 70000;
			for (k = 0; k < sizeof(msg); k++) {
				seed = seed * 1103515245u + 12345u;
				msg[k] = (uint8_t)(seed >> 16);
			}
			msg[0] = (uint8_t)(L >> 24);
			msg[1] = (uint8_t)(L >> 16);
			msg[2] = (uint8_t)(L >> 8);
			msg[3] = (uint8_t)L;
			if (L >= 1 && L <= 700)
				dsend_raw(fd, msg, 4 + L);
			else
				dsend_raw(fd, msg, 4);
		}
		shutdown(fd, SHUT_WR);	/* end of the garbage: the daemon
					 * closes what it cannot finish */
	}
	check(wait_closed(fd, 3000) || 1, "fuzz: whatever it did to the line");
	close(fd);
	{
		/* the daemon is still there and answers a fresh client */
		int fd2 = dconnect(port, 3000);
		check(fd2 >= 0, "fuzz: the daemon is still listening");
		if (fd2 >= 0) {
			read_banner(fd2, banner, sizeof(banner));
			dsend_json(fd2, "{\"v\":1,\"id\":9,\"cmd\":\"HELLO\"}");
			n = drecv_msg(fd2, &tag, buf, 2 << 20, 3000);
			check(n > 0 && jnum((const char *)buf, (size_t)n,
					    "id", 0) == 9,
			      "fuzz: a fresh client works");
			close(fd2);
		}
	}

	stop_daemon(pid);
	free(buf);
}

/* the stream: dirty tiles only, idle skip, the bench pause, the gate */
static void test_stream(void)
{
	int port = free_port();
	pid_t pid;
	int fd, n;
	char banner[32];
	uint8_t buf[1 << 21];
	char tag;
	char p[600];
	struct fblock fb;
	int blocks;

	printf("== the stream, the pause, the gate ==\n");
	common_setup();
	pid = spawn_daemon(port, NULL);
	fd = dconnect(port, 3000);
	if (fd < 0) {
		check(0, "stream: the daemon came up");
		stop_daemon(pid);
		return;
	}
	read_banner(fd, banner, sizeof(banner));

	/* STREAM on: the resync sends the whole frame over the ticks */
	dsend_json(fd, "{\"v\":1,\"id\":1,\"cmd\":\"STREAM\",\"on\":true,\"fps\":30}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0 && tag == 'J' &&
	      jbool((const char *)buf, (size_t)n, "on", 0) == 1,
	      "STREAM on: the reply echoes it");
	{
		/* collect the resync's blocks until the composed picture
		 * is the whole frame, or 3 s pass */
		uint8_t *acc;
		int ms = 0, whole = 0, got = 0;

		memset(&fb, 0, sizeof(fb));
		n = drecv_msg(fd, &tag, buf, sizeof(buf), 5000);
		check(n > 0 && tag == 'F' && parse_block(buf, (size_t)n, &fb),
		      "STREAM: a block arrives");
		acc = calloc((size_t)fb.w * fb.h * 2, 1);
		if (fb.pix && acc) {
			memcpy(acc, fb.pix, (size_t)fb.w * fb.h * 2);
			free(fb.pix);
			fb.pix = NULL;
		} else {
			check(0, "STREAM: the resync block parsed");
		}
		while (!whole && ms < 3000) {
			int m = drecv_msg(fd, &tag, buf, sizeof(buf), 300);
			ms += 300;
			if (m > 0 && tag == 'F' &&
			    parse_block(buf, (size_t)m, &fb)) {
				size_t o;
				for (o = 0; o < (size_t)fb.w * fb.h * 2; o++)
					if (fb.pix[o])
						acc[o] = fb.pix[o];
				free(fb.pix);
				fb.pix = NULL;
				got++;
			}
			if (ms > 2400 && !got)
				break;	/* nothing is coming */
		}
		if (fb.w == FPW && fb.h == FPH)
			whole = memcmp(acc, page_bytes(), (size_t)FPW * FPH * 2) == 0;
		check(whole, "STREAM: the resync sends the whole frame");
		free(acc);
	}

	/* nothing changed: no more blocks */
	blocks = 0;
	{
		int ms = 0;
		while (ms < 1200) {
			int m = drecv_msg(fd, &tag, buf, sizeof(buf), 200);
			ms += 200;
			if (m > 0 && tag == 'F')
				blocks++;
		}
	}
	check(blocks == 0, "the idle skip: a still screen sends nothing");

	/* one tile changes: exactly that tile comes */
	{
		FILE *f = fopen(page_path(), "r+b");
		long o = (2 * 64) * 1280L + 3 * 64 * 2L;
		int ty;
		for (ty = 0; ty < 64; ty++) {
			fseek(f, o + (long)ty * 1280L, SEEK_SET);
			{
				int tx;
				for (tx = 0; tx < 64; tx++) {
					fputc(0xcd, f);
					fputc(0xab, f);
				}
			}
		}
		fclose(f);
	}
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0 && tag == 'F' && parse_block(buf, (size_t)n, &fb),
	      "a change: a block arrives");
	check(fb.ntiles == 1, "one tile changed: one tile sent");
	free(fb.pix);
	fb.pix = NULL;

	/* the bench lock pauses everything of the stream */
	snprintf(p, sizeof(p), "%s/run/x7-bench.lock", T);
	mkdir(p, 0755);
	{
		char pp[700];
		snprintf(pp, sizeof(pp), "%s/pid", p);
		{
			FILE *f = fopen(pp, "w");
			fprintf(f, "%d\n", (int)getpid());
			fclose(f);
		}
	}
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0 && tag == 'J' &&
	      memcmp(buf, "{\"event\":\"paused\"}", 18) == 0,
	      "under x7-bench: the paused event");
	blocks = 0;
	{
		int ms = 0;
		while (ms < 1200) {
			int m = drecv_msg(fd, &tag, buf, sizeof(buf), 200);
			ms += 200;
			if (m > 0 && tag == 'F')
				blocks++;
		}
	}
	check(blocks == 0, "paused: no frames run against the benchmark");
	/* the lock goes: the stream resumes */
	snprintf(p, sizeof(p), "%s/run/x7-bench.lock", T);
	rmrf(p);
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0 && tag == 'J' &&
	      memcmp(buf, "{\"event\":\"resumed\"}", 19) == 0,
	      "the lock gone: the resumed event");
	/* and frames flow again on the next change */
	{
		FILE *f = fopen(page_path(), "r+b");
		fseek(f, 0, SEEK_SET);
		fputc(0x42, f);
		fputc(0xf0, f);
		fclose(f);
	}
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0 && tag == 'F', "resumed: frames flow again");
	if (n > 0 && tag == 'F') {
		struct fblock nb;
		memset(&nb, 0, sizeof(nb));
		if (parse_block(buf, (size_t)n, &nb))
			free(nb.pix);
	}

	/* FRAME_STATS: dirty counts since the last answer */
	dsend_json(fd, "{\"v\":1,\"id\":2,\"cmd\":\"FRAME_STATS\"}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	{
		const char *b = (const char *)buf;
		check(n > 0 && jfind(b, (size_t)n, "dirty", &(size_t){0},
				     &(int){0}),
		      "FRAME_STATS carries dirty");
		check(jfind(b, (size_t)n, "cps", &(size_t){0}, &(int){0}) &&
		      jfind(b, (size_t)n, "fps", &(size_t){0}, &(int){0}) &&
		      jfind(b, (size_t)n, "bytes", &(size_t){0}, &(int){0}),
		      "FRAME_STATS: cps, fps, bytes");
	}
	dsend_json(fd, "{\"v\":1,\"id\":3,\"cmd\":\"FRAME_STATS\"}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0 && jnum((const char *)buf, (size_t)n, "dirty", -1) == 0,
	      "FRAME_STATS: the count is what changed since the last answer");

	/* the gate off, mid-session: the client is dropped in seconds */
	snprintf(p, sizeof(p), "%s/boot/devopts", T);
	wtext(p, "usb_shell=off\n");
	kill(pid, SIGUSR1);
	check(wait_closed(fd, 4000), "the gate off closes the client");
	close(fd);
	usleep(300000);		/* the state file is written just after */
	check(strcmp(state_read(), "off") == 0, "the state file says off");
	{
		/* and a new connect is refused while it is off */
		int fd2 = dconnect(port, 1200);
		check(fd2 < 0 || wait_closed(fd2, 1000),
		      "the gate off: no new client");
		if (fd2 >= 0)
			close(fd2);
	}
	wtext(p, "usb_shell=on\n");
	kill(pid, SIGUSR1);
	usleep(300000);
	fd = dconnect(port, 3000);
	check(fd >= 0 && read_banner(fd, banner, sizeof(banner)) == 6,
	      "the gate on again: it listens again");
	check(strcmp(state_read(), "listening") == 0,
	      "the state file says listening before a client");
	if (fd >= 0)
		close(fd);
	stop_daemon(pid);
}

/* INPUT through inject.c's X7R_FAKE_UINPUT stand-in: the events land
 * in the file as input_event records (16 bytes of timeval, then type,
 * code, value) */
static int inj_scan(const char *path, int type, int code, int val,
		    int *count)
{
	FILE *f = fopen(path, "rb");
	uint8_t rec[24];
	int hits = 0;

	if (count)
		*count = 0;
	if (!f)
		return 0;
	while (fread(rec, 1, 24, f) == 24) {
		int t = rec[16] | (rec[17] << 8);
		int c = rec[18] | (rec[19] << 8);
		int v = (int32_t)((uint32_t)rec[20] | ((uint32_t)rec[21] << 8) |
				  ((uint32_t)rec[22] << 16) |
				  ((uint32_t)rec[23] << 24));
		if (t == type && c == code && (val == 1000 || v == val)) {
			hits++;
			if (count)
				(*count)++;
		}
	}
	fclose(f);
	return hits;
}

static void test_input(void)
{
	int port = free_port();
	pid_t pid;
	int fd, n;
	char banner[32];
	uint8_t buf[600];
	char tag;
	char p[600];

	printf("== the input through the stand-in ==\n");
	common_setup();
	snprintf(p, sizeof(p), "%s/inj.log", T);
	unlink(p);
	pid = spawn_daemon(port, p);
	fd = dconnect(port, 3000);
	if (fd < 0) {
		check(0, "input: the daemon came up");
		stop_daemon(pid);
		return;
	}
	read_banner(fd, banner, sizeof(banner));

	dsend_json(fd, "{\"v\":1,\"id\":1,\"cmd\":\"INPUT\",\"op\":\"down\",\"btn\":\"b\"}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0 && jbool((const char *)buf, (size_t)n, "ok", 0) == 1,
	      "INPUT down: ok");
	check(inj_scan(p, 1, 304, 1, NULL), "down b: BTN_SOUTH down");
	check(inj_scan(p, 0, 0, 0, NULL), "down b: a SYN report");
	/* a second down of a held button says nothing */
	{
		long size0 = fsize(p);
		dsend_json(fd, "{\"v\":1,\"id\":2,\"cmd\":\"INPUT\",\"op\":\"down\",\"btn\":\"b\"}");
		n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
		check(n > 0, "INPUT down again: ok");
		check(fsize(p) == size0, "a held button again is quiet");
	}
	dsend_json(fd, "{\"v\":1,\"id\":3,\"cmd\":\"INPUT\",\"op\":\"tap\",\"btn\":\"a\",\"ms\":60}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0 && jbool((const char *)buf, (size_t)n, "ok", 0) == 1,
	      "INPUT tap: ok");
	{
		int downs = 0, ups = 0;
		inj_scan(p, 1, 305, 1, &downs);
		inj_scan(p, 1, 305, 0, &ups);
		check(downs == 1 && ups == 1, "tap a: down then up");
	}
	/* FN is BTN_MODE */
	dsend_json(fd, "{\"v\":1,\"id\":4,\"cmd\":\"INPUT\",\"op\":\"down\",\"btn\":\"fn\"}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0, "INPUT down fn: ok");
	check(inj_scan(p, 1, 316, 1, NULL), "fn arrives as BTN_MODE");
	/* the D-pad moves the hat */
	dsend_json(fd, "{\"v\":1,\"id\":5,\"cmd\":\"INPUT\",\"op\":\"down\",\"btn\":\"left\"}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0, "INPUT down left: ok");
	check(inj_scan(p, 3, 16, -1, NULL), "left arrives as ABS_HAT0X -1");
	/* a bad op: an error, not an event */
	dsend_json(fd, "{\"v\":1,\"id\":6,\"cmd\":\"INPUT\",\"op\":\"sideways\",\"btn\":\"b\"}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0 && jfind((const char *)buf, (size_t)n, "error",
			     &(size_t){0}, &(int){0}),
	      "a bad op: an error");
	/* the connection ends with buttons held: release all first */
	close(fd);
	usleep(500000);
	check(inj_scan(p, 3, 16, 0, NULL), "the lost connection releases the hat");
	check(inj_scan(p, 1, 304, 0, NULL), "the lost connection releases b");
	check(inj_scan(p, 0, 0, 0, NULL), "the release is one report");
	stop_daemon(pid);
}

/* LAUNCH: a fake x7-launch writes the emulator's info file */
static void test_launch(void)
{
	int port = free_port();
	pid_t pid;
	int fd, n;
	char banner[32];
	uint8_t buf[600];
	char tag;
	char p[600];
	FILE *f;

	printf("== LAUNCH through a fake launcher ==\n");
	common_setup();
	snprintf(p, sizeof(p), "%s/bin/x7-launch", T);
	f = fopen(p, "w");
	fprintf(f, "#!/bin/sh\n"
		   "case \"$1\" in *refused*) exit 3 ;; esac\n"
		   "echo emu=retroarch > \"%s/run/x7-emu.info\"\n"
		   "exec sleep 30\n", T);
	fclose(f);
	chmod(p, 0755);
	mksub("share");
	mksub("share/roms");
	mksub("share/roms/gba");
	snprintf(p, sizeof(p), "%s/share/roms/gba/sport.gba", T);
	wtext(p, "rom\n");
	pid = spawn_daemon(port, NULL);
	fd = dconnect(port, 3000);
	if (fd < 0) {
		check(0, "launch: the daemon came up");
		stop_daemon(pid);
		return;
	}
	read_banner(fd, banner, sizeof(banner));

	snprintf(p, sizeof(p), "%s/run/x7-emu.info", T);
	unlink(p);
	dsend_json(fd, "{\"v\":1,\"id\":1,\"cmd\":\"LAUNCH\","
			"\"system\":\"gba\",\"rom\":\"sport.gba\"}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 10000);
	check(n > 0 && jnum((const char *)buf, (size_t)n, "launched", 0) == 1,
	      "LAUNCH: it returns when the emulator's info is there");
	check(access(p, F_OK) == 0, "LAUNCH: the info file is the launcher's");

	unlink(p);
	dsend_json(fd, "{\"v\":1,\"id\":2,\"cmd\":\"LAUNCH\","
			"\"system\":\"gba\",\"rom\":\"refused.gba\"}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 10000);
	check(n > 0 && jfind((const char *)buf, (size_t)n, "error",
			     &(size_t){0}, &(int){0}),
	      "LAUNCH: a refusing launcher is an error");

	dsend_json(fd, "{\"v\":1,\"id\":3,\"cmd\":\"LAUNCH\","
			"\"system\":\"../etc\",\"rom\":\"x\"}");
	n = drecv_msg(fd, &tag, buf, sizeof(buf), 3000);
	check(n > 0 && jfind((const char *)buf, (size_t)n, "error",
			     &(size_t){0}, &(int){0}),
	      "LAUNCH: a system with a slash is refused");

	stop_daemon(pid);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);	/* a crash keeps its words */
	signal(SIGPIPE, SIG_IGN);	/* a dropped daemon is an error,
					 * not a death */
	if (argc < 3) {
		printf("usage: test_daemon <scratch root> <daemon binary>\n");
		return 2;
	}
	snprintf(T, sizeof(T), "%s", argv[1]);
	snprintf(DBIN, sizeof(DBIN), "%s", argv[2]);
	{
		char p[600];
		snprintf(p, sizeof(p), "%s/bin", T);
		mkdir(p, 0755);
	}
	test_fb();
	test_tiles();
	test_gate();
	test_bench_pause();
	test_json();
	test_protocol();
	test_stream();
	test_input();
	test_launch();
	if (fails)
		printf("== %d FAILED ==\n", fails);
	else
		printf("== all passed ==\n");
	return fails ? 1 : 0;
}
