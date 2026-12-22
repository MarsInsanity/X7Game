// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * sfx - the frontend's sounds, see sfx.h.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef X7_HEADLESS
#include <pthread.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sound/asound.h>
#endif

#include "app.h"
#include "battery.h"
#include "display.h"
#include "games.h"
#include "i18n.h"
#include "input.h"
#include "kbd.h"
#include "frameclock.h"
#include "nav.h"
#include "sfx.h"
#include "sysconf.h"

#define N(a)		((int)(sizeof(a) / sizeof((a)[0])))
#define CLIP_RATE	22050		/* the clips: 16-bit mono */
#define CLIP_DIR	"/usr/share/x7game/frontend/sfx"
#define CLIP_MAX	(CLIP_RATE * 2)	/* 2 s: more is not a clip of ours */
#define VOICES		4		/* sounds at once; a fifth takes the
					   oldest one's place */
#define CHARGER_MS	500		/* how often the charger is looked at */
#define IDLE_MS		3000		/* the card kept playing silence this
					   long after a sound (the amp stays on
					   between presses) */
#define RELEASE_WAIT_MS	300		/* a release lets what plays end, at
					   most this long (the cartridge's
					   click before the game) */
#define WRITE_WAIT_MS	100		/* a period's wait for the card's room,
					   at most: then the thread looks at
					   quit again */
#define JOIN_WAIT_MS	600		/* the release's own bound on the
					   writer: a driver that never returns
					   from the write is left behind, not
					   waited for */
#define DISPLAY_STATE	"/run/x7-display.state"

/* ------------------------------------------------------------ the table */

struct variant {
	const char *file;		/* <action>-<file>.wav */
	const char *name;		/* N_(): its name on the page */
};

static const struct action {
	const char *key;		/* the file's first word, the setting's
					   last: sfx_<key> */
	const char *label, *group;	/* N_() */
	struct variant v[3];
	int nv;
} actions[SFX_COUNT] = {
	/* the tactile palette (tools/sfx/mksfx.py): detents, presses,
	 * switches, plastic and springs */
	[SFX_MOVE] = { "move", N_("Move"), N_("Navigation"),
		{ { "notch", N_("Notch") }, { "pad", N_("Pad") },
		  { "dial", N_("Dial") } }, 3 },
	[SFX_OPEN] = { "open", N_("Open, confirm"), N_("Navigation"),
		{ { "press", N_("Press") }, { "key", N_("Key") },
		  { "clack", N_("Clack") } }, 3 },
	[SFX_BACK] = { "back", N_("Back"), N_("Navigation"),
		{ { "lift", N_("Lift") }, { "key", N_("Key") },
		  { "flick", N_("Flick") } }, 3 },
	[SFX_TAB] = { "tab", N_("Change tab"), N_("Navigation"),
		{ { "slide", N_("Slide") }, { "shutter", N_("Shutter") },
		  { "rocker", N_("Rocker") } }, 3 },
	[SFX_TOGGLE] = { "toggle", N_("Switch"), N_("Navigation"),
		{ { "snap", N_("Snap") }, { "flip", N_("Flip") },
		  { "latch", N_("Latch") } }, 3 },
	[SFX_BUMP] = { "bump", N_("End of a list"), N_("Navigation"),
		{ { "stop", N_("Stop") }, { "rubber", N_("Rubber") },
		  { "block", N_("Block") } }, 3 },
	[SFX_PLUG] = { "plug", N_("Plugged in"), N_("Charger"),
		{ { "chime", N_("Chime") }, { "jack", N_("Jack") } }, 2 },
	[SFX_UNPLUG] = { "unplug", N_("Unplugged"), N_("Charger"),
		{ { "chime", N_("Chime") }, { "jack", N_("Jack") } }, 2 },
	[SFX_PUNCH] = { "punch", N_("Punch"), N_("The R36S in About"),
		{ { "thump", N_("Thump") }, { "knock", N_("Knock") },
		  { "shell", N_("Shell") } }, 3 },
	[SFX_HOP] = { "hop", N_("Jump"), N_("Charge Hop"),
		{ { "spring", N_("Spring") }, { "pop", N_("Pop") },
		  { "twang", N_("Twang") } }, 3 },
	[SFX_SCORE] = { "collect", N_("Collect"), N_("Charge Hop"),
		{ { "coin", N_("Coin") }, { "bell", N_("Bell") },
		  { "chip", N_("Chip") } }, 3 },
	[SFX_CRASH] = { "hit", N_("Hit"), N_("Charge Hop"),
		{ { "bonk", N_("Bonk") }, { "clunk", N_("Clunk") },
		  { "crack", N_("Crack") } }, 3 },
	[SFX_GAMEOVER] = { "gameover", N_("Game over"), N_("Charge Hop"),
		{ { "wind", N_("Wind-down") }, { "spin", N_("Spin") },
		  { "drop", N_("Drop") } }, 3 },
	[SFX_SLIDE] = { "slide", N_("Slide in"), N_("Cartridge"),
		{ { "slot", N_("Slot") }, { "rail", N_("Rail") } }, 2 },
	[SFX_CLICK] = { "click", N_("Click"), N_("Cartridge"),
		{ { "latch", N_("Latch") }, { "seat", N_("Seat") } }, 2 },
};

/* the choices a row shows: the sounds' names, then Off */
static const char *options[SFX_COUNT][4];

const char *sfx_label(int id)
{
	return id >= 0 && id < SFX_COUNT ? actions[id].label : "";
}

const char *sfx_group(int id)
{
	return id >= 0 && id < SFX_COUNT ? actions[id].group : "";
}

