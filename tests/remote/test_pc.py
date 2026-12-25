# SPDX-License-Identifier: GPL-3.0-or-later
"""The PC side of the remote protocol (tools/remote/x7remote.py), against a
fake daemon: a small Python server speaking X7R/1 (the banner, the 4-byte
framing, the JSON commands and the RLE frame blocks of REMOTE-PLAN.md 2).

No hardware, no root: the daemon is a thread in this test; the serial side
is a stub Console. What is checked: the banner and the version refusal, the
gate-off error's wording, SHOT (both header layouts, both RLE byte orders,
a stream block that beats the reply), the input verbs (and that a key's
reply survives the stream's reader), wait_change/wait_stable against the
daemon's dirty count, without it, and under x7-bench's pause, the
fail-closed release on a lost connection, the one-retry resync after a
damaged message, LAUNCH over TCP, the idle stream's ping, the serial
verbs against the stub, the relay's hello/token framing (including
BRIDGE_OK and the banner in one packet), and the tile composer and RLE
round trip."""
import json
import os
import socket
import struct
import sys
import tempfile
import threading
import time
import unittest
import unittest.mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "remote"))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "perf"))

import x7remote  # noqa: E402

TOKEN = "0123456789abcdef0123456789abcdef"

# a deterministic 64x32 frame: pixel i is (i * 7) % 65536
FW, FH = 64, 32


def pixel(w=FW, h=FH, salt=0):
    return [(i * 7 + salt) % 65536 for i in range(w * h)]


def rle_encode(pix, endian="<"):
    runs = bytearray()
    i = 0
    while i < len(pix):
        c = pix[i]
        n = 1
        while i + n < len(pix) and pix[i + n] == c:
            n += 1
        runs += struct.pack(endian + "HH", n, c)
        i += n
    return bytes(runs)


def frame_block(fid, w, h, tiles, layout=14, codec=1, endian="<"):
    """tiles: [(x, y, tw, th, pixels)] -> the payload of an F message."""
    body = b""
    for x, y, tw, th, pix in tiles:
        runs = rle_encode(pix, endian)
        body += struct.pack(">HHHHH", x, y, tw, th, len(runs)) + runs
    hdr = struct.pack(">IHHBBI", fid, w, h, codec, len(tiles), len(body))
    if layout == 16:
        hdr += b"\x00\x00"
    return b"F" + hdr + body


def framed(payload):
    return struct.pack(">I", len(payload)) + payload


def recv_exact(sock, n):
    buf = b""
    while len(buf) < n:
        b = sock.recv(n - len(buf))
        if not b:
            raise ConnectionError("closed after %d of %d bytes" % (len(buf), n))
        buf += b
    return buf


def recv_msg(sock):
    return recv_exact(sock, struct.unpack(">I", recv_exact(sock, 4))[0])


