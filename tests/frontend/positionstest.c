/* positionstest - positions.c on its own, the read side of the Game
 * Switcher's saved positions (docs/GAME-SWITCHER.md): the key hash (the
 * profile, the folder and the entry), the strict record parsing, the
 * newest-first listing of the current profile only, the boot marker taken
 * once (another profile's used up, not resumed), and a clear that removes
 * the record, the picture and a marker naming it. Runs on the real sources
 * (positions.c and common/x7pos.c, included whole, so the static helpers are
 * checked too); path_of() is stubbed: every absolute path goes under
 * $X7FE_ROOT, whose positions folder the caller made. The
 * records and notes of tests/positions ($X7_POS_GOLDEN) are read too: what
 * x7-position writes (tests/hwmon/position_test.c compares it) and what is
 * no record.
 *
 * Every check prints "ok: what" or "FAIL: what"; a FAIL is the exit 1. */
#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

/* a card error: reads of the file whose path ends in card_bad fail */
static char card_bad[64];

static ssize_t card_read(int fd, void *buf, size_t n)
{
	char link[64], path[700];
	ssize_t len;
	size_t bad = strlen(card_bad);

	snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
	len = bad ? readlink(link, path, sizeof(path)) : 0;
	if (bad && len >= (ssize_t)bad &&
	    !memcmp(path + len - bad, card_bad, bad)) {
		errno = EIO;
		return -1;
	}
	return read(fd, buf, n);
}

/* and looking at the file whose path ends in card_unstat fails */
static char card_unstat[64];

static int card_lstat(const char *path, struct stat *st)
{
	size_t len = strlen(path), bad = strlen(card_unstat);

	if (bad && len >= bad && !strcmp(path + len - bad, card_unstat)) {
		errno = EIO;
		return -1;
	}
	return lstat(path, st);
}

/* and removing the file whose path ends in card_keep fails */
static char card_keep[64];

static int card_unlink(const char *path)
{
	size_t len = strlen(path), bad = strlen(card_keep);

	if (bad && len >= bad && !strcmp(path + len - bad, card_keep)) {
		errno = EIO;
		return -1;
	}
	return unlink(path);
}

#define read card_read
#define lstat(p, s) card_lstat(p, s)
#define unlink(p) card_unlink(p)
#include "x7pos.c"
#include "positions.c"
#undef unlink
#undef lstat
#undef read

/* the static helpers of x7pos.c by the names the checks use */
#define make_key	x7pos_key
#define key_ok		x7pos_key_ok
#define rec_read	x7pos_record_read

/* security.c's: the test turns child mode on and off */
static int child;

int sec_child_on(void)
{
	return child;
}

/* games.c's: the one game the old scan started in the folder "Old" of psx (it
 * was one game, its key the folder's name; now a category) */
int games_legacy_key(const char *folder, const char *entry, char *dst,
		     size_t n)
{
	if (strcmp(folder, "psx") || strcmp(entry, "Old/Disc 1.cue") || n < 4)
		return -1;
	memcpy(dst, "Old", 4);
	return 0;
}

void path_of(char *dst, size_t n, const char *path)
{
	const char *r = getenv("X7FE_ROOT");

	snprintf(dst, n, "%s%s", r ? r : "", path);
}

static int fails;

/* the FIFO test's alarm: read_small() waited on a FIFO for 5 s */
static void fifo_hung(int sig)
{
	static const char msg[] = "FAIL: a FIFO is refused, not waited on "
				  "(read_small() blocked on it for 5 s)\n";

	(void)sig;
	(void)!write(1, msg, sizeof(msg) - 1);
	_exit(1);
}

static void ck(const char *what, int cond)
{
	printf("%s: %s\n", cond ? "ok" : "FAIL", what);
	if (!cond)
		fails++;
}

static char dir[600];

/* dir/name */
static const char *at(const char *name)
{
	static char path[700];

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	return path;
}

static void put(const char *name, const void *data, size_t n)
{
	FILE *f = fopen(at(name), "wb");

	if (!f) {
		perror(at(name));
		exit(2);
	}
	fwrite(data, 1, n, f);
	fclose(f);
}

#define PUTS(name, s)	put(name, s, strlen(s))

static void drop_file(const char *name)
{
	unlink(at(name));
}

static int exists(const char *name)
{
	struct stat st;

	return !lstat(at(name), &st);
}

/* a record as x7-position writes it, at the key of profile/folder/entry */
static void rec_in(const char *profile, const char *folder, const char *entry,
		   long long saved)
{
	char key[KEY_LEN + 1], text[600], name[KEY_LEN + 5];

	make_key(profile, folder, entry, key);
	snprintf(text, sizeof(text),
		 "profile=%s\nfolder=%s\nentry=%s\nsaved=%lld\n",
		 profile, folder, entry, saved);
	snprintf(name, sizeof(name), "%s.pos", key);
	PUTS(name, text);
}

/* the same in the main profile */
static void rec(const char *folder, const char *entry, long long saved)
{
	rec_in(POS_MAIN, folder, entry, saved);
}

/* main's key of folder/entry */
static void mkey(const char *folder, const char *entry, char *dst)
{
	make_key(POS_MAIN, folder, entry, dst);
}

static void boot(const char *text)
{
	PUTS("boot-resume", text);
}

/* another inode number, the same text and time: what reading a file again
 * can give on FAT and exFAT, which make the numbers up */
static void renumber(const char *name)
{
	char path[700], tmp[710], buf[2048];
	struct timespec t[2];
	struct stat a, b;
	FILE *f;
	size_t n;

	snprintf(path, sizeof(path), "%s", at(name));
	snprintf(tmp, sizeof(tmp), "%s.n", path);
	f = fopen(path, "rb");
	if (!f || stat(path, &a)) {
		perror(path);
		exit(2);
	}
	n = fread(buf, 1, sizeof(buf), f);
	fclose(f);
	f = fopen(tmp, "wb");
	if (!f) {
		perror(tmp);
		exit(2);
	}
	fwrite(buf, 1, n, f);
	fclose(f);
	t[0] = a.st_atim;
	t[1] = a.st_mtim;
	if (utimensat(AT_FDCWD, tmp, t, 0) || rename(tmp, path) ||
	    stat(path, &b) || a.st_ino == b.st_ino) {
		printf("FAIL: %s was not renumbered\n", name);
		fails++;
	}
}

