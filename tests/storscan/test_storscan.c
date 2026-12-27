/*
 * Host tests for storscan.c: a fake X7DATA under $X7TEST_TMP (or /tmp)
 * with every category, a multi-disc folder, a .m3u, .cue + .bin, saves
 * and states for both emulators, symlinks, a FIFO and a deep tree; then
 * cards built to check that every byte under roms/ lands in Games
 * whatever the game attribution makes of it (README.md).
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

static void ck_ok(const char *what, int c)
{
	if (c)
		ok(what);
	else
		fail(what);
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
	char buf[1024];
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
	char buf[1024];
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
	char path[1024];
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
	file("roms/nes/gamelist.xml", 20, 0);
	file("roms/nes/gamelist.xml.bak", 13, 0);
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
	int i, guard = 0, done = 0, last = 0, back = 0, moves = 0;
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
		/* signed first: the nanoseconds go negative when the step
		 * crosses a second, and the sum never does */
		ms = (unsigned long long)(((long long)(b.tv_sec - a.tv_sec) *
					   1000000000LL +
					   (b.tv_nsec - a.tv_nsec)) / 1000000);
		if (ms > worst)
			worst = ms;
		if (storscan_progress(s) < last)
			back = 1;
		if (storscan_progress(s) != last)
			moves++;
		last = storscan_progress(s);
		if (++guard > 100000) {
			fail("step bound: no finish");
			break;
		}
	}
	/* a time bound alone is a guess under ASan on a busy machine: the
	 * budget is checked after every entry, so with no budget at all a
	 * step is one entry - 400 songs take at least 400 steps, whatever
	 * the speed. The time stays a loose catch for a step that never
	 * stops. */
	printf("   worst step: %llu ms\n", worst);
	if (worst < 1000)
		ok("steps stay short");
	else
		fail("a step took too long");
	{
		struct storscan *z = storscan_open(root);
		int steps = 0;

		if (z) {
			storscan_start(z);
			while (!storscan_step(z, 0) && steps < 1000000)
				steps++;
		}
		if (steps >= 400)
			ok("with no budget a step is one entry (400 songs, "
			   "steps >= 400)");
		else {
			fprintf(stderr, "FAIL: no budget: %d steps for 400 "
				"songs\n", steps);
			failures++;
		}
		storscan_close(z);
	}
	if (storscan_progress(s) == 1000)
		ok("progress reaches 1000");
	else
		fail("progress did not finish");
	/* the pages show it as "Checking the card... N%". Steps of 2 ms
	 * are a time budget: a fast machine walks this card in one step,
	 * so how many values were seen says nothing here. That it moves in
	 * many steps is test_big()'s, one entry a step, whatever the speed */
	if (!back)
		ok("progress never goes back");
	else {
		fprintf(stderr, "FAIL: progress back=%d (%d values seen)\n",
			back, moves);
		failures++;
	}
	(void)f;
	storscan_close(s);
}

/* ------------------------------------------------ every byte is counted */

/* the regular files under dir (a fd), by openat so a path longer than
 * PATH_MAX is reached too; links are not followed; the storage cache is
 * the scanner's own and not counted */
static unsigned long long tree_sum_at(int dfd)
{
	unsigned long long sum = 0;
	struct dirent *de;
	DIR *d = fdopendir(dfd);

	if (!d) {
		close(dfd);
		return 0;
	}
	while ((de = readdir(d))) {
		struct stat st;

		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		if (!strcmp(de->d_name, "x7-storage.cache") ||
		    !strcmp(de->d_name, "x7-storage.cache.tmp"))
			continue;
		if (fstatat(dirfd(d), de->d_name, &st, AT_SYMLINK_NOFOLLOW))
			continue;
		if (S_ISREG(st.st_mode)) {
			sum += (unsigned long long)st.st_size;
		} else if (S_ISDIR(st.st_mode)) {
			int fd = openat(dirfd(d), de->d_name,
					O_RDONLY | O_DIRECTORY | O_NOFOLLOW);

			if (fd >= 0)
				sum += tree_sum_at(fd);
		}
	}
	closedir(d);
	return sum;
}

static unsigned long long tree_sum(const char *rel)
{
	char path[700];
	int fd;

	snprintf(path, sizeof(path), "%s/%s", root, rel);
	fd = open(path, O_RDONLY | O_DIRECTORY);
	return fd < 0 ? 0 : tree_sum_at(fd);
}

static unsigned long long rows_sum(const struct storscan *s)
{
	unsigned long long sum = 0;
	int i;

	for (i = 0; i < storscan_ngames(s); i++)
		sum += storscan_game(s, i)->game_bytes;
	return sum;
}

static void eq(const char *what, unsigned long long got,
	       unsigned long long want)
{
	if (got != want) {
		fprintf(stderr, "FAIL: %s: %llu, want %llu\n", what, got, want);
		failures++;
	} else {
		printf("ok: %s (%llu)\n", what, got);
	}
}

static void use_root(const char *name)
{
	char cmd[700];

	snprintf(root, sizeof(root), "%s/x7storscan-%d/%s/share", tmp_base(),
		 (int)getpid(), name);
	snprintf(cmd, sizeof(cmd), "rm -rf '%s'", root);
	if (system(cmd))
		exit(2);
	mkdirs(root);
}

/* a .cue of 200 bytes naming its tracks */
static void cue(const char *rel, const char *const *tracks, int n)
{
	char buf[200];
	size_t l = 0;
	int i;

	for (i = 0; i < n; i++)
		l += (size_t)snprintf(buf + l, sizeof(buf) - l,
				      "FILE \"%s\" BINARY\n", tracks[i]);
	sheet(rel, buf, sizeof(buf));
}

/* the card of the report: thousands of PS1 discs, tracks that come
 * before their sheets in readdir order (about half of them, whatever
 * the file system's order is), multi-track sheets, sheets naming a
 * missing track, tracks no sheet names, hundreds of game folders, more
 * system folders than the old walker could hold, a system of 2500 games,
 * a long name, a path longer than the old buffers, a deep folder */
static void make_big(unsigned long long *want_unmatched,
		     unsigned long long *g5, unsigned long long *g7,
		     unsigned long long *folder42)
{
	char rel[700], t[3][64], deep[256];
	const char *tv[3] = { t[0], t[1], t[2] };
	int i;

	*want_unmatched = 0;
	for (i = 0; i < 3000; i++) {
		size_t a = 100 + (size_t)(i % 50);

		if (i % 5 == 0) {
			int k;

			for (k = 0; k < 3; k++) {
				snprintf(t[k], sizeof(t[k]),
					 "g%04d (Track %d).bin", i, k + 1);
				snprintf(rel, sizeof(rel), "roms/psx/%s", t[k]);
				file(rel, a + (size_t)k, 0);
			}
			snprintf(rel, sizeof(rel), "roms/psx/g%04d.cue", i);
			cue(rel, tv, 3);
			if (i == 5)
				*g5 = 200 + 3 * a + 3;
		} else if (i % 7 == 0) {
			snprintf(t[0], sizeof(t[0]), "g%04d.bin", i);
			snprintf(t[1], sizeof(t[1]), "g%04d (Track 9).bin", i);
			snprintf(rel, sizeof(rel), "roms/psx/%s", t[0]);
			file(rel, a, 0);
			snprintf(rel, sizeof(rel), "roms/psx/g%04d.cue", i);
			cue(rel, tv, 2);
			if (i == 7)
				*g7 = 200 + a;
		} else {
			snprintf(t[0], sizeof(t[0]), "g%04d.bin", i);
			snprintf(rel, sizeof(rel), "roms/psx/%s", t[0]);
			file(rel, a, 0);
			snprintf(rel, sizeof(rel), "roms/psx/g%04d.cue", i);
			cue(rel, tv, 1);
		}
	}
	for (i = 0; i < 40; i++) {
		snprintf(rel, sizeof(rel), "roms/psx/orphan%02d.bin", i);
		file(rel, 1000, 0);
		snprintf(rel, sizeof(rel), "roms/psx/lone%02d.wav", i);
		file(rel, 300, 0);
		*want_unmatched += 1300;
	}
	file("roms/psx/gamelist.xml", 500, 0);
	file("roms/psx/media/x7/g0001.png", 700, 0);
	file("roms/gamelist-all.txt", 11, 0);
	*want_unmatched += 500 + 700 + 11;
	for (i = 0; i < 300; i++) {
		snprintf(t[0], sizeof(t[0]), "disc.bin");
		snprintf(rel, sizeof(rel), "roms/psx/Folder %03d/disc.cue", i);
		cue(rel, tv, 1);
		snprintf(rel, sizeof(rel), "roms/psx/Folder %03d/disc.bin", i);
		file(rel, 400 + (size_t)i, 0);
		if (i == 42)
			*folder42 = 200 + 400 + 42;
	}
	for (i = 0; i < 2500; i++) {
		snprintf(rel, sizeof(rel), "roms/nes/n%04d.nes", i);
		file(rel, 10 + (size_t)(i % 13), 0);
	}
	for (i = 0; i < 60; i++) {
		snprintf(rel, sizeof(rel), "roms/sys%02d/a.rom", i);
		file(rel, 7, 0);
	}
	/* a 244-byte name, and a path of more than 600 bytes */
	snprintf(rel, sizeof(rel), "roms/snes/%0240d.sfc", 7);
	file(rel, 333, 0);
	{
		char a[201], b[201], c[201], p[700];

		memset(a, 'L', 200);
		memset(b, 'M', 200);
		memset(c, 'N', 200);
		a[200] = b[200] = c[200] = 0;
		snprintf(p, sizeof(p), "roms/snes/Long/%s/%s/%s/inner.sfc",
			 a, b, c);
		file(p, 444, 0);
	}
	/* 40 levels below the game folder */
	snprintf(deep, sizeof(deep), "roms/gba/Deep");
	for (i = 1; i <= 40; i++) {
		size_t l = strlen(deep);

		snprintf(deep + l, sizeof(deep) - l, "/d%02d", i);
	}
	snprintf(rel, sizeof(rel), "%s/x.gba", deep);
	file(rel, 555, 0);

	file("system/x7-settings.cfg", 50, 0);
	file("system/retroarch/retroarch.cfg", 200, 0);
	file("system/logs/a.log", 70, 0);
	file("saves/psx/g0001.srm", 128, 0);
	file("music/a.mp3", 99, 0);
}

static void test_big(void)
{
	unsigned long long um = 0, g5 = 0, g7 = 0, f42 = 0;
	struct storscan *one, *inc, *c;
	const struct stors_cat *cats;
	const struct stors_game *g;

	use_root("big");
	make_big(&um, &g5, &g7, &f42);
	one = storscan_open(root);
	inc = storscan_open(root);
	if (!one || !inc || scan(one, 1000000)) {
		fail("big: scan");
		goto out;
	}
	{
		/* one entry a step, the progress watched as the pages show
		 * it: never back, and in many steps on a card of folders */
		int last = 0, back = 0, moves = 0, guard = 0;

		storscan_start(inc);
		while (!storscan_step(inc, 0) && ++guard < 1000000) {
			int p = storscan_progress(inc);

			back |= p < last;
			moves += p / 10 != last / 10;
			last = p;
		}
		if (!back && moves >= 20)
			ok("big: the progress moves on, never back");
		else {
			fprintf(stderr, "FAIL: big: progress back=%d moves=%d\n",
				back, moves);
			failures++;
		}
	}
	cats = storscan_cats(one);
	eq("big: Games is every byte under roms/", cats[STORS_GAMES].bytes,
	   tree_sum("roms"));
	eq("big: System is only system/'s files", cats[STORS_SYSTEM].bytes,
	   tree_sum("system"));
	eq("big: Saves", cats[STORS_SAVES].bytes, tree_sum("saves"));
	eq("big: the rows and the unmatched add up to Games",
	   rows_sum(one) + storscan_unmatched_bytes(one),
	   cats[STORS_GAMES].bytes);
	eq("big: unmatched: orphan tracks, lone tracks, lists, media",
	   storscan_unmatched_bytes(one), um);
	eq("big: game rows (3000 discs, 300 folders, 2500 + 60 + 3)",
	   (unsigned long long)storscan_ngames(one), 3000 + 300 + 2500 + 60 + 3);
	eq("big: nothing skipped", storscan_skipped(one), 0);
	g = find_game(one, "g0005");
	eq("big: a three-track disc has all its tracks",
	   g ? g->game_bytes : 0, g5);
	g = find_game(one, "g0007");
	eq("big: a sheet naming a missing track", g ? g->game_bytes : 0, g7);
	g = find_game(one, "Folder 042");
	eq("big: a game folder", g ? g->game_bytes : 0, f42);
	g = find_game(one, "Deep");
	eq("big: a file 40 folders deep", g ? g->game_bytes : 0, 555);
	g = find_game(one, "Long");
	eq("big: a path over 600 bytes", g ? g->game_bytes : 0, 444);
	if (find_game(one, "orphan00"))
		fail("big: a track no sheet names became a game");
	if (same(one, inc))
		ok("big: a stepped scan equals a one-shot scan");
	else
		fail("big: a stepped scan differs");
	c = storscan_open(root);
	if (c && storscan_load_cache(c) && same(one, c) &&
	    storscan_unmatched_bytes(c) == storscan_unmatched_bytes(one) &&
	    storscan_alloc_bytes(c) == storscan_alloc_bytes(one))
		ok("big: cache round trip of 5863 games");
	else
		fail("big: cache round trip");
	storscan_close(c);
	/* its own cache on the card does not make the next scan differ */
	storscan_take_changed(one);
	if (!scan(one, 1000000) && !storscan_take_changed(one))
		ok("big: a rescan after the cache write finds no change");
	else
		fail("big: a rescan after the cache write changed");
	if (storscan_alloc_bytes(one) >= storscan_used_sum(one))
		ok("big: what the files take is at least their sizes");
	else
		fail("big: allocated below the sizes");
out:
	storscan_close(one);
	storscan_close(inc);
}

