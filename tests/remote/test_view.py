# SPDX-License-Identifier: GPL-3.0-or-later
"""x7view (the viewer window) without a console, REMOTE-PLAN 7: the key
mapping, whole frames into the frame buffer, the panic release, the demo
stream, the Remote-feed adapter's aliases, the reader loop's
release-on-disconnect, run_view's one Remote for the keys and the feed,
and the tkinter fallback importing (and building, when there is a display)
without a console. The connection is a double; the real Remote is
x7remote.py's, phase B. The protocol's own decoding (RLE runs, frame
blocks) is tested in test_pc.py, where it lives."""
import os
import struct
import sys
import threading
import time
import unittest
import unittest.mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "remote"))
sys.path.insert(0, HERE)

import x7view  # noqa: E402


class FakeSink:
    def __init__(self):
        self.downs, self.ups, self.releases = [], [], 0

    def down(self, btn):
        self.downs.append(btn)

    def up(self, btn):
        self.ups.append(btn)

    def release_all(self):
        self.releases += 1


def core(sink=None):
    return x7view.ViewerCore(32, 32, sink=sink or FakeSink())


class TestKeyMap(unittest.TestCase):
    def test_defaults(self):
        m = x7view.KeyMap()
        self.assertEqual(m.button("up"), "up")
        self.assertEqual(m.button("z"), "b")
        self.assertEqual(m.button("x"), "a")
        self.assertEqual(m.button("a"), "y")
        self.assertEqual(m.button("s"), "x")
        self.assertEqual(m.button("q"), "l1")
        self.assertEqual(m.button("w"), "r1")
        self.assertEqual(m.button("1"), "l2")
        self.assertEqual(m.button("2"), "r2")
        self.assertEqual(m.button("return"), "start")
        self.assertEqual(m.button("right shift"), "select")
        self.assertEqual(m.button("f"), "fn")

    def test_override(self):
        m = x7view.KeyMap(x7view.parse_map("z=a,x=b"))
        self.assertEqual(m.button("z"), "a")
        self.assertEqual(m.button("x"), "b")
        self.assertEqual(m.button("s"), "x")      # untouched default

    def test_unknown_and_panic(self):
        m = x7view.KeyMap()
        self.assertIsNone(m.button("k"))
        self.assertIsNone(m.button("f10"))        # panic, never a button

    def test_parse_map_rejects(self):
        with self.assertRaises(ValueError):
            x7view.parse_map("z=nope")
        with self.assertRaises(ValueError):
            x7view.parse_map("=b")


class TestCompose(unittest.TestCase):
    """The frame buffer, from whole frames. The tiles' composing over a
    frame is x7remote's Composer (test_pc.py's ComposerTest): the viewer
    only ever sees decoded Frames, so it has no decoder of its own."""

    def test_full_frame_replaces(self):
        c = core()
        px = b"".join(struct.pack("<H", v) for v in range(64))
        self.assertTrue(c.set_frame(x7view.Frame(8, 8, px, 9, 1)))
        self.assertEqual((c.w, c.h), (8, 8))      # the buffer followed
        self.assertEqual(c.frame_id, 9)
        self.assertEqual(bytes(c.buf), px)
        self.assertEqual(bytes(c.rgb[0:3]), b"\x00\x00\x00")
        self.assertEqual(bytes(c.rgb[6:9]), b"\x00\x00\x10")  # 0x0002: b=2

    def test_status_counts_frames(self):
        c = core()
        c.set_frame(x7view.Frame(4, 4, b"\0" * 32, 1, 1))
        self.assertGreaterEqual(c.fps(), 1.0)
        self.assertLess(c.age_ms(), 500)
        self.assertIn("fps", c.status())

    def test_events_pause_and_resume(self):
        c = core()
        c.set_event({"event": "paused"})
        self.assertEqual(c.conn, "paused")
        c.set_event({"event": "resumed"})
        self.assertEqual(c.conn, "connected")
        self.assertEqual(c.note, "")


