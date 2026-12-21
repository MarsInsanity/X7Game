// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * devopts - the developer options the system itself reads from the boot
 * partition, /boot/x7game/devopts (read by /usr/libexec/x7-devopts):
 *
 *   usb_shell=on|off     a root shell on the USB cable (default off)
 *   boot_console=on|off  the system's messages while starting and stopping
 *                        (default off)
 *   usb_connect=ask|files|debug|charge   the standing "When connected to
 *                        a computer" setting, mirrored from sysconf so the
 *                        boot scripts and the USB shell read it from the
 *                        boot partition (only charge turns the debug shell
 *                        off; ask, files and debug follow usb_shell as a
 *                        missing line does, and an unknown value fails
 *                        closed like charge)
 *
 * A missing file, a missing line or any other value is the default. The
 * system checks usb_shell every 30 s, and the frontend runs "x7-usb-shell
 * apply" after each change, so the shell follows at once; boot_console is
 * read at the next shutdown and start. Shared by the Developer
 * options page and the security code (a first PIN, or child mode on, turns
 * the USB shell off).
 */
#ifndef X7_DEVOPTS_H
#define X7_DEVOPTS_H

#include <stddef.h>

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

/* the mirrored standing "When connected to a computer" value, or 0 when the
 * devopts file has no valid usb_connect line. 1 when it has one (copied to
 * out). */
int devopts_usb_connect(char *out, size_t n);
/* Write usb_connect=value (ask|files|debug|charge), the other lines kept;
 * NULL or "" removes the usb_connect line (and writes nothing when there is
 * none). Applies the USB shell at once ("x7-usb-shell apply"). 0 written or
 * nothing to remove, -1 not. */
int devopts_set_usb_connect(const char *value);

/* Both back to their defaults (the file removed): the USB shell off, the
 * boot text off. A reset never opens the root shell. 0 done, also when
 * there was no file, -1 not */
int devopts_reset(void);

#endif
