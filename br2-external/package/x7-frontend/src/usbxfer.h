// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * usbxfer - "Use USB to": what the console does when a computer is plugged
 * into its OTG port. The system side is /usr/sbin/x7-usb-transfer.
 *
 * On a new connection (the cable's controller says "configured") the
 * console does what Settings > System > "When connected to a computer"
 * says: ask (the default: the "Use USB to" dialog), start Transfer files
 * straight away, USB debugging as the switch says, or Charge only. A
 * connection is seen on any page the console is resting on; while a
 * panel, dialog, Game Switcher, lock or transition is up the connection
 * waits and asks as soon as it clears, while the cable stays configured.
 * Never in child mode.
 *
 * The dialog asks: Transfer files, USB debugging (only with Developer
 * options' switch on) or Charge only. Transfer files gives X7DATA
 * (/share) to the computer as a USB drive: the console unmounts it, so
 * from the start until it is back nothing here may read or write /share.
 * The transfer screen is the whole screen; B stops (after a question),
 * the computer's Eject or the cable pulled out stops it by itself, and a
 * game or an app asked for meanwhile is held back by a question that
 * offers to stop first. Settings > System > Transfer files starts it by
 * hand, the same way, and waits for a computer if none is attached.
 *
 * The cable is looked at four times a second in the frame and costs a
 * redraw only when its dialog opens or closes. Its changes, why a connection
 * did not open the dialog, and what x7-usb-transfer answered are lines in the
 * switcher log ("usb cable: ...", "usb transfer: ...").
 */
#ifndef X7_USBXFER_H
#define X7_USBXFER_H

/* "When connected to a computer" (Settings > System): what a new
 * connection does */
enum usb_connect {
	USB_CONNECT_ASK = 0,	/* the "Use USB to" dialog (the default) */
	USB_CONNECT_FILES,	/* Transfer files, straight away */
	USB_CONNECT_DEBUG,	/* USB debugging, as the switch says */
	USB_CONNECT_CHARGE	/* Charge only: the shell off for this cable */
};
/* the saved choice; USB_CONNECT_ASK when unset or unknown, and while the
 * USB debug shell option is off for USB_CONNECT_DEBUG */
int  usbx_connect_get(void);
/* save it (0 ok, -1 the card refused) */
int  usbx_connect_set(int mode);
/* Settings > System's Transfer files row: start the transfer by hand,
 * with the dialog's own gates and path */
void usbx_manual(void);

/* at start-up (after the security file, before X7DATA is read): a transfer
 * a frontend that died left is shown again, or ended at once when the
 * computer let go of it */
void usbx_init(void);
/* sysconf was read (or read again): mirror usb_connect to the boot
 * partition's devopts when it holds the key */
void usbx_settings_loaded(void);
/* once a frame: the cable, while the computer has X7DATA its state, and
 * X7DATA mounted again when it was left unmounted */
void usbx_tick(void);
/* Settings > Storage: ask the X7DATA repair question again */
void usbx_repair_ask(void);
/* the gadget was unbound and bound by someone else's change (the USB
 * debugging switch): its re-plug is ours */
void usbx_gadget_changed(void);
/* a repair ran: the next mount try does not wait out the failed ones */
void usbx_remount_reset(void);
/* ... and it is tried at the next tick (SCAN AGAIN) */
void usbx_remount_now(void);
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
