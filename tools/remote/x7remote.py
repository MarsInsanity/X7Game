#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""x7remote - the PC side of X7 Game's remote view and control over the USB
cable (docs/REMOTE-PLAN.md is the design; its sections 1-3 and 6 are the
contract with the console's daemon).

A library (Remote) and a small command line:

  x7remote.py shot [--raw] [--out FILE]     one frame now (a fast x7shot)
  x7remote.py press BTN [--ms N]            down, sleep, up
  x7remote.py hold BTN / release BTN        explicit half-presses
  x7remote.py wait change [T]               return when the screen changed
  x7remote.py wait stable MS [T]            return when it has settled
  x7remote.py launch SYSTEM ROM             the daemon's LAUNCH over TCP
  x7remote.py log [--n N]                   the emulator's stderr tail
  x7remote.py stream on|off [--fps N]       turn the live stream on/off
  x7remote.py state                         gate, stream, battery, load
  x7remote.py view [--map M]                the viewer window (x7view.py)
  x7remote.py relay [COMx] --listen H:P     NAT WSL: hold the USB network on
                                            the Windows side (see below)

Global options: the ones x7perf shares (--port, --host, --net, --pc-host,
--bridge-token, -v; `x7perf.py -h` explains them), plus --tcp-port (the
daemon's port, default 5001) and --relay HOST:PORT.

Needs Python 3.8+; pyserial (`python -m pip install pyserial`) for the verbs
that use the serial shell (log's fallback, state's battery and load, push,
bench), like x7perf. Everything else is stdlib.

The wire, as this file speaks it (whoever changes a format changes it here
and in docs/REMOTE-PLAN.md in the same commit):

  The PC connects a TCP socket to the console's 10.77.0.2:5001 (bound to
  usb0 on the device; a second client is refused). The daemon answers one
  ASCII banner line, `X7R/1`; from then on every message is a 4-byte
  big-endian length + payload whose first byte is a tag:

    J  a one-line JSON object. Commands are {"v":1,"id":n,"cmd":...}; the
       daemon answers with the same id; an unknown command gets
       {"id":n,"error":"unknown","v":1}. {"event":...} messages are
       notices (the x7-bench pause), not answered.
    F  a frame block: u32 frame id, u16 w, u16 h, u8 codec (1 = RLE
       tiles), u8 ntiles, u32 payload bytes, then per tile u16 x, y, w,
       h, rlelen and the runs: (count, color) pairs of LITTLE-endian u16s
       (count pixels of color; the pixels are RGB565, little-endian, as
       the framebuffer holds them). The other header fields are
       big-endian. The plan calls the header 16 bytes but its fields are
       14: this side accepts both layouts (2 pad bytes before the first
       tile) and sticks with whichever the daemon uses.

  Replies this side reads: SHOT -> {"id","ok","frame","w","h","scale",
  "retries"} then one frame block; FRAME_STATS -> {"id","cps","retries",
  "fps","bytes","dirty"}, where `dirty` is the tile count changed since
  the last SHOT or the last FRAME_STATS reply, whichever came later -
  that is what wait_change and wait_stable read, so no pixels move for
  them; LOG -> {"id","log"}; LAUNCH -> {"id","launched"}; STATE ->
  {"gate","child","client","stream","fps","last_launch"}.

  A still screen sends nothing at all (the daemon's idle skip), so
  silence is not a lost connection: Remote.frames() pings with
  FRAME_STATS when the stream has been quiet, and only a real close or a
  damaged message ends a session.

Windows, Linux, WSL. Control over serial works everywhere x7perf does
(COMx, /dev/ttyACM0, socket:// through the bridge). The TCP side needs
this PC to hold 10.77.0.1 on the USB adapter: native Windows and Linux
have it from the NCM adapter, mirrored-mode WSL shares it. NAT WSL cannot
reach 10.77.0.x at all: run `x7remote.py relay [COMx] --listen
127.0.0.1:7778` on Windows (it also runs x7perf's serial bridge on
--serial-listen when you give the COM port), then use --relay
127.0.0.1:7778 here; the relay is the bridge's token-checked localhost
listener with its bytes piped to 10.77.0.2:5001, so --bridge-token and
$X7PERF_BRIDGE_TOKEN work unchanged.

A launch made here is NOT counted toward the play allowance (SECURITY.md
5.1): it is not started through the frontend, so no frontend counts it -
the same exemption a game started from the shell has. The buttons
injected while a connection is up are indistinguishable from physical
ones and do feed the play-time accounting, but remote control is refused
while child mode is on (docs/REMOTE.md 1), so an injected press can never
land in a counted session.
"""

import argparse
import json
import os
import secrets
import select
import socket
import struct
import sys
import threading
import time

_HERE = os.path.dirname(os.path.abspath(__file__))
_PERF = os.path.normpath(os.path.join(_HERE, "..", "perf"))
if _PERF not in sys.path:
    sys.path.insert(0, _PERF)
import x7perf  # noqa: E402

PROTO = "X7R/1"
REMOTE_PORT = 5001			# 5000 is x7-bench's
MAX_MSG = 16 << 20			# a frame block is hundreds of KB; be generous
TAG_JSON, TAG_FRAME = ord("J"), ord("F")
CODEC_RLE = 1
TILE = 64				# the daemon's dirty-tile edge, informational here
IDLE_TIMEOUT = 10.0			# s of a still stream before frames() pings
LAUNCH_WAIT = 45.0			# s the daemon's LAUNCH may hold the reply
BUTTONS = tuple("up down left right a b x y l1 l2 r1 r2 start select fn".split())
# the device's names for the same buttons (the uinput device's codes), only
# meaningful to the daemon; the PC passes the console's names through
DEFAULT_SCALE = "none"


class RemoteError(Exception):
    """A remote session cannot be had or did not do what was asked."""


class Disconnected(RemoteError):
    """The daemon closed the connection (the gate went off, it died, the
    cable left). The held buttons are released on the next reconnect."""


class ProtocolError(RemoteError):
    """The other side does not speak what this side speaks."""


class FramingError(ProtocolError):
    """A damaged message (a byte count off, a bad tag, a short block): the
    connection is dead by the protocol's rule; x7remote reconnects once."""


def _fmt_os_error(e, host, port):
    """Why a connect failed, in the gate's terms (fail closed: every reason
    says the gate may be off)."""
    why = getattr(e, "strerror", None) or str(e)
    if isinstance(e, socket.timeout) or "timed out" in why:
        return ("timed out: no answer from %s:%d. Either the USB cable is "
                "missing, or this PC does not hold %s on the USB network "
                "adapter (the console's gate cannot be reached without it)"
                % (host, port, x7perf.DEFAULT_PC_HOST))
    if "refused" in why.lower():
        return ("connection refused: nothing is listening on %s:%d. The "
                "remote daemon listens only while the console's USB debug "
                "shell switch is on (x7-devopts usb_shell on) and child "
                "mode is off, with the USB cable plugged in" % (host, port))
    return "%s (to %s:%d)" % (why, host, port)


def _connect_gate_error(e, host, port):
    return RemoteError("cannot reach the remote daemon: %s" %
                       _fmt_os_error(e, host, port))


# ------------------------------------------------------------------ frames


class Frame:
    """One screen as the daemon sent it: RGB565 pixels (little-endian u16s,
    w*h of them), its size, the scale attribute it came from and the
    page-flip retry count of the read."""

    def __init__(self, w, h, pixels, scale=DEFAULT_SCALE, retries=0, frame_id=None):
        self.w, self.h, self.pixels = w, h, pixels
        self.scale, self.retries, self.frame_id = scale, retries, frame_id

    def __repr__(self):
        return ("Frame(%dx%d, scale=%s, retries=%d, %d bytes)" %
                (self.w, self.h, self.scale, self.retries, len(self.pixels)))

    def rgb888(self):
        """The pixels as RGB bytes (3 per pixel), the way x7shot writes
        them: the top bits repeated into the low ones."""
        vals = struct.unpack("<%dH" % (len(self.pixels) // 2), self.pixels)
        out = bytearray()
        for v in vals:
            r, g, b = (v >> 11) & 0x1F, (v >> 5) & 0x3F, v & 0x1F
            out += bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4),
                          (b << 3) | (b >> 2)))
        return bytes(out)

    def to_ppm(self):
        """A P6 PPM of the frame (a viewer or an agent can open it)."""
        return b"P6\n%d %d\n255\n" % (self.w, self.h) + self.rgb888()


def rle_decode(runs, npix, endian=None):
    """An RLE run stream -> npix*2 bytes of RGB565 (little-endian). Runs are
    (count, color) pairs of u16s; `endian` ("<" or ">") picks theirs, None
    tries little then big and returns (bytes, endian) so a session can keep
    to what the daemon uses. Fails unless the runs cover exactly npix."""
    orders = [endian] if endian else ("<", ">")
    for e in orders:
        vals = struct.unpack(e + "%dH" % (len(runs) // 2), runs)
        if sum(vals[0::2]) != npix:
            continue
        out = bytearray(npix * 2)
        pos = 0
        for i in range(0, len(vals), 2):
            count, color = vals[i], vals[i + 1]
            if count == 0 or pos + 2 * count > len(out):
                break
            out[pos:pos + 2 * count] = color.to_bytes(2, "little") * count
            pos += 2 * count
        else:
            return bytes(out), e
    raise FramingError("an RLE tile whose runs do not cover its %d pixels"
                       % npix)


class Composer:
    """The PC's own copy of the frame, patched with the daemon's dirty
    tiles. A new frame id (or a new size) starts a fresh, black one: what
    the daemon does not send stays as it was."""

    def __init__(self):
        self.frame_id = None
        self.w = self.h = 0
        self.buf = b""

    def begin(self, frame_id, w, h):
        """A new frame id does not clear anything: the daemon's tiles are
        the difference against its last SENT frame, so they may span frame
        ids. Only a new size (or the first frame) starts a fresh, black
        one; a SHOT's full frame overwrites everything anyway."""
        if not self.buf or (w, h) != (self.w, self.h):
            self.frame_id, self.w, self.h = frame_id, w, h
            self.buf = bytearray(w * h * 2)
            return
        self.frame_id = frame_id

    def tile(self, x, y, tw, th, pix):
        if len(pix) != tw * th * 2:
            raise FramingError("a tile of %d bytes for %dx%d pixels" %
                               (len(pix), tw, th))
        for row in range(th):
            o = ((y + row) * self.w + x) * 2
            self.buf[o:o + 2 * tw] = pix[row * 2 * tw:(row + 1) * 2 * tw]

    def pixels(self):
        return bytes(self.buf)


def parse_frame_block(payload, layout=None):
    """A frame block's payload (after its F tag) -> (frame_id, w, h, codec,
    ntiles, tiles, layout) with tiles a list of (x, y, tw, th, runs_bytes).

    `layout` is where the tiles start: 14 (the header's fields, packed) or
    16 (the plan's number; 2 pad bytes after them). None detects it: the
    layout whose tile walk consumes the block exactly is the daemon's."""
    if len(payload) < 14:
        raise FramingError("a frame block of %d bytes" % len(payload))
    frame_id, w, h, codec, ntiles, plen = struct.unpack(">IHHBBI", payload[:14])
    if codec != CODEC_RLE:
        raise FramingError("a frame of codec %d (only %d, RLE tiles, is known)" %
                           (codec, CODEC_RLE))
    rest = len(payload) - 14
    if plen > rest:
        raise FramingError("a frame block saying %d payload bytes, holding %d" %
                           (plen, rest))
    # where the tiles start: the layout whose remaining bytes match the
    # header's count, else try both
    off_want = len(payload) - plen
    if layout is not None:
        layouts = [layout]
    elif off_want in (14, 16):
        layouts = [off_want]
    else:
        layouts = [14, 16]
    last = None
    for lay in layouts:
        try:
            return frame_id, w, h, codec, ntiles, _walk_tiles(payload, lay, w, h,
                                                              ntiles), lay
        except FramingError as e:
            last = e
    raise last


def _walk_tiles(payload, off, w, h, ntiles):
    tiles = []
    for i in range(ntiles):
        if off + 10 > len(payload):
            raise FramingError("a frame block short of tile %d" % i)
        x, y, tw, th, rlelen = struct.unpack(">HHHHH", payload[off:off + 10])
        off += 10
        if off + rlelen > len(payload):
            raise FramingError("a frame block short of tile %d's pixels" % i)
        if rlelen % 4:
            raise FramingError("tile %d's runs are %d bytes (pairs of u16s)" % (i, rlelen))
        if x + tw > w or y + th > h or not tw or not th:
            raise FramingError("tile %d at %d,%d %dx%d does not fit %dx%d" %
                               (i, x, y, tw, th, w, h))
        tiles.append((x, y, tw, th, payload[off:off + rlelen]))
        off += rlelen
    if off != len(payload):
        raise FramingError("%d bytes left over in a frame block" % (len(payload) - off))
    return tiles


def tiles_changed(a, b, w, h, tile=TILE):
    """How many w*h RGB565 frames' %dx%d tiles differ (the PC-side fallback
    for wait_change/wait_stable when the daemon does not report `dirty`)."""
    stride = w * 2
    n = 0
    for ty in range(0, h, tile):
        for tx in range(0, w, tile):
            tw = min(tile, w - tx)
            for row in range(min(tile, h - ty)):
                o = (ty + row) * stride + tx * 2
                if a[o:o + 2 * tw] != b[o:o + 2 * tw]:
                    n += 1
                    break
    return n


# ----------------------------------------------------------------- session


class _Reader:
    """A socket's byte stream, buffered: the handshake's lines and the
    4-byte framing share it, so bytes that arrive in the same recv after a
    line - a relay's BRIDGE_OK with the daemon's banner right behind it -
    are kept for the next read instead of thrown away with the line."""

    def __init__(self, sock, where="the daemon"):
        self.sock = sock
        self.where = where
        self.buf = bytearray()

    def line(self, timeout):
        """One line without its newline; Disconnected when the other side
        closed or said nothing in time, ProtocolError when what came is not
        a line at all (the banner is short)."""
        end = time.monotonic() + timeout
        while True:
            i = self.buf.find(b"\n")
            if i >= 0:
                line = bytes(self.buf[:i])
                del self.buf[:i + 1]
                return line
            if len(self.buf) > 256:
                raise ProtocolError("no banner line, just %r" % bytes(self.buf[:60]))
            left = end - time.monotonic()
            if left <= 0:
                raise Disconnected("connected, but no banner within %.0f s from %s"
                                   % (timeout, self.where))
            self.sock.settimeout(left)
            try:
                b = self.sock.recv(256)
            except socket.timeout:
                continue
            except OSError as e:
                raise Disconnected("the daemon (or the relay) closed the connection "
                                   "before its banner: %s. Another client may be "
                                   "connected, or the gate just went off" % e)
            if not b:
                raise Disconnected("the daemon (or the relay) closed the connection "
                                   "before its banner: another client may be "
                                   "connected, or the gate just went off")
            self.buf += b

    def take(self, n):
        """Up to n bytes already read, without touching the socket."""
        out = bytes(self.buf[:n])
        del self.buf[:n]
        return out


class _Slot:
    """One call() waiting for its reply: the reply itself, or the error that
    ended the connection under it."""

    __slots__ = ("event", "reply", "error")

    def __init__(self):
        self.event = threading.Event()
        self.reply = None
        self.error = None


class _Session:
    """One TCP connection to the daemon: the banner, the framing, the
    pending reply, the composer and the notices."""

    def __init__(self, host, tcp_port, relay=None, pc_host=x7perf.DEFAULT_PC_HOST,
                 bridge_token=None, bridge_token_file=None, connect_timeout=5.0,
                 verbose=False, log=None):
        self.host, self.tcp_port, self.relay = host, tcp_port, relay
        self.pc_host = pc_host
        self.bridge_token, self.bridge_token_file = bridge_token, bridge_token_file
        self.connect_timeout = connect_timeout
        self.verbose = verbose
        self._log = log or (lambda m: sys.stderr.write(m + "\n"))
        self.sock = None
        self._rd = None				# the buffered reader of sock
        self._readers = threading.RLock()	# one message read at a time
        self._replies = {}			# id -> _Slot: the calls waiting
        self._replies_lock = threading.Lock()
        self._send_lock = threading.Lock()
        self.composer = Composer()
        self.layout = None			# 14 or 16, once the daemon shows its hand
        self.endian = None			# the RLE runs' byte order, same
        self.frame_seq = 0			# every frame block seen
        self.last_scale = DEFAULT_SCALE
        self.events = []			# {"event":...} notices, in order
        self._id = 0

    # -- connect / close
    def connect(self):
        """Connect, take the banner, say HELLO. Every failure says what the
        person at the console can do about it."""
        sock, rd = self._tcp()
        try:
            line = rd.line(self.connect_timeout)
            if line != PROTO.encode():
                if line.startswith(b"X7R/"):
                    raise ProtocolError(
                        "the daemon speaks %r, this PC speaks %r: update one side "
                        "(docs/REMOTE-PLAN.md 2 is the contract)" %
                        (line.decode("utf-8", "replace"), PROTO))
                raise ProtocolError("%s:%d is not an X7R remote daemon (banner %r)" %
                                    (self.host, self.tcp_port, line[:40]))
        except BaseException:
            try:
                sock.close()
            except OSError:
                pass
            raise
        self.sock, self._rd = sock, rd
        self.say("connected; the daemon speaks " + line.decode())
        self._id = 0
        self.call("HELLO", self.connect_timeout, agent="x7remote")

    def _tcp(self):
        """The connected socket and its buffered reader. Through the relay,
        its own handshake is done here: one token line out, BRIDGE_OK back
        (and the daemon's banner may already be behind it in the reader)."""
        if self.relay:
            rhost, _, rport = self.relay.rpartition(":")
            if not rhost:
                raise RemoteError("--relay wants HOST:PORT, got %r" % self.relay)
            token = x7perf.bridge_token(self.bridge_token, self.bridge_token_file)
            if not token:
                raise RemoteError("%s is the relay (`x7remote.py relay`), which wants "
                                  "its token: --bridge-token, $X7PERF_BRIDGE_TOKEN, or "
                                  "its token file (--bridge-token-file; %s by default)" %
                                  (self.relay, x7perf.BRIDGE_TOKEN_FILE))
            try:
                sock = socket.create_connection((rhost, int(rport)),
                                                timeout=self.connect_timeout)
            except OSError as e:
                raise _connect_gate_error(e, rhost, int(rport))
            rd = _Reader(sock, self.relay)
            sock.sendall(x7perf.BRIDGE_HELLO + token.encode() + b"\n")
            line = rd.line(self.connect_timeout)
            if line != x7perf.BRIDGE_OK.strip():
                sock.close()
                raise RemoteError("the relay at %s refused the connection (a wrong "
                                  "token, or another client is connected): %r" %
                                  (self.relay, line[:40]))
            return sock, rd
        source = self._source()
        try:
            sock = socket.create_connection((self.host, self.tcp_port),
                                            timeout=self.connect_timeout,
                                            source_address=source)
        except OSError as e:
            raise _connect_gate_error(e, self.host, self.tcp_port)
        return sock, _Reader(sock, self.host)

    def _source(self):
        """Bind the connection to this PC's own address on the USB network
        (10.77.0.1), as x7perf's pushes do: never by the default route."""
        if not self.pc_host or self.pc_host == "any":
            return None
        s = socket.socket()
        try:
            s.bind((self.pc_host, 0))
        except OSError:
            raise RemoteError("this PC has no network interface with the address %s, "
                              "so the USB network is not set up here (the console's "
                              "adapter must give this PC %s/24); not connecting by any "
                              "other route" % (self.pc_host, self.pc_host))
        finally:
            s.close()
        return (self.pc_host, 0)

    def close(self):
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None
        # a call() still waiting must not wait out its timeout for a socket
        # that is gone: it is told now
        with self._replies_lock:
            pending, self._replies = list(self._replies.values()), {}
        for slot in pending:
            slot.error = Disconnected("the connection closed while waiting for a reply")
            slot.event.set()
        self.say("closed")

    def say(self, msg):
        if self.verbose:
            self._log("x7remote: " + msg)

    # -- the framing
    def send_json(self, obj):
        # names as UTF-8, not \u escapes: an emoji would go as two halves. A
        # file name's undecodable bytes go as they are (the console refuses)
        payload = json.dumps(obj, ensure_ascii=False).encode(
            "utf-8", "surrogateescape")
        if len(payload) > MAX_MSG:
            raise RemoteError("a command of %d bytes is too long" % len(payload))
        sock = self.sock
        if sock is None:
            raise Disconnected("the connection is not up")
        try:
            # one sender at a time: a frame reader may be pinging while the
            # window's keys are pressed, and two sends interleaved would be
            # one damaged message
            with self._send_lock:
                sock.sendall(struct.pack(">I", len(payload) + 1) + b"J" + payload)
        except OSError as e:
            self.close()
            raise Disconnected("the connection dropped while sending: %s; the held "
                               "buttons are released on the next reconnect" % e)

    def _message(self, timeout):
        """(tag, payload) of exactly one message, no dispatch. The reader
        lock is the caller's: one message cannot be split by two readers."""
        end = time.monotonic() + timeout
        head = self._recv(4, timeout)
        (n,) = struct.unpack(">I", head)
        if not 1 <= n <= MAX_MSG:
            raise FramingError("a message of %d bytes (the limit is %d)" % (n, MAX_MSG))
        # a message that has started must finish: a second of stall is a
        # stall, not a timeout on the wait
        payload = self._recv(n, max(1.0, end - time.monotonic()))
        tag = payload[0]
        if tag not in (TAG_JSON, TAG_FRAME):
            self.close()
            what = chr(tag) if 32 <= tag < 127 else repr(tag)
            raise FramingError("a message tagged %s (only J and F exist); the "
                               "connection is closed: reconnect and shoot again" % what)
        return tag, payload[1:]

    def read_message(self, timeout):
        """One message, wherever it is wanted: a frame goes to the composer,
        an event to `events`, a reply to the call() that waits for its id
        (that call gets None back). Only a message none of those want is
        returned, as (tag, payload). One thread reads at a time."""
        end = time.monotonic() + timeout
        while True:
            left = end - time.monotonic()
            if left <= 0:
                raise RemoteError("no message within %.0f s" % timeout)
            with self._readers:
                left = end - time.monotonic()
                if left <= 0:
                    raise RemoteError("no message within %.0f s" % timeout)
                tag, payload = self._message(left)
            if tag == TAG_FRAME:
                self.take_frame(payload)
                return None
            rep = self._json(payload)
            if self._deliver(rep):
                return None
            if rep.get("event"):
                self.events.append(rep)
                self.say("event: " + json.dumps(rep))
                return None
            return TAG_JSON, payload

    def _json(self, payload):
        """A JSON message's object; a message that is not one is framing
        damage (the connection is dead by the protocol's rule)."""
        try:
            rep = json.loads(payload.decode())
        except (ValueError, UnicodeDecodeError):
            raise FramingError("a JSON message that is not JSON: %r" % payload[:60])
        if not isinstance(rep, dict):
            raise FramingError("a JSON message that is not an object: %r"
                               % payload[:60])
        return rep

    def _deliver(self, rep):
        """The reply to a waiting call(): hand it over, True. False when no
        thread waits for this id (nobody's, or one already timed out)."""
        mid = rep.get("id")
        if mid is None:
            return False
        with self._replies_lock:
            slot = self._replies.pop(mid, None)
        if slot is None:
            return False
        slot.reply = rep
        slot.event.set()
        return True

    def _recv(self, n, timeout):
        """Exactly n bytes: the reader's buffer first, then the socket. A
        silence with no byte of the message in hand is a RemoteError - the
        connection is fine, nothing is happening (a still screen sends
        nothing); a message that stalls half-way, or a drop, is
        Disconnected."""
        sock = self.sock
        if sock is None:
            raise Disconnected("the connection is not up")
        buf = self._rd.take(n)
        end = time.monotonic() + timeout
        while len(buf) < n:
            left = end - time.monotonic()
            if left <= 0:
                if not buf:
                    raise RemoteError("no message within %.1f s" % timeout)
                raise Disconnected("the daemon stopped talking after %d of %d bytes "
                                   "of a message" % (len(buf), n))
            try:
                sock.settimeout(left)
                b = sock.recv(n - len(buf))
            except socket.timeout:
                continue
            except OSError as e:
                self.close()
                raise Disconnected("the connection dropped: %s" % e)
            if not b:
                self.close()
                raise Disconnected("the daemon closed the connection (the gate went "
                                   "off, the cable left, or the daemon died); the "
                                   "held buttons are released on the next reconnect")
            buf += b
        return buf

    # -- a command
    def call(self, cmd, timeout=10.0, **fields):
        """Send {"v":1,"id":n,"cmd":...} and return the reply with the same
        id; raises RemoteError with the daemon's word when it answers with
        an error. Frames and events that arrive meanwhile are taken in, and
        so are other threads' replies - whichever thread reads first hands
        each one on (the stream and the window's keys share one socket)."""
        obj = {"v": 1, "cmd": cmd}
        obj.update(fields)
        slot = _Slot()
        # the id and its slot together: two threads must never share an id
        # (the stream's reader and the window's keys both call)
        with self._replies_lock:
            self._id += 1
            mid = self._id
            self._replies[mid] = slot
        obj["id"] = mid
        try:
            self.say("cmd: " + json.dumps(obj)[:120])
            self.send_json(obj)
            end = time.monotonic() + timeout
            while not slot.event.is_set():
                left = end - time.monotonic()
                if left <= 0:
                    raise RemoteError("no reply to %s within %.0f s (the daemon is "
                                      "stuck?)" % (cmd, timeout))
                if not self._readers.acquire(blocking=False):
                    # the stream's reader has the socket: it delivers this
                    # reply as it passes (it dispatches every id it meets)
                    slot.event.wait(min(left, 0.05))
                    continue
                try:
                    self.read_message(left)
                except RemoteError as e:
                    if isinstance(e, (Disconnected, FramingError)):
                        raise
                    # nothing at all came for the whole timeout: a daemon
                    # that says nothing to a command is gone or wedged, and
                    # one fresh session is worth the try
                    self.close()
                    raise Disconnected("no reply to %s within %.0f s and not a "
                                       "byte of anything else" % (cmd, timeout))
                finally:
                    self._readers.release()
        finally:
            with self._replies_lock:
                self._replies.pop(mid, None)
        if slot.error is not None:
            raise slot.error
        if slot.reply.get("error"):
            raise RemoteError("%s: the daemon said %r" % (cmd, slot.reply["error"]))
        return slot.reply

    def take_frame(self, payload):
        """A frame block into the composer; the layout and the runs' byte
        order stay whatever this daemon turns out to use."""
        fid, w, h, codec, ntiles, tiles, lay = parse_frame_block(payload, self.layout)
        self.layout = self.layout or lay
        self.composer.begin(fid, w, h)
        for x, y, tw, th, runs in tiles:
            pix, e = rle_decode(runs, tw * th, self.endian)
            self.endian = self.endian or e
            self.composer.tile(x, y, tw, th, pix)
        self.frame_seq += 1
        return fid, w, h

    def frame(self, after_seq, timeout=15.0):
        """The next frame block's (frame_id, w, h, pixels): at once when one
        arrived after `after_seq` was noted (it is in the composer), else
        when the next one does. Frames and events that arrive meanwhile are
        taken in."""
        end = time.monotonic() + timeout
        while self.frame_seq <= after_seq:
            left = end - time.monotonic()
            if left <= 0:
                raise RemoteError("no frame within %.0f s (the stream is off?)" % timeout)
            self.read_message(left)
        return (self.composer.frame_id, self.composer.w, self.composer.h,
                self.composer.pixels())

    def next_frame(self, timeout=5.0):
        """(frame_id, w, h, pixels) of the next frame block, whenever it
        comes; JSON messages are taken in."""
        return self.frame(self.frame_seq, timeout)


# ------------------------------------------------------------------ remote


class Remote:
    """The console, seen from a PC: one TCP session to the daemon (SHOT,
    STREAM, INPUT, FRAME_STATS, LAUNCH, LOG, STATE) and x7perf's Console for
    the serial side's extras (push, bench, LOG's fallback, STATE's battery
    and load).

    The TCP side connects on first use and reconnects once after a drop -
    releasing the buttons it held first, so nothing sticks (the protocol's
    resync rule; the daemon destroys its input device on a lost connection
    anyway). A lost connection raises Disconnected when the retry also
    fails: then the gate is off or the cable is gone.
    """

    def __init__(self, port=None, baud=115200, host=x7perf.DEFAULT_HOST,
                 tcp_port=REMOTE_PORT, relay=None, pc_host=x7perf.DEFAULT_PC_HOST,
                 net="auto", nc_port=x7perf.DEFAULT_NC_PORT,
                 bridge_token=None, bridge_token_file=None, con=None,
                 verbose=False, log=None):
        self.port, self.baud = port, baud
        self.host, self.tcp_port, self.relay = host, tcp_port, relay
        self.pc_host, self.net = pc_host, net
        self.nc_port = nc_port
        self.bridge_token, self.bridge_token_file = bridge_token, bridge_token_file
        self.verbose = verbose
        self._log = log or (lambda m: sys.stderr.write(m + "\n"))
        self.con = con			# the serial side; built on first use
        self._own_con = False
        self.sess = None
        self._held = set()		# the buttons this side holds down
        self._connect_lock = threading.Lock()	# two threads, one session

    # -- connection
    def connect(self):
        """A session on demand: an existing one is kept, but one that was
        closed under us (sock is None, the reader thread or a failed send
        closed it) is not a session at all."""
        if self.sess is None or self.sess.sock is None:
            with self._connect_lock:
                if self.sess is None or self.sess.sock is None:
                    # (the window's reader thread and its keys both ask,
                    # and the daemon takes one client: whoever is second
                    # must not make a second session)
                    sess = _Session(self.host, self.tcp_port, self.relay,
                                    self.pc_host, self.bridge_token,
                                    self.bridge_token_file,
                                    verbose=self.verbose, log=self._log)
                    try:
                        sess.connect()
                    except BaseException:
                        sess.close()		# no half-made session
                        raise
                    self.sess = sess
                    self._fail_closed()		# a fresh session only
        return self

    def close(self):
        """BYE and release what is held (best effort, no reconnects: the
        daemon destroys its input device when the connection ends anyway)."""
        if self.sess is not None:
            sess, self.sess = self.sess, None
            try:
                for btn in sorted(self._held):
                    sess.call("INPUT", 5.0, op="up", btn=btn)
                self._held.clear()
                sess.call("BYE", 5.0)
            except (RemoteError, OSError):
                pass
            sess.close()
            self.sess = None

    def __enter__(self):
        return self.connect()

    def __exit__(self, *exc):
        self.close()

    def _fail_closed(self):
        """A fresh connection releases the buttons a lost one left down
        (fail closed: an unexpected close ends the injection first)."""
        if self._held and self.sess is not None:
            held, self._held = sorted(self._held), set()
            self._log("x7remote: releasing %s left held by the lost connection" %
                      " ".join(held))
            for btn in held:
                self._raw_input("up", btn)

    def _retrying(self, fn):
        """Run fn; on a dead or corrupt connection, close, reconnect (which
        releases the held buttons) and run it once more."""
        try:
            return fn()
        except (Disconnected, FramingError) as e:
            self._log("x7remote: %s; reconnecting once" % e)
            if self.sess is not None:
                self.sess.close()
                self.sess = None
            self.connect()
            return fn()

    # -- the agent API (REMOTE-PLAN.md 6)
    def shot(self, raw=False, timeout=15.0):
        """One frame now (STREAM off is fine): a Frame with pixels, w, h,
        the scale it came from and the flip-retry count.

        `raw` is advisory, and already the truth: the daemon reads the
        scale window's own rows (REMOTE-PLAN 2, "the screen it reads"), so
        a scaled game's frame is its own, unstretched, pixels - never the
        letterbox. It sends the field for the protocol's sake; the answer
        is the same either way."""
        def once():
            seq0 = self.sess.frame_seq
            rep = self.sess.call("SHOT", timeout, raw=bool(raw))
            # the stream's frame blocks carry no scale (REMOTE-PLAN 2),
            # so this reply is the only source: latch it for frames()'
            # metadata before the pixels are fetched
            self.sess.last_scale = rep.get("scale", DEFAULT_SCALE)
            want = rep.get("frame")
            if want is not None and self.sess.composer.frame_id == want:
                # the block arrived while the reply was being read
                fid, w, h = want, self.sess.composer.w, self.sess.composer.h
                pixels = self.sess.composer.pixels()
            else:
                fid, w, h, pixels = self.sess.frame(seq0, timeout)
            return Frame(w, h, pixels, scale=rep.get("scale", DEFAULT_SCALE),
                         retries=int(rep.get("retries", 0)), frame_id=fid)
        return self._with_session(once)

    def press(self, btn, ms=120):
        """Down, `ms` milliseconds, up; returns after the up is sent."""
        self.hold(btn)
        time.sleep(ms / 1000.0)
        self.release(btn)

    def hold(self, btn):
        self._raw_input("down", btn)
        self._held.add(btn)

    def release(self, btn):
        self._raw_input("up", btn)
        self._held.discard(btn)

    def release_all(self):
        """Every button up, held or not: what a lost connection runs (and
        the viewer's panic key runs under it). Best effort: with no session
        nothing can be sent and the daemon releases the pad itself when the
        connection ends, so this never reconnects and never raises (the
        caller may be an exit path or a reader thread's failure handler)."""
        self._held.clear()
        sess = self.sess
        if sess is None or sess.sock is None:
            return
        for btn in BUTTONS:
            try:
                sess.call("INPUT", 2.0, op="up", btn=btn)
            except RemoteError:
                return			# the connection is gone: the daemon let go

    def tap_seq(self, btns, ms=120):
        """Press in order: menus and PIN wheels."""
        for btn in btns:
            self.press(btn, ms)

    def bench_paused(self):
        """True when the daemon has said a benchmark holds the lock and has
        not said it is over since (REMOTE-PLAN 1 rule 3). The notices ride
        sess.events; the newest one decides."""
        events = getattr(self.sess, "events", None) or ()
        for ev in reversed(events):
            if isinstance(ev, dict) and ev.get("event") in ("paused", "resumed"):
                return ev["event"] == "paused"
        return False

    def wait_change(self, timeout, thr=1):
        """Seconds until the screen differs from the last SHOT by more than
        `thr` changed tiles; None on timeout. The daemon hashes the page
        every tick anyway, so this moves no pixels (its `dirty` count);
        without it - a daemon that does not report it, or one paused by
        x7-bench, whose tick stops before any of that - it compares SHOTs
        here instead (SHOT still captures under the pause)."""
        t0 = time.monotonic()
        base = self.shot()
        while True:
            st = {} if self.bench_paused() else self.frame_stats()
            dirty = st.get("dirty")
            if dirty is None:
                cur = self.shot()
                if cur.w != base.w or cur.h != base.h:
                    return time.monotonic() - t0
                if tiles_changed(base.pixels, cur.pixels, cur.w, cur.h) > thr:
                    return time.monotonic() - t0
            elif int(dirty) > thr:
                return time.monotonic() - t0
            left = timeout - (time.monotonic() - t0)
            if left <= 0:
                return None
            time.sleep(min(0.1, left))

    def wait_stable(self, ms, timeout):
        """True when the screen has not changed for `ms` milliseconds;
        False on timeout. Same device-side count as wait_change, and the
        same SHOT fallback under a benchmark's pause."""
        settle = ms / 1000.0
        t0 = time.monotonic()
        last = t0
        prev = None
        while True:
            st = {} if self.bench_paused() else self.frame_stats()
            dirty = st.get("dirty")
            if dirty is None:
                cur = self.shot()
                if prev is None:
                    last = time.monotonic()	# quiet time starts at the look
                elif (cur.w != prev.w or cur.h != prev.h or
                      tiles_changed(prev.pixels, cur.pixels, cur.w, cur.h)):
                    last = time.monotonic()
                prev = cur
            elif int(dirty):
                last = time.monotonic()
            now = time.monotonic()
            if now - last >= settle:
                return True
            if now - t0 >= timeout:
                return False
            time.sleep(min(0.05, max(0.0, timeout - (now - t0))))

    def stream(self, on=True, fps=10):
        """Turn the live stream on or off (the viewer's job; an agent loop
        that benchmarks leaves it off)."""
        return self._cmd("STREAM", 10.0, on=bool(on), fps=int(fps))

    def frames(self, idle_timeout=IDLE_TIMEOUT):
        """Yield Frames as the daemon sends them (STREAM on); notices are
        stored, replies ignored. The viewer's pump.

        A still screen sends nothing (the daemon's idle skip, REMOTE-PLAN 1
        rule 4), so silence is not a lost connection: an idle gap costs one
        FRAME_STATS ping - which also proves the daemon is still there and
        turns a dead one into the Disconnected that starts a reconnect -
        and the wait goes on."""
        while True:
            try:
                fid, w, h, pixels = self.sess.next_frame(idle_timeout)
            except (Disconnected, FramingError):
                raise
            except RemoteError:
                # quiet for a whole idle window: the screen is still (or
                # the daemon is gone, which the ping finds out). The ping
                # is not retried here: a real drop must reach the caller,
                # which reconnects and turns the stream on again.
                self.sess.say("no frame in %.0f s; pinging" % idle_timeout)
                self.sess.call("FRAME_STATS", 10.0, window=10)
                continue
            yield Frame(w, h, pixels, scale=self.sess.last_scale,
                        frame_id=fid)

    def frame_stats(self, window=10):
        """The daemon's own view: changes per second in the last window (a
        proxy for fps), the flip-retry count, the stream's fps and bytes,
        and the changed tiles since the last SHOT (`dirty`). A real timing
        number still comes from x7-bench (PERF-HARNESS.md 5)."""
        rep = self._cmd("FRAME_STATS", 10.0, window=int(window))
        return {k: v for k, v in rep.items() if k not in ("id", "v")}

    def state(self):
        """gate, child mode, client, stream on/off, fps, the last launch's
        game - plus battery and load from x7-bench --info over the shell
        when the serial side answers."""
        st = self._cmd("STATE", 10.0)
        st = {k: v for k, v in st.items() if k not in ("id", "v")}
        try:
            info = self.console().info()	# the serial side, opened here
        except Exception as e:			# the serial side is optional here
            st["serial"] = "unavailable: %s" % e
        else:
            for k in ("battery", "load"):
                if k in info:
                    st[k] = info[k]
        return st

    # -- starting a game, and the serial side's extras
    def launch(self, system, rom, timeout=LAUNCH_WAIT):
        """Launch /share/roms/<system>/<rom> through the daemon's LAUNCH:
        the daemon runs `x7-launch <core> <path>` and answers once the game
        is up (its own limit is 30 s) or when the launcher refused. The
        core is the daemon's to find from the system's name, and only that
        side can see the emulator's info file, so the serial shell has no
        part in this. Never retried: a second LAUNCH would start the game
        twice.

        NOT counted toward the play allowance (SECURITY.md 5.1): it is not
        the frontend that launches it."""
        self.connect()
        self.sess.call("LAUNCH", max(5.0, timeout), system=system, rom=rom)
        return True

    # (the Console's own errors come through as they are)
    def log_tail(self, n=100):
        """The last n lines of the emulator's stderr: the daemon's LOG
        (its /run/x7-emu.log view), or the shell's tail when the TCP side
        is not up."""
        try:
            rep = self._cmd("LOG", 10.0, n=int(n))
            return str(rep.get("log", ""))
        except (Disconnected, FramingError):
            raise
        except RemoteError:
            con = self.console()
            return con.run("tail -n %d /run/x7-emu.log 2>/dev/null" % int(n),
                           timeout=15).output

    def push(self, local, name=None, progress=None):
        """Copy a file into the console's bench folder (x7perf's push,
        sha256 checked)."""
        return self.console().push(local, name, progress=progress)

    def console(self):
        """The serial side's Console, opened on first use. An injected one
        (`con=`) is used as it is."""
        if self.con is None:
            self.con = x7perf.Console(self.port, self.baud, host=self.host,
                                      nc_port=self.nc_port, net=self.net,
                                      pc_host=self.pc_host,
                                      bridge_token=self.bridge_token,
                                      bridge_token_file=self.bridge_token_file,
                                      verbose=self.verbose, log=self._log)
            self._own_con = True
        if self._own_con and getattr(self.con, "link", None) is None:
            self.con.open()
        return self.con

    # -- plumbing
    def _with_session(self, fn):
        """connect() + fn, retried once on a dead or corrupt connection."""
        def run():
            self.connect()
            return fn()
        return self._retrying(run)

    def _cmd(self, cmd, timeout, **fields):
        return self._with_session(lambda: self.sess.call(cmd, timeout, **fields))

    def _raw_input(self, op, btn):
        btn = str(btn).lower()
        if btn not in BUTTONS:
            raise RemoteError("unknown button %r: the console's names are %s" %
                              (btn, " ".join(BUTTONS)))
        self._cmd("INPUT", 10.0, op=op, btn=btn)


# ------------------------------------------------------------------- relay


def _pump(a, b, stop=None):
    """Bytes from a to b and back, until either side closes."""
    socks = [a, b]
    try:
        while not (stop and stop.is_set()):
            r, _, x = select.select(socks, [], socks, 0.2)
            if x:
                return
            if not r:
                continue
            for s in r:
                data = s.recv(65536)
                if not data:
                    return
                (b if s is a else a).sendall(data)
    except OSError:
        pass


def serve_relay(listen, device, pc_host=x7perf.DEFAULT_PC_HOST, token=None,
                token_file=None, unsafe_listen=False, stop=None, verbose=True):
    """`x7remote.py relay`'s TCP side, for NAT WSL: WSL cannot reach the USB
    network's 10.77.0.x addresses, so a relay on the Windows side holds it.
    It is the bridge's shape (a root-equivalent door on a localhost port,
    one token, one client at a time, nothing sent before the token checks
    out), with its bytes piped to the daemon at `device` (host, port) from
    this PC's own address on the USB network. `stop` (an Event) ends it."""
    host, _, port = listen.rpartition(":")
    host = host or "127.0.0.1"
    if not x7perf._is_loopback(host) and not unsafe_listen:
        raise RemoteError("refusing to listen on %s: the relay is root-equivalent "
                          "on the console and anything that can reach this address "
                          "could use it; listen on 127.0.0.1, or give "
                          "--unsafe-listen if you know the network is private and "
                          "accept the risk" % host)
    token = token or secrets.token_hex(16)
    srv = socket.socket(socket.AF_INET6 if ":" in host else socket.AF_INET)
    if hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
    else:
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        srv.bind((host, int(port)))
    except OSError as e:
        srv.close()
        raise RemoteError("cannot listen on %s:%s: %s" % (host, port, e))
    srv.listen(4)
    srv.settimeout(0.3)
    if token_file:
        fd = os.open(token_file, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        with os.fdopen(fd, "w") as f:
            f.write(token + "\n")
        try:
            os.chmod(token_file, 0o600)
        except OSError:
            pass
    if verbose:
        sys.stderr.write("x7remote relay: %s -> %s:%s from %s; clients must send "
                         "the token%s\n" % (listen, device[0], device[1], pc_host,
                                            " (in %s)" % token_file if token_file else ""))
    session = threading.Lock()
    busy = threading.Lock()

    def serve(conn, peer):
        try:
            ok, why = x7perf._hello_ok(conn, token, x7perf.HELLO_TIMEOUT)
            if not ok:
                if verbose:
                    sys.stderr.write("x7remote relay: dropped %s: %s\n" % (peer, why))
                return
            if not session.acquire(False):
                if verbose:
                    sys.stderr.write("x7remote relay: dropped %s: a client is "
                                     "connected\n" % (peer,))
                return
            try:
                far = socket.socket()
                try:
                    if pc_host and pc_host != "any":
                        far.bind((pc_host, 0))
                    far.settimeout(5.0)
                    far.connect(device)
                except OSError as e:
                    if verbose:
                        sys.stderr.write("x7remote relay: %s: cannot reach %s:%s "
                                         "(is the gate on, the cable in?): %s\n" %
                                         (peer, device[0], device[1], e))
                    return
                conn.sendall(x7perf.BRIDGE_OK)	# the bridge's own word, first
                if verbose:
                    sys.stderr.write("x7remote relay: client %s\n" % (peer,))
                with busy:
                    _pump(conn, far, stop)
            finally:
                session.release()
        finally:
            try:
                conn.close()
            except OSError:
                pass

    try:
        while not (stop and stop.is_set()):
            try:
                conn, peer = srv.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            threading.Thread(target=serve, args=(conn, peer), daemon=True).start()
    finally:
        srv.close()


# --------------------------------------------------------------------- CLI


def add_remote_args(ap):
    """The TCP side's own options, after x7perf's connection args."""
    ap.add_argument("--tcp-port", type=int, default=REMOTE_PORT,
                    help="the remote daemon's TCP port (default %(default)s)")
    ap.add_argument("--relay", metavar="HOST:PORT",
                    help="reach the daemon through `x7remote.py relay` on the "
                    "Windows side (NAT WSL); the bridge's token rule applies")


def remote_from_args(args, con=None):
    return Remote(port=args.port, baud=args.baud, host=args.host,
                  tcp_port=args.tcp_port, relay=args.relay, pc_host=args.pc_host,
                  net=args.net, bridge_token=args.bridge_token,
                  bridge_token_file=args.bridge_token_file, con=con,
                  verbose=args.verbose)


def build_parser():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    x7perf.add_connection_args(ap)
    add_remote_args(ap)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("shot", help="one frame now (STREAM off is fine)")
    p.add_argument("--raw", action="store_true",
                   help="a scaled game's own frame, unstretched")
    p.add_argument("--out", metavar="FILE",
                   help="save it: a .ppm name writes PPM, anything else the raw "
                        "RGB565 pixels")
    p = sub.add_parser("press", help="down, sleep, up")
    p.add_argument("btn")
    p.add_argument("--ms", type=float, default=120)
    p = sub.add_parser("hold", help="press and keep down")
    p.add_argument("btn")
    p = sub.add_parser("release", help="let a held button up")
    p.add_argument("btn")
    p = sub.add_parser("wait", help="wait change [SECONDS] | wait stable MS [SECONDS]")
    p.add_argument("what", choices=("change", "stable"))
    p.add_argument("a", nargs="?", type=float, help="change: the timeout (s, 10); "
                   "stable: the quiet time (ms)")
    p.add_argument("b", nargs="?", type=float, help="stable: the timeout (s)")
    p.add_argument("--thr", type=int, default=1,
                   help="change: return above this many changed tiles")
    p = sub.add_parser("launch", help="x7-launch a ROM over the serial shell "
                       "(not counted toward the play allowance)")
    p.add_argument("system")
    p.add_argument("rom")
    p.add_argument("--timeout", type=float, default=60)
    p = sub.add_parser("log", help="the emulator's stderr tail")
    p.add_argument("--n", type=int, default=100)
    p = sub.add_parser("stream", help="turn the live stream on or off")
    p.add_argument("onoff", choices=("on", "off"))
    p.add_argument("--fps", type=int, default=10)
    p = sub.add_parser("state", help="gate, stream, client, battery, load")
    p = sub.add_parser("view", help="the viewer window (tools/remote/x7view.py); "
                       "everything after `view` is x7view's (--demo, --tk, --scale, "
                       "--map, --fps, --list-keys, ... and its own connection args)")
    p = sub.add_parser("relay", help="hold the USB network for NAT WSL (run on "
                       "Windows); with a serial port it also runs x7perf's bridge")
    p.add_argument("serial_port", nargs="?", help="also bridge this COM port")
    p.add_argument("--listen", default="127.0.0.1:7778",
                   help="the TCP relay's address, loopback only unless "
                        "--unsafe-listen (default %(default)s)")
    p.add_argument("--serial-listen", default="127.0.0.1:7777",
                   help="the serial bridge's address (default %(default)s)")
    p.add_argument("--unsafe-listen", action="store_true",
                   help="allow a listen address that is not loopback: the relay "
                        "is root-equivalent on the console; only on a network you "
                        "trust completely")
    p.add_argument("--token-file", default=x7perf.BRIDGE_TOKEN_FILE,
                   help="where the random token of this run is written, user-only "
                        "(default %(default)s)")
    p.add_argument("--print-token", action="store_true",
                   help="also print the token (it is not, by default)")
    return ap


def run_relay(args):
    """The relay verb: one token, the bridge (when a serial port is given)
    and the TCP relay, until Ctrl-C."""
    token = secrets.token_hex(16)
    if args.print_token:
        sys.stderr.write("x7remote relay: token %s\n" % token)
    stop = threading.Event()
    if args.serial_port:
        threading.Thread(
            target=x7perf.serve_bridge,
            args=(args.serial_port, args.baud, args.serial_listen),
            kwargs=dict(token=token, token_file=args.token_file,
                        unsafe_listen=args.unsafe_listen, stop=stop),
            daemon=True).start()
    try:
        serve_relay(args.listen, (args.host, args.tcp_port), args.pc_host,
                    token=token, token_file=args.token_file,
                    unsafe_listen=args.unsafe_listen, stop=stop)
    except KeyboardInterrupt:
        pass
    finally:
        stop.set()
    return 0


_VERBS = ("shot", "press", "hold", "release", "wait", "launch", "log",
          "stream", "state", "view", "relay")
_VALUE_OPTS = ("--port", "--baud", "--host", "--net", "--nc-port", "--pc-host",
               "--bridge-token", "--bridge-token-file", "--tcp-port", "--relay")


def _view_argv(argv):
    """The rest of the command line after a `view` verb (x7view parses its
    own flags), or None when this command line is not `view`."""
    for i, a in enumerate(argv):
        if a in _VERBS and (i == 0 or argv[i - 1] not in _VALUE_OPTS):
            return argv[i + 1:] if a == "view" else None
    return None


def _view(rest):
    sys.path.insert(0, _HERE)
    try:
        import x7view
    except ImportError as e:
        raise RemoteError("the viewer is not installed (%s): tools/remote/"
                          "x7view.py, `pip install pygame` for the full one" % e)
    return x7view.main(rest) or 0


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    rest = _view_argv(argv)
    args = None if rest is not None else build_parser().parse_args(argv)
    r = None
    try:
        if rest is not None:
            return _view(rest)
        if args.cmd == "relay":
            return run_relay(args)
        r = remote_from_args(args)
        if args.cmd == "shot":
            r.connect()
            f = r.shot(raw=args.raw)
            if args.out:
                data = f.to_ppm() if args.out.lower().endswith(".ppm") else f.pixels
                with open(args.out, "wb") as fh:
                    fh.write(data)
            print(json.dumps({"w": f.w, "h": f.h, "scale": f.scale,
                              "retries": f.retries, "bytes": len(f.pixels),
                              "out": args.out}))
        elif args.cmd == "press":
            r.connect()
            r.press(args.btn, args.ms)
        elif args.cmd == "hold":
            r.connect()
            r.hold(args.btn)
        elif args.cmd == "release":
            r.connect()
            r.release(args.btn)
        elif args.cmd == "wait":
            r.connect()
            if args.what == "change":
                took = r.wait_change(args.a if args.a is not None else 10.0,
                                     thr=args.thr)
                if took is None:
                    sys.stderr.write("x7remote: no change in time\n")
                    return 1
                print(json.dumps({"changed_after": round(took, 3)}))
            else:
                if args.a is None:
                    raise RemoteError("wait stable wants the quiet time in ms: "
                                      "wait stable 1500 30")
                ms = args.a
                timeout = args.b if args.b is not None else ms / 1000.0 + 10.0
                ok = r.wait_stable(ms, timeout)
                print(json.dumps({"stable": ok}))
                return 0 if ok else 1
        elif args.cmd == "launch":
            r.launch(args.system, args.rom, timeout=args.timeout)
            print(json.dumps({"launched": "/share/roms/%s/%s" % (args.system, args.rom)}))
        elif args.cmd == "log":
            sys.stdout.write(r.log_tail(args.n))
        elif args.cmd == "stream":
            r.connect()
            r.stream(args.onoff == "on", args.fps)
            print(json.dumps({"stream": args.onoff, "fps": args.fps}))
        elif args.cmd == "state":
            print(json.dumps(r.state(), indent=1, sort_keys=True))
    except (RemoteError, x7perf.X7PerfError) as e:
        sys.stderr.write("x7remote: %s\n" % e)
        return 3
    finally:
        # `hold` is the one verb that must not release: close() sends the
        # button up (and BYE). Nothing a one-shot process can do keeps the
        # session either - the daemon lets go of the pad when this socket
        # goes - so hold is for a caller that keeps the Remote alive.
        if r is not None and getattr(args, "cmd", None) != "hold":
            r.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