const char *const *sfx_options(int id, int *n)
{
	int i;

	if (id < 0 || id >= SFX_COUNT) {
		*n = 0;
		return options[0];
	}
	for (i = 0; i < actions[id].nv; i++)
		options[id][i] = actions[id].v[i].name;
	options[id][i] = N_("Off");
	*n = actions[id].nv + 1;
	return options[id];
}

static void setting_key(char *k, size_t n, int id)
{
	/* i18n: no */	/* a settings key (sfx_move), not text */
	snprintf(k, n, "sfx_%s", actions[id].key);
}

/* the chosen sound: its index, nv for Off; no line (or one this build
 * does not know): the first */
int sfx_choice(int id)
{
	char k[32];
	const char *v;
	int i;

	if (id < 0 || id >= SFX_COUNT)
		return 0;
	setting_key(k, sizeof(k), id);
	v = sysconf_get(k, NULL);
	if (!v)
		return 0;
	if (!strcmp(v, "off"))
		return actions[id].nv;
	for (i = 0; i < actions[id].nv; i++)
		if (!strcmp(v, actions[id].v[i].file))
			return i;
	return 0;
}

int sfx_set_choice(int id, int i)
{
	char k[32];

	if (id < 0 || id >= SFX_COUNT || i < 0 || i > actions[id].nv)
		return -1;
	setting_key(k, sizeof(k), id);
	/* the default is no line, as a settings reset leaves it */
	return sysconf_set(k, i == actions[id].nv ? "off" :
			   i ? actions[id].v[i].file : NULL);
}

int sfx_volume(void)
{
	int v = sysconf_get_int(SFX_VOL_KEY, SFX_VOL_DEFAULT);

	return v < 0 ? 0 : v > 100 ? 100 : v;
}

int sfx_set_volume(int pct)
{
	pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
	/* the default is no line, as a settings reset leaves it */
	if (pct == SFX_VOL_DEFAULT)
		return sysconf_set(SFX_VOL_KEY, NULL);
	return sysconf_set_int(SFX_VOL_KEY, pct);
}

/* ------------------------------------------------- the console's volume */

/* x7-hwmon's volume= in /run/x7-display.state (0..100), read again only
 * when the file changed; -1 when it does not say (no x7-hwmon, the mixer
 * not read yet: then the sounds play, the card's driver keeps the
 * amplifier as the mixer has it) */
static int system_volume(void)
{
	static struct timespec stamp;
	static off_t size = -1;
	static int vol = -1;
	char path[600], line[96];
	struct stat sb;
	FILE *f;

	path_of(path, sizeof(path), DISPLAY_STATE);
	if (stat(path, &sb)) {
		size = -1;
		vol = -1;
		return vol;
	}
	if (sb.st_size == size && sb.st_mtim.tv_sec == stamp.tv_sec &&
	    sb.st_mtim.tv_nsec == stamp.tv_nsec)
		return vol;
	f = fopen(path, "re");
	if (!f)
		return vol;
	vol = -1;
	while (fgets(line, sizeof(line), f))
		if (!strncmp(line, "volume=", 7))
			vol = atoi(line + 7);
	fclose(f);
	stamp = sb.st_mtim;
	size = sb.st_size;
	return vol;
}

int sfx_silent(void)
{
	return system_volume() == 0 || display_in_standby();
}

/* ------------------------------------------------------------- the clips */

struct clip {
	int16_t *s;
	int n;
	int tried;		/* read once, even when it failed */
};

static struct clip clips[SFX_COUNT][3];

static uint32_t le32(const unsigned char *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
	       (uint32_t)p[3] << 24;
}

/* <file>: a RIFF WAVE, PCM 16-bit mono at CLIP_RATE (what mksfx.py
 * writes); anything else is refused */
static int clip_read(struct clip *c, const char *file)
{
	unsigned char h[12], ch[8], fmt[16];
	char path[600];
	FILE *f;
	int ok = 0;

	path_of(path, sizeof(path), file);
	f = fopen(path, "rbe");
	if (!f)
		return -1;
	if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) ||
	    memcmp(h + 8, "WAVE", 4))
		goto out;
	while (fread(ch, 1, 8, f) == 8) {
		uint32_t len = le32(ch + 4);

		if (!memcmp(ch, "fmt ", 4) && len >= 16) {
			if (fread(fmt, 1, 16, f) != 16)
				goto out;
			if (fmt[0] != 1 || fmt[1] || fmt[2] != 1 || fmt[3] ||
			    le32(fmt + 4) != CLIP_RATE || fmt[14] != 16)
				goto out;
			ok = 1;
			if (len > 16 && fseek(f, (long)(len - 16 + (len & 1)),
					     SEEK_CUR))
				goto out;
		} else if (!memcmp(ch, "data", 4) && ok) {
			int n = (int)(len / 2), i;

			if (n <= 0 || n > CLIP_MAX)
				goto out;
			c->s = malloc((size_t)n * sizeof(*c->s));
			if (!c->s || fread(c->s, 2, (size_t)n, f) != (size_t)n) {
				free(c->s);
				c->s = NULL;
				goto out;
			}
			/* the file is little-endian: each sample made
			 * from its two bytes, whatever the CPU's order */
			for (i = 0; i < n; i++) {
				const unsigned char *b = (unsigned char *)&c->s[i];

				c->s[i] = (int16_t)(b[0] | b[1] << 8);
			}
			c->n = n;
			fclose(f);
			return 0;
		} else if (fseek(f, (long)(len + (len & 1)), SEEK_CUR)) {
			goto out;
		}
	}
out:
	fclose(f);
	return -1;
}

