// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * arcadedb - built-in names for arcade sets (see arcadedb.h).
 *
 * The table is one row per set, sorted by core and then set name, so a
 * lookup is a binary search; the strings live once in a pool the rows
 * point into with small offsets. A clone's name is its title and, in
 * brackets, what tells it apart (its region or revision), so the title is
 * stored once for a parent and all its clones.
 */
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "arcadedb.h"
#ifndef ARCADEDB_LOOKUP_ONLY
#include "games.h"
#include "gmeta.h"
#endif
/* the table itself, with struct arcade_db_row (28 bytes a row) */
#include "arcade_db.h"

#define NCORES	((int)(sizeof(arcade_db_cores) / sizeof(arcade_db_cores[0])))

static const char *pool(uint32_t off)
{
	return off < ARCADE_DB_POOL ? arcade_db_pool + off : "";
}

static int core_index(const char *core)
{
	int i;

	for (i = 0; i < NCORES; i++)
		if (!strcmp(arcade_db_cores[i], core))
			return i;
	return -1;
}

static void fill(const struct arcade_db_row *r, struct arcade_info *out)
{
	const char *base = pool(r->base), *qual = pool(r->qual);

	if (qual[0])
		snprintf(out->name, sizeof(out->name), "%s (%s)", base, qual);
	else
		snprintf(out->name, sizeof(out->name), "%s", base);
	out->core = arcade_db_cores[r->core];
	out->set = pool(r->set);
	out->parent = pool(r->parent);
	out->maker = pool(r->maker);
	out->genre = r->genre < sizeof(arcade_db_genres) /
		sizeof(arcade_db_genres[0]) ? arcade_db_genres[r->genre] : "";
	out->year = r->year;
	out->players = r->players;
	out->is_bios = !!(r->flags & ARCADE_BIOS);
	out->is_clone = !!(r->flags & ARCADE_CLONE);
	out->rom_cache = !!(r->flags & ARCADE_ROM_CACHE);
	out->rom_cache_secs = out->rom_cache ? ARCADE_CACHE_SECS(r->flags) : 0;
}

int arcadedb_find(const char *core, const char *set, struct arcade_info *out)
{
	char key[32];
	int c = core ? core_index(core) : -1, lo = 0, hi = ARCADE_DB_ROWS - 1;
	size_t i, n = set ? strlen(set) : 0;

	/* set names are short, lower case: anything else is no set */
	if (c < 0 || !n || n >= sizeof(key))
		return -1;
	for (i = 0; i < n; i++)
		key[i] = (char)tolower((unsigned char)set[i]);
	key[n] = 0;
	while (lo <= hi) {
		int mid = lo + (hi - lo) / 2, d;
		const struct arcade_db_row *r = &arcade_db_rows[mid];

		d = (int)r->core - c;
		if (!d)
			d = strcmp(pool(r->set), key);
		if (!d) {
			if (out)
				fill(r, out);
			return 0;
		}
		if (d < 0)
			lo = mid + 1;
		else
			hi = mid - 1;
	}
	return -1;
}

int arcadedb_find_any(const char *const *cores, int ncores, const char *set,
		      struct arcade_info *out)
{
	int i;

	for (i = 0; i < ncores; i++)
		if (!arcadedb_find(cores[i], set, out))
			return 0;
	return -1;
}

int arcadedb_count(void)
{
	return ARCADE_DB_ROWS;
}

int arcadedb_get(int i, struct arcade_info *out)
{
	if (i < 0 || i >= ARCADE_DB_ROWS)
		return -1;
	fill(&arcade_db_rows[i], out);
	return 0;
}

void arcadedb_bytes(size_t *rows, size_t *strings)
{
	*rows = sizeof(arcade_db_rows);
	*strings = sizeof(arcade_db_pool);
}

int arcadedb_set_of(const char *file, char *dst, size_t n)
{
	const char *b = strrchr(file, '/'), *dot;
	size_t len;

	b = b ? b + 1 : file;
	dot = strrchr(b, '.');
	len = dot && dot != b ? (size_t)(dot - b) : strlen(b);
	if (!len || len >= n)
		return -1;
	memcpy(dst, b, len);
	dst[len] = 0;
	return 0;
}

int arcadedb_is_core(const char *core)
{
	return core && core_index(core) >= 0;
}

#ifndef ARCADEDB_LOOKUP_ONLY
/* the metadata the gamelist would have given: one "players" text the way
 * the scraper writes it ("1-2"), the maker as developer and publisher */
static void meta_from(struct gmeta *m, const struct arcade_info *a)
{
	char players[8] = "", year[8] = "";

	if (a->players == 1)
		snprintf(players, sizeof(players), "1");
	else if (a->players > 1)
		snprintf(players, sizeof(players), "1-%u", (unsigned)a->players);
	if (a->year)
		snprintf(year, sizeof(year), "%04u", (unsigned)a->year);
	gmeta_fill(m, NULL, year[0] ? year : NULL, a->genre[0] ? a->genre : NULL,
		   players[0] ? players : NULL, a->maker[0] ? a->maker : NULL,
		   a->maker[0] ? a->maker : NULL);
}

int arcadedb_apply(const char *const *cores, int ncores, struct ggame *g,
		   int ng)
{
	struct arcade_info a;
	char set[32];
	int i, named = 0;

	for (i = 0; i < ng; i++) {
		uint8_t flags = g[i].meta.flags;

		if (arcadedb_set_of(g[i].file, set, sizeof(set)) ||
		    arcadedb_find_any(cores, ncores, set, &a)) {
#ifdef GMETA_UNSUPPORTED
			/* no core of the system runs it (a newer MAME's set):
			 * listed, but marked, gamelist or not */
			g[i].meta.flags = flags | GMETA_UNSUPPORTED;
#endif
			continue;
		}
		if (flags & GMETA_LISTED)
			continue;	/* the gamelist's entry wins */
		snprintf(g[i].name, sizeof(g[i].name), "%s", a.name);
		/* gmeta_fill() starts from empty: the gamelist's marks (a
		 * scraped folder) come back, and a BIOS is a non-game. An
		 * unlisted game has no description to keep. */
		meta_from(&g[i].meta, &a);
		g[i].meta.flags = flags | (a.is_bios ? GMETA_NOTGAME : 0);
		named++;
	}
	return named;
}

int arcadedb_apply_folder(const char *folder, struct ggame *g, int ng)
{
	const char *cores[G_MAX_EMU];
	/* every system, not only the shown ones: none is shown yet while
	 * games_init() counts them */
	const struct gsystem *s = games_sys_folder(folder);
	int k, nc = 0;

	if (!s)
		return 0;
	for (k = 0; k < s->nemu && k < G_MAX_EMU; k++)
		if (core_index(s->emu[k]) >= 0)
			cores[nc++] = s->emu[k];
	return nc ? arcadedb_apply(cores, nc, g, ng) : 0;
}
#endif
