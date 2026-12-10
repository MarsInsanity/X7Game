/*
 * Host tests for storscan.c: a fake X7DATA under $X7TEST_TMP (or /tmp)
 * with every category, a multi-disc folder, a .m3u, .cue + .bin, saves
 * and states for both emulators, symlinks, a FIFO and a deep tree.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "storscan.h"

static char root[512];
static int failures;
static const char *tmp_base(void);	/* defined above main */

static void fail(const char *what)
{
	fprintf(stderr, "FAIL: %s\n", what);
	failures++;
}

static void ok(const char *what)
{
	printf("ok: %s\n", what);
}

static void scopy(char *dst, size_t n, const char *src)
{
	size_t l = strlen(src);

	if (l >= n)
		l = n - 1;
	memcpy(dst, src, l);
	dst[l] = 0;
}

static void mkdirs(const char *path)
{
	char buf[600];
	char *p;

	scopy(buf, sizeof(buf), path);
	for (p = buf + 1; *p; p++) {
		if (*p == '/') {
			*p = 0;
			mkdir(buf, 0755);
			*p = '/';
		}
	}
	mkdir(buf, 0755);
}

static void mkdir_parent(const char *path)
{
	char buf[600];
	char *p;

	scopy(buf, sizeof(buf), path);
	p = strrchr(buf, '/');
	if (!p)
		return;
	*p = 0;
	mkdirs(buf);
}

static void put(const char *rel, const char *data, size_t len, time_t when)
{
	char path[700];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", root, rel);
	mkdir_parent(path);
	f = fopen(path, "wb");
	if (!f) {
		perror(path);
		exit(2);
	}
	if (len && fwrite(data, 1, len, f) != len) {
		perror(path);
		exit(2);
	}
	fclose(f);
	if (when) {
		struct timespec ts[2] = { { when, 0 }, { when, 0 } };

		utimensat(AT_FDCWD, path, ts, 0);
	}
}

static void file(const char *rel, size_t len, time_t when)
{
	char *buf = calloc(1, len ? len : 1);

	if (!buf)
		exit(2);
	memset(buf, 'x', len);
	put(rel, buf, len, when);
	free(buf);
}

/* a sheet of a fixed size: its lines, then newlines to pad it */
static void sheet(const char *rel, const char *s, size_t len)
{
	char *buf = calloc(1, len);
	size_t l = strlen(s);

	if (!buf)
		exit(2);
	memcpy(buf, s, l < len ? l : len);
	if (l < len)
		memset(buf + l, '\n', len - l);
	put(rel, buf, len, 0);
	free(buf);
}