/* more games than rows: the extra ones count, as bytes of no game */
static void test_game_cap(void)
{
	struct storscan *s;
	char rel[64];
	int i, n = STORS_MAX_GAMES + 108;

	use_root("cap");
	for (i = 0; i < n; i++) {
		snprintf(rel, sizeof(rel), "roms/nes/c%05d.nes", i);
		file(rel, 1, 0);
	}
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("cap: scan");
		storscan_close(s);
		return;
	}
	eq("cap: Games counts every game past the rows",
	   storscan_cats(s)[STORS_GAMES].bytes, (unsigned long long)n);
	eq("cap: the rows stop at STORS_MAX_GAMES",
	   (unsigned long long)storscan_ngames(s), STORS_MAX_GAMES);
	eq("cap: the rest is unmatched", storscan_unmatched_bytes(s), 108);
	storscan_close(s);
}

/* what the scan cannot read: left out, and said so (the page then shows
 * the bytes as not accounted for, never as System) */
static void test_unreadable(void)
{
	struct storscan *s;
	char path[700], name[201];
	int fd, i;
	unsigned long long all;

	use_root("unread");
	file("roms/nes/ok.nes", 100, 0);
	file("system/x7-settings.cfg", 10, 0);
	/* a path longer than PATH_MAX, made a folder at a time */
	snprintf(path, sizeof(path), "%s/roms/nes", root);
	fd = open(path, O_RDONLY | O_DIRECTORY);
	memset(name, 'P', 200);
	name[200] = 0;
	for (i = 0; i < 22 && fd >= 0; i++) {
		int nfd;

		if (mkdirat(fd, name, 0755) && errno != EEXIST)
			break;
		nfd = openat(fd, name, O_RDONLY | O_DIRECTORY);
		close(fd);
		fd = nfd;
	}
	if (fd >= 0) {
		int ffd = openat(fd, "far.nes", O_WRONLY | O_CREAT, 0644);

		if (ffd >= 0) {
			char b[1234];

			memset(b, 'x', sizeof(b));
			if (write(ffd, b, sizeof(b)) != (ssize_t)sizeof(b))
				perror("write");
			close(ffd);
		}
		close(fd);
	}
	all = tree_sum("roms");
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("unreadable: scan");
		storscan_close(s);
		return;
	}
	eq("a path past PATH_MAX: its bytes are the only ones missing",
	   storscan_cats(s)[STORS_GAMES].bytes + 1234, all);
	if (storscan_skipped(s) > 0)
		ok("a path past PATH_MAX is counted as skipped");
	else
		fail("a path past PATH_MAX not counted as skipped");
	eq("the rows and the unmatched still add up to Games",
	   rows_sum(s) + storscan_unmatched_bytes(s),
	   storscan_cats(s)[STORS_GAMES].bytes);
	storscan_close(s);

	/* a folder that cannot be opened (not as root: root opens all) */
	if (geteuid() != 0) {
		file("roms/snes/Locked/a.sfc", 500, 0);
		snprintf(path, sizeof(path), "%s/roms/snes/Locked", root);
		chmod(path, 0);
		s = storscan_open(root);
		if (s && !scan(s, 1000000) && storscan_skipped(s) >= 2)
			ok("a folder that cannot be opened is skipped");
		else
			fail("a folder that cannot be opened");
		storscan_close(s);
		chmod(path, 0755);
	}
}

/* the remainder of statvfs's used: overhead to System, a large unseen
 * part apart */
static void test_split(void)
{
	struct storscan *s;
	uint64_t sum, al, over, unseen;
	const uint64_t G = 1000000000ULL;

	use_root("split");
	file("roms/nes/a.nes", 1000, 0);
	file("system/x7-settings.cfg", 10, 0);
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("split: scan");
		storscan_close(s);
		return;
	}
	sum = storscan_used_sum(s);
	al = storscan_alloc_bytes(s);
	storscan_split(s, 64 * G, sum, &over, &unseen);
	eq("split: used is the sum: no overhead", over, 0);
	eq("split: used is the sum: nothing unseen", unseen, 0);
	storscan_split(s, 64 * G, al + 5000000, &over, &unseen);
	eq("split: the file system's tables are System's", over,
	   al - sum + 5000000);
	eq("split: and not unseen", unseen, 0);
	storscan_split(s, 64 * G, al + 24 * G, &over, &unseen);
	eq("split: 24 GB the scan did not see: unseen", unseen, 24 * G);
	eq("split: and only the clusters' slack is overhead", over, al - sum);
	/* 2 % of a 16 GB card is 320 MB: 400 MB unexplained is unseen */
	storscan_split(s, 16 * G, al + 400000000ULL, &over, &unseen);
	eq("split: a small card's limit is 2 %", unseen, 400000000ULL);
	storscan_split(s, 16 * G, al + 300000000ULL, &over, &unseen);
	eq("split: under it, System's", unseen, 0);
	storscan_close(s);
}

/* a cached result is reused while storscan_changed() says 0: files added
 * deep in a folder (no watched stamp moves) must still be noticed, by the
 * card's used space; RetroArch's own files under system/ must not make
 * every visit after a game a full rescan */
static struct storscan *cached_card(const char *name)
{
	struct storscan *a, *b;

	use_root(name);
	file("music/Artist/Album/one.mp3", 1000, 0);
	file("system/retroarch/retroarch.cfg", 100, 0);
	file("roms/nes/a.nes", 100, 0);
	a = storscan_open(root);
	if (!a || scan(a, 1000000)) {
		fail("deep: scan");
		storscan_close(a);
		return NULL;
	}
	storscan_close(a);	/* the cache is written by then */
	b = storscan_open(root);
	if (!b || !storscan_load_cache(b)) {
		fail("deep: cache load");
		storscan_close(b);
		return NULL;
	}
	eq("deep: unchanged right after the scan", storscan_changed(b), 0);
	return b;
}

static void test_changed_deep(void)
{
	struct storscan *b;
	char path[700];
	int fd;

	b = cached_card("deepsys");
	if (!b)
		return;
	/* what RetroArch writes after every game */
	file("system/retroarch/retroarch.cfg.bak", 100, 0);
	file("system/retroarch/logs/retroarch.log", 300, 0);
	eq("deep: RetroArch's files in system/ are no change",
	   storscan_changed(b), 0);
	storscan_close(b);

	b = cached_card("deep");
	if (!b)
		return;
	/* an album's new song: 24 MB at depth 4, written for real (no hole) */
	snprintf(path, sizeof(path), "%s/music/Artist/Album/two.mp3", root);
	fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd >= 0) {
		static char blk[1 << 16];
		int i;

		memset(blk, 'm', sizeof(blk));
		for (i = 0; i < 384; i++)
			if (write(fd, blk, sizeof(blk)) != (ssize_t)sizeof(blk))
				break;
		fsync(fd);
		close(fd);
	}
	eq("deep: a 24 MB file deep in music/ is noticed",
	   storscan_changed(b), 1);
	storscan_close(b);
}

/* long names: the save keys are the whole names or nothing, never a cut
 * one; a game whose name is too long gets no saves (and none of its saves
 * is deleted by a key that might be another game's) */
static void test_long_names(void)
{
	/* 70 characters: past the old 63-byte key */
	const char *n70 = "Legend of Zelda, The - Oracle of Seasons "
			  "(USA, Europe, Australia) (Rev1)";
	char n150[160], rel[400];
	const struct stors_game *g;
	struct stors_free f;
	struct storscan *s;
	int i;

	use_root("long");
	for (i = 0; i < 150; i++)
		n150[i] = (char)('a' + i % 26);
	n150[150] = 0;
	snprintf(rel, sizeof(rel), "roms/gba/%s.gba", n70);
	file(rel, 4000, 0);
	snprintf(rel, sizeof(rel), "saves/gba/%s.srm", n70);
	file(rel, 100, 0);
	snprintf(rel, sizeof(rel), "saves/gba/%s.state1", n70);
	file(rel, 200, 0);
	snprintf(rel, sizeof(rel), "roms/gba/%s.gba", n150);
	file(rel, 3000, 0);
	snprintf(rel, sizeof(rel), "saves/gba/%s.srm", n150);
	file(rel, 50, 0);
	file("roms/gba/ (USA).gba", 2000, 0);
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("long: scan");
		storscan_close(s);
		return;
	}
	g = NULL;
	for (i = 0; i < storscan_ngames(s); i++)
		if (storscan_game(s, i)->game_bytes == 4000)
			g = storscan_game(s, i);
	if (!g || g->saves != 1 || g->states != 1 || g->save_bytes != 100 ||
	    g->state_bytes != 200) {
		fprintf(stderr, "FAIL: long: a 70-character name's saves "
			"(%u saves, %u states)\n", g ? g->saves : 0,
			g ? g->states : 0);
		failures++;
	} else {
		ok("long: a 70-character name keeps its save and state");
	}
	if (g && (storscan_delete_game_saves(s, g, STORS_DEL_SAVES |
					     STORS_DEL_STATES, 1, &f) ||
		  f.files != 2 || f.bytes != 300))
		fail("long: its dry run counts both");
	g = NULL;
	for (i = 0; i < storscan_ngames(s); i++)
		if (storscan_game(s, i)->game_bytes == 3000)
			g = storscan_game(s, i);
	if (!g || g->saves || g->key[0])
		fail("long: a 150-character name has no key and no saves");
	else
		ok("long: a 150-character name has no key and no saves");
	if (g && storscan_delete_game_saves(s, g, STORS_DEL_SAVES, 0, &f) == 0)
		fail("long: a game without a key is refused");
	snprintf(rel, sizeof(rel), "saves/gba/%s.srm", n150);
	if (!exists(rel))
		fail("long: the 150-character name's save is gone");
	g = NULL;
	for (i = 0; i < storscan_ngames(s); i++)
		if (storscan_game(s, i)->game_bytes == 2000)
			g = storscan_game(s, i);
	ck_ok("names: with nothing but a tag it is the file's name",
	      g && !strcmp(g->name, " (USA).gba"));
	storscan_close(s);
}

/* a state deep in saves/ (its folder past 160 bytes): the delete-old
 * grouping must not write past its buffers (ASan) */
static void test_states_deep_dir(void)
{
	char a[90], b[90], rel[300];
	struct stors_free f;
	struct storscan *s;

	use_root("sdeep");
	memset(a, 'a', 80);
	a[80] = 0;
	memset(b, 'b', 80);
	b[80] = 0;
	snprintf(rel, sizeof(rel), "saves/%s/%s/s.state", a, b);
	file(rel, 10, 10);
	snprintf(rel, sizeof(rel), "saves/%s/%s/s.state1", a, b);
	file(rel, 20, 20);
	s = storscan_open(root);
	if (!s || storscan_delete_old_states(s, 1, 1, &f) || f.files != 1 ||
	    f.bytes != 10)
		fail("deep states folder: the older state counted");
	else
		ok("deep states folder: the older state counted");
	storscan_close(s);
}

/* more states than one "delete old" takes: said (-1), not done quietly */
static void test_states_cap(void)
{
	struct stors_free f;
	struct storscan *s;
	int i, rc;

	use_root("scap");
	for (i = 0; i < 2100; i++) {
		char rel[64];

		snprintf(rel, sizeof(rel), "saves/nes/g%04d.state", i);
		file(rel, 1, 0);
	}
	s = storscan_open(root);
	rc = s ? storscan_delete_old_states(s, 1, 1, &f) : 0;
	eq("states cap: more than it takes says partly", (unsigned)rc,
	   (unsigned)-1);
	storscan_close(s);
}

/* ------------------------------------------- deleting one file of a category */

