// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * coretest - run a libretro core without a screen and say whether it works:
 * does it load the game, draw, make sound, and do its save states bring the
 * same game back? For a new core's package: on the PC under qemu-mipsel
 * (tools/cores/try-core.sh), and on the console for its speed and memory.
 *
 *   coretest [options] CORE.so [GAME]
 *
 *   -n N            run N frames (default 600)
 *   -i LIST         buttons: FRAME:NAME[+NAME...][/HOLD],... pressed at
 *                   FRAME for HOLD frames (default 6). NAME: b y select
 *                   start up down left right a x l r l2 r2 l3 r3, or keyN,
 *                   the keyboard key with the RETROK number N
 *   -f N            the first frame's number (default 0): a fresh run that
 *                   loads a state gets the -i buttons of the frames after it
 *   -o KEY=VALUE    a core option (as often as needed; the others: the
 *                   core's defaults)
 *   -l              list the core's options
 *   -s DIR, -w DIR  the system (BIOS) and the save folder (default: .)
 *   -p FRAME:FILE   write that frame's picture as a PNG
 *   -t N            state test at frame N: save, play 60 frames, load, play
 *                   the same 60 again; "replay same" when both have the
 *                   same pictures
 *   -S FRAME:FILE   write a save state there, and say the picture 60 frames
 *                   later
 *   -L FRAME:FILE   load that state at FRAME in a fresh run, and say the
 *                   picture 60 frames later: the start of a resumed game.
 *                   As often as needed: a player loads more than once
 *   -r FRAME        reset the game there, as FN > Reset does, and say how many
 *                   of the pictures after it are those after the start
 *   -m FILE         load the battery save (the .srm) before the first frame
 *   -M FILE         write it at the end
 *   -A FILE         write the sound: 16 bit, stereo, no header
 *   -H FILE         write the sum of each picture, a line a frame: two runs
 *                   that show the same, one of them later, have the same sums
 *   -z ARCHIVE      GAME came out of this archive: a core that takes the
 *                   file's contents is told "ARCHIVE#GAME", as RetroArch
 *                   does (try-core.sh unpacks a zip and says so); one that
 *                   wants a path is told GAME's own
 *   -I              only say what the core is and which files it takes
 *   -v              the core's own log too
 *
 * One line per fact, "name: value". "run" holds a sum of all pictures and one
 * of all sound: two builds with the same line played the same. Exit: 0 it
 * ran, 1 it did not (the last line says why), 2 usage.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "libretro.h"

#define MAX_OPTS	512
#define MAX_PRESS	256
#define MAX_KEYS	8	/* in one press */
#define MAX_SHOTS	32
#define MAX_TYPES	16
#define MAX_STATES	8	/* -L */
#define REPLAY		60	/* frames compared after a state is loaded */

static void die(const char *fmt, ...) __attribute__((format(printf, 1, 2), noreturn));
static void die(const char *fmt, ...)
{
	va_list ap;

	printf("FAILED: ");
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	printf("\n");
	fflush(stdout);
	_exit(1);
}

/* ---------------------------------------------------------------- core */

static struct {
	void (*set_environment)(retro_environment_t);
	void (*set_video_refresh)(retro_video_refresh_t);
	void (*set_audio_sample)(retro_audio_sample_t);
	void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
	void (*set_input_poll)(retro_input_poll_t);
	void (*set_input_state)(retro_input_state_t);
	void (*init)(void);
	void (*deinit)(void);
	unsigned (*api_version)(void);
	void (*get_system_info)(struct retro_system_info *);
	void (*get_system_av_info)(struct retro_system_av_info *);
	void (*set_controller_port_device)(unsigned, unsigned);
	void (*run)(void);
	void (*reset)(void);
	size_t (*serialize_size)(void);
	bool (*serialize)(void *, size_t);
	bool (*unserialize)(const void *, size_t);
	bool (*load_game)(const struct retro_game_info *);
	void (*unload_game)(void);
	void *(*get_memory_data)(unsigned);
	size_t (*get_memory_size)(unsigned);
} core;

static void *sym(void *h, const char *name)
{
	void *p = dlsym(h, name);

	if (!p)
		die("the core has no %s", name);
	return p;
}

#define SYM(h, name) (*(void **)&core.name = sym(h, "retro_" #name))

static void load_core(const char *path)
{
	/* RetroArch opens a core like this: a symbol nobody has fails here */
	void *h = dlopen(path, RTLD_LAZY);

	if (!h)
		die("dlopen: %s", dlerror());
	/* and with every symbol asked for now, so that a missing one in a
	 * rarely used function is found on the PC */
	if (!dlopen(path, RTLD_NOW | RTLD_NOLOAD))
		printf("warning: unresolved: %s\n", dlerror());
	SYM(h, set_environment);
	SYM(h, set_video_refresh);
	SYM(h, set_audio_sample);
	SYM(h, set_audio_sample_batch);
	SYM(h, set_input_poll);
	SYM(h, set_input_state);
	SYM(h, init);
	SYM(h, deinit);
	SYM(h, api_version);
	SYM(h, get_system_info);
	SYM(h, get_system_av_info);
	SYM(h, set_controller_port_device);
	SYM(h, run);
	SYM(h, reset);
	SYM(h, serialize_size);
	SYM(h, serialize);
	SYM(h, unserialize);
	SYM(h, load_game);
	SYM(h, unload_game);
	SYM(h, get_memory_data);
	SYM(h, get_memory_size);
}

/* ------------------------------------------------------------- options */

static struct { char *key, *def, *val, *values; } opts[MAX_OPTS];
static int nopts;
static struct { const char *key, *val; } sets[64];
static int nsets;
static int list_opts;

static void add_opt(const char *key, const char *def, const char *values)
{
	int i;

	for (i = 0; i < nopts; i++)
		if (!strcmp(opts[i].key, key))
			break;
	if (i == nopts) {
		if (nopts == MAX_OPTS)
			return;
		nopts++;
	} else {
		free(opts[i].key);
		free(opts[i].def);
		free(opts[i].val);
		free(opts[i].values);
	}
	opts[i].key = strdup(key);
	opts[i].def = strdup(def ? def : "");
	opts[i].val = strdup(def ? def : "");
	opts[i].values = strdup(values ? values : "");
	for (int k = 0; k < nsets; k++)
		if (!strcmp(sets[k].key, key)) {
			free(opts[i].val);
			opts[i].val = strdup(sets[k].val);
		}
}

/* "Description; first|second|...": the first value is the default */
static void set_variables(const struct retro_variable *v)
{
	for (; v && v->key; v++) {
		const char *s = v->value ? strstr(v->value, "; ") : NULL;
		char def[256];

		s = s ? s + 2 : v->value ? v->value : "";
		snprintf(def, sizeof(def), "%.*s", (int)strcspn(s, "|"), s);
		add_opt(v->key, def, s);
	}
}

static void join(char *dst, size_t n, const struct retro_core_option_value *v)
{
	size_t at = 0;

	dst[0] = 0;
	for (; v->value && at + 2 < n; v++)
		at += (size_t)snprintf(dst + at, n - at, "%s%s",
				       at ? "|" : "", v->value);
}

static void set_options_v1(const struct retro_core_option_definition *d)
{
	char vals[4096];

	for (; d && d->key; d++) {
		join(vals, sizeof(vals), d->values);
		add_opt(d->key, d->default_value ? d->default_value :
			d->values[0].value, vals);
	}
}

static void set_options_v2(const struct retro_core_options_v2 *o)
{
	const struct retro_core_option_v2_definition *d = o ? o->definitions :
							      NULL;
	char vals[4096];

	for (; d && d->key; d++) {
		join(vals, sizeof(vals), d->values);
		add_opt(d->key, d->default_value ? d->default_value :
			d->values[0].value, vals);
	}
}

static const char *get_opt(const char *key)
{
	int i;

	for (i = 0; i < nopts; i++)
		if (!strcmp(opts[i].key, key))
			return opts[i].val;
	return NULL;
}

/* --------------------------------------------------------- environment */

static const char *system_dir = ".", *save_dir = ".";
static int verbose, want_shutdown, no_game_ok, rotation = -1;
static enum retro_pixel_format format = RETRO_PIXEL_FORMAT_0RGB1555;
static struct retro_game_geometry geom;
static int geom_changes;
static retro_keyboard_event_t key_event;
static struct retro_frame_time_callback frame_time;
static struct retro_audio_callback audio_cb;
static struct retro_disk_control_ext_callback disks;
static bool opt_update;
/* the file types that a core takes otherwise than its info says */
static struct { char *types; bool path, keep; } types[MAX_TYPES];
static int ntypes;
static struct retro_game_info_ext game_ext;

static void log_cb(enum retro_log_level level, const char *fmt, ...)
{
	va_list ap;

	if (level < RETRO_LOG_WARN && !verbose)
		return;
	printf("core log: ");
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	if (!*fmt || fmt[strlen(fmt) - 1] != '\n')
		printf("\n");
}

static retro_time_t usec(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (retro_time_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static uint64_t cpu_features(void)
{
	return 0;
}

static retro_perf_tick_t perf_ticks(void)
{
	return (retro_perf_tick_t)usec();
}

static void perf_none(struct retro_perf_counter *c)
{
	(void)c;
}

static void perf_log(void)
{
}

static bool rumble_none(unsigned port, enum retro_rumble_effect e, uint16_t s)
{
	(void)port;
	(void)e;
	(void)s;
	return false;
}

/* What RetroArch 1.22 answers on the console, as far as a core can tell;
 * what it has not (hardware rendering, a network, a camera) is refused */
static bool environment(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((struct retro_log_callback *)data)->log = log_cb;
		return true;
	case RETRO_ENVIRONMENT_GET_PERF_INTERFACE: {
		struct retro_perf_callback *p = data;

		p->get_time_usec = usec;
		p->get_cpu_features = cpu_features;
		p->get_perf_counter = perf_ticks;
		p->perf_register = perf_none;
		p->perf_start = perf_none;
		p->perf_stop = perf_none;
		p->perf_log = perf_log;
		return true;
	}
	case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE:
		((struct retro_rumble_interface *)data)->set_rumble_state =
			rumble_none;
		return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY:
		*(const char **)data = system_dir;
		return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*(const char **)data = save_dir;
		return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE:
		*(bool *)data = true;
		return true;
	case RETRO_ENVIRONMENT_GET_OVERSCAN:
		*(bool *)data = false;
		return true;
	case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
		return true;
	case RETRO_ENVIRONMENT_GET_LANGUAGE:
		*(unsigned *)data = RETRO_LANGUAGE_ENGLISH;
		return true;
	case RETRO_ENVIRONMENT_GET_USERNAME:
		*(const char **)data = NULL;
		return true;
	case RETRO_ENVIRONMENT_GET_INPUT_DEVICE_CAPABILITIES:
		*(uint64_t *)data = 1u << RETRO_DEVICE_JOYPAD |
				    1u << RETRO_DEVICE_KEYBOARD |
				    1u << RETRO_DEVICE_MOUSE |
				    1u << RETRO_DEVICE_ANALOG;
		return true;
	case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE:
		*(int *)data = 3;
		return true;
	case RETRO_ENVIRONMENT_GET_FASTFORWARDING:
		*(bool *)data = false;
		return true;
	case RETRO_ENVIRONMENT_GET_MESSAGE_INTERFACE_VERSION:
	case RETRO_ENVIRONMENT_GET_DISK_CONTROL_INTERFACE_VERSION:
		*(unsigned *)data = 1;
		return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		format = *(const enum retro_pixel_format *)data;
		return format <= RETRO_PIXEL_FORMAT_RGB565;
	case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
		*(unsigned *)data = 2;
		return true;
	case RETRO_ENVIRONMENT_SET_VARIABLES:
		set_variables(data);
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
		set_options_v1(data);
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
		set_options_v1(((const struct retro_core_options_intl *)
				data)->us);
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
		set_options_v2(data);
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
		set_options_v2(((const struct retro_core_options_v2_intl *)
				data)->us);
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable *v = data;

		v->value = get_opt(v->key);
		return v->value != NULL;
	}
	case RETRO_ENVIRONMENT_SET_VARIABLE: {
		const struct retro_variable *v = data;

		if (!v)
			return true;
		for (int i = 0; i < nopts; i++)
			if (!strcmp(opts[i].key, v->key)) {
				free(opts[i].val);
				opts[i].val = strdup(v->value);
				opt_update = true;
				return true;
			}
		return false;
	}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool *)data = opt_update;
		opt_update = false;
		return true;
	case RETRO_ENVIRONMENT_SET_GEOMETRY:
		geom = *(const struct retro_game_geometry *)data;
		geom_changes++;
		return true;
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
		const struct retro_system_av_info *a = data;

		if (!a)
			return false;
		geom = a->geometry;
		geom_changes++;
		printf("av change: %ux%u fps %.4f rate %.0f\n",
		       geom.base_width, geom.base_height, a->timing.fps,
		       a->timing.sample_rate);
		return true;
	}
	case RETRO_ENVIRONMENT_SET_ROTATION:
		rotation = (int)*(const unsigned *)data;
		return true;
	case RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE: {
		const struct retro_system_content_info_override *o = data;

		for (ntypes = 0; o && o->extensions && ntypes < MAX_TYPES; o++) {
			types[ntypes].types = strdup(o->extensions);
			types[ntypes].path = o->need_fullpath;
			types[ntypes++].keep = o->persistent_data;
		}
		return true;
	}
	case RETRO_ENVIRONMENT_GET_GAME_INFO_EXT:
		if (!game_ext.full_path)
			return false;
		*(const struct retro_game_info_ext **)data = &game_ext;
		return true;
	case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
		no_game_ok = *(const bool *)data;
		return true;
	case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK:
		key_event = ((const struct retro_keyboard_callback *)
			     data)->callback;
		return true;
	case RETRO_ENVIRONMENT_SET_FRAME_TIME_CALLBACK:
		frame_time = *(const struct retro_frame_time_callback *)data;
		return true;
	case RETRO_ENVIRONMENT_SET_AUDIO_CALLBACK:
		if (data)	/* NULL only asks whether there is one */
			audio_cb = *(const struct retro_audio_callback *)data;
		return true;
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
		/* NULL takes it back (Genesis Plus GX with a cartridge) */
		memset(&disks, 0, sizeof(disks));
		if (data)
			memcpy(&disks, data, sizeof(struct retro_disk_control_callback));
		return true;
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
		memset(&disks, 0, sizeof(disks));
		if (data)
			disks = *(const struct retro_disk_control_ext_callback *)data;
		return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE:
		printf("core message: %s\n",
		       ((const struct retro_message *)data)->msg);
		return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE_EXT:
		printf("core message: %s\n",
		       ((const struct retro_message_ext *)data)->msg);
		return true;
	case RETRO_ENVIRONMENT_SHUTDOWN:
		want_shutdown = 1;
		return true;
	case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
		if (verbose) {
			const struct retro_input_descriptor *d = data;

			for (; d && d->description; d++)
				if (!d->port)
					printf("button: device %u id %u: %s\n",
					       d->device, d->id, d->description);
		}
		return true;
	case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
	case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
	case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
	case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
	case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
	case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK:
	case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY:
	case RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK:
		return true;
	default:
		return false;
	}
}

