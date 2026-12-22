/* Host test for fix round 3's V4 (tests/remote/, REMOTE-PLAN.md 7): a
 * LAUNCH blocked waiting for /run/x7-emu.info must stop waiting when
 * the gate wakes (SIGUSR1 sets g_wake, what x7-usb-shell's apply does
 * when the switch turns the listener off) - within the first tick, not
 * after LAUNCH_WAIT's 30 s.  The old code only tested g_quit in the
 * loop, so this takes 30 s there; the fix breaks at once.
 *
 * Fix round 4's F2 rides the same loop: an INPUT tap (down now, up at
 * tap_due in client_tick) followed by LAUNCH left the button held for
 * the whole wait, because the tick never runs while cmd_launch loops.
 * The wait now owes the release itself (test_tap_released_in_the_wait).
 *
 * run-tests.sh copies x7-remoted.c into the sed'd page-read build, so
 * this file includes the real code like test_daemon.c does and calls
 * cmd_launch() in process (its replies are dropped: cfd is -1).  No
 * root, no console, no /run.  argv: <scratch root>.
 *
 * The sed'd copy comes first, libc headers after it: it defines
 * _GNU_SOURCE for them (accept4, SCHED_BATCH), and a glibc header
 * already read without it does not pick the symbols up later. */
#define main remoted_main
#include "x7-remoted-test.c"		/* -I points at the sed'd copy */
#undef main

#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* the page-read hook the sed'd copy calls: nothing to flip here */
void x7r_test_page_read(void)
{
}

static int fails;
static char T[300];			/* the scratch root */

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		fails++;
}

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

/* the paths P borrows, in static storage */
static char p_systems[600], p_libretro[600], p_roms[600],
	p_emuinfo[600], p_launch[600];

/* the card, the launcher and the rom the way test_daemon.c's
 * test_launch lays them out, minus the spawned daemon */
static void common_setup(void)
{
	char p[600];

	mksub("bin");
	mksub("run");
	mksub("libretro");
	mksub("roms");
	mksub("roms/gba");
	snprintf(p, sizeof(p), "%s/libretro/gpsp_libretro.so", T);
	wtext(p, "\n");
	snprintf(p, sizeof(p), "%s/roms/gba/sport.gba", T);
	wtext(p, "rom\n");
	snprintf(p_systems, sizeof(p_systems), "%s/systems.txt", T);
	wtext(p_systems, "gba  gpsp  Game Boy Advance\n");
	snprintf(p_libretro, sizeof(p_libretro), "%s/libretro", T);
	snprintf(p_roms, sizeof(p_roms), "%s/roms", T);
	snprintf(p_emuinfo, sizeof(p_emuinfo), "%s/run/x7-emu.info", T);
	P.systems = p_systems;
	P.libretro = p_libretro;
	P.roms = p_roms;
	P.emu_info = p_emuinfo;
}

/* the launcher: a sleeper outlives LAUNCH_WAIT, a writer leaves the
 * info file there and keeps living (so the loop's success break is the
 * stat's, not the child's death) */
static void make_launcher(const char *body)
{
	snprintf(p_launch, sizeof(p_launch), "%s/bin/stub-launch", T);
	wtext(p_launch, body);
	chmod(p_launch, 0755);
	P.launch = p_launch;
}

/* the child of a return from cmd_launch, still running: gone */
static void reap(void)
{
	if (launch_pid > 0) {
		kill(launch_pid, SIGKILL);
		waitpid(launch_pid, NULL, 0);
		launch_pid = -1;
	}
}

static long ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static void test_wake_breaks_the_wait(void)
{
	char p[600], script[600];
	long t0;
	static const char json[] =
		"{\"v\":1,\"cmd\":\"LAUNCH\",\"system\":\"gba\",\"rom\":\"sport.gba\"}";

	printf("== V4: the LAUNCH loop obeys the gate wake ==\n");
	common_setup();

	/* a launcher that never writes the info and never dies: the
	 * loop's own breaks (child death, the stat) never fire, so the
	 * old code sat there until the 30 s deadline */
	snprintf(script, sizeof(script), "#!/bin/sh\nexec sleep 60\n");
	make_launcher(script);
	snprintf(p, sizeof(p), "%s/run/x7-emu.info", T);
	unlink(p);
	g_wake = 1;		/* x7-usb-shell apply turned the switch */
	g_quit = 0;
	t0 = ms();
	cmd_launch(json, sizeof(json) - 1);
	check(ms() - t0 < 10000,
	      "the wake breaks the wait within seconds, not LAUNCH_WAIT");
	reap();
	g_wake = 0;

	/* the fix must not break the plain launch: the info file's
	 * arrival is still the success break */
	snprintf(script, sizeof(script),
		 "#!/bin/sh\necho emu=x > %s/run/x7-emu.info\nexec sleep 20\n",
		 T);
	make_launcher(script);
	unlink(p);
	t0 = ms();
	cmd_launch(json, sizeof(json) - 1);
	check(ms() - t0 < 10000, "a plain launch still waits for the info");
	check(access(p, F_OK) == 0, "the info file is the launcher's");
	reap();
}

/* the fake uinput log (X7R_FAKE_UINPUT): 24-byte input_event records,
 * as test_daemon.c reads them (16 bytes of timeval, then type, code,
 * value) */