class TestPanic(unittest.TestCase):
    def test_panic_releases_everything(self):
        sink = FakeSink()
        c = core(sink)
        c.key_down("x")                            # -> a
        c.key_down("f")                            # -> fn
        c.joy_down("b")
        c.panic()
        self.assertEqual(sink.releases, 1)
        self.assertEqual(c.held, {})
        self.assertEqual(c.joy, set())

    def test_release_after_panic_does_not_double_send(self):
        sink = FakeSink()
        c = core(sink)
        c.key_down("x")
        c.panic()
        c.key_up("x")
        self.assertEqual(sink.ups, [])             # release_all did it

    def test_f10_is_the_panic_key(self):
        sink = FakeSink()
        c = core(sink)
        c.key_down("x")
        self.assertIsNone(c.key_down("f10"))
        self.assertEqual(sink.releases, 1)
        self.assertEqual(c.held, {})

    def test_key_repeat_does_not_repress(self):
        sink = FakeSink()
        c = core(sink)
        c.key_down("x")
        c.key_down("x")
        self.assertEqual(sink.downs, ["a"])
        c.key_up("x")
        self.assertEqual(sink.ups, ["a"])

    def test_joy_and_keys_release_independently(self):
        sink = FakeSink()
        c = core(sink)
        c.key_down("x")
        c.joy_down("b")
        c.joy_up("b")
        self.assertEqual(sink.ups, ["b"])
        c.panic()
        self.assertEqual(sink.releases, 1)


class TestHat(unittest.TestCase):
    """JOYHATMOTION: pygame gives an (x, y) tuple, y +1 for up. The old
    code read it as SDL's hat bitmask (`value & bit`) and raised TypeError
    on the first D-pad press."""

    def test_hat_presses_and_releases(self):
        for value, down in (
                ((0, 1), {"up"}),
                ((0, -1), {"down"}),
                ((-1, 0), {"left"}),
                ((1, 0), {"right"}),
                ((1, 1), {"up", "right"}),
                ((-1, -1), {"down", "left"}),
                ((0, 0), set())):
            sink = FakeSink()
            c = core(sink)
            x7view._hat_apply(c, value)
            self.assertEqual(c.joy, down, value)
            self.assertEqual(set(sink.downs), down, value)
            # back to neutral: whatever it held is released
            sink.downs.clear()
            x7view._hat_apply(c, (0, 0))
            self.assertEqual(c.joy, set(), value)
            self.assertEqual(set(sink.ups), down, value)


class _FakePygame:
    """The part of pygame run_pygame touches up to a hat event: one
    JOYHATMOTION, then QUIT (the loop returns on it, before any blit)."""
    QUIT, KEYDOWN, KEYUP = 1, 2, 3
    JOYHATMOTION, JOYBUTTONDOWN, JOYBUTTONUP, JOYAXISMOTION = 4, 5, 6, 7

    def __init__(self):
        class Ev:
            def __init__(self, type, **kw):
                self.type = type
                self.__dict__.update(kw)
        self._events = [Ev(self.JOYHATMOTION, value=(0, 1)), Ev(self.QUIT)]
        self.joystick = self
        self.display = self
        self.event = self
        self.font = self
        self.time = self

    def init(self):
        pass

    def quit(self):
        pass

    def set_mode(self, size):
        self._size = size
        return self

    def set_caption(self, caption):
        pass

    def Font(self, name, size):                     # noqa: N802 (pygame's)
        return self

    def Clock(self):                                # noqa: N802
        return self

    def tick(self, fps):
        pass

    def get(self):
        return self._events

    def __getattr__(self, name):
        # the K_* key constants _pg_keymap builds its table from: any
        # distinct value per name will do
        if name.startswith("K_"):
            return self.__dict__.setdefault(name, len(self.__dict__) + 100)
        raise AttributeError(name)


class _FakeFeed:
    conn_name = "test"

    def start(self):
        return None

    def poll(self, timeout):
        time.sleep(timeout)
        return None

    def close(self):
        pass


class TestPygameHatEvent(unittest.TestCase):
    """A JOYHATMOTION through run_pygame's own loop. pygame's value is an
    (x, y) tuple, y +1 for up; the old code read it as SDL's hat bitmask
    (`value & bit`), so the first D-pad press raised TypeError and closed
    the window."""

    def test_hat_event_presses_up(self):
        sink = FakeSink()
        c = core(sink)
        with unittest.mock.patch.dict(sys.modules, {"pygame": _FakePygame()}):
            rc = x7view.run_pygame(c, unittest.mock.Mock(scale=1), _FakeFeed)
        self.assertEqual(rc, 0)
        self.assertEqual(sink.downs, ["up"])
        self.assertEqual(sink.releases, 1)          # the exit's panic


