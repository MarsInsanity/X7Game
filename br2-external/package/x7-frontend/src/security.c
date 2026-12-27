// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * security - the device PIN, child mode and the play time allowance.
 *
 * Two files on the boot partition, read and written here:
 *
 *   /boot/x7game/security  the PIN (a salted PBKDF2 hash), the child mode
 *                          choice, its two lists and the child's favorites,
 *                          the play allowance
 *   /boot/x7game/playtime  how much was played this round
 *
 * The play time rule: the parent sets an allowance, only game and app time
 * counts against it, and when it is used up the console locks. The lock
 * stays until the parent enters the PIN and chooses "New day"; no waiting
 * lifts it by itself. Idle time is not play either: with no button pressed
 * for SEC_IDLE_MS (3 minutes) the count stops - exactly at the last press +
 * SEC_IDLE_MS - and goes on at the next press. No clock or date is used for
 * any of it: the counter only grows while the console is on, and it is
 * written to the card as it grows, so a restart picks the round up where it
 * stopped. (The wall clock is still used for the PIN's cool-down, which is a
 * separate subsystem.)
 *
 * Both files are plain "key=value" text, ASCII, one key per line. The boot
 * partition is the one that must be there for the console to start, so a
 * data partition that is missing, pulled or damaged can neither hide the
 * lock nor reset this round's usage. The lists may repeat their key (one line per
 * system or game), because a game's name may hold a comma. A key this build
 * does not know is dropped when the file is written again; these two files
 * are the program's, not the user's general settings (that is sysconf).
 *
 * A write goes to a temporary file beside the one written ("security.tmp"
 * beside "security"; not a dot file, so a PC shows it next to the file
 * the recovery says to delete), is synced and renamed over it, so a power cut finds
 * the old file or the new one, never half of one. A file that is there but
 * cannot be read - a read error, one too big for this build, a NUL in it -
 * is damaged: the lines that do parse still load, so the lock does not
 * fail open over a NUL tail, but the console refuses to write that file
 * until the PIN has been entered in this session. What the console can
 * only guess at is not written over the parent's file. Some files are
 * unreadable, which locks the start-up: one that cannot be opened (never
 * mistaken for "no file"), a PIN line without a whole salt and hash, one
 * with neither a PIN nor a child= line (every build writes child=; an empty
 * file is one), one cut short (it says has_end=1 and end=1 is missing), a
 * damaged one no PIN could be taken from, and a missing one while the boot
 * partition did not mount (S00x7boot's /run/x7-boot.state). An open or
 * read error is tried again first. A missing file, and a file with child=
 * and no pin_ line, are the normal "no PIN" state. A "security.tmp"
 * left by a crash between the write and the rename takes the file's
 * place at the next boot (renamed over it), so the settings are not lost;
 * a whole one also takes the place of a file that would be unreadable.
 * A temp file left beside a file that reads fine is a crash's leftover and
 * is deleted at boot: a parent who deletes "security" on a PC later must
 * not get an old PIN back from it. The recovery deletes both files.
 *
 * Child mode has two ways to describe what a child may use, and one of them
 * is chosen: "Block selected" (everything but the listed systems and games)
 * and "Allow selected" (nothing but the listed ones). Each keeps its own
 * lists, so switching back and forth loses neither. The child's favorites
 * are one list for both: a game on it shows whatever the others say. See
 * docs/SECURITY.md.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "devopts.h"
#include "hooktab.h"
#include "security.h"

/* The promise docs/SECURITY.md makes: setting a PIN or turning child mode
 * on closes the USB debug shell (a root shell on the cable). Best-effort -
 * the security file is what the scripts read, and x7-usb-shell and
 * x7-usb-gadget refuse the shell while child mode is on whatever this
 * write says. devopts_set() is called through the table of hooks
 * (hooktab.h): x7-files and the security tests link security.c without
 * devopts.c. Without the hook nothing is written here, and what still
 * refuses the shell is those two scripts alone: each asks x7-childmode,
 * which reads the security file itself. That is for child mode; a PIN
 * without child mode has no second lock in them. */
static void usb_shell_off(void)
{
	if (x7ui__hooks.devopts_set)
		x7ui__hooks.devopts_set(DEVOPT_USB_SHELL, 0);
}

#define FILE_MAX	(1024 * 1024)	/* the bound both read and save take:
					   the lists can write up to this. A
					   save stays below it: a file that
					   fills it reads as damaged, here as
					   in x7-childmode and x7-remoted */
#define SALT_LEN	16
#define HASH_LEN	32
#define HEX_HASH	(HASH_LEN * 2)
#define FOLDER_MAX	32		/* games.h's gsystem.folder */
#define APP_ID_MAX	32		/* an app id is at most 31 characters
					   (apps.c reads it with %31s), plus
					   the NUL. The systems' bound above
					   is a different thing; that the two
					   agreed was luck */
#define ITEM_MAX	340		/* folder + '/' + a game entry */
#define LIST_MAX	4096		/* entries per list */
#define WALL_MIN	1735689600LL	/* 2025-01-01 UTC: the clock was set */

#define TRIES		5		/* tries before a cool-down */
#define COOL_MIN	30		/* s; doubles, up to COOL_MAX */
#define COOL_MAX	600
#define FLUSH_MS	30000		/* count at most this much unflushed:
					   a hard power-off (POWER held, the
					   battery pulled) gains at most this
					   much play - child mode has no
					   start-up PIN, so a power cycle is
					   free. Events flush at once */
#define TICK_CAP_MS	60000		/* a stall counts, a clock jump not */
#define READ_TRIES	4		/* at start-up, 100 ms longer apart */

/* The rounds a PIN may ask for. Past this a stored value counts as
 * damaged, not as a setting: the boot lock's first check runs the KDF on
 * the UI thread, and a hand-edited file must not be able to freeze the
 * frontend for hours. The default rounds stand for such a file. */
#define ITERS_MAX	(16 * SEC_KDF_ITERS)

#define RESUME_PATH_MAX	512

/* S00x7boot writes the outcome of the /boot mount here before the frontend
 * starts ("ok", or "mount-failed"). Without it a /boot that did not mount
 * reads as a card with no PIN: the security files are simply not there, and
 * the console would boot unlocked with no child mode and no allowance. The
 * tests point it at their own folder (run-tests.sh and build_fe). */
#ifndef SEC_BOOT_STATE
#define SEC_BOOT_STATE "/run/x7-boot.state"
#endif

/* a control character (or DEL) in s */
static int has_ctl(const char *s)
{
	for (; *s; s++)
		if ((unsigned char)*s < 0x20 || *s == 0x7f)
			return 1;
	return 0;
}
#define RESUME_ENTRY_MAX 320

/* The two files' paths. The test build can put them in a folder of the
 * test's own with X7FE_SEC_DIR (the frontend's walks, which cannot write
 * /boot; tests/security and g3core's build point SEC_FILE themselves). The
 * console's build has no such switch. */
#ifdef X7_HEADLESS
static const char *test_path(char *buf, size_t n, const char *def,
			     const char *name)
{
	const char *d = getenv("X7FE_SEC_DIR");

	if (!d || !d[0])
		return def;
	snprintf(buf, n, "%s/%s", d, name);
	return buf;
}

static const char *sec_path(void)
{
	static char buf[600];

	return test_path(buf, sizeof(buf), SEC_FILE, "security");
}

static const char *usage_path(void)
{
	static char buf[600];

	return test_path(buf, sizeof(buf), SEC_USAGE_FILE, "playtime");
}
#define SEC_PATH	sec_path()
#define USAGE_PATH	usage_path()
static const char *boot_state_path(void)
{
	static char buf[600];

	return test_path(buf, sizeof(buf), SEC_BOOT_STATE, "boot.state");
}
#define BOOT_STATE_PATH	boot_state_path()
#else
#define SEC_PATH	SEC_FILE
#define USAGE_PATH	SEC_USAGE_FILE
#define BOOT_STATE_PATH	SEC_BOOT_STATE
#endif

/* one stored system or game, per list */
struct sec_list {
	char **v;
	int n;
};

/* the file's fields */
static int pin_len;
static int pin_len_seen;	/* the file's pin_len line was a valid length (a
				   PIN's digits can be 4..6; without the line the
				   length is a guess: SEC_PIN_MIN) */
static unsigned int pin_iters;
static unsigned char pin_salt[SALT_LEN];
static unsigned char pin_hash[HASH_LEN];
static int have_salt, have_hash;
static int have_pin;		/* both halves were there */
static int fail_total;
static long long fail_until;	/* wall seconds; 0 = no cool-down */
static int child;
static int mode;		/* SEC_MODE_BLOCK / SEC_MODE_ALLOW */
static int boot_lock;		/* the PIN at start-up: 1, 0; -1 the file
				   did not say (older files: a PIN locks) */
static struct sec_list l_block_sys, l_block_game, l_block_app;
static struct sec_list l_allow_sys, l_allow_game, l_allow_hide_game;
static struct sec_list l_allow_app;
static struct sec_list l_fav;	/* the child's favorites, in either mode */

/* every list, in the snapshot mask's bit order (snap_take, below) */
static struct sec_list *const sec_lists[] = {
	&l_block_sys, &l_block_game, &l_block_app,
	&l_allow_sys, &l_allow_game, &l_allow_hide_game, &l_allow_app,
	&l_fav,
};
#define SNAP_LISTS	((int)(sizeof(sec_lists) / sizeof(sec_lists[0])))

static int limit_min;
static int iters_damaged;	/* pin_iters was past ITERS_MAX */
static int pin_damaged;		/* a pin_salt or pin_hash line did not decode:
				   the stored PIN cannot be checked */
static int pin_seen;		/* there was a pin_ line: with no whole pair
				   that is damage, not "no PIN" */
static int child_seen;		/* there was a child= line */
static int end_due, end_seen;	/* has_end=1: the file ends with end=1; and
				   it did */
static int unreadable;		/* the file is there but could not be read:
				   nothing of it is trusted, and the console
				   writes nothing until the PIN has been
				   entered in this session (sec_verify_pin) */
static int boot_unmounted;	/* this start's /boot marker said mount-failed
				   (or there was none on the console): a
				   missing file is then not "no PIN" */

static int writable;		/* the security file may be written */
static int usage_writable;	/* the playtime file may be */

/* the lock file's own state that is not written back every time */
static long long wait_until;	/* wall seconds; the cool-down ends then */
static int fail_own;		/* a save is about to write the failure count
				   this process holds as it is: the count
				   went up or was cleared on purpose, so the
				   card's is not merged in (merge_fail) */
static int fail_unsaved;	/* the last wrong try could not be written:
				   memory is ahead of the card, and the card's
				   count only ever raises it */

/* play time: one round is "play the allowance, then the parent unlocks
 * with the PIN ("New day")". played_ms is whole seconds on the card. The
 * idle pause: the count runs only while the last press (sec_press) is
 * within SEC_IDLE_MS of the clock - it stops exactly at last_press +
 * SEC_IDLE_MS and a press opens a new window from its moment. */
static int playing;
static int held;		/* the count stands still: the in-game menu
				   is up, or the console is in standby */
static long long play_from;	/* mono_ms of the last play tick */
static long long last_press;	/* mono_ms of the last button press */
static long long last_flush;	/* mono_ms of the last write */
static long long played_ms;	/* played this round */
static long long played_saved;	/* played_ms as the card has it: a flush
				   with the same count would only rewrite
				   the same bytes */
static int locked;		/* the allowance is used up */
static int warned;		/* SEC_WARN_* already said */
static int counted;		/* something was counted since loading */

/* the game whose time ran out and the state saved for it, kept in the
 * playtime file so the next start can pick it up */
static char resume_folder[FOLDER_MAX];
static char resume_entry[RESUME_ENTRY_MAX];
static char resume_state[RESUME_PATH_MAX];

static long long clock_override;

/* --------------------------------------------------------------- paths */

/* whether the file was read whole: 1 yes; 0 it is there but damaged
 * (oversized, a NUL in it, or a read error part way) — the bytes read so
 * far are NUL-terminated in buf and *len says how many, so the caller can
 * still take the lines that parse; -1 it is not there; -2 it is there but
 * could not be opened (no permission, an I/O error) — nothing of it can be
 * read, and that must not be mistaken for "no file". The caller allocates
 * n + 1 bytes: the oversized case ends buf[n] for the same reason. */
static int read_whole(const char *path, char *buf, size_t n, int *len)
{
	int fd;
	ssize_t r;
	size_t have = 0;

	*len = 0;
	buf[0] = 0;
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return errno == ENOENT ? -1 : -2;
	for (;;) {
		if (have >= n)
			break;		/* too big to be ours */
		r = read(fd, buf + have, n - have);
		if (r < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			buf[have] = 0;	/* salvage what was read */
			*len = (int)have;
			return 0;
		}
		if (!r)
			break;
		have += (size_t)r;
	}
	close(fd);
	*len = (int)have;
	if (have >= n) {			/* filled it: there may be more */
		buf[n] = 0;
		return 0;
	}
	buf[have] = 0;
	if (memchr(buf, 0, have))
		return 0;		/* a NUL would cut the file short */
	return 1;
}

/* read_whole() for the start-up: a card that hiccups once must not lock
 * the console, so a file that cannot be opened or read is tried again (a
 * NUL or an oversized file reads the same every time) */
static int read_retry(const char *path, char *buf, size_t n, int *len)
{
	int ok, i;

	for (i = 1;; i++) {
		ok = read_whole(path, buf, n, len);
		if (i >= READ_TRIES ||
		    !(ok == -2 || (ok == 0 && (size_t)*len < n &&
				   !memchr(buf, 0, (size_t)*len))))
			return ok;
		usleep((unsigned)i * 100000);
	}
}

/* Did this start's /boot mount fail? S00x7boot wrote the answer before the
 * frontend started. A missing marker means that on the console (an old
 * boot script, or /run that could not be written): fail closed. The test
 * build has no boot script, so there a missing marker is a mounted /boot -
 * with the marker file the tests write (run-tests.sh, build_fe) they cover
 * the failure itself. */
static int boot_state_failed(void)
{
	char buf[17];
	int len;

	if (read_whole(BOOT_STATE_PATH, buf, sizeof(buf) - 1, &len) <= 0) {
#ifdef X7_HEADLESS
		return 0;
#else
		return 1;
#endif
	}
	buf[strcspn(buf, "\r\n")] = 0;
	return strcmp(buf, "ok") != 0;
}

/* the temporary file a write of `path` goes through: "<path>.tmp", seen
 * on a PC beside the file (not a dot file). write_whole renames it over
 * the file; a crash between the write and the rename leaves it behind,
 * and sec_init() deals with it at boot. */
static void tmp_path(char *dst, size_t n, const char *path)
{
	if (!strrchr(path, '/')) {
		dst[0] = 0;
		return;
	}
	snprintf(dst, n, "%s.tmp", path);
}

/* the directory of path synced (a rename into it is on the card) */
static void sync_dir_of(const char *path)
{
	const char *slash = strrchr(path, '/');
	char dir[600];
	int fd;

	if (!slash)
		return;
	snprintf(dir, sizeof(dir), "%.*s", (int)(slash - path), path);
	fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd >= 0) {
		fsync(fd);
		close(fd);
	}
}