static void test_delete(void)
{
	static const struct {
		int cat;
		const char *rel, *why;
	} refused[] = {
		{ STORS_PHOTOS, "../bios/bios.bin", "climbs out" },
		{ STORS_PHOTOS, "photos/../bios/bios.bin", "climbs out inside" },
		{ STORS_PHOTOS, "/etc/hostname", "absolute" },
		{ STORS_PHOTOS, "photos//a.jpg", "an empty part" },
		{ STORS_PHOTOS, "photos/./a.jpg", "a \".\" part" },
		{ STORS_PHOTOS, "photos/", "a folder's name" },
		{ STORS_PHOTOS, "", "empty" },
		{ STORS_PHOTOS, "photos\\a.jpg", "a backslash" },
		{ STORS_PHOTOS, "photos", "the category's folder itself" },
		{ STORS_PHOTOS, "photos/sub", "a folder" },
		{ STORS_PHOTOS, "photos/none.jpg", "not there" },
		{ STORS_PHOTOS, "bios/bios.bin", "another category's folder" },
		{ STORS_PHOTOS, "music/Album/song.mp3", "Music's file as a photo" },
		{ STORS_MUSIC, "photos/a.jpg", "a photo as music" },
		{ STORS_PHOTOS, "photos/link.jpg", "a link to a BIOS file" },
		{ STORS_PHOTOS, "photos/ldir/bios.bin", "through a linked folder" },
		{ STORS_PHOTOS, "photos/fifo.jpg", "a FIFO" },
		{ STORS_GAMES, "roms/nes/a.nes", "Games: never here" },
		{ STORS_SAVES, "saves/nes/a.srm", "Saves: never here" },
		{ STORS_BIOS, "bios/bios.bin", "BIOS: protected" },
		{ STORS_SYSTEM, "system/x.cfg", "System: protected" },
		{ STORS_OTHER, "system/x.cfg", "System's file as Other" },
		{ STORS_OTHER, "bios/bios.bin", "BIOS's file as Other" },
		{ STORS_OTHER, "roms/nes/a.nes", "a game as Other" },
		{ STORS_OTHER, "apps/myapp/run", "an app's file" },
		{ STORS_OTHER, "appdata/myapp/data", "an app's data" },
		{ STORS_OTHER, "system/x7-storage.cache", "the scanner's cache" },
		{ STORS_CATS, "other.bin", "no such category" },
	};
	static const struct {
		int cat;
		const char *rel;
		size_t bytes;
	} allowed[] = {
		{ STORS_PHOTOS, "screenshots/s.png", 210 },
		{ STORS_PHOTOS, "photos/sub/deep.jpg", 230 },
		{ STORS_MUSIC, "music/Album/song.mp3", 240 },
		{ STORS_VIDEO, "videos/v.mp4", 250 },
		{ STORS_BOOKS, "books/b.epub", 260 },
		{ STORS_OTHER, "other.bin", 270 },
		{ STORS_OTHER, "overlays/o.bin", 280 },
	};
	static const char *const kept[] = {
		"bios/bios.bin", "system/x.cfg", "roms/nes/a.nes",
		"saves/nes/a.srm", "apps/myapp/run", "appdata/myapp/data",
	};
	struct storscan *s;
	struct stors_free f;
	char path[1200], what[300], longrel[4200];
	unsigned long long photos0;
	size_t i;

	use_root("delete");
	file("photos/a.jpg", 200, 0);
	file("screenshots/s.png", 210, 0);
	file("photos/sub/deep.jpg", 230, 0);
	file("music/Album/song.mp3", 240, 0);
	file("videos/v.mp4", 250, 0);
	file("books/b.epub", 260, 0);
	file("other.bin", 270, 0);
	file("overlays/o.bin", 280, 0);
	file("bios/bios.bin", 300, 0);
	file("system/x.cfg", 310, 0);
	file("roms/nes/a.nes", 320, 0);
	file("saves/nes/a.srm", 330, 0);
	file("apps/myapp/run", 340, 0);
	file("appdata/myapp/data", 350, 0);
	snprintf(path, sizeof(path), "%s/photos/link.jpg", root);
	if (symlink("../bios/bios.bin", path))
		perror("symlink");
	snprintf(path, sizeof(path), "%s/photos/ldir", root);
	if (symlink("../bios", path))
		perror("symlink");
	snprintf(path, sizeof(path), "%s/photos/fifo.jpg", root);
	if (mkfifo(path, 0644))
		perror("mkfifo");
	/* a photo whose path is longer than an item holds (191 bytes) */
	{
		char rel[400];

		snprintf(rel, sizeof(rel), "photos/%0200d.jpg", 5);
		file(rel, 220, 0);
	}
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("delete: scan");
		storscan_close(s);
		return;
	}
	photos0 = storscan_cats(s)[STORS_PHOTOS].bytes;

	for (i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
		int r0 = storscan_delete_item(s, refused[i].cat, refused[i].rel,
					      1, &f);
		int r1 = storscan_delete_item(s, refused[i].cat, refused[i].rel,
					      0, &f);

		snprintf(what, sizeof(what), "delete refused: %s (\"%s\")",
			 refused[i].why, refused[i].rel);
		ck_ok(what, r0 == -1 && r1 == -1 && f.files == 0 &&
		      f.bytes == 0);
	}
	memset(longrel, 'p', sizeof(longrel) - 1);
	memcpy(longrel, "photos/", 7);
	longrel[sizeof(longrel) - 1] = 0;
	ck_ok("delete refused: a path longer than PATH_MAX",
	      storscan_delete_item(s, STORS_PHOTOS, longrel, 0, &f) == -1);
	ck_ok("delete refused: no scanner",
	      storscan_delete_item(NULL, STORS_PHOTOS, "photos/a.jpg", 0,
				   &f) == -1);
	for (i = 0; i < sizeof(kept) / sizeof(kept[0]); i++) {
		snprintf(what, sizeof(what), "still there after the refusals: %s",
			 kept[i]);
		ck_ok(what, exists(kept[i]));
	}
	ck_ok("the linked BIOS file is still there, the link too",
	      exists("bios/bios.bin") && exists("photos/link.jpg"));

	/* a dry run counts and touches nothing; the delete removes */
	ck_ok("dry run of photos/a.jpg: counted, kept",
	      storscan_delete_item(s, STORS_PHOTOS, "photos/a.jpg", 1, &f) == 0 &&
	      f.files == 1 && f.bytes == 200 && exists("photos/a.jpg"));
	ck_ok("delete of photos/a.jpg: gone, 200 bytes freed",
	      storscan_delete_item(s, STORS_PHOTOS, "photos/a.jpg", 0, &f) == 0 &&
	      f.files == 1 && f.bytes == 200 && !exists("photos/a.jpg"));
	ck_ok("a second delete of it is refused (not there)",
	      storscan_delete_item(s, STORS_PHOTOS, "photos/a.jpg", 0, &f) == -1);
	for (i = 0; i < sizeof(allowed) / sizeof(allowed[0]); i++) {
		int r = storscan_delete_item(s, allowed[i].cat, allowed[i].rel, 0,
					     &f);

		snprintf(what, sizeof(what), "delete of %s: gone, %zu bytes",
			 allowed[i].rel, allowed[i].bytes);
		ck_ok(what, r == 0 && f.bytes == allowed[i].bytes &&
		      !exists(allowed[i].rel));
	}
	/* the scan's numbers follow */
	if (scan(s, 1000000) == 0)
		eq("delete: Photos after the deletes, rescanned",
		   storscan_cats(s)[STORS_PHOTOS].bytes,
		   photos0 - 200 - 210 - 230);
	/* the long name: listed, marked cut, so never deleted from the list */
	{
		int k, cut = 0, n = storscan_nitems(s, STORS_PHOTOS);

		for (k = 0; k < n; k++)
			cut += storscan_item(s, STORS_PHOTOS, k)->cut;
		ck_ok("a path longer than the list's is listed, marked cut",
		      n == 1 && cut == 1);
	}
	{
		struct storscan *c = storscan_open(root);

		ck_ok("the cut mark comes back from the cache",
		      c && storscan_load_cache(c) &&
		      storscan_nitems(c, STORS_PHOTOS) == 1 &&
		      storscan_item(c, STORS_PHOTOS, 0)->cut == 1);
		storscan_close(c);
	}
	storscan_close(s);
}

/* the game row of the folder <name> of the system <sys> */
static const struct stors_game *find_in(const struct storscan *s,
					const char *sys, const char *name)
{
	int i;

	for (i = 0; i < storscan_ngames(s); i++) {
		const struct stors_game *g = storscan_game(s, i);

		if (!strcmp(g->sys, sys) && !strcmp(g->name, name))
			return g;
	}
	return NULL;
}

/* the saves of games in folders of their system's (x7-launch gives each a
 * folder: saves/.folders/<system>/<folder>/..., and saves-child/ likewise):
 * the row of a folder (a game of its own, or a category) has all the files
 * below it, whatever they are called; two folders of one name in two
 * systems have their own; the saves of a top-level game stay where they
 * were; delete takes the folder's files and no other */
static void test_nested(void)
{
	static const char *const mine[] = {
		"saves/.folders/psx/MGS/MGS.srm",
		"saves/.folders/psx/MGS/MGS.state",
		"saves/.folders/psx/MGS/MGS.state1.png",
	};
	const struct stors_game *mgs, *cat, *scat, *top;
	struct stors_game mg;
	struct storscan *s;
	struct stors_free f;
	size_t i;
	int mi;

	use_root("nested");
	/* a folder that is one game, a category, the same name in another
	 * system, a top-level game */
	file("roms/psx/MGS/MGS.cue", 10, 0);
	file("roms/psx/MGS/MGS.bin", 1000, 0);
	file("roms/psx/Cat/a.cue", 10, 0);
	file("roms/psx/Cat/a.bin", 400, 0);
	file("roms/psx/Cat/Sub/b.cue", 10, 0);
	file("roms/snes/Cat/x.sfc", 500, 0);
	file("roms/psx/Top.cue", 10, 0);
	file("saves/.folders/psx/MGS/MGS.srm", 100, 0);
	file("saves/.folders/psx/MGS/MGS.state", 200, 10);
	file("saves/.folders/psx/MGS/MGS.state1.png", 20, 10);
	/* x7-launch's own marker (the old saves were copied once): no save */
	file("saves/.folders/psx/MGS/.x7-copied.MGS", 1, 0);
	file("saves/.folders/psx/MGS/.x7-copy.99", 4, 0);	/* and its temporary copy */
	file("saves/MGS/.x7-hidden", 3, 0);	/* a dotted file of the old layout */
	file("saves/.folders/psx/Cat/Sub/b.srm", 50, 0);
	file("saves/.folders/psx/Cat/a.state2", 70, 20);
	file("saves/.folders/snes/Cat/x.srm", 30, 0);
	file("saves/.folders/psx/lost/y.srm", 7, 0);
	file("saves/psx/Top.srm", 60, 0);
	file("saves/MGS/MGS.srm", 5, 0);	/* the layout of before */
	file("saves-child/.folders/psx/MGS/MGS.srm", 11, 0);
	file("saves-child/.folders/psx/MGS/MGS.state3", 13, 30);
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("nested: scan");
		storscan_close(s);
		return;
	}
	mgs = find_in(s, "psx", "MGS");
	cat = find_in(s, "psx", "Cat");
	scat = find_in(s, "snes", "Cat");
	top = find_game(s, "Top");
	if (!mgs || !cat || !scat || !top) {
		fail("nested: the games");
		storscan_close(s);
		return;
	}
	ck_ok("nested: a one-game folder has its saves and states (the picture "
	      "is the state's, not a state)",
	      mgs->saves == 2 && mgs->save_bytes == 100 + 5 &&
	      mgs->states == 1 && mgs->state_bytes == 220);
	ck_ok("nested: a category has the saves of every game below it",
	      cat->saves == 1 && cat->save_bytes == 50 && cat->states == 1 &&
	      cat->state_bytes == 70);
	ck_ok("nested: the folder of the same name in another system is "
	      "another game's",
	      scat->saves == 1 && scat->save_bytes == 30 && scat->states == 0);
	ck_ok("nested: a top-level game's saves are where they were",
	      top->saves == 1 && top->save_bytes == 60);
	ck_ok("nested: child mode's copies, the same way",
	      mgs->child_saves == 1 && mgs->child_save_bytes == 11 &&
	      mgs->child_states == 1 && mgs->child_state_bytes == 13 &&
	      cat->child_saves == 0);
	eq("nested: every file is counted once, those of no game too",
	   storscan_saves_bytes(s) + storscan_states_bytes(s),
	   100 + 5 + 200 + 20 + 50 + 70 + 30 + 7 + 60 + 1 + 4 + 3);
	mi = (int)(mgs - storscan_game(s, 0));
	ck_ok("nested: a child file's game is found",
	      storscan_child_game_of(s, "saves-child/.folders/psx/MGS/MGS.srm")
	      == mi &&
	      storscan_child_game_of(s, "saves-child/.folders/snes/MGS/a.srm")
	      == -1);
	/* delete the saves of the folder of MGS: its files, not the snes
	 * folder's, not the child's, not a top-level game's */
	mg = *mgs;
	ck_ok("nested: a dry run counts the folder's saves",
	      storscan_delete_game_saves(s, &mg, STORS_DEL_SAVES, 1, &f) == 0 &&
	      f.files == 2 && f.bytes == 105);
	ck_ok("nested: delete takes the folder's saves and the old layout's",
	      storscan_delete_game_saves(s, &mg, STORS_DEL_SAVES |
					 STORS_DEL_STATES, 0, &f) == 0 &&
	      f.files == 4);
	for (i = 0; i < sizeof(mine) / sizeof(mine[0]); i++)
		ck_ok(mine[i], !exists(mine[i]));
	ck_ok("nested: the copy marker is no save: not counted, not deleted",
	      exists("saves/.folders/psx/MGS/.x7-copied.MGS") &&
	      exists("saves/.folders/psx/MGS/.x7-copy.99") &&
	      exists("saves/MGS/.x7-hidden"));
	ck_ok("nested: the other folders' saves and the child's stay",
	      exists("saves/.folders/psx/Cat/a.state2") &&
	      exists("saves/.folders/snes/Cat/x.srm") &&
	      exists("saves/psx/Top.srm") &&
	      exists("saves-child/.folders/psx/MGS/MGS.srm"));
	ck_ok("nested: the child's, with the flag",
	      storscan_delete_game_saves(s, &mg, STORS_DEL_CHILD |
					 STORS_DEL_SAVES | STORS_DEL_STATES, 0,
					 &f) == 0 && f.files == 2 &&
	      !exists("saves-child/.folders/psx/MGS/MGS.srm") &&
	      exists("saves/.folders/psx/Cat/Sub/b.srm"));
	storscan_close(s);

	/* a link in the way is not followed */
	use_root("nestedlink");
	file("roms/psx/MGS/MGS.cue", 10, 0);
	file("outside/MGS/MGS.srm", 9, 0);
	{
		char path[1200];

		snprintf(path, sizeof(path), "%s/saves/.folders", root);
		mkdirs(path);
		snprintf(path, sizeof(path), "%s/saves/.folders/psx", root);
		if (symlink("../../outside", path))
			perror("symlink");
	}
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("nested link: scan");
		storscan_close(s);
		return;
	}
	mgs = find_in(s, "psx", "MGS");
	ck_ok("nested link: a link is not followed: no saves for the game",
	      mgs && mgs->saves == 0);
	if (mgs) {
		mg = *mgs;
		ck_ok("nested link: delete does not follow it either",
		      storscan_delete_game_saves(s, &mg, STORS_DEL_SAVES, 0,
						 &f) == 0 && f.files == 0 &&
		      exists("outside/MGS/MGS.srm"));
	}
	storscan_close(s);
}

/* RetroArch makes a folder with the core's name in the one it is given, and
 * the saves are in there: a game's own, as if they were right in its folder.
 * Not those in a folder with the name of one of the game's own sub-folders
 * (the cores' folders can be turned off), nor what is further down */
