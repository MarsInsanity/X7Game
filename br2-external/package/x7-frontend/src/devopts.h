// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * devopts - the developer options the system itself reads from the boot
 * partition, /boot/x7game/devopts (read by /usr/libexec/x7-devopts):
 *
 *   usb_shell=on|off     a root shell on the USB cable (default on)
 *   boot_console=on|off  the system's messages while starting and stopping
 *                        (default off)
 *
 * A missing file, a missing line or any other value is the default. The
 * system checks usb_shell every 30 s, and the frontend runs "x7-usb-shell
 * apply" after each change, so the shell follows at once; boot_console is
 * read at the next shutdown and start. Shared by the Developer
 * options page and the security code (a PIN turns the USB shell off).
 */
#ifndef X7_DEVOPTS_H
#define X7_DEVOPTS_H

enum devopt {
	DEVOPT_USB_SHELL,
	DEVOPT_BOOT_CONSOLE,
};

/* 1 on, 0 off: what the system will do (the default when the file, the
 * line or a valid value is missing) */
int devopts_get(enum devopt o);

/* Set one, the other kept as it is; the file is replaced as a whole (a
 * temporary next to it, synced, renamed: bootfile_write()). 0 written,
 * -1 not (the file is left as it was). A usb_shell written is applied at
 * once ("x7-usb-shell apply", waited for, 5 s at most); devopts_reset()
 * applies its change the same way. */
int devopts_set(enum devopt o, int on);

/* Both back to their defaults (the file removed), except that a USB
 * shell that is off stays off: a reset never opens the root shell (the
 * file then says usb_shell=off and the boot text's default). 0 done,
 * also when there was no file, -1 not */
int devopts_reset(void);

#endif