class TestDemo(unittest.TestCase):
    def test_frames_are_640x480_and_move(self):
        feed = x7view.DemoFeed(fps=60)
        f1 = feed.start()
        f2 = feed.poll(0.001)
        for f in (f1, f2):
            self.assertEqual((f.w, f.h), (640, 480))
            self.assertEqual(len(f.pixels), 640 * 480 * 2)
        self.assertNotEqual(f1.pixels, f2.pixels)
        self.assertNotEqual(f1.frame_id, f2.frame_id)

    def test_demo_needs_no_remote(self):
        feed = x7view.DemoFeed()
        f = feed.start()
        c = core()
        self.assertTrue(c.set_frame(f))
        self.assertEqual((c.w, c.h), (640, 480))
        self.assertNotEqual(bytes(c.rgb), bytes(640 * 480 * 3))


class _FakeRemote:
    def __init__(self, getter="stream_frame", setter="stream"):
        self.frames = []
        if getter:
            setattr(self, getter, self._get)
        if setter:
            setattr(self, setter, self._set)
        self.closed = False
        self.sets = []

    def _get(self, timeout=0.5):
        return self.frames.pop(0) if self.frames else None

    def _set(self, on=False, fps=15):
        self.sets.append((on, fps))

    def hold(self, btn):
        pass

    def release(self, btn):
        pass

    def release_all(self):
        pass

    def close(self):
        self.closed = True


class TestRemoteFeed(unittest.TestCase):
    def test_starts_the_stream_and_polls_frames(self):
        r = _FakeRemote()
        feed = x7view._RemoteFeed(r, 10)
        feed.start()
        self.assertEqual(r.sets, [(True, 10)])
        r.frames = ["one", "two"]
        self.assertEqual(feed.poll(0.5), "one")
        self.assertEqual(feed.poll(0.5), "two")
        self.assertIsNone(feed.poll(0.5))          # drained

    def test_aliases(self):
        for getter in ("next_frame", "read_frame", "poll_frame",
                       "get_frame"):
            r = _FakeRemote(getter=getter, setter="set_stream")
            feed = x7view._RemoteFeed(r, 5)
            self.assertIsNotNone(feed.get)
            feed.start()
            self.assertEqual(r.sets, [(True, 5)])
            feed.close()
            self.assertTrue(r.closed)
            self.assertFalse(r.sets[-1][0])        # the stream went off

    def test_no_stream_method_is_an_error(self):
        with self.assertRaises(RuntimeError):
            x7view._RemoteFeed(object(), 15)

    def test_close_turns_the_stream_off(self):
        r = _FakeRemote()
        feed = x7view._RemoteFeed(r, 15)
        feed.close()
        self.assertEqual(r.sets[-1], (False, 15))
        self.assertTrue(r.closed)


class _GenRemote:
    """x7remote.Remote's shape: frames() a generator, notices on sess."""

    def __init__(self):
        self.sess = type("S", (), {"events": [{"event": "paused"}]})()
        self.sets, self.connected, self.closed = [], 0, False

    def connect(self):
        self.connected += 1

    def stream(self, on=True, fps=10):
        self.sets.append((on, fps))

    def frames(self, idle_timeout=5.0):
        yield "f1"
        yield "f2"

    def shot(self):
        return "seed"

    def state(self):
        return {"game": "sport.gba"}

    def close(self):
        self.closed = True


class TestGeneratorFeed(unittest.TestCase):
    """The real x7remote.Remote path: frames() is a generator and the
    daemon's notices ride sess.events."""

    def test_generator_feed(self):
        r = _GenRemote()
        feed = x7view._RemoteFeed(r, 10)
        self.assertEqual(feed.start(), "seed")
        self.assertEqual(r.sets, [(True, 10)])
        self.assertEqual(r.connected, 1)
        self.assertEqual(feed.poll(0.5), {"event": "paused"})  # notices first
        self.assertEqual(feed.poll(0.5), "f1")
        self.assertEqual(feed.poll(0.5), "f2")
        self.assertEqual(feed.state()["game"], "sport.gba")
        feed.close()
        self.assertTrue(r.closed)
        self.assertFalse(r.sets[-1][0])        # the stream went off

    def test_make_remote_builds_x7remote_remote(self):
        try:
            import x7remote
        except ImportError:
            self.skipTest("no x7remote yet (phase B)")
        args = x7view.build_parser().parse_args([])
        r = x7view.make_remote(args)
        self.assertIsInstance(r, x7remote.Remote)
        self.assertEqual(r.host, "10.77.0.2")
        self.assertEqual(r.tcp_port, 5001)