static void test_core_folders(void)
{
	static const char *const go[] = {
		"saves/.folders/psx/FF7/PCSX-ReMIPSed/FF7.srm",
		"saves/.folders/psx/FF7/PCSX-ReMIPSed/FF7.state1",
		"saves/.cores/pcsx_rearmed/.folders/psx/FF7/PCSX-ReARMed/FF7.srm",
		"saves/FF7/PCSX-ReMIPSed/FF7.srm",
	};
	static const char *const stay[] = {
		"saves/.folders/psx/FF7/PCSX-ReMIPSed/Other.srm",
		"saves/.folders/psx/FF7/PCSX-ReMIPSed/.x7-copied.FF7",
		"saves/.folders/psx/FF7/Extra/FF7.srm",
		"saves/.folders/psx/FF7/Gone/PCSX-ReMIPSed/FF7.srm",
		"saves/psx/PCSX-ReMIPSed/Top.srm",
	};
	const struct stors_game *g;
	struct stors_game gg;
	struct storscan *s;
	struct stors_free f;
	size_t i;

	use_root("corefolders");
	file("roms/psx/FF7/FF7.m3u", 10, 0);
	file("roms/psx/FF7/Extra/readme.txt", 10, 0);
	file("roms/psx/Top.cue", 10, 0);
	for (i = 0; i < sizeof(go) / sizeof(go[0]); i++)
		file(go[i], 100, 0);
	for (i = 0; i < sizeof(stay) / sizeof(stay[0]); i++)
		file(stay[i], 1000, 0);
	s = storscan_open(root);
	g = s && !scan(s, 1000000) ? find_game(s, "Top") : NULL;
	ck_ok("core folders: a top-level game's save, one folder down",
	      g && g->saves == 1 && g->save_bytes == 1000);
	if (g) {
		gg = *g;
		ck_ok("core folders: its delete takes it",
		      storscan_delete_game_saves(s, &gg, STORS_DEL_SAVES, 1,
						 &f) == 0 && f.files == 1);
	}
	g = g ? find_in(s, "psx", "FF7") : NULL;
	if (!g) {
		fail("core folders: scan");
		storscan_close(s);
		return;
	}
	gg = *g;
	gg.start = "FF7.m3u";
	ck_ok("core folders: a folder game's delete takes its saves in them, "
	      "and counts what it leaves",
	      storscan_delete_game_saves(s, &gg, STORS_DEL_SAVES |
					 STORS_DEL_STATES, 0, &f) == 0 &&
	      f.files == 4 && f.bytes == 400 && f.kept == 3);
	for (i = 0; i < sizeof(go) / sizeof(go[0]); i++)
		ck_ok(go[i], !exists(go[i]));
	for (i = 0; i < sizeof(stay) / sizeof(stay[0]); i++)
		ck_ok(stay[i], exists(stay[i]));
	storscan_close(s);
}

/* "states" is PCSX4All's folder of save states (saves/psx/states/), and it
 * can be the name of a game's folder or of a category too. What is in one of
 * those is a state only when it is called like one: a battery save is counted
 * as a save, and neither "keep the newest" nor "Delete its save states" takes
 * it */
static void test_states_name(void)
{
	const struct stors_game *g;
	struct stors_game gg;
	struct storscan *s;
	struct stors_free f;

	use_root("statesname");
	file("roms/snes/states/Game.smc", 500, 0);
	file("roms/gb/states/a.gb", 10, 0);
	file("roms/gb/states/b.gb", 10, 0);
	file("saves/.folders/snes/states/Game.srm", 100, 5);
	file("saves/.folders/snes/states/Game.state1", 200, 10);
	file("saves/.folders/snes/states/Game.state2", 300, 20);
	file("saves/.folders/gb/states/a.srm", 8, 1);
	file("saves/.folders/gb/states/a.state", 9, 2);
	file("saves/.cores/mgba/.folders/gb/states/a.srm", 16, 1);
	file("saves/.cores/mgba/.folders/gb/states/a.state", 17, 2);
	file("saves/psx/states/SLUS01234.1.sav", 600, 20);
	file("saves/psx/states/SLUS01234.2.sav", 700, 30);
	file("saves/psx/memcards/SLUS01234.1.mcr", 128, 1);
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("states name: scan");
		storscan_close(s);
		return;
	}
	g = find_in(s, "snes", "states");
	ck_ok("states name: a battery save there is a save",
	      g && g->saves == 1 && g->save_bytes == 100 && g->states == 2 &&
	      g->state_bytes == 500);
	eq("states name: all battery saves and memory cards",
	   storscan_saves_bytes(s), 100 + 8 + 16 + 128);
	eq("states name: all states, PCSX4All's too",
	   storscan_states_bytes(s), 200 + 300 + 9 + 17 + 600 + 700);
	if (!g) {
		storscan_close(s);
		return;
	}
	gg = *g;
	gg.start = "Game.smc";
	ck_ok("states name: the old states go",
	      storscan_delete_old_states(s, 1, 0, &f) == 0 && f.files == 2 &&
	      f.bytes == 200 + 600 &&
	      !exists("saves/.folders/snes/states/Game.state1") &&
	      !exists("saves/psx/states/SLUS01234.1.sav"));
	ck_ok("states name: and no battery save with them",
	      exists("saves/.folders/snes/states/Game.srm") &&
	      exists("saves/.folders/gb/states/a.srm") &&
	      exists("saves/.folders/gb/states/a.state") &&
	      exists("saves/.cores/mgba/.folders/gb/states/a.srm") &&
	      exists("saves/.cores/mgba/.folders/gb/states/a.state"));
	ck_ok("states name: Delete its save states leaves the battery save",
	      storscan_delete_game_saves(s, &gg, STORS_DEL_STATES, 0,
					 &f) == 0 && f.files == 1 &&
	      !exists("saves/.folders/snes/states/Game.state2") &&
	      exists("saves/.folders/snes/states/Game.srm"));
	storscan_close(s);
}

/* a system's second emulators (saves/.cores/<emulator>/, and saves-child/
 * likewise, laid out as saves/ is): their files are the game's by the same
 * rules, counted and deleted with the first emulator's; "keep the newest"
 * keeps those of each emulator */
static void test_cores(void)
{
	static const char *const mario[] = {
		"saves/snes/Mario.srm", "saves/snes/Mario.state",
		"saves/.cores/snes9x2010/snes/Mario.srm",
		"saves/.cores/snes9x2010/snes/Mario.state99",
		"saves/.cores/snes9x2010/snes/Mario.state99.png",
		"saves/.cores/snes9x2002/SNES/Mario.state1",
	};
	static const char *const others[] = {
		"saves/.cores/snes9x2010/snes/Zelda.srm",
		"saves/.cores/snes9x2010/snes/.x7-copied.Mario",
		"saves/.cores/snes9x2010/snes/.x7-copy",
		"saves/.cores/snes9x2010/gba/Mario.srm",
		"saves/.cores/snes9x2010/.folders/snes/RPG/Mario.srm",
		"saves/.cores/Mario.srm", "saves/.cores/snes9x2010/Mario.srm",
		"saves-child/.cores/snes9x2010/snes/Mario.srm",
	};
	const struct stors_game *g, *rpg;
	struct stors_game mg, rg;
	struct storscan *s;
	struct stors_free f;
	size_t i;
	int bad = 0;

	use_root("cores");
	file("roms/snes/Mario.smc", 100, 0);
	file("roms/snes/Zelda.smc", 100, 0);
	file("roms/snes/RPG/a.smc", 100, 0);
	file("roms/snes/RPG/Mario.smc", 100, 0);
	file("roms/snes/RPG/Sub/b.smc", 100, 0);
	file("roms/gba/Mario.gba", 100, 0);
	for (i = 0; i < sizeof(mario) / sizeof(mario[0]); i++)
		file(mario[i], (size_t)1 << i, 10 + (time_t)i);
	for (i = 0; i < sizeof(others) / sizeof(others[0]); i++)
		file(others[i], 1000, 5);
	file("saves/.cores/snes9x2010/.folders/snes/RPG/a.state", 200, 5);
	file("saves/.cores/snes9x2010/.folders/snes/RPG/Sub/b.srm", 300, 5);
	file("saves-child/.cores/snes9x2010/snes/Mario.state3", 7, 5);
	file("saves-child/.cores/snes9x2010/.folders/snes/RPG/a.srm", 8, 5);
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("cores: scan");
		storscan_close(s);
		return;
	}
	g = find_in(s, "snes", "Mario");
	rpg = find_in(s, "snes", "RPG");
	if (!g || !rpg) {
		fail("cores: the games");
		storscan_close(s);
		return;
	}
	ck_ok("cores: a game has the saves and states of all its emulators",
	      g->saves == 2 && g->save_bytes == 1 + 4 &&
	      g->states == 3 && g->state_bytes == 2 + 8 + 16 + 32);
	ck_ok("cores: ... in child mode too",
	      g->child_saves == 1 && g->child_save_bytes == 1000 &&
	      g->child_states == 1 && g->child_state_bytes == 7);
	ck_ok("cores: ... and a sub-folder's games",
	      rpg->saves == 2 && rpg->save_bytes == 1300 &&
	      rpg->states == 1 && rpg->state_bytes == 200 &&
	      rpg->child_saves == 1 && rpg->child_save_bytes == 8);
	eq("cores: every file is counted once",
	   storscan_saves_bytes(s) + storscan_states_bytes(s),
	   63 + 7 * 1000 + 500);
	ck_ok("cores: a child file's game is found",
	      storscan_child_game_of(s, "saves-child/.cores/snes9x2010/snes/"
				     "Mario.state3") ==
	      (int)(g - storscan_game(s, 0)) &&
	      storscan_child_game_of(s, "saves-child/.cores/snes9x2010/"
				     ".folders/snes/RPG/a.srm") ==
	      (int)(rpg - storscan_game(s, 0)) &&
	      storscan_child_game_of(s, "saves-child/.cores/Mario.srm") == -1);

	mg = *g;
	rg = *rpg;
	/* one state of each emulator stays, whichever is newer */
	ck_ok("cores: keeping the newest state counts for each emulator",
	      storscan_delete_old_states(s, 1, 0, &f) == 0 && f.files == 0 &&
	      exists("saves/snes/Mario.state"));
	ck_ok("cores: a dry run counts them all",
	      storscan_delete_game_saves(s, &mg, STORS_DEL_SAVES |
					 STORS_DEL_STATES, 1, &f) == 0 &&
	      f.files == 6 && f.bytes == 63);
	ck_ok("cores: the saves alone",
	      storscan_delete_game_saves(s, &mg, STORS_DEL_SAVES, 0, &f) == 0 &&
	      f.files == 2 && !exists(mario[0]) && exists(mario[1]) &&
	      !exists(mario[2]) && exists(mario[3]) && exists(mario[5]));
	ck_ok("cores: then the states",
	      storscan_delete_game_saves(s, &mg, STORS_DEL_STATES, 0, &f) == 0 &&
	      f.files == 4);
	for (i = 0; i < sizeof(mario) / sizeof(mario[0]); i++)
		bad += exists(mario[i]);
	ck_ok("cores: ... nothing of the game's is left", !bad);
	for (i = 0; i < sizeof(others) / sizeof(others[0]); i++)
		bad += !exists(others[i]);
	ck_ok("cores: ... and nothing else went: other games, a folder's, the "
	      "child's, x7-launch's marker", !bad);
	ck_ok("cores: the child's, with the flag",
	      storscan_delete_game_saves(s, &mg, STORS_DEL_CHILD |
					 STORS_DEL_SAVES | STORS_DEL_STATES, 0,
					 &f) == 0 && f.files == 2 &&
	      !exists(others[7]) && exists("saves-child/.cores/snes9x2010/"
					   ".folders/snes/RPG/a.srm"));
	/* a folder's: with the file that starts it known, that game's alone */
	rg.start = "a.smc";
	ck_ok("cores: a sub-folder's game: its own state, not the next game's "
	      "save nor a deeper folder's",
	      storscan_delete_game_saves(s, &rg, STORS_DEL_SAVES |
					 STORS_DEL_STATES, 0, &f) == 0 &&
	      !exists("saves/.cores/snes9x2010/.folders/snes/RPG/a.state") &&
	      exists(others[4]) &&
	      exists("saves/.cores/snes9x2010/.folders/snes/RPG/Sub/b.srm"));
	storscan_close(s);

	/* a link in the way is not followed; .cores as a file is no error */
	use_root("coreslink");
	file("roms/snes/Mario.smc", 10, 0);
	file("outside/snes/Mario.srm", 9, 0);
	file("saves-child/.cores", 3, 0);
	{
		char path[1200];

		snprintf(path, sizeof(path), "%s/saves/.cores", root);
		mkdirs(path);
		snprintf(path, sizeof(path), "%s/saves/.cores/x", root);
		if (symlink("../../outside", path))
			perror("symlink");
	}
	s = storscan_open(root);
	if (!s || scan(s, 1000000) || !(g = find_game(s, "Mario"))) {
		fail("cores link: scan");
		storscan_close(s);
		return;
	}
	mg = *g;
	ck_ok("cores link: not followed",
	      g->saves == 0 &&
	      storscan_delete_game_saves(s, &mg, STORS_DEL_SAVES, 0, &f) == 0 &&
	      f.files == 0 && exists("outside/snes/Mario.srm") &&
	      storscan_delete_game_saves(s, &mg, STORS_DEL_SAVES |
					 STORS_DEL_CHILD, 0, &f) == 0);
	storscan_close(s);

	/* the folder's name in capitals (a card put back from a PC) */
	use_root("corescase");
	file("roms/snes/Mario.smc", 10, 0);
	file("roms/snes/RPG/RPG.smc", 10, 0);
	file("saves/.CORES/snes9x2010/snes/Mario.srm", 9, 0);
	file("saves/.CORES/snes9x2010/gba/Mario.srm", 5, 0);
	file("saves/.FOLDERS/snes/RPG/RPG.srm", 3, 0);
	file("saves/.CORES/snes9x2010/.FOLDERS/snes/RPG/RPG.srm", 4, 0);
	s = storscan_open(root);
	if (!s || scan(s, 1000000) || !(g = find_game(s, "Mario"))) {
		fail("cores in capitals: scan");
		storscan_close(s);
		return;
	}
	mg = *g;
	ck_ok("cores in capitals: counted and deleted with the game",
	      g->saves == 1 &&
	      storscan_delete_game_saves(s, &mg, STORS_DEL_SAVES, 0, &f) == 0 &&
	      f.files == 1 &&
	      !exists("saves/.CORES/snes9x2010/snes/Mario.srm") &&
	      exists("saves/.CORES/snes9x2010/gba/Mario.srm"));
	g = find_game(s, "RPG");
	if (g)
		mg = *g;
	ck_ok("folders in capitals: the same",
	      g && g->saves == 2 &&
	      storscan_delete_game_saves(s, &mg, STORS_DEL_SAVES, 0, &f) == 0 &&
	      f.files == 2 && !exists("saves/.FOLDERS/snes/RPG/RPG.srm"));
	storscan_close(s);
}