/* Write text as the whole file: a temporary file beside it, synced, renamed
 * over it, then the file and the directory synced, so a power cut finds the
 * old file or the new one. 0 ok, -1 not written. */
static int write_whole(const char *path, const char *text)
{
	char tmp[600], dir[600];
	const char *slash;
	FILE *f;
	size_t len = strlen(text);
	int ok;

	slash = strrchr(path, '/');
	if (!slash)
		return -1;
	tmp_path(tmp, sizeof(tmp), path);
	/* exclusive create: a temp file already there is a crash's leftover,
	 * not ours to truncate into (the branch below drops it) */
	f = fopen(tmp, "wex");
	if (!f && errno == EEXIST) {
		/* a temp file a crash left between the write and the rename
		 * would otherwise fail every save from here on: drop it and
		 * try once more */
		unlink(tmp);
		f = fopen(tmp, "wex");
	}
	if (!f)
		return -1;
	ok = fwrite(text, 1, len, f) == len && !fflush(f) &&
	     !fsync(fileno(f));
	if (fclose(f))
		ok = 0;
	if (!ok || rename(tmp, path)) {
		unlink(tmp);
		return -1;
	}
	snprintf(dir, sizeof(dir), "%.*s", (int)(slash - path), path);
	{
		int fd = open(path, O_RDONLY | O_CLOEXEC);

		if (fd >= 0) {
			fsync(fd);
			close(fd);
		}
		fd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		if (fd >= 0) {
			fsync(fd);
			close(fd);
		}
	}
	return 0;
}

/* ---------------------------------------------------------------- hex */

static void hex_encode(const unsigned char *in, size_t n, char *out)
{
	static const char d[] = "0123456789abcdef";
	size_t i;

	for (i = 0; i < n; i++) {
		out[i * 2] = d[in[i] >> 4];
		out[i * 2 + 1] = d[in[i] & 15];
	}
	out[n * 2] = 0;
}