static const struct clip *clip_of(int id, int v)
{
	struct clip *c = &clips[id][v];
	char file[96];

	if (!c->tried) {
		c->tried = 1;
		snprintf(file, sizeof(file), CLIP_DIR "/%s-%s.wav",
			 actions[id].key, actions[id].v[v].file);
		if (clip_read(c, file))
			fprintf(stderr, "x7-frontend: no sound %s\n", file);
	}
	return c->s ? c : NULL;
}

/* ------------------------------------------------------------- the mixer */

struct voice {
	const int16_t *s;
	int n;
	uint32_t pos;		/* 16.16, in the clip's samples */
	int gain;		/* of 32768 */
	long long started;	/* now_ms() then */
};

static struct voice voices[VOICES];
/* sfx_release() was last: a game or an app may hold the card (the
 * in-game menu runs then, and stays silent), until the next sfx_turn() */
static int held;
static uint32_t step;		/* 16.16: clip samples per output frame */
static int out_ch = 2;		/* the card's channels (the same sound) */
static unsigned played;		/* sounds started, ever (sfx_turn()) */
/* frames of silence still to go before the voices: the speaker amp is
 * switched on only when the card starts (the kernel's nzeus-r36s-audio:
 * L19 at TRIGGER_START, off at STOP) and takes a while to come up; what
 * plays in that while is lost, all of a 25 ms tick */
static long preroll;

static int voices_on(void)
{
	int i;

	for (i = 0; i < VOICES; i++)
		if (voices[i].s)
			return 1;
	return 0;
}

/* the pre-roll, ms: the setting as the main thread last read it (the
 * thread does not read the settings) */
static int preroll_ms = SFX_PREROLL_MS;

static void preroll_read(void)
{
	int ms = sysconf_get_int(SFX_PREROLL_KEY, SFX_PREROLL_MS);

	preroll_ms = ms < 0 ? 0 : ms > 500 ? 500 : ms;
}

/* the pre-roll for a card that starts now, in frames at rate */
static long preroll_frames(int rate)
{
	return (long)preroll_ms * rate / 1000;
}

/* frames into out (out_ch interleaved), the voices that end let go; the
 * clips resampled to the card's rate (linear) */
static void mix(int16_t *out, int frames)
{
	int f, i, c;

	if (!preroll && !voices_on()) {
		memset(out, 0, (size_t)frames * (size_t)out_ch * sizeof(*out));
		return;
	}
	for (f = 0; f < frames; f++) {
		int32_t acc = 0;

		if (preroll > 0) {	/* the amp coming up: the voices wait */
			preroll--;
			for (c = 0; c < out_ch; c++)
				*out++ = 0;
			continue;
		}
		for (i = 0; i < VOICES; i++) {
			struct voice *v = &voices[i];
			int k, a, b;

			if (!v->s)
				continue;
			k = (int)(v->pos >> 16);
			if (k >= v->n) {
				v->s = NULL;
				continue;
			}
			a = v->s[k];
			b = k + 1 < v->n ? v->s[k + 1] : 0;
			a += (int)(((int64_t)(b - a) * (v->pos & 0xFFFF)) >> 16);
			acc += (a * v->gain) >> 15;
			v->pos += step;
		}
		acc = acc > 32767 ? 32767 : acc < -32768 ? -32768 : acc;
		for (c = 0; c < out_ch; c++)
			*out++ = (int16_t)acc;
	}
}

/* the button's own sound, started this same instant, gives way to the
 * Sound page's preview (and to its silence, for Off) */
static void voices_hush(long long now)
{
	int i;

	for (i = 0; i < VOICES; i++)
		if (voices[i].s && voices[i].started == now)
			voices[i].s = NULL;
}

static void voice_start(const struct clip *c, int gain, int replace)
{
	long long now = now_ms();
	int i, slot = 0;

	if (replace)
		voices_hush(now);
	for (i = 0; i < VOICES; i++) {
		if (!voices[i].s) {
			slot = i;
			break;
		}
		if (voices[i].started < voices[slot].started)
			slot = i;	/* all busy: the oldest goes */
	}
	voices[slot].s = c->s;
	voices[slot].n = c->n;
	voices[slot].pos = 0;
	voices[slot].gain = gain;
	voices[slot].started = now;
}

/* ------------------------------------------------- the card (or the file) */

#ifdef X7_HEADLESS
/* The test build: no card, no thread. Everything the card would have
 * played is mixed on the virtual clock, up to now_ms() each time a sound
 * starts or a turn ends, and written to X7FE_SFX_OUT (16-bit stereo WAV at
 * 44.1 kHz, the header kept whole as it goes). */
static FILE *wav;
static long long wav_frames;	/* mixed so far */
static int dev_open;		/* "the card is open" (for the lines) */
static long long active_at;	/* the last time something sounded */
/* what the mixing cost: the frames mixed while something sounded, and the
 * CPU time it took (the line at a release and at the end) */
static long long cost_frames, cost_ns;

static void cost_say(void)
{
	/* said once: a release and the exit (and a game's child, a copy of
	 * us until its exec) would each say it again */
	if (cost_frames)
		fprintf(stderr, "x7fe: sfx mixed %lld ms of sound in %.3f ms "
			"CPU\n", cost_frames * 10 / 441,
			(double)cost_ns / 1e6);
	cost_frames = cost_ns = 0;
}