/* child mode's saves (saves-child/, docs/SECURITY.md 6.2): given to their
 * games apart from the parent's, listed per game, deleted one by one, per
 * game and all at once; never the parent's, never through a link */
/* a PICO-8 cart that is a picture and a PocketStation program in a card image
 * are games in their own system's folder, and only there */
static void test_there_games(void)
{
	const struct stors_game *g;
	struct storscan *s;

	use_root("there");
	file("roms/pico8/Celeste.p8.png", 10, 0);
	file("roms/pico8/cover.png", 1, 0);
	file("roms/pocketstation/Chocobo.mcd", 20, 0);
	file("roms/pocketstation/card.mcr", 1, 0);
	file("roms/gb/z.mcd", 1, 0);
	file("roms/gb/y.p8.png", 1, 0);
	file("saves/pocketstation/Chocobo.srm", 5, 0);
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("there: scan");
		storscan_close(s);
		return;
	}
	g = find_in(s, "pocketstation", "Chocobo");
	ck_ok("a .mcd in roms/pocketstation is a game, with its save",
	      g && g->game_bytes == 20 && g->save_bytes == 5);
	ck_ok("a .p8.png in roms/pico8 is one, other pictures and cards aren't",
	      storscan_ngames(s) == 2);
	storscan_close(s);
}

static void test_child(void)
{
	static const struct {
		const char *rel, *why;
	} refused[] = {
		{ "saves/snes/mario.srm", "the parent's save" },
		{ "Saves/snes/mario.srm", "the parent's, another case" },
		{ "saves-child", "the folder itself" },
		{ "saves-child/snes", "a folder in it" },
		{ "saves-child/../saves/snes/mario.srm", "climbs out" },
		{ "saves-child/snes/link.srm", "a link to the parent's save" },
		{ "saves-child/ldir/snes/mario.srm", "through a linked folder" },
		{ "roms/snes/mario.smc", "a game" },
		{ "bios/bios.bin", "a BIOS file" },
	};
	struct stors_cfile v[8];
	const struct stors_game *mario, *zelda;
	struct storscan *s;
	struct stors_free f;
	struct stors_game mg;
	char path[1200], what[300];
	size_t i;
	int n, mi;

	use_root("child");
	file("roms/snes/mario.smc", 100, 0);
	file("roms/snes/zelda.smc", 100, 0);
	file("bios/bios.bin", 300, 0);
	file("saves/snes/mario.srm", 330, 0);
	file("saves/snes/mario.state1", 340, 0);
	file("saves-child/snes/mario.srm", 30, 0);
	file("saves-child/snes/mario.state1", 40, 1000);
	file("saves-child/snes/mario.state1.png", 5, 1000);
	file("saves-child/snes/mario.state10", 50, 3000);
	file("saves-child/snes/mario.state2", 60, 2000);
	file("saves-child/snes/zelda.srm", 70, 0);
	file("saves-child/screenshots/mario-260101-101010.png", 80, 0);
	file("saves-child/snes/other.srm", 90, 0);
	snprintf(path, sizeof(path), "%s/saves-child/snes/link.srm", root);
	if (symlink("../../saves/snes/mario.srm", path))
		perror("symlink");
	snprintf(path, sizeof(path), "%s/saves-child/ldir", root);
	if (symlink("../saves", path))
		perror("symlink");
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("child: scan");
		storscan_close(s);
		return;
	}
	mario = find_game(s, "mario");
	zelda = find_game(s, "zelda");
	if (!mario || !zelda) {
		fail("child: the games");
		storscan_close(s);
		return;
	}
	mg = *mario;
	eq("child: every file of saves-child/ counted (links not)",
	   storscan_child_bytes(s), 30 + 40 + 5 + 50 + 60 + 70 + 80 + 90);
	eq("child: its files", storscan_child_files(s), 8);
	eq("child: Saves holds both trees", storscan_cats(s)[STORS_SAVES].bytes,
	   330 + 340 + 425);
	ck_ok("child: mario's child copies apart from the parent's",
	      mario->child_saves == 1 && mario->child_save_bytes == 30 &&
	      mario->child_states == 3 && mario->child_state_bytes == 155 &&
	      mario->saves == 1 && mario->save_bytes == 330 &&
	      mario->states == 1 && mario->state_bytes == 340);
	ck_ok("child: zelda's child save, no parent's",
	      zelda->child_saves == 1 && zelda->child_save_bytes == 70 &&
	      zelda->saves == 0 && zelda->child_states == 0);
	eq("child: the parent's totals leave the child's out",
	   storscan_saves_bytes(s) + storscan_states_bytes(s), 330 + 340);

	/* the per-game list: the save, then the states newest first, a
	 * state's picture in its state */
	n = storscan_child_game_files(s, mario, v, 8);
	ck_ok("child: mario's files, the save then the states newest first",
	      n == 4 && !v[0].state && !strcmp(v[0].it.path,
					       "saves-child/snes/mario.srm") &&
	      v[1].state && !strcmp(v[1].it.path,
				    "saves-child/snes/mario.state10") &&
	      !strcmp(v[2].it.path, "saves-child/snes/mario.state2") &&
	      !strcmp(v[3].it.path, "saves-child/snes/mario.state1") &&
	      v[3].it.bytes == 45 && v[1].it.bytes == 50);
	ck_ok("child: a list of 2 says 4 were found, fills 2",
	      storscan_child_game_files(s, mario, v, 2) == 4);
	mi = (int)(mario - storscan_game(s, 0));
	ck_ok("child: a child state's game is found by its name",
	      storscan_child_game_of(s, "saves-child/snes/mario.state10") ==
	      mi && storscan_child_game_of(s, "saves-child/snes/other.srm") ==
	      -1 && storscan_child_game_of(s, "saves/snes/mario.srm") == -1);

	for (i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
		int r0 = storscan_delete_item(s, STORS_SAVES, refused[i].rel, 1,
					      &f);
		int r1 = storscan_delete_item(s, STORS_SAVES, refused[i].rel, 0,
					      &f);

		snprintf(what, sizeof(what), "child: delete refused: %s (\"%s\")",
			 refused[i].why, refused[i].rel);
		ck_ok(what, r0 == -1 && r1 == -1 && f.files == 0);
	}
	ck_ok("child: the link's target and the link stay",
	      exists("saves/snes/mario.srm") &&
	      exists("saves-child/snes/link.srm"));

	/* one state: it and its picture */
	ck_ok("child: one state deleted with its picture, 45 bytes",
	      storscan_delete_item(s, STORS_SAVES,
				   "saves-child/snes/mario.state1", 0, &f) == 0 &&
	      f.files == 1 && f.bytes == 45 &&
	      !exists("saves-child/snes/mario.state1") &&
	      !exists("saves-child/snes/mario.state1.png") &&
	      exists("saves/snes/mario.state1"));
	/* the game's child states: counted, then gone; the parent's stay */
	ck_ok("child: mario's child states, a dry run: 2 files, 110 bytes",
	      storscan_delete_game_saves(s, &mg, STORS_DEL_CHILD |
					 STORS_DEL_STATES, 1, &f) == 0 &&
	      f.files == 2 && f.bytes == 110 &&
	      exists("saves-child/snes/mario.state10"));
	ck_ok("child: mario's child states deleted, the parent's state stays",
	      storscan_delete_game_saves(s, &mg, STORS_DEL_CHILD |
					 STORS_DEL_STATES, 0, &f) == 0 &&
	      f.files == 2 && !exists("saves-child/snes/mario.state10") &&
	      !exists("saves-child/snes/mario.state2") &&
	      exists("saves/snes/mario.state1") &&
	      exists("saves-child/snes/mario.srm"));
	/* the game's own delete of its saves (as "Delete the game, saves
	 * and states"): the parent's only, the child's stay */
	ck_ok("child: the parent's saves and states deleted, the child's stay",
	      storscan_delete_game_saves(s, &mg, STORS_DEL_SAVES |
					 STORS_DEL_STATES, 0, &f) == 0 &&
	      f.files == 2 && !exists("saves/snes/mario.srm") &&
	      !exists("saves/snes/mario.state1") &&
	      exists("saves-child/snes/mario.srm"));
	file("saves/snes/mario.srm", 330, 0);	/* the link's target again */

	/* all of it: every file, the folders in it once empty, the folder
	 * itself kept; links neither followed nor removed */
	ck_ok("child: all of it, a dry run: 4 files, 270 bytes",
	      storscan_delete_child_all(s, 1, &f) == 0 && f.files == 4 &&
	      f.bytes == 30 + 70 + 80 + 90 &&
	      exists("saves-child/snes/zelda.srm"));
	ck_ok("child: all of it deleted",
	      storscan_delete_child_all(s, 0, &f) == 0 && f.files == 4 &&
	      !exists("saves-child/snes/mario.srm") &&
	      !exists("saves-child/snes/zelda.srm") &&
	      !exists("saves-child/snes/other.srm") &&
	      !exists("saves-child/screenshots/mario-260101-101010.png"));
	ck_ok("child: the folder stays, an emptied folder in it goes",
	      exists("saves-child") && !exists("saves-child/screenshots"));
	ck_ok("child: the links stay, and what they point at",
	      exists("saves-child/snes/link.srm") && exists("saves-child/ldir") &&
	      exists("saves/snes/mario.srm") && exists("bios/bios.bin") &&
	      exists("roms/snes/mario.smc"));
	if (scan(s, 1000000) == 0)
		eq("child: rescanned, nothing of child mode's left",
		   storscan_child_bytes(s), 0);
	storscan_close(s);

	/* saves-child/ itself a link (to the parent's saves): nothing */
	use_root("childlink");
	file("roms/snes/mario.smc", 100, 0);
	file("saves/snes/mario.srm", 330, 0);
	snprintf(path, sizeof(path), "%s/saves-child", root);
	if (symlink("saves", path))
		perror("symlink");
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("child link: scan");
		storscan_close(s);
		return;
	}
	mario = find_game(s, "mario");
	ck_ok("child link: not counted as child mode's",
	      storscan_child_bytes(s) == 0 && mario && mario->child_saves == 0);
	ck_ok("child link: \"Delete all\" refused, the parent's save stays",
	      storscan_delete_child_all(s, 1, &f) == -1 &&
	      storscan_delete_child_all(s, 0, &f) == -1 &&
	      exists("saves/snes/mario.srm"));
	ck_ok("child link: a file through it refused",
	      storscan_delete_item(s, STORS_SAVES, "saves-child/snes/mario.srm",
				   0, &f) == -1 && exists("saves/snes/mario.srm"));
	ck_ok("child link: a game's child saves through it: none",
	      mario && storscan_delete_game_saves(s, mario, STORS_DEL_CHILD |
						  STORS_DEL_SAVES, 0, &f) == 0 &&
	      f.files == 0 && exists("saves/snes/mario.srm") &&
	      storscan_child_game_files(s, mario, v, 8) == 0);
	storscan_close(s);
}

/* a plain file directly on X7DATA named like a category belongs to no
 * category: the known-name skip is only for the category's directory */
static void test_named_root_files(void)
{
	static const char *const names[] = {
		"roms", "saves", "saves-child", "screenshots", "photos",
		"music", "videos", "books", "bios", "system",
	};
	const int nn = (int)(sizeof(names) / sizeof(names[0]));
	unsigned long long want = 0;
	struct storscan *s;
	const struct stors_cat *c;
	int i;

	use_root("namedfiles");
	for (i = 0; i < nn; i++) {
		char rel[64];

		snprintf(rel, sizeof(rel), "%s", names[i]);
		file(rel, 101 + (unsigned)i, 0);
		want += 101 + (unsigned)i;
	}
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("a root file named like a category: scan");
		storscan_close(s);
		return;
	}
	c = storscan_cats(s);
	eq("a root file named like a category counts in Other",
	   c[STORS_OTHER].bytes, want);
	ck_ok("and is listed in Other", storscan_nitems(s, STORS_OTHER) == nn);
	storscan_close(s);
}

/* folders a PC made with other cases: never Other's, never deletable */
static void test_case_aliases(void)
{
	static const char *const refused[] = {
		"Roms/nes/a.nes", "ROMS/nes/a.nes", "Saves-Child/nes/a.srm",
		"SAVES/nes/a.srm", "Apps/myapp/run", "AppData/myapp/data",
		"BIOS/bios.bin", "System/x.cfg",
	};
	struct storscan *s;
	struct stors_free f;
	char what[200];
	size_t i;
	int k, n, other = 0;

	use_root("alias");
	file("Roms/nes/a.nes", 100, 0);
	file("ROMS/nes/a.nes", 100, 0);
	file("Saves-Child/nes/a.srm", 100, 0);
	file("SAVES/nes/a.srm", 100, 0);
	file("Apps/myapp/run", 100, 0);
	file("AppData/myapp/data", 100, 0);
	file("BIOS/bios.bin", 100, 0);
	file("System/x.cfg", 100, 0);
	file("pcstuff/keep.bin", 100, 0);
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("alias: scan");
		storscan_close(s);
		return;
	}
	/* Other lists pcstuff/ and the app folders (shown, never deleted
	 * from here), nothing under a system folder in any case */
	n = storscan_nitems(s, STORS_OTHER);
	for (k = 0; k < n; k++) {
		const char *p = storscan_item(s, STORS_OTHER, k)->path;

		other += !strncasecmp(p, "roms/", 5) ||
			 !strncasecmp(p, "saves", 5) ||
			 !strncasecmp(p, "bios/", 5) ||
			 !strncasecmp(p, "system/", 7);
	}
	ck_ok("a folder named like the system's in another case is not Other",
	      n == 3 && other == 0);
	for (i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
		snprintf(what, sizeof(what), "delete refused as Other: %s",
			 refused[i]);
		ck_ok(what, storscan_delete_item(s, STORS_OTHER, refused[i], 0,
						 &f) == -1 && exists(refused[i]));
	}
	ck_ok("a PC folder of no one's stays deletable as Other",
	      storscan_delete_item(s, STORS_OTHER, "pcstuff/keep.bin", 1,
				   &f) == 0);
	{
		/* no longer than a list item holds whole: 190 is, 191 not */
		char rel[200];

		memset(rel, 'p', sizeof(rel));
		memcpy(rel, "pcstuff/", 8);
		rel[191] = 0;
		ck_ok("delete refused: a 191-byte path (a list item's is cut "
		      "there)", storscan_delete_item(s, STORS_OTHER, rel, 1,
						     &f) == -1);
	}
	storscan_close(s);
}

