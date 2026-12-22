// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * bootfile - the small files the frontend keeps on the boot partition
 * (/boot/x7game/...): the clock for the next start and the theme mirror.
 * The boot partition is FAT and mounted before the frontend starts.
 */
#ifndef X7_BOOTFILE_H
#define X7_BOOTFILE_H

#include <stddef.h>

/* Replace the file (a /boot/x7game/... path, through path_of()) with text:
 * a hidden temporary file next to it, synced, renamed over it, then the
 * file and the directory synced. 0 ok, -1 not written (the old file, if
 * any, is left as it was). */
int bootfile_write(const char *path, const char *text);

/* remove it, the removal on the card as a write is: 0 gone or was not there,
 * -1 it is still there */
int bootfile_remove(const char *path);

/* Read at most n - 1 bytes of the file into buf, NUL-terminated.
 * The number of bytes read, or -1 when there is no file to read. */
int bootfile_read(const char *path, char *buf, size_t n);

#endif