static void wav_header(void)
{
	unsigned char h[44] = "RIFF....WAVEfmt ";
	uint32_t data = (uint32_t)(wav_frames * 4), v[] = {
		36 + data, 16, 1 | 2u << 16, 44100, 44100 * 4, 4 | 16u << 16,
	};
	int i;

	for (i = 0; i < 4; i++) {
		h[4 + i] = (unsigned char)(v[0] >> (8 * i));
		h[16 + i] = (unsigned char)(v[1] >> (8 * i));
		h[20 + i] = (unsigned char)(v[2] >> (8 * i));
		h[24 + i] = (unsigned char)(v[3] >> (8 * i));
		h[28 + i] = (unsigned char)(v[4] >> (8 * i));
		h[32 + i] = (unsigned char)(v[5] >> (8 * i));
		h[40 + i] = (unsigned char)(data >> (8 * i));
	}
	memcpy(h + 36, "data", 4);
	fseek(wav, 0, SEEK_SET);
	fwrite(h, 1, 44, wav);
	fseek(wav, 0, SEEK_END);
}

static pid_t wav_owner;		/* the frontend, not a game's child */
static void advance(void);

/* the end: what still sounds mixed into the file, the cost said */
static void at_exit(void)
{
	if (getpid() != wav_owner)
		return;
	advance();
	cost_say();
}

static void advance(void)
{
	static int opened;
	long long to = now_ms() * 441 / 10;
	int16_t buf[512 * 2];

	if (!opened) {
		const char *p = getenv("X7FE_SFX_OUT");

		opened = 1;
		wav_owner = getpid();
		atexit(at_exit);
		step = (uint32_t)(((uint64_t)CLIP_RATE << 16) / 44100);
		wav = p ? fopen(p, "wbe") : NULL;
		wav_frames = to;	/* the file starts now */
		if (wav) {
			wav_frames = 0;
			wav_header();
			while (wav_frames < to) {	/* the silence before */
				int n = to - wav_frames > 512 ? 512 :
					(int)(to - wav_frames);

				memset(buf, 0, sizeof(buf));
				fwrite(buf, 4, (size_t)n, wav);
				wav_frames += n;
			}
		}
	}
	while (wav_frames < to) {
		int n = to - wav_frames > 512 ? 512 : (int)(to - wav_frames);
		int on = 0, i;
		struct timespec t0, t1;

		for (i = 0; i < VOICES; i++)
			on |= voices[i].s != NULL;
		if (on)
			clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t0);
		mix(buf, n);
		if (on) {
			clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t1);
			cost_ns += (t1.tv_sec - t0.tv_sec) * 1000000000LL +
				   (t1.tv_nsec - t0.tv_nsec);
			cost_frames += n;
		}
		if (wav)
			fwrite(buf, 4, (size_t)n, wav);
		wav_frames += n;
		if (voices_on() || preroll)
			active_at = now_ms();
	}
	if (wav) {
		wav_header();
		fflush(wav);
	}
	/* quiet for a while: the card closes (the amp goes off) */
	if (dev_open && !voices_on() && !preroll &&
	    now_ms() - active_at >= IDLE_MS) {
		dev_open = 0;
		fprintf(stderr, "x7fe: t=%lld ms: sfx close idle\n", now_ms());
	}
}

/* the sound starts; the ms of pre-roll before it is heard */
static int card_start(const struct clip *c, int gain, int replace)
{
	advance();
	preroll_read();
	if (!dev_open) {
		dev_open = 1;
		preroll = preroll_frames(44100);
		fprintf(stderr, "x7fe: t=%lld ms: sfx open cold pre-roll=%ld "
			"ms\n", now_ms(), preroll * 1000 / 44100);
	}
	voice_start(c, gain, replace);
	active_at = now_ms();
	played++;
	return (int)(preroll * 1000 / 44100);
}

void sfx_release(void)
{
	long long t = now_ms();
	int16_t buf[64 * 2];
	long n = 0, most = RELEASE_WAIT_MS * 441L / 10;

	held = 1;
	advance();
	/* what still plays (the cartridge's click) to its end, at most
	 * RELEASE_WAIT_MS: on the console the release waits for it */
	while (dev_open && (voices_on() || preroll) && n < most) {
		mix(buf, 64);
		if (wav)
			fwrite(buf, 4, 64, wav);
		wav_frames += 64;
		n += 64;
	}
	if (n) {
		if (wav) {
			wav_header();
			fflush(wav);
		}
		fprintf(stderr, "x7fe: t=%lld ms: sfx release waited %ld ms "
			"for the sound playing\n", t, n * 10 / 441);
	}
	memset(voices, 0, sizeof(voices));
	preroll = 0;
	if (dev_open)
		fprintf(stderr, "x7fe: t=%lld ms: sfx release\n", t);
	dev_open = 0;
	cost_say();
}

static void card_hush(void)
{
	advance();
	voices_hush(now_ms());
	fprintf(stderr, "x7fe: t=%lld ms: sfx hush\n", now_ms());
}

static void card_turn(void)
{
	advance();
}
#else
/* The console: /dev/snd/pcmC0D0p (X7FE_PCM another), 16-bit stereo at
 * 44.1 or 48 kHz (the card has no other: etc/asound.conf), periods of
 * about 512 frames, three of them: some 35 ms from a mix to the speaker.
 *
 * The speaker amp is on only while the card plays (the kernel's
 * nzeus-r36s-audio switches L19 with the stream) and needs a while to come
 * up: a card started for each sound lost the short ones whole (the move
 * tick, the click) and the start of the others. So once a sound opens the
 * card it keeps playing - silence between the sounds - until IDLE_MS after
 * the last one, then closes; and each time it starts (a cold open, after
 * an underrun) the voices wait for a pre-roll of silence. While it plays
 * the thread wakes once a period (86 times a second) to write 2 KB.
 *
 * The thread asks for real-time priority (SCHED_FIFO, low): the frame
 * loop's heaviest frames (the launch's stage) must not keep it from
 * writing in time. It waits for the card's room between periods, a little
 * at a time (WRITE_WAIT_MS), so that a wedge in the driver cannot hold it
 * for ever: sfx_release() stops it, and the game waits for that.
 *
 * The log, once each: the open (or why it failed), the format the card
 * took and the pre-roll assumed, a refused priority, a failed write; and
 * after the first playing stretch, or one with underruns (ten at most),
 * how long it played, its underruns and the thread's CPU time. */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static pthread_t thread;
