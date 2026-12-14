/* sfxtest - sfx.c's writer against a card that never has room: the write
 * path is bounded, and so is the release's wait for the writer (a wedged
 * driver must not keep a game from starting).
 *
 * Built with -fsanitize=address,undefined against sfx.c (included), with
 * ioctl() wrapped: the fake card answers EAGAIN for ever, or blocks in the
 * write as a wedged driver does.
 *
 *   sfxtest        "ok: ..."/"FAIL: ..." lines; exit 1 on a failure
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

/* the frontend it would be part of: sfx.c's own references, stubbed */
#include "sfx.c"

static int fails;

static void ck(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	fails += !ok;
}

static long long ms_now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

/* ------------------------------------------------------- the fake card */

static int card_fd = -1;	/* the fake card */
static int block;		/* its writes never return (a wedged driver) */
static int writes;		/* write ioctls taken */

int __wrap_ioctl(int fd, unsigned long req, ...)
{
	if (fd != card_fd) {
		errno = ENOTTY;
		return -1;
	}
	switch (req) {
	case SNDRV_PCM_IOCTL_WRITEI_FRAMES:
		writes++;
		if (block) {
			struct timespec ts = { 0, 50 * 1000000L };

			for (;;)			/* the driver hangs */
				nanosleep(&ts, NULL);
		}
		errno = EAGAIN;			/* no room, ever */
		return -1;
	default:			/* PREPARE, DROP, the params */
		return 0;
	}
}

/* -------------------------------------------------------- the frontend */

void path_of(char *dst, size_t n, const char *path)
{
	snprintf(dst, n, "%s", path);
}

const char *sysconf_get(const char *k, const char *def)
{
	(void)k;
	return def;
}

int sysconf_get_int(const char *k, int def)
{
	(void)k;
	return def;
}

int sysconf_set(const char *k, const char *v)
{
	(void)k;
	(void)v;
	return 0;
}

int sysconf_set_int(const char *k, int v)
{
	(void)k;
	(void)v;
	return 0;
}

int display_in_standby(void)
{
	return 0;
}

int battery_from_state(int *pct, int *charging, int *charger)
{
	(void)pct;
	(void)charging;
	(void)charger;
	return 0;
}

long long now_ms(void)
{
	return ms_now();
}

/* the frame's own state, which the buttons' sounds compare against */
int state, sel_sys, sel_game, panel, ui_seq;
float scroll_target, gscroll_target;

int kbd_seq(void)
{
	return 0;
}

int nav_tab(void)
{
	return 0;
}

int nav_depth(void)
{
	return 0;
}

int main(void)
{
	static int16_t clip[64];
	long long t0, dt;
	int p[2];

	/* a bound of its own on the whole test: the bug it guards against is
	 * a wait with none, and the suite must not hang on it either */
	alarm(60);
	if (pipe(p))
		return 2;
	card_fd = p[1];
	fd = card_fd;
	period = 64;
	buffer = 256;
	card_rate = 44100;

	/* 1: no room for a period: the write gives up in a bounded time */
	t0 = ms_now();
	ck(card_write((const int16_t *)"abcd", 64) == 2,
	   "a card with no room: the write says so (2)");
	dt = ms_now() - t0;
	ck(dt < WRITE_WAIT_MS + 300, "and it gave up within the wait it has");
	ck(writes > 0, "it did try the card");

	/* 2: the driver wedged in the write: the release is bounded too (the
	 * writer has a voice to play, so it is in the write, not asleep) */
	voices[0] = (struct voice){ .s = clip, .n = 64, .gain = 100,
				    .started = ms_now() };
	block = 1;
	quit = 0;
	thread_done = 0;
	if (pthread_create(&thread, NULL, player, NULL))
		return 2;
	thread_on = 1;
	usleep(30000);		/* it is in the write by now */
	t0 = ms_now();
	sfx_release();
	dt = ms_now() - t0;
	printf("release waited %lld ms (JOIN_WAIT_MS %d)\n", dt, JOIN_WAIT_MS);
	ck(dt < JOIN_WAIT_MS + 1500, "the release came back with the driver "
	   "wedged (a bounded wait)");
	ck(dt >= JOIN_WAIT_MS - 100, "and it waited for the thread as long as "
	   "it said it would");

	close(p[0]);
	close(p[1]);
	printf("sfxtest: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
}
