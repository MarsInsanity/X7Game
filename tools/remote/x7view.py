#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""x7view - the console's screen in a PC window: the remote view's viewer
(docs/REMOTE-PLAN.md section 5, phase D).

The connection is tools/remote/x7remote.py's `Remote` (REMOTE-PLAN 6);
this file draws its frames and turns keys into INPUT ops, and owns no
protocol code of its own. What it calls on a Remote (a frame is an
object with the named attributes, or a dict with the named keys; a
method name in brackets is an accepted alias, integrated here alone):

    Remote(port=..., baud=..., host=..., relay=..., ...)
    r.connect()                lazy on the first use; explicit is fine
    r.shot() -> frame          one frame now: .w .h .pixels (RGB565
                               little-endian bytes) .scale
    r.stream(on=..., fps=...)  [set_stream]  STREAM on/off
    r.frames(idle_timeout=)    [stream_frame next_frame read_frame
                               poll_frame get_frame] -> frame | None |
                               event dict   the stream's frames; notices
                               ({"event":...}) ride r.sess.events
    r.press(btn, ms=) r.hold(btn) r.release(btn) r.release_all()
    r.state() -> dict          for the status line (best effort)
    r.close()

Run it:

    python x7view.py                 the window on the console
    python x7view.py --demo          a fake stream, no console needed
    python x7view.py --tk            the tkinter fallback even with pygame
    python x7remote.py view ...      as a verb of x7remote.py (main())

pygame (pip install pygame) gives a gamepad as well as the keyboard;
without it the tkinter fallback runs: keyboard only, same keys.

Tests: tests/remote/test_view.py - the key map, the tiles composing
into the frame buffer, the panic release, the demo stream, the feed
adapter, the reader loop's release-on-disconnect, and the tkinter
fallback importing (and building, with a display) without a console.
"""
import argparse
import base64
import collections
import inspect
import math
import os
import struct
import sys
import threading
import time

DEFAULT_W, DEFAULT_H = 640, 480
DEFAULT_FPS = 15
DEFAULT_HOST = "10.77.0.2"
PANIC_KEY = "f10"
RECONNECT_DELAY = 3.0

# The console's button names (REMOTE-PLAN 6).
BUTTONS = ("up down left right a b x y l1 l2 r1 r2 start select fn").split()

# The default keyboard map (REMOTE-PLAN 5): arrows, Z/X = B/A, A/S = Y/X,
# Q/W = L1/R1, 1/2 = L2/R2, Enter = START, Right-Shift = SELECT, F = FN.
# Key names are what the backends normalise to: "up", "right shift", "1".
DEFAULT_MAP = {
    "up": ("up",), "down": ("down",), "left": ("left",), "right": ("right",),
    "b": ("z",), "a": ("x",), "y": ("a",), "x": ("s",),
    "l1": ("q",), "r1": ("w",), "l2": ("1",), "r2": ("2",),
    "start": ("return",), "select": ("right shift",), "fn": ("f",),
}


# ----------------------------------------------------------------- keys


def parse_map(text):
    """--map "z=b,x=y": an override string -> {button: (key, ...)}."""
    overrides = {}
    for part in (text or "").split(","):
        if not part.strip():
            continue
        key, _, btn = part.partition("=")
        key, btn = key.strip().lower(), btn.strip().lower()
        if not key or btn not in BUTTONS:
            raise ValueError("--map: expected KEY=BUTTON with BUTTON one of "
                             "%s, got %r" % (",".join(BUTTONS), part))
        overrides[btn] = (key,)
    return overrides


class KeyMap:
    """Key name -> console button; --map overrides the defaults."""

    def __init__(self, overrides=None):
        m = {b: list(ks) for b, ks in DEFAULT_MAP.items()}
        for btn, ks in (overrides or {}).items():
            m[btn] = list(ks)
        self.by_key = {}
        for btn, ks in m.items():
            for key in ks:
                self.by_key[key] = btn

    def button(self, key):
        return self.by_key.get(key)


class InputSink:
    """Where the pressed buttons go: Remote's INPUT ops, or a test double."""

    def __init__(self, remote=None):
        self.remote = remote

    def down(self, btn):
        if self.remote is not None:
            self.remote.hold(btn)

    def up(self, btn):
        if self.remote is not None:
            self.remote.release(btn)

    def release_all(self):
        if self.remote is not None:
            self.remote.release_all()