static int thread_on;
/* the writer is done (sfx_release() waits for this, with a bound, not for
 * the thread: pthread_join() has none) */
static pthread_mutex_t done_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t done_cv = PTHREAD_COND_INITIALIZER;
static int thread_done;
/* read by the thread's bounded write without mu (it must see the release's
 * stop even while the card has no room) */
static volatile int quit;
static int fd = -1, card_rate = 44100;
static unsigned long period, buffer;
static int open_err;		/* the errno of the open last said */
static int said_format, said_prio, said_write, stretches_said;
#define XRUN_MAX	50	/* underruns in one stretch: the card is
				   given up (the thread must never spin) */

static long long mono_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static long long thread_ns(void)
{
	struct timespec t;

	clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
	return t.tv_sec * 1000000000LL + t.tv_nsec;
}

static struct snd_mask *hp_mask(struct snd_pcm_hw_params *p, int n)
{
	return &p->masks[n - SNDRV_PCM_HW_PARAM_FIRST_MASK];
}

static struct snd_interval *hp_int(struct snd_pcm_hw_params *p, int n)
{
	return &p->intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
}

static void hp_init(struct snd_pcm_hw_params *p)
{
	int n;

	memset(p, 0, sizeof(*p));
	for (n = SNDRV_PCM_HW_PARAM_FIRST_MASK;
	     n <= SNDRV_PCM_HW_PARAM_LAST_MASK; n++)
		memset(hp_mask(p, n)->bits, 0xff, sizeof(hp_mask(p, n)->bits));
	for (n = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL;
	     n <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; n++) {
		hp_int(p, n)->min = 0;
		hp_int(p, n)->max = UINT_MAX;
	}
	p->rmask = ~0U;
	p->cmask = 0;
	p->info = ~0U;
}

static void hp_set_mask(struct snd_pcm_hw_params *p, int n, unsigned bit)
{
	struct snd_mask *m = hp_mask(p, n);

	memset(m->bits, 0, sizeof(m->bits));
	m->bits[bit >> 5] |= 1u << (bit & 31);
}

static void hp_set(struct snd_pcm_hw_params *p, int n, unsigned lo,
		   unsigned hi)
{
	struct snd_interval *i = hp_int(p, n);

	i->min = lo;
	i->max = hi;
	i->integer = 1;
}

/* the card's format: 0 ok */
static int card_params(int rate, int ch, int exact)
{
	struct snd_pcm_hw_params hw;
	struct snd_pcm_sw_params sw;

	hp_init(&hw);
	hp_set_mask(&hw, SNDRV_PCM_HW_PARAM_ACCESS,
		    SNDRV_PCM_ACCESS_RW_INTERLEAVED);
	hp_set_mask(&hw, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
	hp_set_mask(&hw, SNDRV_PCM_HW_PARAM_SUBFORMAT,
		    SNDRV_PCM_SUBFORMAT_STD);
	hp_set(&hw, SNDRV_PCM_HW_PARAM_SAMPLE_BITS, 16, 16);
	hp_set(&hw, SNDRV_PCM_HW_PARAM_FRAME_BITS, 16u * ch, 16u * ch);
	hp_set(&hw, SNDRV_PCM_HW_PARAM_CHANNELS, ch, ch);
	hp_set(&hw, SNDRV_PCM_HW_PARAM_RATE, rate, rate);
	if (exact) {
		hp_set(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, 512, 512);
		hp_set(&hw, SNDRV_PCM_HW_PARAM_PERIODS, 3, 3);
	} else {
		hp_set(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE, 256, 2048);
		hp_set(&hw, SNDRV_PCM_HW_PARAM_PERIODS, 2, 4);
	}
	if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hw))
		return -1;
	period = hp_int(&hw, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->min;
	buffer = hp_int(&hw, SNDRV_PCM_HW_PARAM_BUFFER_SIZE)->min;
	if (!period || period > 4096 || buffer < period)
		return -1;
	memset(&sw, 0, sizeof(sw));
	sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
	sw.period_step = 1;
	sw.avail_min = period;
	sw.start_threshold = period;	/* it plays from the first period */
	sw.stop_threshold = buffer;
	sw.boundary = buffer;
	while (sw.boundary * 2 <= (unsigned long)INT_MAX - buffer)
		sw.boundary *= 2;
	if (ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw))
		return -1;
	out_ch = ch;
	card_rate = rate;
	step = (uint32_t)(((uint64_t)CLIP_RATE << 16) / (unsigned)rate);
	return 0;
}

/* open and set up the card: 0 ok. Not waiting for it: a card someone
 * else holds is busy, and that sound is not played */
