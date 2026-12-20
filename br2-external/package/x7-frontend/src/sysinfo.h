// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * sysinfo - what the system says about itself, for the About page and the
 * Settings list: the release, the kernel, the up time, the battery, the
 * data partition, the SD card and the memory. Every file is read through
 * path_of(), so a test build reads a fake tree.
 */
#ifndef X7_SYSINFO_H
#define X7_SYSINFO_H

#include <stddef.h>

struct sys_battery {
	int pct;		/* 0..100, -1 when unreadable */
	int charging;		/* the charger is plugged in */
};

struct sys_sd {
	unsigned long long bytes;	/* 0 when unknown */
	char name[32];			/* "" when the card has none */
	char maker[32];
};

/* "<h>:<mm>:<ss>", the hours as many digits as they need */
void sysinfo_uptime(char *dst, size_t n);
void sysinfo_kernel(char *dst, size_t n);	/* uname's release */
/* "R36SX" and, when the boot files can be read, their variant: plain or
 * V2.7 protected (the hardware itself cannot be told apart) */
void sysinfo_model(char *dst, size_t n);
/* The version and the commit the image was built from, as
 * /etc/x7game-release has them (where x7-status takes the version
 * from); "unknown" for what is missing. */
void sysinfo_version(char *dst, size_t n);
void sysinfo_build(char *dst, size_t n);
void sysinfo_battery(struct sys_battery *b);
/* X7DATA (/share): 0 ok, -1 not readable or not mounted as a partition
 * of its own */
int  sysinfo_data(unsigned long long *total, unsigned long long *avail);
/* 1 when path is on a file system mounted read-only: the read-only flags
 * of the mount the kernel's mount table (/proc/self/mountinfo) puts it in,
 * the mount's own ro option or the superblock's (after " - ", as
 * errors=remount-ro puts ro there while the mount field stays rw). 0 when
 * read-write, or when it cannot be told. */
int  sysinfo_mount_ro(const char *path);
void sysinfo_sd(struct sys_sd *sd);
/* memory a program can still get, and the total; 0 ok, -1 unreadable */
int  sysinfo_ram(unsigned long long *avail, unsigned long long *total);
/* "128 GB", "37.6 GB", "655 MB", "12 KB": decimal units, as cards are
 * sold, in the UI language ("37,6 Go"); every size the UI shows */
void sysinfo_size(char *dst, size_t n, unsigned long long bytes);
/* the same, the number and its unit apart (the Storage page's figure) */
void sysinfo_size_split(char *num, size_t nn, const char **unit,
			unsigned long long bytes);

#endif
