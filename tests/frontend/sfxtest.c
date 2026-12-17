/* sfxtest - sfx.c's writer against a card that never has room, one that
 * takes a period a part at a time, and one whose write never returns: the
 * whole period reaches the card, and the write path (and the release's
 * wait for it) is bounded (a wedged driver must not keep a game from
 * starting).
 *
 * Built with -fsanitize=address,undefined against sfx.c (included), with
 * ioctl() wrapped: the fake card answers EAGAIN for ever, accepts only
 * part of the frames it is offered per write (as ALSA's non-blocking write
 * does when the room is smaller than the request), or blocks in the write
 * as a wedged driver does.
 *
 *   sfxtest        "ok: ..."/"FAIL: ..." lines; exit 1 on a failure
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdarg.h>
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
static volatile int block;	/* its writes never return (a wedged driver),
				   until cleared: the driver unwedges */
static int writes;		/* write ioctls taken */
/* A card that takes only part of each write: the frames each write ioctl
 * accepts in turn, 0 for EAGAIN (no room this time), -1 for a success
 * that carried no frames. Once the list is used up: no room, ever. */
static int take[4];
static int ntakes, itake;
static int16_t got[64 * 2];	/* what the card was handed, in order */
static unsigned long got_n;	/* samples */
static int got_bad;		/* more handed to it than the period */

int __wrap_ioctl(int fd, unsigned long req, ...)
{
	if (fd != card_fd) {
		errno = ENOTTY;
		return -1;
	}
	switch (req) {
	case SNDRV_PCM_IOCTL_WRITEI_FRAMES: {
		/* the third argument is the struct snd_xferi * of the write */
		va_list ap;
		struct snd_xferi *x;
		int n;

		va_start(ap, req);
		x = va_arg(ap, struct snd_xferi *);
		va_end(ap);
		writes++;
		if (block) {
			struct timespec ts = { 0, 50 * 1000000L };

			while (block)			/* the driver hangs */
				nanosleep(&ts, NULL);
			errno = EAGAIN;			/* and unwedges */
			return -1;
		}
		if (ntakes && itake < ntakes) {
			n = take[itake++];
			if (n < 0) {
				x->result = 0;
				return 0;
			}
			if (!n) {
				errno = EAGAIN;
				return -1;
			}
			if ((unsigned long)n > x->frames)
				n = (int)x->frames;
			if (got_n + (unsigned long)n * out_ch > N(got)) {
				got_bad = 1;
			} else {
				memcpy(got + got_n, x->buf,
				       (size_t)n * out_ch * sizeof(*got));
				got_n += (unsigned long)n * out_ch;
			}
			x->result = n;
			return 0;
		}
		errno = EAGAIN;			/* no room, ever */
		return -1;
	}
	default:				/* PREPARE, DROP, the params */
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

	/* 2: a card that takes only part of the period per write ioctl (what
	 * ALSA's non-blocking write does when the room is smaller than the
	 * request): the rest is written too, in order, before the write says
	 * the period is done */
	{
		int16_t buf[64 * 2];
		int i;

		for (i = 0; i < 64 * 2; i++)
			buf[i] = (int16_t)(i * 257 - 8000);
		take[0] = 20;
		take[1] = 44;
		ntakes = 2;
		itake = 0;
		got_n = 0;
		got_bad = 0;
		writes = 0;
		ck(card_write(buf, 64) == 0,
		   "a card taking 20 + 44 frames: the write says done");
		ck(writes == 2, "and it took another ioctl for the rest");
		ck(!got_bad && got_n == 64 * 2 &&
		   !memcmp(got, buf, sizeof(buf)),
		   "every frame of the period reached the card, in order");

		/* no room between the parts: still every frame, once there
		 * is room again */
		take[0] = 12;
		take[1] = 0;
		take[2] = 0;
		take[3] = 52;
		ntakes = 4;
		itake = 0;
		got_n = 0;
		got_bad = 0;
		writes = 0;
		ck(card_write(buf, 64) == 0,
		   "a card with no room between parts: the write says done");
		ck(writes >= 4, "and it kept trying until the period was in");
		ck(!got_bad && got_n == 64 * 2 &&
		   !memcmp(got, buf, sizeof(buf)),
		   "every frame still reached it, in order");

		/* a driver claiming success with no frame written is a
		 * failure, not a spin */
		take[0] = -1;
		ntakes = 1;
		itake = 0;
		got_n = 0;
		got_bad = 0;
		writes = 0;
		t0 = ms_now();
		ck(card_write(buf, 64) == -1,
		   "a success with nothing written: the write fails");
		ck(writes == 1, "and it neither tries again nor spins");
		dt = ms_now() - t0;
		ck(dt < WRITE_WAIT_MS, "and it returns at once");
		ntakes = 0;	/* a card with no room, ever, again */
		got_n = 0;
		got_bad = 0;
	}

	/* 3: the driver wedged in the write: the release is bounded too (the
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

	/* 4: the wedged write returns at last (the driver unwedged while
	 * the game it held up was running; launch.c forks and waits, so
	 * this frontend process is the one that goes on): the writer
	 * left behind stops, and the next sound must start a fresh
	 * writer - not queue its voice to the dead thread, with quit
	 * still set, which no code path ever cleared again */
	{
		static int16_t clip2[64];
		struct clip c = { clip2, 64, 1 };
		int done = 0, ndone, i;

		block = 0;
		for (i = 0; i < 500 && !done; i++) {
			pthread_mutex_lock(&done_mu);
			done = thread_done;
			pthread_mutex_unlock(&done_mu);
			if (!done)
				usleep(10000);
		}
		ck(done, "the left-behind writer stops once its write "
		   "returns");
		card_start(&c, 100, 0);
		pthread_mutex_lock(&done_mu);
		ndone = thread_done;
		pthread_mutex_unlock(&done_mu);
		ck(!quit && !ndone && thread_on,
		   "the next sound after the wedged release starts a "
		   "fresh writer (quit cleared, the new thread not done)");
	}

	/* 5: the writer marks itself done before it lets go of mu (the
	 * window card_start() could take mu in: done == 0 with thread_on
	 * still 1, so it neither reaped the thread nor started another and
	 * the sound queued to a thread that was leaving). Hold done_mu so
	 * the writer can only be waiting on it, ask it to stop, and look at
	 * mu: still held (the fix) or already let go (the old order) */
	{
		int got;

		pthread_mutex_lock(&mu);
		pthread_mutex_lock(&done_mu);
		quit = 1;
		pthread_cond_signal(&cv);
		pthread_mutex_unlock(&mu);
		usleep(300000);		/* out of the loop, waiting on done_mu
					   (a write waits 100 ms at most) */
		got = pthread_mutex_trylock(&mu) == 0;
		if (got)
			pthread_mutex_unlock(&mu);
		pthread_mutex_unlock(&done_mu);
		pthread_join(thread, NULL);
		thread_on = 0;
		ck(!got, "the writer is done before mu goes: no sound is "
		   "queued to a thread about to exit");
	}

	close(p[0]);
	close(p[1]);
	printf("sfxtest: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
}