def send_json(sock, obj):
    sock.sendall(framed(b"J" + json.dumps(obj).encode()))


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class FakeDaemon(threading.Thread):
    """One X7R/1 server on 127.0.0.1: a banner, the framing, canned replies,
    a record of what arrived. `refuse_second` closes a second client before
    its banner (the daemon's one-client rule)."""

    def __init__(self, banner=b"X7R/1", refuse_second=True, layout=14,
                 endian="<", with_dirty=True, frame_per_shot=False,
                 frame_before_reply=False, drop_on_launch=False):
        threading.Thread.__init__(self, daemon=True)
        self.banner = banner
        self.refuse_second = refuse_second
        self.layout = layout
        self.endian = endian
        self.with_dirty = with_dirty
        self.frame_per_shot = frame_per_shot	# every SHOT gets new pixels
        self.frame_before_reply = frame_before_reply	# a stream block first
        self.drop_on_launch = drop_on_launch	# the cable goes on LAUNCH
        self.launch_refuses = False
        self.serv = socket.socket()
        self.serv.bind(("127.0.0.1", 0))
        self.serv.listen(4)
        self.serv.settimeout(0.2)
        self.port = self.serv.getsockname()[1]
        self.reqs = []				# every command object, in order
        self.ops = []				# (op, btn) of every INPUT
        self.frames_sent = 0
        self.dirty = 0
        self.scale = "none"
        self.retries = 2
        self.garbage_once = False
        self._notice = None			# an event to send before the reply
        self.clients = 0				# accepted, all time
        self.active = 0				# connected right now
        self._conn = None
        self._stop = threading.Event()

    def run(self):
        while not self._stop.is_set():
            try:
                conn, _ = self.serv.accept()
            except socket.timeout:
                continue
            except OSError:
                return
            if self.refuse_second and self.active >= 1:
                # the previous client's close may still be in flight: the
                # real daemon sees its EOF and the new SYN in one poll pass
                # and accepts; this thread needs a moment to notice
                end = time.monotonic() + 0.2
                while self.active >= 1 and time.monotonic() < end:
                    time.sleep(0.005)
            if self.refuse_second and self.active >= 1:
                conn.close()			# closed before any banner
                continue
            self.clients += 1
            threading.Thread(target=self._handle, args=(conn,), daemon=True).start()

    def _handle(self, conn):
        self.active += 1
        try:
            self._serve(conn)
        except (ConnectionError, OSError):
            pass
        finally:
            self.active -= 1
            try:
                conn.close()
            except OSError:
                pass
            if self._conn is conn:
                self._conn = None

    def _serve(self, conn):
        self._conn = conn
        conn.sendall(self.banner + b"\n")
        while not self._stop.is_set():
            payload = recv_msg(conn)
            tag, body = payload[0], payload[1:]
            if tag != ord("J"):
                raise ConnectionError("not a command")
            obj = json.loads(body.decode())
            self.reqs.append(obj)
            self._answer(conn, obj)

    def _answer(self, conn, obj):
        mid, cmd = obj["id"], obj.get("cmd")
        if self._notice:
            ev, self._notice = self._notice, None
            send_json(conn, {"event": ev})	# the daemon's pause notice
        if cmd == "SHOT":
            fid = 1 + len([r for r in self.reqs if r["cmd"] == "SHOT"])
            salt = fid * 11 if self.frame_per_shot else 0
            if self.frame_before_reply:
                # a stream block lands between the command and its reply
                conn.sendall(framed(frame_block(900 + fid, FW, FH,
                                                [(0, 0, FW, FH, pixel(salt=99))],
                                                self.layout, endian=self.endian)))
            send_json(conn, {"id": mid, "ok": True, "frame": fid, "w": FW, "h": FH,
                             "scale": self.scale, "retries": self.retries})
            conn.sendall(framed(frame_block(fid, FW, FH,
                                            [(0, 0, FW, FH, pixel(salt=salt))],
                                            self.layout, endian=self.endian)))
        elif cmd == "LAUNCH":
            if self.drop_on_launch:
                conn.shutdown(socket.SHUT_RDWR)	# the cable left mid-launch
                return
            if self.launch_refuses:
                send_json(conn, {"id": mid, "error": "launch failed"})
            else:
                send_json(conn, {"id": mid, "launched": 1})
        elif cmd == "INPUT":
            self.ops.append((obj["op"], obj["btn"]))
            send_json(conn, {"id": mid, "ok": True})
        elif cmd == "FRAME_STATS":
            rep = {"id": mid, "cps": 0, "retries": self.retries, "fps": 0,
                   "bytes": 0}
            if self.with_dirty:
                rep["dirty"] = self.dirty
            send_json(conn, rep)
        elif cmd == "STREAM":
            send_json(conn, {"id": mid, "ok": True, "on": obj.get("on")})
            if obj.get("on"):
                self.frames_sent += 1
                conn.sendall(framed(frame_block(self.frames_sent, FW, FH,
                                                [(0, 0, FW, FH, pixel())],
                                                self.layout, endian=self.endian)))
        elif cmd == "LOG":
            send_json(conn, {"id": mid, "ok": True,
                             "log": "emu line 1\nemu line 2\nemu line 3"})
        elif cmd == "STATE":
            send_json(conn, {"id": mid, "gate": "on", "child": "", "client": "pc",
                             "stream": False, "fps": 10, "last_launch": "sport.gba"})
        elif cmd in ("HELLO", "BYE"):
            send_json(conn, {"id": mid, "ok": True})
        else:
            send_json(conn, {"id": mid, "error": "unknown", "v": 1})
        if self.garbage_once:
            self.garbage_once = False
            conn.sendall(framed(b"Zjunk"))		# a bad tag, mid-conversation

    def notice(self, ev):
        """Send {"event": ev} ahead of the next reply (the daemon's pause)."""
        self._notice = ev

    def send_frame(self):
        """One stream block, out of the blue (a still screen sends none by
        itself; the daemon's tick would)."""
        self.frames_sent += 1
        self._conn.sendall(framed(frame_block(self.frames_sent, FW, FH,
                                              [(0, 0, FW, FH,
                                                pixel(salt=self.frames_sent))],
                                              self.layout, endian=self.endian)))

    def kick(self):
        """Drop the client (the gate went off, the daemon died)."""
        conn, self._conn = self._conn, None
        if conn is not None:
            try:
                conn.shutdown(socket.SHUT_RDWR)	# the handler thread cleans up
            except OSError:
                pass

    def stop(self):
        self._stop.set()
        self.serv.close()


