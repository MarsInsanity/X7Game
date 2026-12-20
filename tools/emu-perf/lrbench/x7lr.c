/*
 * x7lr: a timed, headless benchmark runner for libretro cores on X7 Game
 * (R36SX), with the same command line, settings and output as PCSX4ALL's
 * bench mode (pcsx4all src/port/r36sx/x7_bench.c), so that x7pcsx.py and
 * x7pcsx-bench drive it unchanged:
 *
 *   x7lr -iso GAME
 *
 *   X7_LR_CORE=FILE       the core (default: THIS_PROGRAM.core.so, else
 *                         pcsx_rearmed_libretro.so next to this program)
 *   X7_LR_OPTS=k=v,k=v    core option overrides (others: the core's defaults)
 *   X7_LR_SYSTEM_DIR=DIR  the core's system (BIOS) folder; default
 *                         PCSX4ALL_BIOS_DIR, which x7pcsx-bench points at an
 *                         empty folder (HLE BIOS, like its PCSX4ALL runs)
 *   X7_LR_VERBOSE=1       the core's info and debug log lines too
 *   X7_LR_OPTS_PRINT=1    print every core option and the value used
 *   X7_LR_RAM_DUMP=FILE   write PS1 RAM there at the end
 *   X7_LR_STATE_SAVE=FILE write a save state of the core there at the end
 *                         (for X7_BENCH_STATE, or RetroArch's --entryslot)
 *   X7_LR_DEINIT=1        unload and deinit the core at the end (its stats)
 *
 *   X7_BENCH_FRAMES, _WARMUP, _SEG, _HASH_EVERY, _PROFILE, _PROFILE_HZ,
 *   _EVENTS, _INPUT, _INPUT_FILE, _SHOTS, _SHOT_EVERY, _SHOT_DIR: as in
 *   x7_bench.c. X7_BENCH_STATE: a save state of the core (retro_serialize
 *   format), loaded after X7_BENCH_LOAD_AT frames (default 1).
 *   X7_BENCH_PRESENT=1 is not supported (headless only).
 *
 * One frame is one retro_run(). The end line:
 *
 *   [X7 bench] frames=F seconds=S cpu=C drawn=D ram=XXXXXXXX vram=XXXXXXXX
 *
 * ram: FNV-1a of the core's RETRO_MEMORY_SYSTEM_RAM. vram: FNV-1a of the
 * last picture the core output (libretro does not expose VRAM), so it is
 * a screen hash, not comparable with PCSX4ALL's VRAM hash.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdbool.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <dlfcn.h>
#include <libgen.h>
#include <ucontext.h>
#include <sys/syscall.h>
#include <linux/perf_event.h>

#include "libretro.h"

/* ------------------------------------------------------------------ core */

static struct {
	void (*init)(void);
	void (*set_environment)(retro_environment_t);
	void (*set_video_refresh)(retro_video_refresh_t);
	void (*set_audio_sample)(retro_audio_sample_t);
	void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
	void (*set_input_poll)(retro_input_poll_t);
	void (*set_input_state)(retro_input_state_t);
	void (*set_controller_port_device)(unsigned, unsigned);
	void (*get_system_info)(struct retro_system_info *);
	void (*get_system_av_info)(struct retro_system_av_info *);
	bool (*load_game)(const struct retro_game_info *);
	void (*run)(void);
	void (*unload_game)(void);
	void (*deinit)(void);
	void *(*get_memory_data)(unsigned);
	size_t (*get_memory_size)(unsigned);
	bool (*unserialize)(const void *, size_t);
	size_t (*serialize_size)(void);
	bool (*serialize)(void *, size_t);
} core;
static uintptr_t core_base, libc_base;

static void die(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	fputs("[X7 bench] ", stderr);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
	va_end(ap);
	fflush(stderr);
	_exit(1);
}

static void *sym(void *h, const char *name)
{
	void *p = dlsym(h, name);

	if (!p)
		die("core has no %s", name);
	return p;
}

/* ---------------------------------------------------------------- options */

#define MAX_OPTS 256
static struct { char *key, *def, *over; } opts[MAX_OPTS];
static int n_opts;
static char *overrides;

static const char *override_for(const char *key)
{
	static char buf[256];
	const char *p = overrides;
	size_t kl = strlen(key);

	while (p && *p) {
		const char *end = p + strcspn(p, ",;");

		if ((size_t)(end - p) > kl && !strncmp(p, key, kl) && p[kl] == '=') {
			size_t n = (size_t)(end - p) - kl - 1;

			if (n >= sizeof(buf))
				n = sizeof(buf) - 1;
			memcpy(buf, p + kl + 1, n);
			buf[n] = 0;
			return buf;
		}
		p = *end ? end + 1 : end;
	}
	return NULL;
}