static void make_tree(void)
{
	char cmd[700];
	char link[700];

	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
	if (system(cmd))
		exit(2);
	mkdirs(root);

	/* Games: plain files, a multi-disc folder, a .m3u, .cue + .bin */
	file("roms/nes/Game A.nes", 1000, 0);
	file("roms/nes/Game B.nes", 2000, 0);
	file("roms/snes/Multi Disc/game.m3u", 50, 0);
	sheet("roms/snes/Multi Disc/game.m3u",
	      "Disc1.cue\nDisc2.cue\n", 50);
	file("roms/snes/Multi Disc/Disc1.cue", 100, 0);
	sheet("roms/snes/Multi Disc/Disc1.cue",
	      "FILE \"Disc1.bin\" BINARY\n  TRACK 01 MODE1/2352\n", 100);
	file("roms/snes/Multi Disc/Disc1.bin", 5000, 0);
	file("roms/snes/Multi Disc/Disc2.cue", 100, 0);
	sheet("roms/snes/Multi Disc/Disc2.cue",
	      "FILE \"Disc2.bin\" BINARY\n  TRACK 01 MODE1/2352\n", 100);
	file("roms/snes/Multi Disc/Disc2.bin", 6000, 0);
	file("roms/psx/Game.cue", 120, 0);
	sheet("roms/psx/Game.cue", "FILE \"Game.bin\" BINARY\n", 120);
	file("roms/psx/Game.bin", 4000, 0);
	file("roms/psx/Game2.cue", 130, 0);
	sheet("roms/psx/Game2.cue", "FILE \"Game2.bin\" BINARY\n", 130);
	file("roms/psx/Game2.bin", 3000, 0);
	/* part of Games, never a game row */
	file("roms/nes/gamelist.xml", 33, 0);
	file("roms/nes/stray.srm", 12, 0);
	file("roms/nes/media/x7/Game A.x7l", 77, 0);

	/* Saves: RetroArch per content directory, PCSX4All states and cards */
	file("saves/nes/Game A.srm", 100, 0);
	file("saves/nes/Game B.state", 200, 10);
	file("saves/nes/Game B.state1", 300, 20);
	file("saves/nes/Game B.state2", 400, 30);
	file("saves/nes/Game B.state1.png", 50, 15);
	file("saves/Multi Disc/game.srm", 150, 0);
	file("saves/Multi Disc/game.state", 500, 25);
	file("saves/psx/Game.srm", 120, 0);
	file("saves/psx/states/Game.1.sav", 600, 20);
	file("saves/psx/states/Game.2.sav", 700, 30);
	file("saves/psx/memcards/mcd001.mcr", 8192, 0);
	file("saves/psx/memcards/Game.1.mcr", 2048, 0);

	/* Photos, newest first */
	file("screenshots/old.png", 100, 1000);
	file("screenshots/new.png", 200, 2000);
	file("photos/pic.jpg", 300, 1500);

	/* Media */
	file("music/song.mp3", 400, 0);
	file("videos/movie.mp4", 500, 0);
	file("books/book.epub", 600, 0);

	/* BIOS and our own data */
	file("bios/bios.bin", 700, 0);
	file("system/retroarch/cache/c.bin", 1000, 0);
	file("system/retroarch/thumbnails/t.png", 500, 0);
	file("system/retroarch/logs/r.log", 300, 0);
	file("system/logs/last-game.log", 100, 0);
	file("system/x7-settings.cfg", 50, 0);
	file("system/retroarch/retroarch.cfg", 200, 0);

	/* Other: root file, unknown folder, a deep tree */
	file("other.bin", 800, 0);
	file("overlays/o.bin", 900, 0);
	file("deep/a/b/c/d/e/file.dat", 42, 0);

	/* things the scanner must not follow or count */
	snprintf(link, sizeof(link), "%s/roms/nes/link.nes", root);
	if (symlink("Game A.nes", link))
		perror("symlink");
	snprintf(link, sizeof(link), "%s/music/link.mp3", root);
	if (symlink("../videos/movie.mp4", link))
		perror("symlink");
	snprintf(link, sizeof(link), "%s/linkdir", root);
	if (symlink("roms", link))
		perror("symlink");
	snprintf(link, sizeof(link), "%s/music/fifo.mp3", root);
	if (mkfifo(link, 0644))
		perror("mkfifo");
	snprintf(link, sizeof(link), "%s/system/retroarch/cache/link", root);
	if (symlink("../../x7-settings.cfg", link))
		perror("symlink");
	snprintf(link, sizeof(link), "%s/system/retroarch/cache/fifo", root);
	if (mkfifo(link, 0644))
		perror("mkfifo");
	snprintf(link, sizeof(link), "%s/saves/nes/evil.state", root);
	if (symlink("Game B.state2", link))
		perror("symlink");
	snprintf(link, sizeof(link), "%s/saves/nes/fifo.state", root);
	if (mkfifo(link, 0644))
		perror("mkfifo");
}

static int scan(struct storscan *s, int budget)
{
	int guard = 0;

	storscan_start(s);
	while (!storscan_step(s, budget)) {
		if (++guard > 100000) {
			fail("scan did not finish");
			return -1;
		}
	}
	return 0;
}

static int same(const struct storscan *a, const struct storscan *b)
{
	const struct stors_cat *ca = storscan_cats(a), *cb = storscan_cats(b);
	int i, j;

	for (i = 0; i < STORS_CATS; i++)
		if (ca[i].bytes != cb[i].bytes || ca[i].files != cb[i].files)
			return 0;
	if (storscan_saves_bytes(a) != storscan_saves_bytes(b) ||
	    storscan_states_bytes(a) != storscan_states_bytes(b))
		return 0;
	if (storscan_ngames(a) != storscan_ngames(b))
		return 0;
	for (i = 0; i < storscan_ngames(a); i++) {
		const struct stors_game *x = storscan_game(a, i);
		const struct stors_game *y = storscan_game(b, i);

		if (strcmp(x->sys, y->sys) || strcmp(x->name, y->name) ||
		    strcmp(x->file, y->file) || strcmp(x->savedir, y->savedir) ||
		    strcmp(x->key, y->key) || x->game_bytes != y->game_bytes ||
		    x->save_bytes != y->save_bytes ||
		    x->state_bytes != y->state_bytes || x->saves != y->saves ||
		    x->states != y->states)
			return 0;
	}
	for (i = 0; i < STORS_CATS; i++) {
		if (storscan_nitems(a, i) != storscan_nitems(b, i))
			return 0;
		for (j = 0; j < storscan_nitems(a, i); j++) {
			const struct stors_item *x = storscan_item(a, i, j);
			const struct stors_item *y = storscan_item(b, i, j);

			if (strcmp(x->path, y->path) || x->bytes != y->bytes ||
			    x->mtime != y->mtime)
				return 0;
		}
	}
	return 1;
}