class StubConsole:
    """The serial side, stubbed: records the shell lines and answers."""
    REFUSE = object()

    def __init__(self):
        self.lines = []

    def run(self, cmd, timeout=30, check=False):
        self.lines.append(cmd)
        if cmd.startswith("tail -n "):
            ok, out = True, "err: loading state\nerr: rom ok"
        else:
            ok, out = True, ""
        return type("R", (), {"ok": ok, "output": out, "status": 0 if ok else 1})()

    def info(self):
        return {"battery": 3.91, "load": 0.42, "dir": "/share/bench"}


class Base(unittest.TestCase):
    def start_daemon(self, **kw):
        d = FakeDaemon(**kw)
        d.start()
        self.addCleanup(d.stop)
        # let the accept loop get going
        for _ in range(50):
            if d.serv.fileno() != -1:
                break
            time.sleep(0.01)
        return d

    def remote(self, d=None, **kw):
        d = d or getattr(self, "daemon", None)
        r = x7remote.Remote(host="127.0.0.1", tcp_port=d.port if d else 1,
                            pc_host="any", **kw)
        self.addCleanup(r.close)
        return r

    def wait_for(self, pred, timeout=5.0):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if pred():
                return True
            time.sleep(0.02)
        return False


class ConnectTest(Base):
    def test_shot_round_trip(self):
        d = self.start_daemon()
        r = self.remote(d)
        f = r.shot()
        self.assertEqual((f.w, f.h), (FW, FH))
        self.assertEqual(f.pixels, struct.pack("<%dH" % (FW * FH), *pixel()))
        self.assertEqual(f.scale, "none")
        self.assertEqual(f.retries, 2)
        self.assertEqual([o["cmd"] for o in d.reqs], ["HELLO", "SHOT"])
        self.assertFalse(d.reqs[1]["raw"])
        self.assertEqual(f.to_ppm()[:13], b"P6\n64 32\n255\n")
        self.assertEqual(len(f.rgb888()), FW * FH * 3)

    def test_shot_raw_flag(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.shot(raw=True)
        self.assertTrue(d.reqs[1]["raw"])

    def test_version_mismatch(self):
        d = self.start_daemon(banner=b"X7R/9")
        r = self.remote(d)
        with self.assertRaises(x7remote.ProtocolError) as cm:
            r.shot()
        self.assertIn("X7R/9", str(cm.exception))
        self.assertIn("X7R/1", str(cm.exception))

    def test_not_a_daemon(self):
        d = self.start_daemon(banner=b"HTTP/1.1 200 OK")
        r = self.remote(d)
        with self.assertRaises(x7remote.ProtocolError) as cm:
            r.shot()
        self.assertIn("not an X7R", str(cm.exception))

    def test_gate_off_refused(self):
        r = x7remote.Remote(host="127.0.0.1", tcp_port=free_port(), pc_host="any")
        with self.assertRaises(x7remote.RemoteError) as cm:
            r.shot()
        msg = str(cm.exception)
        self.assertIn("usb_shell", msg)		# says which switch gates it
        self.assertIn("refused", msg)

    def test_no_usb_network_here(self):
        r = x7remote.Remote(host="127.0.0.1", tcp_port=1, pc_host="10.77.0.1")
        with self.assertRaises(x7remote.RemoteError) as cm:
            r.shot()
        self.assertIn("no network interface with the address 10.77.0.1",
                      str(cm.exception))

    def test_second_client_refused(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.shot()
        r2 = x7remote.Remote(host="127.0.0.1", tcp_port=d.port, pc_host="any")
        self.addCleanup(r2.close)
        with self.assertRaises(x7remote.Disconnected) as cm:
            r2.shot()
        self.assertIn("before its banner", str(cm.exception))


class InputTest(Base):
    def test_press_hold_release(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.press("a", ms=1)
        r.hold("b")
        r.release("b")
        r.tap_seq(["up", "down"], ms=1)
        self.assertEqual(d.ops, [("down", "a"), ("up", "a"),
                                 ("down", "b"), ("up", "b"),
                                 ("down", "up"), ("up", "up"),
                                 ("down", "down"), ("up", "down")])
        self.assertEqual(r._held, set())

    def test_release_all(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.hold("b")
        r.release_all()
        ups = [b for op, b in d.ops if op == "up"]
        self.assertIn("b", ups)
        for btn in x7remote.BUTTONS:
            self.assertIn(btn, ups)
        self.assertEqual(r._held, set())

    def test_unknown_button(self):
        d = self.start_daemon()
        r = self.remote(d)
        with self.assertRaises(x7remote.RemoteError) as cm:
            r.press("x7")
        self.assertIn("start", str(cm.exception))	# names the console's names

    def test_unknown_command(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.connect()
        with self.assertRaises(x7remote.RemoteError) as cm:
            r.sess.call("FOO", 5.0)
        self.assertIn("unknown", str(cm.exception))


class WaitTest(Base):
    def test_wait_change_hits(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.shot()					# the baseline
        d.dirty = 5
        took = r.wait_change(5.0, thr=1)
        self.assertIsNotNone(took)
        self.assertGreaterEqual(took, 0.0)

    def test_wait_change_timeout(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.shot()
        d.dirty = 0
        self.assertIsNone(r.wait_change(0.5, thr=1))

    def test_wait_stable(self):
        d = self.start_daemon()
        r = self.remote(d)
        self.assertTrue(r.wait_stable(200, timeout=3.0))
        # the screen keeps moving: never quiet for long enough
        stop = threading.Event()

        def wiggle():
            i = 0
            while not stop.is_set():
                d.dirty = i = i + 1
                time.sleep(0.03)
        th = threading.Thread(target=wiggle, daemon=True)
        th.start()
        self.addCleanup(stop.set)
        self.assertFalse(r.wait_stable(300, timeout=0.9))

    def test_fallback_without_dirty(self):
        # a daemon whose FRAME_STATS has no `dirty`: wait_change compares SHOTs
        d = self.start_daemon(with_dirty=False, frame_per_shot=True)
        r = self.remote(d)
        took = r.wait_change(5.0, thr=0)
        self.assertIsNotNone(took)
        self.assertLess(took, 3.0)
        # and wait_stable's fallback sees the same
        self.assertFalse(r.wait_stable(50, timeout=0.5))


class LostConnectionTest(Base):
    def test_release_on_reconnect(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.connect()
        r.hold("b")
        d.kick()
        f = r.shot()				# reconnects, releases first
        self.assertEqual(f.w, FW)
        self.assertIn(("up", "b"), d.ops)
        # the release went before the second session's SHOT
        self.assertEqual([x["cmd"] for x in d.reqs[2:4]], ["HELLO", "INPUT"])
        self.assertEqual(d.reqs[3]["op"], "up")

    def test_resync_after_bad_message(self):
        d = self.start_daemon()
        d.garbage_once = True
        r = self.remote(d)
        r.shot()			# answers cleanly; the junk is left unread
        f = r.shot()			# hits the junk: closes, reconnects, retries
        self.assertEqual(f.w, FW)
        self.assertEqual(len([x for x in d.reqs if x["cmd"] == "SHOT"]), 3)

    def test_daemon_gone_stays_gone(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.shot()
        d.kick()
        d.stop()
        time.sleep(0.3)
        with self.assertRaises(x7remote.RemoteError):
            r.shot()


class LayoutTest(Base):
    def test_16_byte_header(self):
        d = self.start_daemon(layout=16)
        r = self.remote(d)
        f = r.shot()
        self.assertEqual(f.pixels, struct.pack("<%dH" % (FW * FH), *pixel()))
        self.assertEqual(r.sess.layout, 16)

    def test_big_endian_runs(self):
        d = self.start_daemon(endian=">")
        r = self.remote(d)
        f = r.shot()
        self.assertEqual(f.pixels, struct.pack("<%dH" % (FW * FH), *pixel()))
        self.assertEqual(r.sess.endian, ">")

    def test_truncated_frame(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.connect()
        payload = frame_block(1, FW, FH, [(0, 0, FW, FH, pixel())], 14)[1:]
        with self.assertRaises(x7remote.FramingError):
            r.sess.take_frame(payload[:25])
        r.close()
        f = r.shot()
        self.assertEqual(f.w, FW)


class ComposerTest(unittest.TestCase):
    def test_tiles_compose(self):
        c = x7remote.Composer()
        left = [(x * 3) % 65536 for x in range(32 * 32)]
        right = [(x * 5) % 65536 for x in range(32 * 32)]
        c.begin(1, 64, 32)
        c.tile(0, 0, 32, 32, struct.pack("<%dH" % len(left), *left))
        c.tile(32, 0, 32, 32, struct.pack("<%dH" % len(right), *right))
        want = []
        for y in range(32):
            want += left[y * 32:(y + 1) * 32]
            want += right[y * 32:(y + 1) * 32]
        self.assertEqual(list(struct.unpack("<%dH" % (64 * 32), c.pixels())), want)

    def test_partial_frame_keeps_pixels(self):
        c = x7remote.Composer()
        c.begin(1, 64, 32)
        c.tile(0, 0, 64, 32, b"\x11\x22" * (64 * 32))
        c.begin(2, 64, 32)
        c.tile(0, 0, 8, 8, b"\x33\x44" * 64)
        got = struct.unpack("<%dH" % (64 * 32), c.pixels())
        self.assertEqual(got[0], 0x4433)
        self.assertEqual(got[8 * 64], 0x2211)

    def test_rle_round_trip(self):
        pix = [1] * 10 + [2] + [3] * 5
        runs = rle_encode(pix)
        out, e = x7remote.rle_decode(runs, len(pix))
        self.assertEqual(e, "<")
        self.assertEqual(out, struct.pack("<%dH" % len(pix), *pix))

    def test_rle_does_not_cover(self):
        runs = struct.pack("<HH", 3, 1)		# 3 pixels of 4 wanted
        with self.assertRaises(x7remote.FramingError):
            x7remote.rle_decode(runs, 4)

    def test_tiles_changed(self):
        a = b"\x00\x00" * (256 * 64)
        b = b"\x00\x00" * (256 * 64)
        b = b[:-2 * 128] + b"\xff\xff" * 128	# the right half's rows
        self.assertEqual(x7remote.tiles_changed(a, b, 256, 64), 2)
        self.assertEqual(x7remote.tiles_changed(a, a, 256, 64), 0)


class ShotRaceTest(Base):
    def test_a_stream_block_before_the_reply(self):
        # a streaming daemon's block can land between the SHOT command and
        # its reply: the frame is in hand, so shot() must not fail on it
        d = self.start_daemon(frame_before_reply=True)
        r = self.remote(d)
        f = r.shot()
        self.assertEqual((f.w, f.h), (FW, FH))
        self.assertGreaterEqual(f.frame_id, 900)	# the block that beat the reply
        self.assertEqual(f.pixels, struct.pack("<%dH" % (FW * FH),
                                               *pixel(salt=99)))


class IdleStreamTest(Base):
    def test_a_still_stream_is_not_a_lost_connection(self):
        # a still screen sends nothing at all (the daemon's idle skip);
        # frames() pings instead of tearing the session down, and a block
        # that comes after more than a whole idle window still arrives
        d = self.start_daemon()
        r = self.remote(d)
        r.connect()
        r.stream(True, fps=10)
        feed = r.frames()			# the library's own idle window
        first = next(feed)			# the stream's opening block
        self.assertEqual(first.w, FW)
        t0 = time.monotonic()

        def poke():
            time.sleep(x7remote.IDLE_TIMEOUT + 0.5)
            d.send_frame()
        threading.Thread(target=poke, daemon=True).start()
        f = next(feed)				# the ping kept it, then the block
        self.assertGreaterEqual(time.monotonic() - t0, x7remote.IDLE_TIMEOUT)
        self.assertEqual(f.w, FW)
        self.assertEqual(d.clients, 1)		# one session, no reconnect
        self.assertTrue([x for x in d.reqs if x["cmd"] == "FRAME_STATS"],
                        "the idle wait pinged with FRAME_STATS")


class BenchPauseTest(Base):
    """REMOTE-PLAN 1 rule 3: under x7-bench the daemon's tick returns before
    any capture or dirty counting, so the waits switch to SHOT polling."""

    def test_wait_change_polls_shots_under_the_pause(self):
        d = self.start_daemon(frame_per_shot=True)
        r = self.remote(d)
        r.shot()
        d.dirty = 0				# what a paused daemon would say
        d.notice("paused")
        self.assertIsNotNone(r.wait_change(3.0, thr=0))

    def test_wait_stable_polls_shots_under_the_pause(self):
        d = self.start_daemon(frame_per_shot=True)
        r = self.remote(d)
        r.shot()
        d.dirty = 0
        d.notice("paused")
        # the screen keeps moving: a stale dirty count must not say stable
        self.assertFalse(r.wait_stable(200, timeout=1.0))

    def test_resumed_goes_back_to_the_dirty_count(self):
        d = self.start_daemon(frame_per_shot=True)
        r = self.remote(d)
        r.shot()
        d.notice("paused")			# arrives with the next reply
        r.frame_stats()
        self.assertTrue(r.bench_paused())
        d.notice("resumed")
        r.frame_stats()
        self.assertFalse(r.bench_paused())
        d.dirty = 0
        self.assertIsNone(r.wait_change(0.3, thr=1))	# the count, not SHOTs


class StateTest(Base):
    def test_state_without_a_serial_side(self):
        # self.con is None until the serial side is asked for: state() must
        # go through console() (which opens it) and report its failure, not
        # trip over the None
        d = self.start_daemon()
        r = self.remote(d)
        with unittest.mock.patch.object(
                x7remote.Remote, "console",
                side_effect=x7remote.x7perf.X7PerfError("no serial port here")):
            st = r.state()
        self.assertEqual(st["gate"], "on")
        self.assertIn("unavailable", st["serial"])
        self.assertIn("no serial port", st["serial"])


class LostSessionTest(Base):
    def test_a_closed_session_is_not_a_session(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.connect()
        r.sess.close()			# closed under Remote's feet
        f = r.shot()			# connect() sees sock is None and rebuilds
        self.assertEqual(f.w, FW)
        self.assertEqual(d.clients, 2)

    def test_release_all_never_reconnects(self):
        # a panic on a dead session must not open one to send its ups
        d = self.start_daemon()
        r = self.remote(d)
        r.connect()
        r.hold("b")
        d.kick()
        d.stop()
        time.sleep(0.3)
        r.release_all()			# best effort: silently nothing
        self.assertEqual(r._held, set())
        self.assertIsNone(r.sess.sock)


class StubConsoleTest(Base):
    def test_launch_over_tcp(self):
        # the daemon's LAUNCH, not the serial shell: only that side runs
        # x7-launch and only it can see /run/x7-emu.info
        d = self.start_daemon()
        stub = StubConsole()
        r = self.remote(d, con=stub)
        self.assertTrue(r.launch("gba", "sport.gba", timeout=5))
        req = [x for x in d.reqs if x["cmd"] == "LAUNCH"][-1]
        self.assertEqual((req["system"], req["rom"]), ("gba", "sport.gba"))
        self.assertEqual(stub.lines, [])

    def test_launch_refused(self):
        d = self.start_daemon()
        d.launch_refuses = True
        r = self.remote(d)
        with self.assertRaises(x7remote.RemoteError) as cm:
            r.launch("gba", "sport.gba", timeout=5)
        self.assertIn("launch failed", str(cm.exception))

    def test_names_go_as_utf8(self):
        # not \\u escapes: an emoji would go as two surrogate halves
        r = x7remote._Session.__new__(x7remote._Session)
        sent = []
        r.sock = type("S", (), {"sendall": lambda _s, b: sent.append(b)})()
        r._send_lock = threading.Lock()
        r.send_json({"rom": "Pok\u00e9 \U0001F600.gba"})
        self.assertIn("Pok\u00e9 \U0001F600.gba".encode(), sent[0])
        self.assertNotIn(b"\\u", sent[0])

    def test_launch_is_never_retried(self):
        # a dropped connection must not send a second LAUNCH: that would
        # start the game twice
        d = self.start_daemon(drop_on_launch=True)
        r = self.remote(d)
        with self.assertRaises(x7remote.Disconnected):
            r.launch("gba", "sport.gba", timeout=5)
        time.sleep(0.2)
        self.assertEqual(len([x for x in d.reqs if x["cmd"] == "LAUNCH"]), 1)

    def test_log_tail_over_tcp(self):
        d = self.start_daemon()
        r = self.remote(d)
        self.assertTrue(r.log_tail().startswith("emu line 1"))

    def test_log_tail_falls_back_to_serial(self):
        stub = StubConsole()
        r = self.remote(None, con=stub)		# no daemon: the TCP side is down
        self.assertIn("err: rom ok", r.log_tail(50))
        self.assertIn("tail -n 50 /run/x7-emu.log", stub.lines[0])

    def test_state_merges_serial(self):
        d = self.start_daemon()
        stub = StubConsole()
        r = self.remote(d, con=stub)
        st = r.state()
        self.assertEqual(st["gate"], "on")
        self.assertEqual(st["last_launch"], "sport.gba")
        self.assertEqual(st["battery"], 3.91)
        self.assertEqual(st["load"], 0.42)

    def test_stream(self):
        d = self.start_daemon()
        r = self.remote(d)
        r.connect()
        r.stream(True, fps=30)
        self.assertEqual(d.reqs[-1]["cmd"], "STREAM")
        self.assertTrue(d.reqs[-1]["on"])
        self.assertEqual(d.reqs[-1]["fps"], 30)
        got = []
        for f in r.frames():
            got.append(f)
            break
        self.assertEqual(got[0].w, FW)
        r.stream(False, fps=10)


class RelayTest(Base):
    def start_relay(self, token=TOKEN):
        port = free_port()
        stop = threading.Event()
        th = threading.Thread(
            target=x7remote.serve_relay,
            args=("127.0.0.1:%d" % port, ("127.0.0.1", self.daemon.port)),
            kwargs=dict(pc_host=None, token=token, stop=stop, verbose=False),
            daemon=True)
        th.start()
        self.addCleanup(stop.set)
        # the relay binds inside its thread: a client connecting before it
        # listens is refused by the kernel, not dropped before the banner
        for _ in range(200):
            try:
                socket.create_connection(("127.0.0.1", port), 0.05).close()
                break
            except OSError:
                time.sleep(0.01)
        return port

    def setUp(self):
        self.daemon = self.start_daemon()

    def test_relay_with_token(self):
        port = self.start_relay()
        r = self.remote(self.daemon, relay="127.0.0.1:%d" % port,
                        bridge_token=TOKEN)
        f = r.shot()
        self.assertEqual(f.w, FW)
        # the daemon saw the relay's connection, not the client's
        self.assertEqual(self.daemon.clients, 1)

    def test_relay_wrong_token(self):
        port = self.start_relay()
        r = self.remote(self.daemon, relay="127.0.0.1:%d" % port,
                        bridge_token="wrong")
        with self.assertRaises(x7remote.RemoteError) as cm:
            r.shot()
        self.assertIn("before its banner", str(cm.exception))

    def test_relay_wants_a_token(self):
        port = self.start_relay()
        r = self.remote(self.daemon, relay="127.0.0.1:%d" % port,
                        bridge_token=None)
        with self.assertRaises(x7remote.RemoteError) as cm:
            r.shot()
        self.assertIn("token", str(cm.exception))

    def test_relay_no_token_by_default(self):
        r = self.remote(self.daemon, relay="127.0.0.1:%d" % free_port(),
                        bridge_token=None)
        with self.assertRaises(x7remote.RemoteError) as cm:
            r.shot()
        self.assertIn("token", str(cm.exception))


class _MergedRelay(threading.Thread):
    """A relay that sends BRIDGE_OK and the daemon's banner in ONE send:
    the real one does exactly that when the daemon answers at once, and
    both lines must survive the handshake's line reads."""

    def __init__(self, far_port):
        threading.Thread.__init__(self, daemon=True)
        self.far_port = far_port
        self.srv = socket.socket()
        self.srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.srv.bind(("127.0.0.1", 0))
        self.srv.listen(1)
        self.port = self.srv.getsockname()[1]

    def run(self):
        conn = far = None
        try:
            conn, _ = self.srv.accept()
            far = socket.create_connection(("127.0.0.1", self.far_port), 5)
            hello = b""
            while not hello.endswith(b"\n"):
                b = conn.recv(1)
                if not b:
                    return
                hello += b
            banner = b""
            while not banner.endswith(b"\n"):
                b = far.recv(64)
                if not b:
                    return
                banner += b
            conn.sendall(x7remote.x7perf.BRIDGE_OK + banner)	# one packet
            x7remote._pump(conn, far)
        except OSError:
            pass
        finally:
            for s in (conn, far):
                if s is not None:
                    try:
                        s.close()
                    except OSError:
                        pass

    def stop(self):
        self.srv.close()


class RelayMergeTest(Base):
    def test_bridge_ok_and_banner_in_one_packet(self):
        relay = _MergedRelay(self.daemon.port)
        relay.start()
        self.addCleanup(relay.stop)
        r = self.remote(self.daemon, relay="127.0.0.1:%d" % relay.port,
                        bridge_token=TOKEN)
        f = r.shot()			# the banner behind BRIDGE_OK was kept
        self.assertEqual((f.w, f.h), (FW, FH))

    def setUp(self):
        self.daemon = self.start_daemon()


class SharedSocketTest(Base):
    def test_a_key_reaches_the_daemon_while_the_stream_is_read(self):
        # the window's keys and the stream share one socket: the reader
        # must not eat the key's reply, and two readers must not split a
        # message between them (that is why one thread reads at a time and
        # a reply goes to the call() that waits for its id)
        d = self.start_daemon()
        r = self.remote(d)
        r.connect()
        r.stream(True, fps=10)
        feed = r.frames()
        stop = threading.Event()

        def read_frames():
            while not stop.is_set():
                try:
                    next(feed)
                except Exception:
                    return
        th = threading.Thread(target=read_frames, daemon=True)
        th.start()
        self.addCleanup(stop.set)
        t0 = time.monotonic()
        for _ in range(5):
            r.press("b", ms=10)
        self.assertLess(time.monotonic() - t0, 4.0)	# no 10 s reply waits
        self.assertEqual(d.ops, [("down", "b"), ("up", "b")] * 5)


class CliTest(Base):
    def test_shot_through_the_cli(self):
        d = self.start_daemon()
        import shutil
        work = tempfile.mkdtemp(prefix="x7remote-test.")
        self.addCleanup(shutil.rmtree, work, True)
        out = os.path.join(work, "shot.ppm")
        rc = x7remote.main(["--host", "127.0.0.1", "--tcp-port", str(d.port),
                            "--pc-host", "any", "shot", "--out", out])
        self.assertEqual(rc, 0)
        with open(out, "rb") as f:
            self.assertEqual(f.read(13), b"P6\n64 32\n255\n")

    def test_hold_does_not_release_what_it_held(self):
        d = self.start_daemon()
        rc = x7remote.main(["--host", "127.0.0.1", "--tcp-port", str(d.port),
                            "--pc-host", "any", "hold", "b"])
        self.assertEqual(rc, 0)
        time.sleep(0.2)
        self.assertEqual([b for op, b in d.ops if op == "up"], [])
        self.assertIn(("down", "b"), d.ops)

    def test_parser_knows_the_verbs(self):
        ap = x7remote.build_parser()
        for argv in (["shot"], ["press", "a"], ["hold", "b"], ["release", "b"],
                     ["wait", "change", "10"], ["wait", "stable", "1500", "30"],
                     ["launch", "gba", "sport.gba"], ["log"], ["stream", "on"],
                     ["state"], ["view"], ["relay", "COM5",
                                           "--listen", "127.0.0.1:7778"]):
            args = ap.parse_args(argv)
            self.assertEqual(args.cmd, argv[0])
        self.assertEqual(ap.parse_args(["press", "a", "--ms", "50"]).ms, 50)

    def test_view_routing(self):
        ap = x7remote.build_parser()
        self.assertEqual(ap.parse_args(["view"]).cmd, "view")
        # everything after `view` is x7view's; x7view parses its own globals
        self.assertEqual(x7remote._view_argv(["-v", "view", "--demo", "--tk",
                                              "--scale", "2"]),
                         ["--demo", "--tk", "--scale", "2"])
        self.assertEqual(x7remote._view_argv(["view"]), [])
        self.assertIsNone(x7remote._view_argv(["shot"]))
        self.assertIsNone(x7remote._view_argv(["launch", "gba", "view"]))
        self.assertIsNone(x7remote._view_argv(["--relay", "view", "shot"]))

    def test_view_dispatches_to_x7view(self):
        got = []
        stub = type("M", (), {"main": staticmethod(
            lambda argv: (got.append(argv), 7)[1])})()
        with unittest.mock.patch.dict(sys.modules, {"x7view": stub}):
            rc = x7remote.main(["view", "--demo", "--tk"])
        self.assertEqual(rc, 7)
        self.assertEqual(got, [["--demo", "--tk"]])

    def test_view_without_the_viewer(self):
        with unittest.mock.patch.dict(sys.modules, {"x7view": None}):
            rc = x7remote.main(["view", "--tk"])
        self.assertEqual(rc, 3)		# a clear message on stderr, not a crash


if __name__ == "__main__":
    unittest.main()