/* "Description; first|second|..." : the first value is the default */
static void set_variables(const struct retro_variable *v)
{
	for (; v && v->key && n_opts < MAX_OPTS; v++) {
		const char *s = strstr(v->value, "; ");
		const char *o;
		size_t n;

		s = s ? s + 2 : v->value;
		n = strcspn(s, "|");
		opts[n_opts].key = strdup(v->key);
		opts[n_opts].def = strndup(s, n);
		o = override_for(v->key);
		opts[n_opts].over = o ? strdup(o) : NULL;
		n_opts++;
	}
	if (getenv("X7_LR_OPTS_PRINT"))
		for (int i = 0; i < n_opts; i++)
			fprintf(stderr, "[X7 lr] option %s=%s%s\n", opts[i].key,
				opts[i].over ? opts[i].over : opts[i].def,
				opts[i].over ? " (set)" : "");
}

static const char *get_variable(const char *key)
{
	for (int i = 0; i < n_opts; i++)
		if (!strcmp(opts[i].key, key))
			return opts[i].over ? opts[i].over : opts[i].def;
	return override_for(key);
}

/* ------------------------------------------------------------ environment */

static const char *system_dir = ".", *save_dir = ".";
static int verbose;
static unsigned pixel_format = RETRO_PIXEL_FORMAT_0RGB1555;

static void log_cb(enum retro_log_level level, const char *fmt, ...)
{
	va_list ap;

	if (level < RETRO_LOG_WARN && !verbose)
		return;
	va_start(ap, fmt);
	fputs("[core] ", stderr);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
}

static bool environment(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((struct retro_log_callback *)data)->log = log_cb;
		return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
		*(const char **)data = system_dir;
		return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*(const char **)data = save_dir;
		return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		pixel_format = *(const unsigned *)data;
		return pixel_format <= RETRO_PIXEL_FORMAT_RGB565;
	case RETRO_ENVIRONMENT_SET_VARIABLES:
		set_variables((const struct retro_variable *)data);
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable *v = data;

		v->value = get_variable(v->key);
		return v->value != NULL;
	}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool *)data = false;
		return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE:
		*(bool *)data = true;
		return true;
	case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
		return true;
	case RETRO_ENVIRONMENT_GET_LANGUAGE:
		*(unsigned *)data = RETRO_LANGUAGE_ENGLISH;
		return true;
	case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
	case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
	case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
	case RETRO_ENVIRONMENT_SET_GEOMETRY:
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
	case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
	case RETRO_ENVIRONMENT_SET_MESSAGE:
	case RETRO_ENVIRONMENT_SET_MESSAGE_EXT:
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
		return true;
	default:
		/* everything else unsupported: core options version 0 (so
		 * SET_VARIABLES), no VFS, no software framebuffer, no rumble */
		return false;
	}
}

/* ----------------------------------------------------------------- bench */

static long bench_frames, bench_warmup = 60, bench_load_at = 1;
static long hash_every, seg_every;
static long frame_no, drawn, seg_drawn0;
static int timing;
static const char *bench_state;
static struct timespec t0_wall, t0_cpu, seg_t0;

/* the last picture: the core's buffer, still valid after retro_run() */
static const void *last_pic;
static unsigned last_w, last_h;
static size_t last_pitch;

static long env_long(const char *name, long def, long lo, long hi)
{
	const char *v = getenv(name);
	char *end;
	long n;

	if (!v || !*v)
		return def;
	n = strtol(v, &end, 10);
	if (*end || n < lo || n > hi)
		die("bad %s=%s (%ld..%ld)", name, v, lo, hi);
	return n;
}

static uint32_t fnv1a(const void *p, size_t n, uint32_t h)
{
	const uint8_t *b = p;

	while (n--)
		h = (h ^ *b++) * 16777619u;
	return h;
}
#define FNV0 2166136261u

static double ts_diff(const struct timespec *a, const struct timespec *b)
{
	return (double)(b->tv_sec - a->tv_sec) + (b->tv_nsec - a->tv_nsec) * 1e-9;
}

