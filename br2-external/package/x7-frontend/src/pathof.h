// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * pathof - path_of(), for every layer that opens a file. Each program
 * defines it itself (games.c; x7ui_core.c for x7ui and libx7ui).
 */
#ifndef X7_PATHOF_H
#define X7_PATHOF_H

#include <stddef.h>

/* prefix every absolute path with $X7FE_ROOT in a headless build */
void path_of(char *dst, size_t n, const char *path);

#endif
