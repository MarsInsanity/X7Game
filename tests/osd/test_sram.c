/* The atomic SRAM writer (RetroArch 0008), taken from the patched save.c
 * (sram_writer.h, written by run-tests.sh) and driven against a stubbed
 * libretro-common file layer. open/fsync/close/fstat are the libc's own, so
 * the fsync and the folder sync really happen. What it must show:
 * a complete write renames the temporary file over the old SRAM, and a
 * short write, a failing close or a failing rename leaves the old SRAM as
 * it was with the temporary file gone. */
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PATH_MAX_LENGTH 4096
#define RETRO_VFS_FILE_ACCESS_WRITE 1
#define RETRO_VFS_FILE_ACCESS_HINT_NONE 0

typedef FILE RFILE;

static bool string_is_empty(const char *s)
{
	return !s || !*s;
}

#define RARCH_WARN(...) ((void)0)

/* the knobs and the recorder */
static bool fail_open, fail_write, fail_close, fail_rename;
static char opened[PATH_MAX_LENGTH];
static char renamed_from[PATH_MAX_LENGTH], renamed_to[PATH_MAX_LENGTH];
static char deleted_path[PATH_MAX_LENGTH];

static void reset(void)
{
	fail_open = fail_write = fail_close = fail_rename = false;
	opened[0] = renamed_from[0] = renamed_to[0] = deleted_path[0] = '\0';
}

static RFILE *filestream_open(const char *path, unsigned mode, unsigned hints)
{
	FILE *f;

	(void)mode;
	(void)hints;
	snprintf(opened, sizeof(opened), "%s", path);
	if (fail_open)
		return NULL;
	if (!(f = fopen(path, "wb")))
		return NULL;
	return f;
}

static int64_t filestream_write(RFILE *f, const void *data, int64_t size)
{
	/* a card that fills up: the write comes up short */
	if (fail_write)
		return size - 1;
	return (int64_t)fwrite(data, 1, (size_t)size, f);
}

static int filestream_close(RFILE *f)
{
	int r = fclose(f);

	return fail_close ? -1 : r;
}

static int filestream_rename(const char *old_path, const char *new_path)
{
	snprintf(renamed_from, sizeof(renamed_from), "%s", old_path);
	snprintf(renamed_to, sizeof(renamed_to), "%s", new_path);
	if (fail_rename)
		return -1;
	return rename(old_path, new_path);
}

static int filestream_delete(const char *path)
{
	snprintf(deleted_path, sizeof(deleted_path), "%s", path);
	return remove(path);
}

static void path_basedir(char *dir)
{
	char *p = strrchr(dir, '/');

	if (p)
		*p = '\0';
}

#ifdef HAVE_ZLIB
/* the compressed path: writes the data, says whether it did (as the real
 * one checks its close, see 0007) */
static bool rzipstream_write_file(const char *path, const void *data,
      int64_t size)
{
	FILE *f = fopen(path, "wb");
	size_t n;

	if (!f)
		return false;
	n = fwrite(data, 1, (size_t)size, f);
	if (fclose(f) != 0)
		return false;
	return n == (size_t)size;
}
#endif

#include "sram_writer.h"

static int failures;

#define CHECK(x) do { \
	if (!(x)) { printf("FAIL: %s\n", #x); failures++; } \
} while (0)

static long long slurp(const char *path, char *buf, size_t n)
{
	FILE *f = fopen(path, "rb");
	long long r;

	if (!f)
		return -1;
	r = (long long)fread(buf, 1, n - 1, f);
	buf[r] = '\0';
	fclose(f);
	return r;
}

static void put(const char *path, const char *text)
{
	FILE *f = fopen(path, "wb");

	if (!f || fputs(text, f) == EOF || fclose(f) != 0)
	{
		printf("FAIL: cannot prepare %s\n", path);
		exit(2);
	}
}

int main(int argc, char **argv)
{
	char buf[4096];
	char path[PATH_MAX_LENGTH], tmp[PATH_MAX_LENGTH + 4];

	if (argc != 2)
	{
		printf("usage: test_sram <work dir>\n");
		return 2;
	}
	snprintf(path, sizeof(path), "%s/game.srm", argv[1]);
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);

	/* a complete write: the new SRAM is renamed over the old one, and
	 * nothing is removed or left behind */
	put(path, "OLD SAVE");
	reset();
	CHECK(content_write_ram_file(path, "NEW SAVE", 8, false));
	CHECK(!strcmp(renamed_from, tmp) && !strcmp(renamed_to, path));
	CHECK(slurp(path, buf, sizeof(buf)) == 8 && !memcmp(buf, "NEW SAVE", 8));
	CHECK(deleted_path[0] == '\0');
	CHECK(access(tmp, F_OK) != 0);

	/* a short write: the old save is still there, the temporary file is
	 * gone, and nothing was renamed */
	put(path, "OLD SAVE");
	reset();
	fail_write = true;
	CHECK(!content_write_ram_file(path, "NEW SAVE", 8, false));
	CHECK(renamed_from[0] == '\0');
	CHECK(slurp(path, buf, sizeof(buf)) == 8 && !memcmp(buf, "OLD SAVE", 8));
	CHECK(!strcmp(deleted_path, tmp));
	CHECK(access(tmp, F_OK) != 0);

	/* a close that fails (a full card losing its last buffered bytes):
	 * the same */
	put(path, "OLD SAVE");
	reset();
	fail_close = true;
	CHECK(!content_write_ram_file(path, "NEW SAVE", 8, false));
	CHECK(renamed_from[0] == '\0');
	CHECK(slurp(path, buf, sizeof(buf)) == 8 && !memcmp(buf, "OLD SAVE", 8));
	CHECK(!strcmp(deleted_path, tmp));

	/* a rename that fails (the card was taken out or is read-only): the
	 * same */
	put(path, "OLD SAVE");
	reset();
	fail_rename = true;
	CHECK(!content_write_ram_file(path, "NEW SAVE", 8, false));
	CHECK(slurp(path, buf, sizeof(buf)) == 8 && !memcmp(buf, "OLD SAVE", 8));
	CHECK(!strcmp(deleted_path, tmp));

	/* an empty or short temporary file is not the SRAM: the real writer
	 * sees it through the file layer's size, so the short-write case
	 * above is what covers it. A core with no SRAM writes nothing: no
	 * path, no write. */
	reset();
	CHECK(!content_write_ram_file("", "NEW SAVE", 8, false));
	CHECK(opened[0] == '\0' && deleted_path[0] == '\0');

	/* the compressed path (the RZIP stream): written beside, renamed in */
#ifdef HAVE_ZLIB
	put(path, "OLD SAVE");
	reset();
	CHECK(content_write_ram_file(path, "NEW SAVE", 8, true));
	CHECK(!strcmp(renamed_from, tmp) && !strcmp(renamed_to, path));
	CHECK(slurp(path, buf, sizeof(buf)) == 8 && !memcmp(buf, "NEW SAVE", 8));
#endif

	printf(failures ? "test_sram: %d checks failed\n" : "test_sram: all ok\n",
	      failures);
	return failures != 0;
}