/* counters: x7_bench.c's set */
#define MAX_EV 8
static const struct {
	const char *name;
	uint32_t type;
	uint64_t config;
} ev_table[] = {
	{ "cycles",        PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES },
	{ "instructions",  PERF_TYPE_HARDWARE, PERF_COUNT_HW_INSTRUCTIONS },
	{ "branches",      PERF_TYPE_HARDWARE, PERF_COUNT_HW_BRANCH_INSTRUCTIONS },
	{ "branch_misses", PERF_TYPE_HARDWARE, PERF_COUNT_HW_BRANCH_MISSES },
	{ "l1i_access",    PERF_TYPE_RAW, 0x06 },
	{ "l1i_miss",      PERF_TYPE_RAW, 0x86 },
	{ "l1d_access",    PERF_TYPE_RAW, 0x97 },
	{ "l1d_miss",      PERF_TYPE_RAW, 0x98 },
	{ "dtlb_miss",     PERF_TYPE_HW_CACHE, PERF_COUNT_HW_CACHE_DTLB |
	  (PERF_COUNT_HW_CACHE_OP_READ << 8) | (PERF_COUNT_HW_CACHE_RESULT_MISS << 16) },
	{ "itlb_miss",     PERF_TYPE_HW_CACHE, PERF_COUNT_HW_CACHE_ITLB |
	  (PERF_COUNT_HW_CACHE_OP_READ << 8) | (PERF_COUNT_HW_CACHE_RESULT_MISS << 16) },
	{ "cycles_k",      PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES },
	{ "align_faults",  PERF_TYPE_SOFTWARE, PERF_COUNT_SW_ALIGNMENT_FAULTS },
	{ "emu_faults",    PERF_TYPE_SOFTWARE, PERF_COUNT_SW_EMULATION_FAULTS },
	{ "page_faults",   PERF_TYPE_SOFTWARE, PERF_COUNT_SW_PAGE_FAULTS },
};
static char ev_raw_name[MAX_EV][8];
static int ev_fd[MAX_EV], ev_idx[MAX_EV], ev_n;
static uint64_t ev_val[MAX_EV][3];

static void ev_open(void)
{
	const char *list = getenv("X7_BENCH_EVENTS");
	char buf[256], *tok, *save;
	size_t i;

	if (!list || !*list)
		list = "l1d_miss,l1i_miss,cycles,instructions";
	if (!strcmp(list, "none"))
		return;
	snprintf(buf, sizeof(buf), "%s", list);
	for (tok = strtok_r(buf, ",", &save); tok && ev_n < MAX_EV;
	     tok = strtok_r(NULL, ",", &save)) {
		struct perf_event_attr a;
		int fd;

		memset(&a, 0, sizeof(a));
		a.size = sizeof(a);
		ev_raw_name[ev_n][0] = 0;
		if (tok[0] == 'r' && tok[1] && strlen(tok) < sizeof(ev_raw_name[0]) &&
		    strspn(tok + 1, "0123456789abcdefABCDEF") == strlen(tok + 1)) {
			i = (size_t)-1;
			a.type = PERF_TYPE_RAW;
			a.config = strtoul(tok + 1, NULL, 16);
			strcpy(ev_raw_name[ev_n], tok);
		} else {
			for (i = 0; i < sizeof(ev_table) / sizeof(ev_table[0]); i++)
				if (!strcmp(ev_table[i].name, tok))
					break;
			if (i == sizeof(ev_table) / sizeof(ev_table[0])) {
				fprintf(stderr, "[X7 bench] unknown event %s\n", tok);
				continue;
			}
			a.type = ev_table[i].type;
			a.config = ev_table[i].config;
		}
		a.read_format = PERF_FORMAT_TOTAL_TIME_ENABLED |
				PERF_FORMAT_TOTAL_TIME_RUNNING;
		if (!ev_raw_name[ev_n][0] && !strcmp(ev_table[i].name, "cycles_k"))
			a.exclude_user = 1;
		a.exclude_hv = 1;
		fd = (int)syscall(__NR_perf_event_open, &a, 0, -1, -1, 0);
		if (fd < 0) {
			fprintf(stderr, "[X7 bench] event %s: %s\n", tok, strerror(errno));
			continue;
		}
		ev_fd[ev_n] = fd;
		ev_idx[ev_n] = (int)i;
		ev_n++;
	}
}

static const char *ev_name(int k)
{
	return ev_raw_name[k][0] ? ev_raw_name[k] : ev_table[ev_idx[k]].name;
}

static void ev_read(int k, uint64_t v[3])
{
	if (read(ev_fd[k], v, 3 * sizeof(uint64_t)) != 3 * sizeof(uint64_t))
		v[0] = v[1] = v[2] = 0;
}

static void ev_print(void)
{
	for (int k = 0; k < ev_n; k++) {
		uint64_t v[3];
		double val, en, run;

		ev_read(k, v);
		val = (double)(v[0] - ev_val[k][0]);
		en = (double)(v[1] - ev_val[k][1]);
		run = (double)(v[2] - ev_val[k][2]);
		if (run > 0 && run < en)
			val = val * en / run;
		fprintf(stderr, " %s=%.0f", ev_name(k), val);
		if (run < en)
			fprintf(stderr, " %s_running=%.3f", ev_name(k),
				en > 0 ? run / en : 0.0);
	}
}

/* profile: x7_bench.c's format; the core's load address in the header so
 * its samples can be matched with its symbols */
static const char *prof_path;
static long prof_hz = 1000;
static uint32_t *prof_buf;
static volatile uint32_t prof_n;
static uint32_t prof_cap;
static timer_t prof_timer;
static int prof_running;

