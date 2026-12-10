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
static const int defaults[] = { 1, 0 };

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

/* both values as the system reads them */
static void read_all(int v[2])
{
	char buf[512], key[32], val[16];
	const char *p, *nl, *eq;
	int i;

	v[0] = defaults[0];
	v[1] = defaults[1];
	if (bootfile_read(DEVOPTS_FILE, buf, sizeof(buf)) < 0)
		return;
	for (p = buf; *p; p = *nl ? nl + 1 : nl) {
		nl = strchr(p, '\n');
		if (!nl)
			nl = p + strlen(p);
		eq = memchr(p, '=', (size_t)(nl - p));
		if (!eq)
			continue;
		squeeze(key, sizeof(key), p, eq);
		squeeze(val, sizeof(val), eq + 1, nl);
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
}

int devopts_get(enum devopt o)
{
	int v[2];

	if ((unsigned)o > DEVOPT_BOOT_CONSOLE)
		return 0;
	read_all(v);
	return v[o];
}

int devopts_set(enum devopt o, int on)
{
	char text[96];
	int v[2];

	if ((unsigned)o > DEVOPT_BOOT_CONSOLE)
		return -1;
	read_all(v);
	v[o] = !!on;
	/* i18n: no */
	snprintf(text, sizeof(text), "%s=%s\n%s=%s\n", keys[0],
		 v[0] ? "on" : "off", keys[1], v[1] ? "on" : "off");
#ifdef X7_HEADLESS
	fprintf(stderr, "x7fe: devopts %s=%s\n", keys[o], v[o] ? "on" : "off");
#endif
	if (bootfile_write(DEVOPTS_FILE, text))
		return -1;
	if (o == DEVOPT_USB_SHELL)
		usb_shell_apply();
	return 0;
}

int devopts_reset(void)
{
	char full[600], *slash;
	int fd, v[2];

	/* a reset never opens the root shell: one that was off stays off
	 * (the default is on, and turning it on asks for the PIN), the
	 * boot text goes back to its default */
	read_all(v);
	if (!v[DEVOPT_USB_SHELL]) {
		char text[96];

		/* i18n: no */
		snprintf(text, sizeof(text), "%s=off\n%s=%s\n", keys[0],
			 keys[1], defaults[1] ? "on" : "off");
#ifdef X7_HEADLESS
		fprintf(stderr, "x7fe: devopts reset, the shell kept off\n");
#endif
		if (bootfile_write(DEVOPTS_FILE, text))
			return -1;
		usb_shell_apply();	/* the same as a switch */
		return 0;
	}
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
	usb_shell_apply();	/* the defaults: the shell offered again */
	return 0;
}
