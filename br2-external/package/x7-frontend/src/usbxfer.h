// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * usbxfer - "Use USB to": what the console does when a computer is plugged
 * into its OTG port. The system side is /usr/sbin/x7-usb-transfer.
 *
 * On Home, the first time the cable's controller says "configured" a dialog
 * asks: Transfer files, USB debugging (only with Developer options' switch
 * on) or Charge only. Anywhere else (another page, a game, the start-up
 * lock) a new connection does nothing: the console stays as it is, which is
 * USB debugging as the switch says. Never in child mode.
 *
 * Transfer files gives X7DATA (/share) to the computer as a USB drive: the
 * console unmounts it, so from the start until it is back nothing here may
 * read or write /share. The transfer screen is the whole screen; B stops
 * (after a question), the computer's Eject or the cable pulled out stops
 * it by itself, and a game or an app asked for meanwhile is held back by a
 * question that offers to stop first.
 *
 * The cable is looked at four times a second in the frame and costs a
 * redraw only when its dialog opens or closes. Its changes, why a connection
 * did not open the dialog, and what x7-usb-transfer answered are lines in the
 * switcher log ("usb cable: ...", "usb transfer: ...").
 */
#ifndef X7_USBXFER_H
#define X7_USBXFER_H

/* at start-up (after the security file, before X7DATA is read): a transfer
 * a frontend that died left is shown again, or ended at once when the
 * computer let go of it */
void usbx_init(void);
/* once a frame: the cable, and while the computer has X7DATA its state */
void usbx_tick(void);
/* a screen of it is up: it owns every button */
int  usbx_open(void);
/* the transfer screen is up: X7DATA is the computer's, nothing may read or
 * write /share, and nothing of the page behind is drawn */
int  usbx_full(void);
/* the buttons: 1 when taken (all of them, while a screen is up) */
int  usbx_key(int k);
/* the screen (ui.c's draw_ui) */
void usbx_draw(void);
/* a game or an app was asked for while the computer has X7DATA: it does
 * not start; the question comes up, and go() runs when Continue has taken
 * X7DATA back and mounted it */
void usbx_ask_launch(void (*go)(void));

#endif
