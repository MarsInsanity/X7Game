/* x7-remote.h - the constants and the injection contract shared by the
 * x7-remote modules: x7-remoted.c (phase A: the stream daemon) and
 * inject.c (phase C: the uinput helper). The wire protocol is
 * docs/REMOTE-PLAN.md sections 1-3 and 6; this header is where its exact
 * byte layout is pinned down, so both modules (and the PC side, which
 * reads the same plan) cannot drift apart.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef X7_REMOTE_H
#define X7_REMOTE_H

/* ---------------------------------------------------------------- wire */
/* One TCP connection at a time on 10.77.0.2:5001 (usb0; the PC is always
 * 10.77.0.1). After the ASCII banner line every message is a 4-byte
 * big-endian length (the payload's byte count) followed by that many
 * bytes, whose first byte is a tag:
 *
 *   'J'  a JSON object, one line (control both ways)
 *   'F'  a frame block, daemon to PC only (a client that sends one is a
 *        bad tag: the connection closes)
 *
 * Every multi-byte integer on the wire is big-endian, in the frame
 * header, the tile headers and the RLE runs alike. */
#define X7R_PORT	5001
#define X7R_BIND_ADDR	"10.77.0.2"	/* usb0 only, always */
#define X7R_PEER_ADDR	"10.77.0.1"	/* the only accepted client address */
#define X7R_BANNER	"X7R/1\n"

/* Frame block: the 16-byte header (REMOTE-PLAN.md 2's field list, in
 * order, then two zero pad bytes), then the tiles:
 *
 *   u32 frame id (increments on every block, SHOT and stream alike)
 *   u16 w, u16 h      the frame's size (the scale window's, when the
 *                     hardware scaler is on - the tiles are of the
 *                     frame, never of the letterboxed screen)
 *   u8  codec         1 = RLE (the only codec defined in v1)
 *   u8  ntiles        how many tiles follow (at most 255; a 640x480
 *                     frame is 80 tiles of 64x64)
 *   u32 payload bytes the bytes of the tiles that follow the header
 *   2 bytes           pad, zero
 *
 * Every field of the header and of the tile headers is big-endian, like
 * the message length.  Each tile: u16 x, u16 y, u16 w, u16 h, u16
 * rlelen, then rlelen bytes of RLE (x, y, w, h in frame pixels; an edge
 * tile is its real size).  Codec 1's RLE is a stream of runs, each a
 * pair of u16s: u16 count (1..65535 pixels), u16 pixel (RGB565), both
 * little-endian - the fb's own order, and the one the PC's decoder
 * tries first.  The PC composes the tiles over its own copy of the
 * frame. */
#define X7R_CODEC_RLE	1

/* Control commands (JSON, all with "v":1, all answered with the
 * request's "id", successes {"ok":true,...}): HELLO, SHOT {raw},
 * STREAM {on,fps}, INPUT {op:down|up|tap, btn, ms?}, STATE, LOG {n},
 * LAUNCH {system,rom}, FRAME_STATS, BYE.  Unknown command:
 * {"id":n,"error":"unknown","v":1}.  A byte-count mismatch or a bad tag
 * closes the connection.
 *
 * INPUT tap is down, a wait, and up: the answer goes out at once and the
 * tick releases the button when ms has passed (100 ms at most, the
 * stream-off tick), so no command ever waits inside the event loop.
 * LAUNCH takes the system's cores from /usr/share/x7game/systems.txt as
 * the frontend does and runs `x7-launch <core> <path>`. */

/* ----------------------------------------------------------- injection */
/* inject.c (this package) owns the "X7 Remote Pad" uinput device: the
 * daemon opens it while a client is served, says which named button
 * (REMOTE-PLAN.md 6's names) goes down or up, releases everything when
 * the connection is lost, and destroys the pad when the connection ends
 * or the gate turns off - the kernel then drops the device, x7-padd
 * releases what the source held and the frontend's raw scan stops
 * seeing it.  The name is not x7-padd's PAD_NAME (below), so x7-padd
 * opens the device as one more source and merges it into the virtual
 * pad, and the frontend's raw scan (every device with BTN_SOUTH or
 * BTN_DPAD_UP except the pad) takes it when the virtual pad is missing.
 * No VOL or POWER key: volume, brightness and power-off stay x7-hwmon's,
 * untouched by injection. */
#define X7R_REMOTE_NAME	"X7 Remote Pad"

#endif