/* ----------------------------------------------------- video and sound */

static uint8_t *pic;		/* the last picture, RGB888 */
static unsigned pic_w, pic_h;
static size_t pic_cap;
static long drawn, dupes;
static uint32_t pic_hash;	/* of the last picture */
static uint32_t pic_sum = 2166136261u;	/* of all pictures shown */
static unsigned size_changes;

static uint32_t fnv(uint32_t h, const void *data, size_t n)
{
	const uint8_t *p = data;

	while (n--)
		h = (h ^ *p++) * 16777619u;
	return h;
}

static void video_cb(const void *data, unsigned w, unsigned h, size_t pitch)
{
	size_t need = (size_t)w * h * 3;
	unsigned x, y;
	uint8_t *o;

	if (!data) {
		dupes++;
		return;
	}
	if (data == RETRO_HW_FRAME_BUFFER_VALID)
		die("the core draws with a graphics chip");
	if (!w || !h || w > 4096 || h > 4096)
		die("a picture of %ux%u", w, h);
	if (need > pic_cap) {
		free(pic);
		pic = malloc(need);
		if (!pic)
			die("no memory for a picture of %ux%u", w, h);
		pic_cap = need;
	}
	if (pic_w && (w != pic_w || h != pic_h))
		size_changes++;
	pic_w = w;
	pic_h = h;
	o = pic;
	for (y = 0; y < h; y++) {
		const uint8_t *row = (const uint8_t *)data + y * pitch;

		for (x = 0; x < w; x++, o += 3) {
			uint32_t v;

			switch (format) {
			case RETRO_PIXEL_FORMAT_XRGB8888:
				v = ((const uint32_t *)row)[x];
				o[0] = (uint8_t)(v >> 16);
				o[1] = (uint8_t)(v >> 8);
				o[2] = (uint8_t)v;
				break;
			case RETRO_PIXEL_FORMAT_RGB565:
				v = ((const uint16_t *)row)[x];
				o[0] = (uint8_t)((v >> 11) * 255 / 31);
				o[1] = (uint8_t)((v >> 5 & 63) * 255 / 63);
				o[2] = (uint8_t)((v & 31) * 255 / 31);
				break;
			default:
				v = ((const uint16_t *)row)[x];
				o[0] = (uint8_t)((v >> 10 & 31) * 255 / 31);
				o[1] = (uint8_t)((v >> 5 & 31) * 255 / 31);
				o[2] = (uint8_t)((v & 31) * 255 / 31);
				break;
			}
		}
	}
	pic_hash = fnv(fnv(2166136261u, &w, sizeof(w)), pic, need);
	drawn++;
}

