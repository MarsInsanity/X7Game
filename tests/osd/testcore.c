/* a small libretro core: 8 KB of SRAM it fills, and a file of its own it
 * writes only as it is unloaded (as the Neo Geo core's .fs).
 *   X7T_READY   made once the game has run some frames
 *   X7T_NVFILE  written by retro_unload_game()
 *   X7T_SLOW_MS how long that write takes
 *   X7T_CHANGE  the file whose first byte, when it exists, goes to SRAM */
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "libretro.h"

static uint8_t sram[8192];
static uint16_t fb[320 * 240];
static retro_video_refresh_t video;
static retro_input_poll_t poll_cb;
static unsigned frames;

void retro_set_environment(retro_environment_t cb) { (void)cb; }
void retro_set_video_refresh(retro_video_refresh_t cb) { video = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { (void)cb; }
void retro_set_input_poll(retro_input_poll_t cb) { poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb) { (void)cb; }
void retro_init(void) { }
void retro_deinit(void) { }
unsigned retro_api_version(void) { return RETRO_API_VERSION; }
void retro_get_system_info(struct retro_system_info *i)
{
	memset(i, 0, sizeof(*i));
	i->library_name = "x7test";
	i->library_version = "1";
	i->valid_extensions = "bin";
}
void retro_get_system_av_info(struct retro_system_av_info *i)
{
	memset(i, 0, sizeof(*i));
	i->geometry.base_width = i->geometry.max_width = 320;
	i->geometry.base_height = i->geometry.max_height = 240;
	i->timing.fps = 60;
	i->timing.sample_rate = 48000;
}
void retro_set_controller_port_device(unsigned p, unsigned d) { (void)p; (void)d; }
void retro_reset(void) { }
void retro_run(void)
{
	const char *p = getenv("X7T_CHANGE");
	FILE *f;

	poll_cb();
	if (++frames == 10)
		memcpy(sram, "PROGRESS", 8);
	if (p && frames > 10 && (f = fopen(p, "rb"))) {
		int c = fgetc(f);

		if (c != EOF)
			sram[100] = (uint8_t)c;
		fclose(f);
	}
	if (frames == 30 && (p = getenv("X7T_READY")) && (f = fopen(p, "w")))
		fclose(f);
	video(fb, 320, 240, 640);
	usleep(16000);
}
size_t retro_serialize_size(void) { return 0; }
bool retro_serialize(void *d, size_t s) { (void)d; (void)s; return false; }
bool retro_unserialize(const void *d, size_t s) { (void)d; (void)s; return false; }
void retro_cheat_reset(void) { }
void retro_cheat_set(unsigned i, bool e, const char *c) { (void)i; (void)e; (void)c; }
bool retro_load_game(const struct retro_game_info *g) { (void)g; return true; }
bool retro_load_game_special(unsigned t, const struct retro_game_info *g, size_t n)
{ (void)t; (void)g; (void)n; return false; }
void retro_unload_game(void)
{
	const char *p = getenv("X7T_NVFILE"), *ms = getenv("X7T_SLOW_MS");
	FILE *f;

	if (ms) {	/* the whole time, whatever signals arrive */
		struct timespec t = { atoi(ms) / 1000, atoi(ms) % 1000 * 1000000L };

		while (nanosleep(&t, &t) && errno == EINTR)
			;
	}
	if (p && (f = fopen(p, "w"))) {
		fputs("nvram\n", f);
		fclose(f);
	}
}
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
void *retro_get_memory_data(unsigned id)
{ return id == RETRO_MEMORY_SAVE_RAM ? sram : NULL; }
size_t retro_get_memory_size(unsigned id)
{ return id == RETRO_MEMORY_SAVE_RAM ? sizeof(sram) : 0; }