/* every file gone: each part starts from nothing */
static void wipe(void)
{
	DIR *d = opendir(dir);
	struct dirent *e;

	if (!d)
		return;
	while ((e = readdir(d)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
			unlink(at(e->d_name));
	closedir(d);
}

/* ---- the golden files, through positions.h's functions alone */

/* the file <golden>/<sub>/<name> into the positions folder as `as` */
static size_t golden_put(const char *sub, const char *name, const char *as,
			 char *buf, size_t max)
{
	char path[900];
	size_t n;
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s/%s", getenv("X7_POS_GOLDEN"), sub,
		 name);
	f = fopen(path, "rb");
	if (!f) {
		perror(path);
		exit(2);
	}
	n = fread(buf, 1, max, f);
	fclose(f);
	put(as, buf, n);
	return n;
}

/* a file of the positions folder is these n bytes */
static int holds(const char *name, const char *want, size_t n)
{
	char buf[4096];
	FILE *f = fopen(at(name), "rb");
	size_t got;

	if (!f)
		return 0;
	got = fread(buf, 1, sizeof(buf), f);
	fclose(f);
	return got == n && !memcmp(buf, want, n);
}

/* the next row of a table, its cols columns; 0 at the end */
static int golden_row(FILE *f, char *line, size_t n, char **col, int cols)
{
	int i;

	do {
		if (!fgets(line, (int)n, f))
			return 0;
	} while (*line == '#');
	line[strcspn(line, "\n")] = 0;
	for (i = 0; i < cols; i++) {
		col[i] = i ? strchr(col[i - 1], '\t') : line;
		if (!col[i]) {
			printf("FAIL: a golden row with %d columns\n", i);
			exit(1);
		}
		if (i)
			*col[i]++ = 0;
	}
	return 1;
}

static FILE *golden_table(const char *name)
{
	const char *dir_ = getenv("X7_POS_GOLDEN");
	char path[900];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", dir_ ? dir_ : ".", name);
	f = fopen(path, "rb");
	ck(name, f != NULL);
	if (!f)
		exit(1);
	return f;
}

static void golden_files(void)
{
	char line[1200], what[1400], name[40], buf[4096];
	char fo[256], en[256];
	char *c[6];
	struct position out[POS_MAX];
	FILE *f;
	size_t n;

	/* what x7-position writes: found, listed as it is, resumed, marked */
	f = golden_table("names.tsv");
	while (golden_row(f, line, sizeof(line), c, 5)) {
		char mark[KEY_LEN + 2];

		wipe();
		child = !strcmp(c[0], "child");
		snprintf(name, sizeof(name), "%s.pos", c[4]);
		n = golden_put("written", name, name, buf, sizeof(buf));
		snprintf(what, sizeof(what), "x7-position's record of %s %s/%s",
			 c[0], c[1], c[2]);
		ck(what, positions_has(c[1], c[2]) &&
		   positions_list(out, POS_MAX) == 1 &&
		   !strcmp(out[0].key, c[4]) && !strcmp(out[0].profile, c[0]) &&
		   !strcmp(out[0].folder, c[1]) && !strcmp(out[0].entry, c[2]) &&
		   out[0].saved == atoll(c[3]));
		snprintf(mark, sizeof(mark), "%s\n", c[4]);
		ck("... its note and its mark, byte for byte",
		   !positions_boot_mark(c[1], c[2]) &&
		   holds("boot-resume", mark, KEY_LEN + 1) &&
		   !positions_boot_take(fo, sizeof(fo), en, sizeof(en)) &&
		   !strcmp(fo, c[1]) && !strcmp(en, c[2]) &&
		   !exists("boot-resume") &&
		   !positions_mark_stale(c[1], c[2], NULL) &&
		   !positions_has(c[1], c[2]) && holds(name, buf, n));
		snprintf(name, sizeof(name), "%s.stale", c[4]);
		ck("... the mark is \"1\"", holds(name, "1\n", 2));
	}
	fclose(f);
	child = 0;

	/* records strictly: one that is none is skipped, and stays as it is */
	f = golden_table("odd.tsv");
	while (golden_row(f, line, sizeof(line), c, 4)) {
		char as[40];

		wipe();
		snprintf(name, sizeof(name), "%s.pos", c[0]);
		snprintf(as, sizeof(as), "%s.pos", c[1]);
		n = golden_put("odd", name, as, buf, sizeof(buf));
		snprintf(what, sizeof(what), "%s: %s record", c[3],
			 strcmp(c[2], "ok") ? "no" : "a");
		ck(what, positions_list(out, POS_MAX) == !strcmp(c[2], "ok") &&
		   holds(as, buf, n));
	}
	fclose(f);

	/* boot notes: what a start and a drop make of each */
	f = golden_table("notes.tsv");
	while (golden_row(f, line, sizeof(line), c, 6)) {
		wipe();
		rec("snes", "mario.smc", 100);
		golden_put("notes", c[0], "boot-resume", buf, sizeof(buf));
		snprintf(what, sizeof(what), "the note, %s: a game %s, then it %s",
			 c[5], c[1], c[2]);
		ck(what, !positions_boot_take(fo, sizeof(fo), en, sizeof(en)) ==
		   !strcmp(c[1], "yes") &&
		   exists("boot-resume") == !strcmp(c[2], "stays"));
		golden_put("notes", c[0], "boot-resume", buf, sizeof(buf));
		positions_boot_drop("snes", "mario.smc");
		snprintf(what, sizeof(what), "... a drop for the game: it %s",
			 c[3]);
		ck(what, exists("boot-resume") == !strcmp(c[3], "stays"));
	}
	fclose(f);
	wipe();
}

int main(void)
{
	struct position out[POS_MAX], p;
	char key[KEY_LEN + 1], key2[KEY_LEN + 1], text[700];
	const char *root = getenv("X7FE_ROOT");
	int n;

	if (!root)
		root = ".";
	snprintf(dir, sizeof(dir), "%s/share/system/positions", root);

	/* ---- the hash: the standard FNV-1a 64 vectors */
	ck("FNV-1a 64 of the empty string is the offset basis",
	   fnv1a(FNV_OFFSET, "", 0) == 0xcbf29ce484222325ULL);
	ck("FNV-1a 64 of \"a\"",
	   fnv1a(FNV_OFFSET, "a", 1) == 0xaf63dc4c8601ec8cULL);
	ck("FNV-1a 64 of \"foobar\"",
	   fnv1a(FNV_OFFSET, "foobar", 6) == 0x85944171f73967e8ULL);
	mkey("snes", "mario.smc", key);
	ck("a key is 16 lower-case hex digits", key_ok(key));
	ck("and is the hash of profile \\n folder \\n entry",
	   fnv1a(fnv1a(fnv1a(fnv1a(fnv1a(FNV_OFFSET, "main", 4), "\n", 1),
			     "snes", 4), "\n", 1),
		 "mario.smc", 9) == strtoull(key, NULL, 16));
	/* a vector worked by hand outside this code (python, the
	 * acceptance test's own hash) */
	ck("main\\nsnes\\nmario.smc is 4730bebcfd7b6066",
	   !strcmp(key, "4730bebcfd7b6066"));
	make_key(POS_CHILD, "snes", "mario.smc", key2);
	ck("the child profile's key of the same game is another",
	   strcmp(key, key2) != 0);
	mkey("snes", "zelda.smc", key2);
	ck("another game, another key", strcmp(key, key2) != 0);
	ck("a key with a capital is no key", !key_ok("0123456789ABCDEF"));
	ck("nor is a short one", !key_ok("0123456789abcde"));

	/* ---- a record, strictly (a literal's length, any NUL in it too) */
#define PARSE(k, s)	rec_parse(k, s, sizeof(s) - 1, &p)
	rec("snes", "mario.smc", 1700000000);
	ck("a record of the writer's shape parses", !rec_read(dir, key, &p));
	ck("its fields are the file's",
	   !strcmp(p.folder, "snes") && !strcmp(p.entry, "mario.smc") &&
	   p.saved == 1700000000 && !strcmp(p.key, key) &&
	   !strcmp(p.profile, "main"));
	ck("the lines in another order are the same record",
	   !PARSE(key, "saved=1\nentry=mario.smc\nfolder=snes\nprofile=main\n"));
	ck("the last line without its newline is fine",
	   !PARSE(key, "profile=main\nfolder=snes\nentry=mario.smc\nsaved=1"));
	ck("a missing profile= is no record",
	   PARSE(key, "folder=snes\nentry=mario.smc\nsaved=1\n"));
	ck("a profile that is neither main nor child is no record",
	   PARSE(key, "profile=kids\nfolder=snes\nentry=mario.smc\nsaved=1\n"));
	ck("a child record at main's key is no record",
	   PARSE(key, "profile=child\nfolder=snes\nentry=mario.smc\nsaved=1\n"));
	ck("an unknown line is no record",
	   PARSE(key, "profile=main\nfolder=snes\nentry=mario.smc\nsaved=1\n"
		 "x=2\n"));
	ck("a missing saved= is no record",
	   PARSE(key, "profile=main\nfolder=snes\nentry=mario.smc\n"));
	ck("a repeated line is no record",
	   PARSE(key, "profile=main\nfolder=snes\nfolder=psx\n"
		 "entry=mario.smc\nsaved=1\n"));
	ck("an empty line is no record",
	   PARSE(key, "profile=main\nfolder=snes\n\nentry=mario.smc\n"
		 "saved=1\n"));
	ck("a saved= that is not a number is no record",
	   PARSE(key, "profile=main\nfolder=snes\nentry=mario.smc\n"
		 "saved=soon\n"));
	ck("a negative saved= is no record",
	   PARSE(key, "profile=main\nfolder=snes\nentry=mario.smc\n"
		 "saved=-5\n"));
	ck("a NUL inside is no record",
	   PARSE(key, "profile=main\nfolder=snes\nentry=mario.smc\n"
		 "saved=1\n\0"));
	ck("a record whose stem is not its key is no record",
	   PARSE(key2, "profile=main\nfolder=snes\nentry=mario.smc\n"
		 "saved=1\n"));

	ck("a saved= with a leading space is no record",
	   PARSE(key, "profile=main\nfolder=snes\nentry=mario.smc\n"
		 "saved= 1\n"));
	ck("a saved= with a plus is no record",
	   PARSE(key, "profile=main\nfolder=snes\nentry=mario.smc\n"
		 "saved=+1\n"));
	/* the stems of these are their own keys: only the character is
	 * wrong in them */
	{
		char k3[KEY_LEN + 1];

		mkey("snes", "ma\rrio.smc", k3);
		ck("a control character in the entry is no record",
		   PARSE(k3, "profile=main\nfolder=snes\nentry=ma\rrio.smc\n"
			 "saved=1\n"));
		mkey("sn\033es", "mario.smc", k3);
		ck("an escape in the folder is no record",
		   PARSE(k3, "profile=main\nfolder=sn\033es\nentry=mario.smc\n"
			 "saved=1\n"));
		mkey("snes", "mar\tio.smc", k3);
		ck("a tab in the entry is no record",
		   PARSE(k3, "profile=main\nfolder=snes\nentry=mar\tio.smc\n"
			 "saved=1\n"));
		mkey("snes", "Mário ☆.smc", k3);
		ck("UTF-8 names are records",
		   !PARSE(k3, "profile=main\nfolder=snes\n"
			  "entry=Mário ☆.smc\nsaved=1\n"));
	}

	/* ---- what is read is bounded, no link is followed, no FIFO
	 * blocks */
	{
		char buf[2100];
		char link[700], target[KEY_LEN + 5];
		int r;

		/* the link points at a real record, which read_small()
		 * would read if it followed it */
		snprintf(target, sizeof(target), "%s.pos", key);
		ck("the link's target is a record that reads",
		   read_small(at(target), buf, sizeof(buf) - 1) > 0);
		snprintf(link, sizeof(link), "%s/link.pos", dir);
		r = symlink(at(target), link);
		ck("a link can be made", r == 0);
		ck("a link is not read through",
		   read_small(link, buf, sizeof(buf) - 1) < 0);
		unlink(link);
		memset(buf, 'x', sizeof(buf) - 1);
		buf[sizeof(buf) - 1] = 0;
		PUTS("big.pos", buf);
		ck("a file over the bound is refused",
		   read_small(at("big.pos"), buf, 1024) < 0);
		drop_file("big.pos");
		PUTS("empty.pos", "");
		ck("an empty file is refused",
		   read_small(at("empty.pos"), buf, sizeof(buf) - 1) < 0);
		drop_file("empty.pos");
		/* a FIFO by a record's name: refused at once (without
		 * O_NONBLOCK the open would wait for a writer forever) */
		ck("a FIFO can be made", mkfifo(at("fifo.pos"), 0600) == 0);
		/* code that waits on it would hang here: the alarm makes
		 * that a failure instead */
		fflush(stdout);		/* the handler cannot */
		signal(SIGALRM, fifo_hung);
		alarm(5);
		ck("a FIFO is refused, not waited on",
		   read_small(at("fifo.pos"), buf, sizeof(buf) - 1) < 0);
		alarm(0);
		signal(SIGALRM, SIG_DFL);
		drop_file("fifo.pos");
	}

	/* ---- the list: newest first, good records only */
	wipe();
	rec("snes", "mario.smc", 100);
	rec("snes", "sonic.smc", 300);
	rec("snes", "zelda.smc", 200);
	/* a record whose stem is not the key of its content */
	{
		char name[KEY_LEN + 5];

		mkey("snes", "ghost.smc", key2);
		snprintf(name, sizeof(name), "%s.pos", key2);
		PUTS(name, "profile=main\nfolder=snes\nentry=other.smc\n"
		     "saved=999\n");
	}
	PUTS("zzz.pos", "profile=main\nfolder=snes\nentry=x.smc\nsaved=400\n");
	PUTS("0123456789abcdef.pos.tmp", "junk");
	/* a record of the old shape (no profile line) at its old key */
	{
		char name[KEY_LEN + 5];
		unsigned long long h = FNV_OFFSET;

		h = fnv1a(h, "snes\nold.smc", 12);
		snprintf(name, sizeof(name), "%016llx.pos", h);
		PUTS(name, "folder=snes\nentry=old.smc\nsaved=800\n");
	}
	/* the child profile's: not main's to list */
	rec_in(POS_CHILD, "snes", "kirby.smc", 700);
	n = positions_list(out, POS_MAX);
	ck("three good records are listed (main's, none of the old shape, "
	   "none of the child's)", n == 3);
	ck("newest first",
	   n == 3 && out[0].saved == 300 && out[1].saved == 200 &&
	   out[2].saved == 100);
	n = positions_list(out, 2);
	ck("max keeps the newest",
	   n == 2 && out[0].saved == 300 && out[1].saved == 200);
	ck("positions_has finds a game", positions_has("snes", "mario.smc"));
	ck("and not one that is not there", !positions_has("snes", "nope.smc"));
	ck("nor a record whose content is not its key",
	   !positions_has("snes", "ghost.smc"));
	ck("nor the child profile's game", !positions_has("snes", "kirby.smc"));

	/* ---- child mode on: the child profile's, and only those */
	child = 1;
	n = positions_list(out, POS_MAX);
	ck("child mode lists the child profile's position alone",
	   n == 1 && out[0].saved == 700 && !strcmp(out[0].entry, "kirby.smc") &&
	   !strcmp(out[0].profile, "child"));
	ck("child mode: positions_has is the child's",
	   positions_has("snes", "kirby.smc") &&
	   !positions_has("snes", "mario.smc"));
	n = positions_clear("snes", "mario.smc");
	child = 0;
	ck("child mode: clearing main's game leaves main's record",
	   n == 0 && positions_has("snes", "mario.smc"));
	child = 1;
	ck("child mode: clearing the child's game removes it",
	   !positions_clear("snes", "kirby.smc") &&
	   !positions_has("snes", "kirby.smc"));
	child = 0;

	/* ---- the picture's path */
	mkey("snes", "mario.smc", key);
	{
		char dst[700];

		memset(&p, 0, sizeof(p));
		memcpy(p.key, key, sizeof(key));
		positions_thumb_path(&p, dst, sizeof(dst));
		snprintf(text, sizeof(text), "%s/%s.x7th", dir, key);
		ck("the picture's path is <key>.x7th", !strcmp(dst, text));
		memcpy(p.key, "nope", sizeof("nope"));
		positions_thumb_path(&p, dst, sizeof(dst));
		ck("no key, no path", dst[0] == 0);
	}

	/* ---- a switcher pick's older mark: kept for the switcher only */
	wipe();
	rec("snes", "metroid.smc", 500);
	mkey("snes", "metroid.smc", key);
	snprintf(text, sizeof(text), "%s.stale", key);
	ck("a plain start resumes the position before the mark",
	   positions_has("snes", "metroid.smc"));
	ck("marking a game with no record does nothing",
	   positions_mark_stale("snes", "bogus.smc", NULL) < 0 && !exists(text));
	ck("the position is marked older",
	   !positions_mark_stale("snes", "metroid.smc", NULL) && exists(text));
	ck("the switcher still lists the marked position",
	   positions_list(out, POS_MAX) == 1 &&
	   !strcmp(out[0].entry, "metroid.smc") && out[0].saved == 500);
	ck("a plain start no longer resumes it",
	   !positions_has("snes", "metroid.smc"));
	{
		char mark[KEY_LEN + 2], folder[256], entry[256];

		snprintf(mark, sizeof(mark), "%s\n", key);
		boot(mark);		/* the boot marker names it */

		ck("the boot resume ignores it, and uses the marker up",
		   positions_boot_take(folder, sizeof(folder), entry,
				       sizeof(entry)) < 0 &&
		   !exists("boot-resume"));
	}
	ck("clearing takes the mark too",
	   !positions_clear("snes", "metroid.smc") && !exists(text));

	/* ---- the boot marker: read, removed first, taken once */
	wipe();
	rec("snes", "metroid.smc", 500);
	mkey("snes", "metroid.smc", key);
	snprintf(text, sizeof(text), "%s\n", key);
	boot(text);
	{
		char folder[256], entry[256];

		ck("boot_take gives the marker's game",
		   !positions_boot_take(folder, sizeof(folder), entry,
					sizeof(entry)) &&
		   !strcmp(folder, "snes") && !strcmp(entry, "metroid.smc"));
		ck("and the marker is gone", !exists("boot-resume"));
		ck("a second take finds none",
		   positions_boot_take(folder, sizeof(folder), entry,
				       sizeof(entry)) < 0);
	}
	/* a marker naming a record that is gone: taken, resolved no */
	{
		char name[KEY_LEN + 5];

		snprintf(name, sizeof(name), "%s.pos", key);
		boot(text);
		drop_file(name);
	}
	{
		char folder[256], entry[256];

		ck("a marker with no record resolves no game",
		   positions_boot_take(folder, sizeof(folder), entry,
				       sizeof(entry)) < 0);
		ck("... and is used up all the same", !exists("boot-resume"));
	}
	/* junk: no key */
	boot("not-a-key\n");
	{
		char folder[256], entry[256];

		ck("a junk marker is no game",
		   positions_boot_take(folder, sizeof(folder), entry,
				       sizeof(entry)) < 0);
		ck("... and is removed", !exists("boot-resume"));
	}
	/* a record too long for the caller's buffer */
	rec("snes", "mario.smc", 100);
	mkey("snes", "mario.smc", key);
	snprintf(text, sizeof(text), "%s\n", key);
	boot(text);
	{
		char folder[2] = { 0, 0 }, entry[256];

		ck("a record longer than the buffer is refused",
		   positions_boot_take(folder, sizeof(folder), entry,
				       sizeof(entry)) < 0 && folder[0] == 0);
		ck("... and the marker still goes", !exists("boot-resume"));
	}
	/* a marker with a NUL inside: strlen() would see a key */
	rec("snes", "mario.smc", 100);
	mkey("snes", "mario.smc", key);
	{
		char folder[256] = "", entry[256] = "";
		char raw[KEY_LEN + 6];

		memcpy(raw, key, KEY_LEN);
		memcpy(raw + KEY_LEN, "\0junk", 5);
		put("boot-resume", raw, KEY_LEN + 5);
		ck("a marker with a NUL inside is no game",
		   positions_boot_take(folder, sizeof(folder), entry,
				       sizeof(entry)) < 0 && !folder[0]);
		ck("... and is removed", !exists("boot-resume"));
		put("boot-resume", raw, KEY_LEN + 5);
		positions_clear("snes", "zelda.smc");
		ck("clear does not take it for its own key either",
		   exists("boot-resume"));
		rec("snes", "mario.smc", 100);
		positions_clear("snes", "mario.smc");
		ck("... not even for the key before the NUL",
		   exists("boot-resume"));
		drop_file("boot-resume");
	}
	/* a marker of the other profile: removed, unused */
	rec_in(POS_CHILD, "snes", "kirby.smc", 900);
	make_key(POS_CHILD, "snes", "kirby.smc", key);
	snprintf(text, sizeof(text), "%s\n", key);
	boot(text);
	{
		char folder[256] = "", entry[256] = "";

		ck("main does not resume the child profile's marker",
		   positions_boot_take(folder, sizeof(folder), entry,
				       sizeof(entry)) < 0 && !folder[0]);
		ck("... and the marker is used up", !exists("boot-resume"));
		boot(text);
		child = 1;
		ck("child mode resumes its own marker",
		   !positions_boot_take(folder, sizeof(folder), entry,
					sizeof(entry)) &&
		   !strcmp(entry, "kirby.smc") && !exists("boot-resume"));
		child = 0;
	}

	/* ---- the bound: 14 records, POS_MAX (12) newest listed */
	wipe();
	for (int i = 0; i < 14; i++) {
		char e[32];

		snprintf(e, sizeof(e), "game%02d.smc", i);
		/* 1000..1013, each once, not in order (5 and 14 share
		 * no factor) */
		rec("snes", e, 1000 + (i * 5) % 14);
	}
	n = positions_list(out, POS_MAX);
	{
		int ok = n == POS_MAX;

		for (int i = 0; ok && i < n; i++)
			ok = out[i].saved == 1013 - i;
		ck("14 records: the 12 newest, newest first", ok);
	}

	/* ---- clear: the record, the picture and a marker naming it */
	wipe();
	rec("psx", "game.cue", 600);
	mkey("psx", "game.cue", key);
	snprintf(text, sizeof(text), "%s.x7th", key);
	PUTS(text, "X7TH....");
	snprintf(text, sizeof(text), "%s\n", key);
	boot(text);
	ck("clear says there is none left", !positions_clear("psx", "game.cue"));
	ck("the record is gone", !positions_has("psx", "game.cue"));
	snprintf(text, sizeof(text), "%s.pos", key);
	ck("... its file too", !exists(text));
	snprintf(text, sizeof(text), "%s.x7th", key);
	ck("... and the picture", !exists(text));
	ck("... and the marker naming it", !exists("boot-resume"));
	/* a marker naming another game stays */
	rec("psx", "game.cue", 600);
	rec("snes", "mario.smc", 100);
	mkey("snes", "mario.smc", key2);
	snprintf(text, sizeof(text), "%s\n", key2);
	boot(text);
	positions_clear("psx", "game.cue");
	ck("a marker naming another game stays", exists("boot-resume"));

	/* a position saved under the old key of a folder that was one game */
	wipe();
	rec("psx", "Old", 700);
	/* the record's entry, for the switcher focus on the game just left:
	 * a legacy record names the folder, not the disc now inside it */
	{
		char ent[256];

		ck("a legacy game reports the folder's old entry",
		   !positions_record_entry("psx", "Old/Disc 1.cue", ent,
					   sizeof(ent)) &&
		   !strcmp(ent, "Old"));
	}
	ck("the old key's position is the started disc's",
	   positions_has("psx", "Old/Disc 1.cue"));
	ck("... and no other disc's", !positions_has("psx", "Old/Disc 2.cue"));
	ck("... and no other system's", !positions_has("snes", "Old/Disc 1.cue"));
	rec("psx", "Old/Disc 1.cue", 800);
	{
		char ent[256];

		ck("the exact record wins over the legacy one",
		   !positions_record_entry("psx", "Old/Disc 1.cue", ent,
					   sizeof(ent)) &&
		   !strcmp(ent, "Old/Disc 1.cue"));
		ck("a game with no record reports no entry",
		   positions_record_entry("psx", "Other.cue", ent,
					  sizeof(ent)) < 0);
	}
	positions_clear("psx", "Old/Disc 1.cue");
	mkey("psx", "Old", key);
	snprintf(text, sizeof(text), "%s.pos", key);
	ck("clearing the disc's position clears the old key's record", !exists(text));
	rec("psx", "Old", 700);
	rec("psx", "Old/Disc 1.cue", 800);
	positions_clear("psx", "Old/Disc 1.cue");
	mkey("psx", "Old", key);
	snprintf(text, sizeof(text), "%s.pos", key);
	ck("a record under both keys: both go", !exists(text) &&
	   !positions_has("psx", "Old/Disc 1.cue"));

	/* a switcher pick's mark must cover the legacy key too: a plain
	 * start resumes either key */
	wipe();
	rec("psx", "Old", 700);
	rec("psx", "Old/Disc 1.cue", 800);
	ck("marking a disc with records under both keys takes both",
	   !positions_mark_stale("psx", "Old/Disc 1.cue", NULL) &&
	   !positions_has("psx", "Old/Disc 1.cue"));
	mkey("psx", "Old", key);
	snprintf(text, sizeof(text), "%s.stale", key);
	ck("the old key's mark is there too", exists(text));

	/* a record absent at launch is fresh: never mark one that appeared */
	wipe();
	{
		struct position_id id;

		memset(&id, 0, sizeof(id));	/* neither record nor marker yet */
		rec("snes", "mario.smc", 100);
		mkey("snes", "mario.smc", key);
		snprintf(text, sizeof(text), "%s.stale", key);
		ck("a record that appeared during the game is not marked",
		   !positions_mark_stale("snes", "mario.smc", &id) &&
		   !exists(text));
	}

	/* each key is checked against the identity it had at launch */
	wipe();
	rec("psx", "Old", 700);
	rec("psx", "Old/Disc 1.cue", 800);
	{
		struct position_id id;
		char name[KEY_LEN + 5];

		ck("both keys' identities are read at launch",
		   !positions_record_id("psx", "Old/Disc 1.cue", &id) &&
		   id.key[0].valid && id.key[1].valid);
		mkey("psx", "Old/Disc 1.cue", key);
		snprintf(name, sizeof(name), "%s.pos", key);
		drop_file(name);
		rec("psx", "Old/Disc 1.cue", 900);	/* only the exact key is fresh */
		ck("only the unchanged legacy key is marked",
		   !positions_mark_stale("psx", "Old/Disc 1.cue", &id));
		snprintf(text, sizeof(text), "%s.stale", key);
		ck("the exact key has no mark", !exists(text));
		mkey("psx", "Old", key);
		snprintf(text, sizeof(text), "%s.stale", key);
		ck("the legacy key has one", exists(text));
	}

	/* x7-position renames (new inode); an in-place rewrite with a new
	 * mtime counts as fresh too */
	wipe();
	rec("snes", "mario.smc", 100);
	mkey("snes", "mario.smc", key);
	snprintf(text, sizeof(text), "%s.stale", key);
	{
		struct position_id id;
		char name[KEY_LEN + 5], path[700];
		struct utimbuf t;

		ck("the record's identity is read at launch",
		   !positions_record_id("snes", "mario.smc", &id));
		snprintf(name, sizeof(name), "%s.pos", key);
		rec("snes", "mario.smc", 100);	/* same inode, new content */
		snprintf(path, sizeof(path), "%s/%s.pos", dir, key);
		t.actime = t.modtime = (time_t)id.key[0].mtime + 10;
		utime(path, &t);
		ck("an in-place rewrite with a changed mtime is not marked",
		   !positions_mark_stale("snes", "mario.smc", &id) &&
		   !exists(text));
	}

	/* a boot marker left by an earlier boot does not suppress the mark */
	wipe();
	rec("snes", "mario.smc", 100);
	mkey("snes", "mario.smc", key);
	snprintf(text, sizeof(text), "%s.stale", key);
	{
		struct position_id id;
		char mark[KEY_LEN + 2];

		snprintf(mark, sizeof(mark), "%s\n", key);
		boot(mark);				/* from an earlier boot */
		ck("the record and old marker are read at launch",
		   !positions_record_id("snes", "mario.smc", &id) &&
		   id.boot.valid);
		ck("an old boot marker does not suppress the mark",
		   !positions_mark_stale("snes", "mario.smc", &id) &&
		   exists(text));
	}

	/* a marker written during the run (POWER) does suppress it */
	wipe();
	rec("snes", "mario.smc", 100);
	mkey("snes", "mario.smc", key);
	snprintf(text, sizeof(text), "%s.stale", key);
	{
		struct position_id id;
		char mark[KEY_LEN + 2];

		ck("the record is read before POWER writes the marker",
		   !positions_record_id("snes", "mario.smc", &id));
		snprintf(mark, sizeof(mark), "%s\n", key);
		boot(mark);
		ck("a marker written during the game suppresses the mark",
		   !positions_mark_stale("snes", "mario.smc", &id) &&
		   !exists(text));
	}

	/* a failed mark drops only the keys that failed: a record replaced
	 * during the game (POWER's save) and one a boot-resume names stay */
	wipe();
	rec("psx", "Old", 700);
	rec("psx", "Old/Disc 1.cue", 800);
	{
		struct position_id id;
		char exact[KEY_LEN + 5], legacy[KEY_LEN + 5];

		ck("both keys' identities are read",
		   !positions_record_id("psx", "Old/Disc 1.cue", &id));
		mkey("psx", "Old/Disc 1.cue", exact);
		snprintf(text, sizeof(text), "%s.pos", exact);
		drop_file(text);
		rec("psx", "Old/Disc 1.cue", 900);	/* fresh this run */
		ck("dropping unmarked keys keeps the fresh record and drops the old one",
		   !positions_drop_unmarked("psx", "Old/Disc 1.cue", &id));
		snprintf(text, sizeof(text), "%s.pos", exact);
		ck("the fresh record is still there", exists(text));
		mkey("psx", "Old", legacy);
		snprintf(text, sizeof(text), "%s.pos", legacy);
		ck("the old record is gone", !exists(text));
	}

	wipe();
	rec("psx", "Old", 700);
	rec("psx", "Old/Disc 1.cue", 800);
	{
		struct position_id id;
		char legacy[KEY_LEN + 5], mark[KEY_LEN + 2];

		ck("both keys' identities are read again",
		   !positions_record_id("psx", "Old/Disc 1.cue", &id));
		mkey("psx", "Old", legacy);
		snprintf(mark, sizeof(mark), "%s\n", legacy);
		boot(mark);				/* POWER's resume */
		ck("dropping unmarked keys keeps a boot-resume-named record",
		   !positions_drop_unmarked("psx", "Old/Disc 1.cue", &id));
		snprintf(text, sizeof(text), "%s.pos", legacy);
		ck("the boot-named record is still there", exists(text));
		ck("and the boot marker is untouched", exists("boot-resume"));
	}

	/* the inode number is not the record's identity */
	wipe();
	rec("snes", "mario.smc", 100);
	mkey("snes", "mario.smc", key);
	{
		struct position_id id;
		char name[KEY_LEN + 5], stale[KEY_LEN + 8];

		snprintf(name, sizeof(name), "%s.pos", key);
		snprintf(stale, sizeof(stale), "%s.stale", key);
		ck("the record is read before its number changes",
		   !positions_record_id("snes", "mario.smc", &id));
		renumber(name);
		ck("a record with a new inode number is still marked",
		   !positions_mark_stale("snes", "mario.smc", &id) &&
		   exists(stale));
		drop_file(stale);
		ck("... and still dropped when its mark failed",
		   !positions_drop_unmarked("snes", "mario.smc", &id) &&
		   !exists(name));
	}

	/* the load's own mark (no identity) could not be written: POWER has
	 * saved nothing yet, so a marker naming the game is an old one (power
	 * resume turned off since) and must not keep the place resumable */
	wipe();
	rec("snes", "mario.smc", 100);
	mkey("snes", "mario.smc", key);
	{
		char name[KEY_LEN + 5], mark[KEY_LEN + 2];

		snprintf(name, sizeof(name), "%s.pos", key);
		snprintf(mark, sizeof(mark), "%s\n", key);
		boot(mark);
		ck("with no identity, the old boot marker and the record go",
		   !positions_drop_unmarked("snes", "mario.smc", NULL) &&
		   !exists(name) && !exists("boot-resume"));
		rec("snes", "mario.smc", 100);
		boot("0123456789abcdef\n");
		ck("another game's boot marker stays",
		   !positions_drop_unmarked("snes", "mario.smc", NULL) &&
		   !exists(name) && exists("boot-resume"));
	}

	/* a transient write failure: the first mark fails, the retry works
	 * and the entry stays for the switcher */
	wipe();
	rec("snes", "mario.smc", 100);
	mkey("snes", "mario.smc", key);
	{
		char tmp[KEY_LEN + 12], stale[KEY_LEN + 8];

		snprintf(stale, sizeof(stale), "%s.stale", key);
		snprintf(tmp, sizeof(tmp), "%s.stale.tmp", key);
		mkdir(at(tmp), 0700);		/* its temp cannot be made */
		ck("the first mark fails",
		   positions_mark_stale("snes", "mario.smc", NULL) < 0 &&
		   !exists(stale));
		rmdir(at(tmp));
		ck("the retry marks it and keeps the entry",
		   !positions_mark_stale("snes", "mario.smc", NULL) &&
		   exists(stale) && positions_has("snes", "mario.smc") == 0);
	}

	/* one key's mark is written, the other's is not: the marked record
	 * needs no dropping */
	wipe();
	rec("psx", "Old", 700);
	rec("psx", "Old/Disc 1.cue", 800);
	{
		char exact[KEY_LEN + 1], legacy[KEY_LEN + 1];
		char epos[KEY_LEN + 5], lpos[KEY_LEN + 5], tmp[KEY_LEN + 12];

		mkey("psx", "Old/Disc 1.cue", exact);
		mkey("psx", "Old", legacy);
		snprintf(epos, sizeof(epos), "%s.pos", exact);
		snprintf(lpos, sizeof(lpos), "%s.pos", legacy);
		snprintf(tmp, sizeof(tmp), "%s.stale.tmp", legacy);
		mkdir(at(tmp), 0700);
		ck("one key's mark fails",
		   positions_mark_stale("psx", "Old/Disc 1.cue", NULL) < 0);
		ck("dropping keeps the marked record and drops the other",
		   !positions_drop_unmarked("psx", "Old/Disc 1.cue", NULL) &&
		   exists(epos) && !exists(lpos));
		rmdir(at(tmp));

		/* marked before (a pick of an older place), and the mark
		 * cannot be written again */
		snprintf(tmp, sizeof(tmp), "%s.stale.tmp", exact);
		mkdir(at(tmp), 0700);
		ck("a marked record whose mark cannot be rewritten stays",
		   positions_mark_stale("psx", "Old/Disc 1.cue", NULL) < 0 &&
		   !positions_drop_unmarked("psx", "Old/Disc 1.cue", NULL) &&
		   exists(epos) && !positions_has("psx", "Old/Disc 1.cue"));
		rmdir(at(tmp));
	}

	/* a record that is there but cannot be read (a card error) is not
	 * "no record": it is marked older, and if the mark cannot be written
	 * it goes, both without reading it */
	mkey("snes", "mario.smc", key);
	{
		char name[KEY_LEN + 5], stale[KEY_LEN + 8], tmp[KEY_LEN + 12];
		char mark[KEY_LEN + 2];
		struct position_id id;

		snprintf(name, sizeof(name), "%s.pos", key);
		snprintf(stale, sizeof(stale), "%s.stale", key);
		snprintf(tmp, sizeof(tmp), "%s.stale.tmp", key);
		snprintf(mark, sizeof(mark), "%s\n", key);

		for (int with_id = 0; with_id < 2; with_id++) {
			const struct position_id *use = with_id ? &id : NULL;

			printf("-- %s the identity from the launch\n",
			       with_id ? "with" : "without");
			wipe();
			rec("snes", "mario.smc", 100);
			ck("the record is read at launch",
			   !positions_record_id("snes", "mario.smc", &id));
			strcpy(card_bad, name);
			ck("an unreadable record is marked",
			   !positions_mark_stale("snes", "mario.smc", use) &&
			   exists(stale));
			card_bad[0] = 0;
			ck("... so it is not resumed once the card answers",
			   !positions_has("snes", "mario.smc"));

			wipe();
			rec("snes", "mario.smc", 100);
			positions_record_id("snes", "mario.smc", &id);
			strcpy(card_bad, name);
			mkdir(at(tmp), 0700);	/* no mark either */
			ck("unreadable and no mark: that is a failure",
			   positions_mark_stale("snes", "mario.smc", use) < 0);
			ck("... and the record is dropped unread",
			   !positions_drop_unmarked("snes", "mario.smc", use) &&
			   !exists(name));
			card_bad[0] = 0;
			rmdir(at(tmp));
		}

		/* POWER's save during the game: its new boot marker says so
		 * without the record */
		wipe();
		rec("snes", "mario.smc", 100);
		positions_record_id("snes", "mario.smc", &id);
		boot(mark);
		strcpy(card_bad, name);
		ck("unreadable but named by a new boot marker: not marked",
		   !positions_mark_stale("snes", "mario.smc", &id) &&
		   !exists(stale));
		ck("... nor dropped",
		   !positions_drop_unmarked("snes", "mario.smc", &id) &&
		   exists(name) && exists("boot-resume"));
		card_bad[0] = 0;

		/* something else in the record's place */
		wipe();
		mkdir(at(name), 0700);
		ck("a folder by the record's name is marked, not 'no record'",
		   !positions_mark_stale("snes", "mario.smc", NULL) &&
		   exists(stale));
		rmdir(at(name));
	}

	/* the card cannot say whether there is a mark: a load takes it as
	 * marked, a drop as not */
	{
		char name[KEY_LEN + 5], stale[KEY_LEN + 8], tmp[KEY_LEN + 12];
		char mark[KEY_LEN + 2], f[256], e[256];

		mkey("snes", "mario.smc", key);
		snprintf(name, sizeof(name), "%s.pos", key);
		snprintf(stale, sizeof(stale), "%s.stale", key);
		snprintf(tmp, sizeof(tmp), "%s.stale.tmp", key);
		snprintf(mark, sizeof(mark), "%s\n", key);

		for (int there = 0; there < 2; there++) {
			printf("-- the mark cannot be looked at, %s\n",
			       there ? "and is there" : "and is not there");
			wipe();
			rec("snes", "mario.smc", 100);
			if (there)
				PUTS(stale, "1\n");
			boot(mark);
			strcpy(card_unstat, stale);
			ck("a plain start does not resume it",
			   !positions_has("snes", "mario.smc"));
			ck("nor does the boot resume",
			   positions_boot_take(f, sizeof(f), e, sizeof(e)) < 0);
			card_unstat[0] = 0;
		}

		wipe();
		rec("snes", "mario.smc", 100);
		mkdir(at(tmp), 0700);	/* the mark cannot be written */
		strcpy(card_unstat, stale);
		ck("a mark that cannot be written or seen: the record goes",
		   positions_mark_stale("snes", "mario.smc", NULL) < 0 &&
		   !positions_drop_unmarked("snes", "mario.smc", NULL) &&
		   !exists(name));
		card_unstat[0] = 0;
		rmdir(at(tmp));

		/* -- safe start */
		wipe();
		ck("a safe start: no record, nothing to mark",
		   !positions_unmarked("snes", "mario.smc"));
		rec("snes", "mario.smc", 100);
		ck("a safe start: an unmarked record is to mark",
		   positions_unmarked("snes", "mario.smc"));
		PUTS(stale, "1\n");
		ck("a safe start: a marked one is not",
		   !positions_unmarked("snes", "mario.smc"));
		strcpy(card_unstat, stale);
		ck("a safe start: a mark that cannot be seen is written again",
		   positions_unmarked("snes", "mario.smc"));
		card_unstat[0] = 0;
		drop_file(stale);
		strcpy(card_bad, name);
		ck("a safe start: a record that cannot be read is to mark",
		   positions_unmarked("snes", "mario.smc"));
		card_bad[0] = 0;
		/* -- end safe start */

		/* the record goes first: a drop that cannot remove it takes
		 * neither its mark nor its picture */
		{
			char pic[KEY_LEN + 6];

			snprintf(pic, sizeof(pic), "%s.x7th", key);
			wipe();
			rec("snes", "mario.smc", 100);
			PUTS(pic, "X7TH....");
			PUTS(stale, "1\n");
			strcpy(card_unstat, stale);
			strcpy(card_keep, name);
			ck("a record that cannot be removed: the drop says so",
			   positions_drop_unmarked("snes", "mario.smc", NULL) <
				   0);
			card_unstat[0] = card_keep[0] = 0;
			ck("... and its mark and picture stay",
			   exists(name) && exists(stale) && exists(pic) &&
			   !positions_has("snes", "mario.smc"));
			strcpy(card_unstat, stale);
			ck("a record that goes takes its mark and picture",
			   !positions_drop_unmarked("snes", "mario.smc",
						    NULL) &&
			   !exists(name) && !exists(stale) && !exists(pic));
			card_unstat[0] = 0;

			/* and so does a clear (Exit Game); the marker goes
			 * whatever happens */
			wipe();
			rec("snes", "mario.smc", 100);
			PUTS(pic, "X7TH....");
			PUTS(stale, "1\n");
			boot(mark);
			strcpy(card_keep, name);
			ck("a clear that cannot remove the record says so",
			   positions_clear("snes", "mario.smc") < 0);
			card_keep[0] = 0;
			ck("... its mark and picture stay, the marker goes",
			   exists(name) && exists(stale) && exists(pic) &&
			   !exists("boot-resume") &&
			   !positions_has("snes", "mario.smc"));
		}
	}

	golden_files();

	printf("%s: %d failed\n", fails ? "FAIL" : "ok", fails);
	return fails != 0;
}
