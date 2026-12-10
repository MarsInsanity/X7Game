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
#include "main.h"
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
	[SFX_MOVE] = { "move", N_("Move"), N_("Navigation"),
		{ { "tick", N_("Tick") }, { "pip", N_("Pip") },
		  { "wood", N_("Wood") } }, 3 },
	[SFX_OPEN] = { "open", N_("Open, confirm"), N_("Navigation"),
		{ { "pop", N_("Pop") }, { "bloop", N_("Bloop") },
		  { "tap", N_("Tap") } }, 3 },
	[SFX_BACK] = { "back", N_("Back"), N_("Navigation"),
		{ { "pop", N_("Pop") }, { "bloop", N_("Bloop") },
		  { "tap", N_("Tap") } }, 3 },
	[SFX_TAB] = { "tab", N_("Change tab"), N_("Navigation"),
		{ { "swish", N_("Swish") }, { "tick", N_("Tick") },
		  { "slide", N_("Slide") } }, 3 },
	[SFX_TOGGLE] = { "toggle", N_("Switch"), N_("Navigation"),
		{ { "snap", N_("Snap") }, { "pip", N_("Pip") },
		  { "click", N_("Click") } }, 3 },
	[SFX_BUMP] = { "bump", N_("End of a list"), N_("Navigation"),
		{ { "thud", N_("Thud") }, { "knock", N_("Knock") },
		  { "tick", N_("Tick") } }, 3 },
	[SFX_PLUG] = { "plug", N_("Plugged in"), N_("Charger"),
		{ { "chime", N_("Chime") }, { "pop", N_("Pop") } }, 2 },
	[SFX_UNPLUG] = { "unplug", N_("Unplugged"), N_("Charger"),
		{ { "chime", N_("Chime") }, { "pop", N_("Pop") } }, 2 },
	[SFX_PUNCH] = { "punch", N_("Punch"), N_("The R36S in About"),
		{ { "thump", N_("Thump") }, { "smack", N_("Smack") },
		  { "boing", N_("Boing") } }, 3 },
	[SFX_HOP] = { "hop", N_("Jump"), N_("Charge Hop"),
		{ { "spring", N_("Spring") }, { "chirp", N_("Chirp") },
		  { "blip", N_("Blip") } }, 3 },
	[SFX_SCORE] = { "collect", N_("Collect"), N_("Charge Hop"),
		{ { "coin", N_("Coin") }, { "sparkle", N_("Sparkle") },
		  { "pip", N_("Pip") } }, 3 },
	[SFX_CRASH] = { "hit", N_("Hit"), N_("Charge Hop"),
		{ { "crunch", N_("Crunch") }, { "bonk", N_("Bonk") },
		  { "thud", N_("Thud") } }, 3 },
	[SFX_GAMEOVER] = { "gameover", N_("Game over"), N_("Charge Hop"),
		{ { "fall", N_("Fall") }, { "tune", N_("Tune") },
		  { "bloop", N_("Bloop") } }, 3 },
	[SFX_SLIDE] = { "slide", N_("Slide in"), N_("Cartridge"),
		{ { "slide", N_("Slide") }, { "glide", N_("Glide") } }, 2 },
	[SFX_CLICK] = { "click", N_("Click"), N_("Cartridge"),
		{ { "click", N_("Click") }, { "snap", N_("Snap") } }, 2 },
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

/* frames into out (out_ch interleaved), the voices that end let go; the
 * clips resampled to the card's rate (linear) */
static void mix(int16_t *out, int frames)
{
	int f, i, c;

	for (f = 0; f < frames; f++) {
		int32_t acc = 0;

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
	}
	if (wav) {
		wav_header();
		fflush(wav);
	}
}

static void card_start(const struct clip *c, int gain, int replace)
{
	advance();
	if (!dev_open) {
		dev_open = 1;
		fprintf(stderr, "x7fe: t=%lld ms: sfx open\n", now_ms());
	}
	voice_start(c, gain, replace);
	played++;
}

