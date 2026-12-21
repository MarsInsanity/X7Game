// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * main - what main.c offers the other modules: the frame clock, the
 * way out to the text list and opening a system.
 */
#ifndef X7_MAIN_H
#define X7_MAIN_H

#include <signal.h>

/* asked to stop (SIGTERM/SIGHUP) */
extern volatile sig_atomic_t quit_sig;
/* a game or a repair took time: the frame clock resyncs */
extern int clock_reset;
#ifdef X7_HEADLESS
extern long long vm_now;	/* the test build's virtual clock */
#endif

long long now_ms(void);
void to_browser(void) __attribute__((noreturn));
void open_system(int i);
/* the Game page's list is another folder's now (games_dir_open(),
 * games_dir_up(), games_reveal()): read it again, start on place sel */
void list_folder_changed(int sel);
/* the folder move's half way: called from the draw path, after the
 * transition clock advances and before the list is rendered */
void fold_apply(void);
/* the Game page's list is the open folder's (a page that looked a game up
 * in its folder, as Storage does, left another one open): read it again,
 * the selection kept where it still is */
void list_resync(void);
/* X7DATA is back from a computer (usbxfer.c): the lists and settings are
 * read again; dirty: the repair question comes first */
void share_back(int dirty);
/* the same when only the idle remount finished (no transfer screen is
 * being left): an Apps/Settings page that is up stays up */
void share_back_keep(int dirty);
#ifdef X7_HEADLESS
/* the test build's line "x7fe: view <why> ...": the folder the Game page
 * lists and its entries (tests/frontend/subfolders.sh reads them) */
void view_dump(const char *why);
#endif

#endif
