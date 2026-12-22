/* settingstest - the per-game settings store on its own: reading, the
 * fallback from a game's own line to its system's "*", writing byte for
 * byte around the lines it does not change (CRLF, comments, unknown
 * lines, duplicate keys, a last line with no ending), removing, the
 * hold/release batch, and every failure the card can give: a temp file
 * that cannot be made, a rename that cannot replace the file, and the
 * rollback each one must leave behind.
 *
 * Built with -fsanitize=address,undefined against settings.c and the
 * shared writer it saves through (cfgwrite.c, both included); path_of()
 * is stubbed: every absolute path goes under $X7FE_ROOT. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "settings.c"
#include "cfgwrite.c"

void path_of(char *dst, size_t n, const char *path)
{
	const char *r = getenv("X7FE_ROOT");

	snprintf(dst, n, "%s%s", r ? r : "", path);
}

static int fails;

static void ck(const char *what, int cond)
{
	printf("%s: %s\n", cond ? "ok" : "FAIL", what);
	if (!cond)
		fails++;
}

static char cfg[600], dir[600], tmp[640];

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

/* the file holds this text somewhere */
static int has(const char *needle)
{
	size_t n;
	char *got = slurp(&n);

	return got && strstr(got, needle) != NULL;
}

/* the setting is this value, or there is none */
static int val_is(const char *sys, const char *entry, const char *key,
		  const char *want)
{
	const char *v = settings_get(sys, entry, key);

	return v && !strcmp(v, want);
}

static int val_none(const char *sys, const char *entry, const char *key)
{
	return settings_get(sys, entry, key) == NULL;
}

static int own_is(const char *sys, const char *entry, const char *key,
		  const char *want)
{
	const char *v = settings_get_own(sys, entry, key);

	return v && !strcmp(v, want);
}

static void clean(void)
{
	unlink(cfg);
	rmdir(tmp);
	rmdir(cfg);
}

