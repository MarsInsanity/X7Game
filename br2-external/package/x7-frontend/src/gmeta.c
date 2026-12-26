// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * gmeta - the compact per-game information of a gamelist.xml and the
 * on-demand description reader. The storage is a struct gmeta inside
 * every struct ggame, so it is built with the list, moves with it when
 * the list is sorted, and is freed with it.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "gamelist.h"
#include "games.h"
#include "gmeta.h"
#include "sysconf.h"

/* copy the text [src, end) into dst (capacity cap, NUL included) without
 * cutting a UTF-8 character in half; a broken sequence counts as its
 * lead byte alone, so a bad byte from the card is kept as it is. A NUL
 * before end also ends the text. Returns the bytes written. */
static size_t gm_copy(char *dst, size_t cap, const char *src, const char *end)
{
	size_t n = 0;

	if (!end)
		end = src + strlen(src);
	while (src + n < end && src[n] && n < cap - 1) {
		unsigned char c = (unsigned char)src[n];
		size_t k = c < 0x80 ? 1 : c >= 0xF0 ? 4 :
			   c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
		size_t i;

		if (n + k > cap - 1)
			break;
		for (i = 1; i < k; i++)
			if (src + n + i >= end || !src[n + i] ||
			    ((unsigned char)src[n + i] & 0xC0) != 0x80)
				break;
		if (i < k) {
			dst[n] = src[n];	/* the lead byte alone */
			n++;
			continue;
		}
		memcpy(dst + n, src + n, k);
		n += k;
	}
	dst[n] = 0;
	return n;
}

/* trim ASCII whitespace off both ends of the range */
static void gm_trim(const char **s, const char **e)
{
	while (*s < *e && (**s == ' ' || **s == '\t' || **s == '\r' ||
			   **s == '\n'))
		(*s)++;
	while (*e > *s && ((*e)[-1] == ' ' || (*e)[-1] == '\t' ||
			  (*e)[-1] == '\r' || (*e)[-1] == '\n'))
		(*e)--;
}

/* a whole trimmed text into dst */
static void gm_text(char *dst, size_t cap, const char *s)
{
	const char *e = s + strlen(s);

	gm_trim(&s, &e);
	gm_copy(dst, cap, s, e);
}

/* ScreenScraper's 0..1 as 0..10 half-stars. Only a plain decimal is a
 * rating (digits and one '.'): "nan", "inf", hex floats, signs and
 * exponents are none (the build's -ffast-math would not let a NaN test
 * catch them). Above 1 is clamped, so a scraper that writes 1.7 still
 * gives a full rating rather than a broken bar. */
static int8_t gm_rating(const char *s)
{
	const char *e;
	int digits = 0, dots = 0;
	double v;

	if (!s)
		return -1;
	while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
		s++;
	for (e = s; (*e >= '0' && *e <= '9') || *e == '.'; e++) {
		if (*e == '.')
			dots++;
		else
			digits++;
	}
	if (!digits || dots > 1)
		return -1;
	while (*e == ' ' || *e == '\t' || *e == '\r' || *e == '\n')
		e++;
	if (*e)			/* "0.5x": not a rating */
		return -1;
	v = strtod(s, NULL);
	if (v > 1)
		v = 1;
	return (int8_t)(v * 10 + 0.5);
}

/* the year of a releasedate like 19920101T000000: its first four
 * digits, or 0 when they are not there or are all zero */
static uint16_t gm_year(const char *s)
{
	uint16_t y;
	int i;

	if (!s)
		return 0;
	for (i = 0; i < 4; i++)
		if (s[i] < '0' || s[i] > '9')
			return 0;
	y = (uint16_t)((s[0] - '0') * 1000 + (s[1] - '0') * 100 +
		       (s[2] - '0') * 10 + (s[3] - '0'));
	return y;
}

/* the first genre of a value like "Racing, Driving": cut at the first
 * ',' or '/', as the scraper's genre is a list */
static void gm_genre(char *dst, size_t cap, const char *s)
{
	const char *e = s + strcspn(s, ",/");

	gm_trim(&s, &e);
	gm_copy(dst, cap, s, e);
}

void gmeta_clear(struct gmeta *m)
{
	memset(m, 0, sizeof(*m));
	m->rating = -1;
}

void gmeta_fill(struct gmeta *m, const char *rating, const char *releasedate,
		const char *genre, const char *players, const char *developer,
		const char *publisher)
{
	gmeta_clear(m);
	m->rating = gm_rating(rating);
	m->year = gm_year(releasedate);
	if (genre)
		gm_genre(m->genre, sizeof(m->genre), genre);
	if (players)
		gm_text(m->players, sizeof(m->players), players);
	if (developer)
		gm_text(m->developer, sizeof(m->developer), developer);
	if (publisher)
		gm_text(m->publisher, sizeof(m->publisher), publisher);
}

