// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * emus - the table of emulators and the choice between a system's (emus.h).
 */
#include <string.h>
#include <strings.h>

#include "arcadedb.h"
#include "emus.h"
#include "games.h"

/* core, the name people see, the extensions it runs (NULL: whatever its
 * systems list; else separated by spaces, without the dot).
 * i18n: product names and file extensions, never translated */
static const struct emu_info {
	const char *core, *name, *files;
} table[] = {
	/* i18n: no */
	{ "81", "EightyOne", NULL },
	{ "a5200", "a5200", NULL },
	{ "ardens", "Ardens", NULL },
	{ "atari800", "Atari800", NULL },
	{ "bluemsx", "blueMSX", NULL },
	{ "cap32", "Caprice32", NULL },
	{ "castaway", "CaSTaway", NULL },
	{ "crocods", "CrocoDS", NULL },
	{ "dosbox_pure", "DOSBox Pure", NULL },
	{ "fake08", "FAKE-08", NULL },
	{ "fbalpha2012_cps1", "FB Alpha 2012 CPS-1", NULL },
	{ "fbalpha2012_cps2", "FB Alpha 2012 CPS-2", NULL },
	{ "fbalpha2012_cps3", "FB Alpha 2012 CPS-3", NULL },
	/* i18n: no */
	{ "fbalpha2012_neogeo", "FB Alpha 2012 Neo Geo", "zip 7z" },
	{ "fceumm", "FCEUmm", NULL },
	{ "freechaf", "FreeChaF", NULL },
	{ "freeintv", "FreeIntv", NULL },
	/* i18n: no */
	{ "frodo", "Frodo", "d64 t64 x64 p00 lnx zip" },
	{ "fuse", "Fuse", NULL },
	{ "gambatte", "Gambatte", NULL },
	{ "gearboy", "Gearboy", NULL },
	{ "gearcoleco", "Gearcoleco", NULL },
	{ "gearsystem", "Gearsystem", NULL },
	{ "genesis_plus_gx", "Genesis Plus GX", NULL },
	/* i18n: no */
	{ "geolith", "Geolith", "neo" },
	{ "gpsp", "gpSP", NULL },
	{ "gw", "GW", NULL },
	{ "handy", "Handy", NULL },
	{ "j2me", "FroggyKVM", NULL },
	{ "jaxe", "JAXE", NULL },
	{ "lowresnx", "LowRes NX", NULL },
	{ "mame2000", "MAME 2000", NULL },
	{ "mednafen_lynx", "Beetle Lynx", NULL },
	{ "mednafen_pce_fast", "Beetle PCE Fast", NULL },
	{ "mednafen_pcfx", "Beetle PC-FX", NULL },
	{ "mednafen_supergrafx", "Beetle SuperGrafx", NULL },
	{ "mednafen_vb", "Beetle VB", NULL },
	{ "mednafen_wswan", "Beetle WonderSwan", NULL },
	{ "mgba", "mGBA", NULL },
	{ "nestopia", "Nestopia", NULL },
	{ "o2em", "O2EM", NULL },
	{ "openbor", "OpenBOR", NULL },
	{ "pcsx4all", "PCSX4All", NULL },
	{ "pcsx_rearmed", "PCSX ReARMed", NULL },
	{ "pcsx_remipsed", "PCSX-ReMIPSed", NULL },
	{ "pico286", "Pico-286", NULL },
	{ "picante8", "Picante8", NULL },
	{ "picodrive", "PicoDrive", NULL },
	{ "pokemini", "PokeMini", NULL },
	{ "pokket", "Pokket", NULL },
	{ "potator", "Potator", NULL },
	{ "prosystem", "ProSystem", NULL },
	{ "quasi88", "QUASI88", NULL },
	/* i18n: no */
	{ "quicknes", "QuickNES", "nes zip" },
	{ "race", "RACE", NULL },
	{ "retro8", "Retro8", NULL },
	{ "scummvm", "ScummVM", NULL },
	{ "snes9x2002", "Snes9x 2002", NULL },
	{ "snes9x2005", "Snes9x 2005", NULL },
	{ "snes9x2005_plus", "Snes9x 2005 Plus", NULL },
	{ "snes9x2010", "Snes9x 2010", NULL },
	{ "stella2014", "Stella 2014", NULL },
	{ "tgbdual", "TGB Dual", NULL },
	{ "theodore", "Theodore", NULL },
	{ "tic80", "TIC-80", NULL },
	{ "uae", "UAE", NULL },
	{ "vaporspec", "VaporSpec", NULL },
	{ "vba_next", "VBA-Next", NULL },
	{ "vecx", "vecx", NULL },
	{ "vice_x64", "VICE", NULL },
	{ "vice_xvic", "VICE", NULL },
	{ "x1", "X Millennium", NULL },
};