static const struct stors_game *find_game(const struct storscan *s,
					  const char *name)
{
	int i;

	for (i = 0; i < storscan_ngames(s); i++) {
		const struct stors_game *g = storscan_game(s, i);

		if (!strcmp(g->name, name))
			return g;
	}
	return NULL;
}

static void check_sums(const struct storscan *s)
{
	static const unsigned long long want[STORS_CATS] = {
		21622,	/* Games (incl. gamelist, a stray save and media) */
		13360,	/* Saves */
		600,	/* Photos */
		400,	/* Music */
		500,	/* Video */
		600,	/* Books */
		700,	/* BIOS */
		2150,	/* System */
		1742,	/* Other */
	};
	const struct stors_cat *c = storscan_cats(s);
	int i;

	for (i = 0; i < STORS_CATS; i++)
		if (c[i].bytes != want[i]) {
			fprintf(stderr, "FAIL: cat %d bytes %llu, want %llu\n",
				i, (unsigned long long)c[i].bytes, want[i]);
			failures++;
		}
	if (storscan_saves_bytes(s) != 10610 ||
	    storscan_states_bytes(s) != 2750) {
		fprintf(stderr, "FAIL: saves split %llu/%llu\n",
			(unsigned long long)storscan_saves_bytes(s),
			(unsigned long long)storscan_states_bytes(s));
		failures++;
	}
}

static void check_games(const struct storscan *s)
{
	const struct stors_game *g;

	g = find_game(s, "Multi Disc");
	if (!g || g->game_bytes != 11250 || g->save_bytes != 150 ||
	    g->state_bytes != 500)
		fail("multi-disc folder totals");
	else if (!strcmp(g->key, "game") && g->states == 1)
		ok("multi-disc folder is one game (m3u key, save matched)");
	else
		fail("multi-disc key or state");

	g = find_game(s, "Game");
	if (!g || g->game_bytes != 4120)
		fail(".cue + .bin game totals");
	else if (g->save_bytes != 2168 || g->saves != 2 ||
		 g->state_bytes != 1300 || g->states != 2)
		fail("PCSX4All save/state matching");
	else
		ok(".cue + .bin and PCSX4All saves/states matched");

	g = find_game(s, "Game B");
	/* the picture of a state (.state1.png) counts in the bytes and goes
	 * with its state, but is not a state of its own (cache format 2) */
	if (!g || g->state_bytes != 950 || g->states != 3)
		fail("RetroArch state slots");
	else
		ok("RetroArch state slots grouped");

	if (storscan_ngames(s) != 5)
		fail("game count");

	/* biggest first */
	if (storscan_ngames(s) == 5) {
		const struct stors_game *first = storscan_game(s, 0);

		if (strcmp(first->name, "Multi Disc"))
			fail("games sorted biggest first");
		else
			ok("games sorted biggest first");
	}
}

static void check_lists(const struct storscan *s)
{
	const struct stors_item *p;

	if (storscan_nitems(s, STORS_PHOTOS) != 3) {
		fail("photo count");
		return;
	}
	p = storscan_item(s, STORS_PHOTOS, 0);
	if (strcmp(p->path, "screenshots/new.png"))
		fail("photos newest first");
	else
		ok("photos newest first");
	if (storscan_nitems(s, STORS_MUSIC) != 1 ||
	    storscan_nitems(s, STORS_VIDEO) != 1 ||
	    storscan_nitems(s, STORS_BOOKS) != 1)
		fail("media list counts");
	else
		ok("music/video/books lists (links and FIFO skipped)");
	if (storscan_nitems(s, STORS_OTHER) != 3)
		fail("other list count");
}