/* ------------------------------------------------------ what is hidden */

int gmeta_hide_nongames(void)
{
	return sysconf_get_bool(SC_HIDE_NONGAMES, 1);
}

int gmeta_hide_unscraped(void)
{
	return sysconf_get_bool(SC_HIDE_UNSCRAPED, 0);
}

int gmeta_hiding(void)
{
	return gmeta_hide_nongames() || gmeta_hide_unscraped();
}

int gmeta_set_hide(const char *which, int on)
{
	return sysconf_set_int(which, on ? 1 : 0);
}

static int hides_with(const struct gmeta *m, int nongames, int unscraped)
{
	if (nongames && (m->flags & (GMETA_NOTGAME | GMETA_HIDDEN)))
		return 1;
	return unscraped && (m->flags & GMETA_SCRAPED) &&
	       !(m->flags & GMETA_LISTED);
}

int gmeta_hides(const struct gmeta *m)
{
	return hides_with(m, gmeta_hide_nongames(), gmeta_hide_unscraped());
}

static const char *skip_blanks(const char *s)
{
	while (*s == ' ' || *s == '\t')
		s++;
	return s;
}

int gmeta_notgame_name(const char *name)
{
	const char *s;

	if (!name)
		return 0;
	s = skip_blanks(name);
	if (strncasecmp(s, "zzz", 3))
		return 0;
	s = skip_blanks(s + 3);
	if (*s != '(')
		return 0;
	s = skip_blanks(s + 1);
	if (strncasecmp(s, "notgame", 7))
		return 0;
	return *skip_blanks(s + 7) == ')';
}

int gmeta_true(const char *s)
{
	const char *e;
	size_t n;

	if (!s)
		return 0;
	s = skip_blanks(s);
	for (e = s; *e && *e != ' ' && *e != '\t' && *e != '\r' && *e != '\n';
	     e++)
		;
	n = (size_t)(e - s);
	return (n == 4 && !strncasecmp(s, "true", 4)) ||
	       (n == 3 && !strncasecmp(s, "yes", 3)) ||
	       (n == 1 && *s == '1');
}

int gmeta_keep_shown(struct ggame *g, int n)
{
	/* the settings once, not once a game (a set holds thousands) */
	int nongames = gmeta_hide_nongames(), unscraped = gmeta_hide_unscraped();
	int i, k = 0;

	if (!nongames && !unscraped)
		return n;
	for (i = 0; i < n; i++) {
		if (hides_with(&g[i].meta, nongames, unscraped))
			continue;
		if (k != i)
			g[k] = g[i];
		k++;
	}
	return k;
}

const struct gmeta *gmeta_get(int sys, int game)
{
	const struct ggame *g;
	int n;

	if (games_is_favorites(sys))
		return games_real_meta(sys, game);
	g = games_list(sys, &n);
	if (!g || game < 0 || game >= n)
		return NULL;
	return &g[game].meta;
}

int gmeta_desc(int sys, int game, char *buf, size_t n)
{
	const struct ggame *g;
	const struct gsystem *s;
	char tmp[600], base[600], entry[G_ENTRY_MAX];
	int ng, ri = sys;

	if (!buf || !n)
		return -1;
	if (games_is_favorites(sys)) {
		if (games_real(sys, game, &ri, entry, sizeof(entry)))
			return -1;
		if (!games_real_meta(sys, game))
			return -1;
	}
	g = games_list(sys, &ng);
	if (!g || game < 0 || game >= ng)
		return -1;
	s = games_get(ri);
	if (!s)
		return -1;
	snprintf(tmp, sizeof(tmp), "%s/%s", ROMS, s->folder);
	path_of(base, sizeof(base), tmp);
	/* none when the list was built: nothing to read */
	if (!g[game].meta.desc_len)
		return -1;
	/* just its place in the file; the whole file only when the file
	 * changed since the list was built */
	{
		int rc = gamelist_desc_at(base, g[game].meta.gl_size,
					  g[game].meta.desc_off,
					  g[game].meta.desc_len, buf, n);

		if (rc != -2)
			return rc;
	}
	/* (a game that was a folder's one game: the folder's element too) */
	return gamelist_desc(base, g[game].file,
			     g[game].lklen ? g[game].lklen : g[game].klen,
			     buf, n);
}
