/*
 * fsmeter: a libretro core that loads another core and counts how its
 * frame skip behaves in a real-time RetroArch run, plus the ALSA underruns
 * RetroArch has.
 *
 *   LD_PRELOAD=fsmalsa.so FSM_CORE=/usr/lib/libretro/real_libretro.so \
 *   retroarch ... -L fsmeter.so game
 *
 * Built twice from this file: with -DFSM_ALSA as fsmalsa.so, preloaded, so
 * its snd_pcm_recover()/snd_pcm_writei() wrappers see RetroArch's ALSA
 * calls (RetroArch refuses to start with retro_* functions preloaded);
 * without it as fsmeter.so, which RetroArch runs as the core (-L) and
 * which runs the real core. fsmeter.so finds fsmalsa.so's counters with
 * dlsym(RTLD_DEFAULT).
 * From frame FSM_WARMUP (default 180) on it counts:
 *   - frames run, frames drawn (a picture) and frames repeated (NULL: the
 *     core skipped drawing, or the game did not flip), the longest run of
 *     repeats and how many runs of 1, 2 and 3+ there were
 *   - the audio buffer status RetroArch reports (occupancy, underrun
 *     likely) and the minimum latency the core asks for
 *   - ALSA underruns (-EPIPE from snd_pcm_writei, snd_pcm_recover calls)
 *   - wall time, so frames run per second
 *   - the core's own time per frame (retro_run): average, and how many
 *     frames took longer than a 60 Hz frame (16.68 ms)
 * and prints one "[fsm] ..." line on stderr when the core is unloaded.
 *
 * FSM_INPUT: buttons for player 1, OR'd with the real pad, as the bench
 * runner's X7_BENCH_INPUT items ("from-to/period:keys:len", keys joined
 * with '+'), frames counted from the first retro_run.
 * FSM_SHOTS=f1,f2,... and FSM_SHOT_DIR: the picture at those frames, raw
 * (a 16-byte header: width, height, pitch, format; then the rows).
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>
#include <sys/types.h>
#include "libretro.h"

#ifndef FSM_ALSA
/* --------------------------------------------------------------- the core */

static void *h;
#define CORE_FN(ret, name, args) static ret (*p_##name) args;
CORE_FN(void, retro_set_environment, (retro_environment_t))
CORE_FN(void, retro_set_video_refresh, (retro_video_refresh_t))
CORE_FN(void, retro_set_audio_sample, (retro_audio_sample_t))
CORE_FN(void, retro_set_audio_sample_batch, (retro_audio_sample_batch_t))
CORE_FN(void, retro_set_input_poll, (retro_input_poll_t))
CORE_FN(void, retro_set_input_state, (retro_input_state_t))
CORE_FN(void, retro_init, (void))
CORE_FN(void, retro_deinit, (void))
CORE_FN(unsigned, retro_api_version, (void))
CORE_FN(void, retro_get_system_info, (struct retro_system_info *))
CORE_FN(void, retro_get_system_av_info, (struct retro_system_av_info *))
CORE_FN(void, retro_set_controller_port_device, (unsigned, unsigned))
CORE_FN(void, retro_reset, (void))
CORE_FN(void, retro_run, (void))
CORE_FN(size_t, retro_serialize_size, (void))
CORE_FN(bool, retro_serialize, (void *, size_t))
CORE_FN(bool, retro_unserialize, (const void *, size_t))
CORE_FN(void, retro_cheat_reset, (void))
CORE_FN(void, retro_cheat_set, (unsigned, bool, const char *))
CORE_FN(bool, retro_load_game, (const struct retro_game_info *))
CORE_FN(bool, retro_load_game_special, (unsigned, const struct retro_game_info *, size_t))
CORE_FN(void, retro_unload_game, (void))
CORE_FN(unsigned, retro_get_region, (void))
CORE_FN(void *, retro_get_memory_data, (unsigned))
CORE_FN(size_t, retro_get_memory_size, (unsigned))