/* how many colours the last picture has, up to 999 */
static int colours(void)
{
	static uint32_t seen[999];
	size_t i, n = (size_t)pic_w * pic_h;
	int k, c = 0;

	for (i = 0; i < n && c < 999; i++) {
		uint32_t v = (uint32_t)pic[i * 3] << 16 |
			     (uint32_t)pic[i * 3 + 1] << 8 | pic[i * 3 + 2];

		for (k = c - 1; k >= 0 && seen[k] != v; k--)
			;
		if (k < 0)
			seen[c++] = v;
	}
	return c;
}

static long snd_frames, snd_loud;
static int snd_peak;
static uint32_t snd_sum = 2166136261u;
static FILE *snd_file;

static void sound(int16_t l, int16_t r)
{
	int a = abs((int)l), b = abs((int)r);
	int16_t both[2] = { l, r };

	snd_sum = (snd_sum ^ (uint16_t)l) * 16777619u;
	snd_sum = (snd_sum ^ (uint16_t)r) * 16777619u;
	if (snd_file)
		fwrite(both, sizeof(both), 1, snd_file);
	if (b > a)
		a = b;
	if (a > snd_peak)
		snd_peak = a;
	snd_loud += a > 64;
	snd_frames++;
}

static size_t audio_batch(const int16_t *data, size_t frames)
{
	size_t i;

	for (i = 0; i < frames; i++)
		sound(data[i * 2], data[i * 2 + 1]);
	return frames;
}

