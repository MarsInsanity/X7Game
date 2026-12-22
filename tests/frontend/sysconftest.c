/* sysconftest - the system settings store on its own: reading, the typed
 * getters, writing byte for byte around the lines it does not change, the
 * refusals (a file that could not be read whole, a bad key or value, a
 * card that says no), and no temp file left behind.
 *
 * Built with -fsanitize=address,undefined against sysconf.c and the
 * shared writer it saves through (cfgwrite.c, both included); path_of() is
 * stubbed: every absolute path goes under $X7FE_ROOT. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sysconf.c"
#include "cfgwrite.c"

void path_of(char *dst, size_t n, const char *path)
{
	const char *r = getenv("X7FE_ROOT");

	snprintf(dst, n, "%s%s", r ? r : "", path);
}

/* the main loop's clock, given to sysconf_tick() in the burst checks (the
 * checks before them never tick: every change is written at once) */
static long long clk = 1000000;

static void at(long long t)
{
	clk = t;
	sysconf_tick(clk);
}

static int fails;

static void ck(const char *what, int cond)
{
	printf("%s: %s\n", cond ? "ok" : "FAIL", what);
	if (!cond)
		fails++;
}

static char cfg[600], dir[600], tmp[640];	/* dir + the temp name's 21 */

static void put(const char *data, size_t n)
{
	FILE *f = fopen(cfg, "wb");

	if (!f) {
		perror(cfg);
		exit(2);
	}
	fwrite(data, 1, n, f);
	fclose(f);
}

#define PUTS(s) put(s, strlen(s))

static char *slurp(size_t *n)
{
	static char buf[1 << 21];
	FILE *f = fopen(cfg, "rb");

	if (!f) {
		*n = 0;
		return NULL;
	}
	*n = fread(buf, 1, sizeof(buf) - 1, f);
	buf[*n] = 0;
	fclose(f);
	return buf;
}

static int is(const char *want)
{
	size_t n;
	char *got = slurp(&n);

	return got && n == strlen(want) && !memcmp(got, want, n);
}

static void clean(void)
{
	unlink(cfg);
	unlink(tmp);
	rmdir(tmp);
	rmdir(cfg);
}

