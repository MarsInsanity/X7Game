/*
 * test_disks.c - x7disks: a tiny IPF written here and read as the Atari ST's
 * disk controller does, the settings file that starts a disk's only program,
 * zip archives with up to 25 disks, their names and order, and broken files.
 * No game files, no network.
 *
 * argv[1]: a scratch folder for the unpack test.
 */
#define _GNU_SOURCE
#include "x7disks.h"
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); \
	printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
}
static void put32le(uint8_t *p, uint32_t v)
{
	p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24;
}
static void put16le(uint8_t *p, unsigned v)
{
	p[0] = v & 255; p[1] = (v >> 8) & 255;
}
static uint32_t crc32b(const void *d, size_t n)
{
	return (uint32_t)crc32(crc32(0L, Z_NULL, 0), d, (uInt)n);
}
static uint32_t crc16(uint32_t crc, uint8_t b)
{
	int i;
	crc ^= (uint32_t)b << 8;
	for (i = 0; i < 8; i++)
		crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xffff :
				       (crc << 1) & 0xffff;
	return crc;
}
static void fix_tag(uint8_t *tag, uint32_t size)
{
	uint8_t tmp[256];
	memcpy(tmp, tag, size);
	memset(tmp + 8, 0, 4);
	put32(tag + 8, crc32b(tmp, size));
}

struct buf { uint8_t *p; size_t n, cap; };
static void app(struct buf *b, const void *d, size_t n)
{
	if (b->n + n > b->cap) {
		b->cap = (b->n + n) * 2 + 1024;
		b->p = realloc(b->p, b->cap);
	}
	memcpy(b->p + b->n, d, n);
	b->n += n;
}
static void app1(struct buf *b, uint8_t v) { app(b, &v, 1); }
static uint8_t sector_data[9][512];
static uint8_t fs_disk[9][512];		/* the sectors with odd = 2 */

/* One cylinder, one side, 9 sectors of 512 bytes in IBM MFM format, in
 * an IPF as the SPS encoder writes it (raw sync, MFM-decoded bytes).
 * odd = 1: sector 5 has a bad checksum, 6 is number 0xf7 of track 0x20 with a
 * "deleted" mark, 7 is a second sector 1, 8 has a broken address.
 * odd = 3: the last 100 bytes of sector 5 have no flux change at all. */
static size_t gen_ipf(uint8_t **out, int odd)
{
	struct buf f = {0}, pay = {0}, desc = {0};
	uint8_t caps[12] = { 'C', 'A', 'P', 'S', 0, 0, 0, 12, 0, 0, 0, 0 };
	uint8_t info[96] = {0}, imge[80] = {0};
	uint32_t offs[9];
	int s, k;

	fix_tag(caps, 12);
	memcpy(info, "INFO", 4);
	put32(info + 4, 96);
	put32(info + 12, 1);	/* type */
	put32(info + 16, 1);	/* encoder CAPS */
	put32(info + 20, 1);	/* revision */
	fix_tag(info, 96);

	for (s = 0; s < 9; s++) {
		uint8_t id[7], dd[515], sync[6] = {0x44,0x89,0x44,0x89,0x44,0x89};
		uint8_t gap[34];
		uint32_t c;

		offs[s] = 288 + (uint32_t)desc.n;
		for (k = 0; k < 512; k++) {
			sector_data[s][k] = odd == 2 ? fs_disk[s][k] :
				(uint8_t)(s * 37 + k * 3 + 1);
			dd[1 + k] = sector_data[s][k];
		}
		id[0] = 0xfe; id[1] = 0; id[2] = 0;
		id[3] = (uint8_t)(s + 1); id[4] = 2;
		if (odd == 1 && s == 5) { id[1] = 0x20; id[3] = 0xf7; id[4] = 6; }
		if (odd == 1 && s == 6) id[3] = 1;
		c = 0xffff;
		for (k = 0; k < 3; k++) c = crc16(c, 0xa1);
		for (k = 0; k < 5; k++) c = crc16(c, id[k]);
		id[5] = (uint8_t)(c >> 8);
		id[6] = (uint8_t)c;
		if (odd == 1 && s == 7) id[6] ^= 1;
		dd[0] = odd == 1 && s == 5 ? 0xf8 : 0xfb;
		c = 0xffff;
		for (k = 0; k < 3; k++) c = crc16(c, 0xa1);
		for (k = 0; k < 513; k++) c = crc16(c, dd[k]);
		dd[513] = (uint8_t)(c >> 8);
		dd[514] = (uint8_t)c;
		if (odd == 1 && s == 4)
			dd[1 + 100] ^= 0x55;
		memset(gap, 0x4e, sizeof(gap));

		app1(&desc, 0x21); app1(&desc, 6); app(&desc, sync, 6);
		app1(&desc, 0x22); app1(&desc, 7); app(&desc, id, 7);
		app1(&desc, 0x23); app1(&desc, 34); app(&desc, gap, 34);
		app1(&desc, 0x21); app1(&desc, 6); app(&desc, sync, 6);
		k = odd == 3 && s == 4 ? 415 : 515;
		app1(&desc, 0x42); app1(&desc, (uint8_t)(k >> 8)); app1(&desc, (uint8_t)k);
		app(&desc, dd, (size_t)k);
		if (k < 515) {
			app1(&desc, 0x21); app1(&desc, 200);
			for (k = 0; k < 200; k++)
				app1(&desc, 0);
		}
		app1(&desc, 0);
	}
	for (s = 0; s < 9; s++) {
		uint8_t th[32] = {0};
		put32(th + 0, 8992);	/* data cells */
		put32(th + 4, 512);	/* gap cells */
		put32(th + 8, 1);
		put32(th + 12, 1);
		put32(th + 16, 1);	/* encoder MFM */
		put32(th + 20, 0);	/* gap type 0 */
		put32(th + 24, 0x4e);
		put32(th + 28, offs[s]);
		app(&pay, th, 32);
	}
	app(&pay, desc.p, desc.n);

	memcpy(imge, "IMGE", 4);
	put32(imge + 4, 80);
	put32(imge + 12, 0);
	put32(imge + 16, 0);
	put32(imge + 20, 2);	/* normal track */
	put32(imge + 24, 1);
	put32(imge + 36, 0);	/* index cells */
	put32(imge + 48, 9 * (8992 + 512));
	put32(imge + 52, 9);
	put32(imge + 64, 1);	/* track index */
	fix_tag(imge, 80);

	app(&f, caps, 12);
	app(&f, info, 96);
	app(&f, imge, 80);
	{
		uint8_t dtag[28] = {0};
		memcpy(dtag, "DATA", 4);
		put32(dtag + 4, 28);
		put32(dtag + 12, (uint32_t)pay.n);
		put32(dtag + 16, (uint32_t)pay.n * 8);
		put32(dtag + 20, crc32b(pay.p, pay.n));
		put32(dtag + 24, 1);
		fix_tag(dtag, 28);
		app(&f, dtag, 28);
		app(&f, pay.p, pay.n);
	}
	free(pay.p); free(desc.p);
	*out = f.p;
	return f.n;
}

