// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * launch_emu - the emulator a saved place, or the state the play time ended
 * on, is loaded in: the one that saved it, whatever is chosen for the game
 * now. A state is its emulator's own; another one may take it and go on with
 * a damaged game.
 */
#include <stdio.h>
#include <string.h>

#include "arcadedb.h"
#include "games.h"
#include "launch_int.h"
#include "positions.h"
#include "security.h"

/* The systems' second emulators, which keep their saves and states in
 * saves/.cores/<emulator>/: the same list as ra_second() in
 * x7-launch-retroarch.sh, which says what must be in it (tests/seconds holds
 * the two together) */
static const struct { const char *folder, *emu; } seconds[] = {
	{ "nes", "quicknes" }, { "nes", "nestopia" },
	{ "fds", "quicknes" }, { "fds", "nestopia" },
	{ "snes", "snes9x2002" }, { "snes", "snes9x2005_plus" },
	{ "snes", "snes9x2010" },
	{ "gb", "gearboy" }, { "gb", "tgbdual" }, { "gb", "mgba" },
	{ "gbc", "gearboy" }, { "gbc", "tgbdual" }, { "gbc", "mgba" },
	{ "gba", "mgba" }, { "gba", "vba_next" },
	{ "mastersystem", "gearsystem" }, { "mastersystem", "genesis_plus_gx" },
	{ "gamegear", "gearsystem" }, { "gamegear", "genesis_plus_gx" },
	{ "sg1000", "gearsystem" }, { "sg1000", "genesis_plus_gx" },
	{ "megadrive", "genesis_plus_gx" }, { "segacd", "genesis_plus_gx" },
	{ "pcengine", "mednafen_supergrafx" },
	{ "pcenginecd", "mednafen_supergrafx" },
	{ "lynx", "mednafen_lynx" },
	{ "psx", "pcsx_rearmed" },
	{ "neogeo", "geolith" },
	{ "pico8", "fake08" }, { "pico8", "retro8" },
	{ "mame", "mame2000" }, { "fbneo", "mame2000" },
	{ "amstradcpc", "crocods" },
	{ "c64", "vice_x64" },
};

int launch_emu_second(const char *folder, const char *emu)
{
	size_t i;

	for (i = 0; i < sizeof(seconds) / sizeof(seconds[0]); i++)
		if (!strcmp(folder, seconds[i].folder) &&
		    !strcmp(emu, seconds[i].emu))
			return 1;
	return 0;
}

static const char *installed(const struct gsystem *s, const char *emu)
{
	int i;

	for (i = 0; i < s->nemu; i++)
		if (!strcmp(s->emu[i], emu))
			return s->emu[i];
	return NULL;
}

/* The emulator a state with no name to it is of: it is from before a system
 * had second ones (or from the system before this one, which has none). Of
 * two first ones an arcade set says which; else, with a second one chosen
 * now, it cannot be told: NULL */
static const char *first_emu(const struct gsystem *s, const char *file,
			     const char *chosen)
{
	const char *first[G_MAX_EMU];
	struct arcade_info a;
	char set[32];
	int i, n = 0;

	if (!launch_emu_second(s->folder, chosen))
		return chosen;
	for (i = 0; i < s->nemu; i++)
		if (!launch_emu_second(s->folder, s->emu[i]))
			first[n++] = s->emu[i];
	if (n == 1)
		return first[0];
	if (n > 1 && !arcadedb_set_of(file, set, sizeof(set)) &&
	    !arcadedb_find_any(first, n, set, &a))
		return installed(s, a.core);
	return NULL;
}

const char *launch_emu_place(const struct gsystem *s, const char *entry,
			     const char *file, const char *chosen)
{
	char emu[X7POS_EMU_LEN];

	switch (positions_emu(s->folder, entry, emu)) {
	case 1:
		return installed(s, emu);
	case 0:
		return first_emu(s, file, chosen);
	default:		/* damaged: only one that cannot be wrong */
		return s->nemu == 1 ? chosen : NULL;
	}
}

const char *launch_emu_limit(const struct gsystem *s, const char *file,
			     const char *chosen)
{
	static const char dir[] = "/.cores/";
	const char *p = strstr(sec_resume_state(), dir), *emu;
	char name[32];

	if (p) {
		p += strlen(dir);
		snprintf(name, sizeof(name), "%.*s", (int)strcspn(p, "/"), p);
		emu = installed(s, name);
	} else {
		emu = first_emu(s, file, chosen);
	}
	/* (not there any more: resume_tick() sees that the state is not the
	 * running emulator's, and loads nothing) */
	return emu ? emu : chosen;
}