static void prof_handler(int sig, siginfo_t *si, void *ctx)
{
	ucontext_t *uc = (ucontext_t *)ctx;
	uint32_t n = prof_n;

	(void)sig;
	(void)si;
	if (n < prof_cap) {
#if defined(__mips__)
		prof_buf[2 * n] = (uint32_t)uc->uc_mcontext.pc;
		prof_buf[2 * n + 1] = (uint32_t)uc->uc_mcontext.gregs[31];
#else	/* a PC build, for checks only: no profile */
		(void)uc;
		prof_buf[2 * n] = prof_buf[2 * n + 1] = 0;
#endif
		prof_n = n + 1;
	}
}

static void prof_start(void)
{
	struct sigaction sa;
	struct sigevent sev;
	struct itimerspec its;

	if (!prof_path || prof_running)
		return;
	prof_cap = (uint32_t)(prof_hz * 600);
	prof_buf = malloc((size_t)prof_cap * 8);
	if (!prof_buf)
		die("no memory for the profile");
	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = prof_handler;
	sa.sa_flags = SA_SIGINFO | SA_RESTART;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGPROF, &sa, NULL);
	memset(&sev, 0, sizeof(sev));
	sev.sigev_notify = SIGEV_SIGNAL;
	sev.sigev_signo = SIGPROF;
	if (timer_create(CLOCK_MONOTONIC, &sev, &prof_timer) < 0) {
		perror("[X7 bench] timer_create");
		return;
	}
	its.it_interval.tv_sec = 0;
	its.it_interval.tv_nsec = 1000000000L / prof_hz;
	its.it_value = its.it_interval;
	timer_settime(prof_timer, 0, &its, NULL);
	prof_running = 1;
}

static int cmp_u64(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return x < y ? -1 : x > y;
}

static void prof_halt(void)
{
	if (prof_running == 1) {
		timer_delete(prof_timer);
		prof_running = 2;
	}
}

static void prof_write(void)
{
	FILE *f;
	uint64_t *k;
	uint32_t i, j;

	prof_halt();
	if (prof_running != 2)
		return;
	prof_running = 0;
	f = fopen(prof_path, "w");
	if (!f) {
		perror("[X7 bench] profile");
		return;
	}
	fprintf(f, "# x7 bench profile hz=%ld samples=%u core_base=%08lx libc_base=%08lx\n",
		prof_hz, prof_n, (unsigned long)core_base, (unsigned long)libc_base);
	k = malloc((size_t)prof_n * sizeof(*k) + 8);
	if (!k) {
		fclose(f);
		return;
	}
	for (i = 0; i < prof_n; i++)
		k[i] = prof_buf[2 * i];
	qsort(k, prof_n, sizeof(*k), cmp_u64);
	for (i = 0; i < prof_n; i = j) {
		for (j = i; j < prof_n && k[j] == k[i]; j++)
			;
		fprintf(f, "P %08x %u\n", (uint32_t)k[i], j - i);
	}
	for (i = 0; i < prof_n; i++)
		k[i] = ((uint64_t)prof_buf[2 * i] << 32) | prof_buf[2 * i + 1];
	qsort(k, prof_n, sizeof(*k), cmp_u64);
	for (i = 0; i < prof_n; i = j) {
		for (j = i; j < prof_n && k[j] == k[i]; j++)
			;
		fprintf(f, "C %08x %08x %u\n", (uint32_t)(k[i] >> 32),
			(uint32_t)k[i], j - i);
	}
	free(k);
	fclose(f);
}

/* input script: x7_bench.c's format, mapped to the libretro pad */
struct in_item {
	long from, to, period, len;
	uint16_t keys;		/* RETRO_DEVICE_ID_JOYPAD_* bits */
};
#define MAX_IN_ITEMS 1024
static struct in_item input[MAX_IN_ITEMS];
static int n_input;
static uint16_t pad_now;

static const struct { const char *name; int id; } key_names[] = {
	{ "select", RETRO_DEVICE_ID_JOYPAD_SELECT }, { "start", RETRO_DEVICE_ID_JOYPAD_START },
	{ "up", RETRO_DEVICE_ID_JOYPAD_UP }, { "down", RETRO_DEVICE_ID_JOYPAD_DOWN },
	{ "left", RETRO_DEVICE_ID_JOYPAD_LEFT }, { "right", RETRO_DEVICE_ID_JOYPAD_RIGHT },
	{ "cross", RETRO_DEVICE_ID_JOYPAD_B }, { "circle", RETRO_DEVICE_ID_JOYPAD_A },
	{ "square", RETRO_DEVICE_ID_JOYPAD_Y }, { "triangle", RETRO_DEVICE_ID_JOYPAD_X },
	{ "l1", RETRO_DEVICE_ID_JOYPAD_L }, { "r1", RETRO_DEVICE_ID_JOYPAD_R },
	{ "l2", RETRO_DEVICE_ID_JOYPAD_L2 }, { "r2", RETRO_DEVICE_ID_JOYPAD_R2 },
	{ "l3", RETRO_DEVICE_ID_JOYPAD_L3 }, { "r3", RETRO_DEVICE_ID_JOYPAD_R3 },
};

