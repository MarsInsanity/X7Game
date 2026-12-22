// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * cfgwrite - the atomic whole-file write settings.c and sysconf.c share.
 * See cfgwrite.c; the parsers, the line matching, the rollback and the
 * deferral of a burst of changes stay in those two modules.
 */
#ifndef X7_CFGWRITE_H
#define X7_CFGWRITE_H

/* Write raw[0..n-1], in order, to path. A NULL entry is skipped (a line
 * the module has marked dead but not compacted yet). Every line goes as
 * it is, its ending included; one that is not the last and has no '\n'
 * gets one, so it cannot run into the next, while the last keeps what it
 * has. The bytes go to a hidden sibling temp file, are fsynced, renamed
 * over path and synced. 0 ok; -1 when the temp file could not be made or
 * written, the rename failed, or the path is too long for its name: path
 * is then untouched and the temp file removed. */
int cfgwrite_file(const char *path, const char *const *raw, int n);

/* The folder the file goes in is there. X7DATA unmounted leaves its mount
 * point without it: a file missing then is not an empty one. */
int cfgwrite_folder(const char *path);

#endif
