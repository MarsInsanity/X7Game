// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * mempage - Settings > Memory: the RAM in use and where it goes (a bar of
 * five parts, the picked part's numbers, the processes largest first, the
 * last game's peak). The numbers are memstat.c's; they are read when the
 * page opens and every two seconds while it is on top, never while it is
 * closed.
 */
#ifndef X7_MEMPAGE_H
#define X7_MEMPAGE_H

#include <stddef.h>

struct page_def;

extern const struct page_def pd_memory;

/* the Settings list's line: "117 MB RAM - 21 MB free" (MemTotal and
 * MemFree: the page's total and its Free part), one small read */
void mempage_sub(char *dst, size_t n);

#endif
