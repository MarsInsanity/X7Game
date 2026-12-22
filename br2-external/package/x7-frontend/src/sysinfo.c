// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * sysinfo - readers for the About page: small, forgiving, never blocking
 * (every file is a few bytes of sysfs or procfs).
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "battery.h"
#include "games.h"
#include "i18n.h"
#include "sysinfo.h"
#ifdef X7_HEADLESS
#include "frameclock.h"
#endif

#define RELEASE_FILE	"/etc/x7game-release"
#define BOOT_KERNEL	"/boot/cubegm/advapi32.dll"
#define PS_BATTERY	"/sys/class/power_supply/battery/"
#define PS_CHARGER	"/sys/class/power_supply/charger/online"
#define SD_DIR		"/sys/block/mmcblk0/"

/* the first line of a file, without its line ending; 0 ok, -1 no file */
static int read_line(const char *path, char *buf, size_t n)
{
	char p[600];
	FILE *f;

	path_of(p, sizeof(p), path);
	f = fopen(p, "re");
	if (!f)
		return -1;
	if (!fgets(buf, (int)n, f))
		buf[0] = 0;
	fclose(f);
	buf[strcspn(buf, "\r\n")] = 0;
	return 0;
}

static long long read_num(const char *path, long long def)
{
	char buf[64], *end;
	long long v;

	if (read_line(path, buf, sizeof(buf)) || !buf[0])
		return def;
	v = strtoll(buf, &end, 0);
	return end == buf ? def : v;
}

void sysinfo_uptime(char *dst, size_t n)
{
	char buf[64];
	double s = 0;
	long long t;

	if (!read_line("/proc/uptime", buf, sizeof(buf)))
		s = atof(buf);
#ifdef X7_HEADLESS
	/* the test tree's file never changes: the virtual clock stands in for
	 * the time that passes between two reads */
	s += (double)now_ms() / 1000.0;
#endif
	t = s > 0 ? (long long)s : 0;
	snprintf(dst, n, "%lld:%02d:%02d", t / 3600, (int)(t / 60 % 60),
		 (int)(t % 60));
}

void sysinfo_kernel(char *dst, size_t n)
{
	struct utsname u;

	if (uname(&u) == 0)
		snprintf(dst, n, "%s", u.release);
	else
		snprintf(dst, n, "%s", T("unknown"));
}

void sysinfo_model(char *dst, size_t n)
{
	/* One image serves the R36SX V2.6 and V2.7 and the hardware cannot
	 * be told apart at run time. What can be told is the boot-file
	 * variant of the image: plain legacy uImages, or the V2.7 wrapper
	 * (x7-update tests the same four bytes, the uImage magic, at the
	 * start of the boot kernel). */
	static const unsigned char magic[4] = { 0x27, 0x05, 0x19, 0x56 };
	unsigned char b[4];
	char p[600];
	size_t got = 0;
	int fd;

	/* a plain file only: nothing here may block or follow a link */
	path_of(p, sizeof(p), BOOT_KERNEL);
	fd = open(p, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
	if (fd >= 0) {
		struct stat st;

		if (!fstat(fd, &st) && S_ISREG(st.st_mode)) {
			ssize_t r = read(fd, b, sizeof(b));

			got = r > 0 ? (size_t)r : 0;
		}
		close(fd);
	}
	if (got != sizeof(b))
		snprintf(dst, n, "R36SX");	/* no boot files to look at */
	else if (!memcmp(b, magic, sizeof(b)))
		snprintf(dst, n, "%s", T("R36SX (plain boot files)"));
	else
		snprintf(dst, n, "%s", T("R36SX (V2.7 protected boot)"));
}

/* the value of KEY= in the release file, "unknown" when it has none */
static void release_value(const char *key, char *dst, size_t n)
{
	char p[600], line[160];
	size_t kl = strlen(key);
	FILE *f;

	snprintf(dst, n, "%s", T("unknown"));
	path_of(p, sizeof(p), RELEASE_FILE);
	f = fopen(p, "re");
	if (!f)
		return;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!strncmp(line, key, kl) && line[kl] == '=' &&
		    line[kl + 1]) {
			snprintf(dst, n, "%s", line + kl + 1);
			break;
		}
	}
	fclose(f);
}

void sysinfo_version(char *dst, size_t n)
{
	release_value("X7_VERSION", dst, n);
}

void sysinfo_build(char *dst, size_t n)
{
	release_value("X7_COMMIT", dst, n);
}

void sysinfo_battery(struct sys_battery *b)
{
	long long v;
	int p, c, plugged;

	/* x7-hwmon's smoothed percent first (the kernel's jumps by a few
	 * points from one read to the next); "charging" here is the charger
	 * being plugged in, as the About page says it */
	if (battery_from_state(&p, &c, &plugged)) {
		b->pct = p;
		b->charging = plugged >= 0 ? plugged : c >= 0 ? c :
			      read_num(PS_CHARGER, 0) == 1;
		return;
	}
	/* the kernel gives the percent and the charger, no voltage (only
	 * the console's own uncalibrated ADC level, which is not volts) */
	v = read_num(PS_BATTERY "capacity", -1);
	b->pct = v >= 0 && v <= 100 ? (int)v : -1;
	b->charging = read_num(PS_CHARGER, 0) == 1;
}