/* --------------------------------------------------------------- input */

static const char *const names[] = {
	"b", "y", "select", "start", "up", "down", "left", "right", "a", "x",
	"l", "r", "l2", "r2", "l3", "r3",
};
static struct press {
	long at, hold;
	uint32_t pad;
	unsigned key[MAX_KEYS];	/* RETROK_* */
	int nkey;
} press[MAX_PRESS];
static int npress;
static long frame, first_frame;
static uint32_t pad_now;

static void parse_input(char *list)
{
	char *tok, *save, *n, *save2;

	for (tok = strtok_r(list, ",", &save); tok;
	     tok = strtok_r(NULL, ",", &save)) {
		struct press *p = &press[npress];
		char *colon = strchr(tok, ':'), *slash;

		if (!colon || npress == MAX_PRESS)
			die("bad -i: %s", tok);
		*colon++ = 0;
		p->at = atol(tok);
		p->hold = 6;
		slash = strchr(colon, '/');
		if (slash) {
			*slash++ = 0;
			p->hold = atol(slash);
		}
		for (n = strtok_r(colon, "+", &save2); n;
		     n = strtok_r(NULL, "+", &save2)) {
			unsigned i;

			if (!strncmp(n, "key", 3) && n[3]) {
				if (p->nkey == MAX_KEYS)
					die("more than %d keys at once", MAX_KEYS);
				p->key[p->nkey++] = (unsigned)atoi(n + 3);
				continue;
			}
			for (i = 0; i < 16 && strcmp(names[i], n); i++)
				;
			if (i == 16)
				die("no button called %s", n);
			p->pad |= 1u << i;
		}
		npress++;
	}
}