static int card_open(int pms)
{
	static const int rates[] = { 44100, 48000 }, chans[] = { 2, 1 };
	const char *dev = getenv("X7FE_PCM");
	int r, c, exact;

	dev = dev ? dev : "/dev/snd/pcmC0D0p";
	fd = open(dev, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		if (errno != open_err)
			fprintf(stderr, "x7-frontend: sfx: %s: %s (no sound "
				"until it opens)\n", dev, strerror(errno));
		open_err = errno;
		return -1;
	}
	if (open_err)
		fprintf(stderr, "x7-frontend: sfx: %s opens again\n", dev);
	open_err = 0;
	/* not waiting for room in the write either: card_write() polls for
	 * it, a little at a time, so that the thread can stop (a card that
	 * is wedged must not keep a game from starting) */
	for (exact = 1; exact >= 0; exact--)
		for (c = 0; c < N(chans); c++)
			for (r = 0; r < N(rates); r++) {
				if (card_params(rates[r], chans[c], exact))
					continue;
				if (!said_format)
					fprintf(stderr, "x7-frontend: sfx: %s: "
						"%d Hz, %d ch, period %lu, "
						"buffer %lu frames (%s); "
						"pre-roll %d ms for the "
						"speaker amp (on only while "
						"the card plays), kept "
						"playing %d ms after a sound\n",
						dev, card_rate, out_ch, period,
						buffer, exact ? "as asked" :
						"the card's choice", pms,
						IDLE_MS);
				said_format = 1;
				return 0;
			}
	fprintf(stderr, "x7-frontend: sfx: %s takes none of our formats (no "
		"sound)\n", dev);
	close(fd);
	fd = -1;
	open_err = -1;
	return -1;
}

static void card_close(void)
{
	if (fd < 0)
		return;
	ioctl(fd, SNDRV_PCM_IOCTL_DROP);
	close(fd);
	fd = -1;
}

/* a period to the card: 0 written, 1 an underrun (the card ran dry and
 * stopped: it is started again, with a pre-roll), -1 failed, 2 no room
 * within WRITE_WAIT_MS (the caller looks at quit and comes back).
 *
 * The card's fd is non-blocking: a blocking write ioctl does not return
 * while the card has no room, so nothing would ever look at quit again (a
 * wedged driver held the release, and with it the game's start, for ever).
 * A little room is waited for at a time, and only for so long.
 *
 * A non-blocking ALSA write need not take the whole period: when the room
 * is smaller than the request it takes what there is, says how much in
 * x.result, and returns 0. Taking that as the whole period left the rest
 * out of the stream (a few frames of every period: short menu sounds
 * chopped and rough), so the rest is written from where the last part
 * ended, until the whole period is in. A success that carried nothing is
 * a failure, not a reason to spin. If the wait runs out mid-period (a
 * card that took a part and then stopped taking more) the rest of the
 * period cannot be waited for: the deadline holds, 2 is returned, and the
 * caller drops the rest of that one period. */
static int card_write(const int16_t *buf, unsigned long frames)
{
	struct snd_xferi x;
	struct pollfd p = { .fd = fd, .events = POLLOUT };
	long long end = mono_ms() + WRITE_WAIT_MS;

	while (frames) {
		memset(&x, 0, sizeof(x));
		x.buf = (void *)buf;
		x.frames = frames;
		if (!ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x)) {
			if (x.result <= 0 ||
			    (unsigned long)x.result > frames) {
				errno = EIO;
				return -1;
			}
			buf += (unsigned long)x.result * out_ch;
			frames -= (unsigned long)x.result;
			continue;
		}
		if (errno == EPIPE || errno == EBADFD)
			return 1;
		if (errno != EAGAIN && errno != EINTR && errno != EWOULDBLOCK)
			return -1;
		if (quit || mono_ms() >= end)
			return 2;
		p.revents = 0;
		poll(&p, 1, 10);
	}
	return 0;
}

/* a playing stretch ends: said for the first one and those that had
 * underruns (ten at most) */
static void stretch_end(long long since, long long cpu0, int xruns)
{
	long long ms = mono_ms() - since;
	double cpu = (double)(thread_ns() - cpu0) / 1e6;

	if ((stretches_said && !xruns) || stretches_said >= 10)
		return;
	stretches_said++;
	fprintf(stderr, "x7-frontend: sfx: played %.1f s, %d underruns, "
		"%.1f ms CPU (%.2f %%)%s\n", (double)ms / 1000.0, xruns, cpu,
		ms > 0 ? 100.0 * cpu / (double)ms : 0.0,
		xruns ? ": the sound thread was late; each underrun restarts "
		"the card and the amp" : "");
}

