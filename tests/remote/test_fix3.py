# SPDX-License-Identifier: GPL-3.0-or-later
"""Fix round 3's PC-side regressions (tests/remote/): the pygame joy map
must not double-cover the triggers or alias the stick clicks (V2), and
shot() must latch the SHOT reply's scale for the stream's frames (V3).
The daemon-side fixes have their own C tests (test_fix3_fb.c, the
one-sided realloc failure; test_fix3_launch.c, the LAUNCH loop's gate
wake), which run-tests.sh drives the same way as test_daemon.c.  The
connection here is a double, like test_view.py's."""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "remote"))
sys.path.insert(0, HERE)

import x7remote  # noqa: E402
import x7view  # noqa: E402


class TestJoyButtons(unittest.TestCase):
    """V2: every pad event sends one console button, and only buttons
    the console has."""

    def test_no_duplicate_bindings(self):
        m = x7view._JOY_BUTTONS
        self.assertEqual(len(set(m.values())), len(m),
                         "two pad events send the same button")

    def test_no_button_or_stick_click_bindings(self):
        m = x7view._JOY_BUTTONS
        # 6/7: LT/RT where the driver reports a pull as a button too -
        # the triggers come from axes 4/5 (run_pygame's axis map), and
        # a second path would fire select/start beside the trigger.
        self.assertNotIn(6, m)
        self.assertNotIn(7, m)
        # 10/11: L3/R3 stick clicks.  The console has no such buttons,
        # and the old l2/r2 aliases collided with the real triggers.
        self.assertNotIn(10, m)
        self.assertNotIn(11, m)

    def test_back_start_survive(self):
        m = x7view._JOY_BUTTONS
        self.assertEqual(m[8], "select")
        self.assertEqual(m[9], "start")

    def test_every_name_is_a_console_button(self):
        for btn in x7view._JOY_BUTTONS.values():
            self.assertIn(btn, x7view.BUTTONS)


class FakeComposer:
    frame_id = 0				# never the frame the SHOT wants


class FakeSess:
    """The _Session's shape shot() touches: one SHOT reply, no socket."""

    def __init__(self, rep):
        self.sock = object()			# connect() keeps it
        self.frame_seq = 7
        self.composer = FakeComposer()
        self.last_scale = x7remote.DEFAULT_SCALE
        self.rep = rep
        self.calls = []

    def call(self, cmd, timeout, **fields):
        self.calls.append((cmd, fields))
        return self.rep

    def frame(self, seq, timeout):
        return (1, 8, 8, b"\0" * 128)

    def close(self):
        pass


class TestShotLatchesScale(unittest.TestCase):
    """V3: the stream's frame blocks carry no scale, so the SHOT reply
    is the only source - shot() must latch it on the session."""

    def _remote(self, rep):
        r = x7remote.Remote()
        r.sess = FakeSess(rep)
        return r, r.sess

    def test_scaled_game_latches(self):
        rep = {"id": 1, "frame": None, "scale": [320, 240, 480, 360, 80, 60]}
        r, fake = self._remote(rep)
        f = r.shot()
        self.assertEqual(f.scale, rep["scale"])
        self.assertEqual(fake.last_scale, rep["scale"])

    def test_unscaled_latches_none(self):
        r, fake = self._remote({"id": 1, "frame": None, "scale": "none"})
        f = r.shot()
        self.assertEqual(f.scale, "none")
        self.assertEqual(fake.last_scale, "none")

    def test_reply_without_scale_falls_back(self):
        r, fake = self._remote({"id": 1, "frame": None})
        f = r.shot()
        self.assertEqual(f.scale, x7remote.DEFAULT_SCALE)
        self.assertEqual(fake.last_scale, x7remote.DEFAULT_SCALE)

    def test_next_shot_updates(self):
        r, fake = self._remote({"id": 1, "frame": None, "scale": "none"})
        r.shot()
        fake.rep = {"id": 2, "frame": None, "scale": [320, 240, 480, 360, 0, 0]}
        r.shot()
        self.assertEqual(fake.last_scale, [320, 240, 480, 360, 0, 0])


if __name__ == "__main__":
    unittest.main()
