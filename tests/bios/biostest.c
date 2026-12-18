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
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\n", f);
	fputs("ts\tTest System\tbios/b.bin\trequired\tone\t"
	      "00000000000000000000000000000000\tbad digest\ttest\n", f);
	fputs("ts\tTest System\tbios/c.bin\toptional\t-\t-\t"
	      "no checksum\ttest\n", f);
	fputs("ts\tTest System\tbios/missing.bin\trequired\t-\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\n", f);
	fputs("ts\tTest System\tbios/huge.bin\toptional\t-\t"
	      "900150983cd24fb0d6963f7d28e17f72\tABC digest\ttest\n", f);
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

	md5_vectors();
	data_file();
	setenv("X7FE_ROOT", root, 1);
	{
		char path[600];

		snprintf(path, sizeof(path), "%s/data.tsv", root);
		CK(bios_load(&b, path) == 0);
	}
	CK(b.nsys == 1 && b.nfiles == 5 && b.ndumps == 4);
	CK(bios_system_detail(&b, "ts") == 0);
	CK(!strcmp(bios_system_name(&b, 0), "Test System"));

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
	/* a stand-alone required file that is missing says so */
	CK(bios_system_status(&b, 0) == BIOS_SUM_MISSING);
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

	printf("biostest: %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
	return fails ? 1 : 0;
}
