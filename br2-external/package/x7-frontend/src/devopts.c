// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * devopts - /boot/x7game/devopts, see devopts.h.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "bootfile.h"
#include "bugrep.h"
#include "devopts.h"
#include "games.h"
#include "usbxfer.h"

#define DEVOPTS_FILE	"/boot/x7game/devopts"
#define USB_SHELL	"/usr/libexec/x7-usb-shell"
#define APPLY_MS	5000	/* it answers within about a second */

/* The USB shell follows a change of usb_shell at once: x7-usb-shell only
 * looks at the option every 30 s by itself. Off ends a running session,
 * on offers the shell. Its status does not matter (the change happens
 * anyway, later); a hang is cut short. The test build runs a stand-in
 * (X7FE_FAKE_USBSHELL) or nothing. */
static void usb_shell_apply(void)
{
	const char *prog = USB_SHELL;
	pid_t pid;

#ifdef X7_HEADLESS
	prog = getenv("X7FE_FAKE_USBSHELL");
	if (!prog)
		return;
#endif
	pid = fork();
	if (pid == 0) {
		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		setpgid(0, 0);
		execl(prog, prog, "apply", (char *)NULL);
		_exit(127);
	}
	if (pid < 0)
		return;
	setpgid(pid, pid);
	child_wait(pid, APPLY_MS);
}

/* i18n: no */
static const char *const keys[] = { "usb_shell", "boot_console" };
/* both off: the USB shell is something the owner switches on */
static const int defaults[] = { 0, 0 };

/* the text between p and e without blanks (a PC editor's spaces, tabs
 * and CR are tolerated, as x7-devopts tolerates them) */
static void squeeze(char *dst, size_t n, const char *p, const char *e)
{
	size_t k = 0;

	for (; p < e && k + 1 < n; p++)
		if (*p != ' ' && *p != '\t' && *p != '\r')
			dst[k++] = *p;
	dst[k] = 0;
}

/* both values as the system reads them; uc gets the last usb_connect value
 * as a valid word (an unknown or empty value fails closed as "charge"), and
 * has_uc says whether the file had such a line. 1 when the file was read,
 * 0 when it is missing or unreadable. */
static int read_all(int v[2], char *uc, size_t ucn, int *has_uc)
{
	char buf[512], key[32], val[32];
	const char *p, *nl, *eq;
	int i;

	v[0] = defaults[0];
	v[1] = defaults[1];
	if (uc && ucn)
		uc[0] = 0;
	if (has_uc)
		*has_uc = 0;
	if (bootfile_read(DEVOPTS_FILE, buf, sizeof(buf)) < 0)
		return 0;
	for (p = buf; *p; p = *nl ? nl + 1 : nl) {
		nl = strchr(p, '\n');
		if (!nl)
			nl = p + strlen(p);
		eq = memchr(p, '=', (size_t)(nl - p));
		if (!eq)
			continue;
		squeeze(key, sizeof(key), p, eq);
		squeeze(val, sizeof(val), eq + 1, nl);
		if (!strcmp(key, "usb_connect")) {
			if (has_uc)
				*has_uc = 1;
			if (uc && ucn) {
				/* i18n: no */
				if (!strcmp(val, "ask") ||
				    !strcmp(val, "files") ||
				    !strcmp(val, "debug") ||
				    !strcmp(val, "charge"))
					snprintf(uc, ucn, "%s", val);
				else {
					/* i18n: no */
					snprintf(uc, ucn, "charge");
				}
			}
			continue;
		}
		for (i = 0; i < 2; i++) {
			if (strcmp(key, keys[i]))
				continue;
			/* i18n: no */
			if (!strcmp(val, "on"))
				v[i] = 1;
			else if (!strcmp(val, "off"))
				v[i] = 0;
		}
	}
	return 1;
}

int devopts_get(enum devopt o)
{
	int v[2];

	if ((unsigned)o > DEVOPT_BOOT_CONSOLE)
		return 0;
	read_all(v, NULL, 0, NULL);
	return v[o];
}

