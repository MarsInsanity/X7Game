// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * emus - the one table of emulators: the core's name (systems.txt), the name
 * people see, and the files it runs when it does not run all of its systems'.
 * And which of a system's emulators a game's file starts in.
 */
#ifndef X7_EMUS_H
#define X7_EMUS_H

struct gsystem;

/* the name people see ("Snes9x 2005"), NULL for a core not in the table */
const char *emus_name(const char *core);
/* 0: a program of its own, not a RetroArch core */
int emus_libretro(const char *core);
/* 1: the emulator runs a file of this name (every file, unless the table
 * says which) */
int emus_can_run(const char *core, const char *file);
/* the emulators of s that run <file>: their places in s->emu, in s->emu's
 * order, into idx (G_MAX_EMU). Returns how many */
int emus_for_file(const struct gsystem *s, const char *file, int *idx);
/* The emulator (its place in s->emu) that starts <file> of system s.
 * own: the game's own choice (NULL: none), it stays unless it cannot run the
 * file; one that is not installed any more gives the first that can, no
 * step between. Else, for an arcade set: sysdef (the system's saved default,
 * NULL: none) when it runs the set, else the first listed core that does,
 * and for a set no arcade core knows the system's other emulator. Else
 * sysdef, else the first that can run the file. When none can, the files
 * play no part: sysdef, else the first. s has at least one emulator. */
int emus_pick(const struct gsystem *s, const char *file, const char *own,
	      const char *sysdef);

#endif
