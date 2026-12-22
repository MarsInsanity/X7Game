// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * storage - Settings > Storage: the card's categories on a bar standing on
 * a shelf (the picked one slides out like a drawer, the labels lie on the
 * shelf), what is used and free on the shelf's front; A opens the picked
 * category (Games: the games with their files, saves and states, each one's
 * media on a shelf of its own; Saves: by game; Photos newest first; Music,
 * Video, Books and Other biggest first; BIOS and System: what they are),
 * X the clean-ups (Clear the cache, Delete old save states) or a game's
 * delete choices. The numbers come from storscan.c: the last result from
 * its cache at once, a new scan behind it a few milliseconds a frame.
 *
 * pd_storage (setpages.h) is the page the Settings list opens.
 */
#ifndef X7_STORAGE_H
#define X7_STORAGE_H

struct page;

/* everything the Storage pages hold goes (the scan, the model, the
 * shelves): when the Storage page closes, when the Settings tab is left,
 * before a game or an app. The pages open it again when they are shown */
void storage_release(void);
/* 1 when p is the Storage page or one of its own pages: built from what
 * the card held when it opened, so a card read again closes it back to
 * Settings */
int storage_on_page(const struct page *p);

#endif
