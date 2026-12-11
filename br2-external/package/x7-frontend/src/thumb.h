// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * thumb - a small picture of an image file (PNG or JPEG), for the framed
 * print on Storage > Photos.
 *
 * The files come from the card: RetroArch's screenshots (PNG; PCSX4All
 * writes none) and whatever was copied into photos/ (JPEG, mostly), and
 * apps given "photos" can write there too. So a picture is never decoded
 * by the frontend (it runs as root), nor by anything holding a copy of its
 * memory: the frontend opens the one file itself (a part of the path at a
 * time, no link followed anywhere) and hands it, as stdin, to a separate
 * program, x7-thumb (x7thumb.c), started fresh (exec: its own small
 * address space), with a pipe as stdout for the answer. x7-thumb limits
 * itself (address space THUMB_AS, CPU THUMB_CPU_S, no files written, no
 * new files, no core), becomes nobody, takes no new privileges, cannot be
 * traced, and lets seccomp end it on any system call but reading its
 * stdin, writing its stdout and managing memory that is never executable.
 * Only then does stb_image (PNG and JPEG only) read a byte. It sends back
 * one fixed-size answer (struct thumb_reply); the frontend reads it
 * without ever waiting, in the frame loop, and takes nothing else (no
 * answer, a short or long one, a slow or dead decoder: "no picture").
 *
 * One picture at a time: thumb_start() for a file, thumb_poll() from the
 * frame loop until it answers, thumb_cancel() when the page moves on.
 * No decoder program installed means no pictures, never a decode here.
 */
#ifndef X7_THUMB_H
#define X7_THUMB_H

#include <stdint.h>

#define THUMB_W		192
#define THUMB_H		144
/* the decoder's heap, and the whole address space of x7-thumb */
#define THUMB_HEAP	(24u << 20)
#define THUMB_AS	(32u << 20)
/* bigger files and pictures are not decoded at all: the header says the
 * size first (a 4-megapixel JPEG needs about 20 MB to decode) */
#define THUMB_FILE_MAX	(32u << 20)
#define THUMB_PIXELS_MAX	(4u << 20)
/* x7-thumb's CPU seconds, and the wall time the frontend waits */
#define THUMB_CPU_S	3
#define THUMB_TIMEOUT_MS	10000
/* the user x7-thumb becomes: nobody (not the apps' user, so it cannot
 * touch an app, nor an app it) */
#define THUMB_UID	65534
#define THUMB_GID	65534
/* where the console has it */
#define THUMB_HELPER	"/usr/libexec/x7-thumb"
/* x7-thumb's exit statuses that say why there is no answer */
#define THUMB_EXIT_FILE	4	/* stdin is no regular file of a sane size */
#define THUMB_EXIT_LOCK	3	/* it could not lock itself down */
#define THUMB_EXIT_EXEC	127	/* it could not be started */

struct thumb {
	int w, h;			/* 1..THUMB_W, 1..THUMB_H */
	uint16_t px[THUMB_W * THUMB_H];	/* w x h, rows of w */
};

/* x7-thumb's answer, always this whole */
struct thumb_reply {
	uint32_t magic;			/* THUMB_MAGIC */
	int32_t ok, w, h;
	int32_t uid;			/* the user it decoded as */
	uint16_t px[THUMB_W * THUMB_H];
};
#define THUMB_MAGIC	0x58375448u	/* "X7TH" */

/* the outcomes of thumb_poll() */
enum { THUMB_WAIT = 0, THUMB_DONE = 1, THUMB_FAIL = -1 };

/* start on root/rel (root: an absolute folder; rel: a plain relative
 * path under it) with the decoder program helper: 0 started, -1 not (no
 * decoder, not a regular file of a sane size, a link on the way, no
 * process); a picture being made is dropped first */
int thumb_start(const char *helper, const char *root, const char *rel);
/* the same for a picture with transparency: x7-thumb --bg=RRGGBB lays it
 * over that colour (0xRRGGBB, 0 .. 0xFFFFFF), the way a label shows a
 * picture on its card; bg < 0: as thumb_start() (alpha dropped, the
 * colours under it kept, as for a photo) */
int thumb_start_bg(const char *helper, const char *root, const char *rel,
		   int bg);
/* THUMB_WAIT, THUMB_DONE (out filled) or THUMB_FAIL (not a picture this
 * reads, too big, too slow, the decoder ended); after DONE or FAIL the
 * decoder is ended (and reaped then or a little later) */
int thumb_poll(struct thumb *out);
/* drop the picture being made (its decoder is killed) */
void thumb_cancel(void);
/* 1 while a picture is being made */
int thumb_busy(void);
/* the picture being made: a number of its own (thumb_start() gives every
 * decoder the next one), 0 none. Two users of the one decoder (Storage's
 * photos, the ports' box art) each poll only their own */
unsigned thumb_job(void);
/* reap the decoders that ended; wait: until none is left (they were all
 * killed, so not long) */
void thumb_reap(int wait);

/* The decode itself on an open file (x7thumb.c), as x7-thumb runs it once
 * locked down: 0 ok, -1 not. The host tests call it directly under the
 * sanitizers; the frontend never decodes. */
int thumb_decode_fd(int fd, struct thumb *out);
/* the colour a picture with transparency is laid over, 0xRRGGBB, or -1:
 * none, alpha dropped (x7-thumb --bg=; the default) */
extern int thumb_decode_bg;

#ifdef X7_THUMB_TEST
/* the host tests' hooks, passed to x7-thumb on its command line: it
 * sleeps this long before locking itself down (the frontend's timeout),
 * spins once locked down (its CPU limit), or once locked down makes
 * forbidden call number thumb_test_escape (1..9, 10: all of them; 11: 40
 * MB, past its address space; 12: 8 MB, within it, the control; the
 * answer says w = 7 when one went through); and the frontend's timeout */
extern int thumb_test_sleep_s, thumb_test_spin, thumb_test_escape;
extern int thumb_timeout_ms;
/* the last decoder's wait status (-1 none yet) and the user its answer
 * said it decoded as (-1 none) */
int thumb_last_status(void);
int thumb_last_uid(void);
#endif

#endif
