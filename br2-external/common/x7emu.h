// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7emu - the session with the emulator that runs, in one place: compiled
 * into the frontend (ingame.c, launch_play.c), x7-position and x7-hwmon.
 *
 * x7-launch makes a FIFO, the emulator's stdin, and our programs write it
 * commands, a line each. The emulator says what runs in the info file:
 *   emu=retroarch|pcsx4all
 *   state=<save state file, %d for the slot, %% for %>
 *   cheats=<its cheat file>
 *   last=save|load <slot> ok|fail	the last one's result
 * It is written once the game is up: no state command may go before that
 * (docs/CONTRACTS.md, "The emulator's commands"). The emulator wrote it, for
 * a libretro port code from the card: nothing in it is trusted.
 *
 * The callers give the paths: the test builds have others.
 */
#ifndef X7EMU_H
#define X7EMU_H

#include <stddef.h>
#include <stdio.h>

#define X7EMU_CMD	"/run/x7-emu.cmd"
#define X7EMU_INFO	"/run/x7-emu.info"
#define X7EMU_CORE	"/run/x7-emu.core"	/* x7-launch: the game's emulator */

/* The state slots that are ours. 1 to 9 are the in-game menu's and 0 is its
 * quick save; both emulators take up to 99 */
#define X7EMU_LIMIT_SLOT	10	/* the time's-up state */
#define X7EMU_POS_SLOT		99	/* a saved position's (x7pos.h) */

/* ------------------------------------------------------------- sending */

enum {
	X7EMU_SENT,
	X7EMU_FULL,		/* the emulator reads nothing just now */
	X7EMU_NOBODY		/* no FIFO, nobody has it open, no FIFO at
				   that name (errno may say why) */
};

/* The command FIFO, open for writing; the caller closes it. Never made here,
 * and never waited for. -1: no FIFO, a link or a plain file in its place, or
 * nobody has it open */
int x7emu_open(const char *path);

/* Whole lines, all of them or none: at most PIPE_BUF bytes. A full FIFO is
 * tried again for wait_ms; nothing else blocks */
int x7emu_write(int fd, const char *text, int wait_ms);

/* The two in one, for a program with one thing to say */
int x7emu_send(const char *path, const char *text, int wait_ms);

/* ------------------------------------------------------- the info file */

/* A line of it holds at most X7EMU_LINE_MAX - 1 bytes: a longer one is
 * skipped whole, never read in parts that could pass for lines of their own.
 * No more than X7EMU_INFO_BYTES of the file are read */
#define X7EMU_LINE_MAX		1024
#define X7EMU_INFO_BYTES	(16 << 10)

/* One value: key is the whole prefix ("state="). The first such line wins;
 * one with nothing after the key says nothing. 0 with the value in dst, -1
 * when there is no such line or it does not fit n */
int x7emu_info_get(const char *path, const char *key, char *dst, size_t n);
/* The same in what is left of f, for a program that has read the file */
int x7emu_info_find(FILE *f, const char *key, char *dst, size_t n);

/* The next line of f without its line end (LF or CR LF), into buf; *left:
 * the bytes the file may still give. 0 at the end, or the budget spent */
int x7emu_next_line(char *buf, size_t n, FILE *f, size_t *left);

/* A last= value: "save <slot> ok|fail", the slot as digits (0..999, none
 * else), one space, "ok" or "fail" and nothing more. 0 ok, -1 anything
 * else (a load's result too) */
int x7emu_last_save(const char *s, int *slot, int *ok);

/* -------------------------------------------------- the state's file */

/* 1: s is a state= pattern the frontend takes. It runs as root and builds
 * file names from it, so: at most X7EMU_PATTERN_MAX bytes; an absolute path
 * on the data partition (/share/, or x7-launch's /tmp/x7-system/ without
 * one); no control character; plain names (no empty, "." or ".." part); '%'
 * only as "%%" (a percent) or the one "%d" (the slot), which is in the
 * file's name, not in a folder's. It is never given to printf() */
#define X7EMU_PATTERN_MAX	480
int x7emu_state_pattern_ok(const char *s);

/* The strict filler: the state file of slot. X7EMU_NO_NUMBER leaves the
 * number out: RetroArch's slot 0 has none in its name. 0 ok, -1 not a
 * pattern x7emu_state_pattern_ok() takes, or it does not fit n */
#define X7EMU_NO_NUMBER	(-1)
int x7emu_state_path(char *dst, size_t n, const char *pattern, int slot);

/* The lenient one, for x7-position, which only looks whether that file
 * changes: "%d" is the slot, "%%" a percent, anything else is left as it is.
 * RetroArch writes patterns the strict one refuses (a very long path, a DEL
 * in a name), and their games can be saved too. 0 = it fits */
int x7emu_state_path_lenient(char *out, size_t len, const char *pattern,
			     int slot);

#endif