/* minimal zip writer: entries stored or deflated */
struct zent { char name[128]; const uint8_t *d; size_t n; int deflate; };
static size_t gen_zip(uint8_t **out, struct zent *e, int n, int corrupt)
{
	struct buf f = {0}, cd = {0};
	uint32_t off[64];
	int i;

	for (i = 0; i < n; i++) {
		uint8_t h[30] = {0}, *c = NULL, *cmp = NULL;
		size_t cn;
		uint32_t crc = crc32b(e[i].d, e[i].n);

		off[i] = (uint32_t)f.n;
		c = malloc(e[i].n + e[i].n / 1000 + 64);
		if (e[i].deflate) {
			z_stream zs; int r;
			uLongf outn = (uLongf)(e[i].n + e[i].n / 1000 + 64);

			memset(&zs, 0, sizeof(zs));
			if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED,
					 -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
				printf("deflateInit2 failed\n");
				exit(1);
			}
			zs.next_in = (Bytef *)e[i].d;
			zs.avail_in = (uInt)e[i].n;
			zs.next_out = c;
			zs.avail_out = (uInt)outn;
			r = deflate(&zs, Z_FINISH);
			cn = zs.total_out;
			deflateEnd(&zs);
			if (r != Z_STREAM_END) { printf("deflate failed\n"); exit(1); }
			cmp = c;
		} else {
			memcpy(c, e[i].d, e[i].n);
			cn = e[i].n;
			cmp = c;
		}
		if (corrupt) { crc ^= 0x12345678u; }
		memcpy(h, "PK\x03\x04", 4);
		put16le(h + 4, 20);
		put16le(h + 8, e[i].deflate ? 8 : 0);
		put32le(h + 14, crc);
		put32le(h + 18, (uint32_t)cn);
		put32le(h + 22, (uint32_t)e[i].n);
		put16le(h + 26, (unsigned)strlen(e[i].name));
		app(&f, h, 30);
		app(&f, e[i].name, strlen(e[i].name));
		app(&f, cmp, cn);

		{
			uint8_t ch[46] = {0};
			memcpy(ch, "PK\x01\x02", 4);
			put16le(ch + 4, 20); put16le(ch + 6, 20);
			put16le(ch + 10, e[i].deflate ? 8 : 0);
			put32le(ch + 16, crc);
			put32le(ch + 20, (uint32_t)cn);
			put32le(ch + 24, (uint32_t)e[i].n);
			put16le(ch + 28, (unsigned)strlen(e[i].name));
			put32le(ch + 42, off[i]);
			app(&cd, ch, 46);
			app(&cd, e[i].name, strlen(e[i].name));
		}
		free(c);
	}
	{
		uint8_t eo[22] = {0};
		uint32_t cdoff = (uint32_t)f.n;
		app(&f, cd.p, cd.n);
		memcpy(eo, "PK\x05\x06", 4);
		put16le(eo + 8, (unsigned)n);
		put16le(eo + 10, (unsigned)n);
		put32le(eo + 12, (uint32_t)cd.n);
		put32le(eo + 16, cdoff);
		app(&f, eo, 22);
	}
	free(cd.p);
	*out = f.p;
	return f.n;
}