int devopts_usb_connect(char *out, size_t n)
{
	char uc[32];
	int v[2];

	if (out && n)
		out[0] = 0;
	if (!read_all(v, uc, sizeof(uc), NULL) || !uc[0])
		return 0;
	if (out && n)
		snprintf(out, n, "%s", uc);
	return 1;
}

/* usb_shell and boot_console written whole; a usb_connect line the file has
 * is kept when has_uc says so (uc its value), and left out otherwise */
static int write_opts(int v[2], const char *uc, int has_uc)
{
	char text[128];
	int n;

	/* i18n: no */
	n = snprintf(text, sizeof(text), "%s=%s\n%s=%s\n", keys[0],
		     v[0] ? "on" : "off", keys[1], v[1] ? "on" : "off");
	if (has_uc && n > 0 && (size_t)n < sizeof(text))
		snprintf(text + n, sizeof(text) - (size_t)n,
			 "usb_connect=%s\n", uc ? uc : "");
	return bootfile_write(DEVOPTS_FILE, text);
}

int devopts_set(enum devopt o, int on)
{
	char uc[32];
	int v[2], has_uc, was;

	if ((unsigned)o > DEVOPT_BOOT_CONSOLE)
		return -1;
	read_all(v, uc, sizeof(uc), &has_uc);
	was = v[o];
	v[o] = !!on;
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: devopts %s=%s\n", keys[o], v[o] ? "on" : "off");
#endif
	if (write_opts(v, uc, has_uc))
		return -1;
	if (o == DEVOPT_USB_SHELL) {
		usb_shell_apply();
		if (was != v[o])
			usbx_gadget_changed();	/* bound anew */
	}
	return 0;
}

int devopts_set_usb_connect(const char *value)
{
	char uc[32];
	int v[2], has_uc, clear, was_charge;

	if (value && *value)
		clear = 0;
	else
		clear = 1;
	if (!clear &&
	    strcmp(value, "ask") && strcmp(value, "files") &&
	    strcmp(value, "debug") && strcmp(value, "charge"))
		return -1;
	read_all(v, uc, sizeof(uc), &has_uc);
	was_charge = !strcmp(uc, "charge");
	if (clear) {
		if (!has_uc)
			return 0;	/* no file or no line: nothing to do */
		uc[0] = 0;
		has_uc = 0;
	} else {
		snprintf(uc, sizeof(uc), "%s", value);
		has_uc = 1;
	}
#ifdef X7_HEADLESS
	if (clear)
		fprintf(stderr, "x7fe: devopts usb_connect cleared\n");
	else
		fprintf(stderr, "x7fe: devopts usb_connect=%s\n", value);
#endif
	if (write_opts(v, uc, has_uc))
		return -1;
	usb_shell_apply();
	/* into or out of "charge" closes or opens a shell that is on: the
	 * gadget is bound anew. A mirror write of the same changes nothing */
	if (v[DEVOPT_USB_SHELL] && was_charge != !strcmp(uc, "charge"))
		usbx_gadget_changed();
	return 0;
}

int devopts_reset(void)
{
	char full[600], *slash;
	int fd, v[2], has_uc;
	char uc[32];

	read_all(v, uc, sizeof(uc), &has_uc);
	/* both back to their defaults: the file goes, and with it the USB
	 * shell (off by default), which a reset must never leave open */
	path_of(full, sizeof(full), DEVOPTS_FILE);
	if (unlink(full)) {
		if (errno == ENOENT)
			return 0;
		return -1;
	}
	/* the directory synced, so the file is gone after a power cut too */
	slash = strrchr(full, '/');
	if (slash) {
		*slash = 0;
		fd = open(full, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		if (fd >= 0) {
			fsync(fd);
			close(fd);
		}
	}
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: devopts reset\n");
#endif
	usb_shell_apply();	/* the defaults: the shell off (and ended) */
	if (v[DEVOPT_USB_SHELL])
		usbx_gadget_changed();
	return 0;
}
