// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * biospage - Settings > System > BIOS Checklist, and the page A opens.
 * See docs/USER-GUIDE.md.
 */
#ifndef X7_BIOSPAGE_H
#define X7_BIOSPAGE_H

#include "page.h"

extern const struct page_def pd_bios;

/* a game of the system <folder> did not start: 1 when a BIOS file that the
 * system needs is not on the card */
int biospage_lacks(const char *folder);

#endif