class _WiredRemote:
    """A Remote's shape for run_view's wiring: the feed and the keys must
    get the same object (the daemon allows one client only)."""

    def __init__(self):
        self.downs, self.ups = [], []
        self.sets, self.connected, self.closed = [], 0, False

    def connect(self):
        self.connected += 1

    def shot(self):
        return None

    def stream(self, on=True, fps=10):
        self.sets.append((on, fps))

    def frames(self, idle_timeout=10.0):
        while True:
            time.sleep(0.01)
            yield x7view.Frame(4, 4, b"\0" * 32, 1, 1)

    def hold(self, btn):
        self.downs.append(btn)

    def release(self, btn):
        self.ups.append(btn)

    def release_all(self):
        pass

    def state(self):
        return {}

    def close(self):
        self.closed = True


class TestRunView(unittest.TestCase):
    def run_view_with(self, argv, remote):
        made, cores, feeds = [], [], []

        def backend(core, args, make_feed):
            cores.append(core)
            feeds.append(make_feed())          # what the reader thread does
            core.key_down("z")                 # the default map: z is B
            core.key_up("z")
            return 0

        with unittest.mock.patch.object(x7view, "make_remote",
                                        lambda a: made.append(1) or remote), \
                unittest.mock.patch.object(x7view, "_pick_backend",
                                           lambda a: backend):
            rc = x7view.run_view(x7view.build_parser().parse_args(argv))
        return rc, made, cores, feeds

    def test_a_key_reaches_hold_through_one_remote(self):
        r = _WiredRemote()
        rc, made, cores, feeds = self.run_view_with([], r)
        self.assertEqual(rc, 0)
        self.assertEqual(len(made), 1)             # one Remote, one client
        self.assertEqual(r.downs, ["b"])           # the key reached hold()
        self.assertEqual(r.ups, ["b"])
        self.assertIs(feeds[0].remote, r)          # the feed reuses it
        self.assertIs(cores[0].sink.remote, r)     # and so do the keys

    def test_demo_needs_no_remote(self):
        def backend(core, args, make_feed):
            self.assertIsNone(core.sink.remote)
            self.assertIsInstance(make_feed(), x7view.DemoFeed)
            return 0

        with unittest.mock.patch.object(
                x7view, "make_remote",
                lambda a: self.fail("--demo must not build a Remote")), \
                unittest.mock.patch.object(x7view, "_pick_backend",
                                           lambda a: backend):
            self.assertEqual(x7view.run_view(
                x7view.build_parser().parse_args(["--demo"])), 0)


class _DeadRemote:
    def hold(self, btn):
        raise ConnectionError("gone")

    def release(self, btn):
        raise ConnectionError("gone")

    def release_all(self):
        raise ConnectionError("gone")


class TestInputSink(unittest.TestCase):
    def test_release_all_survives_a_lost_remote(self):
        # an exit path calls it with the connection already gone
        x7view.InputSink(_DeadRemote()).release_all()
        c = x7view.ViewerCore(4, 4, sink=x7view.InputSink(_DeadRemote()))
        c.panic()                                  # no raise either


class _LoopFeed:
    conn_name = "demo"

    def __init__(self, fail=False):
        self.fail = fail
        self.closes = 0

    def start(self):
        return None

    def poll(self, timeout):
        if self.fail:
            raise ConnectionError("cable out")
        return x7view.Frame(4, 4, b"\0" * 32, 1, 1)

    def close(self):
        self.closes += 1