static void *player(void *arg)
{
	static int16_t buf[4096 * 2];
	long long active = 0, since = 0, cpu0 = 0;
	int running = 0, xruns = 0, rc;

	(void)arg;
	pthread_mutex_lock(&mu);
	while (!quit) {
		if (fd < 0) {
			int ok, pms = preroll_ms;

			if (!voices_on()) {
				pthread_cond_wait(&cv, &mu);
				continue;
			}
			pthread_mutex_unlock(&mu);
			ok = card_open(pms) == 0;
			pthread_mutex_lock(&mu);
			if (!ok) {
				memset(voices, 0, sizeof(voices));
				continue;
			}
			running = 0;
			xruns = 0;
			since = active = mono_ms();
			cpu0 = thread_ns();
		}
		if (!running) {
			/* (again) from the start: the amp comes up */
			if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) || xruns > XRUN_MAX) {
				if (!said_write)
					fprintf(stderr, "x7-frontend: sfx: the "
						"card will not start (%s, %d "
						"underruns): closed\n",
						strerror(errno), xruns);
				said_write = 1;
				stretch_end(since, cpu0, xruns);
				card_close();
				memset(voices, 0, sizeof(voices));
				continue;
			}
			preroll = preroll_frames(card_rate);
			running = 1;
		}
		if (voices_on() || preroll) {
			active = mono_ms();
		} else if (mono_ms() - active >= IDLE_MS) {
			/* quiet a while: the card closes, the amp goes off */
			stretch_end(since, cpu0, xruns);
			card_close();
			running = 0;
			continue;
		}
		mix(buf, (int)period);
		pthread_mutex_unlock(&mu);
		rc = card_write(buf, period);
		pthread_mutex_lock(&mu);
		if (rc == 2) {
			/* the card had no room for a while: not an
			 * underrun (the period was not fully taken), and
			 * not a reason to spin - the top of the loop looks
			 * at quit, then one more period is tried */
		} else if (rc > 0) {
			xruns++;
			running = 0;
		} else if (rc < 0) {
			if (!said_write)
				fprintf(stderr, "x7-frontend: sfx: a write "
					"failed (%s): closed\n",
					strerror(errno));
			said_write = 1;
			stretch_end(since, cpu0, xruns);
			card_close();
			running = 0;
			memset(voices, 0, sizeof(voices));
		}
	}
	if (fd >= 0)
		stretch_end(since, cpu0, xruns);	/* sfx_release() closes */
	/* it is out of the loop: whatever it was in, it is done now - said
	 * before mu goes. card_start() takes mu and then reads thread_done:
	 * released first, a refill in between would see done == 0 with
	 * thread_on still 1, queue its sound to this thread that is leaving,
	 * and neither reap it nor start another (the sound lost until the
	 * next one). Ordered mu then done_mu, as card_start() takes them */
	pthread_mutex_lock(&done_mu);
	thread_done = 1;
	pthread_cond_broadcast(&done_cv);
	pthread_mutex_unlock(&done_mu);
	pthread_mutex_unlock(&mu);
	return NULL;
}

static int card_start(const struct clip *c, int gain, int replace)
{
	pthread_mutex_lock(&mu);
	preroll_read();		/* here: the thread reads it under mu */
	/* a writer left behind by a timed-out sfx_release() may have
	 * stopped since (its wedged write returned while the game ran,
	 * and the frontend goes on after it: launch.c forks and waits):
	 * reap it before deciding there is none to start, or every sound
	 * from here on queues to a dead thread with quit still set. It
	 * sets thread_done (under done_mu) as its last act and touches
	 * nothing of the card's after that, so the join and the close
	 * here are safe; a writer
	 * still wedged is not done and stays the only one (the player's
	 * buffer is static: a second writer would share it) */
	if (thread_on) {
		int done;

		pthread_mutex_lock(&done_mu);
		done = thread_done;
		pthread_mutex_unlock(&done_mu);
		if (done) {
			pthread_join(thread, NULL);
			thread_on = 0;
			card_close();
		}
	}
	if (!thread_on) {
		pthread_attr_t at;
		struct sched_param sp = { .sched_priority = 10 };
		int err;

		quit = 0;
		pthread_mutex_lock(&done_mu);
		thread_done = 0;
		pthread_mutex_unlock(&done_mu);
		pthread_attr_init(&at);
		pthread_attr_setinheritsched(&at, PTHREAD_EXPLICIT_SCHED);
		pthread_attr_setschedpolicy(&at, SCHED_FIFO);
		pthread_attr_setschedparam(&at, &sp);
		err = pthread_create(&thread, &at, player, NULL);
		pthread_attr_destroy(&at);
		if (err) {
			if (!said_prio)
				fprintf(stderr, "x7-frontend: sfx: no real-"
					"time priority for the sound thread "
					"(%s): a busy frame may make it "
					"late\n", strerror(err));
			said_prio = 1;
			err = pthread_create(&thread, NULL, player, NULL);
		}
		if (err) {
			pthread_mutex_unlock(&mu);
			return 0;
		}
		thread_on = 1;
	}
	voice_start(c, gain, replace);
	played++;
	pthread_cond_signal(&cv);
	pthread_mutex_unlock(&mu);
	return 0;
}

void sfx_release(void)
{
	long long until = mono_ms() + RELEASE_WAIT_MS, left;

	held = 1;
	pthread_mutex_lock(&mu);
	if (!thread_on) {
		pthread_mutex_unlock(&mu);
		return;
	}
	/* what still plays (the cartridge's click) to its end and out of
	 * the card's buffer, at most RELEASE_WAIT_MS in all */
	if (fd >= 0 && (voices_on() || preroll)) {
		while (fd >= 0 && (voices_on() || preroll) &&
		       mono_ms() < until) {
			pthread_mutex_unlock(&mu);
			usleep(5000);
			pthread_mutex_lock(&mu);
		}
		left = until - mono_ms();
		if (card_rate > 0 && (long long)buffer * 1000 / card_rate < left)
			left = (long long)buffer * 1000 / card_rate;
		if (left > 0) {
			pthread_mutex_unlock(&mu);
			usleep((useconds_t)left * 1000);
			pthread_mutex_lock(&mu);
		}
	}
	quit = 1;
	memset(voices, 0, sizeof(voices));
	preroll = 0;
	pthread_cond_signal(&cv);
	pthread_mutex_unlock(&mu);
	/* The writer sees quit within one write's wait (WRITE_WAIT_MS), so
	 * waiting for it to be done is bounded too - but not by
	 * pthread_join(), which has no bound at all: a driver that never
	 * returns from the write ioctl would keep the frontend from starting
	 * the game. After JOIN_WAIT_MS the thread is left where it is, with
	 * the card's fd (closing it here would pull it out from under the
	 * thread); the frontend goes on when the game returns (launch.c
	 * forks and waits), and card_start() reaps the writer if it has
	 * stopped by then: until it has, no sound plays */
	{
		struct timespec ts;
		int done;

		clock_gettime(CLOCK_REALTIME, &ts);
		ts.tv_sec += JOIN_WAIT_MS / 1000;
		ts.tv_nsec += (long)(JOIN_WAIT_MS % 1000) * 1000000L;
		if (ts.tv_nsec >= 1000000000L) {
			ts.tv_sec++;
			ts.tv_nsec -= 1000000000L;
		}
		pthread_mutex_lock(&done_mu);
		while (!thread_done) {
			/* ETIMEDOUT, or nothing left to wait with */
			if (pthread_cond_timedwait(&done_cv, &done_mu, &ts))
				break;
		}
		done = thread_done;
		pthread_mutex_unlock(&done_mu);
		if (!done) {
			fprintf(stderr, "x7-frontend: sfx: the sound thread did "
				"not stop in %d ms (the card's driver): left "
				"to it\n", JOIN_WAIT_MS);
			return;
		}
	}
	pthread_join(thread, NULL);	/* done: this is at once */
	thread_on = 0;
	card_close();
}