int main(void)
{
	char *big;
	struct stat st;
	DIR *d;
	struct dirent *e;
	int stray;

	path_of(cfg, sizeof(cfg), "/share/system/x7-settings.cfg");
	path_of(dir, sizeof(dir), "/share/system");
	snprintf(tmp, sizeof(tmp), "%s/.x7-settings.cfg.tmp", dir);
	clean();

	/* no file: an empty store you can write */
	sysconf_init();
	ck("no file: loaded", sysconf_loaded());
	ck("no file: the default name", !strcmp(sysconf_device_name(),
						SC_DEVICE_DEFAULT));
	ck("no file: dev_options off by default",
	   sysconf_get_bool(SC_DEV_OPTIONS, 0) == 0);
	ck("no file: int default", sysconf_get_int("x", 7) == 7);
	ck("set creates the file", sysconf_set("device_name", "Pocket") == 0);
	ck("file is key=value", is("device_name=Pocket\n"));
	ck("get returns it", !strcmp(sysconf_get("device_name", "?"), "Pocket"));
	ck("device name is the set one",
	   !strcmp(sysconf_device_name(), "Pocket"));
	ck("a second key is appended",
	   sysconf_set_int("dev_options", 1) == 0);
	ck("both lines in the file",
	   is("device_name=Pocket\ndev_options=1\n"));
	ck("bool and int read it", sysconf_get_bool("dev_options", 0) == 1 &&
				    sysconf_get_int("dev_options", 0) == 1);
	ck("no temp file left", stat(tmp, &st) != 0);

	/* a user's file: comments, blank lines, CRLF, unknown keys, a
	 * duplicate, spaces round the equals sign, a line that is not a
	 * setting, a last line without a line ending */
	{
		static const char user[] =
			"# my settings\r\n"
			"\r\n"
			"foo=bar\r\n"
			"  device_name = Old Name  \n"
			"future_key=1;2;3\n"
			"not a setting at all\n"
			"device_name=Dup\n"
			"last=1";

		put(user, sizeof(user) - 1);
	}
	sysconf_init();
	ck("user file: loaded", sysconf_loaded());
	ck("the last duplicate wins", !strcmp(sysconf_get("device_name", "?"),
					      "Dup"));
	ck("a CRLF line's value has no CR",
	   !strcmp(sysconf_get("foo", "?"), "bar"));
	ck("unknown keys are readable",
	   !strcmp(sysconf_get("future_key", "?"), "1;2;3"));
	ck("a comment is not a key", !sysconf_get("# my settings", NULL));
	ck("set a CRLF line keeps its CRLF", sysconf_set("foo", "baz") == 0);
	ck("everything else is byte for byte",
	   is("# my settings\r\n"
	      "\r\n"
	      "foo=baz\r\n"
	      "  device_name = Old Name  \n"
	      "future_key=1;2;3\n"
	      "not a setting at all\n"
	      "device_name=Dup\n"
	      "last=1"));
	ck("set the last duplicate (the one that counts)",
	   sysconf_set("device_name", "New") == 0);
	ck("only the last duplicate changed",
	   is("# my settings\r\n"
	      "\r\n"
	      "foo=baz\r\n"
	      "  device_name = Old Name  \n"
	      "future_key=1;2;3\n"
	      "not a setting at all\n"
	      "device_name=New\n"
	      "last=1"));
	ck("a line with no ending gets one when a line follows it",
	   sysconf_set("zz", "9") == 0 &&
	   is("# my settings\r\n"
	      "\r\n"
	      "foo=baz\r\n"
	      "  device_name = Old Name  \n"
	      "future_key=1;2;3\n"
	      "not a setting at all\n"
	      "device_name=New\n"
	      "last=1\n"
	      "zz=9\n"));
	ck("remove a key", sysconf_set("zz", NULL) == 0 &&
			   !sysconf_get("zz", NULL));
	/* the last line had no ending and still has none in memory: the file
	 * is back to what the user had, byte for byte */
	ck("removing it leaves the rest as the user had it",
	   is("# my settings\r\n"
	      "\r\n"
	      "foo=baz\r\n"
	      "  device_name = Old Name  \n"
	      "future_key=1;2;3\n"
	      "not a setting at all\n"
	      "device_name=New\n"
	      "last=1"));
	ck("removing what is not there is fine",
	   sysconf_set("nothere", NULL) == 0);

	/* removing a key takes EVERY line with it, not only the one that
	 * counts; an older duplicate must not come back as the value */
	PUTS("  device_name = Old Name  \nx=1\ndevice_name=New\n");
	sysconf_init();
	ck("duplicates: the last one counts",
	   !strcmp(sysconf_get("device_name", "?"), "New"));
	ck("duplicates: remove takes them all",
	   sysconf_set("device_name", NULL) == 0);
	ck("duplicates: neither is left in memory",
	   !sysconf_get("device_name", NULL) &&
	   !strcmp(sysconf_device_name(), SC_DEVICE_DEFAULT));
	ck("duplicates: neither is left in the file", is("x=1\n"));
	sysconf_init();
	ck("duplicates: nor after reading the file again",
	   !sysconf_get("device_name", NULL));
	/* a card that says no: all of them are back, the last one counts */
	PUTS("  device_name = Old Name  \nx=1\ndevice_name=New\n");
	sysconf_init();
	mkdir(tmp, 0755);
	ck("duplicates: a failed remove reports -1",
	   sysconf_set("device_name", NULL) == -1);
	ck("duplicates: a failed remove leaves the value as it was",
	   !strcmp(sysconf_get("device_name", "?"), "New"));
	ck("duplicates: and the file",
	   is("  device_name = Old Name  \nx=1\ndevice_name=New\n"));
	rmdir(tmp);
	ck("duplicates: then the remove works, both gone",
	   sysconf_set("device_name", NULL) == 0 && is("x=1\n") &&
	   !sysconf_get("device_name", NULL));

	/* the blanks round a value are not kept */
	PUTS("keep=1\n");
	sysconf_init();
	ck("a value with blanks round it is set trimmed",
	   sysconf_set("k", "  v w \t") == 0 && is("keep=1\nk=v w\n") &&
	   !strcmp(sysconf_get("k", "?"), "v w"));
	ck("a value of blanks only is an empty value",
	   sysconf_set("k", " \t ") == 0 && is("keep=1\nk=\n") &&
	   !strcmp(sysconf_get("k", "?"), ""));

	/* a new key in a file whose lines are CRLF takes that file's
	 * ending, not a bare LF in the middle */
	PUTS("first=1\r\nsecond=2\r\n");
	sysconf_init();
	ck("a new key in a CRLF file keeps CRLF",
	   sysconf_set("third", "3") == 0 &&
	   is("first=1\r\nsecond=2\r\nthird=3\r\n"));
	PUTS("first=1\nsecond=2\n");
	sysconf_init();
	ck("a new key in an LF file keeps LF",
	   sysconf_set("third", "3") == 0 &&
	   is("first=1\nsecond=2\nthird=3\n"));

	/* the reset: every key=value line goes, what is not a setting stays */
	PUTS("# c\r\na=1\n\nnot a setting\n  b = 2\r\nc=3");
	sysconf_init();
	ck("clear: removes every setting line",
	   sysconf_clear() == 0 && is("# c\r\n\nnot a setting\n"));
	ck("clear: the values are gone from memory",
	   !sysconf_get("a", NULL) && !sysconf_get("b", NULL) &&
	   !sysconf_get("c", NULL));
	ck("clear: with no setting left it writes nothing and succeeds",
	   sysconf_clear() == 0 && is("# c\r\n\nnot a setting\n"));
	ck("clear: a setting can be set again after it",
	   sysconf_set("a", "9") == 0 &&
	   is("# c\r\n\nnot a setting\na=9\n"));
	PUTS("a=1\nb=2\n");
	sysconf_init();
	mkdir(tmp, 0755);
	ck("clear: a card that says no: -1, every setting is back",
	   sysconf_clear() == -1 && sysconf_get_int("a", 0) == 1 &&
	   sysconf_get_int("b", 0) == 2 && is("a=1\nb=2\n"));
	rmdir(tmp);
	ck("clear: then it works", sysconf_clear() == 0 && is(""));
	put("a=1\0b=2\n", 8);
	sysconf_init();
	ck("clear: refused for a file that could not be read whole",
	   sysconf_clear() == -1);

	/* the typed getters */
	PUTS("a=12\nb= -3 \nc=x1\nd=Yes\ne=off\nf=maybe\ng=\nh=2147483648\n");
	sysconf_init();
	ck("int 12", sysconf_get_int("a", 0) == 12);
	ck("int -3, spaces trimmed", sysconf_get_int("b", 0) == -3);
	ck("int junk: default", sysconf_get_int("c", 5) == 5);
	ck("int empty: default", sysconf_get_int("g", 6) == 6);
	ck("int too big: default", sysconf_get_int("h", 8) == 8);
	ck("bool yes", sysconf_get_bool("d", 0) == 1);
	ck("bool off", sysconf_get_bool("e", 1) == 0);
	ck("bool junk: default", sysconf_get_bool("f", 1) == 1);
	ck("bool missing: default", sysconf_get_bool("zz", 1) == 1);
	ck("an empty device name is the default name too",
	   (PUTS("device_name=\n"), sysconf_init(),
	    !strcmp(sysconf_device_name(), SC_DEVICE_DEFAULT)));

	/* bad keys and values never get written */
	PUTS("keep=1\n");
	sysconf_init();
	ck("a key with a space is refused", sysconf_set("a b", "1") == -1);
	ck("an empty key is refused", sysconf_set("", "1") == -1);
	ck("a key with = is refused", sysconf_set("a=b", "1") == -1);
	ck("a value with a line break is refused",
	   sysconf_set("k", "a\nb=2") == -1);
	ck("a value with CR is refused", sysconf_set("k", "a\rb") == -1);
	ck("the file is as it was", is("keep=1\n"));

	/* a file that could not be read whole is never written */
	put("keep=1\0hidden=2\n", 16);
	sysconf_init();
	ck("a NUL byte: not loaded", !sysconf_loaded());
	ck("a NUL byte: set refuses", sysconf_set("x", "1") == -1);
	ck("a NUL byte: remove refuses", sysconf_set("keep", NULL) == -1);
	{
		size_t n;
		char *got = slurp(&n);

		ck("a NUL byte: the file is untouched",
		   got && n == 16 && !memcmp(got, "keep=1\0hidden=2\n", 16));
	}
	big = malloc((1 << 20) + 100);
	memset(big, 'x', (1 << 20) + 99);
	big[(1 << 20) + 99] = '\n';
	put(big, (1 << 20) + 100);
	free(big);
	sysconf_init();
	ck("over 1 MiB: not loaded", !sysconf_loaded());
	ck("over 1 MiB: set refuses", sysconf_set("x", "1") == -1);
	{
		size_t n;

		slurp(&n);
		ck("over 1 MiB: the file is untouched", n == (1 << 20) + 100);
	}
	{
		char *many = malloc(8 * 5000 + 1);
		int i;

		many[0] = 0;
		for (i = 0; i < 5000; i++)
			sprintf(many + strlen(many), "k%d=1\n", i);
		put(many, strlen(many));
		free(many);
	}
	sysconf_init();
	ck("too many lines: not loaded", !sysconf_loaded());
	ck("too many lines: set refuses", sysconf_set("x", "1") == -1);
	unlink(cfg);
	mkdir(cfg, 0755);	/* a directory where the file should be */
	sysconf_init();
	ck("a directory instead of the file: not loaded", !sysconf_loaded());
	ck("a directory instead of the file: set refuses",
	   sysconf_set("x", "1") == -1);
	rmdir(cfg);

	/* the card says no: the temp file cannot be made; the value in
	 * memory is the old one again, the file untouched */
	PUTS("a=1\nb=2\n");
	sysconf_init();
	mkdir(tmp, 0755);
	ck("a failed write reports -1", sysconf_set("a", "9") == -1);
	ck("a failed write: the value is the old one again",
	   sysconf_get_int("a", 0) == 1);
	ck("a failed write: the file is untouched", is("a=1\nb=2\n"));
	ck("a failed append reports -1", sysconf_set("c", "3") == -1);
	ck("a failed append: still not there", !sysconf_get("c", NULL));
	ck("a failed remove reports -1", sysconf_set("a", NULL) == -1);
	ck("a failed remove: still there", sysconf_get_int("a", 0) == 1);
	rmdir(tmp);
	ck("then it works again", sysconf_set("a", "9") == 0 &&
				   is("a=9\nb=2\n"));

	/* a rename that cannot replace the file: the temp file is made and
	 * written, then the file it should replace turns out to be a
	 * directory. The temp file goes, the directory stays, and the value
	 * in memory is the old one again */
	PUTS("a=1\nb=2\n");
	sysconf_init();
	unlink(cfg);
	mkdir(cfg, 0755);
	ck("a failed rename reports -1", sysconf_set("a", "9") == -1);
	ck("a failed rename: the value is the old one again",
	   sysconf_get_int("a", 0) == 1);
	ck("a failed rename leaves no temp file", stat(tmp, &st) != 0);
	rmdir(cfg);
	ck("after the failed rename, the write works",
	   sysconf_set("a", "9") == 0 && is("a=9\nb=2\n"));

	/* a burst of changes (a held D-pad going round a choice): the first
	 * is written at once, the rest once they stop for SC_SETTLE_MS */
	PUTS("a=1\n");
	sysconf_init();
	at(clk + 10000);
	ck("burst: the first change is written at once",
	   sysconf_set("a", "2") == 0 && is("a=2\n"));
	at(clk + 90);
	ck("burst: the next one 90 ms later waits",
	   sysconf_set("a", "3") == 0 && is("a=2\n") &&
	   sysconf_get_int("a", 0) == 3);
	at(clk + 90);
	ck("burst: and the one after", sysconf_set("a", "4") == 0 &&
	   is("a=2\n") && sysconf_get_int("a", 0) == 4);
	at(clk + SC_SETTLE_MS - 1);
	ck("burst: not written before the changes have stopped long enough",
	   is("a=2\n"));
	at(clk + 1);
	ck("burst: then the last value is written", is("a=4\n"));
	at(clk + 10000);
	sysconf_set("a", "5");
	at(clk + 10);
	sysconf_set("b", "1");
	ck("burst: a new line waits too", is("a=5\n"));
	ck("burst: flush writes what waits", sysconf_flush() == 0 &&
	   is("a=5\nb=1\n"));
	at(clk + 10000);
	sysconf_set("a", "6");
	at(clk + 10);
	sysconf_set("b", NULL);
	ck("burst: a removal waits", is("a=6\nb=1\n") && !sysconf_get("b", NULL));
	sysconf_init();
	ck("burst: reading the file again writes what waited first",
	   is("a=6\n") && !sysconf_get("b", NULL));
	at(clk + 10000);
	sysconf_set("a", "7");
	at(clk + 10);
	sysconf_set("c", "3");
	ck("burst: the reset writes at once, what waited included",
	   sysconf_clear() == 0 && is(""));

	/* only the settings file and nothing hidden is in the directory */
	stray = 0;
	d = opendir(dir);
	while (d && (e = readdir(d)))
		if (e->d_name[0] == '.' && strcmp(e->d_name, ".") &&
		    strcmp(e->d_name, ".."))
			stray++;
	if (d)
		closedir(d);
	ck("no hidden temp file left in the directory", stray == 0);

	/* X7DATA away: the folder is not there. Nothing is written; a
	 * change is kept and put over the real file when it is back */
	{
		char gone[620];

		PUTS("a=1\nkeep=yes\ndrop=1\n");
		snprintf(gone, sizeof(gone), "%s.away", dir);
		ck("the folder away", !rename(dir, gone));
		sysconf_init();
		ck("away: not loaded", !sysconf_loaded());
		ck("away: a change is taken", sysconf_set("a", "2") == 0 &&
		   sysconf_get_int("a", 0) == 2);
		ck("away: the latest one counts",
		   sysconf_set("a", "3") == 0 &&
		   sysconf_set("new", "n") == 0 &&
		   sysconf_set("drop", NULL) == 0);
		ck("away: a bad value is still refused",
		   sysconf_set("a", "x\ny") == -1);
		ck("away: the reset is refused", sysconf_clear() == -1);
		sysconf_init();
		ck("away, read again: the changes are still seen",
		   sysconf_get_int("a", 0) == 3 &&
		   !strcmp(sysconf_get("new", "?"), "n"));
		ck("away: nothing was made", stat(dir, &st) != 0);
		ck("the folder back", !rename(gone, dir));
		sysconf_init();
		ck("back: the old keys, with the changes over them",
		   sysconf_loaded() && is("a=3\nkeep=yes\nnew=n\n"));
		PUTS("a=9\n");
		sysconf_init();
		ck("back: the changes are made once", is("a=9\n"));
	}

	clean();
	printf("== sysconftest: %s ==\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
}