static void test_scan(void)
{
	struct storscan *one, *inc;

	one = storscan_open(root);
	inc = storscan_open(root);
	if (!one || !inc) {
		fail("storscan_open");
		return;
	}
	if (scan(one, 1000000)) {
		fail("one-shot scan");
		goto out;
	}
	if (scan(inc, 0)) {
		fail("incremental scan");
		goto out;
	}
	check_sums(one);
	check_games(one);
	check_lists(one);
	if (same(one, inc))
		ok("incremental result equals one-shot result");
	else
		fail("incremental result differs from one-shot");

	/* a second scan on the same scanner must reuse its buffers safely */
	if (scan(one, 2000) == 0 && same(one, inc))
		ok("a second scan on the same scanner");
	else
		fail("a second scan on the same scanner");

	/* a changed result swaps the work buffer in, then swaps back */
	file("roms/nes/Third.nes", 10, 0);
	if (scan(one, 2000) == 0 && storscan_ngames(one) == 6 &&
	    storscan_take_changed(one))
		ok("a changed scan swaps in the new result");
	else
		fail("a changed scan did not swap in");
	{
		char rel[700];

		snprintf(rel, sizeof(rel), "%s/roms/nes/Third.nes", root);
		unlink(rel);
	}
	if (scan(one, 2000) == 0 && storscan_ngames(one) == 5)
		ok("the result follows a removal");
	else
		fail("the result did not follow a removal");
out:
	storscan_close(one);
	storscan_close(inc);
}

static void test_cache(void)
{
	struct storscan *a, *b;
	char path[700];
	FILE *f;

	a = storscan_open(root);
	if (!a || scan(a, 4000)) {
		fail("cache: scan");
		return;
	}
	b = storscan_open(root);
	if (!b || !storscan_load_cache(b)) {
		fail("cache: load");
		goto out;
	}
	if (same(a, b))
		ok("cache round trip");
	else
		fail("cache result differs");
	if (storscan_changed(b) == 0)
		ok("cheap changed check: unchanged");
	else
		fail("cheap changed check says changed");

	file("roms/nes/New.nes", 10, 0);
	if (storscan_changed(b) == 1)
		ok("cheap changed check: new game noticed");
	else
		fail("cheap changed check missed a new game");

	snprintf(path, sizeof(path), "%s/system/x7-storage.cache", root);
	f = fopen(path, "wb");
	if (f) {
		fputs("garbage", f);
		fclose(f);
	}
	{
		struct storscan *c = storscan_open(root);

		if (c && !storscan_load_cache(c))
			ok("bad cache rejected");
		else
			fail("bad cache accepted");
		storscan_close(c);
	}
out:
	storscan_close(a);
	storscan_close(b);
}

static int exists(const char *rel)
{
	char path[700];

	snprintf(path, sizeof(path), "%s/%s", root, rel);
	return access(path, F_OK) == 0;
}

static void test_clear(void)
{
	struct storscan *s = storscan_open(root);
	struct stors_free f;

	if (!s) {
		fail("clear: open");
		return;
	}
	/* cache (1000) + logs (300): the thumbnails are NOT cleared - they
	 * cannot be fetched again without a network, and may be packs the
	 * user copied; the links and the FIFO in cache/ are left alone */
	if (storscan_clear_cache(s, 1, &f) || f.bytes != 1300 || f.files != 2) {
		fprintf(stderr, "FAIL: clear dry run %llu/%u\n",
			(unsigned long long)f.bytes, f.files);
		failures++;
	} else {
		ok("clear cache dry run");
	}
	if (!exists("system/retroarch/cache/c.bin"))
		fail("clear dry run removed a file");
	if (storscan_clear_cache(s, 0, &f) || f.bytes != 1300 || f.files != 2)
		fail("clear cache action");
	else
		ok("clear cache action");
	if (exists("system/retroarch/cache/c.bin") ||
	    exists("system/retroarch/logs/r.log"))
		fail("cache files left");
	if (!exists("system/retroarch/thumbnails/t.png"))
		fail("clear cache took the thumbnails");
	else
		ok("clear cache kept the thumbnails");
	if (!exists("system/retroarch/retroarch.cfg") ||
	    !exists("system/logs/last-game.log") ||
	    !exists("system/x7-settings.cfg"))
		fail("clear cache took a config or a log that was not named");
	else
		ok("clear cache kept configs and the support log");
	if (storscan_clear_cache(s, 1, &f) || f.bytes != 0 || f.files != 0)
		fail("clear cache second dry run");
	storscan_close(s);
}

