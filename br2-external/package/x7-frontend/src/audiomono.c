// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * audiomono - the console's mono/stereo output, see audiomono.h.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>

#include "audiomono.h"
#include "bootfile.h"

#define CFG_FILE	"/boot/x7game/x7game.cfg"
#define ASOUND_FILE	"/run/x7-asound.conf"
#define MODE_FILE	"/run/x7-audio.mode"
#define MAX_FILE	8192
#define MAX_LINE	512

/* i18n: no */
#define KEY	"audio_mono"

/* The grammar S00x7boot uses on x7game.cfg: drop every CR, cut a line at
 * its first '#', trim the trailing blanks, then keep only lines whose key
 * is [a-z_]+ at column 0 and whose value is [A-Za-z0-9_.-]+. The frontend
 * must read the card exactly as the boot script does, or the page could
 * show a mode that the next start does not use. */
static int value_char(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	       (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
}

/* Recognise KEY=<value> in one raw line (its '\n' excluded). When dst is
 * given, the cleaned line is copied there and *vn is its length; the value
 * is at dst[sizeof(KEY)]. 0 when the line is not one of the settings the
 * boot script keeps. */
static int key_value(const char *line, size_t n, char *dst, size_t *vn)
{
	char local[MAX_LINE];
	char *clean = dst ? dst : local;
	size_t i, k, len;

	if (n >= sizeof(local))
		return 0;
	for (i = k = 0; i < n; i++)
		if (line[i] != '\r')
			clean[k++] = line[i];
	/* cut at the first '#', then trim trailing spaces and tabs */
	for (len = 0; len < k && clean[len] != '#'; len++)
		;
	while (len && (clean[len - 1] == ' ' || clean[len - 1] == '\t'))
		len--;
	for (i = 0; i < len && ((clean[i] >= 'a' && clean[i] <= 'z') ||
				clean[i] == '_'); i++)
		;
	if (i != sizeof(KEY) - 1 || i >= len || clean[i] != '=' ||
	    memcmp(clean, KEY, i))
		return 0;
	len -= i + 1;
	if (!len)
		return 0;
	for (i = 0; i < len; i++)
		if (!value_char(clean[i + sizeof(KEY)]))
			return 0;
	if (vn)
		*vn = len;
	return 1;
}

/* The last matching line wins, as it does when /run/x7game.conf is sourced.
 * "0" is the only stereo value; every other kept value, and a file that
 * cannot be read, is MONO: the console has one speaker. */
static int parse(const char *buf, size_t n)
{
	size_t off = 0, end;
	const char *nl;
	size_t vn;
	int mono = 1;

	while (off < n) {
		char value[MAX_LINE];

		nl = memchr(buf + off, '\n', n - off);
		end = nl ? (size_t)(nl - buf) : n;
		if (key_value(buf + off, end - off, value, &vn))
			mono = !(vn == 1 && value[sizeof(KEY)] == '0');
		off = nl ? end + 1 : n;
	}
	return mono;
}

int audio_mono_get(void)
{
	static char buf[MAX_FILE];
	int n = bootfile_read(CFG_FILE, buf, sizeof(buf));

	return parse(buf, n < 0 ? 0 : (size_t)n);
}

/* Write the same two files S30x7audio writes, so a change applies to every
 * ALSA stream opened from now on without restarting anything. bootfile_write
 * puts a complete file together in a hidden sibling, fsyncs it and only then
 * renames it over the real one: a full /run cannot leave a half config that
 * would make alsa-lib drop the whole tree. */
static int apply(int mono)
{
	static const char stereo[] =
		"pcm.!default {\n\ttype plug\n\tslave.pcm \"hw:0,0\"\n}\n";
	static const char monoconf[] =
		"pcm.!default {\n\ttype plug\n\tslave.pcm "
		"\"x7-route-mono\"\n}\n";

	if (bootfile_write(ASOUND_FILE, mono ? monoconf : stereo))
		return -1;
	return bootfile_write(MODE_FILE, mono ? "mono\n" : "stereo\n");
}

int audio_mono_set(int on)
{
	static char in[MAX_FILE], out[MAX_FILE + 32];
	char *w = out;
	size_t room = sizeof(out) - 1, off, last = 0, last_end = 0;
	int n = bootfile_read(CFG_FILE, in, sizeof(in));
	int old, found = 0, rc;

	on = !!on;
	if (n < 0)
		n = 0;
	/* a file longer than the buffer must not be rewritten short */
	if (n >= (int)sizeof(in) - 1)
		return -1;
	old = parse(in, (size_t)n);
	/* Only a line the boot script keeps is ours to change. A commented
	 * one, one with a leading space or a malformed value stays as the
	 * user wrote it. The last kept duplicate is the one that wins when
	 * the boot script's lines are sourced, so that is the one rewritten;
	 * an earlier one stays byte for byte. */
	for (off = 0; off < (size_t)n; ) {
		const char *nl = memchr(in + off, '\n', (size_t)n - off);
		size_t end = nl ? (size_t)(nl - in) : (size_t)n;

		if (key_value(in + off, end - off, NULL, NULL)) {
			found = 1;
			last = off;
			last_end = nl ? end + 1 : end;
		}
		off = nl ? end + 1 : (size_t)n;
	}
	for (off = 0; off < (size_t)n; ) {
		const char *nl = memchr(in + off, '\n', (size_t)n - off);
		size_t end = nl ? (size_t)(nl - in) : (size_t)n;
		size_t tail = nl ? end + 1 : end;

		if (found && off == last) {
			char text[32];
			int k = snprintf(text, sizeof(text), KEY "=%d", on);

			if (tail > end && k + 1 < (int)sizeof(text))
				text[k++] = '\n', text[k] = 0;
			if ((size_t)k > room)
				return -1;
			memcpy(w, text, (size_t)k);
			w += k;
			room -= (size_t)k;
			off = last_end;
			continue;
		}
		if (tail - off > room)
			return -1;
		memcpy(w, in + off, tail - off);
		w += tail - off;
		room -= tail - off;
		off = tail;
	}
	if (!found) {
		if (n && in[n - 1] != '\n') {
			if (!room)
				return -1;
			*w++ = '\n';
			room--;
		}
		if (room < sizeof(KEY "=0\n"))
			return -1;
		w += snprintf(w, room, KEY "=%d\n", on);
	}
	*w = 0;

	/* Apply to the running system first. If /run refuses the write, the
	 * card is left alone and the caller's "Could not save the setting"
	 * toast says so; there is no success toast to take back. If the card
	 * then refuses, put the old mode back in /run. */
	if (apply(on)) {
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: audio mono=%d (runtime write failed, "
			"card unchanged)\n", on);
#endif
		return -1;
	}
	rc = bootfile_write(CFG_FILE, out);
	if (rc)
		(void)apply(old);
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: audio mono=%d (%s)\n", on,
		rc ? "card write failed, runtime rolled back" : "ok");
#endif
	return rc;
}