static int hex_nibble(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* exactly n bytes as 2n hex digits; 0 ok */
static int hex_decode(const char *in, unsigned char *out, size_t n)
{
	size_t i;
	int hi, lo;

	if (strlen(in) != n * 2)
		return -1;
	for (i = 0; i < n; i++) {
		hi = hex_nibble(in[i * 2]);
		lo = hex_nibble(in[i * 2 + 1]);
		if (hi < 0 || lo < 0)
			return -1;
		out[i] = (unsigned char)(hi << 4 | lo);
	}
	return 0;
}

/* ----------------------------------------------------------- the lists */

static void list_free(struct sec_list *l)
{
	int i;

	for (i = 0; i < l->n; i++)
		free(l->v[i]);
	free(l->v);
	l->v = NULL;
	l->n = 0;
}

static int list_find(const struct sec_list *l, const char *s)
{
	int i;

	for (i = 0; i < l->n; i++)
		if (!strcmp(l->v[i], s))
			return i;
	return -1;
}

/* 0 ok, -1 full or out of memory; an entry that is there is left alone */
static int list_add(struct sec_list *l, const char *s)
{
	char **nv;

	if (list_find(l, s) >= 0)
		return 0;
	if (l->n >= LIST_MAX)
		return -1;
	nv = realloc(l->v, (size_t)(l->n + 1) * sizeof(*nv));
	if (!nv)
		return -1;
	l->v = nv;
	l->v[l->n] = strdup(s);
	if (!l->v[l->n])
		return -1;
	l->n++;
	return 0;
}

static void list_del(struct sec_list *l, const char *s)
{
	int i = list_find(l, s);

	if (i < 0)
		return;
	free(l->v[i]);
	l->v[i] = l->v[--l->n];
}

static void list_del_at(struct sec_list *l, int i)
{
	if (i < 0 || i >= l->n)
		return;
	free(l->v[i]);
	l->v[i] = l->v[--l->n];
}

/* drop every entry that starts with prefix (a system's "nes/", or its
 * bare name and everything under it) */
static void list_del_prefix(struct sec_list *l, const char *prefix, int whole)
{
	size_t pl = strlen(prefix);
	int i;

	for (i = l->n - 1; i >= 0; i--) {
		if (strncmp(l->v[i], prefix, pl))
			continue;
		if (l->v[i][pl] == 0 ? whole : l->v[i][pl] == '/')
			list_del_at(l, i);
	}
}

/* every stored entry of the list in the file's order */
static const char *list_item(const struct sec_list *l, int i)
{
	return i >= 0 && i < l->n ? l->v[i] : NULL;
}

/* folder/entry in one buffer; 0 ok, -1 too long */
static int game_key(char *dst, size_t n, const char *folder, const char *entry)
{
	int r = snprintf(dst, n, "%s/%s", folder, entry);

	return r < 0 || (size_t)r >= n ? -1 : 0;
}

/* is s "folder/..."? */
static int under_folder(const char *s, const char *folder)
{
	size_t n = strlen(folder);

	return !strncmp(s, folder, n) && s[n] == '/';
}

/* the game key "sys/a/b/c" has the parents "sys/a/b" and "sys/a" (not the
 * system: that has its own lists). A sub-folder of games is a category,
 * and a folder that was one game before it held several is a category
 * now: an entry for the folder has to cover what is in it, or a game of
 * the folder would be free of the block the parent set on the folder.
 * Returns 1 when l has a parent of key (at most SEC_PARENTS lookups: a key
 * has no more than G_MAX_DEPTH parts, the cap is for a damaged one). */
#define SEC_PARENTS	8
static int list_has_parent(const struct sec_list *l, const char *folder,
			   const char *key)
{
	char buf[ITEM_MAX];
	size_t flen = strlen(folder), n = strlen(key);
	int looks = 0;

	if (n >= sizeof(buf))
		return 0;
	memcpy(buf, key, n + 1);
	while (n > flen + 1 && looks < SEC_PARENTS) {
		while (n > flen + 1 && buf[n - 1] != '/')
			n--;
		if (n <= flen + 1)
			break;
		buf[--n] = '\0';	/* the parent */
		if (n <= flen + 1)
			break;
		looks++;
		if (list_find(l, buf) >= 0)
			return 1;
	}
	return 0;
}

/* does l hold a game of this system? */
static int list_under(const struct sec_list *l, const char *folder)
{
	int i;

	for (i = 0; i < l->n; i++)
		if (under_folder(l->v[i], folder))
			return 1;
	return 0;
}

/* is the key in l itself, or is a folder it is in? */
static int list_covers(const struct sec_list *l, const char *folder,
		       const char *key)
{
	return list_find(l, key) >= 0 || list_has_parent(l, folder, key);
}

/* ----------------------------------------------------------- the clock */

/* The wall clock, for the PIN's cool-down only: the play time never reads
 * it, it runs on the monotonic clock the frontend passes in. */
static long long now_wall(void)
{
	return clock_override ? clock_override : (long long)time(NULL);
}

/* A cool-down never ends later than COOL_MAX from now: a wall time far
 * out (a clock set wrongly and then corrected, a hand-edited file) is
 * pulled in, so it runs out like any other wait instead of showing
 * "10:00" for ever. The card's copy follows at the next save. */
static void cap_wait(void)
{
	long long now = now_wall();

	if (wait_until - now > COOL_MAX) {
		wait_until = now + COOL_MAX;
		if (fail_until)
			fail_until = wait_until;
	}
}

/* ------------------------------------------------------- the KDF */

/* SHA-256 (FIPS 180-4) */
static const unsigned int k256[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b,
	0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
	0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7,
	0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
	0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152,
	0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
	0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
	0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
	0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
	0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
	0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
	0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR32(x, n)	(((x) >> (n)) | ((x) << (32 - (n))))

/* compressions run so far, for the tests' view (they measure deltas; on
 * the device it is one increment per block, nothing next to the block) */
static unsigned long long sha_blocks;

static void sha256_block(struct sec_sha256 *s, const unsigned char *p)
{
	unsigned int w[64], a, b, c, d, e, f, g, h, t1, t2;
	int i;

	sha_blocks++;
	for (i = 0; i < 16; i++)
		w[i] = (unsigned int)p[i * 4] << 24 |
		       (unsigned int)p[i * 4 + 1] << 16 |
		       (unsigned int)p[i * 4 + 2] << 8 |
		       (unsigned int)p[i * 4 + 3];
	for (i = 16; i < 64; i++) {
		unsigned int s0 = ROR32(w[i - 15], 7) ^ ROR32(w[i - 15], 18) ^
				  (w[i - 15] >> 3);
		unsigned int s1 = ROR32(w[i - 2], 17) ^ ROR32(w[i - 2], 19) ^
				  (w[i - 2] >> 10);

		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}
	a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3];
	e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
	for (i = 0; i < 64; i++) {
		t1 = h + (ROR32(e, 6) ^ ROR32(e, 11) ^ ROR32(e, 25)) +
		     ((e & f) ^ (~e & g)) + k256[i] + w[i];
		t2 = (ROR32(a, 2) ^ ROR32(a, 13) ^ ROR32(a, 22)) +
		     ((a & b) ^ (a & c) ^ (b & c));
		h = g; g = f; f = e; e = d + t1;
		d = c; c = b; b = a; a = t1 + t2;
	}
	s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d;
	s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

void sec_sha256_init(struct sec_sha256 *s)
{
	s->h[0] = 0x6a09e667; s->h[1] = 0xbb67ae85;
	s->h[2] = 0x3c6ef372; s->h[3] = 0xa54ff53a;
	s->h[4] = 0x510e527f; s->h[5] = 0x9b05688c;
	s->h[6] = 0x1f83d9ab; s->h[7] = 0x5be0cd19;
	s->n = 0;
	s->fill = 0;
}

void sec_sha256_update(struct sec_sha256 *s, const void *data, size_t n)
{
	const unsigned char *p = data;

	s->n += n;
	while (n) {
		size_t take = 64 - s->fill;

		if (take > n)
			take = n;
		memcpy(s->buf + s->fill, p, take);
		s->fill += take;
		p += take;
		n -= take;
		if (s->fill == 64) {
			sha256_block(s, s->buf);
			s->fill = 0;
		}
	}
}

void sec_sha256_final(struct sec_sha256 *s, unsigned char out[32])
{
	unsigned long long bits = s->n * 8;
	unsigned char pad[72];
	size_t padlen;
	int i;

	pad[0] = 0x80;
	padlen = s->fill < 56 ? 56 - s->fill : 120 - s->fill;
	memset(pad + 1, 0, padlen - 1);
	sec_sha256_update(s, pad, padlen);
	for (i = 0; i < 8; i++)
		pad[i] = (unsigned char)(bits >> (56 - i * 8));
	sec_sha256_update(s, pad, 8);
	for (i = 0; i < 8; i++) {
		out[i * 4] = (unsigned char)(s->h[i] >> 24);
		out[i * 4 + 1] = (unsigned char)(s->h[i] >> 16);
		out[i * 4 + 2] = (unsigned char)(s->h[i] >> 8);
		out[i * 4 + 3] = (unsigned char)s->h[i];
	}
}

void sec_sha256(const void *data, size_t n, unsigned char out[32])
{
	struct sec_sha256 s;

	sec_sha256_init(&s);
	sec_sha256_update(&s, data, n);
	sec_sha256_final(&s, out);
}

/* The two keyed states of an HMAC (RFC 2104): the key is hashed when it
 * is longer than a block, then that block and its complement pad the
 * message on the two sides. Both states have absorbed their pad block,
 * so a caller that runs the same key over many messages (PBKDF2's
 * iterations) copies them instead of hashing the pads again each time. */
static void hmac_key(const void *key, size_t keylen,
		     struct sec_sha256 *inner, struct sec_sha256 *outer)
{
	unsigned char k[64], pad[64];
	size_t i;

	memset(k, 0, sizeof(k));
	if (keylen > 64)
		sec_sha256(key, keylen, k);
	else if (keylen)
		memcpy(k, key, keylen);
	for (i = 0; i < 64; i++)
		pad[i] = k[i] ^ 0x36;
	sec_sha256_init(inner);
	sec_sha256_update(inner, pad, 64);
	for (i = 0; i < 64; i++)
		pad[i] = k[i] ^ 0x5c;
	sec_sha256_init(outer);
	sec_sha256_update(outer, pad, 64);
}

/* one HMAC over a message with the two keyed states hmac_key() prepared:
 * the pads are not hashed again, which is what PBKDF2's iterations need.
 * msg and out may be the same buffer: the message is fully absorbed
 * before out is written */
static void hmac_run(const struct sec_sha256 *inner,
		     const struct sec_sha256 *outer,
		     const void *msg, size_t msglen, unsigned char out[32])
{
	struct sec_sha256 s;
	unsigned char hash[32];

	s = *inner;
	sec_sha256_update(&s, msg, msglen);
	sec_sha256_final(&s, hash);
	s = *outer;
	sec_sha256_update(&s, hash, 32);
	sec_sha256_final(&s, out);
}

/* HMAC-SHA256 (RFC 2104): the key is hashed when it is longer than a block,
 * then that block and its complement pad the message on the two sides */
void sec_hmac_sha256(const void *key, size_t keylen, const void *msg,
		     size_t msglen, unsigned char out[32])
{
	struct sec_sha256 inner, outer;

	hmac_key(key, keylen, &inner, &outer);
	hmac_run(&inner, &outer, msg, msglen, out);
}

/* PBKDF2 (RFC 8018): U1 = HMAC(pass, salt || INT(i)), Uj = HMAC(pass, Uj-1),
 * the block is the xor of them all. The key pads are hashed once (hmac_key)
 * and the two keyed states copied per iteration, so each iteration costs
 * two compressions instead of four: the output is the same, only the work
 * is halved. */
void sec_pbkdf2_sha256(const void *pass, size_t passlen, const void *salt,
		       size_t saltlen, unsigned int iters,
		       unsigned char *out, size_t outlen)
{
	unsigned char u[32], t[32], *saltblock;
	struct sec_sha256 inner, outer;
	unsigned int i, j;
	size_t done = 0, take;

	if (!iters)
		iters = 1;
	saltblock = malloc(saltlen + 4);
	if (!saltblock)
		return;
	memcpy(saltblock, salt, saltlen);
	hmac_key(pass, passlen, &inner, &outer);
	for (i = 1; done < outlen; i++) {
		saltblock[saltlen] = (unsigned char)(i >> 24);
		saltblock[saltlen + 1] = (unsigned char)(i >> 16);
		saltblock[saltlen + 2] = (unsigned char)(i >> 8);
		saltblock[saltlen + 3] = (unsigned char)i;
		hmac_run(&inner, &outer, saltblock, saltlen + 4, u);
		memcpy(t, u, 32);
		for (j = 1; j < iters; j++) {
			hmac_run(&inner, &outer, u, 32, u);
			for (size_t k = 0; k < 32; k++)
				t[k] ^= u[k];
		}
		take = outlen - done < 32 ? outlen - done : 32;
		memcpy(out + done, t, take);
		done += take;
	}
	free(saltblock);
}

/* compare without telling where the first difference is */
static int same_bytes(const unsigned char *a, const unsigned char *b, size_t n)
{
	unsigned char d = 0;
	size_t i;

	for (i = 0; i < n; i++)
		d |= a[i] ^ b[i];
	return d == 0;
}

/* ---------------------------------------------------------- the fields */

static int parse_int(const char *s, long *out)
{
	char *end;
	long v;

	errno = 0;
	v = strtol(s, &end, 10);
	if (end == s || errno)
		return -1;
	while (*end == ' ' || *end == '\t')
		end++;
	if (*end)
		return -1;
	*out = v;
	return 0;
}

/* the list a key names, or NULL */
static struct sec_list *list_of(const char *k)
{
	if (!strcmp(k, "block_sys"))
		return &l_block_sys;
	if (!strcmp(k, "block_game"))
		return &l_block_game;
	if (!strcmp(k, "block_app"))
		return &l_block_app;
	if (!strcmp(k, "allow_sys"))
		return &l_allow_sys;
	if (!strcmp(k, "allow_game"))
		return &l_allow_game;
	if (!strcmp(k, "allow_hide_game"))
		return &l_allow_hide_game;
	if (!strcmp(k, "allow_app"))
		return &l_allow_app;
	if (!strcmp(k, "fav_game"))
		return &l_fav;
	return NULL;
}

static void set_defaults(void)
{
	pin_len = SEC_PIN_MIN;
	pin_len_seen = 0;
	pin_iters = SEC_KDF_ITERS;
	memset(pin_salt, 0, sizeof(pin_salt));
	memset(pin_hash, 0, sizeof(pin_hash));
	have_salt = have_hash = have_pin = 0;
	fail_total = 0;
	fail_until = 0;
	child = 0;
	mode = SEC_MODE_BLOCK;
	boot_lock = -1;
	limit_min = 0;
	iters_damaged = 0;
	pin_damaged = 0;
	pin_seen = 0;
	child_seen = 0;
	end_due = end_seen = 0;
	unreadable = 0;
	fail_unsaved = 0;
	wait_until = 0;
	played_saved = 0;
	resume_folder[0] = resume_entry[0] = resume_state[0] = 0;
}

/* one line of the file; 0 ok, -1 the line is not ours (ignored) */
static void take_line(char *line)
{
	char *eq, *k, *v;
	long x;
	struct sec_list *l;

	while (*line == ' ' || *line == '\t')
		line++;
	if (*line == '#' || *line == '\r' || *line == '\n' || !*line)
		return;
	line[strcspn(line, "\r\n")] = 0;
	eq = strchr(line, '=');
	if (!eq)
		return;
	*eq = 0;
	k = line;
	v = eq + 1;
	if (!strncmp(k, "pin_", 4))
		pin_seen = 1;
	if ((l = list_of(k)) != NULL) {
		if (*v && strlen(v) < ITEM_MAX)
			list_add(l, v);
		return;
	}
	/* version= is for a reader of the file: has_end is what says the
	 * end is owed, as an older build keeps version= and drops the rest */
	if (!strcmp(k, "has_end")) {
		end_due = 1;
	} else if (!strcmp(k, "end")) {
		end_seen = !strcmp(v, "1");
	} else if (!strcmp(k, "pin_len")) {
		if (!parse_int(v, &x) && x >= SEC_PIN_MIN &&
		    x <= SEC_PIN_MAX) {
			pin_len = (int)x;
			pin_len_seen = 1;
		}
	} else if (!strcmp(k, "pin_iters")) {
		if (!parse_int(v, &x)) {
			if (x >= 1 && x <= ITERS_MAX)
				pin_iters = (unsigned int)x;
			else if (x > ITERS_MAX)
				/* past the cap the PIN would be unusable:
				 * the line counts as damaged (sec_init says
				 * so) and the default rounds stand */
				iters_damaged = 1;
		}
	} else if (!strcmp(k, "pin_salt")) {
		/* a line that is there but does not decode is damage, not
		 * "no PIN": the other half alone cannot check a PIN, and
		 * reading the pair as absent would drop child mode in
		 * silence. sec_init() says so and refuses the writes */
		have_salt = hex_decode(v, pin_salt, SALT_LEN) == 0;
		if (!have_salt)
			pin_damaged = 1;
	} else if (!strcmp(k, "pin_hash")) {
		have_hash = hex_decode(v, pin_hash, HASH_LEN) == 0;
		if (!have_hash)
			pin_damaged = 1;
	} else if (!strcmp(k, "fail")) {
		if (!parse_int(v, &x) && x >= 0 && x < 1000000L)
			fail_total = (int)x;
	} else if (!strcmp(k, "fail_until")) {
		long long ll;
		char *end;

		errno = 0;
		ll = strtoll(v, &end, 10);
		if (!errno && end != v && !*end && ll >= 0)
			fail_until = ll;
	} else if (!strcmp(k, "child")) {
		child_seen = 1;
		/* a value that is no number is child mode, as x7-childmode
		 * and x7-remoted read it; no value at all is no line */
		if (!parse_int(v, &x))
			child = x != 0;
		else if (v[strspn(v, " \t")])
			child = 1;
	} else if (!strcmp(k, "mode")) {
		if (!strcmp(v, "allow"))
			mode = SEC_MODE_ALLOW;
		else if (!strcmp(v, "block"))
			mode = SEC_MODE_BLOCK;
	} else if (!strcmp(k, "limit_min")) {
		if (!parse_int(v, &x) && x >= 0 && x <= 1440)
			limit_min = (int)x;
	} else if (!strcmp(k, "boot_lock")) {
		if (!parse_int(v, &x))
			boot_lock = x != 0;
	}
}

/* The failure count and the cool-down as the card has them now: 1 when the
 * file was read whole, else 0 and nothing is set. Another process (the File
 * Manager, while the frontend sits under it) writes these lines too, and
 * its tries are only on the card. */
static int disk_fail(int *total, long long *until)
{
	char *buf = malloc(FILE_MAX + 1);
	int len, ok;

	if (!buf)
		return 0;
	ok = read_whole(SEC_PATH, buf, FILE_MAX, &len);
	if (ok != 1) {
		free(buf);
		return 0;
	}
	*total = 0;
	*until = 0;
	for (char *p = buf, *e; p && *p; p = e) {
		long x;
		char *end;
		long long ll;

		e = strchr(p, '\n');
		if (e)
			*e++ = 0;
		p[strcspn(p, "\r")] = 0;
		if (!strncmp(p, "fail=", 5)) {
			if (!parse_int(p + 5, &x) && x >= 0 && x < 1000000L)
				*total = (int)x;
		} else if (!strncmp(p, "fail_until=", 11)) {
			errno = 0;
			ll = strtoll(p + 11, &end, 10);
			if (!errno && end != p + 11 && !*end && ll >= 0)
				*until = ll;
		}
	}
	free(buf);
	return 1;
}

/* Take the card's failure count and cool-down in before they are used or
 * written over: a try made by another process is not lost to the next
 * save, and a right PIN entered there clears this one's count too. The
 * card is the record (every wrong try and every clearing is written at
 * once), so its numbers replace the ones in memory - unless the last wrong
 * try could not be written: then memory is ahead, and the card can only
 * raise it. */
static void merge_fail(void)
{
	int t;
	long long u;

	if (!disk_fail(&t, &u))
		return;
	/* a stored end further out than any wait could be (a clock set
	 * wrongly, a hand edit) was pulled in once already (cap_wait): it
	 * must not be pulled in again from a later "now", which would never
	 * let it run out */
	if (u > now_wall() + COOL_MAX && fail_until)
		u = fail_until;
	if (fail_unsaved) {
		if (t > fail_total)
			fail_total = t;
		if (u > fail_until)
			fail_until = u;
	} else {
		fail_total = t;
		fail_until = u;
	}
	if (fail_until && now_wall() >= WALL_MIN)
		wait_until = fail_until;
	else if (!fail_total)
		wait_until = 0;
	cap_wait();
}

void sec_refresh_fail(void)
{
	if (writable && have_pin)
		merge_fail();
}


/* the whole file's text, for writing */
static int save_config(void)
{
	char *text = NULL;
	size_t len = 0;
	char hex[HEX_HASH + 1];
	int i, rc = -1;
	FILE *f;

	/* a file that could not be read whole (damaged or unreadable) is not
	 * written over with what the console can only guess at: every
	 * setter answers SEC_IO until the PIN has been entered in this
	 * session (sec_verify_pin makes the writes go again) */
	if (!writable)
		return -1;
	/* the failure lines are the card's unless this save is the one that
	 * changes them: a setter of something else must not write this
	 * process's old count over the File Manager's tries */
	if (!fail_own && have_pin)
		merge_fail();
	f = open_memstream(&text, &len);
	if (!f)
		return -1;
	/* version 2: a reader that finds has_end=1 and no end=1 knows the
	 * file was cut. rc1 and rc2 skip both lines */
	fprintf(f, "version=2\nhas_end=1\n");
	if (have_pin) {
		hex_encode(pin_salt, SALT_LEN, hex);
		fprintf(f, "pin_len=%d\npin_iters=%u\npin_salt=%s\n",
			pin_len, pin_iters, hex);
		hex_encode(pin_hash, HASH_LEN, hex);
		fprintf(f, "pin_hash=%s\n", hex);
	}
	fprintf(f, "fail=%d\nfail_until=%lld\n", fail_total, fail_until);
	fprintf(f, "child=%d\nmode=%s\n", child ? 1 : 0,
		mode == SEC_MODE_ALLOW ? "allow" : "block");
	/* the start-up lock with the other scalars, before the lists: a
	 * truncated temp file keeps it (docs/SECURITY.md 3.4) */
	fprintf(f, "boot_lock=%d\n", boot_lock > 0 ? 1 : 0);
	/* the scalars come before the lists: a power cut between the temp
	 * file's write and the rename leaves a truncated temp file, and the
	 * next start reads that one (sec_init's fallback) - the settings it
	 * still holds are the ones worth keeping */
	fprintf(f, "limit_min=%d\n", limit_min);
	for (i = 0; i < l_block_sys.n; i++)
		fprintf(f, "block_sys=%s\n", l_block_sys.v[i]);
	for (i = 0; i < l_block_game.n; i++)
		fprintf(f, "block_game=%s\n", l_block_game.v[i]);
	for (i = 0; i < l_allow_sys.n; i++)
		fprintf(f, "allow_sys=%s\n", l_allow_sys.v[i]);
	for (i = 0; i < l_allow_game.n; i++)
		fprintf(f, "allow_game=%s\n", l_allow_game.v[i]);
	for (i = 0; i < l_allow_hide_game.n; i++)
		fprintf(f, "allow_hide_game=%s\n", l_allow_hide_game.v[i]);
	for (i = 0; i < l_fav.n; i++)
		fprintf(f, "fav_game=%s\n", l_fav.v[i]);
	for (i = 0; i < l_block_app.n; i++)
		fprintf(f, "block_app=%s\n", l_block_app.v[i]);
	for (i = 0; i < l_allow_app.n; i++)
		fprintf(f, "allow_app=%s\n", l_allow_app.v[i]);
	fprintf(f, "end=1\n");
	/* a file that fills the read bound could never be read back whole,
	 * so refuse it before writing rather than make the file unreadable
	 * at the next boot (the page tells the parent: SEC_IO is the toast) */
	if (!fclose(f) && len < FILE_MAX && !write_whole(SEC_PATH, text))
		rc = 0;
	free(text);
	if (!rc)
		fail_unsaved = 0;
	return rc;
}

static int save_usage(void)
{
	char text[96 + RESUME_PATH_MAX + RESUME_ENTRY_MAX + FOLDER_MAX];
	int n = 0, rc;

	n = snprintf(text, sizeof(text), "played_s=%lld\n", played_ms / 1000);
	if (resume_entry[0])
		n += snprintf(text + n, sizeof(text) - (size_t)n,
			      "resume_folder=%s\nresume_entry=%s\n"
			      "resume_state=%s\n", resume_folder,
			      resume_entry, resume_state);
	rc = write_whole(USAGE_PATH, text);
	/* what the card now has, for sec_play_flush()'s "did it move?" */
	if (!rc)
		played_saved = played_ms;
	return rc;
}

/* ------------------------------------------------- the setters' hold */

/* The live settings a setter changes, kept while save_config() runs: a
 * write that fails must leave the console on the settings the card still
 * has, or it would run a rule the next start does not (no PIN, child mode
 * off, a game visible again). The lists are copied only where the setter
 * touches them (take's mask), so a switch stays small. */

enum {
	SNAP_BLOCK_SYS	= 1 << 0,
	SNAP_BLOCK_GAME	= 1 << 1,
	SNAP_BLOCK_APP	= 1 << 2,
	SNAP_ALLOW_SYS	= 1 << 3,
	SNAP_ALLOW_GAME	= 1 << 4,
	SNAP_ALLOW_HIDE	= 1 << 5,
	SNAP_ALLOW_APP	= 1 << 6,
	SNAP_FAV	= 1 << 7,
};

struct sec_snap {
	unsigned mask;
	int pin_len, pin_len_seen;
	unsigned int pin_iters;
	unsigned char pin_salt[SALT_LEN], pin_hash[HASH_LEN];
	int have_salt, have_hash, have_pin;
	int fail_total;
	long long fail_until, wait_until;
	int child, mode, boot_lock, limit_min;
	int iters_damaged, pin_damaged, unreadable;
	long long played_ms;
	int locked, warned, counted;
	struct sec_list list[SNAP_LISTS];
};

static int list_copy(struct sec_list *dst, const struct sec_list *src)
{
	int i;

	dst->v = NULL;
	dst->n = 0;
	for (i = 0; i < src->n; i++)
		if (list_add(dst, src->v[i])) {
			list_free(dst);
			return -1;
		}
	return 0;
}

/* Keep the live state; 0 ok, -1 no memory (the caller must change
 * nothing). */
static int snap_take(struct sec_snap *s, unsigned mask)
{
	int i;

	memset(s, 0, sizeof(*s));
	s->mask = mask;
	s->pin_len = pin_len;
	s->pin_len_seen = pin_len_seen;
	s->pin_iters = pin_iters;
	memcpy(s->pin_salt, pin_salt, sizeof(pin_salt));
	memcpy(s->pin_hash, pin_hash, sizeof(pin_hash));
	s->have_salt = have_salt;
	s->have_hash = have_hash;
	s->have_pin = have_pin;
	s->fail_total = fail_total;
	s->fail_until = fail_until;
	s->wait_until = wait_until;
	s->child = child;
	s->mode = mode;
	s->boot_lock = boot_lock;
	s->limit_min = limit_min;
	s->iters_damaged = iters_damaged;
	s->pin_damaged = pin_damaged;
	s->unreadable = unreadable;
	s->played_ms = played_ms;
	s->locked = locked;
	s->warned = warned;
	s->counted = counted;
	for (i = 0; i < SNAP_LISTS; i++)
		if (mask & (1u << i) && list_copy(&s->list[i], sec_lists[i])) {
			while (i-- > 0)
				list_free(&s->list[i]);
			return -1;
		}
	return 0;
}

static void snap_free(struct sec_snap *s)
{
	int i;

	for (i = 0; i < SNAP_LISTS; i++)
		if (s->mask & (1u << i))
			list_free(&s->list[i]);
	s->mask = 0;
}

/* Put the held state back as the card has it, the lists by moving the
 * copies in (nothing is copied twice). */
static void snap_restore(struct sec_snap *s)
{
	int i;

	pin_len = s->pin_len;
	pin_len_seen = s->pin_len_seen;
	pin_iters = s->pin_iters;
	memcpy(pin_salt, s->pin_salt, sizeof(pin_salt));
	memcpy(pin_hash, s->pin_hash, sizeof(pin_hash));
	have_salt = s->have_salt;
	have_hash = s->have_hash;
	have_pin = s->have_pin;
	fail_total = s->fail_total;
	fail_until = s->fail_until;
	wait_until = s->wait_until;
	child = s->child;
	mode = s->mode;
	boot_lock = s->boot_lock;
	limit_min = s->limit_min;
	iters_damaged = s->iters_damaged;
	pin_damaged = s->pin_damaged;
	unreadable = s->unreadable;
	played_ms = s->played_ms;
	locked = s->locked;
	warned = s->warned;
	counted = s->counted;
	for (i = 0; i < SNAP_LISTS; i++)
		if (s->mask & (1u << i)) {
			list_free(sec_lists[i]);
			*sec_lists[i] = s->list[i];
			s->list[i].v = NULL;
			s->list[i].n = 0;
		}
	s->mask = 0;
}

/* Write what the caller changed; on failure the held state goes back and
 * the setter says SEC_IO, so nothing that was refused is live. */
static int snap_commit(struct sec_snap *s)
{
	if (save_config()) {
		snap_restore(s);
		snap_free(s);
		return SEC_IO;
	}
	snap_free(s);
	return SEC_OK;
}

/* ------------------------------------------------------------- loading */

/* one whole-seconds counter of the usage file into ms: 0 ok, -1 not a
 * number this build takes (the counter keeps its default) */
static int take_seconds(const char *v, long long *out)
{
	long long ll;
	char *end;

	errno = 0;
	ll = strtoll(v, &end, 10);
	if (errno || end == v || *end || ll < 0 || ll > 86400LL * 365)
		return -1;
	*out = ll * 1000;
	return 0;
}

/* nothing loaded: the defaults and empty lists */
static void reset_state(void)
{
	int i;

	for (i = 0; i < SNAP_LISTS; i++)
		list_free(sec_lists[i]);
	set_defaults();
}

/* every line of a file's len bytes of text (buf is cut up on the way). A NUL
 * (a damaged block) is read as a line break: stopping there would drop what
 * follows at the next save */
static void take_text(char *buf, int len)
{
	for (int i = 0; i < len; i++)
		if (!buf[i])
			buf[i] = '\n';
	for (char *p = buf, *e; p && *p; p = e) {
		e = strchr(p, '\n');
		if (e)
			*e++ = 0;
		take_line(p);
	}
}

static int pin_pair(void)
{
	return have_salt && have_hash;
}

/* the PIN lines taken do not make a PIN that can be checked */
static int pin_broken(void)
{
	return pin_damaged || (pin_seen && !pin_pair());
}

/* the lines that should end with end=1 do not */
static int cut_short(void)
{
	return end_due && !end_seen;
}

/* The temp file in place of a file nothing can be made of: only a whole
 * copy (every build writes limit_min= after the PIN and child mode, and ends
 * the file with a line break; one that says has_end ends with end=1), and
 * never one without a PIN where the file spoke of one. 1: loaded, and
 * renamed into place. */
static int take_tmp_copy(const char *ttmp, char *buf, int had_pin)
{
	int len;

	if (read_retry(ttmp, buf, FILE_MAX, &len) != 1 || !len ||
	    buf[len - 1] != '\n' || !strstr(buf, "\nlimit_min="))
		return 0;
	reset_state();
	take_text(buf, len);
	if (pin_broken() || cut_short() ||
	    (!pin_pair() && (had_pin || !child_seen)) || rename(ttmp, SEC_PATH))
		return 0;
	sync_dir_of(SEC_PATH);
	return 1;
}

/* Read the security file, or its temp file, into the fields. 0 ok, -1 it is
 * damaged; unreadable is set when nothing of it can be relied on. */
static int load_config(char *buf)
{
	char ttmp[600];
	int len, ok, nul;

	tmp_path(ttmp, sizeof(ttmp), SEC_PATH);
	ok = read_retry(SEC_PATH, buf, FILE_MAX, &len);
	if (ok >= 0) {
		/* a damaged file still gives up the lines that parse (the
		 * PIN, child mode): the lock must not fail open over a NUL
		 * tail or a list that outgrew the old bound */
		take_text(buf, len);
		/* PIN lines that make no PIN, a file cut short, or no PIN
		 * in a damaged file or one without child= (an empty one):
		 * what it held cannot be known */
		if (pin_broken() || cut_short() ||
		    (!pin_pair() && (!ok || !child_seen))) {
			if (ttmp[0] && take_tmp_copy(ttmp, buf, pin_seen))
				return 0;
			reset_state();
			unreadable = 1;
			return -1;
		}
		/* the file reads fine: a temp file beside it is a crash's
		 * leftover (the rename never came, the file is the last
		 * good one). It goes now - kept, it would bring an old PIN
		 * back the day the parent deletes "security" on a PC */
		if (ok == 1 && ttmp[0] && !unlink(ttmp))
			sync_dir_of(SEC_PATH);
		return ok == 1 ? 0 : -1;
	}
	/* -2, the file is there but could not be opened (a permission
	 * problem, an I/O error): it must not be mistaken for "no file",
	 * which would boot unlocked. Or no file because /boot did not mount:
	 * it may well be on the card, out of this start's sight */
	if (ok == -2 || boot_unmounted) {
		unreadable = 1;
		return -1;
	}
	/* no file. A crash between the temp file's write and the rename can
	 * leave "security.tmp" behind: the settings are not lost - a whole
	 * one takes the file's place, so it lasts beyond this boot. A damaged
	 * one with a PIN is read for what parses and left as it is (not one
	 * cut short, which is below) */
	if (!ttmp[0])
		return 0;
	ok = read_retry(ttmp, buf, FILE_MAX, &len);
	if (ok == -1)
		return 0;
	if (ok == -2) {
		unreadable = 1;
		return -1;
	}
	nul = !ok && memchr(buf, 0, (size_t)len);
	take_text(buf, len);
	if ((ok == 1 || nul) &&
	    (cut_short() ||
	     (!pin_pair() && (nul || pin_broken() || !child_seen)))) {
		/* the very first save, never finished (a later one leaves
		 * the file in place): there was no PIN before it, so no
		 * lock */
		reset_state();
		if (!unlink(ttmp))
			sync_dir_of(SEC_PATH);
		return 0;
	}
	if (!ok && (!pin_pair() || cut_short())) {
		reset_state();
		unreadable = 1;
		return -1;
	}
	if (ok == 1 && !rename(ttmp, SEC_PATH))
		sync_dir_of(SEC_PATH);
	return ok == 1 ? 0 : -1;
}

int sec_init(void)
{
	char *buf;
	int len, ok, rc = 0, usage_bad = 0, counted_s = 0;

	reset_state();
	writable = usage_writable = 1;
	boot_unmounted = boot_state_failed();

	buf = malloc(FILE_MAX + 1);
	if (!buf) {
		/* nothing could be read: as a file that cannot be opened,
		 * never as "no file" (that would boot unlocked) */
		unreadable = 1;
		writable = usage_writable = 0;
		return -1;
	}
	rc = load_config(buf);
	free(buf);
	if (iters_damaged || pin_damaged)
		rc = -1;	/* rounds past the cap, or a hash line that
				   did not decode: damaged */
	/* a file that could not be read whole is not written over with what
	 * the console can only guess at: the writes stay refused until the
	 * PIN has been entered in this session (sec_verify_pin makes them).
	 * A file that reads fine but lacks fields is not damaged this way -
	 * it is simply the "no PIN" state */
	if (rc || boot_unmounted)
		writable = 0;

	/* both halves of the hash must have been there */
	have_pin = have_salt && have_hash;

	/* a file without boot_lock (written before the start-up lock was a
	 * setting of its own, or one that lost the line) keeps the old
	 * rule: a PIN locks the start-up - never the open way */
	if (boot_lock < 0)
		boot_lock = have_pin;

	/* child mode without a PIN could never be left: leaving it asks
	 * for the PIN, which was never set (the config can say it from a
	 * time when one was, or the PIN file can have gone) */
	if (!have_pin)
		child = 0;

	/* the cool-down that a restart must not skip: it is a wall time, so
	 * it only means something while the clock is set */
	wait_until = fail_until;
	if (wait_until && now_wall() < WALL_MIN)
		wait_until = 0;
	cap_wait();

	playing = 0;
	played_ms = 0;
	last_press = 0;
	locked = 0;
	warned = 0;
	counted = 0;
	usage_bad = 0;
	buf = malloc(FILE_MAX + 1);
	if (buf) {
		ok = read_retry(USAGE_PATH, buf, FILE_MAX, &len);
		/* The count is the one number the lock depends on: a file that
		 * is there but cannot be read whole (a NUL, one too big, a
		 * read error) or one this start cannot see because /boot did
		 * not mount is not "nothing played". It is unreadable, and
		 * the allowance fails closed (the lock below); the lines that
		 * still parse are kept, never a guess of zero. */
		if (ok == 0 || ok == -2)
			usage_bad = 1;
		else if (ok == -1 && boot_unmounted)
			usage_bad = 1;
		if (ok >= 0) {
			char *p = buf, *e;

			for (; p && *p; p = e) {
				e = strchr(p, '\n');
				if (e)
					*e++ = 0;
				p[strcspn(p, "\r\n")] = 0;
				/* the old rest keys (rest_s=, rest_need_s=)
				 * of a file written before the lock stopped
				 * lifting itself are ignored: the round they
				 * were counting is behind, and the lock is
				 * what played_s= says it is */
				if (!strncmp(p, "played_s=", 9)) {
					if (!take_seconds(p + 9, &played_ms))
						counted_s = 1;
				} else if (!strncmp(p, "resume_folder=", 14)) {
					snprintf(resume_folder,
						 sizeof(resume_folder), "%s",
						 p + 14);
				} else if (!strncmp(p, "resume_entry=", 13)) {
					snprintf(resume_entry,
						 sizeof(resume_entry), "%s",
						 p + 13);
				} else if (!strncmp(p, "resume_state=", 13)) {
					snprintf(resume_state,
						 sizeof(resume_state), "%s",
						 p + 13);
				}
			}
		}
		/* every write starts with the count: a file without one is
		 * not "nothing played" either */
		if (ok >= 0 && !counted_s)
			usage_bad = 1;
		free(buf);
	} else {
		usage_bad = 1;	/* no memory: the count is unknown too */
	}
	played_saved = played_ms;
	if (usage_bad) {
		/* what is on the card could not be read, so what the
		 * console would write over it is a guess: the same rule as
		 * a damaged security file (that file is not written until
		 * the PIN has been entered, or the parent starts a new day
		 * or sets the allowance), and the lock below fails closed */
		rc = -1;
		usage_writable = 0;
	}
	if (boot_unmounted)
		usage_writable = 0;
	/* a lock that was up when the power went off is still up: the
	 * allowance used up means the lock, and only the parent's PIN and
	 * "New day" lift it - a restart never does, and no waiting does.
	 * The file is written on the next tick, not now (a read-only card
	 * must not keep the console from starting) */
	if (child && limit_min &&
	    (usage_bad || played_ms >= (long long)limit_min * 60000))
		locked = 1;
	return rc;
}

/* ---------------------------------------------------------- the PIN */

int sec_pin_set(void)
{
	/* an unreadable file counts as having a PIN: the boot must stay
	 * locked, and sec_verify_pin() refuses every input until the file
	 * can be read again (a PC deletion, or the card's health) */
	return have_pin || unreadable;
}

int sec_pin_len(void)
{
	return have_pin ? pin_len : SEC_PIN_MIN;
}

int sec_pin_len_known(void)
{
	return have_pin && pin_len_seen;
}

int sec_tries_saved(void)
{
	/* fail_unsaved: a wrong try whose save failed (a FAT card remounted
	 * read-only, a full partition) after a start that could write */
	return writable && !fail_unsaved;
}

int sec_child_on(void)
{
	return child;
}

int sec_pin_valid(const char *digits)
{
	size_t i, n;

	if (!digits)
		return 0;
	n = strlen(digits);
	if (n < SEC_PIN_MIN || n > SEC_PIN_MAX)
		return 0;
	for (i = 0; i < n; i++)
		if (digits[i] < '0' || digits[i] > '9')
			return 0;
	return 1;
}

/* a salt from the kernel's random device; a fallback of the time and the
 * process's own numbers if that is not there (the console has devtmpfs, so
 * in practice it is) */
static void make_salt(unsigned char *salt)
{
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	size_t have = 0;

	if (fd >= 0) {
		while (have < SALT_LEN) {
			ssize_t r = read(fd, salt + have, SALT_LEN - have);

			if (r <= 0)
				break;
			have += (size_t)r;
		}
		close(fd);
	}
	if (have < SALT_LEN) {
		unsigned long long mix = (unsigned long long)now_wall() ^
					 ((unsigned long long)getpid() << 32);

		for (; have < SALT_LEN; have++) {
			mix = mix * 6364136223846793005ULL + 1442695040888963407ULL;
			salt[have] = (unsigned char)(mix >> 33);
		}
	}
}

int sec_set_pin(const char *digits)
{
	return sec_set_pin_lock(digits, -1);
}

int sec_set_pin_lock(const char *digits, int lock)
{
	struct sec_snap s;
	int first = !have_pin;

	if (!sec_pin_valid(digits))
		return SEC_BADARG;
	if (!writable)
		return SEC_IO;
	if (snap_take(&s, 0))
		return SEC_IO;
	/* a changed PIN keeps the start-up lock as it was; a first one
	 * takes what it was made for (lock -1: the lock, as "Set PIN") */
	if (lock >= 0)
		boot_lock = lock != 0;
	else if (!have_pin)
		boot_lock = 1;
	pin_len = (int)strlen(digits);
	pin_len_seen = 1;
	pin_iters = SEC_KDF_ITERS;
	make_salt(pin_salt);
	sec_pbkdf2_sha256(digits, strlen(digits), pin_salt, SALT_LEN,
			  pin_iters, pin_hash, HASH_LEN);
	have_pin = 1;
	fail_total = 0;
	fail_until = 0;
	wait_until = 0;
	fail_own = 1;		/* a new PIN starts the count over */
	if (snap_commit(&s) != SEC_OK) {
		fail_own = 0;
		return SEC_IO;
	}
	fail_own = 0;
	/* a first PIN closes the USB debug shell (usb_shell_off above).
	 * A changed PIN must not silently undo a deliberate shell-on */
	if (first)
		usb_shell_off();
	return SEC_OK;
}

int sec_remove_pin(void)
{
	struct sec_snap s;
	int i;

	if (!writable)
		return SEC_IO;
	if (snap_take(&s, 0))
		return SEC_IO;
	have_pin = 0;
	memset(pin_hash, 0, sizeof(pin_hash));
	memset(pin_salt, 0, sizeof(pin_salt));
	pin_len = SEC_PIN_MIN;
	pin_len_seen = 0;
	pin_iters = SEC_KDF_ITERS;
	/* the PIN goes, and child mode with it: leaving child mode asks for
	 * the PIN, which is about to be gone (a new PIN keeps child mode;
	 * this is not that). The start-up lock has nothing to ask for: a
	 * next PIN decides it again (sec_set_pin_lock) */
	child = 0;
	boot_lock = 0;
	fail_total = 0;
	fail_until = 0;
	wait_until = 0;
	fail_own = 1;
	i = snap_commit(&s);
	fail_own = 0;
	return i;
}

int sec_wait_s(void)
{
	long long left;

	cap_wait();
	left = wait_until - now_wall();
	return left > 0 ? (int)left : 0;
}

int sec_tries_left(void)
{
	if (sec_wait_s())
		return 0;
	/* after a cool-down one try is taken; a wrong one starts the next
	 * cool-down at once */
	return fail_total < TRIES ? TRIES - fail_total : 1;
}

/* the cool-down grows with the tries made: 30 s, 60 s, 2 min, 4 min,
 * 10 min and then 10 min. Both the trigger (TRIES wrong tries start the
 * wait) and the level come from the count on the card (fail_total, wrong
 * tries since the last right PIN), whichever process made them: the
 * frontend, the File Manager started again and again, a restart. */
static void failed_try(void)
{
	long long cool;

	/* the card first: a try made by another process counts here */
	merge_fail();
	fail_total++;
	if (fail_total < TRIES) {
		/* every wrong try is on the card at once */
		fail_own = 1;
		if (save_config())
			fail_unsaved = 1;
		fail_own = 0;
		return;
	}
	cool = COOL_MIN;
	for (int i = TRIES; i < fail_total && cool < COOL_MAX; i++)
		cool *= 2;
	if (cool > COOL_MAX)
		cool = COOL_MAX;
	wait_until = now_wall() + cool;
	/* kept across a restart only while the clock is set: without it the
	 * number would mean nothing after the next start */
	fail_until = now_wall() >= WALL_MIN ? wait_until : 0;
	fail_own = 1;
	if (save_config())
		fail_unsaved = 1;
	fail_own = 0;
}

int sec_verify_pin(const char *digits)
{
	unsigned char hash[HASH_LEN];

	if (!sec_pin_valid(digits))
		return SEC_BADARG;
	if (unreadable) {
		/* the file could not be read: there is no PIN to check
		 * against, and guessing "no PIN" would unlock the boot.
		 * Every input is wrong; nothing is counted against a file
		 * that could not be written anyway */
		return SEC_WRONG;
	}
	if (!have_pin)
		return SEC_OK;		/* no PIN: nothing to check against */
	merge_fail();		/* a wait another process started counts */
	if (sec_wait_s())
		return SEC_WAIT;
	sec_pbkdf2_sha256(digits, strlen(digits), pin_salt, SALT_LEN,
			  pin_iters, hash, HASH_LEN);
	if (!same_bytes(hash, pin_hash, HASH_LEN)) {
		failed_try();
		return sec_wait_s() ? SEC_WAIT : SEC_WRONG;
	}
	/* the PIN that just matched proves the settings in memory are the
	 * ones the parent entered: a file that could not be read whole may
	 * be written over again from here (the next save repairs it) */
	writable = usage_writable = 1;
	/* only write when something is there to reset: a correct PIN after a
	 * clean run must not rewrite the card, and failed_try() has already
	 * kept the failed tries */
	if (fail_total || fail_until || wait_until) {
		fail_total = 0;
		fail_until = wait_until = 0;
		fail_own = 1;
		save_config();
		fail_own = 0;
	}
	return SEC_OK;
}

/* ------------------------------------------------------- what is shown */

int sec_settings_allowed(void)
{
	return !child;
}

int sec_native_menu_allowed(void)
{
	return !child;
}

const char *sec_save_profile(void)
{
	return child ? "child" : "";
}

/* the apps that are never available in child mode, whatever the parent
 * allows (the owner's decision): the two built-in emulators, apps.c's
 * known_icons - RetroArch's menu is the card browser, and PCSX4All is the
 * PSX front. Pure id check; callers gate on sec_child_on(). x7-launch
 * refuses them the same way. */
int sec_app_never_child(const char *id)
{
	if (!id)
		return 0;
	/* a plain id test, not a list: the owner's decision is that these
	 * are never for a child, whatever the lists say (the File Manager
	 * runs as root and sees the whole system) */
	return !strcmp(id, "retroarch") || !strcmp(id, "pcsx4all") ||
	       !strcmp(id, "files");
}

/* an app, by the id it is started with (the <id> of
 * Exec=x7-launch --app <id>, or the .app file's name without its
 * extension for an app started another way). Only what the parent chose:
 * in child mode the Apps tab is there while at least one app passes this;
 * the page counts its entries with it and hides the tab when none does. */
int sec_app_visible(const char *id)
{
	if (!child || !id)
		return 1;
	/* the built-in emulators are never available in child mode, even
	 * when the parent allowed them (the owner's decision) */
	if (sec_app_never_child(id))
		return 0;
	if (mode == SEC_MODE_ALLOW)
		return list_find(&l_allow_app, id) >= 0;
	return list_find(&l_block_app, id) < 0;
}

int sec_system_visible(const char *folder)
{
	if (!child || !folder)
		return 1;
	/* a favorite, or a single game that is allowed, needs its system */
	return sec_system_rule(folder) || list_under(&l_fav, folder) ||
	       (mode == SEC_MODE_ALLOW && list_under(&l_allow_game, folder));
}

int sec_game_visible(const char *folder, const char *entry)
{
	char key[ITEM_MAX];

	if (!child || !folder || !entry)
		return 1;
	if (game_key(key, sizeof(key), folder, entry))
		return 0;
	/* a favorite of the child's shows whatever the lists say, in a system
	 * that is blocked too (where it brings no other game with it) */
	if (list_find(&l_fav, key) >= 0)
		return 1;
	/* an entry for a folder covers the games in it (list_has_parent): a
	 * hidden or blocked folder takes its games with it, and in allow
	 * mode a hidden entry beats an allowed one at any depth */
	if (mode == SEC_MODE_ALLOW) {
		if (list_covers(&l_allow_hide_game, folder, key))
			return 0;
		if (list_find(&l_allow_sys, folder) >= 0)
			return 1;
		return list_covers(&l_allow_game, folder, key);
	}
	return list_find(&l_block_sys, folder) < 0 &&
	       !list_covers(&l_block_game, folder, key);
}

/* --------------------------------------------------------- child mode */

int sec_child_set(int on)
{
	struct sec_snap s;

	if (on && !have_pin)
		return -1;
	if (snap_take(&s, 0))
		return SEC_IO;
	child = on ? 1 : 0;
	if (!child)
		/* the round is over: what was counted since loading is on
		 * the card, and a console with child mode off has no
		 * business writing the playtime file again */
		counted = 0;
	if (snap_commit(&s) != SEC_OK)
		return SEC_IO;
	if (on)
		/* child mode on closes the USB debug shell, as a first PIN
		 * does (sec_set_pin_lock, usb_shell_off above) */
		usb_shell_off();
	return SEC_OK;
}

int sec_unreadable(void)
{
	return unreadable;
}

/* ------------------------------------------------- the start-up lock */

int sec_boot_lock(void)
{
	/* a file that cannot be read keeps the lock up (fail-closed: its
	 * own lock screen says how to recover) */
	if (unreadable)
		return 1;
	return have_pin && boot_lock > 0;
}

int sec_boot_lock_set(int on)
{
	struct sec_snap s;

	if (on && !have_pin)
		return -1;
	if (snap_take(&s, 0))
		return SEC_IO;
	boot_lock = on ? 1 : 0;
	return snap_commit(&s);
}

int sec_mode(void)
{
	return mode;
}

int sec_mode_set(int m)
{
	struct sec_snap s;

	if (m != SEC_MODE_ALLOW && m != SEC_MODE_BLOCK)
		return -1;
	if (snap_take(&s, 0))
		return SEC_IO;
	mode = m;
	return snap_commit(&s);
}

/* the switch of one system, in the mode child mode uses: 1 visible (or
 * "everything under it allowed"), 0 blocked / not allowed */
int sec_system_rule(const char *folder)
{
	if (!folder)
		return 1;
	if (mode == SEC_MODE_ALLOW)
		return list_find(&l_allow_sys, folder) >= 0;
	return list_find(&l_block_sys, folder) < 0;
}

int sec_system_set(const char *folder, int on)
{
	struct sec_snap s;
	unsigned mask;
	int rc;

	if (!folder || strlen(folder) >= FOLDER_MAX)
		return -1;
	mask = mode == SEC_MODE_ALLOW ?
	       (SNAP_ALLOW_SYS | SNAP_ALLOW_GAME | SNAP_ALLOW_HIDE) :
	       SNAP_BLOCK_SYS;
	if (!on)
		mask |= SNAP_FAV;
	if (snap_take(&s, mask))
		return SEC_IO;
	if (mode == SEC_MODE_ALLOW) {
		if (on) {
			rc = list_add(&l_allow_sys, folder);
		} else {
			/* the whole system goes: its single games and its
			 * exceptions go with it, or it would come back */
			list_del(&l_allow_sys, folder);
			list_del_prefix(&l_allow_game, folder, 0);
			list_del_prefix(&l_allow_hide_game, folder, 0);
			rc = 0;
		}
	} else {
		if (on) {
			list_del(&l_block_sys, folder);
			rc = 0;
		} else {
			rc = list_add(&l_block_sys, folder);
		}
	}
	if (rc) {
		snap_free(&s);
		return -1;
	}
	if (!on)		/* its favorites too, or it would still show */
		list_del_prefix(&l_fav, folder, 0);
	return snap_commit(&s);
}

/* the switch of one game, in the mode child mode uses */
int sec_game_rule(const char *folder, const char *entry)
{
	char key[ITEM_MAX];

	if (!folder || !entry)
		return 1;
	if (game_key(key, sizeof(key), folder, entry))
		return 1;
	if (list_find(&l_fav, key) >= 0)
		return 1;	/* a favorite is always on */
	if (mode == SEC_MODE_ALLOW) {
		if (list_covers(&l_allow_hide_game, folder, key))
			return 0;
		return list_find(&l_allow_sys, folder) >= 0 ||
		       list_covers(&l_allow_game, folder, key);
	}
	return !list_covers(&l_block_game, folder, key);
}

/* unmark: a favorite is none any more (a game switched off) */
static int game_set(const char *folder, const char *entry, int on, int unmark)
{
	char key[ITEM_MAX];
	struct sec_snap s;
	unsigned mask;
	int rc;

	if (!folder || !entry || strlen(folder) >= FOLDER_MAX)
		return -1;
	if (game_key(key, sizeof(key), folder, entry))
		return -1;
	mask = mode == SEC_MODE_ALLOW ?
	       (SNAP_ALLOW_GAME | SNAP_ALLOW_HIDE) : SNAP_BLOCK_GAME;
	if (unmark)
		mask |= SNAP_FAV;
	if (snap_take(&s, mask))
		return SEC_IO;
	rc = 0;
	if (mode == SEC_MODE_ALLOW) {
		if (on) {
			list_del(&l_allow_hide_game, key);
			rc = list_add(&l_allow_game, key);
		} else if (list_find(&l_allow_sys, folder) >= 0 ||
			   list_has_parent(&l_allow_game, folder, key)) {
			/* its system, or the folder it is in, is allowed: hide
			 * just this one */
			rc = list_add(&l_allow_hide_game, key);
			list_del(&l_allow_game, key);
		} else {
			list_del(&l_allow_game, key);
			list_del(&l_allow_hide_game, key);
		}
		if (rc) {
			/* a full list: nothing of the switch stays */
			snap_restore(&s);
			snap_free(&s);
			return SEC_IO;
		}
	} else if (on) {
		list_del(&l_block_game, key);
	} else {
		rc = list_add(&l_block_game, key);
	}
	if (rc) {
		snap_free(&s);
		return -1;
	}
	if (unmark)
		list_del(&l_fav, key);
	return snap_commit(&s);
}

int sec_game_set(const char *folder, const char *entry, int on)
{
	return game_set(folder, entry, on, !on);	/* off is off */
}

int sec_game_list_off(const char *folder, const char *entry)
{
	return game_set(folder, entry, 0, 0);
}

/* is the game one of the child's favorites? (The game itself: an entry for a
 * folder covers nothing here, a favorite is one game.) */
int sec_game_fav(const char *folder, const char *entry)
{
	char key[ITEM_MAX];

	return l_fav.n && folder && entry &&
	       !game_key(key, sizeof(key), folder, entry) &&
	       list_find(&l_fav, key) >= 0;
}

/* Mark it, or take the mark away. The other lists stay as they are: without
 * the mark the game is what they say again. */
int sec_game_fav_set(const char *folder, const char *entry, int on)
{
	char key[ITEM_MAX];
	struct sec_snap s;

	if (!folder || !entry || strlen(folder) >= FOLDER_MAX ||
	    game_key(key, sizeof(key), folder, entry))
		return -1;
	if (snap_take(&s, SNAP_FAV))
		return SEC_IO;
	if (!on) {
		list_del(&l_fav, key);
	} else if (list_add(&l_fav, key)) {
		snap_free(&s);
		return -1;	/* the list is full */
	}
	return snap_commit(&s);
}

/* the switch of one app, in the mode child mode uses */
int sec_app_rule(const char *id)
{
	if (!id)
		return 1;
	if (mode == SEC_MODE_ALLOW)
		return list_find(&l_allow_app, id) >= 0;
	return list_find(&l_block_app, id) < 0;
}

int sec_app_set(const char *id, int on)
{
	struct sec_snap s;
	unsigned mask;
	int rc;

	if (!id || !*id || strlen(id) >= APP_ID_MAX)
		return -1;
	mask = mode == SEC_MODE_ALLOW ? SNAP_ALLOW_APP : SNAP_BLOCK_APP;
	if (snap_take(&s, mask))
		return SEC_IO;
	if (mode == SEC_MODE_ALLOW) {
		if (on) {
			rc = list_add(&l_allow_app, id);
		} else {
			list_del(&l_allow_app, id);
			rc = 0;
		}
	} else {
		if (on) {
			list_del(&l_block_app, id);
			rc = 0;
		} else {
			rc = list_add(&l_block_app, id);
		}
	}
	if (rc) {
		snap_free(&s);
		return -1;
	}
	return snap_commit(&s);
}

/* an app that is gone from the card: its id leaves both of child mode's
 * lists, so another app that later gets the same id is not allowed (or
 * left blocked) by what the parent chose for this one. 0 when nothing was
 * there or it was saved. */
int sec_app_forget(const char *id)
{
	struct sec_snap s;

	if (!id || !*id || strlen(id) >= APP_ID_MAX)
		return -1;
	if (list_find(&l_allow_app, id) < 0 && list_find(&l_block_app, id) < 0)
		return 0;
	if (snap_take(&s, SNAP_ALLOW_APP | SNAP_BLOCK_APP))
		return SEC_IO;
	list_del(&l_allow_app, id);
	list_del(&l_block_app, id);
	return snap_commit(&s);
}

/* another app took this id (appperm.c): the Allow entry was not for it, a
 * block stays. Not 0 either while the file was not read whole: the entry may
 * be in what was lost. */
int sec_app_unallow(const char *id)
{
	struct sec_snap s;

	if (!writable || !id || !*id || strlen(id) >= APP_ID_MAX)
		return -1;
	if (list_find(&l_allow_app, id) < 0)
		return 0;
	if (snap_take(&s, SNAP_ALLOW_APP))
		return SEC_IO;
	list_del(&l_allow_app, id);
	return snap_commit(&s);
}

/* ------------------------------------------------------- the lists */

int sec_list_count(int kind)
{
	switch (kind) {
	case SEC_LIST_SYS:
		return mode == SEC_MODE_ALLOW ? l_allow_sys.n :
						l_block_sys.n;
	case SEC_LIST_GAME:
		return mode == SEC_MODE_ALLOW ? l_allow_game.n :
						l_block_game.n;
	case SEC_LIST_GAME_HIDDEN:
		return mode == SEC_MODE_ALLOW ? l_allow_hide_game.n : 0;
	case SEC_LIST_APP:
		return mode == SEC_MODE_ALLOW ? l_allow_app.n :
						l_block_app.n;
	case SEC_LIST_FAV:
		return l_fav.n;
	}
	return 0;
}

const char *sec_list_item(int kind, int i)
{
	switch (kind) {
	case SEC_LIST_SYS:
		return list_item(mode == SEC_MODE_ALLOW ? &l_allow_sys :
							&l_block_sys, i);
	case SEC_LIST_GAME:
		return list_item(mode == SEC_MODE_ALLOW ? &l_allow_game :
							&l_block_game, i);
	case SEC_LIST_GAME_HIDDEN:
		return list_item(mode == SEC_MODE_ALLOW ? &l_allow_hide_game :
							NULL, i);
	case SEC_LIST_APP:
		return list_item(mode == SEC_MODE_ALLOW ? &l_allow_app :
							&l_block_app, i);
	case SEC_LIST_FAV:
		return list_item(&l_fav, i);
	}
	return NULL;
}

/* Remove one stored entry, whatever the setters would do: the Security
 * page's stale rows name an entry that is already on the list, and the
 * setter of the same state would leave it there. A game's entry takes the
 * favorite of the same key along: the two are one row there, and what is
 * left of them after a power cut must not be the one that shows the game.
 * 0 removed, SEC_IO the write was refused, -1 not on that list. */
int sec_list_remove(int kind, const char *entry)
{
	struct sec_list *l;
	struct sec_snap s;
	unsigned mask;
	int i;

	if (!entry)
		return -1;
	switch (kind) {
	case SEC_LIST_SYS:
		l = mode == SEC_MODE_ALLOW ? &l_allow_sys : &l_block_sys;
		mask = mode == SEC_MODE_ALLOW ? SNAP_ALLOW_SYS : SNAP_BLOCK_SYS;
		break;
	case SEC_LIST_GAME:
		l = mode == SEC_MODE_ALLOW ? &l_allow_game : &l_block_game;
		mask = mode == SEC_MODE_ALLOW ? SNAP_ALLOW_GAME :
						SNAP_BLOCK_GAME;
		mask |= SNAP_FAV;
		break;
	case SEC_LIST_GAME_HIDDEN:
		if (mode != SEC_MODE_ALLOW)
			return -1;
		l = &l_allow_hide_game;
		mask = SNAP_ALLOW_HIDE | SNAP_FAV;
		break;
	case SEC_LIST_APP:
		l = mode == SEC_MODE_ALLOW ? &l_allow_app : &l_block_app;
		mask = mode == SEC_MODE_ALLOW ? SNAP_ALLOW_APP : SNAP_BLOCK_APP;
		break;
	case SEC_LIST_FAV:
		l = &l_fav;
		mask = SNAP_FAV;
		break;
	default:
		return -1;
	}
	i = list_find(l, entry);
	if (i < 0)
		return -1;
	if (snap_take(&s, mask))
		return SEC_IO;
	/* (the favorite first: entry may be the text of l's own) */
	if (mask & SNAP_FAV && l != &l_fav)
		list_del(&l_fav, entry);
	list_del_at(l, i);
	return snap_commit(&s);
}

/* ------------------------------------------------- the play allowance */

int sec_limit_min(void)
{
	return limit_min;
}

/* The parent's allowance, in minutes. Setting it (changed or not) starts a
 * fresh round: the terms changed, so what the last round counted is behind
 * and the child gets the whole allowance from now. */
int sec_limit_set(int minutes)
{
	struct sec_snap s;

	if (minutes < 0 || minutes > 1440)
		return -1;
	if (snap_take(&s, 0))
		return SEC_IO;
	limit_min = minutes;
	played_ms = 0;
	locked = 0;
	warned = 0;
	if (snap_commit(&s) != SEC_OK)
		return SEC_IO;
	/* the reset count is on the card with the new terms (the usage
	 * file, not the config): a crash before the next flush would
	 * otherwise bring the last round's time back. A fresh round is not
	 * a guess, so it replaces a damaged playtime file too */
	if (!save_usage())
		usage_writable = 1;
	return SEC_OK;
}

int sec_play_left_s(void)
{
	long long left;

	if (!child || !limit_min)
		return -1;
	left = (long long)limit_min * 60 - played_ms / 1000;
	return left > 0 ? (int)left : 0;
}

/* the lock screen and the launch check: the allowance is used up. Only
 * "New day" after the parent's PIN lifts it - no waiting does. */
int sec_limit_locked(void)
{
	return locked && child && limit_min;
}

int sec_play_used_s(void)
{
	return (int)(played_ms / 1000);
}

/* "New day" from the lock screen, after the PIN: the count starts fresh
 * and the lock lifts - the only way it lifts. 0 ok, SEC_IO the card would
 * not take it (the counter is reset either way, until the next start). */
int sec_new_day(void)
{
	played_ms = 0;
	locked = 0;
	warned = 0;
	if (save_usage())
		return SEC_IO;
	usage_writable = 1;
	return SEC_OK;
}

/* A button press: the idle pause of the count runs from the last one. The
 * input layer feeds every press it sees - keys, the D-pad and sticks as
 * buttons, FN, VOL and POWER - with the press's own stamp. */
void sec_press(long long mono_ms)
{
	/* a press past the closed idle window resumes the count from its
	 * own moment, not from the last tick: the ticks past the window
	 * counted nothing, and the time between the last tick and this
	 * press is no play - without this it would count, up to one tick
	 * too much. Held (menu, standby) counts nothing anyway, and its
	 * resume sets the baseline itself */
	if (playing && !held && mono_ms > last_press + SEC_IDLE_MS &&
	    mono_ms > play_from)
		play_from = mono_ms;
	last_press = mono_ms;
}

void sec_play_start(long long mono_ms)
{
	playing = 1;
	held = 0;
	play_from = mono_ms;
	last_press = mono_ms;	/* the start is the baseline press: the idle
				   pause runs from here until a real one */
	last_flush = mono_ms;
	/* the count as it stands, on the card as the game starts (when it
	 * moved since the last write): the 30 s cadence runs from here (one
	 * write per launch, and only with an allowance in force) */
	sec_play_flush();
}

int sec_play_tick(long long mono_ms)
{
	long long delta, window_end, limit_ms;
	int left, events = 0;

	if (!playing)
		return 0;
	/* no allowance in force, or the count held (the in-game menu,
	 * standby): nothing counted, nothing written to the card */
	if (!child || !limit_min || held) {
		play_from = mono_ms;
		return 0;
	}
	/* the idle pause: counting runs only up to the last press +
	 * SEC_IDLE_MS - it stops exactly there, not when the stop is
	 * noticed; a press opens a new window from its moment */
	window_end = last_press + SEC_IDLE_MS;
	delta = (mono_ms < window_end ? mono_ms : window_end) - play_from;
	play_from = mono_ms;
	if (delta < 0)
		delta = 0;
	if (delta > TICK_CAP_MS)	/* a stall counts, a jumped clock not */
		delta = TICK_CAP_MS;
	played_ms += delta;
	counted = 1;
	/* the allowance is used up: the lock goes up and stays until the
	 * parent enters the PIN and chooses "New day" */
	limit_ms = (long long)limit_min * 60000;
	if (!locked && played_ms >= limit_ms)
		locked = 1;
	left = sec_play_left_s();
	if (left >= 0) {
		if (left <= 0 && !(warned & SEC_OVER)) {
			warned |= SEC_OVER;
			events |= SEC_OVER;
		} else if (left <= 120 && left > 0 &&
			   !(warned & SEC_WARN_2)) {
			warned |= SEC_WARN_2 | SEC_WARN_10;
			events |= SEC_WARN_2;
		} else if (left <= 600 && left > 120 &&
			   !(warned & SEC_WARN_10)) {
			warned |= SEC_WARN_10;
			events |= SEC_WARN_10;
		}
	}
	/* an event (a warning, the limit going up) writes the card at once:
	 * after a power cut the count at that moment matters more than the
	 * 30 s cadence. Stop already writes at once. */
	if (events || mono_ms - last_flush >= FLUSH_MS) {
		last_flush = mono_ms;
		sec_play_flush();
	}
	return events;
}

void sec_play_hold(int on, long long mono_ms)
{
	if (!playing)
		return;
	if (on && !held) {
		held = 1;
		/* the time held is not play: what was counted is on the
		 * card now (the menu or the standby may last, and the
		 * battery may not) */
		sec_play_flush();
	} else if (!on && held) {
		held = 0;
		play_from = mono_ms;	/* counting goes on from here */
		/* the resume follows a press (the button that closes the
		 * menu or wakes the console): the idle pause runs from
		 * here, not from a press long before the hold */
		last_press = mono_ms;
	}
}

void sec_play_stop(long long mono_ms)
{
	if (playing) {
		sec_play_tick(mono_ms);
		playing = 0;
	}
	sec_play_flush();
}

/* The line the frontend writes to the emulator's command FIFO for a tick's
 * events, so the emulator draws the banner over the game:
 *
 *	X7_OSD timer <minutes left>
 *
 * (the timer OSD, the same channel the volume and brightness pills use;
 * 0 at the limit). 1 written, 0 when the events say nothing. */
int sec_play_banner(char *dst, size_t n, int events)
{
	int minutes;

	if (events & SEC_OVER)
		minutes = 0;
	else if (events & SEC_WARN_2)	/* a game can start with less left */
		minutes = sec_play_left_s() > 60 ? 2 : 1;
	else if (events & SEC_WARN_10)
		minutes = 10;
	else
		return 0;
	return snprintf(dst, n, "X7_OSD timer %d\n", minutes) > 0;
}

void sec_play_flush(void)
{
	/* a console with no limit never writes the card for this, and a
	 * count that has not moved since the last write (an idle or held
	 * count) must not rewrite the same bytes every 30 s */
	if (!usage_writable || played_ms == played_saved)
		return;
	if (counted || (child && limit_min))
		save_usage();
}

void sec_clock_override(long long wall)
{
	clock_override = wall;
}

/* ------------------------------------------------- the time's-up state */

/* The frontend's wait for the time's-up state: 0 keep waiting, 1 the file
 * is there, 2 the wait is over (SEC_STATE_WAIT_MS passed). The caller
 * deletes the slot's old file first, so "it is there" means "it was just
 * written". */
int sec_wait_state(const char *path, long long started_ms, long long now_ms)
{
	struct stat st;

	/* (lstat: a link put there is not the state just written) */
	if (path && !lstat(path, &st) && S_ISREG(st.st_mode))
		return 1;
	if (now_ms - started_ms >= SEC_STATE_WAIT_MS)
		return 2;
	return 0;
}

/* Remember the state saved because the time ran out: the next start of this
 * game in child mode picks it up once. Written with the playtime file. */
int sec_resume_note(const char *folder, const char *entry, const char *state)
{
	/* one line each in the playtime file: no line break or other control
	 * character may come in with them (the state's path is the
	 * emulator's) */
	if (!folder || !entry || !state || !*state ||
	    strlen(folder) >= sizeof(resume_folder) ||
	    strlen(entry) >= sizeof(resume_entry) ||
	    strlen(state) >= sizeof(resume_state) ||
	    has_ctl(folder) || has_ctl(entry) || has_ctl(state))
		return -1;
	snprintf(resume_folder, sizeof(resume_folder), "%s", folder);
	snprintf(resume_entry, sizeof(resume_entry), "%s", entry);
	snprintf(resume_state, sizeof(resume_state), "%s", state);
	return usage_writable ? (save_usage() ? -1 : 0) : -1;
}

/* Is there a time's-up state for this game to load, once? */
int sec_resume_pending(const char *folder, const char *entry)
{
	struct stat st;

	if (!child || !folder || !entry || !resume_entry[0])
		return 0;
	/* another game's limit: not this game's business */
	if (strcmp(folder, resume_folder) || strcmp(entry, resume_entry))
		return 0;
	/* the parent removed it (Storage, or the FN menu): forget it */
	if (lstat(resume_state, &st) || !S_ISREG(st.st_mode)) {
		resume_folder[0] = resume_entry[0] = resume_state[0] = 0;
		if (usage_writable)
			save_usage();
		return 0;
	}
	return 1;
}

const char *sec_resume_state(void)
{
	return resume_state;
}

/* The state was loaded (or could not be): it is not to be loaded again. */
int sec_resume_done(const char *folder, const char *entry)
{
	if (!resume_entry[0] || !folder || !entry ||
	    strcmp(folder, resume_folder) || strcmp(entry, resume_entry))
		return 0;
	resume_folder[0] = resume_entry[0] = resume_state[0] = 0;
	if (usage_writable)
		save_usage();
	return 1;
}

/* ------------------------------------------------------------- tests */

/* the tests need to see whether a write is refused and what is in memory */
int sec_test_writable(void)
{
	return writable;
}

/* the tests' own view: SHA-256 compressions run so far (they measure
 * deltas): a reused HMAC key must not re-hash the key pads per iteration */
unsigned long long sec_test_blocks(void)
{
	return sha_blocks;
}
