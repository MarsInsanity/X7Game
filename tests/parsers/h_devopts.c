/*
 * h_devopts - devopts.c's reading of /boot/x7game/devopts (under
 * $X7FE_ROOT).
 *
 *   h_devopts read     "eff=on|off console=on|off connect=<word>": eff is
 *                      what devopts.c's two answers make of the USB shell
 *                      (the switch, closed by a usb_connect of charge);
 *                      connect is "ask" when there is no line
 *   h_devopts console  devopts_set(DEVOPT_BOOT_CONSOLE, 1): the rewrite
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "devopts.h"

/* what devopts.c takes from the rest of the frontend */
void path_of(char *dst, size_t n, const char *path)
{
	const char *root = getenv("X7FE_ROOT");

	snprintf(dst, n, "%s%s", root ? root : "", path);
}

int child_wait(pid_t pid, int timeout_ms)
{
	(void)pid;
	(void)timeout_ms;
	return 0;
}

void usbx_gadget_changed(void)
{
}

int main(int argc, char **argv)
{
	char uc[16];
	int have;

	if (argc != 2)
		return 2;
	if (!strcmp(argv[1], "console"))
		return devopts_set(DEVOPT_BOOT_CONSOLE, 1) ? 1 : 0;
	have = devopts_usb_connect(uc, sizeof(uc));
	printf("eff=%s console=%s connect=%s\n",
	       devopts_get(DEVOPT_USB_SHELL) &&
	       !(have && !strcmp(uc, "charge")) ? "on" : "off",
	       devopts_get(DEVOPT_BOOT_CONSOLE) ? "on" : "off",
	       have ? uc : "ask");
	return 0;
}