void sfx_release(void)
{
	held = 1;
	advance();
	memset(voices, 0, sizeof(voices));
	if (dev_open)
		fprintf(stderr, "x7fe: t=%lld ms: sfx release\n", now_ms());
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
 * about 512 frames, three of them: some 35 ms from a press to the sound.
 * The thread sleeps while nothing plays; a burst of sound ends with the
 * card drained and stopped, so nothing is written while it is quiet. */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static pthread_t thread;
static int thread_on, quit;
static int fd = -1;
static unsigned long period, buffer;
static int busy_said;

static int voices_on(void)
{
	int i;

	for (i = 0; i < VOICES; i++)
		if (voices[i].s)
			return 1;
	return 0;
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
	step = (uint32_t)(((uint64_t)CLIP_RATE << 16) / (unsigned)rate);
	return 0;
}

/* open and set up the card: 0 ok. Not waiting for it: a card a game
 * holds (the in-game menu) is busy, and that sound is not played */
static int card_open(void)
{
	static const int rates[] = { 44100, 48000 }, chans[] = { 2, 1 };
	const char *dev = getenv("X7FE_PCM");
	int r, c, exact, fl;

	fd = open(dev ? dev : "/dev/snd/pcmC0D0p",
		  O_WRONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		if (!busy_said)
			fprintf(stderr, "x7-frontend: no sound: %s\n",
				strerror(errno));
		busy_said = 1;
		return -1;
	}
	busy_said = 0;
	/* writes wait for room (the thread's), the open did not */
	fl = fcntl(fd, F_GETFL);
	if (fl >= 0)
		fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
	for (exact = 1; exact >= 0; exact--)
		for (c = 0; c < N(chans); c++)
			for (r = 0; r < N(rates); r++)
				if (!card_params(rates[r], chans[c], exact))
					return 0;
	fprintf(stderr, "x7-frontend: no sound: the card takes none of our "
		"formats\n");
	close(fd);
	fd = -1;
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

/* a period to the card; an underrun (the card ran dry) starts it again */
static int card_write(const int16_t *buf, unsigned long frames)
{
	struct snd_xferi x;
	int tries;

	for (tries = 0; tries < 2; tries++) {
		memset(&x, 0, sizeof(x));
		x.buf = (void *)buf;
		x.frames = frames;
		if (!ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x))
			return 0;
		if (errno != EPIPE && errno != EBADFD)
			return -1;
		if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE))
			return -1;
	}
	return -1;
}

static void *player(void *arg)
{
	int16_t buf[4096 * 2];
	int running = 0;

	(void)arg;
	pthread_mutex_lock(&mu);
	while (!quit) {
		if (!voices_on()) {
			if (running && fd >= 0) {
				/* the burst is over: let the card play its
				 * last periods, then stop */
				pthread_mutex_unlock(&mu);
				ioctl(fd, SNDRV_PCM_IOCTL_DRAIN);
				pthread_mutex_lock(&mu);
				running = 0;
				continue;
			}
			pthread_cond_wait(&cv, &mu);
			continue;
		}
		if (fd < 0) {
			int ok;

			pthread_mutex_unlock(&mu);
			ok = card_open() == 0;
			pthread_mutex_lock(&mu);
			if (!ok) {
				memset(voices, 0, sizeof(voices));
				continue;
			}
		}
		if (!running) {
			if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE)) {
				card_close();
				memset(voices, 0, sizeof(voices));
				continue;
			}
			running = 1;
		}
		mix(buf, (int)period);
		pthread_mutex_unlock(&mu);
		if (card_write(buf, period)) {
			pthread_mutex_lock(&mu);
			card_close();
			running = 0;
			memset(voices, 0, sizeof(voices));
			continue;
		}
		pthread_mutex_lock(&mu);
	}
	pthread_mutex_unlock(&mu);
	return NULL;
}

static void card_start(const struct clip *c, int gain, int replace)
{
	pthread_mutex_lock(&mu);
	if (!thread_on) {
		quit = 0;
		if (pthread_create(&thread, NULL, player, NULL)) {
			pthread_mutex_unlock(&mu);
			return;
		}
		thread_on = 1;
	}
	voice_start(c, gain, replace);
	played++;
	pthread_cond_signal(&cv);
	pthread_mutex_unlock(&mu);
}

void sfx_release(void)
{
	held = 1;
	pthread_mutex_lock(&mu);
	if (!thread_on) {
		pthread_mutex_unlock(&mu);
		return;
	}
	quit = 1;
	memset(voices, 0, sizeof(voices));
	pthread_cond_signal(&cv);
	pthread_mutex_unlock(&mu);
	pthread_join(thread, NULL);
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
	int ch, vol;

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
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: t=%lld ms: sfx %s-%s vol=%d%s\n", now_ms(),
		actions[id].key, actions[id].v[ch].file, vol,
		replace ? " preview" : "");
#endif
	/* the volume's square: a step of the slider sounds like one */
	card_start(c, vol * vol * 32768 / 10000, replace);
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

