// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * gmeta - the extra game information the scraper writes into a
 * gamelist.xml (rating, year, genre, players, developer, publisher),
 * kept small in the game list itself, and the description, which is
 * read from the card only when a page asks for it.
 *
 * The fields are copied into struct ggame when the list is built, so
 * they live and go with the list. The description is deliberately not
 * kept: a full set of descs would be megabytes of the console's few
 * MiB.
 */
#ifndef X7_GMETA_H
#define X7_GMETA_H

#include <stddef.h>
#include <stdint.h>

/* the stored text sizes, without the NUL: 24 and 32 bytes are enough
 * for the values the scraper writes, and the cuts never split a UTF-8
 * character */
#define GMETA_GENRE_MAX		24
#define GMETA_PLAYERS_MAX	8
#define GMETA_NAME_MAX		32	/* developer and publisher */

struct gmeta {
	int8_t rating;		/* 0..10 half-stars, -1 none */
	uint16_t year;		/* 0 none */
	char genre[GMETA_GENRE_MAX + 1];
	char players[GMETA_PLAYERS_MAX + 1];
	char developer[GMETA_NAME_MAX + 1];
	char publisher[GMETA_NAME_MAX + 1];
	/* where the <desc> text is in the gamelist.xml (desc_len 0: none),
	 * and the file's size then, so the description is read alone */
	uint32_t desc_off, desc_len, gl_size;
	uint8_t flags;		/* GMETA_*: what the gamelist says of it */
};

/* what the gamelist says of an entry, for Customization's switches */
#define GMETA_SCRAPED	1	/* its folder's gamelist has entries */
#define GMETA_LISTED	2	/* and one of them is this game's */
#define GMETA_NOTGAME	4	/* named "ZZZ(notgame)...", ScreenScraper's
				   mark for a file that is not a game */
#define GMETA_HIDDEN	8	/* <hidden>true</hidden> (EmulationStation) */
#define GMETA_UNSUPPORTED 16	/* an arcade set no core of this console
				   runs: listed, greyed, never started
				   (not hidden by "Hide non-games") */

/* the switches, in the system settings: "Hide non-games" (on unless
 * set off) hides NOTGAME and HIDDEN entries; "Hide unscraped files" (off
 * unless set on) hides the files a scraped folder has no entry for */
#define SC_HIDE_NONGAMES	"hide_nongames"
#define SC_HIDE_UNSCRAPED	"hide_unscraped"
int gmeta_hide_nongames(void);
int gmeta_hide_unscraped(void);
/* either is on: the gamelist must be read to know what a folder shows */
int gmeta_hiding(void);
/* save a switch (which: SC_HIDE_NONGAMES or SC_HIDE_UNSCRAPED); 0 ok,
 * -1 the setting could not be written */
int gmeta_set_hide(const char *which, int on);

/* the game is hidden by the switches as they are now */
int gmeta_hides(const struct gmeta *m);
/* a scraped name that marks a file as not a game: "ZZZ(notgame)" at its
 * start, in any case, with or without spaces around the brackets
 * ("ZZZ(notgame):#NONGAME", "zzz (notgame) ...") */
int gmeta_notgame_name(const char *name);
/* a <hidden> text that says true ("true", "1", "yes"; any case) */
int gmeta_true(const char *s);

struct ggame;
/* the games of a freshly built list the switches do not hide, moved to
 * its front in their order; the new count */
int gmeta_keep_shown(struct ggame *g, int n);

/* empty every field (rating -1, year 0) */
void gmeta_clear(struct gmeta *m);

/* Fill m from the decoded element texts; any of them may be NULL when
 * the gamelist lacks the element. The rating is ScreenScraper's 0..1,
 * stored as 0..10 half-stars (clamped; anything negative or not a
 * number is none). The year is the first four digits of the
 * releasedate. The genre is cut at the first ',' or '/' so a
 * multi-genre value keeps its first one. */
void gmeta_fill(struct gmeta *m, const char *rating, const char *releasedate,
		const char *genre, const char *players, const char *developer,
		const char *publisher);

/* The metadata of the game <game> of the <sys>-th shown system. NULL
 * when there is no such game. With no gamelist or no extra elements the
 * fields are empty (rating -1, year 0, strings ""). */
const struct gmeta *gmeta_get(int sys, int game);

/* Read the <desc> of the game <game> of the <sys>-th shown system from
 * the system's gamelist.xml, decoded and with CRLF changed to LF, into
 * buf (at most n-1 bytes, cut on a UTF-8 character boundary) and
 * NUL-terminate it. Returns the length, 0 for an empty description, or
 * -1 when there is no such game, no gamelist, no <desc>, or the file is
 * too big to read. */
int gmeta_desc(int sys, int game, char *buf, size_t n);

#endif