static void card_hush(void)
{
	pthread_mutex_lock(&mu);
	voices_hush(now_ms());
	pthread_mutex_unlock(&mu);
}

static void card_turn(void)
{
}
#endif

/* -------------------------------------------------------------- playing */

static void start(int id, int replace)
{
	const struct clip *c;
	int ch, vol, wait;

	if (id < 0 || id >= SFX_COUNT)
		return;
	card_turn();	/* the test build's file: up to now, even for silence */
	if (held) {
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: t=%lld ms: sfx %s held\n", now_ms(),
			actions[id].key);
#endif
		return;
	}
	ch = sfx_choice(id);
	vol = sfx_volume();
	if (ch >= actions[id].nv || vol <= 0) {
		/* Off (or no volume) previewed: the button's own sound hushed
		 * too, the choice is heard as silence */
		if (replace)
			card_hush();
		return;
	}
	if (sfx_silent()) {
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: t=%lld ms: sfx %s silent\n", now_ms(),
			actions[id].key);
#endif
		return;
	}
	c = clip_of(id, ch);
	if (!c)
		return;
	/* the volume's square: a step of the slider sounds like one */
	wait = card_start(c, vol * vol * 32768 / 10000, replace);
#ifdef X7_HEADLESS
	/* at: when it is heard (after the pre-roll of a card that starts) */
	fprintf(stderr, "x7fe: t=%lld ms: sfx %s-%s vol=%d at=%lld%s\n",
		now_ms(), actions[id].key, actions[id].v[ch].file, vol,
		now_ms() + wait, replace ? " preview" : "");
#else
	(void)wait;
#endif
}

void sfx_play(int id)
{
	start(id, 0);
}

void sfx_preview(int id)
{
	start(id, 1);
}

/* ---------------------------------------------------------- the buttons */

static struct {
	int valid, state, sel_sys, sel_game, panel, ui, kbd, tab, depth;
	float st, gt;
	unsigned played;
} kb;

void sfx_key_begin(void)
{
	kb.valid = 1;
	kb.state = state;
	kb.sel_sys = sel_sys;
	kb.sel_game = sel_game;
	kb.panel = panel;
	kb.ui = ui_seq;
	kb.kbd = kbd_seq();
	kb.tab = nav_tab();
	kb.depth = nav_depth();
	kb.st = scroll_target;
	kb.gt = gscroll_target;
	kb.played = played;
}

static int is_dir(int k)
{
	return k == K_UP || k == K_DOWN || k == K_LEFT || k == K_RIGHT ||
	       k == K_L2 || k == K_R2;
}

/* a page at rest, where a button that changes nothing has hit an end */
static int resting(int st)
{
	return st == ST_HOME || st == ST_GAME || st == ST_PAGE ||
	       st == ST_SEARCH;
}

static void key_sound(int k)
{
	int changed;

	changed = state != kb.state || sel_sys != kb.sel_sys ||
		  sel_game != kb.sel_game || panel != kb.panel ||
		  ui_seq != kb.ui || kbd_seq() != kb.kbd ||
		  nav_tab() != kb.tab || nav_depth() != kb.depth ||
		  scroll_target != kb.st || gscroll_target != kb.gt;
	if (!changed) {
		if (is_dir(k) && resting(state))
			sfx_play(SFX_BUMP);
		return;
	}
	if (k == K_L1 || k == K_R1)
		sfx_play(state == ST_SLIDE || nav_tab() != kb.tab ?
			 SFX_TAB : SFX_MOVE);
	else if (k == K_B)
		sfx_play(SFX_BACK);
	else if (kb.state == ST_SEARCH && state == ST_SEARCH)
		sfx_play(SFX_MOVE);	/* the keyboard types: a tick */
	else if (k == K_A || k == K_START || k == K_X || k == K_SELECT ||
		 k == K_Y)
		sfx_play(SFX_OPEN);
	else
		sfx_play(SFX_MOVE);
}

/* the charger plugged in or pulled out since the last look (the first
 * look only learns how it is) */
static void charger_watch(void)
{
	static long long next;
	static int was = -1;
	long long now = now_ms();
	int pct, charging, charger;

	if (now < next)
		return;
	next = now + CHARGER_MS;
	if (!battery_from_state(&pct, &charging, &charger) || charger < 0)
		return;
	if (was >= 0 && charger != was)
		sfx_play(charger ? SFX_PLUG : SFX_UNPLUG);
	was = charger;
}

void sfx_turn(int k)
{
	held = 0;	/* the frontend's own loop: no game holds the card */
	if (k >= 0 && kb.valid && played == kb.played)
		key_sound(k);
	kb.valid = 0;
	charger_watch();
	card_turn();
}