static void input_fail(const char *what, const char *item)
{
	die("bad input script (%s): %s", what, item);
}

static void input_item(char *it)
{
	struct in_item in = { 0, 0, 0, 6, 0 };
	char *range = it, *keys, *len, *end, *k, *save;
	long f;

	keys = strchr(it, ':');
	if (!keys)
		input_fail("no ':'", it);
	*keys++ = '\0';
	len = strchr(keys, ':');
	if (len) {
		*len++ = '\0';
		in.len = strtol(len, &end, 10);
		if (*end || in.len < 1)
			input_fail("length", len);
	}
	f = strtol(range, &end, 10);
	if (end == range || f < 0)
		input_fail("frame", range);
	in.from = f;
	in.to = -1;
	if (*end == '-') {
		range = end + 1;
		in.to = strtol(range, &end, 10);
		if (end == range || in.to <= in.from)
			input_fail("range", range);
	}
	if (*end == '/') {
		range = end + 1;
		in.period = strtol(range, &end, 10);
		if (end == range || in.period < 1)
			input_fail("period", range);
		if (in.to < 0)
			in.to = 0x7fffffffL;
	} else if (in.to < 0) {
		in.to = in.from + in.len;
	}
	if (*end)
		input_fail("frames", range);
	for (k = strtok_r(keys, "+", &save); k; k = strtok_r(NULL, "+", &save)) {
		size_t i;

		for (i = 0; i < sizeof(key_names) / sizeof(key_names[0]); i++)
			if (!strcmp(k, key_names[i].name))
				break;
		if (i == sizeof(key_names) / sizeof(key_names[0]))
			input_fail("key", k);
		in.keys |= 1u << key_names[i].id;
	}
	if (n_input == MAX_IN_ITEMS)
		input_fail("too many items", it);
	input[n_input++] = in;
}

static void input_init(void)
{
	const char *v = getenv("X7_BENCH_INPUT");
	char *text = NULL, *line, *sl, *it, *si;

	if (v && *v) {
		text = strdup(v);
	} else if ((v = getenv("X7_BENCH_INPUT_FILE")) && *v) {
		FILE *f = fopen(v, "r");
		long n;

		if (!f || fseek(f, 0, SEEK_END) || (n = ftell(f)) < 0 ||
		    fseek(f, 0, SEEK_SET) || !(text = calloc(1, n + 1)) ||
		    fread(text, 1, n, f) != (size_t)n)
			die("cannot read %s", v);
		fclose(f);
	}
	if (!text)
		return;
	for (line = strtok_r(text, "\n", &sl); line; line = strtok_r(NULL, "\n", &sl)) {
		char *hash = strchr(line, '#');

		if (hash)
			*hash = '\0';
		for (it = strtok_r(line, ", \t\r", &si); it; it = strtok_r(NULL, ", \t\r", &si))
			input_item(it);
	}
	free(text);
}