static int inj_scan(const char *path, int type, int code, int val)
{
	FILE *f = fopen(path, "rb");
	uint8_t rec[24];
	int hits = 0;

	if (!f)
		return 0;
	while (fread(rec, 1, 24, f) == 24) {
		int t = rec[16] | (rec[17] << 8);
		int c = rec[18] | (rec[19] << 8);
		int v = (int32_t)((uint32_t)rec[20] | ((uint32_t)rec[21] << 8) |
				  ((uint32_t)rec[22] << 16) |
				  ((uint32_t)rec[23] << 24));

		if (t == type && c == code && v == val)
			hits++;
	}
	fclose(f);
	return hits;
}

static void test_tap_released_in_the_wait(void)
{
	char p[600], script[600];
	static const char tap[] =
		"{\"v\":1,\"cmd\":\"INPUT\",\"op\":\"tap\",\"btn\":\"a\",\"ms\":100}";
	static const char launch[] =
		"{\"v\":1,\"cmd\":\"LAUNCH\",\"system\":\"gba\",\"rom\":\"sport.gba\"}";

	printf("== F2: a pending tap is released while LAUNCH waits ==\n");
	common_setup();
	snprintf(p, sizeof(p), "%s/inj.log", T);
	unlink(p);
	setenv("X7R_FAKE_UINPUT", p, 1);
	check(inject_open() == 0, "the stand-in pad is up");
	cmd_input(tap, sizeof(tap) - 1);
	check(inj_scan(p, 1, 305, 1), "tap a: down at once");
	/* a launcher that never writes the info and dies after a while:
	 * the loop runs past the tap's 100 ms, then breaks on the child.
	 * 3 s, not 1: a slow fork and exec under ASan on a busy runner
	 * must not let the child end before the loop's first tap check */
	snprintf(script, sizeof(script), "#!/bin/sh\nexec sleep 3\n");
	make_launcher(script);
	unlink(p_emuinfo);
	g_wake = 0;
	g_quit = 0;
	cmd_launch(launch, sizeof(launch) - 1);
	/* no client_tick runs in this process: an up event can only come
	 * from the wait loop (the old code left it for a tick that the
	 * launch blocked) */
	check(inj_scan(p, 1, 305, 0), "tap a: up during the wait");
	inject_close();
	reap();
	unsetenv("X7R_FAKE_UINPUT");
}

/* A UTF-8 name launches (bytes above 0x7f are not control characters), and
 * the game does not inherit the daemon's nice 19 and SCHED_BATCH. */
static void test_utf8_name_normal_priority(void)
{
	char p[600], script[1400], got[64] = "", want[64];
	static const char json[] =
		"{\"v\":1,\"cmd\":\"LAUNCH\",\"system\":\"gba\",\"rom\":\"Pok\xc3\xa9mon \xe3\x81\x82.gba\"}";
	struct sched_param sp;
	FILE *f;

	printf("== LAUNCH: a UTF-8 name, at normal priority ==\n");
	common_setup();
	snprintf(p, sizeof(p), "%s/roms/gba/Pok\xc3\xa9mon \xe3\x81\x82.gba", T);
	wtext(p, "rom\n");
	/* the daemon's own state, as main() sets it */
	memset(&sp, 0, sizeof(sp));
	if (setpriority(PRIO_PROCESS, 0, 19) ||
	    sched_setscheduler(0, SCHED_BATCH, &sp))
		printf("FAIL: cannot lower the test's priority\n");
	/* field 19 of stat is the nice value, 41 the policy; $2 the file */
	snprintf(script, sizeof(script),
		 "#!/bin/sh\nawk '{print $19, $41}' /proc/$$/stat > %s/prio\n"
		 "printf %%s \"$2\" > %s/name\n"
		 "echo emu=x > %s/run/x7-emu.info\nexec sleep 20\n", T, T, T);
	make_launcher(script);
	unlink(p_emuinfo);
	g_wake = 0;
	g_quit = 0;
	launch_pid = -1;
	cmd_launch(json, sizeof(json) - 1);
	snprintf(p, sizeof(p), "%s/name", T);
	f = fopen(p, "r");
	check(f && fgets(script, sizeof(script), f) &&
	      strstr(script, "/roms/gba/Pok\xc3\xa9mon \xe3\x81\x82.gba"),
	      "the launcher got the UTF-8 name");
	if (f)
		fclose(f);
	snprintf(p, sizeof(p), "%s/prio", T);
	f = fopen(p, "r");
	if (f && !fgets(got, sizeof(got), f))
		got[0] = 0;
	if (f)
		fclose(f);
	snprintf(want, sizeof(want), "0 %d\n", SCHED_OTHER);
	/* lowering nice again needs privilege on the host; on the console
	 * the daemon is root. Without it only the policy is checked */
	if (geteuid() == 0)
		check(!strcmp(got, want), "nice 0 and SCHED_OTHER");
	else
		check(strchr(got, ' ') && atoi(strchr(got, ' ')) == SCHED_OTHER,
		      "SCHED_OTHER (nice needs root: not checked)");
	reap();
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);	/* a crash keeps its words */
	if (argc < 2) {
		printf("usage: test_fix3_launch <scratch root>\n");
		return 2;
	}
	snprintf(T, sizeof(T), "%s", argv[1]);
	test_wake_breaks_the_wait();
	test_tap_released_in_the_wait();
	test_utf8_name_normal_priority();
	if (fails)
		printf("== %d FAILED ==\n", fails);
	else
		printf("== all passed ==\n");
	return fails ? 1 : 0;
}