static void test_states(void)
{
	struct storscan *s = storscan_open(root);
	struct stors_free f;

	if (!s) {
		fail("states: open");
		return;
	}
	/* 1150 bytes: Game B .state + .state1 + their picture, and the
	 * older PCSX4All slot; 3 states - the picture's bytes count but it
	 * is not a state of its own (cache format 2) */
	if (storscan_delete_old_states(s, 1, 1, &f) ||
	    f.bytes != 1150 || f.files != 3) {
		fprintf(stderr, "FAIL: states dry run %llu/%u\n",
			(unsigned long long)f.bytes, f.files);
		failures++;
	} else {
		ok("delete old states dry run");
	}
	if (storscan_delete_old_states(s, 1, 0, &f) ||
	    f.bytes != 1150 || f.files != 3)
		fail("delete old states action");
	else
		ok("delete old states action");
	if (exists("saves/nes/Game B.state") ||
	    exists("saves/nes/Game B.state1") ||
	    exists("saves/nes/Game B.state1.png") ||
	    exists("saves/psx/states/Game.1.sav"))
		fail("old states left");
	if (!exists("saves/nes/Game B.state2") ||
	    !exists("saves/Multi Disc/game.state") ||
	    !exists("saves/psx/states/Game.2.sav"))
		fail("newest states were removed");
	if (!exists("saves/nes/Game A.srm") ||
	    !exists("saves/psx/Game.srm") ||
	    !exists("saves/psx/memcards/mcd001.mcr"))
		fail("a save file was removed");
	else
		ok("only old states went");
	if (storscan_delete_old_states(s, 1, 1, &f) || f.bytes != 0 ||
	    f.files != 0)
		fail("states second dry run");
	storscan_close(s);
}

static void test_empty_and_missing(void)
{
	char other[600];
	struct storscan *s;

	snprintf(other, sizeof(other), "%s/x7storscan-%d/empty/share",
		 tmp_base(), (int)getpid());
	mkdirs(other);
	s = storscan_open(other);
	if (!s || scan(s, 1000) || storscan_ngames(s) != 0 ||
	    storscan_used_sum(s) != 0)
		fail("empty card scan");
	else
		ok("empty card scans cleanly");
	storscan_close(s);

	snprintf(other, sizeof(other), "%s/x7storscan-%d/missing/share",
		 tmp_base(), (int)getpid());
	s = storscan_open(other);
	if (!s || storscan_load_cache(s) || storscan_changed(s) != 1)
		fail("missing card open");
	else
		ok("missing card is reported, not crashed on");
	storscan_start(s);
	if (storscan_step(s, 1000) != 1)
		fail("missing card step");
	storscan_close(s);
}

static void test_step_bound(void)
{	char many[600];
	struct storscan *s;
	struct stors_free f;
	int i, guard = 0, done = 0;
	unsigned long long worst = 0;

	snprintf(many, sizeof(many), "%s/many", root);
	mkdirs(many);
	for (i = 0; i < 400; i++) {
		char rel[700];

		snprintf(rel, sizeof(rel), "music/many/song%03d.mp3", i);
		file(rel, 1000 + (size_t)i, 0);
	}
	s = storscan_open(root);
	if (!s) {
		fail("step bound: open");
		return;
	}
	storscan_start(s);
	while (!done) {
		struct timespec a, b;
		unsigned long long ms;

		clock_gettime(CLOCK_MONOTONIC, &a);
		done = storscan_step(s, 2);
		clock_gettime(CLOCK_MONOTONIC, &b);
		ms = (unsigned long long)(b.tv_sec - a.tv_sec) * 1000 +
		     (unsigned long long)(b.tv_nsec - a.tv_nsec) / 1000000;
		if (ms > worst)
			worst = ms;
		if (++guard > 100000) {
			fail("step bound: no finish");
			break;
		}
	}
	printf("   worst step: %llu ms\n", worst);
	if (worst < 200)
		ok("steps stay short");
	else
		fail("a step took too long");
	if (storscan_progress(s) == 1000)
		ok("progress reaches 1000");
	else
		fail("progress did not finish");
	(void)f;
	storscan_close(s);
}

/* where the fake X7DATA trees go: the work directory of tests/run.sh when
 * set, /tmp otherwise (the -<pid> suffix keeps two runs apart) */
static const char *tmp_base(void)
{
	static const char *b;
	const char *e = getenv("X7TEST_TMP");

	if (!b)
		b = (e && *e) ? e : "/tmp";
	return b;
}

int main(void)
{
	snprintf(root, sizeof(root), "%s/x7storscan-%d/share", tmp_base(),
		 (int)getpid());
	make_tree();
	test_scan();
	test_cache();
	test_clear();
	test_states();
	test_empty_and_missing();
	test_step_bound();
	printf("%s\n", failures ? "FAILURES" : "all tests passed");
	return failures ? 1 : 0;
}
