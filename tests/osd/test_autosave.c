/* A failed SRAM autosave (RetroArch 0011): the patched autosave_thread()
 * and what it says on screen (autosave.h, taken from the patched save.c by
 * run-tests.sh), on a fake clock. A write that fails is tried again every
 * interval although the SRAM did not change again, the message is shown at
 * most once a minute, and nothing more is written once it succeeded. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int64_t retro_time_t;
typedef struct autosave autosave_t;
typedef int slock_t;
typedef int scond_t;
typedef int sthread_t;

#define AUTOSAVE_FLAG_COMPRESS_FILES (1 << 0)
#define AUTOSAVE_FLAG_QUIT (1 << 1)
#define SRAM_TMP_AUTOSAVE ".tmp-auto"
#define MSG_FAILED_TO_SAVE_SRAM 1
#define MESSAGE_QUEUE_ICON_DEFAULT 0
#define MESSAGE_QUEUE_CATEGORY_ERROR 0

#define INTERVAL 30

static retro_time_t now = 1;
static bool card_full;
static int writes, messages, tick;
static char written[9];
static uint8_t sram[8];

static retro_time_t cpu_features_get_time_usec(void) { return now; }
static const char *msg_hash_to_str(int msg)
{
	(void)msg;
	return "Failed to save SRAM";
}
static void runloop_msg_queue_push(const char *msg, size_t len, unsigned prio,
		unsigned duration, bool flush, char *title, int icon, int category)
{
	(void)len; (void)prio; (void)duration; (void)flush; (void)title;
	(void)icon; (void)category;
	if (!strcmp(msg, "Failed to save SRAM"))
		messages++;
}
static bool content_write_ram_file(const char *path, const void *data,
		size_t size, bool compress, const char *suffix)
{
	(void)path; (void)compress; (void)suffix;
	writes++;
	if (card_full)
		return false;
	memcpy(written, data, size);
	return true;
}
static void slock_lock(slock_t *l) { (void)l; }
static void slock_unlock(slock_t *l) { (void)l; }
static void scond_wait_timeout(scond_t *c, slock_t *l, int64_t us);

#include "autosave.h"

static autosave_t st;
static int fails;

static void check(bool ok, const char *what)
{
	printf("%s: %s (writes %d, messages %d)\n", ok ? "ok" : "FAIL", what,
		writes, messages);
	if (!ok)
		fails++;
}

/* one call is one autosave interval: the game and the card move on */
static void scond_wait_timeout(scond_t *c, slock_t *l, int64_t us)
{
	(void)c; (void)l;
	now += us;
	switch (++tick) {
	case 1:		/* the game saves, the card is full */
		card_full = true;
		memcpy(sram, "PROGRESS", 8);
		break;
	case 7:		/* six intervals on: 180 s */
		check(writes == 6, "a failed write is tried again, the SRAM unchanged");
		check(messages == 3, "it is shown, at most once a minute");
		card_full = false;
		break;
	case 8:
		check(writes == 7 && !memcmp(written, "PROGRESS", 8),
			"the write that succeeds has the SRAM");
		break;
	case 12:
		check(writes == 7 && messages == 3,
			"then nothing more is written or shown");
		card_full = true;
		sram[0] = 'p';
		break;
	case 13:
		check(messages == 4, "a later failure is shown again");
		st.flags |= AUTOSAVE_FLAG_QUIT;
		break;
	}
}

int main(void)
{
	static uint8_t buf[8];
	static slock_t lock, cond_lock;
	static scond_t cond;

	st.buffer = buf;
	st.retro_buffer = sram;
	st.path = "game.srm";
	st.lock = &lock;
	st.cond_lock = &cond_lock;
	st.cond = &cond;
	st.bufsize = sizeof(sram);
	st.interval = INTERVAL;
	autosave_thread(&st);
	check(tick == 13, "the thread ran to its quit flag");
	return fails != 0;
}