# ------------------------------------------------------- RGB565 drawing

# RGB565 little-endian: low byte = (g6 low 3 << 5) | b5, high byte =
# (r5 << 3) | g6 top 3. Byte tables keep the per-frame conversion at
# C speed; only green needs both bytes, so it goes through one map().
_T_R = bytes((h >> 3) * 255 // 31 for h in range(256))
_T_B = bytes((l & 31) * 255 // 31 for l in range(256))
_T_GH = bytes((h & 7) << 3 for h in range(256))
_T_GL = bytes((l >> 5) & 7 for l in range(256))
_T_G = bytes(g * 255 // 63 for g in range(64))


def rgb565_to_rgb888(buf):
    """A RGB565 little-endian buffer -> an RGB888 buffer, same pixel count."""
    lo = bytes(buf[0::2])
    hi = bytes(buf[1::2])
    r = hi.translate(_T_R)
    b = lo.translate(_T_B)
    g = bytes(map(_T_G.__getitem__,
                  map(int.__or__,
                      map(_T_GH.__getitem__, hi),
                      map(_T_GL.__getitem__, lo))))
    out = bytearray(3 * len(r))
    out[0::3] = r
    out[1::3] = g
    out[2::3] = b
    return bytes(out)


def blit565(dst, w, x, y, tw, pixels):
    """Tile pixels (RGB565 LE, row-major tw wide) into a w-wide RGB565
    buffer at (x, y); clipped, no-op where it falls outside."""
    th = len(pixels) // (2 * tw) if tw else 0
    x = max(0, min(x, w - 1))
    tw = max(0, min(tw, w - x))
    for row in range(th):
        yy = y + row
        if yy < 0 or yy >= (len(dst) // 2) // w:
            continue
        off = (yy * w + x) * 2
        n = min(tw * 2, len(pixels) - row * tw * 2, len(dst) - off)
        if n <= 0:
            continue
        dst[off:off + n] = pixels[row * tw * 2:row * tw * 2 + n]


def rle_decode(rle, npix):
    """codec 1's RLE: u16 BE count, u16 BE value pairs -> npix pixels of
    RGB565 LE bytes; None when the run does not add up exactly."""
    need = 2 * npix
    out = bytearray()
    for i in range(0, len(rle) - 3, 4):
        n, v = struct.unpack_from(">HH", rle, i)
        if n:
            out += struct.pack("<H", v) * n
        if len(out) >= need:
            break
    return bytes(out) if len(out) == need else None


# ---------------------------------------------------------------- core


class Frame(collections.namedtuple("Frame", "w h pixels frame_id scale")):
    """One composed screen: RGB565 little-endian pixels, row-major."""


def _as_frame(obj):
    """Remote's frame (attrs or dict) -> Frame, or None when unusable."""
    if obj is None:
        return None
    if isinstance(obj, dict):
        get = lambda k, d=None: obj.get(k, d)
    else:
        get = lambda k, d=None: getattr(obj, k, d)
    try:
        w, h = int(get("w")), int(get("h"))
        pixels = bytes(get("pixels") or b"")
    except (TypeError, ValueError):
        return None
    if w <= 0 or h <= 0:
        return None
    fid = get("frame_id")
    if fid is None:
        fid = get("id")
    return Frame(w, h, pixels, fid, get("scale"))


class ViewerCore:
    """The frame buffer and the held buttons; the backends draw it and
    feed it events. All state sits behind one lock (the reader thread
    composes, the main thread blits)."""

    def __init__(self, w=DEFAULT_W, h=DEFAULT_H, sink=None, keys=None):
        self.w, self.h = w, h
        self.buf = bytearray(w * h * 2)      # RGB565, the truth
        self.rgb = bytearray(w * h * 3)      # RGB888 mirror, what is blitted
        self.frame_id = None
        self.scale = None
        self.sink = sink or InputSink()
        self.keys = keys or KeyMap()
        self.held = {}                       # key name -> button (keyboard)
        self.joy = set()                     # buttons the gamepad holds
        self.conn = "starting"               # connected reconnecting demo paused offline
        self.note = ""                       # e.g. a paused-under-bench banner
        self.game = ""                       # the last launch's game, from state()
        self.lock = threading.RLock()
        self._times = collections.deque()    # frame arrival times
        self._last = None                    # the newest arrival

    # -- frames ---------------------------------------------------------

    def _resize(self, w, h):
        self.w, self.h = w, h
        self.buf = bytearray(w * h * 2)
        self.rgb = bytearray(w * h * 3)

    def set_frame(self, frame):
        """A whole frame (SHOT's shape, the demo's): replace everything."""
        f = _as_frame(frame)
        if f is None:
            return False
        with self.lock:
            if f.w != self.w or f.h != self.h:
                self._resize(f.w, f.h)
            need = self.w * self.h * 2
            px = f.pixels[:need]
            px += bytes(need - len(px))
            self.buf[:] = px
            self.rgb[:] = rgb565_to_rgb888(self.buf)
            self.frame_id = f.frame_id
            self.scale = f.scale
            self._arrived()
        return True

    def apply_block(self, payload):
        """One `F` frame block (REMOTE-PLAN 2): the 16-byte header (u32
        frame id, u16 w, u16 h, u8 codec, u8 ntiles, u32 payload bytes,
        2 reserved), then tiles of u16 x, y, w, h, rlelen + RLE bytes.
        The tiles compose over our copy of the frame. Returns whether
        anything was applied; bad data is skipped, not raised (the
        connection owns framing errors, not the window)."""
        if len(payload) < 16:
            return False
        fid, w, h, codec, ntiles, nbytes = struct.unpack_from(">IHHBBI",
                                                              payload, 0)
        # The plan says a 16-byte header; accept 14 too (no reserved pair)
        # by checking which fits the declared tile-byte count.
        if len(payload) - 16 == nbytes:
            pos = 16
        elif len(payload) - 14 == nbytes:
            pos = 14
        else:
            return False
        with self.lock:
            if codec == 0:                    # a raw full frame
                return self.set_frame(Frame(w, h, bytes(payload[pos:]),
                                            fid, self.scale))
            if codec != 1 or w <= 0 or h <= 0:
                return False
            if w != self.w or h != self.h:
                self._resize(w, h)            # a scaled game's frame arrived
            applied = 0
            for _ in range(ntiles):
                if pos + 10 > len(payload):
                    break
                x, y, tw, th, rlelen = struct.unpack_from(">HHHHH",
                                                          payload, pos)
                pos += 10
                rle = payload[pos:pos + rlelen]
                pos += rlelen
                if len(rle) < rlelen:
                    break
                px = rle_decode(rle, tw * th)
                if px is None or not tw or not th:
                    continue
                blit565(self.buf, self.w, x, y, tw, px)
                for row in range(th):
                    yy = y + row
                    if yy < 0 or yy >= self.h:
                        continue
                    xx = max(0, min(x, self.w - 1))
                    t = max(0, min(tw, self.w - xx))
                    off5 = (yy * self.w + xx) * 2
                    off3 = (yy * self.w + xx) * 3
                    n = min(t * 3, len(self.rgb) - off3)
                    if n > 0:
                        self.rgb[off3:off3 + n] = \
                            rgb565_to_rgb888(
                                self.buf[off5:off5 + t * 2])[:n]
                applied += 1
            if applied:
                self.frame_id = fid
                self._arrived()
            return bool(applied)

    def _arrived(self):
        now = time.monotonic()
        self._times.append(now)
        self._last = now

    def set_event(self, obj):
        """A control message that arrived mid-stream: the daemon's
        {"event":"paused"} under a benchmark, {"event":"resumed"} after."""
        ev = obj.get("event") if isinstance(obj, dict) else None
        if ev == "paused":
            self.conn, self.note = "paused", "paused: a benchmark holds the lock"
        elif ev in ("resumed", "unpaused", "stream"):
            self.conn, self.note = "connected", ""

    def set_conn(self, name, note=None):
        self.conn = name
        if note is not None:
            self.note = note

    # -- status ---------------------------------------------------------

    def fps(self):
        now = time.monotonic()
        with self.lock:
            while self._times and now - self._times[0] > 1.0:
                self._times.popleft()
            return float(len(self._times))

    def age_ms(self):
        with self.lock:
            return None if self._last is None \
                else int(1000 * (time.monotonic() - self._last))

    def status(self):
        fps = self.fps()
        age = self.age_ms()
        text = "fps %4.1f | age %s | %s" % (
            fps, "-" if age is None else "%d ms" % age, self.conn)
        if self.note:
            text += " (%s)" % self.note
        if self.game:
            text += " | " + self.game
        return text

    def snapshot(self):
        """(rgb888 bytes, w, h) for a blit; a copy, so the reader thread
        can keep composing while the main thread draws."""
        with self.lock:
            return bytes(self.rgb), self.w, self.h

    # -- input ----------------------------------------------------------

    def key_down(self, key):
        """A keyboard press; F10 is the panic key. Returns the button."""
        if key == PANIC_KEY:
            self.panic()
            return None
        btn = self.keys.button(key)
        if btn is None or key in self.held:
            return btn                    # repeat: already down
        self.held[key] = btn
        self.sink.down(btn)
        return btn

    def key_up(self, key):
        btn = self.held.pop(key, None)
        if btn is not None:
            self.sink.up(btn)

    def joy_down(self, btn):
        if btn and btn not in self.joy:
            self.joy.add(btn)
            self.sink.down(btn)

    def joy_up(self, btn):
        if btn in self.joy:
            self.joy.discard(btn)
            self.sink.up(btn)

    def panic(self):
        """F10, or a lost connection: everything goes up at once
        (REMOTE-PLAN 4, fail closed), before anything else happens."""
        self.held.clear()
        self.joy.clear()
        self.sink.release_all()


# ------------------------------------------------------------- feeds


def _demo_background(w, h):
    """The demo's still desktop: dark vertical gradient bands."""
    buf = bytearray(w * h * 2)
    for y in range(h):
        v = 31 * y // max(1, h - 1)
        px = (v << 11) | ((v // 2) << 5) | v
        buf[y * w * 2:(y + 1) * w * 2] = struct.pack("<H", px) * w
    return bytes(buf)


def _fill_rect(buf, w, h, x, y, tw, th, px565):
    x = max(0, min(x, w - tw))
    y = max(0, min(y, h - th))
    row = struct.pack("<H", px565) * tw
    for r in range(th):
        off = ((y + r) * w + x) * 2
        buf[off:off + tw * 2] = row


class DemoFeed:
    """--demo: a fake stream so the window can be tried and tested
    without a console or Remote: a bouncing block, a cycling colour and
    a progress bar, at the asked fps."""

    conn_name = "demo"

    def __init__(self, fps=DEFAULT_FPS, w=DEFAULT_W, h=DEFAULT_H):
        self.interval = 1.0 / max(1, fps)
        self.w, self.h = w, h
        self.bg = _demo_background(w, h)
        self.buf = bytearray(self.bg)
        self.t0 = time.monotonic()
        self.frame_id = 0

    def start(self):
        return self.step()

    def poll(self, timeout):
        end = time.monotonic() + min(timeout, self.interval)
        step = self.step()
        rest = end - time.monotonic()
        if rest > 0:
            time.sleep(rest)
        return step

    def close(self):
        pass

    def step(self):
        self.buf[:] = self.bg
        t = time.monotonic() - self.t0
        colour = 0xF800 | (((int(t * 8) * 7) % 63) << 5)   # red + cycling green
        x = int((self.w - 96) * (0.5 + 0.4 * math.sin(t * 1.3)))
        y = int((self.h - 64) * (0.5 + 0.4 * math.sin(t * 0.9 + 1.0)))
        _fill_rect(self.buf, self.w, self.h, x, y, 96, 64, colour)
        n = (self.frame_id + 1) % 100
        _fill_rect(self.buf, self.w, self.h, self.w // 4, self.h - 24,
                   self.w // 2 * (n + 1) // 100, 8, 0x07E0)   # green bar
        self.frame_id += 1
        return Frame(self.w, self.h, bytes(self.buf), self.frame_id, 1)


def _pick(obj, names):
    for name in names:
        fn = getattr(obj, name, None)
        if callable(fn):
            return fn
    return None


_STREAM_SETTERS = ("stream", "set_stream")
_STREAM_GETTERS = ("frames", "stream_frame", "next_frame", "read_frame",
                   "poll_frame", "get_frame")


class _RemoteFeed:
    """The live feed: Remote's stream on/off and its incoming frames.
    x7remote.py's `frames()` is a generator, so it is driven with next()
    (a drained generator yields None from then on); a poll-shaped method
    (an alias) is called with the timeout instead. The daemon's notices
    ({"event":"paused"} under a benchmark, say) ride sess.events; they
    come out of poll() as dicts, one per tick, for the status line."""

    conn_name = "connected"

    def __init__(self, remote, fps=DEFAULT_FPS):
        self.remote = remote
        self.fps = fps
        self.gen = None
        self.set = _pick(remote, _STREAM_SETTERS)
        get = _pick(remote, _STREAM_GETTERS)
        if get is None:
            raise RuntimeError("Remote has none of the stream-frame methods "
                               "(%s): integrate x7remote.py here"
                               % ", ".join(_STREAM_GETTERS))
        if inspect.isgeneratorfunction(get):
            self.gen_factory, self.get = get, None
        else:
            self.gen_factory, self.get = None, get

    def start(self):
        connect = getattr(self.remote, "connect", None)
        if callable(connect):
            try:
                connect()
            except Exception:
                pass                          # the first poll tries again
        seed = None
        shot = getattr(self.remote, "shot", None)
        if callable(shot):
            try:
                seed = shot()                 # something on screen at once
            except Exception:
                seed = None
        if self.set is not None:
            try:
                self.set(on=True, fps=self.fps)
            except TypeError:
                self.set(True, self.fps)
        if self.gen_factory is not None:
            try:
                self.gen = self.gen_factory(idle_timeout=1.0)
            except TypeError:
                self.gen = self.gen_factory()
        return seed

    def poll(self, timeout):
        out = self._drain_events()
        if out:
            return out[0]                     # the rest on later ticks
        if self.gen is not None:
            try:
                return next(self.gen)
            except StopIteration:
                return None
        try:
            return self.get(timeout=timeout)
        except TypeError:
            return self.get(timeout)

    def _drain_events(self):
        sess = getattr(self.remote, "sess", None)
        out = []
        while sess is not None and getattr(sess, "events", None):
            out.append(sess.events.pop(0))
        return out

    def close(self):
        if self.set is not None:
            try:
                self.set(on=False)
            except TypeError:
                try:
                    self.set(False)
                except Exception:
                    pass
            except Exception:
                pass
        close = getattr(self.remote, "close", None)
        if callable(close):
            try:
                close()
            except Exception:
                pass

    def state(self):
        try:
            return self.remote.state() or {}
        except Exception:
            return {}


def _close_quietly(feed):
    if feed is None:
        return
    try:
        feed.close()
    except Exception:
        pass


def _reader_loop(core, make_feed, stop, delay=None):
    """The background thread: frames in, events in; a lost connection
    releases every button FIRST (fail closed, REMOTE-PLAN 4), then
    reconnects every `delay` seconds until the window closes."""
    delay = RECONNECT_DELAY if delay is None else delay
    while not stop.is_set():
        feed = None
        try:
            feed = make_feed()
            seed = feed.start()
            core.set_conn(getattr(feed, "conn_name", "connected"))
            if seed is not None:
                core.set_frame(seed)
            if callable(getattr(feed, "state", None)):
                st = feed.state()
                core.game = str(st.get("game") or "")
            while not stop.is_set():
                fr = feed.poll(0.5)
                if fr is None:
                    continue
                if isinstance(fr, dict):
                    core.set_event(fr)
                else:
                    core.set_frame(fr)
        except Exception as exc:
            core.panic()
            core.set_conn("reconnecting",
                          note=str(exc).strip() or type(exc).__name__)
            _close_quietly(feed)
            stop.wait(delay)
        finally:
            _close_quietly(feed)


# ------------------------------------------------------- Remote loading


def _load_remote_class():
    here = os.path.dirname(os.path.abspath(__file__))
    if here not in sys.path:
        sys.path.insert(0, here)
    import x7remote                                   # noqa: PLC0415
    return x7remote.Remote


def make_remote(args):
    """A Remote from the connection options; only the keyword names it
    accepts are passed, so a small signature change integrates alone."""
    Remote = _load_remote_class()
    want = dict(port=getattr(args, "port", None),
                baud=getattr(args, "baud", 115200),
                host=getattr(args, "host", DEFAULT_HOST),
                tcp_port=getattr(args, "tcp_port", 5001),
                relay=getattr(args, "relay", None),
                pc_host=getattr(args, "pc_host", "10.77.0.1"),
                net=getattr(args, "net", "auto"),
                nc_port=getattr(args, "nc_port", 5000),
                bridge_token=getattr(args, "bridge_token", None),
                bridge_token_file=getattr(args, "bridge_token_file", None),
                verbose=getattr(args, "verbose", False))
    try:
        params = inspect.signature(Remote.__init__).parameters
    except (TypeError, ValueError):
        params = {}
    if not any(p.kind is p.VAR_KEYWORD for p in params.values()):
        want = {k: v for k, v in want.items() if k in params}
    return Remote(**want)


# ------------------------------------------------------------- backends

_TK_KEYS = {"Up": "up", "Down": "down", "Left": "left", "Right": "right",
            "Return": "return", "KP_Enter": "return",
            "Shift_R": "right shift", "Shift_L": "left shift",
            "F10": PANIC_KEY}

# pygame's joystick layout (Xbox-ish; the common one on PC):
_JOY_BUTTONS = {0: "a", 1: "b", 2: "x", 3: "y", 4: "l1", 5: "r1",
                6: "select", 7: "start", 8: "select", 9: "start",
                10: "l2", 11: "r2"}


def ppm_bytes(w, h, rgb):
    """A P6 PPM of the frame, what tkinter's PhotoImage takes."""
    return b"P6\n%d %d\n255\n" % (w, h) + bytes(rgb)


class TkUi:
    """The tkinter fallback's widgets (stdlib, keyboard only)."""

    def __init__(self, root, core, scale=1):
        import tkinter as tk                        # noqa: PLC0415
        self.tk = tk
        self.root, self.core, self.scale = root, core, scale
        w, h = core.w * scale, core.h * scale
        root.title("X7 remote view")
        self.canvas = tk.Canvas(root, width=w, height=h, bg="#000000",
                                highlightthickness=0)
        self.canvas.pack(fill="both", expand=True)
        self._photo = None
        self._image = None
        self._bar = self.canvas.create_rectangle(0, h - 18, w, h,
                                                 fill="#000000", outline="")
        self._text = self.canvas.create_text(6, h - 9, anchor="w",
                                             fill="#00ff00",
                                             text=core.status(),
                                             font=("TkFixedFont", 9))
        root.bind("<KeyPress>", lambda ev: self.key(ev, True))
        root.bind("<KeyRelease>", lambda ev: self.key(ev, False))
        root.protocol("WM_DELETE_WINDOW", root.destroy)

    def key(self, ev, down):
        name = _TK_KEYS.get(ev.keysym, ev.keysym.lower())
        (self.core.key_down if down else self.core.key_up)(name)

    def tick(self, once=False):
        try:
            self._draw()
        except Exception:
            return                                  # the window went away
        if not once:
            self.root.after(66, self.tick)

    def _draw(self):
        rgb, w, h = self.core.snapshot()
        ppm = ppm_bytes(w, h, rgb)
        try:
            photo = self.tk.PhotoImage(data=ppm, master=self.root)
        except self.tk.TclError:
            # some Tk builds want base64 (they say so with a TclError)
            photo = self.tk.PhotoImage(data=base64.b64encode(ppm),
                                       format="ppm", master=self.root)
        if self.scale > 1:
            photo = photo.zoom(self.scale, self.scale)
        if self._image is None:
            self._image = self.canvas.create_image((0, 0), anchor="nw",
                                                   image=photo)
        else:
            self.canvas.itemconfig(self._image, image=photo)
        self._photo = photo                         # Tk needs a reference
        self.canvas.itemconfig(self._text, text=self.core.status())
        self.canvas.tag_raise(self._bar)
        self.canvas.tag_raise(self._text)


def run_tkinter(core, args, make_feed):
    """The stdlib window: keyboard only, PhotoImage frames."""
    import tkinter as tk                            # noqa: PLC0415
    scale = _scale_of(args, core)
    root = tk.Tk()
    root.report_callback_exception = lambda *a: None
    ui = TkUi(root, core, scale)
    stop = threading.Event()
    reader = threading.Thread(target=_reader_loop, args=(core, make_feed, stop),
                              daemon=True)
    reader.start()
    ui.tick()
    try:
        root.mainloop()
    finally:
        stop.set()
        reader.join(3)
        core.panic()                                # fail closed on exit
        try:
            root.destroy()
        except Exception:
            pass
    return 0


def _pg_keymap():
    import pygame                                   # noqa: PLC0415
    return {pygame.K_UP: "up", pygame.K_DOWN: "down",
            pygame.K_LEFT: "left", pygame.K_RIGHT: "right",
            pygame.K_z: "z", pygame.K_x: "x", pygame.K_a: "a",
            pygame.K_s: "s", pygame.K_q: "q", pygame.K_w: "w",
            pygame.K_1: "1", pygame.K_2: "2",
            pygame.K_RETURN: "return", pygame.K_KP_ENTER: "return",
            pygame.K_RSHIFT: "right shift", pygame.K_LSHIFT: "left shift",
            pygame.K_f: "f", pygame.K_F10: PANIC_KEY}


def _scale_of(args, core, desktop=None):
    """--scale 1..4, or fit: the biggest integer scale that fits."""
    want = getattr(args, "scale", "fit")
    if want == "fit":
        if not desktop:
            try:
                import tkinter as tk               # noqa: PLC0415
                r = tk.Tk()
                desktop = [(r.winfo_screenwidth(), r.winfo_screenheight())]
                r.destroy()
            except Exception:
                return 1
        dw = min(dw_ for dw_, _ in desktop)
        dh = min(dh_ for _, dh_ in desktop)
        return max(1, min(4, dw // core.w, dh // core.h))
    try:
        return max(1, min(4, int(want)))
    except (TypeError, ValueError):
        return 1


def run_pygame(core, args, make_feed):
    """The pygame window: keyboard, and a PC gamepad when one is there."""
    import pygame                                   # noqa: PLC0415
    pygame.init()
    pygame.joystick.init()
    scale = _scale_of(args, core,
                      desktop=(pygame.display.get_desktop_sizes()
                               if hasattr(pygame.display,
                                          "get_desktop_sizes") else None))
    screen = pygame.display.set_mode((core.w * scale, core.h * scale))
    pygame.display.set_caption("X7 remote view")
    font = pygame.font.Font(None, 20)
    keymap = _pg_keymap()
    stop = threading.Event()
    reader = threading.Thread(target=_reader_loop, args=(core, make_feed, stop),
                              daemon=True)
    reader.start()
    triggers = {}
    clock = pygame.time.Clock()
    try:
        while True:
            for ev in pygame.event.get():
                if ev.type == pygame.QUIT:
                    return 0
                if ev.type == pygame.KEYDOWN:
                    core.key_down(keymap.get(ev.key,
                                             pygame.key.name(ev.key).lower()))
                elif ev.type == pygame.KEYUP:
                    core.key_up(keymap.get(ev.key,
                                           pygame.key.name(ev.key).lower()))
                elif ev.type == pygame.JOYHATMOTION:
                    for name, bit in (("up", 1), ("down", 4),
                                      ("left", 8), ("right", 2)):
                        (core.joy_down if ev.value & bit
                         else core.joy_up)(name)
                elif ev.type == pygame.JOYBUTTONDOWN:
                    core.joy_down(_JOY_BUTTONS.get(ev.button))
                elif ev.type == pygame.JOYBUTTONUP:
                    core.joy_up(_JOY_BUTTONS.get(ev.button))
                elif ev.type == pygame.JOYAXISMOTION and ev.axis in (4, 5):
                    btn = "l2" if ev.axis == 4 else "r2"
                    on = ev.value > 0.5
                    if triggers.get(btn) != on:
                        triggers[btn] = on
                        (core.joy_down if on else core.joy_up)(btn)
            _blit_pygame(screen, core, font)
            pygame.display.flip()
            clock.tick(30)
    finally:
        stop.set()
        reader.join(3)
        core.panic()                                # fail closed on exit
        pygame.joystick.quit()
        pygame.quit()


def _blit_pygame(screen, core, font):
    import pygame                                   # noqa: PLC0415
    rgb, w, h = core.snapshot()
    surf = pygame.image.frombuffer(rgb, (w, h), "RGB")
    if (w, h) != screen.get_size():
        surf = pygame.transform.scale(surf, screen.get_size())
    screen.blit(surf, (0, 0))
    bar = pygame.Rect(0, screen.get_height() - 18, screen.get_width(), 18)
    pygame.draw.rect(screen, (0, 0, 0), bar)
    screen.blit(font.render(core.status(), True, (0, 255, 0)), (4, bar.y + 2))


# ----------------------------------------------------------------- CLI


def _have_pygame():
    try:
        import pygame                               # noqa: F401, PLC0415
        return True
    except ImportError:
        return False


def _pick_backend(args):
    if not getattr(args, "tk", False) and _have_pygame():
        return run_pygame
    if not getattr(args, "tk", False):
        sys.stderr.write("pygame is not installed: the tkinter fallback "
                         "(keyboard only; pip install pygame for a gamepad)\n")
    return run_tkinter


def build_parser():
    ap = argparse.ArgumentParser(
        description="The console's screen in a PC window (docs/REMOTE.md). "
                    "Also runs as `x7remote.py view`.")
    ap.add_argument("--demo", action="store_true",
                    help="a fake stream instead of the console")
    ap.add_argument("--fps", type=int, default=DEFAULT_FPS,
                    help="the stream fps to ask for (default %(default)s)")
    ap.add_argument("--scale", default="fit", metavar="1..4|fit",
                    help="window scale (default: fit)")
    ap.add_argument("--tk", action="store_true",
                    help="the tkinter fallback even if pygame is there")
    ap.add_argument("--map", default="", metavar="KEY=BTN,...",
                    help="keyboard overrides, e.g. 'z=b,x=y'")
    ap.add_argument("--list-keys", action="store_true",
                    help="print the keyboard map and exit")
    # the connection options, x7perf's add_connection_args' shape
    ap.add_argument("--port", default=os.environ.get("X7PERF_PORT"),
                    help="serial port (COMx, /dev/ttyACM0, socket://h:p)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--host", default=os.environ.get("X7PERF_HOST",
                                                     DEFAULT_HOST),
                    help="the console's USB network address (default "
                         "%(default)s)")
    ap.add_argument("--tcp-port", type=int, default=5001,
                    help="the remote daemon's TCP port (default %(default)s)")
    ap.add_argument("--relay", default=None,
                    help="127.0.0.1:p of `x7remote.py relay` (WSL over NAT)")
    ap.add_argument("--pc-host", default=os.environ.get("X7PERF_PC_HOST",
                                                        "10.77.0.1"))
    ap.add_argument("--net", default="auto")
    ap.add_argument("--nc-port", type=int, default=5000)
    ap.add_argument("--bridge-token",
                    default=os.environ.get("X7PERF_BRIDGE_TOKEN"))
    ap.add_argument("--bridge-token-file",
                    default=os.environ.get("X7PERF_BRIDGE_TOKEN_FILE"))
    ap.add_argument("-v", "--verbose", action="store_true")
    return ap


def run_view(args, core=None):
    keys = KeyMap(parse_map(getattr(args, "map", "")))
    core = core or ViewerCore(keys=keys)
    if getattr(args, "demo", False):
        make_feed = lambda: DemoFeed(args.fps)
    else:
        make_feed = lambda: _RemoteFeed(make_remote(args), args.fps)
    return _pick_backend(args)(core, args, make_feed)


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if argv and argv[0] == "view":        # `x7remote.py view ...` hands the
        argv = argv[1:]                   # whole argv over; drop the verb
    args = build_parser().parse_args(argv)
    if args.list_keys:
        for btn in BUTTONS:
            print("%-7s %s" % (btn, " ".join(DEFAULT_MAP[btn])))
        print("%-7s F10 releases everything (the panic key)" % "panic")
        return 0
    try:
        parse_map(args.map)
    except ValueError as exc:
        sys.stderr.write("%s\n" % exc)
        return 2
    return run_view(args)


if __name__ == "__main__":
    sys.exit(main())
