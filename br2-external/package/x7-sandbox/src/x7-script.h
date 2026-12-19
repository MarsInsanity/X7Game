/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * script_id() - the port id of a TreeFrogUI launcher script.
 *
 * TreeFrogUI starts a port from its launcher script, roms/ports/<Name>.sh.
 * x7-portcfg lists such a script that no config.json launches as a port of
 * type "script", and x7-sandbox runs it. A port's id is no file name (it
 * is a folder name in a path, a key in the card's files, an argument of
 * the shell), so the id of a script is made of its file name by one rule,
 * and both programs must make the same id of the same name: x7-sandbox
 * refuses a script whose id is not the one it was asked for. The rule is
 * written once, here, for the same reason x7-walk.h is (each program is
 * built from one source file on its own, so this is a header).
 */
#ifndef X7_SCRIPT_H
#define X7_SCRIPT_H

#include <string.h>

#define SCRIPT_MAX	65536	/* a launcher script's size, at most */

/* the includer's id rule (x7-portcfg's: 1-32 of a-z 0-9 . _ -, not
 * starting with '.' or '-', no "..", not ending with '.') */
static int port_id_ok(const char *s);

/* a name that is a launcher script's: more than just ".sh" */
static int script_name(const char *s)
{
	size_t n = strlen(s);

	return n > 3 && !strcmp(s + n - 3, ".sh");
}

/*
 * The id of the script called name (script_name() says it is one; at most
 * 255 bytes), into out (33 bytes); 0 when none comes out. The name without
 * ".sh", in lower case, every byte that is not a-z 0-9 . _ - (each byte of
 * a UTF-8 letter) made '-', a run of '-' made one, leading '.' and '-' and
 * trailing '.' dropped, at most 29 bytes (then trailing '.' and '-' dropped
 * again), and ".sh" put back: the id ends in ".sh", so that an id says
 * which kind of port it is ("Pico8.sh" is "pico8.sh", "Bad Onion.sh" is
 * "bad-onion.sh"). What comes out must pass the port id rule.
 */
static int script_id(const char *name, char *out)
{
	char s[256];
	size_t n = strlen(name) - 3, i, o = 0, from = 0;

	if (n > 255)
		return 0;
	for (i = 0; i < n; i++) {
		unsigned char c = (unsigned char)name[i];

		if (c >= 'A' && c <= 'Z')
			c = (unsigned char)(c + 32);
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
		      c == '.' || c == '_'))
			c = '-';
		if (c == '-' && o && s[o - 1] == '-')
			continue;
		s[o++] = (char)c;
	}
	while (from < o && (s[from] == '.' || s[from] == '-'))
		from++;
	while (o > from && s[o - 1] == '.')
		o--;
	if (o - from > 29)
		o = from + 29;
	while (o > from && (s[o - 1] == '.' || s[o - 1] == '-'))
		o--;
	if (o == from)
		return 0;
	memcpy(out, s + from, o - from);
	strcpy(out + (o - from), ".sh");
	return port_id_ok(out);
}

#endif /* X7_SCRIPT_H */