static void writefile(const char *path, const void *d, size_t n)
{
	FILE *f = fopen(path, "wb");
	if (!f || fwrite(d, 1, n, f) != n || fclose(f)) {
		printf("FAIL: cannot write %s\n", path);
		exit(1);
	}
}

/* the drive of an Atari ST: every sector by its number, the addresses in the
 * order they come by, the whole track */
static void read_as_st(const char *path, int odd)
{
	struct x7fdc *f = x7fdc_open(path);
	uint8_t buf[X7FDC_MAX_SECTOR], id[6], *trk = malloc(16384);
	uint32_t len, n, k, sync = 0;
	int s, st;

	CHECK(f != NULL, "x7fdc_open %s", path);
	if (!f)
		return;
	for (s = 0; s < 9; s++) {
		st = x7fdc_read_sector(f, 0, 0, 0, s + 1, buf, &len);
		if (odd && (s == 5 || s == 6)) {
			CHECK(st == X7FDC_NOT_FOUND && !len, "sector %d: %d", s + 1, st);
			continue;
		}
		if (odd && s == 7) {
			CHECK(st == (X7FDC_NOT_FOUND | X7FDC_BAD_CRC), "bad address: %d", st);
			continue;
		}
		CHECK(st == (odd && s == 4 ? X7FDC_BAD_CRC : 0) && len == 512, "sector %d: %d, %u bytes", s + 1, st, len);
		if (!odd || s != 4)
			CHECK(!memcmp(buf, sector_data[s], 512), "sector %d's bytes", s + 1);
	}
	if (odd) {
		st = x7fdc_read_sector(f, 0, 0, 0x20, 0xf7, buf, &len);
		CHECK(st == X7FDC_DELETED && len == 512 && !memcmp(buf, sector_data[5], 512), "sector 0xf7: %d, %u bytes", st, len);
		/* two sectors 1: they come by in turn */
		f->pos = 0;
		x7fdc_read_sector(f, 0, 0, 0, 1, buf, &len);
		CHECK(!memcmp(buf, sector_data[0], 512), "the first sector 1");
		x7fdc_read_sector(f, 0, 0, 0, 1, buf, &len);
		CHECK(!memcmp(buf, sector_data[6], 512), "the second sector 1");
		x7fdc_read_sector(f, 0, 0, 0, 1, buf, &len);
		CHECK(!memcmp(buf, sector_data[0], 512), "and the first again");
	}
	CHECK(x7fdc_read_sector(f, 0, 0, 0, 10, buf, &len) == X7FDC_NOT_FOUND, "there is no sector 10");
	CHECK(x7fdc_read_sector(f, 0, 0, 1, 1, buf, &len) == X7FDC_NOT_FOUND, "track register 1 on track 0");
	CHECK(x7fdc_read_sector(f, 0, 1, 0, 1, buf, &len) == X7FDC_NOT_FOUND, "there is no side 1");
	CHECK(x7fdc_read_sector(f, 200, 0, 200, 1, buf, &len) == X7FDC_NOT_FOUND, "nor a track 200");
	f->pos = 0;
	for (s = 0; s < 10; s++) {
		st = x7fdc_read_address(f, 0, 0, id);
		CHECK(st == (odd && s == 7 ? X7FDC_BAD_CRC : 0), "address %d: %d", s, st);
		if (!odd)
			CHECK(id[0] == 0 && id[2] == s % 9 + 1 && id[3] == 2, "address %d is of sector %d", s, id[2]);
	}
	CHECK(x7fdc_read_address(f, 1, 0, id) == X7FDC_NOT_FOUND, "no address on an empty track");
	n = x7fdc_read_track(f, 0, 0, trk, 16384);
	for (k = 0; k + 3 < n; k++)
		sync += trk[k] == 0xa1 && trk[k + 1] == 0xa1 && trk[k + 2] == 0xa1 && trk[k + 3] >= 0xf8;
	CHECK(n > 5300 && n < 5400 && sync == 18, "the track: %u bytes, %u marks", n, sync);
	CHECK(x7fdc_read_track(f, 0, 0, trk, 100) == 100, "a small buffer is not overrun");
	CHECK(x7fdc_read_track(f, 5, 0, trk, 16384) == 6250, "an empty track gives noise");
	x7fdc_close(f);
	free(trk);
}

/* A stretch without a flux change is read as zeros: a copy protection counts
 * the bits there and wants next to none */
static void read_no_flux(const char *path)
{
	struct x7fdc *f = x7fdc_open(path);
	uint8_t a[X7FDC_MAX_SECTOR], b[X7FDC_MAX_SECTOR];
	uint32_t len;
	int k, st, ones = 0;

	CHECK(f != NULL, "x7fdc_open %s", path);
	if (!f)
		return;
	CHECK(x7fdc_read_sector(f, 0, 0, 0, 1, a, &len) == 0, "sector 1");
	st = x7fdc_read_sector(f, 0, 0, 0, 5, a, &len);
	CHECK(st == X7FDC_BAD_CRC && len == 512, "sector 5: %d, %u bytes", st, len);
	x7fdc_read_sector(f, 0, 0, 0, 5, b, &len);
	CHECK(!memcmp(a, sector_data[4], 414) && !memcmp(b, sector_data[4], 414), "the bytes before it");
	for (k = 415; k < 512; k++)
		ones += __builtin_popcount(a[k]) + __builtin_popcount(b[k]);
	CHECK(ones == 0, "%d bits are set in it", ones);
	CHECK(x7fdc_read_sector(f, 0, 0, 0, 6, a, &len) == 0 && !memcmp(a, sector_data[5], 512), "the sector behind it");
	x7fdc_close(f);
}