static void poll_cb(void)
{
}

static bool held(const struct press *p)
{
	return frame >= p->at && frame < p->at + p->hold;
}

static bool key_down(unsigned key)
{
	int i, k;

	for (i = 0; i < npress; i++)
		for (k = 0; k < press[i].nkey; k++)
			if (press[i].key[k] == key && held(&press[i]))
				return true;
	return false;
}

static int16_t input_cb(unsigned port, unsigned device, unsigned index,
			unsigned id)
{
	(void)index;
	if (port)
		return 0;
	if ((device & RETRO_DEVICE_MASK) == RETRO_DEVICE_KEYBOARD)
		return id && key_down(id);
	if ((device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD)
		return 0;
	if (id == RETRO_DEVICE_ID_JOYPAD_MASK)
		return (int16_t)pad_now;
	return id < 16 && (pad_now >> id & 1);
}

static void input_frame(void)
{
	int i, k;

	pad_now = 0;
	for (i = 0; i < npress; i++) {
		const struct press *p = &press[i];

		if (held(p))
			pad_now |= p->pad;
		for (k = 0; key_event && k < p->nkey; k++) {
			unsigned key = p->key[k];

			if (held(p) && (frame == p->at || frame == first_frame))
				key_event(true, key, key < 128 ? key : 0, 0);
			if (frame == p->at + p->hold)
				key_event(false, key, 0, 0);
		}
	}
}

/* --------------------------------------------------------------- files */

static void *read_file(const char *path, size_t *n)
{
	struct stat st;
	void *buf;
	FILE *f = fopen(path, "rb");

	if (!f || fstat(fileno(f), &st))
		die("%s: %s", path, strerror(errno));
	buf = malloc((size_t)st.st_size + 1);
	if (!buf || fread(buf, 1, (size_t)st.st_size, f) != (size_t)st.st_size)
		die("%s: cannot be read", path);
	((char *)buf)[st.st_size] = 0;
	fclose(f);
	*n = (size_t)st.st_size;
	return buf;
}

/* t is one of the types "a|b|c" */
static bool type_in(const char *list, const char *t)
{
	size_t n = strlen(t);

	for (; list; list = strchr(list, '|') ? strchr(list, '|') + 1 : NULL)
		if (strcspn(list, "|") == n && !strncasecmp(list, t, n))
			return true;
	return false;
}

/* The game as RetroArch hands it over (content_file_load() in its
 * tasks/task_content.c): its path and, for a core that does not want the path
 * alone, its contents; and both again for GET_GAME_INFO_EXT */
static void game_file(struct retro_game_info *g, const char *path,
		      const char *archive, bool need_path)
{
	const char *base = strrchr(path, '/');
	const char *dot;
	char *type, *full = NULL, *dir, *name, *s;
	int i;

	base = base ? base + 1 : path;
	dot = strrchr(base, '.');
	type = strdup(dot ? dot + 1 : "");
	for (s = type; *s; s++)
		*s = (char)tolower((unsigned char)*s);
	for (i = 0; i < ntypes; i++)
		if (type_in(types[i].types, type)) {
			need_path = types[i].path;
			game_ext.persistent_data = types[i].keep;
			break;
		}
	if (access(path, R_OK))
		die("%s: %s", path, strerror(errno));
	if (need_path) {
		archive = NULL;
	} else {
		g->data = read_file(path, &g->size);
		if (!g->size)
			die("%s: empty", path);
	}
	if (archive && asprintf(&full, "%s#%s", archive, base) < 0)
		die("no memory");
	/* the folder and the name: of the archive, or of the file */
	dir = strdup(archive ? archive : path);
	s = strrchr(dir, '/');
	name = strdup(s ? s + 1 : dir);
	if (s)
		*s = 0;
	if (strrchr(name, '.'))
		*strrchr(name, '.') = 0;
	g->path = full ? full : path;
	game_ext.full_path = g->path;
	game_ext.archive_path = archive;
	game_ext.archive_file = archive ? base : NULL;
	game_ext.file_in_archive = archive != NULL;
	game_ext.dir = s ? dir : ".";
	game_ext.name = name;
	game_ext.ext = type;
	game_ext.data = g->data;
	game_ext.size = g->size;
}

static void write_file(const char *path, const void *data, size_t n)
{
	FILE *f = fopen(path, "wb");

	if (!f || fwrite(data, 1, n, f) != n || fclose(f))
		die("%s: %s", path, strerror(errno));
}

static uint32_t crc32_of(uint32_t c, const uint8_t *p, size_t n)
{
	int k;

	c = ~c;
	while (n--) {
		c ^= *p++;
		for (k = 0; k < 8; k++)
			c = c >> 1 ^ (c & 1 ? 0xedb88320u : 0);
	}
	return ~c;
}

static void be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static void chunk(FILE *f, const char *type, const uint8_t *data, size_t n)
{
	uint8_t b[4];
	uint8_t *all = malloc(n + 4);

	if (!all)
		die("no memory for a PNG");
	memcpy(all, type, 4);
	if (n)
		memcpy(all + 4, data, n);
	be32(b, (uint32_t)n);
	fwrite(b, 1, 4, f);
	fwrite(all, 1, n + 4, f);
	be32(b, crc32_of(0, all, n + 4));
	fwrite(b, 1, 4, f);
	free(all);
}

/* a PNG with stored (not packed) data: no zlib needed */
static void write_png(const char *path)
{
	size_t line = (size_t)pic_w * 3 + 1, raw = line * pic_h, at = 0, o = 0;
	size_t cap = raw + raw / 65535 * 5 + 16;
	uint8_t *r = malloc(raw ? raw : 1), *z = malloc(cap), hd[13];
	uint32_t a = 1, b = 0;
	unsigned y;
	int bad;
	FILE *f = fopen(path, "wb");

	if (!f || !r || !z)
		die("%s: cannot be written", path);
	for (y = 0; y < pic_h; y++) {
		r[y * line] = 0;
		memcpy(r + y * line + 1, pic + (size_t)y * pic_w * 3, line - 1);
	}
	z[o++] = 0x78;
	z[o++] = 0x01;
	do {
		size_t n = raw - at > 65535 ? 65535 : raw - at;

		z[o++] = at + n == raw;
		z[o++] = (uint8_t)n;
		z[o++] = (uint8_t)(n >> 8);
		z[o++] = (uint8_t)~n;
		z[o++] = (uint8_t)(~n >> 8);
		memcpy(z + o, r + at, n);
		o += n;
		at += n;
	} while (at < raw);
	for (at = 0; at < raw; at++) {
		a = (a + r[at]) % 65521;
		b = (b + a) % 65521;
	}
	be32(z + o, b << 16 | a);
	o += 4;
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
	be32(hd, pic_w);
	be32(hd + 4, pic_h);
	hd[8] = 8;
	hd[9] = 2;
	hd[10] = hd[11] = hd[12] = 0;
	chunk(f, "IHDR", hd, sizeof(hd));
	chunk(f, "IDAT", z, o);
	chunk(f, "IEND", NULL, 0);
	bad = ferror(f);
	if (fclose(f) || bad)
		die("%s: cannot be written", path);
	free(r);
	free(z);
}

/* ----------------------------------------------------------------- run */

static double fps = 60;
static double cpu_total, cpu_worst;
static long cpu_frames;

static double cpu_now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void one_frame(void)
{
	double t0, t;

	input_frame();
	if (frame_time.callback)
		frame_time.callback((retro_usec_t)(1e6 / fps));
	t0 = cpu_now();
	core.run();
	if (audio_cb.callback)
		audio_cb.callback();
	t = cpu_now() - t0;
	pic_sum = (pic_sum ^ pic_hash) * 16777619u;
	cpu_total += t;
	cpu_frames++;
	if (t > cpu_worst && cpu_frames > 10)
		cpu_worst = t;
	frame++;
}

static struct at_file {
	long at;
	const char *file;
} shots[MAX_SHOTS], states_in[MAX_STATES], state_out = { -1, NULL };
static int nshots, nstates_in;
static FILE *sum_file;
static long tell_at = -1, reset_at = -1;
static uint32_t *since_start;	/* the pictures up to the reset */
static long resets_same;

static void save_state(void)
{
	size_t n = core.serialize_size();
	void *p = calloc(1, n ? n : 1);

	if (!p || !n || !core.serialize(p, n))
		die("no state to write (size %zu)", n);
	write_file(state_out.file, p, n);
	printf("state file: wrote %zu bytes at frame %ld\n", n, frame);
	state_out.at = -1;
	tell_at = frame + REPLAY;
	free(p);
}

/* RetroArch keeps the state of now before it loads one, to undo the load. FB
 * Alpha counts on it: it refuses a state while nobody has asked for the size */
static void keep_state(void)
{
	size_t n = core.serialize_size();
	void *p = malloc(n ? n : 1);

	if (p && n)
		core.serialize(p, n);
	free(p);
}

/* one frame, with what the options ask for at it */
static void step(void)
{
	size_t n;
	void *p;
	int i;

	for (i = 0; i < nstates_in; i++) {
		bool ok;

		if (frame != states_in[i].at)
			continue;
		p = read_file(states_in[i].file, &n);
		keep_state();
		ok = core.unserialize(p, n);
		printf("state file: loaded %zu bytes at frame %ld: %s\n",
		       n, frame, ok ? "ok" : "REFUSED");
		states_in[i].at = -1;
		tell_at = frame + REPLAY;
		free(p);
	}
	if (frame == state_out.at)
		save_state();
	if (frame == reset_at)
		core.reset();
	one_frame();
	if (sum_file)
		fprintf(sum_file, "%ld %08x\n", frame, pic_hash);
	if (reset_at >= 0 && frame <= reset_at)
		since_start[frame - 1] = pic_hash;
	else if (reset_at >= 0 && frame <= 2 * reset_at)
		resets_same += since_start[frame - 1 - reset_at] == pic_hash;
	if (frame == tell_at)
		printf("state file: picture %d frames later: %08x\n",
		       REPLAY, pic_hash);
	for (i = 0; i < nshots; i++)
		if (frame == shots[i].at && pic) {
			write_png(shots[i].file);
			printf("picture: frame %ld, %ux%u, %d colours, %08x: %s\n",
			       frame, pic_w, pic_h, colours(), pic_hash,
			       shots[i].file);
		}
}

/* save, play on, load, play the same again */
static void state_test(void)
{
	size_t n = core.serialize_size(), n2;
	uint32_t h[REPLAY];
	char later[40] = "";
	long at = frame;
	void *buf;
	int i;

	if (!n) {
		printf("state: size=0 (the core has no save states)\n");
		return;
	}
	buf = malloc(n);
	if (!buf)
		die("no memory for a state of %zu bytes", n);
	if (!core.serialize(buf, n)) {
		printf("state: size=%zu save FAILED\n", n);
		free(buf);
		return;
	}
	for (i = 0; i < REPLAY; i++) {
		one_frame();
		h[i] = pic_hash;
	}
	n2 = core.serialize_size();
	if (n2 != n)
		snprintf(later, sizeof(later), " (size later %zu)", n2);
	if (!core.unserialize(buf, n)) {
		printf("state: size=%zu save ok%s load FAILED\n", n, later);
		free(buf);
		return;
	}
	frame = at;
	for (i = 0; i < REPLAY; i++) {
		step();
		if (h[i] != pic_hash)
			break;
	}
	if (i < REPLAY)
		printf("state: size=%zu save ok%s load ok replay DIFFERS from frame %d\n",
		       n, later, i);
	else
		printf("state: size=%zu save ok%s load ok replay same\n",
		       n, later);
	while (frame < at + REPLAY)
		step();
	free(buf);
}

static struct at_file parse_at(char *s)
{
	struct at_file a;
	char *colon = strchr(s, ':');

	if (!colon)
		die("FRAME:FILE expected: %s", s);
	*colon = 0;
	a.at = atol(s);
	a.file = colon + 1;
	return a;
}

static long rss_kb(void)
{
	char line[128];
	long kb = 0;
	FILE *f = fopen("/proc/self/status", "r");

	while (f && fgets(line, sizeof(line), f))
		if (!strncmp(line, "VmHWM:", 6))
			kb = atol(line + 6);
	if (f)
		fclose(f);
	return kb;
}

int main(int argc, char **argv)
{
	struct retro_system_info info = { 0 };
	struct retro_system_av_info av = { 0 };
	struct retro_game_info game = { 0 };
	const char *srm_in = NULL, *srm_out = NULL, *archive = NULL;
	long nframes = 600, state_at = -1;
	struct mallinfo2 mi;
	size_t n;
	void *p;
	int c, i, only_info = 0;

	setvbuf(stdout, NULL, _IOLBF, 0);
	while ((c = getopt(argc, argv, "+n:i:f:o:ls:w:p:t:S:L:r:m:M:A:H:z:Iv")) != -1)
		switch (c) {
		case 'n': nframes = atol(optarg); break;
		case 'i': parse_input(optarg); break;
		case 'f': frame = first_frame = atol(optarg); break;
		case 'o': {
			char *eq = strchr(optarg, '=');

			if (!eq || nsets == 64)
				die("-o KEY=VALUE expected: %s", optarg);
			*eq = 0;
			sets[nsets].key = optarg;
			sets[nsets++].val = eq + 1;
			break;
		}
		case 'l': list_opts = 1; break;
		case 's': system_dir = optarg; break;
		case 'w': save_dir = optarg; break;
		case 'p':
			if (nshots == MAX_SHOTS)
				die("too many -p");
			shots[nshots++] = parse_at(optarg);
			break;
		case 't': state_at = atol(optarg); break;
		case 'S': state_out = parse_at(optarg); break;
		case 'L':
			if (nstates_in == MAX_STATES)
				die("too many -L");
			states_in[nstates_in++] = parse_at(optarg);
			break;
		case 'r': reset_at = atol(optarg); break;
		case 'm': srm_in = optarg; break;
		case 'M': srm_out = optarg; break;
		case 'A':
			snd_file = fopen(optarg, "wb");
			if (!snd_file)
				die("%s: %s", optarg, strerror(errno));
			break;
		case 'H':
			sum_file = fopen(optarg, "w");
			if (!sum_file)
				die("%s: %s", optarg, strerror(errno));
			break;
		case 'z': archive = optarg; break;
		case 'I': only_info = 1; break;
		case 'v': verbose = 1; break;
		default:
			fprintf(stderr, "usage: coretest [options] CORE.so [GAME]\n");
			return 2;
		}
	if (optind >= argc) {
		fprintf(stderr, "usage: coretest [options] CORE.so [GAME]\n");
		return 2;
	}
	if (reset_at >= 0) {
		since_start = calloc((size_t)reset_at + 1, sizeof(*since_start));
		if (!since_start || first_frame)
			die("-r %ld: not possible%s", reset_at,
			    first_frame ? " with -f" : "");
	}
	load_core(argv[optind]);
	if (core.api_version() != RETRO_API_VERSION)
		die("libretro API %u", core.api_version());
	core.get_system_info(&info);
	printf("core: %s %s; files: %s; needs the path: %d; zip kept: %d\n",
	       info.library_name, info.library_version,
	       info.valid_extensions ? info.valid_extensions : "-",
	       info.need_fullpath, info.block_extract);
	if (only_info)
		return 0;
	/* the order RetroArch uses */
	core.set_environment(environment);
	core.set_video_refresh(video_cb);
	core.set_audio_sample(sound);
	core.set_audio_sample_batch(audio_batch);
	core.set_input_poll(poll_cb);
	core.set_input_state(input_cb);
	core.init();
	if (optind + 1 < argc)
		game_file(&game, argv[optind + 1], archive, info.need_fullpath);
	else if (!no_game_ok)
		die("this core needs a game file");
	if (!core.load_game(game.path ? &game : NULL))
		die("the core refused the game");
	/* RetroArch frees the contents now: a core that reads them later without
	 * having asked to keep them finds nonsense here */
	if (game.data && !game_ext.persistent_data) {
		memset((void *)game.data, 0xa5, game.size);
		free((void *)game.data);
	}
	if (list_opts)
		for (i = 0; i < nopts; i++)
			printf("option: %s = %s%s [%s]\n", opts[i].key,
			       opts[i].val, strcmp(opts[i].val, opts[i].def) ?
			       " (set)" : "", opts[i].values);
	core.get_system_av_info(&av);
	geom = av.geometry;
	fps = av.timing.fps > 1 ? av.timing.fps : 60;
	printf("video: %ux%u (at most %ux%u), aspect %.3f, %.4f fps, sound %.0f Hz, pixels %s\n",
	       geom.base_width, geom.base_height, geom.max_width,
	       geom.max_height, geom.aspect_ratio, av.timing.fps,
	       av.timing.sample_rate,
	       format == RETRO_PIXEL_FORMAT_XRGB8888 ? "XRGB8888" :
	       format == RETRO_PIXEL_FORMAT_RGB565 ? "RGB565" : "0RGB1555");
	core.set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
	if (audio_cb.set_state)
		audio_cb.set_state(true);
	n = core.get_memory_size(RETRO_MEMORY_SAVE_RAM);
	printf("battery save: %zu bytes; clock: %zu bytes\n", n,
	       core.get_memory_size(RETRO_MEMORY_RTC));
	if (srm_in && n) {
		size_t fn;
		void *d = read_file(srm_in, &fn);

		p = core.get_memory_data(RETRO_MEMORY_SAVE_RAM);
		if (p)
			memcpy(p, d, fn < n ? fn : n);
		printf("battery save read: %zu bytes%s\n", fn < n ? fn : n,
		       fn == n ? "" : " (the file has another size)");
		free(d);
	}

	while (frame < nframes && !want_shutdown) {
		if (frame == state_at) {
			state_at = -1;
			state_test();
		}
		step();
	}
	/* a state at the very end is what the console does on leaving a game:
	 * RetroArch writes it, asks for the size once more (it keeps a copy of
	 * the file it replaces) and then unloads the game */
	if (frame == state_out.at) {
		save_state();
		core.serialize_size();
	}
	if (reset_at >= 0 && frame > reset_at)
		printf("reset: at frame %ld; of the %ld pictures after it %ld are those after the start\n",
		       reset_at, (frame < 2 * reset_at ? frame : 2 * reset_at) -
		       reset_at, resets_same);
	if (want_shutdown)
		printf("the core asked to quit at frame %ld\n", frame);
	printf("pictures: %ld drawn, %ld repeated, last %ux%u, %d colours, sizes changed %u, geometry changed %d%s\n",
	       drawn, dupes, pic_w, pic_h, pic ? colours() : 0, size_changes,
	       geom_changes, rotation > 0 ? ", ROTATED" : "");
	printf("sound: %ld samples (%.0f a second), %ld loud, peak %d\n",
	       snd_frames, cpu_frames ? snd_frames * fps / cpu_frames : 0,
	       snd_loud, snd_peak);
	printf("run: pictures %08x sound %08x\n", pic_sum, snd_sum);
	if (snd_file)
		fclose(snd_file);
	if (sum_file)
		fclose(sum_file);
	if (cpu_frames && cpu_total > 0)
		printf("cpu: %.2f ms a frame, worst %.1f ms: %.0f%% of full speed\n",
		       cpu_total / cpu_frames, cpu_worst,
		       1e5 / fps / (cpu_total / cpu_frames));
	n = core.get_memory_size(RETRO_MEMORY_SAVE_RAM);
	p = core.get_memory_data(RETRO_MEMORY_SAVE_RAM);
	if (srm_out && n && p) {
		write_file(srm_out, p, n);
		printf("battery save written: %zu bytes\n", n);
	}
	mi = mallinfo2();
	printf("memory: %zu KB in use by the core and this program, %ld KB at most resident\n",
	       (mi.uordblks + mi.hblkhd) / 1024, rss_kb());
	core.unload_game();
	core.deinit();
	printf("done: unloaded and ended cleanly\n");
	return 0;
}