static uint16_t pad_for(long frame)
{
	uint16_t keys = 0;

	if (bench_state)
		return 0;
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

/* screenshots */
#define MAX_SHOTS 64
static long shots[MAX_SHOTS], shot_every, shot_last = -1;
static int n_shots, next_shot;
static const char *shot_dir;

static void shots_init(void)
{
	const char *v = getenv("X7_BENCH_SHOTS");

	shot_dir = getenv("X7_BENCH_SHOT_DIR");
	if (!shot_dir || !*shot_dir)
		shot_dir = ".";
	shot_every = env_long("X7_BENCH_SHOT_EVERY", 0, 0, 1000000);
	while (v && *v && n_shots < MAX_SHOTS) {
		char *end;
		long f = strtol(v, &end, 10);

		if (end == v || f < 0 || (*end && *end != ','))
			input_fail("X7_BENCH_SHOTS", v);
		shots[n_shots++] = f;
		v = *end ? end + 1 : end;
	}
}

static void shot_write(const void *data, unsigned w, unsigned h, size_t pitch)
{
	char path[512];
	long f = -1;
	FILE *o;

	if (bench_state)
		return;
	while (next_shot < n_shots && shots[next_shot] <= frame_no)
		f = shots[next_shot++];
	if (f < 0 && shot_every &&
	    (shot_last < 0 || frame_no / shot_every != shot_last / shot_every) &&
	    frame_no >= shot_every)
		f = frame_no;
	if (f < 0)
		return;
	shot_last = frame_no;
	snprintf(path, sizeof(path), "%s/shot-%06ld.ppm", shot_dir, frame_no);
	o = fopen(path, "wb");
	if (!o)
		return;
	fprintf(o, "P6\n%u %u\n255\n", w, h);
	for (unsigned y = 0; y < h; y++) {
		const uint8_t *row = (const uint8_t *)data + y * pitch;

		for (unsigned x = 0; x < w; x++) {
			uint8_t rgb[3];

			if (pixel_format == RETRO_PIXEL_FORMAT_XRGB8888) {
				uint32_t p = ((const uint32_t *)row)[x];

				rgb[0] = p >> 16; rgb[1] = p >> 8; rgb[2] = p;
			} else if (pixel_format == RETRO_PIXEL_FORMAT_RGB565) {
				uint16_t p = ((const uint16_t *)row)[x];

				rgb[0] = (p >> 11) << 3; rgb[1] = ((p >> 5) & 63) << 2;
				rgb[2] = (p & 31) << 3;
			} else {
				uint16_t p = ((const uint16_t *)row)[x];

				rgb[0] = ((p >> 10) & 31) << 3; rgb[1] = ((p >> 5) & 31) << 3;
				rgb[2] = (p & 31) << 3;
			}
			fwrite(rgb, 1, 3, o);
		}
	}
	fclose(o);
}

/* ------------------------------------------------------------- callbacks */

static void video_refresh(const void *data, unsigned w, unsigned h, size_t pitch)
{
	if (!data)
		return;		/* a duplicate of the last picture */
	drawn++;
	last_pic = data;
	last_w = w;
	last_h = h;
	last_pitch = pitch;
	if (n_shots || shot_every)
		shot_write(data, w, h, pitch);
}

/* every sample the core has produced since loading the game: the "ram"
 * hash for cores that show no RAM (FB Alpha), so sound is checked too */
static uint32_t audio_h = FNV0;

static void audio_sample(int16_t l, int16_t r)
{
	int16_t s[2] = { l, r };

	audio_h = fnv1a(s, sizeof(s), audio_h);
}

static size_t audio_batch(const int16_t *d, size_t frames)
{
	audio_h = fnv1a(d, frames * 2 * sizeof(*d), audio_h);
	return frames;
}
static void input_poll(void) { }

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
	(void)index;
	if (port != 0 || (device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD)
		return 0;
	if (id == RETRO_DEVICE_ID_JOYPAD_MASK)
		return (int16_t)pad_now;
	return id < 16 ? (pad_now >> id) & 1 : 0;
}

/* ------------------------------------------------------------------ main */

static uint32_t ram_hash(void)
{
	void *p = core.get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
	size_t n = core.get_memory_size(RETRO_MEMORY_SYSTEM_RAM);

	return p && n ? fnv1a(p, n, FNV0) : audio_h;
}

static uint32_t screen_hash(void)
{
	uint32_t h = FNV0;
	size_t bpp = pixel_format == RETRO_PIXEL_FORMAT_XRGB8888 ? 4 : 2;

	if (!last_pic)
		return 0;
	for (unsigned y = 0; y < last_h; y++)
		h = fnv1a((const uint8_t *)last_pic + y * last_pitch, last_w * bpp, h);
	return h;
}

/* X7_LR_RAM_DUMP=FILE: PS1 RAM at the end, for tests that leave their
 * results in memory */
static void ram_dump(void)
{
	const char *path = getenv("X7_LR_RAM_DUMP");
	void *p = core.get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
	size_t n = core.get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
	FILE *f;

	if (!path || !*path || !p)
		return;
	f = fopen(path, "wb");
	if (!f || fwrite(p, 1, n, f) != n)
		fprintf(stderr, "[X7 bench] cannot write %s\n", path);
	if (f)
		fclose(f);
}

static void start_clock(void)
{
	timing = 1;
	drawn = 0;
	prof_start();
	for (int k = 0; k < ev_n; k++)
		ev_read(k, ev_val[k]);
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t0_cpu);
	clock_gettime(CLOCK_MONOTONIC, &t0_wall);
	seg_t0 = t0_wall;
	seg_drawn0 = 0;
}

/* X7_LR_STATE_SAVE=FILE: the core's save state at the end of the run */
static void state_save(void)
{
	const char *path = getenv("X7_LR_STATE_SAVE");
	size_t n;
	void *buf;
	FILE *f;

	if (!path || !*path)
		return;
	n = core.serialize_size();
	if (!n || !(buf = malloc(n)) || !core.serialize(buf, n))
		die("the core could not save a state");
	f = fopen(path, "wb");
	if (!f || fwrite(buf, 1, n, f) != n || fclose(f))
		die("cannot write the state %s", path);
	free(buf);
	fprintf(stderr, "[X7 bench] state saved to %s (%zu bytes)\n", path, n);
}

/* the process's resident and peak resident memory, from /proc */
static const char *mem_status(void)
{
	static char out[96];
	char line[128];
	long rss = -1, hwm = -1;
	FILE *f = fopen("/proc/self/status", "r");

	while (f && fgets(line, sizeof(line), f)) {
		sscanf(line, "VmRSS: %ld", &rss);
		sscanf(line, "VmHWM: %ld", &hwm);
	}
	if (f)
		fclose(f);
	snprintf(out, sizeof(out), "rss=%ldkB peak=%ldkB", rss, hwm);
	return out;
}