static void load_core(void)
{
	const char *path = getenv("FSM_CORE");

	if (h)
		return;
	if (!path || !*path) {
		fprintf(stderr, "[fsm] FSM_CORE is not set\n");
		exit(2);
	}
	h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
	if (!h) {
		fprintf(stderr, "[fsm] %s\n", dlerror());
		exit(2);
	}
#define GET(name) \
	if (!(*(void **)&p_##name = dlsym(h, #name))) { \
		fprintf(stderr, "[fsm] the core has no %s\n", #name); exit(2); }
	GET(retro_set_environment) GET(retro_set_video_refresh)
	GET(retro_set_audio_sample) GET(retro_set_audio_sample_batch)
	GET(retro_set_input_poll) GET(retro_set_input_state)
	GET(retro_init) GET(retro_deinit) GET(retro_api_version)
	GET(retro_get_system_info) GET(retro_get_system_av_info)
	GET(retro_set_controller_port_device) GET(retro_reset) GET(retro_run)
	GET(retro_serialize_size) GET(retro_serialize) GET(retro_unserialize)
	GET(retro_cheat_reset) GET(retro_cheat_set) GET(retro_load_game)
	GET(retro_load_game_special) GET(retro_unload_game)
	GET(retro_get_region) GET(retro_get_memory_data)
	GET(retro_get_memory_size)
}

/* ----------------------------------------------------------------- counts */

static long warmup = 180;
static long runs, drawn, repeats, rep_run, rep_max, rep1, rep2, rep3;
static long st_calls, st_likely, st_occ_sum, st_occ_min = 101;
static unsigned lat_req;
static int counting;
static struct timespec t0;
static double core_s;
static long core_slow;
static long frame_no;		/* retro_run calls so far */
static long changed;		/* drawn frames whose picture differs from the last drawn one */
static uint32_t last_hash;
static unsigned pix_fmt = RETRO_PIXEL_FORMAT_0RGB1555;

/* ---------------------------------------------------------------- input */

struct in_item {
	long from, to, period, len;
	uint16_t keys;
};
static struct in_item input[256];
static int n_input;

static const struct { const char *name; int id; } key_names[] = {
	{ "select", RETRO_DEVICE_ID_JOYPAD_SELECT }, { "start", RETRO_DEVICE_ID_JOYPAD_START },
	{ "up", RETRO_DEVICE_ID_JOYPAD_UP }, { "down", RETRO_DEVICE_ID_JOYPAD_DOWN },
	{ "left", RETRO_DEVICE_ID_JOYPAD_LEFT }, { "right", RETRO_DEVICE_ID_JOYPAD_RIGHT },
	{ "cross", RETRO_DEVICE_ID_JOYPAD_B }, { "circle", RETRO_DEVICE_ID_JOYPAD_A },
	{ "square", RETRO_DEVICE_ID_JOYPAD_Y }, { "triangle", RETRO_DEVICE_ID_JOYPAD_X },
	{ "l1", RETRO_DEVICE_ID_JOYPAD_L }, { "r1", RETRO_DEVICE_ID_JOYPAD_R },
	{ "l2", RETRO_DEVICE_ID_JOYPAD_L2 }, { "r2", RETRO_DEVICE_ID_JOYPAD_R2 },
};

static void in_fail(const char *what, const char *it)
{
	fprintf(stderr, "[fsm] bad FSM_INPUT (%s): %s\n", what, it);
	exit(2);
}

static void input_item(char *it)
{
	struct in_item in = { 0, 0, 0, 6, 0 };
	char *range = it, *keys, *len, *end, *k, *save;

	if (!(keys = strchr(it, ':')))
		in_fail("no ':'", it);
	*keys++ = '\0';
	if ((len = strchr(keys, ':'))) {
		*len++ = '\0';
		in.len = strtol(len, &end, 10);
		if (*end || in.len < 1)
			in_fail("length", len);
	}
	in.from = strtol(range, &end, 10);
	if (end == range || in.from < 0)
		in_fail("frame", range);
	in.to = -1;
	if (*end == '-') {
		range = end + 1;
		in.to = strtol(range, &end, 10);
		if (end == range || in.to <= in.from)
			in_fail("range", range);
	}
	if (*end == '/') {
		range = end + 1;
		in.period = strtol(range, &end, 10);
		if (end == range || in.period < 1)
			in_fail("period", range);
		if (in.to < 0)
			in.to = 0x7fffffffL;
	} else if (in.to < 0) {
		in.to = in.from + in.len;
	}
	if (*end)
		in_fail("frames", range);
	for (k = strtok_r(keys, "+", &save); k; k = strtok_r(NULL, "+", &save)) {
		size_t i;

		for (i = 0; i < sizeof(key_names) / sizeof(key_names[0]); i++)
			if (!strcmp(k, key_names[i].name))
				break;
		if (i == sizeof(key_names) / sizeof(key_names[0]))
			in_fail("key", k);
		in.keys |= 1u << key_names[i].id;
	}
	if (n_input < (int)(sizeof(input) / sizeof(input[0])))
		input[n_input++] = in;
}

static void input_init(void)
{
	const char *v = getenv("FSM_INPUT");
	char *text, *it, *si;

	if (!v || !*v)
		return;
	text = strdup(v);
	for (it = strtok_r(text, ", \t", &si); it; it = strtok_r(NULL, ", \t", &si))
		input_item(it);
	free(text);
}

static uint16_t pad_for(long frame)
{
	uint16_t keys = 0;

	for (int i = 0; i < n_input; i++) {
		const struct in_item *in = &input[i];

		if (frame < in->from || frame >= in->to)
			continue;
		if (in->period && (frame - in->from) % in->period >= in->len)
			continue;
		keys |= in->keys;
	}
	return keys;
}

/* ---------------------------------------------------------- screenshots */

static long shots[32];
static int n_shots;
static const char *shot_dir;

static void shots_init(void)
{
	const char *v = getenv("FSM_SHOTS");
	char *text, *it, *si;

	shot_dir = getenv("FSM_SHOT_DIR");
	if (!v || !*v || !shot_dir)
		return;
	text = strdup(v);
	for (it = strtok_r(text, ",", &si); it && n_shots < 32; it = strtok_r(NULL, ",", &si))
		shots[n_shots++] = atol(it);
	free(text);
}

static void shot(const void *data, unsigned w, unsigned hgt, size_t pitch)
{
	char path[512];
	uint32_t hd[4] = { w, hgt, (uint32_t)pitch, pix_fmt };
	FILE *f;

	for (int i = 0; i < n_shots; i++) {
		if (shots[i] != frame_no)
			continue;
		snprintf(path, sizeof(path), "%s/shot-%06ld.raw", shot_dir, frame_no);
		if ((f = fopen(path, "wb"))) {
			fwrite(hd, sizeof(hd), 1, f);
			for (unsigned y = 0; y < hgt; y++)
				fwrite((const char *)data + y * pitch, 1, w * (pix_fmt == RETRO_PIXEL_FORMAT_XRGB8888 ? 4 : 2), f);
			fclose(f);
		}
	}
}

static double now_s(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)(t.tv_sec - t0.tv_sec) + (double)(t.tv_nsec - t0.tv_nsec) / 1e9;
}

static void end_rep_run(void)
{
	if (!rep_run)
		return;
	if (rep_run > rep_max)
		rep_max = rep_run;
	if (rep_run == 1)
		rep1++;
	else if (rep_run == 2)
		rep2++;
	else
		rep3++;
	rep_run = 0;
}

/* ------------------------------------------------- RetroArch's callbacks */

static retro_environment_t ra_env;
static retro_video_refresh_t ra_video;
static retro_input_state_t ra_input;
static retro_audio_buffer_status_callback_t core_buf_cb;

static void my_buf_cb(bool active, unsigned occupancy, bool underrun_likely)
{
	if (counting && active) {
		st_calls++;
		st_occ_sum += occupancy;
		if ((long)occupancy < st_occ_min)
			st_occ_min = occupancy;
		if (underrun_likely)
			st_likely++;
	}
	if (core_buf_cb)
		core_buf_cb(active, occupancy, underrun_likely);
}

static bool my_env(unsigned cmd, void *data)
{
	switch (cmd & ~RETRO_ENVIRONMENT_EXPERIMENTAL) {
	case RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK:
		if (data) {
			struct retro_audio_buffer_status_callback mine;
			core_buf_cb = ((struct retro_audio_buffer_status_callback *)data)->callback;
			mine.callback = my_buf_cb;
			return ra_env(cmd, &mine);
		}
		core_buf_cb = NULL;
		return ra_env(cmd, data);
	case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY:
		if (data)
			lat_req = *(const unsigned *)data;
		return ra_env(cmd, data);
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		if (data && ra_env(cmd, data)) {
			pix_fmt = *(const unsigned *)data;
			return true;
		}
		return false;
	default:
		return ra_env(cmd, data);
	}
}

static void my_video(const void *data, unsigned w, unsigned hgt, size_t pitch)
{
	if (data && n_shots)
		shot(data, w, hgt, pitch);
	if (counting) {
		if (data) {
			/* a sparse hash: every 4th row, every 8th pixel */
			uint32_t hs = 2166136261u;
			unsigned bpp = pix_fmt == RETRO_PIXEL_FORMAT_XRGB8888 ? 4 : 2;

			for (unsigned y = 0; y < hgt; y += 4) {
				const uint8_t *row = (const uint8_t *)data + y * pitch;
				for (unsigned x = 0; x < w * bpp; x += 8 * bpp)
					hs = (hs ^ (row[x] | row[x + 1] << 8)) * 16777619u;
			}
			if (hs != last_hash)
				changed++;
			last_hash = hs;
			drawn++;
			end_rep_run();
		} else {
			repeats++;
			rep_run++;
		}
	}
	ra_video(data, w, hgt, pitch);
}

/* ---------------------------------------------------- the libretro API */

RETRO_API void retro_set_environment(retro_environment_t cb)
{
	load_core();
	ra_env = cb;
	p_retro_set_environment(my_env);
}

RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb)
{
	load_core();
	ra_video = cb;
	p_retro_set_video_refresh(my_video);
}

RETRO_API void retro_set_audio_sample(retro_audio_sample_t cb) { load_core(); p_retro_set_audio_sample(cb); }
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { load_core(); p_retro_set_audio_sample_batch(cb); }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { load_core(); p_retro_set_input_poll(cb); }
static int16_t my_input(unsigned port, unsigned device, unsigned index, unsigned id)
{
	int16_t r = ra_input(port, device, index, id);
	uint16_t pad;

	if (!n_input || port != 0 || (device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD)
		return r;
	pad = pad_for(frame_no);
	if (id == RETRO_DEVICE_ID_JOYPAD_MASK)
		return (int16_t)(r | pad);
	return id < 16 ? (int16_t)(r | ((pad >> id) & 1)) : r;
}

RETRO_API void retro_set_input_state(retro_input_state_t cb)
{
	load_core();
	ra_input = cb;
	p_retro_set_input_state(my_input);
}

RETRO_API void retro_init(void)
{
	const char *v = getenv("FSM_WARMUP");

	load_core();
	if (v && *v)
		warmup = atol(v);
	input_init();
	shots_init();
	p_retro_init();
}

static void report(void)
{
	double secs = counting ? now_s() : 0;
	long xruns = -1, recovers = -1, xruns_all = -1;
	void (*get)(long *, long *, long *);

	*(void **)&get = dlsym(RTLD_DEFAULT, "fsm_alsa_get");
	if (get)
		get(&xruns, &recovers, &xruns_all);

	end_rep_run();
	fprintf(stderr,
		"[fsm] runs=%ld seconds=%.3f fps=%.3f drawn=%ld repeats=%ld "
		"rep_max=%ld rep1=%ld rep2=%ld rep3=%ld status=%ld likely=%ld "
		"occ_avg=%.1f occ_min=%ld lat_req=%u xruns=%ld recovers=%ld "
		"xruns_all=%ld core_ms=%.2f core_slow=%ld changed=%ld\n",
		runs, secs, secs > 0 ? runs / secs : 0.0, drawn, repeats,
		rep_max, rep1, rep2, rep3, st_calls, st_likely,
		st_calls ? (double)st_occ_sum / st_calls : 0.0,
		st_occ_min > 100 ? -1 : st_occ_min, lat_req, xruns, recovers,
		xruns_all, runs ? core_s * 1000 / runs : 0.0, core_slow, changed);
}

RETRO_API void retro_deinit(void) { report(); p_retro_deinit(); }
RETRO_API unsigned retro_api_version(void) { load_core(); return p_retro_api_version(); }
RETRO_API void retro_get_system_info(struct retro_system_info *i) { load_core(); p_retro_get_system_info(i); }
RETRO_API void retro_get_system_av_info(struct retro_system_av_info *i) { p_retro_get_system_av_info(i); }
RETRO_API void retro_set_controller_port_device(unsigned p, unsigned d) { p_retro_set_controller_port_device(p, d); }
RETRO_API void retro_reset(void) { p_retro_reset(); }

RETRO_API void retro_run(void)
{
	struct timespec a, b;
	double d;

	if (++frame_no == warmup + 1) {
		void (*start)(void);

		counting = 1;
		clock_gettime(CLOCK_MONOTONIC, &t0);
		*(void **)&start = dlsym(RTLD_DEFAULT, "fsm_alsa_start");
		if (start)
			start();
	}
	if (!counting) {
		p_retro_run();
		return;
	}
	runs++;
	clock_gettime(CLOCK_MONOTONIC, &a);
	p_retro_run();
	clock_gettime(CLOCK_MONOTONIC, &b);
	d = (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9;
	core_s += d;
	if (d > 1.0 / 59.94)
		core_slow++;
}

RETRO_API size_t retro_serialize_size(void) { return p_retro_serialize_size(); }
RETRO_API bool retro_serialize(void *d, size_t s) { return p_retro_serialize(d, s); }
RETRO_API bool retro_unserialize(const void *d, size_t s) { return p_retro_unserialize(d, s); }
RETRO_API void retro_cheat_reset(void) { p_retro_cheat_reset(); }
RETRO_API void retro_cheat_set(unsigned i, bool e, const char *c) { p_retro_cheat_set(i, e, c); }
RETRO_API bool retro_load_game(const struct retro_game_info *g) { return p_retro_load_game(g); }
RETRO_API bool retro_load_game_special(unsigned t, const struct retro_game_info *g, size_t n) { return p_retro_load_game_special(t, g, n); }
RETRO_API void retro_unload_game(void) { p_retro_unload_game(); }
RETRO_API unsigned retro_get_region(void) { return p_retro_get_region(); }
RETRO_API void *retro_get_memory_data(unsigned id) { return p_retro_get_memory_data(id); }
RETRO_API size_t retro_get_memory_size(unsigned id) { return p_retro_get_memory_size(id); }

#else /* FSM_ALSA */

/* ------------------------------------------------------- ALSA (preload) */

static long xruns, recovers, xruns_all;
static int counting;

static long prepares;

void fsm_alsa_start(void) { counting = 1; }

/* FSM_ALSA_REPORT=1: a program that is not run through fsmeter.so (PCSX4ALL,
 * which feeds ALSA itself) gets its counts at exit; snd_pcm_prepare() is
 * how it recovers from an underrun */
static int reported;

__attribute__((destructor)) static void fsm_alsa_report(void)
{
	const char *v = getenv("FSM_ALSA_REPORT");

	if (v && *v == '1' && !reported) {
		reported = 1;
		fprintf(stderr, "[fsm-alsa] xruns_all=%ld prepares=%ld\n", xruns_all, prepares);
		fflush(stderr);
	}
}

/* PCSX4ALL's benchmark mode leaves with _exit(), which runs no destructor */
void _exit(int status)
{
	static void (*real)(int) __attribute__((noreturn));

	fsm_alsa_report();
	if (!real)
		*(void **)&real = dlsym(RTLD_NEXT, "_exit");
	real(status);
}

void fsm_alsa_get(long *x, long *r, long *a)
{
	*x = xruns;
	*r = recovers;
	*a = xruns_all;
}

typedef struct _snd_pcm snd_pcm_t;
typedef unsigned long snd_pcm_uframes_t;
typedef long snd_pcm_sframes_t;

snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *pcm, const void *buf, snd_pcm_uframes_t n)
{
	static snd_pcm_sframes_t (*real)(snd_pcm_t *, const void *, snd_pcm_uframes_t);
	snd_pcm_sframes_t r;

	if (!real)
		*(void **)&real = dlsym(RTLD_NEXT, "snd_pcm_writei");
	r = real(pcm, buf, n);
	if (r == -EPIPE) {
		xruns_all++;
		if (counting)
			xruns++;
	}
	return r;
}

int snd_pcm_prepare(snd_pcm_t *pcm)
{
	static int (*real)(snd_pcm_t *);

	if (!real)
		*(void **)&real = dlsym(RTLD_NEXT, "snd_pcm_prepare");
	prepares++;
	return real(pcm);
}

int snd_pcm_recover(snd_pcm_t *pcm, int err, int silent)
{
	static int (*real)(snd_pcm_t *, int, int);

	if (!real)
		*(void **)&real = dlsym(RTLD_NEXT, "snd_pcm_recover");
	if (counting && err == -EPIPE)
		recovers++;
	return real(pcm, err, silent);
}
#endif
