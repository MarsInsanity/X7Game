// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * gamelist - the pieces of the gamelist.xml reader/writer (gamelist.c)
 * that games.c calls: the rename path tidies a name with
 * gl_trim()/gl_squeeze() and edits a kept list through set_name();
 * apply_gamelist() fills a freshly scanned list with names and the
 * compact metadata (gmeta.h); gamelist_desc() is the on-demand
 * description reader behind gmeta_desc(). The public entry
 * points (gamelist_set_name(), gamelist_remove_entry()) are declared
 * in games.h.
 */
#ifndef X7_GAMELIST_H
#define X7_GAMELIST_H

#include "games.h"

char *gl_trim(char *s);
char *gl_squeeze(char *s);
void set_name(struct ggame *g, const char *name);
void apply_gamelist(const char *base, struct ggame *g, int ng);

/* the <desc> of the gamelist element that names the game whose startable
 * file is <file> (an absolute path under <base>), read on demand by
 * gmeta_desc(): decoded and CRLF-normalised into buf, 0 ok, -1 no desc
 * or no readable gamelist. klen: the game's entry key length (ggame.klen),
 * 0 for the first path component */
int gamelist_desc(const char *base, const char *file, size_t klen, char *buf,
		  size_t n);
/* the same from the place apply_gamelist() recorded (gmeta's desc_off,
 * desc_len, gl_size): only that part of the file is read. -2 when the
 * file is not the one the place came from (then gamelist_desc()). */
int gamelist_desc_at(const char *base, uint32_t size, uint32_t off,
		     uint32_t len, char *buf, size_t n);

#endif
