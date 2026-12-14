// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * inject - the "X7 Remote Pad" uinput device (REMOTE-PLAN 3).
 *
 * x7-remoted creates it while a client is served, writes there what the
 * PC's INPUT commands ask, and destroys it when the connection ends or the
 * gate turns off - the kernel then drops the device, x7-padd releases what
 * the source held and the frontend's raw scan stops seeing it. The name is
 * not x7-padd's PAD_NAME ("X7 Game Gamepad"), so x7-padd opens the device
 * as one more source and merges it into the virtual pad, and the
 * frontend's raw scan (every device with BTN_SOUTH or BTN_DPAD_UP except
 * the pad) takes it when the virtual pad is missing. No VOL or POWER key:
 * volume, brightness and power-off stay x7-hwmon's, untouched by
 * injection.
 *
 * The interface (x7-remoted.c calls these; the D-pad names move the hat,
 * which x7-padd merges into the virtual pad's hat):
 *
 *   inject_open()          create the device; 0 ok, -1 failed
 *   inject_btn(name, down) press or release one button by the protocol's
 *                          name (REMOTE-PLAN 6: up down left right a b x y
 *                          l1 l2 r1 r2 start select fn); 0 ok, -1 unknown
 *   inject_release_all()   everything this device holds goes up: a lost
 *                          connection runs it before the device goes away
 *   inject_close()         destroy the device; safe twice, and open may
 *                          follow again (a new client after the gate cycled)
 */
#ifndef X7_INJECT_H
#define X7_INJECT_H

int inject_open(void);
int inject_btn(const char *name, int down);
void inject_release_all(void);
void inject_close(void);

#endif
