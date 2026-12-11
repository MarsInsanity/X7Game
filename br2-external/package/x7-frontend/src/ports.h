// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * ports - the Ports system of the Games page (docs/PORTS-PLAN.md): the
 * ports of the TreeFrogUI collection in /share/roms/ports/<id>/, each one a
 * game of the system. games.c makes the system (after the ones of
 * systems.txt, only when the card has a port) and lists its games through
 * ports_scan(); labels.c shows each port's boxart.png where a game's label
 * shows, decoded by x7-thumb (thumb.h), never in the frontend.
 *
 * A port is checked by x7-portcfg (x7-sandbox's package), the validator
 * x7-launch --port uses too: one set of rules. The frontend never parses a
 * config.json itself: it runs x7-portcfg --root /share --list for the scan
 * (one process: a port=<folder> ... end=<status> block a port) or
 * x7-portcfg --root /share <id> for one port, with no shell, an empty
 * environment, stdin and stderr /dev/null and a deadline, and reads its
 * "key=value" lines; the state is its status (0 ok, 1 damaged, 2 missing
 * files, 3 not for this console). Without x7-portcfg on the console there
 * is no Ports system (nothing could start a port either).
 */
#ifndef X7_PORTS_H
#define X7_PORTS_H

#include <stddef.h>

#include "games.h"

#define PORTS_FOLDER	"ports"		/* /share/roms/ports */
#define PORTS_EMU	"port"		/* the system's one "emulator" */
#define PORTS_ART	"boxart.png"
#define PORTS_CHECK	"/usr/bin/x7-portcfg"
/* how long one check may take: the files are small, but a card can stall
 * (or a FIFO stand where a file should) */
#define PORTS_CHECK_MS	3000
/* the whole list: x7-portcfg gives each port 3 s itself; past this the ports
 * read so far are the list (a card that stalls must not hold the start) */
#define PORTS_LIST_MS	20000
/* the model: the model team's (an R36S with a microSD card); an image
 * without it shows the Famicom Disk System's disk card instead */
#define PORTS_MODEL	"ports"
#define PORTS_MODEL_STANDIN	"fds"

#define PORTS_MISSING_MAX	24	/* files listed on the page */

/* what x7-portcfg said of a port */
struct portinfo {
	int state;			/* GPORT_OK ... GPORT_BAD */
	int native;			/* launch.type native (else libretro) */
	char name[128];			/* empty when it was not read */
	char reason[160];		/* its reason= (English, for the log) */
	int nmissing;			/* missing= lines (all of them counted) */
	char missing[PORTS_MISSING_MAX][256];
	char url[512];			/* setup_guide_url, empty: none */
};

/* the folder is the Ports system's */
int ports_is(const char *folder);
/* x7-portcfg is on the console: the Ports system can be */
int ports_available(void);
/* Check the port <id> (a folder of the ports folder): 0 and *pi filled
 * (pi->state GPORT_BAD when x7-portcfg failed, took too long or said
 * nothing usable), -1 x7-portcfg could not be run at all. */
int ports_check(const char *id, struct portinfo *pi);
/* Every port under <base> (the ports folder, a path_of() path): each
 * folder x7-portcfg --list names (all but "media" and the hidden ones, at
 * most 256), in one run of it within PORTS_LIST_MS.
 * The ones that fail are listed too, greyed (GMETA_UNSUPPORTED) with their
 * reason; the ones without their game files as GPORT_FILES. A game's name
 * is the config's "name" (the folder's when it could not be read), its
 * file <base>/<id>/config.json, so its entry key is the folder's name.
 * Not sorted, no child mode's rule. *out: malloc'd, never NULL when the
 * count (>= 0) comes back; -1 out of memory. */
int ports_scan(const char *base, struct ggame **out);
/* what a port's row says instead of what is known of a game: "Needs game
 * files", "Not a port for this console", "Damaged port" (translated);
 * NULL for a port that starts and for any other game */
const char *ports_note(const struct ggame *g);
/* the port's id (its folder's name) from its file: 0 ok, -1 not a port */
int ports_id(const struct ggame *g, char *dst, size_t n);

#endif