int sysinfo_data(unsigned long long *total, unsigned long long *avail)
{
	char p[600], root[600];
	struct stat a, b;
	struct statvfs st;

	/* X7DATA is a partition of its own: when /share is just a folder of
	 * the system (the data partition is not mounted) its numbers are
	 * the system's, not the card's data (as games_share_problem()
	 * sees it) */
	path_of(p, sizeof(p), "/share");
	path_of(root, sizeof(root), "/");
	if (stat(p, &a) || stat(root, &b) || a.st_dev == b.st_dev)
		return -1;
	if (statvfs(p, &st) || !st.f_blocks)
		return -1;
	*total = (unsigned long long)st.f_blocks * st.f_frsize;
	*avail = (unsigned long long)st.f_bavail * st.f_frsize;
#ifdef X7_HEADLESS
	{
		/* the test build's card, "total,free" bytes, as the Storage
		 * page takes it (storage.c): the test tree's /share is a
		 * folder of the PC's /dev/shm, whose free space moves with
		 * everything else running there */
		const char *e = getenv("X7FE_STOR_CARD");
		unsigned long long tot, fr;

		if (e && sscanf(e, "%llu,%llu", &tot, &fr) == 2 && fr <= tot &&
		    tot) {
			*total = tot;
			*avail = fr;
		}
	}
#endif
	return 0;
}

/* the maker ids the SD card registers carry that are sure enough to
 * name; any other id is shown as a number */
static const char *maker_name(long id)
{
	switch (id) {
	case 0x02: return "Toshiba";
	case 0x03: return "SanDisk";
	case 0x1b: return "Samsung";
	case 0x1d: return "ADATA";
	case 0x28: return "Lexar";
	case 0x41: return "Kingston";
	}
	return NULL;
}

void sysinfo_sd(struct sys_sd *sd)
{
	char buf[64], *end;
	long long sectors = read_num(SD_DIR "size", 0);

	memset(sd, 0, sizeof(*sd));
	sd->bytes = sectors > 0 ? (unsigned long long)sectors * 512 : 0;
	if (!read_line(SD_DIR "device/name", buf, sizeof(buf)))
		snprintf(sd->name, sizeof(sd->name), "%.31s", buf);
	if (!read_line(SD_DIR "device/manfid", buf, sizeof(buf)) && buf[0]) {
		long id = strtol(buf, &end, 0);

		if (end != buf) {
			const char *nm = maker_name(id);

			if (nm)
				snprintf(sd->maker, sizeof(sd->maker), "%s",
					 nm);
			else
				snprintf(sd->maker, sizeof(sd->maker),
					 "ID 0x%02lx", id);
		}
	}
}

/* "MemAvailable:   123456 kB" in bytes, -1 when the line is missing */
static long long meminfo(const char *key)
{
	char p[600], line[128];
	size_t kl = strlen(key);
	long long v = -1;
	FILE *f;

	path_of(p, sizeof(p), "/proc/meminfo");
	f = fopen(p, "re");
	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f))
		if (!strncmp(line, key, kl) && line[kl] == ':') {
			v = atoll(line + kl + 1) * 1024;
			break;
		}
	fclose(f);
	return v;
}

int sysinfo_ram(unsigned long long *avail, unsigned long long *total)
{
	long long a = meminfo("MemAvailable"), t = meminfo("MemTotal");

	if (a < 0 || t <= 0)
		return -1;
	*avail = (unsigned long long)a;
	*total = (unsigned long long)t;
	return 0;
}

/* the languages that write 1,3 rather than 1.3 (as sysclock_24h()
 * picks the clock: by the language, no locale on the console). Not
 * Arabic: with Latin digits it writes a point (CLDR's ar/latn) until the
 * native review says otherwise (docs/RTL-PLAN.md 5) */
static int decimal_comma(void)
{
	static const char *const v[] = {
		/* i18n: no */
		"cnr", "de", "es", "fr", "id", "it", "pt-BR", "ru", "uk", "vi",
		NULL
	};
	const char *id = i18n_id(i18n_current());
	int i;

	for (i = 0; v[i]; i++)
		if (id && !strcmp(id, v[i]))
			return 1;
	return 0;
}

void sysinfo_size_split(char *num, size_t nn, const char **unit,
			unsigned long long bytes)
{
	unsigned long long tenths;

	/* each unit from where the one below would round to 1000 */
	if (bytes >= 99950000000ULL) {
		snprintf(num, nn, "%llu", (bytes + 500000000ULL) /
					  1000000000ULL);
		*unit = T("GB");
	} else if (bytes >= 999500000ULL) {
		/* integers, so the mark is the language's alone; a whole
		 * number without its ".0" (64 GB) */
		tenths = (bytes + 50000000ULL) / 100000000ULL;
		if (tenths % 10)
			/* i18n: no */
			snprintf(num, nn, "%llu%c%llu", tenths / 10,
				 decimal_comma() ? ',' : '.', tenths % 10);
		else
			snprintf(num, nn, "%llu", tenths / 10);
		*unit = T("GB");
	} else if (bytes >= 999500ULL) {
		snprintf(num, nn, "%llu", (bytes + 500000ULL) / 1000000ULL);
		*unit = T("MB");
	} else {
		/* a file of a few bytes is not "0 KB" */
		snprintf(num, nn, "%llu", bytes && bytes < 500ULL ? 1ULL :
			 (bytes + 500ULL) / 1000ULL);
		*unit = T("KB");
	}
}

void sysinfo_size(char *dst, size_t n, unsigned long long bytes)
{
	char num[24];
	const char *unit;

	sysinfo_size_split(num, sizeof(num), &unit, bytes);
	snprintf(dst, n, "%s %s", num, unit);
}