/* A disk of 9 sectors with a file system (one sector for each FAT, one for
 * the folder, five for files), opened as a drive. files: "GAME    PRG|...",
 * one sector each, a * behind a name: with a "#E" line for medium resolution */
static struct x7fdc *fs_open(const char *work, const char *files, int fuzz)
{
	static const uint8_t boot[] = { 0, 2, 1, 1, 0, 2, 16, 0, 9, 0, 0xf9, 1, 0, 9, 0, 1, 0 };
	char path[512];
	struct x7fdc *f;
	uint8_t *ipf;
	size_t n;
	int k = 0;

	memset(fs_disk, 0, sizeof(fs_disk));
	memcpy(fs_disk[0] + 11, boot, sizeof(boot));
	memcpy(fs_disk[1], "\xf9\xff\xff", 3);
	for (; *files; k++) {
		uint8_t *d = fs_disk[3] + 32 * k, *t = fs_disk[1] + (k + 2) * 3 / 2;

		memcpy(d, files, 11);
		files += 11;
		if (!memcmp(d, "AUTO ", 5))
			d[11] = 0x10;
		d[26] = (uint8_t)(k + 2);
		d[28] = 100;
		t[0] |= k & 1 ? 0xf0 : 0xff;
		t[1] |= k & 1 ? 0xff : 0x0f;
		if (*files == '*')
			strcpy((char *)fs_disk[4 + k], "#a000000\r\n#E 9B 02 \r\n");
		files += strcspn(files, "|");
		files += *files == '|';
	}
	memcpy(fs_disk[2], fs_disk[1], 512);
	if (fuzz == 1) {		/* the checksum of a boot program */
		unsigned sum = 0x1234;

		for (k = 0; k < 510; k += 2)
			sum -= fs_disk[0][k] << 8 | fs_disk[0][k + 1];
		fs_disk[0][510] = (uint8_t)(sum >> 8);
		fs_disk[0][511] = (uint8_t)sum;
	} else if (fuzz)
		for (srand(fuzz), k = 0; k < 3; k++)
			fs_disk[k ? rand() % 4 : 0][k ? rand() % 512 : 11 + rand() % 17] = (uint8_t)rand();
	n = gen_ipf(&ipf, 2);
	snprintf(path, sizeof(path), "%s/fs.ipf", work);
	writefile(path, ipf, n);
	free(ipf);
	f = x7fdc_open(path);
	CHECK(f != NULL, "open the disk with files");
	return f;
}

/* the settings file as EmuTOS finds it: folder, FAT, the file's sector */
static void autostart(const char *work, const char *files, int fuzz, const char *want)
{
	struct x7fdc *f = fs_open(work, files, fuzz);
	uint8_t b[X7FDC_MAX_SECTOR], fat[2][X7FDC_MAX_SECTOR];
	uint32_t len;
	int k, c = 0;

	if (!f)
		return;
	k = fuzz == 1 || strstr(files, "AUTO ") ? X7ST_STARTS : want ? X7ST_EMUTOS :
	    strstr(files, "PRG") || strstr(files, "TOS") ? X7ST_PROGRAMS : X7ST_NOTHING;
	CHECK(f->start == k, "%s: start %d, not %d", files, f->start, k);
	CHECK(!x7fdc_read_sector(f, 0, 0, 0, 4, b, &len) && len == 512, "the folder");
	for (k = 0; k < 16 && b[32 * k]; k++)
		if (!memcmp(b + 32 * k, "EMUDESK INF", 11)) {
			c = b[32 * k + 26];
			len = b[32 * k + 28] | b[32 * k + 29] << 8;
		}
	CHECK(!c == !want, "%s: %s", files, c ? "has a settings file" : "has none");
	if (!want)
		CHECK(!f->npatch, "%s: nothing is changed", files);
	if (c && want) {
		uint32_t n;

		for (k = 0; k < 2; k++)
			CHECK(!x7fdc_read_sector(f, 0, 0, 0, 2 + k, fat[k], &n), "FAT %d", k);
		CHECK(!memcmp(fat[0], fat[1], 512), "both FATs agree");
		for (k = 2; k < 7; k++) {
			int now = (fat[0][k * 3 / 2] | fat[0][k * 3 / 2 + 1] << 8) >> (k & 1 ? 4 : 0) & 0xfff;
			int was = (fs_disk[1][k * 3 / 2] | fs_disk[1][k * 3 / 2 + 1] << 8) >> (k & 1 ? 4 : 0) & 0xfff;

			CHECK(now == (k == c ? 0xfff : was) && (k != c || !was), "FAT entry %d: %x, was %x", k, now, was);
		}
		CHECK(!x7fdc_read_sector(f, 0, 0, 0, c + 3, b, &n) && len == strlen((char *)b) && len < 512, "its sector: %u bytes", len);
		CHECK(strstr((char *)b, want) && strstr((char *)b, want) < (char *)b + 40, "%s: %.40s", files, b);
		CHECK(!x7fdc_read_sector(f, 0, 0, 0, 1, b, &n) && !memcmp(b, fs_disk[0], 512), "the boot sector is the disk's");
		CHECK(!x7fdc_read_sector(f, 0, 0, 0, 5, b, &n) && !memcmp(b, fs_disk[4], 512), "the first file is the disk's");
	}
	x7fdc_close(f);
}

