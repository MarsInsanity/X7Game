// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * A libretro core that does a fixed amount of integer work per frame, for
 * testing x7-bench against a real RetroArch on a PC. It supports save
 * states (so --state can be seen to load: the core says so on stderr).
 *
 *   gcc -shared -fPIC -O2 -I<retroarch>/libretro-common/include \
 *       -o stub_libretro.so stubcore.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libretro.h"

#define W 64
#define H 48

static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_environment_t env_cb;
static retro_input_poll_t poll_cb;
static retro_input_state_t input_cb;
static unsigned short fb[W * H];
static short snd[2 * 800];
static unsigned frames;
static unsigned long work = 200000;

void retro_set_environment(retro_environment_t cb)
{
	bool yes = true;

	env_cb = cb;
	cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &yes);
}
void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
void retro_set_input_poll(retro_input_poll_t cb) { poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb) { input_cb = cb; }
void retro_init(void)
{
	const char *w = getenv("X7_STUB_WORK");

	if (w)
		work = strtoul(w, NULL, 10);
}
void retro_deinit(void) { }
unsigned retro_api_version(void) { return RETRO_API_VERSION; }

void retro_get_system_info(struct retro_system_info *info)
{
	memset(info, 0, sizeof(*info));
	info->library_name = "x7 stub";
	info->library_version = "1";
	info->valid_extensions = "bin|rom";
	info->need_fullpath = false;
}

void retro_get_system_av_info(struct retro_system_av_info *info)
{
	memset(info, 0, sizeof(*info));
	info->geometry.base_width = W;
	info->geometry.base_height = H;
	info->geometry.max_width = W;
	info->geometry.max_height = H;
	info->geometry.aspect_ratio = (float)W / H;
	info->timing.fps = 60.0;
	info->timing.sample_rate = 48000.0;
}

void retro_set_controller_port_device(unsigned port, unsigned device) { (void)port; (void)device; }
void retro_reset(void) { frames = 0; }

void retro_run(void)
{
	volatile unsigned long s = 0;
	unsigned long i;

	poll_cb();
	for (i = 0; i < work; i++)
		s += i * 7;
	for (i = 0; i < W * H; i++)
		fb[i] = (unsigned short)(i + frames + (unsigned)s);
	video_cb(fb, W, H, W * sizeof(fb[0]));
	audio_batch_cb(snd, 800);
	frames++;
}

bool retro_load_game(const struct retro_game_info *game)
{
	enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_RGB565;

	(void)game;
	if (!env_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt))
		return false;
	frames = 0;
	return true;
}

bool retro_load_game_special(unsigned t, const struct retro_game_info *g, size_t n)
{
	(void)t; (void)g; (void)n;
	return false;
}
void retro_unload_game(void) { }
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

size_t retro_serialize_size(void) { return 16; }
bool retro_serialize(void *data, size_t size)
{
	if (size < 16)
		return false;
	memset(data, 0, size);
	memcpy(data, &frames, sizeof(frames));
	return true;
}
bool retro_unserialize(const void *data, size_t size)
{
	if (size < sizeof(frames))
		return false;
	memcpy(&frames, data, sizeof(frames));
	fprintf(stderr, "STUBCORE: state loaded (frame %u)\n", frames);
	return true;
}
void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
void retro_cheat_reset(void) { }
void retro_cheat_set(unsigned i, bool e, const char *c) { (void)i; (void)e; (void)c; }
