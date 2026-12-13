# SPDX-License-Identifier: GPL-3.0-or-later
"""x7shot.py against the fake console: the capture line runs in a real shell
(bash, dash, BusyBox) behind a pty, on fake sysfs files and a fake /dev/fb0,
and every pixel that comes back is checked."""
import os
import struct
import sys
import tempfile
import unittest
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "perf"))
sys.path.insert(0, HERE)

import x7shot  # noqa: E402
from test_x7perf import ConsoleCase  # noqa: E402


def rgb565(r, g, b):
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def expand(v):
    r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
    return bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))


def pack(pix):
    return struct.pack("<%dH" % len(pix), *pix)


# a page the eye could not mistake for another: x in red, y in green, x^y in blue
PAGE = [rgb565(x * 255 // 639, y * 255 // 479, (x ^ y) & 255)
        for y in range(480) for x in range(640)]
PAGE_RGB = b"".join(expand(v) for v in PAGE)
GAME = [rgb565(x * 255 // 319, y * 255 // 239, 128) for y in range(240) for x in range(320)]
GAME_RGB = b"".join(expand(v) for v in GAME)


class Shots(ConsoleCase):
    def setUp(self):
        ConsoleCase.setUp(self)
        self.sys = os.path.join(self.work, "sys")
        os.makedirs(self.sys)
        self.fb = os.path.join(self.work, "fb0")
        self.paths = dict(fb_sys=self.sys, fb_dev=self.fb,
                          scale_attr=os.path.join(self.sys, "scale"),
                          tmp=os.path.join(self.work, "x7shot.raw"))

    def put(self, **kv):
        for k, v in kv.items():
            with open(os.path.join(self.sys, k), "w") as f:
                f.write(v + "\n")

    def screen(self, data, bpp=16, pan="0,0", vsize="640,960", scale="off"):
        with open(self.fb, "wb") as f:
            f.write(data)
        self.put(stride=str(640 * bpp // 8), bits_per_pixel=str(bpp), pan=pan,
                 virtual_size=vsize, scale=scale)

    def shot(self, **kw):
        return x7shot.capture(self.con, **dict(self.paths, **kw))

    def test_the_page_on_screen(self):
        white = pack([0xffff] * 307200)
        self.screen(white + pack(PAGE), pan="0,480")
        fr = self.shot()
        self.assertEqual((fr.w, fr.h), (640, 480))
        self.assertEqual(fr.rgb, PAGE_RGB)
        self.assertEqual(fr.info["retries"], 0)
        self.screen(pack(PAGE) + white, pan="0,0")
        self.assertEqual(self.shot().rgb, PAGE_RGB)
        self.assertFalse(os.path.exists(self.paths["tmp"]), "the console's temp file is left")

    def test_the_text_console_32_bits(self):
        px = bytes(c for y in range(480) for x in range(640)
                   for c in (x & 255, y & 255, (x + y) & 255, 0))
        self.screen(px, bpp=32, vsize="640,480")
        want = bytes(c for y in range(480) for x in range(640)
                     for c in ((x + y) & 255, y & 255, x & 255))
        self.assertEqual(self.shot().rgb, want)

    def test_a_scaled_game(self):
        page = [0] * 307200
        for y in range(240):
            page[y * 640:y * 640 + 320] = GAME[y * 320:(y + 1) * 320]
        self.screen(pack([0x1234] * 307200) + pack(page), pan="0,480",
                    scale="320 240 640 480 0 0 sharp")
        fr = self.shot(raw=True)
        self.assertEqual((fr.w, fr.h), (320, 240))
        self.assertEqual(fr.rgb, GAME_RGB)
        fr = self.shot()
        self.assertEqual((fr.w, fr.h), (640, 480))
        for x, y in ((0, 0), (201, 101), (639, 479)):
            sx, sy = x // 2, y // 2
            self.assertEqual(fr.rgb[(y * 640 + x) * 3:(y * 640 + x + 1) * 3],
                             GAME_RGB[(sy * 320 + sx) * 3:(sy * 320 + sx + 1) * 3])
        # a centred window, smoothed: black either side, the picture inside
        self.put(scale="256 224 548 480 46 0 smooth")
        fr = self.shot()
        row = fr.rgb[200 * 640 * 3:201 * 640 * 3]
        self.assertEqual(row[:46 * 3], bytes(46 * 3))
        self.assertEqual(row[594 * 3:], bytes(46 * 3))
        self.assertNotEqual(row[300 * 3:301 * 3], bytes(3))

    def test_errors_say_what(self):
        self.screen(pack(PAGE))
        os.remove(os.path.join(self.sys, "stride"))
        with self.assertRaisesRegex(x7shot.ShotError, "no framebuffer"):
            self.shot()
        self.put(stride="1280")
        os.remove(self.fb)
        with self.assertRaisesRegex(x7shot.ShotError, "cannot read"):
            self.shot()
        # and the shell is still there for the next command
        self.assertEqual(self.con.run("echo still here").output, "still here")

    def test_the_command_line(self):
        self.screen(pack(PAGE))
        out = tempfile.mkdtemp(dir=self.work)
        args = ["--port", self.fc.port, "--out", out, "--fb-sys", self.sys, "--fb-dev", self.fb,
                "--scale-attr", self.paths["scale_attr"]]
        self.con.close()		# one program on the port at a time
        x7shot.main(args + ["home", "home"])
        self.assertEqual(sorted(os.listdir(out)), ["home-2.png", "home.png"])
        with open(os.path.join(out, "home.png"), "rb") as f:
            png = f.read()
        self.assertEqual(struct.unpack(">II", png[16:24]), (640, 480))
        idat, i = b"", 8
        while i < len(png):
            n = struct.unpack(">I", png[i:i + 4])[0]
            if png[i + 4:i + 8] == b"IDAT":
                idat += png[i + 8:i + 8 + n]
            i += 12 + n
        raw = zlib.decompress(idat)
        self.assertEqual(b"".join(raw[y * 1921 + 1:(y + 1) * 1921] for y in range(480)), PAGE_RGB)
        x7shot.main(args + ["--count", "2", "--every", "0", "burst"])
        self.assertIn("burst-01.png", os.listdir(out))
        self.assertIn("burst-02.png", os.listdir(out))
        # --changes: a screen that does not change is kept once
        x7shot.main(args + ["--count", "3", "--every", "0", "--changes", "still"])
        self.assertEqual(sorted(f for f in os.listdir(out) if f.startswith("still")),
                         ["still-01.png"])


class Offline(unittest.TestCase):
    """What needs no console: the scale setting, the names."""

    def test_scale(self):
        self.assertIsNone(x7shot.parse_scale("off"))
        self.assertEqual(x7shot.parse_scale("320 240 640 480 0 0 smooth"),
                         (320, 240, 640, 480, 0, 0, False))
        self.assertEqual(x7shot.parse_scale("256 224 548 480 46 0 sharp")[6], True)
        with self.assertRaises(x7shot.ShotError):
            x7shot.parse_scale("320 x")

    def test_names(self):
        d = tempfile.mkdtemp()
        try:
            self.assertTrue(x7shot.out_path(d, "carousel", False).endswith("carousel.png"))
            open(os.path.join(d, "carousel.png"), "w").close()
            self.assertTrue(x7shot.out_path(d, "carousel.png", False).endswith("carousel-2.png"))
            self.assertTrue(x7shot.out_path(d, "carousel", True).endswith("carousel.png"))
            for bad in ("../x", "a/b", "", ".hidden"):
                with self.assertRaises(x7shot.ShotError):
                    x7shot.out_path(d, bad, False)
        finally:
            os.remove(os.path.join(d, "carousel.png"))
            os.rmdir(d)


if __name__ == "__main__":
    unittest.main()