static const struct emu_info *info(const char *core)
{
	size_t i;

	for (i = 0; i < sizeof(table) / sizeof(table[0]); i++)
		if (!strcmp(table[i].core, core))
			return &table[i];
	return NULL;
}

const char *emus_name(const char *core)
{
	const struct emu_info *e = info(core);

	return e ? e->name : NULL;
}

int emus_libretro(const char *core)
{
	return strcmp(core, "pcsx4all") && strcmp(core, "pico286");
}

int emus_can_run(const char *core, const char *file)
{
	const struct emu_info *e = info(core);
	const char *p, *name, *dot;
	size_t n;

	if (!e || !e->files)
		return 1;
	name = strrchr(file, '/');
	dot = strrchr(name ? name + 1 : file, '.');
	if (!dot)
		return 0;
	n = strlen(++dot);
	for (p = e->files; *p; p += *p == ' ') {
		size_t k = strcspn(p, " ");

		if (k == n && !strncasecmp(p, dot, n))
			return 1;
		p += k;
	}
	return 0;
}

int emus_for_file(const struct gsystem *s, const char *file, int *idx)
{
	int i, n = 0;

	for (i = 0; i < s->nemu; i++)
		if (emus_can_run(s->emu[i], file))
			idx[n++] = i;
	return n;
}

/* the place of an installed emulator in s->emu, -1 none */
static int place(const struct gsystem *s, const char *core)
{
	int i;

	for (i = 0; core && i < s->nemu; i++)
		if (!strcmp(core, s->emu[i]))
			return i;
	return -1;
}

int emus_pick(const struct gsystem *s, const char *file, const char *own,
	      const char *sysdef)
{
	int can[G_MAX_EMU], n = emus_for_file(s, file, can);
	int def = place(s, sysdef), i = place(s, own);

	if (i >= 0 && emus_can_run(s->emu[i], file))
		return i;
	if (own && i < 0)	/* not installed any more */
		return n ? can[0] : 0;
	/* an arcade set: a core that runs it, the system's default first */
	if (s->nemu > 1 && n) {
		const char *cores[G_MAX_EMU + 1];
		struct arcade_info a;
		char set[32];
		int k = 0;

		if (def >= 0 && emus_can_run(s->emu[def], file))
			cores[k++] = s->emu[def];
		for (i = 0; i < n; i++)
			cores[k++] = s->emu[can[i]];
		if (!arcadedb_set_of(file, set, sizeof(set)) &&
		    !arcadedb_find_any(cores, k, set, &a) &&
		    (i = place(s, a.core)) >= 0)
			return i;
		/* no arcade core knows it: of a system that has some, one
		 * that is none (Geolith, MAME 2000) */
		for (i = 0; i < s->nemu; i++)
			if (arcadedb_is_core(s->emu[i]))
				break;
		if (i < s->nemu) {
			if (def >= 0 && !arcadedb_is_core(s->emu[def]) &&
			    emus_can_run(s->emu[def], file))
				return def;
			for (i = 0; i < n; i++)
				if (!arcadedb_is_core(s->emu[can[i]]))
					return can[i];
		}
	}
	if (def >= 0 && (!n || emus_can_run(s->emu[def], file)))
		return def;
	return n ? can[0] : 0;
}
