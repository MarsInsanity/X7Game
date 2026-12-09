// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * gamelist - the pieces of the gamelist.xml reader/writer (gamelist.c)
 * that games.c calls: the rename path tidies a name with
 * gl_trim()/gl_squeeze() and edits a kept list through set_name();
 * apply_gamelist() fills a freshly scanned list. The public entry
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

#endif
