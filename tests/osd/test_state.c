/* The state save's commit (RetroArch 0007), taken from the patched
 * task_save.c (state_commit.h, written by run-tests.sh) and run against the
 * real file system: x7_atomic.h's commit, whose open/fsync/rename are the
 * libc's own, with filestream_delete stubbed to see what it removes. What it
 * must show:
 * a complete temporary state is renamed over the old one; a short one, an
 * empty one and a failing rename leave the old state as it was, with the
 * temporary file gone; and a save whose close failed is not put in place at
 * all - with compression the size cannot show that the RZIP footer is
 * missing. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define PATH_MAX_LENGTH 4096
#define SAVE_TASK_FLAG_COMPRESS_FILES (1 << 7)

/* the fields the commit reads, with their types in task_save.c */
typedef struct
{
   ssize_t written;
   uint8_t flags;
   char path[PATH_MAX_LENGTH];
   char tmp_path[PATH_MAX_LENGTH];
} save_task_state_t;

#define RARCH_WARN(...) ((void)0)
#define RARCH_ERR(...)  ((void)0)

/* what the commit removed */
static char deleted_path[PATH_MAX_LENGTH];

static int filestream_delete(const char *path)
{
   snprintf(deleted_path, sizeof(deleted_path), "%s", path);
   return remove(path);
}

#include "x7_atomic.h"
#include "state_commit.h"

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

static void put(const char *path, const char *text, size_t n)
{
   FILE *f = fopen(path, "wb");

   if (!f || fwrite(text, 1, n, f) != n || fclose(f) != 0)
   {
      printf("FAIL: cannot prepare %s\n", path);
      exit(2);
   }
}

int main(int argc, char **argv)
{
   char buf[4096];
   char path[PATH_MAX_LENGTH], tmp[PATH_MAX_LENGTH + 8];
   save_task_state_t state;

   if (argc != 2)
   {
      printf("usage: test_state <work dir>\n");
      return 2;
   }
   memset(&state, 0, sizeof(state));
   snprintf(state.path, sizeof(state.path), "%s/game.state", argv[1]);
   if (!x7_atomic_tmp_path(state.tmp_path, sizeof(state.tmp_path),
            state.path, X7_ATOMIC_TMP))
   {
      printf("FAIL: the temporary name does not fit\n");
      return 2;
   }
   snprintf(path, sizeof(path), "%s", state.path);
   snprintf(tmp, sizeof(tmp), "%s", state.tmp_path);

   /* a complete write: the new state is renamed over the old one, and
    * nothing is removed or left behind */
   put(path, "OLD STATE", 9);
   put(tmp, "NEW STATE", 9);
   state.written = 9;
   deleted_path[0] = '\0';
   CHECK(task_save_state_commit(&state));
   CHECK(slurp(path, buf, sizeof(buf)) == 9 && !memcmp(buf, "NEW STATE", 9));
   CHECK(deleted_path[0] == '\0');
   CHECK(access(tmp, F_OK) != 0);

   /* a short temporary file (the card filled up before the close): the old
    * state stays, the temporary file is gone */
   put(path, "OLD STATE", 9);
   put(tmp, "NEW", 3);
   state.written = 9;
   deleted_path[0] = '\0';
   CHECK(!task_save_state_commit(&state));
   CHECK(slurp(path, buf, sizeof(buf)) == 9 && !memcmp(buf, "OLD STATE", 9));
   CHECK(access(tmp, F_OK) != 0);

   /* compressed: the size is not known, so a file of any size that was
    * closed is the state */
   put(path, "OLD STATE", 9);
   put(tmp, "RZIP", 4);
   state.written = 10;
   state.flags   = SAVE_TASK_FLAG_COMPRESS_FILES;
   deleted_path[0] = '\0';
   CHECK(task_save_state_commit(&state));
   CHECK(slurp(path, buf, sizeof(buf)) == 4 && !memcmp(buf, "RZIP", 4));
   CHECK(access(tmp, F_OK) != 0);

   /* compressed and empty: a decompressor that never got a block, or a
    * card that failed at the close: not a state */
   put(path, "OLD STATE", 9);
   put(tmp, "", 0);
   state.written = 0;
   state.flags   = SAVE_TASK_FLAG_COMPRESS_FILES;
   deleted_path[0] = '\0';
   CHECK(!task_save_state_commit(&state));
   CHECK(slurp(path, buf, sizeof(buf)) == 9 && !memcmp(buf, "OLD STATE", 9));
   CHECK(access(tmp, F_OK) != 0);

   /* A failing RZIP close: the stream wrote every block, so the file is
    * the size the save meant (which shows nothing), and only the close
    * says the footer is missing. That is what the task's caller passes to
    * task_save_state_finish(), and nothing is put in place. */
   put(path, "OLD STATE", 9);
   put(tmp, "NEW STATE", 9);
   state.written  = 9;
   state.flags    = SAVE_TASK_FLAG_COMPRESS_FILES;
   deleted_path[0] = '\0';
   CHECK(!task_save_state_finish(&state, true));
   CHECK(slurp(path, buf, sizeof(buf)) == 9 && !memcmp(buf, "OLD STATE", 9));
   CHECK(!strcmp(deleted_path, tmp));
   CHECK(access(tmp, F_OK) != 0);

   /* and a close that went through: the same one is committed */
   put(path, "OLD STATE", 9);
   put(tmp, "NEW STATE", 9);
   deleted_path[0] = '\0';
   CHECK(task_save_state_finish(&state, false));
   CHECK(slurp(path, buf, sizeof(buf)) == 9 && !memcmp(buf, "NEW STATE", 9));
   CHECK(access(tmp, F_OK) != 0);

   /* the rename fails (a card pulled out, a file system that says no):
    * rename() of a file onto a directory fails for any user. The old state
    * stays, the temporary file goes. */
   put(path, "OLD STATE", 9);
   put(tmp, "NEW STATE", 9);
   remove(path);
   if (mkdir(path, 0755) != 0)
   {
      printf("FAIL: cannot make %s a folder\n", path);
      return 2;
   }
   deleted_path[0] = '\0';
   CHECK(!task_save_state_commit(&state));
   CHECK(access(path, F_OK) == 0 && access(tmp, F_OK) != 0);
   rmdir(path);

   /* a name that did not fit: no temporary file to put in place */
   memset(&state, 0, sizeof(state));
   snprintf(state.path, sizeof(state.path), "%s/game.state", argv[1]);
   deleted_path[0] = '\0';
   CHECK(!task_save_state_finish(&state, false));
   CHECK(!task_save_state_finish(&state, true));
   CHECK(deleted_path[0] == '\0');

   printf(failures ? "test_state: %d checks failed\n"
                   : "test_state: all ok\n", failures);
   return failures != 0;
}