/* On FAT (as root, with mkfs.vfat and a loop device): a folder's 8.3
 * name is the folder itself under another name. Made as Saves-Child, its
 * short name SAVES-~1 matches no name of the list; the folder itself
 * must be refused all the same. */
static void test_vfat_alias(void)
{
	char img[700], mnt[700], cmd[2200], sub[800];
	struct storscan *s;
	struct stors_free f;
	struct stat st;
	int fd;

	if (geteuid() != 0 || access("/usr/sbin/mkfs.vfat", X_OK)) {
		printf("SKIP: the FAT alias test (needs root and mkfs.vfat)\n");
		return;
	}
	snprintf(img, sizeof(img), "%s/x7storscan-%d/fat.img", tmp_base(),
		 (int)getpid());
	snprintf(mnt, sizeof(mnt), "%s/x7storscan-%d/fat", tmp_base(),
		 (int)getpid());
	mkdirs(mnt);
	fd = open(img, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0 || ftruncate(fd, 16 << 20)) {
		fail("vfat: image");
		return;
	}
	close(fd);
	snprintf(cmd, sizeof(cmd), "mkfs.vfat -n X7DATA '%s' >/dev/null && "
		 "mount -o loop,uid=0,gid=0 '%s' '%s'", img, img, mnt);
	if (system(cmd)) {
		printf("SKIP: the FAT alias test (no loop mount here)\n");
		return;
	}
	snprintf(sub, sizeof(sub), "%s/Saves-Child/nes", mnt);
	mkdirs(sub);
	snprintf(sub, sizeof(sub), "%s/Saves-Child/nes/a.srm", mnt);
	fd = open(sub, O_WRONLY | O_CREAT, 0644);
	if (fd >= 0) {
		if (write(fd, "save", 4) != 4)
			perror("write");
		close(fd);
	}
	snprintf(sub, sizeof(sub), "%s/other.bin", mnt);
	fd = open(sub, O_WRONLY | O_CREAT, 0644);
	if (fd >= 0)
		close(fd);
	snprintf(sub, sizeof(sub), "%s/SAVES-~1/nes/a.srm", mnt);
	if (stat(sub, &st)) {
		printf("SKIP: the FAT alias test (no 8.3 name SAVES-~1)\n");
	} else {
		s = storscan_open(mnt);
		ck_ok("FAT: SAVES-~1, Saves-Child's 8.3 name, refused as Other",
		      s && storscan_delete_item(s, STORS_OTHER,
						"SAVES-~1/nes/a.srm", 0, &f) == -1 &&
		      stat(sub, &st) == 0);
		ck_ok("FAT: saves-child in lower case, refused as Other",
		      s && storscan_delete_item(s, STORS_OTHER,
						"saves-child/nes/a.srm", 0, &f) == -1);
		storscan_close(s);
	}
	snprintf(cmd, sizeof(cmd), "umount '%s'", mnt);
	if (system(cmd))
		fail("vfat: umount");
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

/* a delete takes only what can be shown to be the chosen game's: a folder
 * that has become one game still holds the saves of the game deleted from
 * it, and two games may share one save name */
static void test_kept(void)
{
	const struct stors_game *g;
	struct stors_game c;
	struct storscan *s;
	struct stors_free f;

	use_root("kept");
	file("system/x7-settings.cfg", 1, 0);	/* the cache's folder */
	/* snes/RPG/ had a.sfc and b.sfc, a was deleted (its saves stay) */
	file("roms/snes/RPG/b.sfc", 5000, 0);
	file("saves/.folders/snes/RPG/a.srm", 10, 0);
	file("saves/.folders/snes/RPG/a.state", 11, 0);
	file("saves/.folders/snes/RPG/b.srm", 12, 0);
	file("saves/.folders/snes/RPG/b.state1", 13, 0);
	file("saves/RPG/b.srm", 14, 0);	/* the layout of before */
	file("saves/RPG/a.srm", 15, 0);
	/* one save name, two games */
	file("roms/snes/Zelda.sfc", 100, 0);
	file("roms/snes/Zelda.zip", 100, 0);
	file("saves/snes/Zelda.srm", 20, 0);
	file("saves/snes/Zelda.state", 21, 0);
	/* a soft patch and a read-me have rows, but are no games */
	file("roms/snes/Hack.sfc", 100, 0);
	file("roms/snes/Hack.ips", 5, 0);
	file("roms/snes/Hack.md", 5, 0);
	file("saves/snes/Hack.srm", 22, 0);
	/* one folder name, two systems: saves/Same/ is both's */
	file("roms/snes/Same/g.sfc", 100, 0);
	file("roms/gb/Same/h.gb", 100, 0);
	file("saves/Same/Same.srm", 30, 0);
	file("saves/Same/g.srm", 31, 0);
	file("saves/.folders/snes/Same/g.srm", 32, 0);
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("kept: scan");
		storscan_close(s);
		return;
	}
	/* rows read back from the cache carry no start, whatever the memory
	 * they are read into held (here: a load over dirtied rows) */
	{
		struct storscan *c2 = storscan_open(root);
		int i, clean = c2 && storscan_load_cache(c2) == 1 &&
			       storscan_ngames(c2) > 0;

		for (i = 0; clean && i < storscan_ngames(c2); i++)
			((struct stors_game *)storscan_game(c2, i))->start =
				"stale";
		clean = clean && storscan_load_cache(c2) == 1;
		for (i = 0; clean && i < storscan_ngames(c2); i++)
			clean = !storscan_game(c2, i)->start;
		ck_ok("kept: a cached row has no start", clean);
		storscan_close(c2);
	}
	g = find_in(s, "snes", "RPG");
	if (!g) {
		fail("kept: the folder");
		storscan_close(s);
		return;
	}
	c = *g;
	c.start = "b.sfc";
	ck_ok("kept: a folder of one game: the dry run counts its saves only",
	      storscan_delete_game_saves(s, &c, STORS_DEL_SAVES |
					 STORS_DEL_STATES, 1, &f) == 0 &&
	      f.files == 3 && f.bytes == 12 + 13 + 14 && f.kept == 2);
	ck_ok("kept: its states only: the other game's state stays",
	      storscan_delete_game_saves(s, &c, STORS_DEL_STATES, 0, &f) == 0 &&
	      f.files == 1 && f.kept == 1 &&
	      exists("saves/.folders/snes/RPG/a.state") &&
	      !exists("saves/.folders/snes/RPG/b.state1"));
	ck_ok("kept: all of its saves, never the deleted game's",
	      storscan_delete_game_saves(s, &c, STORS_DEL_SAVES |
					 STORS_DEL_STATES, 0, &f) == 0 &&
	      exists("saves/.folders/snes/RPG/a.srm") &&
	      exists("saves/.folders/snes/RPG/a.state") &&
	      exists("saves/RPG/a.srm") &&
	      !exists("saves/.folders/snes/RPG/b.srm") &&
	      !exists("saves/RPG/b.srm"));
	g = find_game(s, "Zelda");
	if (g) {
		c = *g;
		c.start = NULL;
	}
	ck_ok("kept: a save name two games share stays, and is said",
	      g && storscan_delete_game_saves(s, &c, STORS_DEL_SAVES |
					      STORS_DEL_STATES, 0, &f) == 0 &&
	      f.files == 0 && f.kept == 2 &&
	      exists("saves/snes/Zelda.srm") &&
	      exists("saves/snes/Zelda.state"));
	{
		int i;

		g = NULL;
		for (i = 0; i < storscan_ngames(s); i++)
			if (!strcmp(storscan_game(s, i)->file,
				    "roms/snes/Hack.sfc"))
				g = storscan_game(s, i);
		if (g)
			c = *g;
		ck_ok("kept: a patch or a read-me of the game's name shares "
		      "nothing",
		      g && storscan_delete_game_saves(s, &c, STORS_DEL_SAVES,
						      0, &f) == 0 &&
		      f.files == 1 && f.kept == 0 &&
		      !exists("saves/snes/Hack.srm"));
	}
	g = find_in(s, "snes", "Same");
	if (g) {
		c = *g;
		c.start = "g.sfc";
	}
	ck_ok("kept: saves/<folder>/ of two systems' folders stays, each one's "
	      "own goes",
	      g && storscan_delete_game_saves(s, &c, STORS_DEL_SAVES, 0,
					      &f) == 0 &&
	      f.files == 1 && f.kept == 2 &&
	      exists("saves/Same/Same.srm") && exists("saves/Same/g.srm") &&
	      !exists("saves/.folders/snes/Same/g.srm"));
	/* the twin is gone from the card: nothing shares the name any more */
	{
		char path[700];

		snprintf(path, sizeof(path), "%s/roms/snes/Zelda.zip", root);
		unlink(path);
		snprintf(path, sizeof(path), "%s/roms/snes/Zelda.sfc", root);
		g = find_game(s, "Zelda");
		if (g) {
			c = *g;
			c.start = NULL;
			if (!strcmp(c.file, "roms/snes/Zelda.zip"))
				unlink(path), file("roms/snes/Zelda.zip", 1, 0);
		}
		ck_ok("kept: a twin gone from the card holds nothing back",
		      g && storscan_delete_game_saves(s, &c, STORS_DEL_SAVES,
						      0, &f) == 0 &&
		      f.files == 1 && f.kept == 0 &&
		      !exists("saves/snes/Zelda.srm"));
	}
	storscan_close(s);
}

/* the row of the file or folder <file>, its start as the panel would set it */
static int row_of(struct storscan *s, const char *file, const char *start,
		  struct stors_game *c)
{
	int i;

	for (i = 0; i < storscan_ngames(s); i++)
		if (!strcmp(storscan_game(s, i)->file, file)) {
			*c = *storscan_game(s, i);
			c->start = start;
			return 1;
		}
	return 0;
}

/* what other_game() cannot see in the scan's rows, and what is below or
 * beside a folder game but not its own */