/* a set of disks as one zip: which come out, in which order, under which names */
static void unpack_names(const char *work, const char *const *names, int n, int amiga, const char *want, const uint8_t *disk, size_t size, const uint8_t *boot, size_t bsize)
{
	struct zent *e = calloc(n, sizeof(*e));
	char path[512], dir[400], got[2048] = "";
	char paths[X7ZIP_MAX_DISKS][X7DISK_PATH_MAX];
	uint8_t *zip;
	size_t zn;
	int i, r;

	for (i = 0; i < n; i++) {
		/* a name that starts with * is a disk an Amiga starts from */
		snprintf(e[i].name, sizeof(e[i].name), "%s", names[i] + (names[i][0] == '*'));
		e[i].d = names[i][0] == '*' ? boot : disk;
		e[i].n = names[i][0] == '*' ? bsize : size;
		e[i].deflate = 1;
	}
	zn = gen_zip(&zip, e, n, 0);
	snprintf(path, sizeof(path), "%s/names.zip", work);
	snprintf(dir, sizeof(dir), "%s/names", work);
	writefile(path, zip, zn);
	r = x7zip_unpack(path, "|.ipf|.adf|", dir, amiga, paths, X7ZIP_MAX_DISKS);
	for (i = 0; i < r; i++) {
		CHECK(!access(paths[i], R_OK), "%s is not there", paths[i]);
		snprintf(got + strlen(got), sizeof(got) - strlen(got), "%s%s", i ? "|" : "", strrchr(paths[i], '/') + 1);
	}
	CHECK(!strcmp(got, want), "disks %s, not %s", got, want);
	x7zip_remove(dir);
	CHECK(access(dir, F_OK) != 0, "the folder is gone");
	free(zip); free(e);
}

