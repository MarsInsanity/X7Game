// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * biostest - the BIOS matcher, the case-folded safe lookup, the MD5 and
 * the session cache, without the frontend and without real BIOS data.
 * Run from tests/frontend/bios.sh (ASan + UBSan).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include "../../br2-external/package/x7-frontend/src/bioscheck.h"
#include "../../br2-external/package/x7-frontend/src/biosmd5.h"
#include "../../br2-external/package/x7-frontend/src/games.h"

static const char *root;
static char sharepath[512];
static int fails;

/* the three frontend hooks bioscheck.c uses, in a unit test */
void path_of(char *dst, size_t n, const char *path)
{
	snprintf(dst, n, "%s%s", root, path);
}

long long now_ms(void)
{
	static long long tick;

	return tick += 10;
}

const struct gsystem *games_sys_folder(const char *folder)
{
	static struct gsystem g;

	memset(&g, 0, sizeof(g));
	snprintf(g.folder, sizeof(g.folder), "%s", folder);
	g.ngames = !strcmp(folder, "ts1") ? 1 : 0;
	return &g;
}

#define CK(c) do { if (!(c)) { \
	fprintf(stderr, "FAIL: %s:%d: %s\n", __FILE__, __LINE__, #c); \
	fails++; } else { printf("ok: %s\n", #c); } } while (0)

static void put(const char *rel, const char *data)
{
	char p[512];
	FILE *f;

	snprintf(p, sizeof(p), "%s/share/%s", root, rel);
	f = fopen(p, "wb");
	if (f) {
		fputs(data, f);
		fclose(f);
	}
}

/* a rewritten file of the same size must change its mtime to invalidate
 * the session cache, as it does on a card */
static void bump(const char *rel)
{
	char p[512];
	struct utimbuf t;

	snprintf(p, sizeof(p), "%s/share/%s", root, rel);
	t.actime = t.modtime = time(NULL) + 10;
	utime(p, &t);
}

static void data_file(void)
{
	char p[512], cmd[600];
	FILE *f;

	snprintf(p, sizeof(p), "%s/data.tsv", root);
	f = fopen(p, "w");
	CK(f != NULL);
	if (!f)
		return;
	fputs("# unit test data\n", f);
	fputs("ts\tTest System\tbios/a.bin\trequired\tone\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\t-\n", f);
	fputs("ts\tTest System\tbios/b.bin\trequired\tone\t"
	      "00000000000000000000000000000000\tbad digest\ttest\t-\n", f);
	fputs("ts\tTest System\tbios/c.bin\toptional\t-\t-\t"
	      "no checksum\ttest\t-\n", f);
	fputs("ts\tTest System\tbios/missing.bin\trequired\t-\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\t-\n", f);
	fputs("ts\tTest System\tbios/huge.bin\toptional\t-\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\t-\n", f);
	/* option-only: a good file here must never cover the required one */
	fputs("opt\tOption System\tbios/d.bin\trequired\t-\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\t-\n", f);
	fputs("opt\tOption System\tbios/e.bin\toption-only\t-\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\t"
	      "Used if the emulator's BIOS option is set to Option 2\n", f);
	/* region groups: one region is enough, the rest is only a note */
	fputs("reg\tRegion System\tbios/us.bin\trequired\tregion:USA\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\t-\n", f);
	fputs("reg\tRegion System\tbios/eu.bin\trequired\tregion:Europe\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\t-\n", f);
	fputs("reg\tRegion System\tbios/jp.bin\trequired\tregion:Japan\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\t-\n", f);
	/* aliases in one group: any one is enough */
	fputs("al\tAlias System\tbios/os7.u2\trequired\talias-os7\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\t-\n", f);
	fputs("al\tAlias System\tbios/coleco.rom\trequired\talias-os7\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\t-\n", f);
	/* two names of one optional "one of" group: one file to add */
	fputs("pair\tPair System\tbios/w1.bin\toptional\tpair\t-\t"
	      "no checksum\ttest\t-\n", f);
	fputs("pair\tPair System\tbios/w2.bin\toptional\tpair\t-\t"
	      "no checksum\ttest\t-\n", f);
	fclose(f);
	snprintf(cmd, sizeof(cmd), "truncate -s 20M %s/share/bios/huge.bin",
		 root);
	CK(system(cmd) == 0);
}

static void md5_vectors(void)
{
	struct md5_ctx c;
	unsigned char sum[16];
	char hex[33];

	md5_init(&c);
	md5_update(&c, "", 0);
	md5_final(&c, sum);
	md5_hex(sum, hex);
	CK(!strcmp(hex, "d41d8cd98f00b204e9800998ecf8427e"));

	md5_init(&c);
	md5_update(&c, "a", 1);
	md5_update(&c, "bc", 2);
	md5_final(&c, sum);
	md5_hex(sum, hex);
	CK(!strcmp(hex, "900150983cd24fb0d6963f7d28e17f72"));
}

int main(int argc, char **argv)
{
	struct bios b;
	struct stat st;
	char actual[256], p[512];
	int guard;

	if (argc < 2) {
		fprintf(stderr, "usage: biostest <workdir>\n");
		return 2;
	}
	root = argv[1];
	snprintf(sharepath, sizeof(sharepath), "%s/share", root);
	snprintf(p, sizeof(p), "%s/share", root);
	mkdir(root, 0755);
	mkdir(p, 0755);
	snprintf(p, sizeof(p), "%s/share/bios", root);
	mkdir(p, 0755);
	snprintf(p, sizeof(p), "%s/outside", root);
	mkdir(p, 0755);
	{
		char out[512], link[512];

		snprintf(out, sizeof(out), "%s/outside/target.bin", root);
		FILE *f = fopen(out, "wb");
		if (f) { fputs("abc", f); fclose(f); }
		snprintf(link, sizeof(link), "%s/share/bios/missing.bin", root);
		unlink(link);
		CK(symlink(out, link) == 0);
		snprintf(link, sizeof(link), "%s/share/bios/linkdir", root);
		unlink(link);
		snprintf(out, sizeof(out), "%s/outside", root);
		CK(symlink(out, link) == 0);
	}
	/* exact-name lookup refuses a link to another device/folder */
	CK(bios_find(sharepath, "bios/missing.bin", actual, &st) != 0);
	CK(bios_find(sharepath, "bios/linkdir/target.bin", actual, &st) != 0);
	CK(bios_find(sharepath, "bios/../outside/target.bin", actual, &st) != 0);
	CK(bios_find(sharepath, "/bios/a.bin", actual, &st) != 0);

	put("bios/A.BIN", "abc");	/* case-insensitive on the card */
	CK(bios_find(sharepath, "bios/a.bin", actual, &st) == 0);
	CK(!strcmp(actual, "A.BIN"));
	put("bios/b.bin", "xyz");
	put("bios/c.bin", "plain");
	put("bios/e.bin", "abc");	/* option-only, present */
	put("bios/us.bin", "abc");	/* one region covered */
	put("bios/os7.u2", "abc");	/* one alias present */

	md5_vectors();
	data_file();
	setenv("X7FE_ROOT", root, 1);
	{
		char path[600];

		snprintf(path, sizeof(path), "%s/data.tsv", root);
		CK(bios_load(&b, path) == 0);
	}
	CK(b.nsys == 5 && b.nfiles == 14 && b.ndumps == 11);
	CK(bios_system_detail(&b, "ts") == 0);
	CK(!strcmp(bios_system_name(&b, 0), "Test System"));
	CK(b.files[6].roletype == BIOS_ROLE_OPTION_ONLY);
	CK(b.files[7].group[0] && !strncmp(b.files[7].group, "region:", 7));

	CK(bios_scan(&b) == 0);
	for (guard = 0; bios_busy(&b) && guard < 100; guard++)
		bios_step(&b, 20);
	CK(!bios_busy(&b));
	CK(b.files[0].state == BIOS_OK);
	CK(!strcmp(b.files[0].found, "A.BIN"));
	CK(!strcmp(b.files[0].matched, "ABC digest"));
	CK(b.files[1].state == BIOS_WRONG);	/* one-of group, bad dump */
	CK(b.files[2].state == BIOS_FOUND_UNCHECKED);
	CK(b.files[3].state == BIOS_MISSING);	/* a symlink is not a file */
	CK(b.files[4].state == BIOS_FOUND_UNCHECKED); /* 20 MiB: not hashed */
	CK(b.files[5].state == BIOS_MISSING);	/* required, not option-only */
	CK(b.files[6].state == BIOS_OK);	/* option-only, valid dump */
	CK(b.files[7].state == BIOS_OK);
	CK(b.files[8].state == BIOS_MISSING);
	CK(b.files[10].state == BIOS_OK);
	/* two names of an unsatisfied optional group count once */
	CK(bios_system_optional_missing(&b, 4) == 1);
	/* what a system lacks: a needed file under none of its names */
	CK(bios_system_lacks(&b, 0));	/* missing.bin */
	b.files[3].state = BIOS_CHECKING;	/* there, no hash yet */
	CK(!bios_system_lacks(&b, 0));
	b.files[0].state = BIOS_MISSING;	/* b.bin, wrong, is still there */
	CK(!bios_system_lacks(&b, 0));
	b.files[1].state = BIOS_MISSING;
	CK(bios_system_lacks(&b, 0));
	b.files[0].state = BIOS_OK;
	b.files[1].state = BIOS_WRONG;
	b.files[3].state = BIOS_MISSING;
	CK(bios_system_lacks(&b, 1));	/* the option-only file is no help */
	CK(!bios_system_lacks(&b, 2));	/* one region is enough */
	b.files[7].state = BIOS_MISSING;
	CK(bios_system_lacks(&b, 2));
	b.files[7].state = BIOS_OK;
	CK(!bios_system_lacks(&b, 3));	/* one of the names */
	CK(!bios_system_lacks(&b, 4));	/* optional ones */
	CK(!bios_system_lacks(&b, -1) && !bios_system_lacks(&b, 5));
	/* a stand-alone required file that is missing says so */
	CK(bios_system_status(&b, 0) == BIOS_SUM_MISSING);
	/* neither it nor a missing "one of" alternative is optional */
	CK(bios_system_optional_missing(&b, 0) == 0);
	b.files[1].state = BIOS_MISSING;	/* a.bin still covers the group */
	CK(bios_system_optional_missing(&b, 0) == 0);
	b.files[1].state = BIOS_WRONG;
	/* only the option-only row is Optional, not the required d.bin */
	b.files[6].state = BIOS_MISSING;
	CK(bios_system_optional_missing(&b, 1) == 1);
	b.files[6].state = BIOS_OK;
	/* an option-only file never covers a required one */
	CK(bios_system_status(&b, 1) == BIOS_SUM_MISSING);
	/* one region is enough, and the other two are only noted */
	CK(bios_system_status(&b, 2) == BIOS_SUM_GOOD);
	/* the uncovered region files are not optional BIOSes */
	CK(bios_system_optional_missing(&b, 2) == 0);
	{
		char regions[80];

		CK(bios_system_uncovered(&b, 2, regions, sizeof(regions)));
		CK(!strcmp(regions, "Europe,Japan"));
		CK(!bios_system_uncovered(&b, 0, regions, sizeof(regions)));
	}
	/* one alias in a group satisfies it */
	CK(bios_system_status(&b, 3) == BIOS_SUM_GOOD);
	CK(bios_system_optional_missing(&b, 3) == 0);
	/* one good member satisfies the group even when another is wrong */
	b.files[3].state = BIOS_FOUND_UNCHECKED;
	CK(bios_system_status(&b, 0) == BIOS_SUM_GOOD);
	b.files[3].state = BIOS_MISSING;

	/* the cache holds (path, size, mtime) and is invalidated by mtime */
	{
		const struct bios_cache *c = bios_cache_get(&b, "A.BIN", 3,
							    b.files[0].mtime);

		CK(c && !strcmp(c->md5,
				"900150983cd24fb0d6963f7d28e17f72"));
		CK(!bios_cache_get(&b, "A.BIN", 3, b.files[0].mtime + 1));
		CK(!bios_cache_get(&b, "c.bin", 3, b.files[0].mtime));
	}
	/* a cache hit needs no hash: re-scan, the state comes back at once */
	CK(bios_scan(&b) == 0);
	CK(b.files[0].state == BIOS_OK);
	CK(b.files[1].state == BIOS_WRONG);
	CK(!bios_busy(&b));

	/* the required file arrives: its system is good, whatever the
	 * option-only file says */
	put("bios/d.bin", "abc");
	put("bios/e.bin", "xyz");
	bump("bios/e.bin");
	CK(bios_scan(&b) == 0);
	for (guard = 0; bios_busy(&b) && guard < 100; guard++)
		bios_step(&b, 20);
	CK(b.files[5].state == BIOS_OK);
	CK(b.files[6].state == BIOS_WRONG);
	CK(bios_system_status(&b, 1) == BIOS_SUM_GOOD);

	/* a wrong region file does not hide the region that works */
	put("bios/eu.bin", "xyz");
	CK(bios_scan(&b) == 0);
	for (guard = 0; bios_busy(&b) && guard < 100; guard++)
		bios_step(&b, 20);
	CK(bios_system_status(&b, 2) == BIOS_SUM_GOOD);
	CK(bios_system_optional_missing(&b, 2) == 0);

	/* the other alias also satisfies the group */
	{
		char path[512];

		snprintf(path, sizeof(path), "%s/share/bios/os7.u2", root);
		unlink(path);
	}
	put("bios/coleco.rom", "abc");
	CK(bios_scan(&b) == 0);
	for (guard = 0; bios_busy(&b) && guard < 100; guard++)
		bios_step(&b, 20);
	CK(b.files[10].state == BIOS_MISSING);
	CK(b.files[11].state == BIOS_OK);
	CK(bios_system_status(&b, 3) == BIOS_SUM_GOOD);
	CK(bios_system_optional_missing(&b, 3) == 0);

	printf("biostest: %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
	return fails ? 1 : 0;
}