static void bench_finish(void)
{
	struct timespec t1_wall, t1_cpu;

	clock_gettime(CLOCK_MONOTONIC, &t1_wall);
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t1_cpu);
	prof_halt();
	fprintf(stderr, "[X7 bench] frames=%ld seconds=%.6f cpu=%.6f drawn=%ld ram=%08x vram=%08x",
		bench_frames, ts_diff(&t0_wall, &t1_wall), ts_diff(&t0_cpu, &t1_cpu),
		drawn, ram_hash(), screen_hash());
	ev_print();
	fprintf(stderr, " %s\n", mem_status());
	ram_dump();
	state_save();
	prof_write();
	/* X7_LR_DEINIT=1: shut the core down first, so it can print its
	 *  own end-of-run statistics */
	if (getenv("X7_LR_DEINIT") && atoi(getenv("X7_LR_DEINIT"))) {
		fflush(stderr);
		core.unload_game();
		core.deinit();
	}
	if (prof_path)
		fprintf(stderr, "[X7 bench] profile: %u samples in %s\n", prof_n, prof_path);
	fflush(stderr);
	fflush(stdout);
	_exit(0);
}

static void load_state(void)
{
	FILE *f = fopen(bench_state, "rb");
	long n;
	void *buf;

	if (!f || fseek(f, 0, SEEK_END) || (n = ftell(f)) <= 0 ||
	    fseek(f, 0, SEEK_SET) || !(buf = malloc(n)) ||
	    fread(buf, 1, n, f) != (size_t)n)
		die("cannot read the state %s", bench_state);
	fclose(f);
	if (!core.unserialize(buf, n))
		die("cannot load the state %s", bench_state);
	free(buf);
	fprintf(stderr, "[X7 bench] state %s loaded\n", bench_state);
	bench_state = NULL;
	frame_no = 0;
}