int main(void)
{
	DIR *d;
	struct dirent *e;
	struct stat st;
	int stray;

	path_of(cfg, sizeof(cfg), "/share/system/frontend-games.cfg");
	path_of(dir, sizeof(dir), "/share/system");
	snprintf(tmp, sizeof(tmp), "%s/.frontend-games.cfg.tmp", dir);
	clean();

	/* no file: an empty store you can write */
	settings_init();
	ck("no file: a setting can be made",
	   settings_set("snes", "*", "emulator", "snes9x") == 0);
	ck("no file: the file has its line",
	   is("snes\t*\temulator\tsnes9x"));
	ck("no file: it reads back", val_is("snes", "*", "emulator", "snes9x"));
	ck("no file: and as the game's own line",
	   own_is("snes", "*", "emulator", "snes9x"));
	ck("no temp file left", stat(tmp, &st) != 0);

	/* a user's file: a comment, a blank line, CRLF, a duplicate, a line
	 * with five fields, a line that is no setting, and a last line with
	 * no ending */
	{
		static const char user[] =
			"# frontend choices\r\n"
			"\r\n"
			"psx\t*\temulator\tpcsx4all\r\n"
			"psx\tgame.cue\temulator\tpcsx4all\n"
			"psx\tgame.cue\temulator\trearmed\n"
			"snes\t*\temulator\told\n"
			"future\tkey\twith\tfive\tfields\n"
			"no tabs at all\n"
			"last\tline\tcolor\tred";

		put(user, sizeof(user) - 1);
	}
	settings_init();
	ck("user file: the last duplicate counts",
	   val_is("psx", "game.cue", "emulator", "rearmed"));
	ck("user file: the system default reads",
	   val_is("snes", "*", "emulator", "old"));
	ck("user file: a game with no line of its own falls back to '*'",
	   val_is("psx", "other.cue", "emulator", "pcsx4all"));
	ck("user file: the game's own line is told from the default",
	   !settings_get_own("psx", "other.cue", "emulator") &&
	   own_is("psx", "game.cue", "emulator", "rearmed"));
	ck("user file: another system is not there",
	   val_none("nes", "*", "emulator"));

	ck("a line with no ending, rewritten, keeps its ending",
	   settings_set("snes", "*", "emulator", "new") == 0);
	ck("only that line changed, the rest byte for byte",
	   is("# frontend choices\r\n"
	      "\r\n"
	      "psx\t*\temulator\tpcsx4all\r\n"
	      "psx\tgame.cue\temulator\tpcsx4all\n"
	      "psx\tgame.cue\temulator\trearmed\n"
	      "snes\t*\temulator\tnew\n"
	      "future\tkey\twith\tfive\tfields\n"
	      "no tabs at all\n"
	      "last\tline\tcolor\tred"));
	ck("a CRLF line keeps its CRLF",
	   settings_set("psx", "*", "emulator", "pcsx4all") == 0 &&
	   is("# frontend choices\r\n"
	      "\r\n"
	      "psx\t*\temulator\tpcsx4all\r\n"
	      "psx\tgame.cue\temulator\tpcsx4all\n"
	      "psx\tgame.cue\temulator\trearmed\n"
	      "snes\t*\temulator\tnew\n"
	      "future\tkey\twith\tfive\tfields\n"
	      "no tabs at all\n"
	      "last\tline\tcolor\tred"));
	ck("the last duplicate only is the one rewritten",
	   settings_set("psx", "game.cue", "emulator", "rear2") == 0 &&
	   is("# frontend choices\r\n"
	      "\r\n"
	      "psx\t*\temulator\tpcsx4all\r\n"
	      "psx\tgame.cue\temulator\tpcsx4all\n"
	      "psx\tgame.cue\temulator\trear2\n"
	      "snes\t*\temulator\tnew\n"
	      "future\tkey\twith\tfive\tfields\n"
	      "no tabs at all\n"
	      "last\tline\tcolor\tred"));

	/* a line added after a last line with no ending gives it one; the
	 * removal takes it away again, back to the user's bytes */
	ck("a line added after it gives it an ending",
	   settings_set("x", "*", "color", "red") == 0 &&
	   is("# frontend choices\r\n"
	      "\r\n"
	      "psx\t*\temulator\tpcsx4all\r\n"
	      "psx\tgame.cue\temulator\tpcsx4all\n"
	      "psx\tgame.cue\temulator\trear2\n"
	      "snes\t*\temulator\tnew\n"
	      "future\tkey\twith\tfive\tfields\n"
	      "no tabs at all\n"
	      "last\tline\tcolor\tred\n"
	      "x\t*\tcolor\tred"));
	ck("removing it leaves the file as the user had it",
	   settings_set("x", "*", "color", NULL) == 0 &&
	   is("# frontend choices\r\n"
	      "\r\n"
	      "psx\t*\temulator\tpcsx4all\r\n"
	      "psx\tgame.cue\temulator\tpcsx4all\n"
	      "psx\tgame.cue\temulator\trear2\n"
	      "snes\t*\temulator\tnew\n"
	      "future\tkey\twith\tfive\tfields\n"
	      "no tabs at all\n"
	      "last\tline\tcolor\tred"));
	ck("and it is out of memory too", val_none("x", "*", "color"));
	ck("removing what is not there is fine",
	   settings_set("nope", "*", "color", NULL) == 0);

	/* a game's lines all go: the rest, the system's "*" included, stays */
	ck("drop_entry takes every line of the game",
	   settings_drop_entry("psx", "game.cue") == 0 &&
	   is("# frontend choices\r\n"
	      "\r\n"
	      "psx\t*\temulator\tpcsx4all\r\n"
	      "snes\t*\temulator\tnew\n"
	      "future\tkey\twith\tfive\tfields\n"
	      "no tabs at all\n"
	      "last\tline\tcolor\tred") &&
	   !settings_get_own("psx", "game.cue", "emulator") &&
	   /* the system default is what a game reads then */
	   val_is("psx", "game.cue", "emulator", "pcsx4all"));

	/* the reset: the keys this build knows go, every other line stays */
	ck("a color line, then the reset",
	   settings_set("snes", "*", "color", "blue") == 0 &&
	   settings_reset_all() == 0);
	ck("reset: no known key is left",
	   val_none("snes", "*", "emulator") &&
	   val_none("psx", "*", "emulator") &&
	   val_none("snes", "*", "color") && is(
	      "# frontend choices\r\n"
	      "\r\n"
	      "future\tkey\twith\tfive\tfields\n"
	      "no tabs at all\n"));
	ck("reset again with nothing to do writes nothing and succeeds",
	   settings_reset_all() == 0);

	/* one key everywhere, for every game and system */
	settings_set("snes", "*", "color", "red");
	ck("a game's own color line, then drop_key",
	   settings_set("snes", "mario", "color", "green") == 0 &&
	   settings_drop_key("color") == 0 &&
	   val_none("snes", "*", "color") &&
	   val_none("snes", "mario", "color"));

	/* the hold: changes stay in memory, one write at the release */
	settings_set("snes", "mario", "emulator", "snes9x2005");
	settings_hold();
	ck("a held change is made", settings_set("snes", "mario", "emulator",
						 "snes9x") == 0);
	ck("a held change is not written yet",
	   is("# frontend choices\r\n"
	      "\r\n"
	      "future\tkey\twith\tfive\tfields\n"
	      "no tabs at all\n"
	      "snes\tmario\temulator\tsnes9x2005"));
	ck("but it reads", val_is("snes", "mario", "emulator", "snes9x"));
	ck("the release writes it",
	   settings_release() == 0 &&
	   is("# frontend choices\r\n"
	      "\r\n"
	      "future\tkey\twith\tfive\tfields\n"
	      "no tabs at all\n"
	      "snes\tmario\temulator\tsnes9x"));
	ck("the release with nothing held writes nothing",
	   settings_release() == 0);

	/* a card that says no: the temp file cannot be made */
	PUTS("snes\t*\temulator\told\n");
	settings_init();
	mkdir(tmp, 0755);
	ck("a failed write reports -1",
	   settings_set("snes", "*", "emulator", "new") == -1);
	ck("a failed write: the old value is the one in memory",
	   val_is("snes", "*", "emulator", "old"));
	ck("a failed write: the file is untouched",
	   is("snes\t*\temulator\told\n"));
	ck("a failed append reports -1",
	   settings_set("snes", "mario", "emulator", "snes9x") == -1);
	ck("a failed append: the new line is not there",
	   !settings_get_own("snes", "mario", "emulator"));
	ck("a failed remove reports -1",
	   settings_set("snes", "*", "emulator", NULL) == -1);
	ck("a failed remove: the line is still there",
	   val_is("snes", "*", "emulator", "old"));
	ck("a failed drop_entry reports -1",
	   settings_drop_entry("snes", "*") == -1 &&
	   val_is("snes", "*", "emulator", "old"));
	ck("a failed drop_key reports -1",
	   settings_drop_key("emulator") == -1 &&
	   val_is("snes", "*", "emulator", "old"));
	ck("a failed reset reports -1 and keeps the lines",
	   settings_reset_all() == -1 &&
	   val_is("snes", "*", "emulator", "old"));
	ck("a held change refused at the release reports -1, and the file "
	   "is the truth",
	   (settings_hold(),
	    settings_set("snes", "*", "emulator", "held") == 0,
	    settings_release() == -1) &&
	   val_is("snes", "*", "emulator", "old"));
	rmdir(tmp);
	ck("then it works again", settings_set("snes", "*", "emulator",
					       "new") == 0 &&
	   is("snes\t*\temulator\tnew\n"));

	/* a rename that cannot replace the file: the temp file goes, the
	 * value in memory is the old one */
	PUTS("a\t*\temulator\t1\n");
	settings_init();
	unlink(cfg);
	mkdir(cfg, 0755);
	ck("a failed rename reports -1",
	   settings_set("a", "*", "emulator", "2") == -1);
	ck("a failed rename: the old value stays",
	   val_is("a", "*", "emulator", "1"));
	ck("a failed rename leaves no temp file", stat(tmp, &st) != 0);
	rmdir(cfg);
	ck("after it, the write works", settings_set("a", "*", "emulator",
						     "2") == 0 &&
	   is("a\t*\temulator\t2\n"));

	/* a file that could not be read whole is never written */
	put("a\t*\temulator\t1\0hidden\n", 22);
	settings_init();
	ck("a NUL byte: set refuses",
	   settings_set("x", "*", "color", "red") == -1);
	ck("a NUL byte: reset refuses", settings_reset_all() == -1);
	ck("a NUL byte: drop refuses", settings_drop_entry("a", "*") == -1);
	{
		size_t n;
		char *got = slurp(&n);

		ck("a NUL byte: the file is untouched",
		   got && n == 22 && !memcmp(got, "a\t*\temulator\t1\0hidden\n",
					     22));
	}
	{
		char *many = malloc(16 * 4200 + 1);
		int i;

		many[0] = 0;
		for (i = 0; i < 4200; i++)
			sprintf(many + strlen(many), "s\t*\tk\t%d\n", i);
		put(many, strlen(many));
		free(many);
	}
	settings_init();
	ck("more lines than are kept: set refuses",
	   settings_set("x", "*", "color", "red") == -1);
	ck("more lines than are kept: the file is untouched",
	   has("s\t*\tk\t4199\n"));

	/* only this file and nothing hidden is in the directory */
	stray = 0;
	d = opendir(dir);
	while (d && (e = readdir(d)))
		if (e->d_name[0] == '.' && strcmp(e->d_name, ".") &&
		    strcmp(e->d_name, ".."))
			stray++;
	if (d)
		closedir(d);
	ck("no hidden temp file left in the directory", stray == 0);

	/* X7DATA away: not even the folder is there, so no file is not an
	 * empty one */
	clean();
	{
		char gone[640];

		snprintf(gone, sizeof(gone), "%s.away", dir);
		ck("the folder away", !rename(dir, gone));
		settings_init();
		ck("away: set refuses",
		   settings_set("x", "*", "color", "red") == -1);
		ck("away: reset refuses", settings_reset_all() == -1);
		ck("the folder back", !rename(gone, dir));
		settings_init();
		ck("back with no file: set writes",
		   settings_set("x", "*", "color", "red") == 0);
	}

	clean();
	printf("== settingstest: %s ==\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
}
