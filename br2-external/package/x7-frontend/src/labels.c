// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * labels - the cartridge label (.x7l) cache: the games_label*() API
 * (declared in games.h) over the LRU of slots declared in labels.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "games.h"
#include "labels.h"
#include "tint.h"

struct label_slot lslot[LABELS];
unsigned long long lclock;
unsigned games_label_gen;

/* the automatic colour of a cached picture: computed when the picture is
 * loaded, so the per-frame path is just a slot lookup */
int games_label_auto(int i, int g, uint16_t *out)
{
	int j, si;

	if (i < 0 || i >= nshown)
		return 0;
	si = shown[i];
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si &&
		    lslot[j].game == g) {
			if (!lslot[j].auto_ok)
				return 0;
			if (out)
				*out = lslot[j].auto_color;
			return 1;
		}
	return 0;
}

/* ---------------------------------------------------------- the labels */

int games_label_state(int i, int g)
{
	int j, si;

	if (i < 0 || i >= nshown)
		return 2;	/* no such system: nothing to load */
	si = shown[i];
	if (g < 0 || g >= listn[si] || !lists[si])
		return 2;	/* no such game: nothing to load */
	if (lists[si][g].label_missing)
		return 2;	/* missing or bad: not tried again */
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si &&
		    lslot[j].game == g)
			return 1;
	return 0;
}

const uint16_t *games_label(int i, int g, int *w, int *h)
{
	int j, si;

	if (games_label_state(i, g) != 1)
		return NULL;
	si = shown[i];
	for (j = 0; j < LABELS; j++)
		if (lslot[j].live && lslot[j].sys == si &&
		    lslot[j].game == g) {
			lslot[j].used = ++lclock;
			if (w)
				*w = lslot[j].w;
			if (h)
				*h = lslot[j].h;
			return lslot[j].px;
		}
	return NULL;
}

int games_label_load(int i, int g)
{
	char base[600], key[512], path[1200], full[1200];
	const struct gsystem *s;
	struct ggame *gg;
	uint8_t head[8];
	uint16_t *px;
	uint16_t auto_c = 0;
	int w, h, j, k, st, si, auto_ok;
	long size;
	FILE *f;

	st = games_label_state(i, g);
	if (st == 1) {		/* cached: just newer */
		games_label(i, g, NULL, NULL);
		return 1;
	}
	if (st == 2)
		return 0;
	si = shown[i];
	s = games_get(i);
	gg = &lists[si][g];

	/* the key is the game's entry name in the system folder: the rom
	 * file name with its extension, or the sub-folder's name */
	{
		char tmp[600];

		snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
		path_of(base, sizeof(base), tmp);
	}
	if (strncmp(gg->file, base, strlen(base)) ||
	    gg->file[strlen(base)] != '/') {
		gg->label_missing = 1;
		return 0;
	}
	{
		const char *rel = gg->file + strlen(base) + 1;
		const char *slash = strchr(rel, '/');

		if (slash)
			snprintf(key, sizeof(key), "%.*s",
				 (int)(slash - rel), rel);
		else
			snprintf(key, sizeof(key), "%s", rel);
	}
	snprintf(path, sizeof(path), "%s/%s/media/x7/%s.x7l", ROMS,
		 s->folder, key);
	path_of(full, sizeof(full), path);

	f = fopen(full, "re");
	if (!f)
		goto missing;
	/* the header: "X7L1", the width and the height (u16 LE, 1..256),
	 * then the pixels; the file must hold exactly header + pixels */
	if (fread(head, 1, sizeof(head), f) != sizeof(head) ||
	    memcmp(head, "X7L1", 4)) {
		fclose(f);
		goto missing;
	}
	w = head[4] | head[5] << 8;
	h = head[6] | head[7] << 8;
	if (w < 1 || w > 256 || h < 1 || h > 256 ||
	    fseek(f, 0, SEEK_END) || (size = ftell(f)) !=
	    (long)sizeof(head) + (long)w * h * 2) {
		fclose(f);
		goto missing;
	}
	px = malloc((size_t)w * h * 2);
	if (!px) {
		fclose(f);
		return 0;	/* no memory: try again later */
	}
	if (fseek(f, (long)sizeof(head), SEEK_SET) ||
	    fread(px, 2, (size_t)w * h, f) != (size_t)w * h) {
		free(px);
		fclose(f);
		goto missing;
	}
	fclose(f);

	/* the automatic colour is read once, here */
	auto_ok = tint_from_picture(px, w, h, &auto_c);

	/* room for it: a free slot when there is one, else the least
	 * recently used slot out. A free slot must never lose to a
	 * cached one, so step to k when k is free, or (only while j
	 * holds a label) when k is less recently used than j. */
	j = 0;
	for (k = 1; k < LABELS; k++)
		if (!lslot[k].live ||
		    (lslot[j].live && lslot[k].used < lslot[j].used))
			j = k;
	if (lslot[j].live)
		free(lslot[j].px);
	lslot[j].live = 1;
	lslot[j].sys = si;
	lslot[j].game = g;
	lslot[j].px = px;
	lslot[j].w = w;
	lslot[j].h = h;
	lslot[j].auto_color = auto_c;
	lslot[j].auto_ok = auto_ok;
	lslot[j].used = ++lclock;
	games_label_gen++;	/* new pixels, maybe at a freed one's address */
	return 1;

missing:
	gg->label_missing = 1;	/* not tried again until opened again */
	return 0;
}

void games_label_free(void)
{
	int j;

	for (j = 0; j < LABELS; j++)
		if (lslot[j].live) {
			free(lslot[j].px);
			lslot[j].live = 0;
		}
}

void games_label_forget(int i)
{
	int g, si;

	if (i < 0 || i >= nshown)
		return;
	si = shown[i];
	if (!lists[si])
		return;
	for (g = 0; g < listn[si]; g++)
		lists[si][g].label_missing = 0;
}