int main(int argc, char **argv)
{
	const char *game = NULL, *core_path, *v;
	struct retro_game_info gi;
	struct retro_system_info si;
	char def_core[512];
	Dl_info dli;
	void *h;
	long load_wait = 0;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-iso") && i + 1 < argc)
			game = argv[++i];
		else if (argv[i][0] != '-')
			game = argv[i];
	}
	if (!game)
		die("usage: %s -iso GAME", argv[0]);

	bench_frames = env_long("X7_BENCH_FRAMES", 0, 0, 1000000);
	if (!bench_frames)
		die("X7_BENCH_FRAMES is not set (x7lr only runs benchmarks)");
	bench_warmup = env_long("X7_BENCH_WARMUP", 60, 0, 1000000);
	bench_load_at = env_long("X7_BENCH_LOAD_AT", 1, 1, 100000);
	hash_every = env_long("X7_BENCH_HASH_EVERY", 0, 0, 1000000);
	seg_every = env_long("X7_BENCH_SEG", 0, 0, 1000000);
	prof_hz = env_long("X7_BENCH_PROFILE_HZ", 1000, 10, 20000);
	if (env_long("X7_BENCH_PRESENT", 0, 0, 1))
		die("X7_BENCH_PRESENT=1 is not supported: x7lr is headless");
	v = getenv("X7_BENCH_STATE");
	bench_state = (v && *v) ? v : NULL;
	v = getenv("X7_BENCH_PROFILE");
	prof_path = (v && *v) ? v : NULL;
	verbose = getenv("X7_LR_VERBOSE") != NULL;
	overrides = getenv("X7_LR_OPTS");
	if ((v = getenv("X7_LR_SYSTEM_DIR")) && *v)
		system_dir = v;
	else if ((v = getenv("PCSX4ALL_BIOS_DIR")) && *v)
		system_dir = v;
	if ((v = getenv("PCSX4ALL_SAVE_DIR")) && *v)
		save_dir = v;
	input_init();
	shots_init();
	ev_open();

	/* the core: X7_LR_CORE, else THIS_PROGRAM.core.so (how x7pcsx.py pushes
	 * a build's core next to it), else pcsx_rearmed_libretro.so beside it */
	core_path = getenv("X7_LR_CORE");
	if (!core_path || !*core_path) {
		snprintf(def_core, sizeof(def_core), "%s.core.so", argv[0]);
		if (access(def_core, R_OK)) {
			char *tmp = strdup(argv[0]);

			snprintf(def_core, sizeof(def_core), "%s/pcsx_rearmed_libretro.so",
				 dirname(tmp));
			free(tmp);
		}
		core_path = def_core;
	}
	h = dlopen(core_path, RTLD_NOW | RTLD_LOCAL);
	if (!h)
		die("cannot load the core: %s", dlerror());
	core.init = sym(h, "retro_init");
	core.set_environment = sym(h, "retro_set_environment");
	core.set_video_refresh = sym(h, "retro_set_video_refresh");
	core.set_audio_sample = sym(h, "retro_set_audio_sample");
	core.set_audio_sample_batch = sym(h, "retro_set_audio_sample_batch");
	core.set_input_poll = sym(h, "retro_set_input_poll");
	core.set_input_state = sym(h, "retro_set_input_state");
	core.set_controller_port_device = sym(h, "retro_set_controller_port_device");
	core.get_system_info = sym(h, "retro_get_system_info");
	core.get_system_av_info = sym(h, "retro_get_system_av_info");
	core.load_game = sym(h, "retro_load_game");
	core.run = sym(h, "retro_run");
	core.unload_game = sym(h, "retro_unload_game");
	core.deinit = sym(h, "retro_deinit");
	core.get_memory_data = sym(h, "retro_get_memory_data");
	core.get_memory_size = sym(h, "retro_get_memory_size");
	core.unserialize = sym(h, "retro_unserialize");
	core.serialize_size = sym(h, "retro_serialize_size");
	core.serialize = sym(h, "retro_serialize");
	if (dladdr((void *)core.run, &dli))
		core_base = (uintptr_t)dli.dli_fbase;
	{	/* for the profile: libc's symbols (dlsym: not a PLT stub) */
		void *mc = dlsym(RTLD_DEFAULT, "memcpy");
		if (mc && dladdr(mc, &dli))
			libc_base = (uintptr_t)dli.dli_fbase;
	}

	core.set_environment(environment);
	core.init();
	core.set_video_refresh(video_refresh);
	core.set_audio_sample(audio_sample);
	core.set_audio_sample_batch(audio_batch);
	core.set_input_poll(input_poll);
	core.set_input_state(input_state);
	core.get_system_info(&si);
	fprintf(stderr, "[X7 lr] core %s %s, base %08lx\n", si.library_name,
		si.library_version, (unsigned long)core_base);

	memset(&gi, 0, sizeof(gi));
	gi.path = game;
	if (!si.need_fullpath) {
		/* the core wants the ROM in memory (snes9x2005, gambatte...):
		 * read it whole; it must already be unzipped */
		FILE *f = fopen(game, "rb");
		long n;
		void *buf;

		if (!f || fseek(f, 0, SEEK_END) || (n = ftell(f)) <= 0 ||
		    fseek(f, 0, SEEK_SET) || !(buf = malloc(n)) ||
		    fread(buf, 1, n, f) != (size_t)n)
			die("cannot read %s", game);
		fclose(f);
		gi.data = buf;
		gi.size = n;
	}
	{
		struct timespec a, b;

		/* X7_BENCH_PROFILE_LOAD=1: the profile covers loading the game
		 * instead of the timed frames */
		int prof_load = prof_path && env_long("X7_BENCH_PROFILE_LOAD", 0, 0, 1);

		if (prof_load)
			prof_start();
		clock_gettime(CLOCK_MONOTONIC, &a);
		if (!core.load_game(&gi))
			die("the core did not load %s", game);
		clock_gettime(CLOCK_MONOTONIC, &b);
		if (prof_load)
			prof_halt();
		fprintf(stderr, "[X7 bench] load_game took %.3f s, %s\n",
			ts_diff(&a, &b), mem_status());
	}
	core.set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
	fprintf(stderr, "[X7 bench] warmup=%ld frames=%ld frameskip=0 present=0 audio=0\n",
		bench_warmup, bench_frames);
	if (bench_warmup == 0 && !bench_state)
		start_clock();

	for (;;) {
		pad_now = pad_for(frame_no);
		core.run();
		if (bench_state) {
			if (++load_wait >= bench_load_at) {
				load_state();
				if (bench_warmup == 0)
					start_clock();
			}
			continue;
		}
		frame_no++;
		if (hash_every && frame_no % hash_every == 0)
			fprintf(stderr, "[X7 hash] f=%ld ram=%08x scr=%08x\n",
				frame_no, ram_hash(), screen_hash());
		if (!timing && frame_no >= bench_warmup) {
			start_clock();
			continue;
		}
		if (timing) {
			uint64_t ev[3];

			for (int k = 0; k < ev_n; k++)
				ev_read(k, ev);
		}
		if (timing && seg_every && (frame_no - bench_warmup) % seg_every == 0) {
			struct timespec t;

			clock_gettime(CLOCK_MONOTONIC, &t);
			fprintf(stderr, "[X7 seg] f=%ld s=%.6f drawn=%ld\n",
				frame_no - bench_warmup, ts_diff(&seg_t0, &t), drawn - seg_drawn0);
			seg_t0 = t;
			seg_drawn0 = drawn;
		}
		if (timing && frame_no >= bench_warmup + bench_frames)
			bench_finish();
	}
}
