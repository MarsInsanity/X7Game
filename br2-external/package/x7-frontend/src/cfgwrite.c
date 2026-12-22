// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * cfgwrite - writing one of the settings files whole and safely:
 * settings.c's frontend-games.cfg and sysconf.c's x7-settings.cfg.
 *
 * The file belongs to the user: its lines are kept byte for byte (their
 * endings included: a file a PC editor left with CRLF keeps it), and only
 * the lines a module changed are rebuilt. Each module keeps its own
 * parser, its own line matching and its own policy above this (settings.c
 * writes on a hold's release, sysconf.c settles a burst of changes): all
 * this shares is turning the live lines into bytes and putting them on
 * the card in a way that cannot leave half a file behind.
 *
 * The write goes to a hidden temporary file next to the real one (a
 * half-written one never shows in a listing), is flushed and fsynced,
 * then renamed over the file; the old file stays until that rename, so a
 * failure at any point leaves it as it was. sync() makes the swap land on
 * the card without a clean shutdown.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cfgwrite.h"

int cfgwrite_folder(const char *path)
{
	char dir[620];
	const char *b = strrchr(path, '/');
	struct stat st;

	if (!b || (size_t)(b - path) >= sizeof(dir))
		return 0;
	memcpy(dir, path, (size_t)(b - path));
	dir[b - path] = 0;
	return !stat(dir, &st) && S_ISDIR(st.st_mode);
}

int cfgwrite_file(const char *path, const char *const *raw, int n)
{
	char tmp[620];
	const char *b;
	size_t total = 0;
	char *buf, *p;
	FILE *f;
	int i, ok, err, last = -1, tl;

	/* the last live line keeps its ending, or its lack of one: a file
	 * whose last line has none is written back the same way */
	for (i = 0; i < n; i++)
		if (raw[i])
			last = i;
	for (i = 0; i < n; i++) {
		size_t l;

		if (!raw[i])
			continue;
		l = strlen(raw[i]);
		total += l;
		if (i != last && (l == 0 || raw[i][l - 1] != '\n'))
			total += 1;
	}
	buf = malloc(total ? total : 1);
	if (!buf)
		return -1;
	p = buf;
	for (i = 0; i < n; i++) {
		size_t l;

		if (!raw[i])
			continue;
		l = strlen(raw[i]);
		memcpy(p, raw[i], l);
		p += l;
		if (i != last && (l == 0 || raw[i][l - 1] != '\n'))
			*p++ = '\n';
	}
	/* the temp file starts with a dot so a half-written one never
	 * shows in a listing */
	b = strrchr(path, '/');
	tl = b ? snprintf(tmp, sizeof(tmp), "%.*s/.%s.tmp", (int)(b - path),
			  path, b + 1)
	       /* i18n: no */
	       : snprintf(tmp, sizeof(tmp), ".%s.tmp", path);
	if (tl < 0 || (size_t)tl >= sizeof(tmp)) {
		free(buf);
		return -1;
	}
	f = fopen(tmp, "we");
	if (!f) {
		free(buf);
		return -1;
	}
	ok = fwrite(buf, 1, total, f) == total && !fflush(f) &&
	     !fsync(fileno(f));
	if (fclose(f))
		ok = 0;
	free(buf);
	if (!ok) {
		unlink(tmp);
		return -1;
	}
	err = rename(tmp, path);
	if (err) {
		unlink(tmp);
		return -1;
	}
	sync();	/* the swap must land on the card without a clean shutdown */
	return 0;
}