static void test_twins(void)
{
	struct stors_game c;
	struct storscan *s;
	struct stors_free f;
	int all = STORS_DEL_SAVES | STORS_DEL_STATES;

	use_root("twins");
	/* snes/RPG/Hacks/Zelda.sfc was deleted, its saves kept */
	file("roms/snes/RPG/Zelda.sfc", 100, 0);
	file("saves/.folders/snes/RPG/Snes9x 2005/Zelda.srm", 10, 0);
	file("saves/.folders/snes/RPG/Hacks/Snes9x 2005/Zelda.srm", 11, 0);
	file("saves/.folders/snes/RPG/Hacks/Snes9x 2005/Zelda.state", 12, 0);
	file("saves/.folders/snes/RPG/Hacks/Snes9x 2005/Zelda.state.png", 12, 0);
	/* snes/Act/Act.sfc was deleted, its saves kept */
	file("roms/snes/Act/b.sfc", 100, 0);
	file("saves/Act/Act.srm", 13, 0);
	file("saves/Act/b.srm", 14, 0);
	file("saves/.folders/snes/Act/Act.srm", 15, 0);
	/* same-stem disc images a playlist takes the rows of: an image the
	 * walk meets before the playlist still gets one (readdir's order), so
	 * there are many and one without is picked. Five playlists of the
	 * one list, and the first read takes the rows: a single one could
	 * be listed after all twenty images (1 time in 21), five all but
	 * never are (1 in 53,000). One is written before the images and
	 * four after, so a listing by age, either way, has one first */
	{
		char m3u[400] = "";
		int i;

		for (i = 0; i < 20; i++)
			snprintf(m3u + strlen(m3u), sizeof(m3u) - strlen(m3u),
				 "T%d.iso\n", i);
		sheet("roms/psx/Discs0.m3u", m3u, strlen(m3u));
		for (i = 0; i < 20; i++) {
			char path[64];

			snprintf(path, sizeof(path), "roms/psx/T%d.pbp", i);
			file(path, 100, 0);
			snprintf(path, sizeof(path), "roms/psx/T%d.iso", i);
			file(path, 100, 0);
			snprintf(path, sizeof(path), "saves/psx/T%d.srm", i);
			file(path, 16, 0);
		}
		for (i = 1; i < 5; i++) {
			char path[64];

			snprintf(path, sizeof(path), "roms/psx/Discs%d.m3u", i);
			sheet(path, m3u, strlen(m3u));
		}
	}
	/* the game's own disc files are not another game */
	sheet("roms/psx/Own.m3u", "Own.cue\n",
	      strlen("Own.cue\n"));
	sheet("roms/psx/Own.cue", "FILE \"Own.bin\" BINARY\n",
	      strlen("FILE \"Own.bin\" BINARY\n"));
	file("roms/psx/Own.bin", 100, 0);
	file("roms/psx/Own.sbi", 5, 0);
	file("saves/psx/Own.srm", 17, 0);
	sheet("roms/psx/Trk.cue", "FILE \"Trk.bin\" BINARY\n", 24);
	file("roms/psx/Trk.bin", 100, 0);
	file("roms/psx/Trk.sbi", 5, 0);
	file("saves/psx/Trk.srm", 24, 0);
	sheet("roms/psx/Dot.cue", "\xef\xbb\xbf" "FILE \".\\Dot.bin\" BINARY\n",
	      29);
	file("roms/psx/Dot.bin", 100, 0);
	file("saves/psx/Dot.srm", 25, 0);
	sheet("roms/psx/Iso.cue", "FILE \"Iso.iso\" BINARY\n", 23);
	file("roms/psx/Iso.iso", 100, 0);
	file("saves/psx/Iso.srm", 28, 0);
	sheet("roms/psx/Bom.cue", "\xef\xbb\xbf" "FILE \"Bom.bin\" BINARY\n",
	      27);
	file("roms/psx/Bom.bin", 100, 0);
	file("saves/psx/Bom.srm", 29, 0);
	sheet("roms/psx/Shr.cue", "FILE \"Shr.bin\" BINARY\n", 23);
	sheet("roms/psx/Oth.cue", "FILE \"Shr.bin\" BINARY\n", 23);
	file("roms/psx/Shr.bin", 100, 0);
	file("saves/psx/Shr.srm", 30, 0);
	/* a folder game whose .cue still names its track's old name */
	sheet("roms/psx/Ren/Ren.cue", "FILE \"Old.bin\" BINARY\n", 23);
	file("roms/psx/Ren/Ren.bin", 100, 0);
	file("saves/.folders/psx/Ren/Ren.srm", 31, 0);
	/* another sheet names an image of the deleted game's name: Games
	 * lists that image */
	sheet("roms/psx/Two.cue", "FILE \"Two.bin\" BINARY\n", 23);
	sheet("roms/psx/Oti.cue", "FILE \"Two.iso\" BINARY\n", 23);
	file("roms/psx/Two.bin", 100, 0);
	file("roms/psx/Two.iso", 100, 0);
	file("saves/psx/Two.srm", 32, 0);
	/* a line Games' delete does not read as a FILE line */
	sheet("roms/psx/Rel.cue", "./FILE \"Rel.bin\" BINARY\n", 25);
	file("roms/psx/Rel.bin", 100, 0);
	file("saves/psx/Rel.srm", 33, 0);
	sheet("roms/psx/Bare.cue", "REM nothing\n", 12);
	file("roms/psx/Bare.bin", 100, 0);
	file("saves/psx/Bare.srm", 26, 0);
	sheet("roms/psx/Multi/Multi.m3u", "./Multi.ccd\n", 12);
	file("roms/psx/Multi/Multi.ccd", 100, 0);
	file("roms/psx/Multi/Multi.img", 100, 0);
	file("roms/psx/Multi/Multi.sub", 10, 0);
	file("saves/.folders/psx/Multi/Multi.srm", 27, 0);
	sheet("roms/psx/Solo/Solo.cue", "FILE \"Solo.bin\" BINARY\n",
	      strlen("FILE \"Solo.bin\" BINARY\n"));
	file("roms/psx/Solo/Solo.bin", 100, 0);
	file("saves/.folders/psx/Solo/Solo.srm", 18, 0);
	file("saves/Solo/Solo.srm", 19, 0);
	/* added since the scan */
	file("roms/snes/Late.sfc", 100, 0);
	file("saves/snes/Late.srm", 20, 0);
	file("roms/snes/Deep/d.sfc", 100, 0);
	file("saves/.folders/snes/Deep/d.srm", 21, 0);
	file("roms/snes/Two/t.sfc", 100, 0);
	file("saves/Two/t.srm", 22, 0);
	s = storscan_open(root);
	if (!s || scan(s, 1000000)) {
		fail("twins: scan");
		storscan_close(s);
		return;
	}
	ck_ok("twins: a folder game's saves are not those below its core's "
	      "folder",
	      row_of(s, "roms/snes/RPG", "Zelda.sfc", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 1 && f.kept == 2 &&
	      !exists("saves/.folders/snes/RPG/Snes9x 2005/Zelda.srm") &&
	      exists("saves/.folders/snes/RPG/Hacks/Snes9x 2005/Zelda.srm") &&
	      exists("saves/.folders/snes/RPG/Hacks/Snes9x 2005/Zelda.state"));
	ck_ok("twins: a folder game with a known start: never the folder's "
	      "name",
	      row_of(s, "roms/snes/Act", "b.sfc", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 1 && exists("saves/Act/Act.srm") &&
	      exists("saves/.folders/snes/Act/Act.srm") &&
	      !exists("saves/Act/b.srm"));
	{
		char pbp[64], iso[64], name[32];
		int i, found = 0;

		for (i = 0; i < 20 && !found; i++) {
			snprintf(iso, sizeof(iso), "roms/psx/T%d.iso", i);
			snprintf(name, sizeof(name), "T%d.pbp", i);
			snprintf(pbp, sizeof(pbp), "roms/psx/%s", name);
			found = !row_of(s, iso, NULL, &c) &&
				row_of(s, pbp, name, &c);
		}
		ck_ok("twins: a same-stem image without a row keeps the saves",
		      found &&
		      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
		      f.files == 0 && f.kept == 1);
	}
	ck_ok("twins: a delete of a top-level playlist takes no disc: a "
	      "same-stem one is another game",
	      row_of(s, "roms/psx/Own.m3u", "Own.m3u", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 0 && f.kept == 1);
	ck_ok("twins: a cue's own track and sidecar are not another game",
	      row_of(s, "roms/psx/Trk.cue", "Trk.cue", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 1 && f.kept == 0);
	/* the game stays: what its sheet names is hidden with it, no game */
	ck_ok("twins: the game stays: a track named with .\\ is its own",
	      row_of(s, "roms/psx/Dot.cue", "Dot.cue", &c) &&
	      storscan_delete_game_saves(s, &c, all, 1, &f) == 0 &&
	      f.files == 1 && f.kept == 0);
	ck_ok("twins: an image its cue names is listed by itself: its saves "
	      "stay",
	      row_of(s, "roms/psx/Iso.cue", "Iso.cue", &c) &&
	      storscan_delete_game_saves(s, &c, all, 1, &f) == 0 &&
	      f.files == 0 && f.kept == 1);
	/* the game goes: what Games' delete does not take stays on the card
	 * (games.c's track_add(): a bare name of a track's kind), a game of
	 * its own from then on. The count before is the count after */
	{
		static const char *const n[] = { "Dot", "Iso", "Shr", "Two",
						 "Rel" };
		/* Shr.bin stays too, but another sheet names it: no game */
		static const unsigned goes[] = { 0, 0, 1, 0, 0 };
		int gone = all | STORS_DEL_GONE, i;

		for (i = 0; i < 5; i++) {
			char rel[64], cue[32], path[700], msg[100];
			int ok;

			snprintf(cue, sizeof(cue), "%s.cue", n[i]);
			snprintf(rel, sizeof(rel), "roms/psx/%s", cue);
			ok = row_of(s, rel, cue, &c) &&
			     storscan_delete_game_saves(s, &c, gone, 1,
							&f) == 0 &&
			     f.files == goes[i] && f.kept == 1 - goes[i];
			snprintf(path, sizeof(path), "%s/%s", root, rel);
			unlink(path);
			snprintf(msg, sizeof(msg), "twins: %s's game gone: "
				 "counted and deleted the same", n[i]);
			ck_ok(msg, ok &&
			      storscan_delete_game_saves(s, &c, gone, 0,
							 &f) == 0 &&
			      f.files == goes[i] && f.kept == 1 - goes[i]);
		}
	}
	{
		char path[700];
		int gone = all | STORS_DEL_GONE, ok;

		ok = row_of(s, "roms/psx/Ren", "Ren.cue", &c) &&
		     storscan_delete_game_saves(s, &c, gone, 1, &f) == 0 &&
		     f.files == 1 && f.kept == 0;
		ck_ok("twins: a folder that goes whole holds no other game", ok);
		snprintf(path, sizeof(path), "%s/roms/psx/Ren/Ren.cue", root);
		unlink(path);
		snprintf(path, sizeof(path), "%s/roms/psx/Ren/Ren.bin", root);
		unlink(path);
		snprintf(path, sizeof(path), "%s/roms/psx/Ren", root);
		rmdir(path);
		ck_ok("twins: and the delete takes what was counted",
		      ok &&
		      storscan_delete_game_saves(s, &c, gone, 0, &f) == 0 &&
		      f.files == 1 && f.kept == 0);
	}
	ck_ok("twins: a byte order mark hides no track",
	      row_of(s, "roms/psx/Bom.cue", "Bom.cue", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 1 && f.kept == 0);
	ck_ok("twins: a track the cue does not name stays on the card: "
	      "another game",
	      row_of(s, "roms/psx/Bare.cue", "Bare.cue", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 0 && f.kept == 1);
	ck_ok("twins: a folder game's playlist of a ccd, its image its own",
	      row_of(s, "roms/psx/Multi", "Multi.m3u", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 1 && f.kept == 0);
	ck_ok("twins: nor a folder game's",
	      row_of(s, "roms/psx/Solo", "Solo.cue", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 2 && f.kept == 0);
	file("roms/snes/Late.zip", 100, 0);
	ck_ok("twins: a file added since the scan keeps the saves",
	      row_of(s, "roms/snes/Late.sfc", "Late.sfc", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 0 && f.kept == 1 && exists("saves/snes/Late.srm"));
	file("roms/snes/Deep/d.zip", 100, 0);
	ck_ok("twins: in the game's folder too",
	      row_of(s, "roms/snes/Deep", "d.sfc", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 0 && f.kept == 1);
	file("roms/gb/Two/t.gb", 100, 0);
	ck_ok("twins: and in another system's folder of the name",
	      row_of(s, "roms/snes/Two", "t.sfc", &c) &&
	      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
	      f.files == 0 && f.kept == 1 && exists("saves/Two/t.srm"));
	/* a folder that cannot be listed (not as root: it can) */
	if (geteuid()) {
		char path[700];

		file("roms/gb/x.gb", 1, 0);
		file("saves/snes/Late2.srm", 23, 0);
		snprintf(path, sizeof(path), "%s/roms/snes", root);
		chmod(path, 0300);
		ck_ok("twins: a folder that cannot be read keeps the saves",
		      row_of(s, "roms/snes/Late.sfc", "Late.sfc", &c) &&
		      storscan_delete_game_saves(s, &c, all, 0, &f) == 0 &&
		      f.files == 0 && exists("saves/snes/Late.srm"));
		chmod(path, 0755);
	}
	storscan_close(s);
}

/* the card going away part-way: after card_left more removals every
 * listing, look and removal fails as on a dead card (the Makefile's
 * -Wl,--wrap) */
static int card_left = -1;	/* -1: it stays */
static const char *lstat_bad;	/* a path ending so cannot be looked at */
static int lstat_skip;		/* ...after this many looks at it */
static int lstat_err = EIO;	/* ...and this is why */

DIR *__real_opendir(const char *path);
DIR *__wrap_opendir(const char *path);
struct dirent *__real_readdir(DIR *d);
struct dirent *__wrap_readdir(DIR *d);
int __real_lstat(const char *path, struct stat *st);
int __wrap_lstat(const char *path, struct stat *st);
int __real_unlink(const char *path);
int __wrap_unlink(const char *path);

DIR *__wrap_opendir(const char *path)
{
	if (!card_left) {
		errno = EIO;
		return NULL;
	}
	return __real_opendir(path);
}

struct dirent *__wrap_readdir(DIR *d)
{
	if (!card_left) {
		errno = EIO;
		return NULL;
	}
	return __real_readdir(d);
}

int __wrap_lstat(const char *path, struct stat *st)
{
	size_t l = strlen(path), n = lstat_bad ? strlen(lstat_bad) : 0;

	if (!card_left || (n && l >= n && !strcmp(path + l - n, lstat_bad) &&
			   lstat_skip-- <= 0)) {
		errno = card_left ? lstat_err : EIO;
		return -1;
	}
	return __real_lstat(path, st);
}

int __wrap_unlink(const char *path)
{
	if (!card_left) {
		errno = EIO;
		return -1;
	}
	if (card_left > 0)
		card_left--;
	return __real_unlink(path);
}

/* a delete the card leaves in the middle of is a failure, and counts only
 * what was removed */
static void test_card_gone(void)
{
	struct stors_game c, fc;
	struct storscan *s;
	struct stors_free f;
	int all = STORS_DEL_SAVES | STORS_DEL_STATES, rc;

	use_root("gone");
	file("roms/snes/Gone.sfc", 100, 0);
	file("saves/snes/Gone.srm", 10, 0);
	file("saves/snes/Gone.state", 10, 1);
	file("saves/snes/Gone.state1", 10, 2);
	file("saves/snes/Gone.state2", 10, 3);
	file("roms/snes/Dir/g.sfc", 100, 0);
	file("saves/.folders/snes/Dir/g.srm", 10, 0);
	file("saves-child/snes/a.srm", 10, 0);
	file("saves-child/snes/b.srm", 10, 0);
	file("system/retroarch/cache/a.tmp", 10, 0);
	file("system/retroarch/cache/b.tmp", 10, 0);
	s = storscan_open(root);
	if (!s || scan(s, 1000000) ||
	    !row_of(s, "roms/snes/Gone.sfc", "Gone.sfc", &c) ||
	    !row_of(s, "roms/snes/Dir", "g.sfc", &fc)) {
		fail("gone: scan");
		storscan_close(s);
		return;
	}
	card_left = 0;
	rc = storscan_delete_game_saves(s, &c, all, 0, &f);
	card_left = -1;
	ck_ok("gone: before a game's delete: a failure, nothing counted",
	      rc == -1 && f.files == 0 && f.bytes == 0);
	card_left = 0;
	rc = storscan_delete_game_saves(s, &fc, all, 0, &f);
	card_left = -1;
	ck_ok("gone: before a folder game's: the same",
	      rc == -1 && f.files == 0);
	card_left = 1;
	rc = storscan_delete_game_saves(s, &c, all, 0, &f);
	card_left = -1;
	ck_ok("gone: in the middle of a game's delete: a failure, one file "
	      "counted",
	      rc == -1 && f.files == 1 && f.bytes == 10);
	lstat_bad = "/saves/.folders/snes/Dir";
	rc = storscan_delete_game_saves(s, &fc, all, 1, &f);
	ck_ok("gone: a game's save folder that cannot be looked at: a failure",
	      rc == -1);
	lstat_bad = NULL;
	card_left = 0;
	rc = storscan_delete_old_states(s, 0, 0, &f);
	card_left = -1;
	ck_ok("gone: before the old states' delete: a failure",
	      rc == -1 && f.files == 0);
	card_left = 1;
	rc = storscan_delete_old_states(s, 0, 0, &f);
	card_left = -1;
	ck_ok("gone: in the middle of it: one counted",
	      rc == -1 && f.files == 1 && f.bytes == 10);
	card_left = 1;
	rc = storscan_delete_child_all(s, 0, &f);
	card_left = -1;
	ck_ok("gone: in the middle of all child mode saves: the same",
	      rc == -1 && f.files == 1 && f.bytes == 10);
	card_left = 0;
	rc = storscan_clear_cache(s, 0, &f);
	card_left = -1;
	ck_ok("gone: before clearing the cache: a failure",
	      rc == -1 && f.files == 0);
	card_left = 1;
	rc = storscan_clear_cache(s, 0, &f);
	card_left = -1;
	ck_ok("gone: in the middle of clearing the cache: the same",
	      rc == -1 && f.files == 1 && f.bytes == 10);
	storscan_close(s);
}

/* an emptied folder of the cache that will not go is said */
static void test_rmdir(void)
{
	struct storscan *s;
	struct stors_free f;
	char path[700];

	use_root("rmdir");
	file("system/retroarch/cache/empty/a", 1, 0);
	snprintf(path, sizeof(path), "%s/system/retroarch/cache/empty/a", root);
	unlink(path);
	snprintf(path, sizeof(path), "%s/system/retroarch/cache", root);
	chmod(path, 0555);
	s = storscan_open(root);
	ck_ok("rmdir: a folder that cannot be removed is a failure",
	      s && storscan_clear_cache(s, 0, &f) == -1);
	chmod(path, 0755);
	ck_ok("rmdir: and with it removable, none",
	      s && storscan_clear_cache(s, 0, &f) == 0);
	storscan_close(s);
}

/* an old state's picture that cannot be looked for is not "no picture" */
static void test_thumb_gone(void)
{
	struct storscan *s;
	struct stors_free f;
	int rc;

	use_root("thumbgone");
	file("saves/snes/Th.state1", 10, 1);
	file("saves/snes/Th.state1.png", 5, 1);
	s = storscan_open(root);
	/* the walk looks at it first, then the delete */
	lstat_bad = "/saves/snes/Th.state1.png";
	lstat_skip = 1;
	rc = s ? storscan_delete_old_states(s, 0, 0, &f) : 0;
	lstat_bad = NULL;
	ck_ok("thumb: a picture that cannot be looked for: a failure, the "
	      "state alone counted",
	      rc == -1 && f.files == 1 && f.bytes == 10);
	storscan_close(s);
	/* a name ".png" does not fit on: there can be no picture. (The
	 * list holds no path that long today, so the answer is injected) */
	file("saves/snes/Th.state2", 10, 1);
	s = storscan_open(root);
	lstat_bad = "/saves/snes/Th.state2.png";
	lstat_skip = 0;
	lstat_err = ENAMETOOLONG;
	rc = s ? storscan_delete_old_states(s, 0, 0, &f) : -1;
	lstat_bad = NULL;
	lstat_err = EIO;
	ck_ok("thumb: a name too long for a picture: no failure",
	      rc == 0 && f.files == 1 && f.bytes == 10);
	storscan_close(s);
}

/* a name of STORS_KEY_MAX bytes or more has no key in a row: the card is
 * still asked for the very name. fmt takes the stem */
static const char *long_path(const char *fmt, const char *stem)
{
	static char p[4][400];
	static int i;

	i = (i + 1) % 4;
	snprintf(p[i], sizeof(p[i]), fmt, stem);
	return p[i];
}

static int dry_and_real(struct storscan *s, const struct stors_game *c,
			int what, const char *gone, unsigned files,
			unsigned kept);

/* the folder game roms/nes/snes, started by <stem>.nes, and another game of
 * the name at twin (a path with %s for other): the save stays. late: the
 * other game comes after the scan, so only the card's own check knows it */
static void long_twin(const char *msg, const char *dir, const char *stem,
		      const char *twin, const char *other, int late)
{
	int all = STORS_DEL_SAVES | STORS_DEL_STATES, ok;
	struct stors_game c;
	struct storscan *s;
	char start[300];

	snprintf(start, sizeof(start), "%s.nes", stem);
	use_root(dir);
	file(long_path("roms/nes/snes/%s.nes", stem), 100, 0);
	if (!late)
		file(long_path(twin, other), 100, 0);
	file(long_path("saves/snes/%s.srm", stem), 10, 0);
	s = storscan_open(root);
	ok = s && !scan(s, 1000000) &&
	     row_of(s, "roms/nes/snes", start, &c);
	if (late)
		file(long_path(twin, other), 100, 0);
	ck_ok(msg, ok && dry_and_real(s, &c, all, NULL, 0, 1) &&
		   exists(long_path("saves/snes/%s.srm", stem)));
	storscan_close(s);
}

static void test_long_twins(void)
{
	char a[256], b[256];
	int i;

	for (i = 0; i < 150; i++) {
		a[i] = i % 2 ? 'n' : 'N';
		b[i] = i % 2 ? 'N' : 'n';
	}
	a[150] = b[150] = 0;
	long_twin("long: names that differ only in case share the save",
		  "long-case", a, "roms/snes/%s.smc", b, 0);
	/* 255 bytes with the extension: no name of a file is longer */
	memset(a, 'n', 251);
	a[251] = 0;
	long_twin("long 251: the longest name: the shared save stays",
		  "long-max", a, "roms/snes/%s.smc", a, 0);
	a[150] = 0;
	long_twin("long: a twin in another system's folder of that name keeps "
		  "the save", "long-sub", a, "roms/gb/snes/%s.gb", a, 1);
}

/* what a dry run counts is what the delete then removes and keeps */
static int dry_and_real(struct storscan *s, const struct stors_game *c,
			int what, const char *gone, unsigned files,
			unsigned kept)
{
	struct stors_free f;
	int ok = storscan_delete_game_saves(s, c, what, 1, &f) == 0 &&
		 f.files == files && f.kept == kept;
	char path[900];

	if (gone) {
		snprintf(path, sizeof(path), "%s/%s", root, gone);
		unlink(path);
		snprintf(path, sizeof(path), "%s/roms/nes/snes", root);
		rmdir(path);
	}
	return storscan_delete_game_saves(s, c, what, 0, &f) == 0 &&
	       f.files == files && f.kept == kept && ok;
}

static void test_long_start(void)
{
	static const int lens[] = { 127, 128, 129, 150 };
	int all = STORS_DEL_SAVES | STORS_DEL_STATES, i, twin;

	for (i = 0; i < 4; i++) {
		char n[256], start[300], msg[160], dir[32];
		struct stors_game c, p;
		struct storscan *s;
		struct stors_free f;
		int len = lens[i], ok;
		const char *nes = "roms/nes/snes/%s.nes";
		const char *srm = "saves/snes/%s.srm";
		const char *state = "saves/snes/%s.state1";
		const char *child = "saves-child/snes/%s.srm";
		const char *nest = "saves/.folders/nes/snes/%s.srm";

		memset(n, 'n', (size_t)len);
		n[len] = 0;
		snprintf(start, sizeof(start), "%s.nes", n);
		/* twin 1: a SNES game saves under the same name */
		for (twin = 1; twin >= 0; twin--) {
			snprintf(dir, sizeof(dir), "long%d-%d", len, twin);
			use_root(dir);
			file(long_path(nes, n), 100, 0);
			if (twin)
				file(long_path("roms/snes/%s.smc", n), 100, 0);
			file(long_path(srm, n), 10, 0);
			file(long_path(state, n), 10, 1);
			file(long_path(child, n), 10, 0);
			file(long_path(nest, n), 10, 0);
			s = storscan_open(root);
			if (!s || scan(s, 1000000) ||
			    !row_of(s, "roms/nes/snes", start, &c)) {
				fail("long: scan");
				storscan_close(s);
				return;
			}
			/* the states alone: the game stays */
			ok = storscan_delete_game_saves(s, &c,
					STORS_DEL_STATES, 1, &f) == 0 &&
			     f.files == (unsigned)!twin &&
			     f.kept == (unsigned)twin;
			snprintf(msg, sizeof(msg), "long %d%s: its states "
				 "alone", len, twin ? " shared" : "");
			ck_ok(msg, ok);
			ok = dry_and_real(s, &c, all | STORS_DEL_CHILD, NULL,
					  !twin, twin);
			snprintf(msg, sizeof(msg), "long %d%s: child mode's "
				 "save", len, twin ? " shared" : "");
			ck_ok(msg, ok && exists(long_path(child, n)) == twin);
			ok = dry_and_real(s, &c, all | STORS_DEL_GONE,
					  long_path(nes, n), twin ? 1 : 3,
					  twin ? 2 : 0);
			snprintf(msg, sizeof(msg), "long %d%s: the folder "
				 "game with its saves", len,
				 twin ? " shared" : "");
			ck_ok(msg, ok && !exists(long_path(nest, n)) &&
			      exists(long_path(srm, n)) == twin &&
			      exists(long_path(state, n)) == twin);
			storscan_close(s);
		}
		/* a plain game: from STORS_KEY_MAX on it has no key, and
		 * the call says it did nothing */
		snprintf(dir, sizeof(dir), "long%d-plain", len);
		use_root(dir);
		file(long_path("roms/snes/%s.smc", n), 100, 0);
		file(long_path(srm, n), 10, 0);
		s = storscan_open(root);
		snprintf(start, sizeof(start), "roms/snes/%s.smc", n);
		/* (a path too long for a row is cut: the only row then) */
		ok = s && !scan(s, 1000000) && storscan_ngames(s) == 1;
		if (ok) {
			p = *storscan_game(s, 0);
			ok = len < STORS_KEY_MAX ?
				storscan_delete_game_saves(s, &p, all, 0,
							   &f) == 0 &&
				f.files == 1 && !exists(long_path(srm, n)) :
				storscan_delete_game_saves(s, &p, all, 0,
							   &f) == -1 &&
				f.files == 0 && exists(long_path(srm, n));
		}
		snprintf(msg, sizeof(msg), "long %d: a plain game", len);
		ck_ok(msg, ok);
		storscan_close(s);
		/* a disc names the folder's key, so the same: none */
		snprintf(dir, sizeof(dir), "long%d-disc", len);
		use_root(dir);
		file(long_path("roms/psx/Disc/%s.chd", n), 100, 0);
		file(long_path("saves/Disc/%s.srm", n), 10, 0);
		s = storscan_open(root);
		snprintf(start, sizeof(start), "%s.chd", n);
		ok = s && !scan(s, 1000000) &&
		     row_of(s, "roms/psx/Disc", start, &c) &&
		     (len < STORS_KEY_MAX ?
			dry_and_real(s, &c, all, NULL, 1, 0) &&
			!exists(long_path("saves/Disc/%s.srm", n)) :
			storscan_delete_game_saves(s, &c, all, 0, &f) == -1 &&
			f.files == 0 &&
			exists(long_path("saves/Disc/%s.srm", n)));
		snprintf(msg, sizeof(msg), "long %d: a disc folder game", len);
		ck_ok(msg, ok);
		storscan_close(s);
	}
	/* game folders of one name in two systems: the other holds the
	 * folder's saves back whatever the files are called */
	{
		char n[256], start[300];
		struct stors_game c;
		struct storscan *s;

		memset(n, 'n', 150);
		n[150] = 0;
		snprintf(start, sizeof(start), "%s.nes", n);
		use_root("long-folders");
		file(long_path("roms/nes/RPG/%s.nes", n), 100, 0);
		file(long_path("roms/snes/RPG/%s.smc", n), 100, 0);
		file(long_path("saves/RPG/%s.srm", n), 10, 0);
		s = storscan_open(root);
		ck_ok("long: two folders of one name: its save stays",
		      s && !scan(s, 1000000) &&
		      row_of(s, "roms/nes/RPG", start, &c) &&
		      dry_and_real(s, &c, all, NULL, 0, 1) &&
		      exists(long_path("saves/RPG/%s.srm", n)));
		storscan_close(s);
	}
}

/* --fat: only the FAT alias test (the Makefile runs it as root) */
int main(int argc, char **argv)
{
	snprintf(root, sizeof(root), "%s/x7storscan-%d/share", tmp_base(),
		 (int)getpid());
	if (argc > 1 && !strcmp(argv[1], "--fat")) {
		char cmd[700];

		test_vfat_alias();
		snprintf(cmd, sizeof(cmd), "rm -rf '%s/x7storscan-%d'",
			 tmp_base(), (int)getpid());
		if (system(cmd))
			fprintf(stderr, "could not remove the test trees\n");
		printf("%s\n", failures ? "FAILURES" : "all FAT tests passed");
		return failures ? 1 : 0;
	}
	make_tree();
	test_scan();
	test_cache();
	test_clear();
	test_states();
	test_empty_and_missing();
	test_step_bound();
	test_big();
	test_game_cap();
	test_unreadable();
	test_split();
	test_changed_deep();
	test_long_names();
	test_states_deep_dir();
	test_states_cap();
	test_delete();
	test_child();
	test_nested();
	test_core_folders();
	test_states_name();
	test_cores();
	test_there_games();
	test_kept();
	test_twins();
	test_card_gone();
	test_rmdir();
	test_thumb_gone();
	test_long_start();
	test_long_twins();
	test_named_root_files();
	test_case_aliases();
	{
		char cmd[700];

		snprintf(cmd, sizeof(cmd), "rm -rf '%s/x7storscan-%d'",
			 tmp_base(), (int)getpid());
		if (system(cmd))
			fprintf(stderr, "could not remove the test trees\n");
	}
	printf("%s\n", failures ? "FAILURES" : "all tests passed");
	return failures ? 1 : 0;
}