class TestReaderLoop(unittest.TestCase):
    def test_disconnect_releases_first_then_reconnects(self):
        sink = FakeSink()
        c = core(sink)
        stop = threading.Event()
        dead, good = _LoopFeed(fail=True), _LoopFeed()
        made = []

        def make():
            made.append(dead if len(made) == 0 else good)
            return made[-1]

        th = threading.Thread(
            target=x7view._reader_loop, args=(c, make, stop, 0.01),
            daemon=True)
        th.start()
        end = time.monotonic() + 5
        while time.monotonic() < end:
            if c.conn == "demo" and c.frame_id is not None:
                break
            time.sleep(0.01)
        stop.set()
        th.join(5)
        self.assertEqual(sink.releases, 1)          # fail closed, once
        self.assertEqual(c.conn, "demo")            # the second feed won
        self.assertIsNotNone(c.frame_id)
        self.assertGreaterEqual(dead.closes, 1)     # the dead one closed

    def test_a_failing_release_does_not_kill_the_reader(self):
        # a lost connection's release can fail too (the Remote is gone):
        # that must not end the reader thread before its reconnect
        class Boom:
            def down(self, btn):
                pass

            def up(self, btn):
                pass

            def release_all(self):
                raise ConnectionError("no session to release on")
        c = x7view.ViewerCore(32, 32, sink=Boom())
        stop = threading.Event()
        dead, good = _LoopFeed(fail=True), _LoopFeed()
        made = []

        def make():
            made.append(dead if len(made) == 0 else good)
            return made[-1]

        th = threading.Thread(
            target=x7view._reader_loop, args=(c, make, stop, 0.01),
            daemon=True)
        th.start()
        end = time.monotonic() + 5
        while time.monotonic() < end:
            if c.conn == "demo" and c.frame_id is not None:
                break
            time.sleep(0.01)
        alive = th.is_alive()
        stop.set()
        th.join(5)
        self.assertTrue(alive)                      # it got to the second feed
        self.assertEqual(c.conn, "demo")
        self.assertIsNotNone(c.frame_id)

    def test_stop_exits_cleanly(self):
        c = core()
        stop = threading.Event()
        th = threading.Thread(
            target=x7view._reader_loop, args=(c, _LoopFeed, stop, 0.01),
            daemon=True)
        th.start()
        stop.set()
        th.join(5)
        self.assertFalse(th.is_alive())


class TestTkinterFallback(unittest.TestCase):
    def test_module_imports_without_a_display(self):
        # importing x7view above already proves it: tkinter and pygame
        # are imported only when a backend starts
        self.assertTrue(hasattr(x7view, "run_tkinter"))
        self.assertTrue(hasattr(x7view, "TkUi"))
        self.assertEqual(x7view.ppm_bytes(2, 1, b"\x01\x02\x03\x04\x05\x06"),
                         b"P6\n2 1\n255\n\x01\x02\x03\x04\x05\x06")

    def test_ui_builds_and_draws_a_frame(self):
        try:
            import tkinter as tk
        except ImportError:
            self.skipTest("no tkinter")
        try:
            root = tk.Tk()
        except tk.TclError:
            self.skipTest("no display")
        try:
            c = core()
            c.set_conn("demo")
            c.set_frame(x7view.DemoFeed().start())
            ui = x7view.TkUi(root, c, scale=1)
            ui.tick(once=True)
            self.assertIsNotNone(ui._image)
            self.assertIn("demo", c.status())
        finally:
            root.destroy()

    def test_keysym_names(self):
        # the bind path's keysym -> key-name step, no window needed
        self.assertEqual(x7view._TK_KEYS.get("Up"), "up")
        self.assertEqual(x7view._TK_KEYS.get("Shift_R"), "right shift")
        self.assertEqual(x7view._TK_KEYS.get("F10"), "f10")


try:
    import pygame                                   # noqa: F401
    HAVE_PYGAME = True
except ImportError:
    HAVE_PYGAME = False


@unittest.skipUnless(HAVE_PYGAME, "no pygame")
class TestPygameHelpers(unittest.TestCase):
    def test_keymap_constants(self):
        import pygame
        m = x7view._pg_keymap()
        self.assertEqual(m[pygame.K_x], "x")
        self.assertEqual(m[pygame.K_F10], "f10")
        self.assertEqual(m[pygame.K_RSHIFT], "right shift")

    def test_joy_buttons(self):
        self.assertEqual(x7view._JOY_BUTTONS[0], "a")
        self.assertEqual(x7view._JOY_BUTTONS[9], "start")


if __name__ == "__main__":
    unittest.main()