int main(int argc, char **argv)
{
	const char *work = argc > 1 ? argv[1] : ".";
	char path[512];
	uint8_t *ipf, *ipf2;
	size_t ipfn, ipfn2;
	struct x7ipf *x;
	struct x7ipf_track_out out;
	uint16_t *cells = malloc(X7IPF_MAX_CELLS * 2);

	ipfn = gen_ipf(&ipf, 0);
	printf("== tiny IPF: %zu bytes ==\n", ipfn);
	x = x7ipf_open_mem(ipf, ipfn);
	CHECK(x != NULL, "open_mem");
	if (x) {
		CHECK(x->ntracks == 1, "ntracks %u", x->ntracks);
		out.cells = cells;
		CHECK(x7ipf_decode(x, 1, &out), "decode track 1");
		CHECK(out.tracklen == 9 * (8992 + 512), "tracklen %u", out.tracklen);
		CHECK(out.nweak == 0 && out.nspeed == 0, "areas %u %u", out.nweak, out.nspeed);
		CHECK(x7ipf_decode(x, 0, &out) == 0, "empty track 0 must fail");
		x7ipf_close(x);
	}
	/* the same from a file, the way the cores open them */
	snprintf(path, sizeof(path), "%s/tiny.ipf", work);
	writefile(path, ipf, ipfn);
	{
		struct x7ipf *y = x7ipf_open(path);
		CHECK(y != NULL, "open file");
		if (y) {
			out.cells = cells;
			CHECK(x7ipf_decode(y, 1, &out), "decode from file");
			CHECK(out.tracklen == 9 * (8992 + 512), "file tracklen %u", out.tracklen);
			x7ipf_close(y);
		}
	}
	read_as_st(path, 0);
	ipfn2 = gen_ipf(&ipf2, 1);
	snprintf(path, sizeof(path), "%s/odd.ipf", work);
	writefile(path, ipf2, ipfn2);
	read_as_st(path, 1);
	free(ipf2);
	ipfn2 = gen_ipf(&ipf2, 3);
	snprintf(path, sizeof(path), "%s/noflux.ipf", work);
	writefile(path, ipf2, ipfn2);
	read_no_flux(path);
	free(ipf2);
	CHECK(x7fdc_open("/nonexistent.ipf") == NULL, "no file, no drive");

	/* a disk with one program starts it, all others stay as they are */
	autostart(work, "GAME    PRG", 0, "#Z 01 A:\\GAME.PRG@\r\n#E 1A E0 00 00 60\r\n");
	autostart(work, "README  TXT|LONGNAMEPRG", 0, "#Z 01 A:\\LONGNAME.PRG@\r\n");
	autostart(work, "PLAY    TOS", 0, "#Z 00 A:\\PLAY.TOS@\r\n");
	autostart(work, "PLAY    TOS|GAME    PRG|SETUP   TTP", 0, "#Z 01 A:\\GAME.PRG@\r\n");
	autostart(work, "GAME    PRG|DESKTOP INF*", 0, "#Z 01 A:\\GAME.PRG@\r\n#E 1A E0 FF 01 60\r\n");
	autostart(work, "GAME    PRG|STORY   DAT", 0, "#Z 01 A:\\GAME.PRG@\r\n#E 1A E0 FF 01 60\r\n");
	autostart(work, "\xe5" "AME    PRG|GAME    PRG", 0, "#Z 01 A:\\GAME.PRG@\r\n");
	autostart(work, "AUTO       |GAME    PRG", 0, "#Z 01 A:\\GAME.PRG@\r\n");
	autostart(work, "AUTO       |README  TXT", 0, NULL);
	autostart(work, "ONE     PRG|TWO     PRG", 0, NULL);
	autostart(work, "ONE     TOS|TWO     TOS", 0, NULL);
	autostart(work, "README  TXT", 0, NULL);
	autostart(work, "G@ME    PRG", 0, NULL);
	autostart(work, "GAME    PRG|A       DAT|B       DAT|C       DAT|D       DAT", 0, NULL);
	autostart(work, "GAME    PRG", 1, NULL);
	{
		struct x7fdc *f = fs_open(work, "GAME    PRG|EMUDESK INF", 0);

		CHECK(f && !f->npatch, "a disk's own settings file stays");
		x7fdc_close(f);
	}
	for (int k = 2; k < 1000; k++)
		x7fdc_close(fs_open(work, "GAME    PRG|DESKTOP INF*", k));

	/* broken IPF: cuts and one changed byte */
	for (size_t cut = 0; cut < ipfn; cut += (ipfn > 600 ? ipfn / 23 : 1)) {
		struct x7ipf *y = x7ipf_open_mem(ipf, cut);
		if (y) {
			struct x7ipf *yy = y;
			out.cells = cells;
			x7ipf_decode(yy, 1, &out);
			x7ipf_close(yy);
		}
	}
	{
		uint8_t *bad = malloc(ipfn);
		memcpy(bad, ipf, ipfn);
		bad[150] ^= 0x40;
		CHECK(x7ipf_open_mem(bad, ipfn) == NULL, "changed tag byte must fail");
		memcpy(bad, ipf, ipfn);
		bad[ipfn - 100] ^= 1;
		x = x7ipf_open_mem(bad, ipfn);
		if (x) {
			out.cells = cells;
			CHECK(x7ipf_decode(x, 1, &out) == 0, "changed payload must fail CRC");
			x7ipf_close(x);
		}
		free(bad);
	}

	printf("== zip: three disks, natural order, stored and deflated ==\n");
	{
		struct zent e[3];
		uint8_t *zip;
		size_t zipn;
		struct x7zip_disk d[10];
		int n;
		unsigned char *ex = malloc(X7ZIP_MAX_DISK_SIZE);

		memset(e, 0, sizeof(e));
		strcpy(e[0].name, "Game (Disk 10).ipf");
		e[0].d = ipf; e[0].n = ipfn; e[0].deflate = 1;
		strcpy(e[1].name, "Game (Disk 1).ipf");
		e[1].d = ipf; e[1].n = ipfn; e[1].deflate = 0;
		strcpy(e[2].name, "Game (Disk 2).ipf");
		e[2].d = ipf; e[2].n = ipfn; e[2].deflate = 1;
		zipn = gen_zip(&zip, e, 3, 0);
		snprintf(path, sizeof(path), "%s/three.zip", work);
		writefile(path, zip, zipn);
		n = x7zip_list(path, "|.ipf|.adf|", d, 10);
		CHECK(n == 3, "list count %d", n);
		if (n == 3) {
			CHECK(strstr(d[0].name, "Disk 1).") != NULL, "order 0: %s", d[0].name);
			CHECK(strstr(d[1].name, "Disk 2).") != NULL, "order 1: %s", d[1].name);
			CHECK(strstr(d[2].name, "Disk 10).") != NULL, "order 2: %s", d[2].name);
			for (int i = 0; i < 3; i++) {
				CHECK(x7zip_extract(path, &d[i], ex, X7ZIP_MAX_DISK_SIZE) == 1,
				      "extract %d", i);
				CHECK(!memcmp(ex, ipf, ipfn), "extracted bytes %d", i);
			}
		}
		{
			char paths[X7ZIP_MAX_DISKS][X7DISK_PATH_MAX];
			char dir[400], old[500];
			snprintf(dir, sizeof(dir), "%s/unpacked", work);
			snprintf(path, sizeof(path), "%s/three.zip", work);
			/* what a killed game left there is no disk of this one */
			mkdir(dir, 0700);
			snprintf(old, sizeof(old), "%s/Disk 3.ipf", dir);
			writefile(old, "old", 3);
			n = x7zip_unpack(path, "|.ipf|.adf|", dir, 0, paths, 10);
			CHECK(n == 3, "unpack count %d", n);
			CHECK(access(old, F_OK) != 0, "a leftover is removed");
			if (n == 3) {
				CHECK(strstr(paths[0], "/Disk 1.ipf") != NULL, "unpack 1: %s", paths[0]);
				CHECK(strstr(paths[1], "/Disk 2.ipf") != NULL, "unpack 2: %s", paths[1]);
				CHECK(strstr(paths[2], "/Disk 10.ipf") != NULL, "unpack 3: %s", paths[2]);
				CHECK(access(paths[0], R_OK) == 0, "unpacked file exists");
				x7zip_remove(dir);
				CHECK(access(paths[0], R_OK) != 0, "removed file");
			}
			/* a link where the folder should be is not followed */
			snprintf(old, sizeof(old), "%s/elsewhere", work);
			mkdir(old, 0700);
			CHECK(!symlink("elsewhere", dir), "symlink");
			n = x7zip_unpack(path, "|.ipf|.adf|", dir, 0, paths, 2);
			CHECK(n == 2, "at most two: %d", n);
			CHECK(!rmdir(old), "nothing was written through the link");
			x7zip_remove(dir);
		}
		/* the disks' names and the disk that starts the game */
		{
			static const char *const one[] = { "Game (Europe).ipf" };
			static const char *const sets[] = {
				"x/Elite (Data Disk).adf", "*x/Elite (Program Disk).adf" };
			static const char *const five[] = {
				"*Pin (Course Disk 1).adf", "*Pin (Course Disk 2).adf",
				"*Pin (Disk 1).adf", "Pin (Disk 2).adf", "*Pin (HD Installer).adf" };
			static const char *const bare[] = {
				"Oil (v3) (Data Disk).adf", "*Oil (v3).adf", "Oil (v3) (Save Disk).adf" };
			static const char *const plain[] = { "game1.adf", "game2.adf", "game10.adf" };
			static const char *const twins[] = { "A (Disk 1).adf", "a/A [Disk 1].adf", "A (Disk 1).ipf" };
			static const char *const taken[] = { "a/3.adf", "b/3.adf", "2.adf" };
			static const char *const odd[] = { "G (Disk 1) (a%s;$(x)).adf", "G (Disk 2) (\xc3\xa4).adf" };
			char many[25][32], want[600] = "";
			const char *mp[25];
			uint8_t *adf = calloc(1, 1024), *data = calloc(1, 1024);
			uint32_t sum = 0;
			int i;

			memcpy(adf, "DOS", 4);
			strcpy((char *)adf + 12, "boot code");
			for (i = 0; i < 1024; i += 4) {
				uint32_t v = (uint32_t)adf[i] << 24 | adf[i + 1] << 16 | adf[i + 2] << 8 | adf[i + 3];
				sum += v;
				if (sum < v) sum++;
			}
			put32(adf + 4, ~sum);
			memcpy(data, "DOS", 4);
#define NAMES(l, a, w) unpack_names(work, l, sizeof(l) / sizeof(l[0]), a, w, data, 1024, adf, 1024)
			NAMES(one, 1, "Game Disk.ipf");
			NAMES(sets, 1, "Program Disk.adf|Data Disk.adf");
			NAMES(sets, 0, "Data Disk.adf|Program Disk.adf");
			NAMES(five, 1, "Disk 1.adf|Course Disk 1.adf|Course Disk 2.adf|Disk 2.adf|HD Installer.adf");
			NAMES(bare, 1, "Game Disk.adf|Data Disk.adf|Save Disk.adf");
			NAMES(plain, 1, "1.adf|2.adf|10.adf");
			NAMES(twins, 0, "Disk 1.adf|Disk 1.ipf|3.adf");
			NAMES(taken, 0, "2.adf|3.adf|4.adf");
			NAMES(odd, 0, "Disk 1 a s x.adf|Disk 2.adf");
			for (i = 0; i < 25; i++) {
				snprintf(many[i], sizeof(many[i]), "S (Disk %02d).adf", i);
				mp[i] = many[i];
				if (i < X7ZIP_MAX_DISKS)
					sprintf(want + strlen(want), "%sDisk %02d.adf", i ? "|" : "", i);
			}
			unpack_names(work, mp, 25, 1, want, data, 1024, adf, 1024);
			free(adf); free(data);
		}
		/* an Atari ST: the first disk that starts, else one with programs */
		{
			static const char *const set[][3] = {
				{ "README  TXT", "GAME    PRG", "AUTO       " },
				{ "ONE     PRG|TWO     PRG", "README  TXT", "AUTO       " },
				{ "README  TXT", "DATA    DAT", "ONE     TOS|TWO     TOS" },
				{ "README  TXT", "DATA    DAT", "LEVELS  DAT" },
				{ "AUTO       ", "GAME    PRG", "GAME    PRG" } };
			static const char order[][4] = { "213", "312", "312", "123", "123" };

			for (int s = 0; s < 5; s++) {
				char paths[X7ZIP_MAX_DISKS][X7DISK_PATH_MAX], dir[400];
				struct zent st[3];
				uint8_t *z2;
				size_t z2n;

				memset(st, 0, sizeof(st));
				for (int k = 0; k < 3; k++) {
					FILE *fp;

					x7fdc_close(fs_open(work, set[s][k], 0));
					snprintf(path, sizeof(path), "%s/fs.ipf", work);
					fp = fopen(path, "rb");
					st[k].d = malloc(65536);
					st[k].n = fread((void *)st[k].d, 1, 65536, fp);
					fclose(fp);
					sprintf(st[k].name, "G (Disk %d).ipf", k + 1);
				}
				z2n = gen_zip(&z2, st, 3, 0);
				snprintf(path, sizeof(path), "%s/st.zip", work);
				snprintf(dir, sizeof(dir), "%s/st", work);
				writefile(path, z2, z2n);
				n = x7zip_unpack(path, "|.ipf|.st|", dir, 0, paths, 10);
				CHECK(n == 3, "set %d: %d disks", s, n);
				for (int k = 0; k < n; k++) {
					sprintf(path, "/Disk %c.ipf", order[s][k]);
					CHECK(strstr(paths[k], path), "set %d: %s is number %d", s, paths[k], k + 1);
				}
				x7zip_remove(dir);
				for (int k = 0; k < 3; k++)
					free((void *)st[k].d);
				free(z2);
			}
		}
		/* only other files: no disks */
		{
			struct zent one;
			uint8_t *z2; size_t z2n;
			memset(&one, 0, sizeof(one));
			strcpy(one.name, "readme.txt");
			one.d = (const uint8_t *)"hello"; one.n = 5; one.deflate = 0;
			z2n = gen_zip(&z2, &one, 1, 0);
			snprintf(path, sizeof(path), "%s/none.zip", work);
			writefile(path, z2, z2n);
			CHECK(x7zip_list(path, "|.ipf|", d, 10) == 0, "no .ipf -> 0");
			free(z2);
		}
		/* broken: bad CRC, cut, absurd size claims */
		{
			uint8_t *z2; size_t z2n;
			z2n = gen_zip(&z2, e, 3, 1);
			snprintf(path, sizeof(path), "%s/badcrc.zip", work);
			writefile(path, z2, z2n);
			n = x7zip_list(path, "|.ipf|", d, 10);
			CHECK(n == 3, "badcrc list %d", n);
			if (n == 3)
				CHECK(x7zip_extract(path, &d[0], ex, X7ZIP_MAX_DISK_SIZE) == 0,
				      "bad CRC must fail extract");
			/* changed CRC in the central directory of Disk 1 too */
			{
				uint8_t *nm = memmem(z2, z2n, d[0].name,
						     strlen(d[0].name));
				if (nm && nm - z2 > 46)
					nm[-46 + 16] ^= 0xff;
			}
			writefile(path, z2, z2n);
			n = x7zip_list(path, "|.ipf|", d, 10);
			if (n == 3)
				CHECK(x7zip_extract(path, &d[0], ex, X7ZIP_MAX_DISK_SIZE) == 0,
				      "bad central CRC must fail extract");
			{
				char paths[X7ZIP_MAX_DISKS][X7DISK_PATH_MAX], dir[400];
				uint8_t *z3 = malloc(zipn), *q;

				snprintf(dir, sizeof(dir), "%s/broken", work);
				CHECK(x7zip_unpack(path, "|.ipf|", dir, 0, paths, 10) == -1 && access(dir, F_OK), "all disks broken");
				memcpy(z3, zip, zipn);
				q = memmem(z3, zipn, "PK\x01\x02", 4);
				if (q) q[16] ^= 0xff;	/* the first entry: Disk 10 */
				writefile(path, z3, zipn);
				n = x7zip_unpack(path, "|.ipf|", dir, 0, paths, 10);
				CHECK(n == 2 && strstr(paths[1], "/Disk 2.ipf"), "one broken disk of three: %d", n);
				x7zip_remove(dir);
				/* no room: what fits stays, and no half a file */
				if (!access("/dev/full", W_OK)) {
					struct rlimit was, small;

					getrlimit(RLIMIT_FSIZE, &was);
					small = was;
					small.rlim_cur = ipfn - 1;
					signal(SIGXFSZ, SIG_IGN);
					setrlimit(RLIMIT_FSIZE, &small);
					n = x7zip_unpack(path, "|.ipf|", dir, 0, paths, 10);
					setrlimit(RLIMIT_FSIZE, &was);
					CHECK(n == -1 && access(dir, F_OK), "no room for any disk: %d", n);
				}
				free(z3);
			}
			free(z2);
		}
		for (size_t cut = 0; cut < 200; cut += 7) {
			snprintf(path, sizeof(path), "%s/cut.zip", work);
			writefile(path, zip, cut);
			x7zip_list(path, "|.ipf|", d, 10);
		}
		{
			/* a central record claiming 5 MB */
			uint8_t *z2 = malloc(zipn);
			uint8_t *q;
			memcpy(z2, zip, zipn);
			q = memmem(z2, zipn, "PK\x01\x02", 4);
			if (q) put32le(q + 24, 5u * 1024 * 1024);
			snprintf(path, sizeof(path), "%s/big.zip", work);
			writefile(path, z2, zipn);
			CHECK(x7zip_list(path, "|.ipf|", d, 10) == -1,
			      "more than 4 MB must be refused");
			free(z2);
		}
		free(zip); free(ex);
	}
	free(cells); free(ipf);
	printf(fails ? "FAILED: %d\n" : "ok: ipf, the ST drive, autostart, zip, names, broken files\n", fails);
	return fails ? 1 : 0;
}
