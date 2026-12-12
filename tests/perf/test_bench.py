# SPDX-License-Identifier: GPL-3.0-or-later
"""bench.py: the scenes file, and a whole run (push a candidate, run the
scenes, write the results, compare) against the fake console."""
import contextlib
import io
import json
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "perf"))
sys.path.insert(0, HERE)

import bench  # noqa: E402
import compare  # noqa: E402
import x7perf  # noqa: E402
from test_x7perf import ConsoleCase, free_port  # noqa: E402


def load_json(path):
    with open(path) as f:
        return json.load(f)


def write(path, text):
    with open(path, "w") as f:
        f.write(text)
    return path


class Scenes(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.TemporaryDirectory()
        self.addCleanup(self.d.cleanup)

    def load(self, text, name="s.toml"):
        return bench.load_scenes(write(os.path.join(self.d.name, name), text))

    def test_example_file_is_valid(self):
        scenes = bench.load_scenes(os.path.join(HERE, "..", "..", "tools", "perf",
                                                "scenes.example.toml"))
        self.assertEqual([s["name"] for s in scenes],
                         ["snes-example-busy", "gba-example", "md-example"])
        self.assertEqual(scenes[0]["frames"], 600)       # from [defaults]
        self.assertEqual(scenes[1]["frames"], 1200)
        self.assertEqual(scenes[2]["counters"], False)
        for s in scenes:
            self.assertTrue(s["content"].startswith("/share/roms/"))
            self.assertIn("EXAMPLE", s["content"])		# placeholders only

    def test_json_too(self):
        s = self.load(json.dumps({"scene": [{"name": "a", "core": "c", "content": "/r"}]}),
                      "s.json")
        self.assertEqual((s[0]["frames"], s[0]["repeat"], s[0]["counters"]), (600, 5, True))

    def test_errors_name_the_scene(self):
        bad = [
            ('[[scene]]\nname="a b"\ncore="c"\ncontent="/r"\n', "name"),
            ('[[scene]]\nname="a"\ncore="c"\ncontent="rel/r"\n', "ON THE CONSOLE"),
            ('[[scene]]\nname="a"\ncore="c"\ncontent="C:\\\\roms\\\\r.sfc"\n', "ON THE CONSOLE"),
            ('[[scene]]\nname="a"\ncore="c"\ncontent="/share/../etc/r"\n', "ON THE CONSOLE"),
            ('[[scene]]\nname="a"\ncore="c"\ncontent="/r"\nframes=5\n', "frames"),
            ('[[scene]]\nname="a"\ncore="c"\ncontent="/r"\nrepeat=21\n', "repeat"),
            ('[[scene]]\nname="a"\ncore="c"\ncontent="/r"\npresent=1\n', "present"),
            ('[[scene]]\nname="a"\ncontent="/r"\n', "needs core"),
            ('[[scene]]\nname="a"\ncore="c"\ncontent="/r"\nframes=0\n', "frames"),
            ('[[scene]]\nname="a"\ncore="c"\ncontent="/r"\nrepeat="x"\n', "repeat"),
            ('[[scene]]\nname="a"\ncore="c"\ncontent="/r"\nstate="d/s"\n', "state"),
            ('[[scene]]\nname="a"\ncore="c"\ncontent="/r"\n'
             '[[scene]]\nname="a"\ncore="c"\ncontent="/r"\n', "twice"),
            ('x = 1\n', "no [[scene]]"),
        ]
        for text, word in bad:
            with self.assertRaises(x7perf.X7PerfError) as cm:
                self.load(text)
            self.assertIn(word, str(cm.exception), text)

    def test_overrides(self):
        so = write(os.path.join(self.d.name, "c.so"), "x")
        ov = bench.parse_overrides(["snes=%s" % so, "one=%s" % so])
        scene = {"name": "one", "core": "snes9x2005", "system": "snes"}
        self.assertEqual(bench.pick_override(scene, ov), so)
        self.assertEqual(bench.pick_override({"name": "two", "core": "snes9x2005",
                                              "system": "snes"}, ov), so)
        self.assertIsNone(bench.pick_override({"name": "two", "core": "gpsp",
                                               "system": "gba"}, ov))
        with self.assertRaises(x7perf.X7PerfError):
            bench.parse_overrides(["nothing"])
        with self.assertRaises(x7perf.X7PerfError):
            bench.parse_overrides(["a=/no/such/file.so"])

    def test_dry_run_needs_no_console(self):
        p = write(os.path.join(self.d.name, "s.toml"),
                  '[[scene]]\nname="a"\ncore="c"\ncontent="/r"\n')
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = bench.main(["--scenes", p, "--dry-run"])
        self.assertEqual(rc, 0)
        self.assertIn("a ", out.getvalue())


class EndToEnd(ConsoleCase):
    all_shells = False

    def setUp(self):
        ConsoleCase.setUp(self)
        self.con.close()		# bench.py opens its own
        self.rom = write(os.path.join(self.work, "rom.bin"), "")
        self.base_core = write(os.path.join(self.work, "base.so"),
                               "FPS=50\nINSTR=4000000\nCYCLES=8000000\n")
        self.cand_core = write(os.path.join(self.work, "cand.so"),
                               "FPS=55\nINSTR=3500000\nCYCLES=7000000\n")
        self.crash_core = write(os.path.join(self.work, "crash.so"), "FAIL=1\n")
        self.nc = free_port()

    def scenes(self, extra=""):
        return write(os.path.join(self.work, "scenes.toml"), """
[defaults]
frames = 300
repeat = 5
[[scene]]
name = "fast"
system = "snes"
core_path = "%(base)s"
content = "%(rom)s"
[[scene]]
name = "slow"
system = "snes"
core_path = "%(base)s"
content = "%(rom)s"
counters = false
%(extra)s
""" % {"base": self.base_core, "rom": self.rom, "extra": extra})

    def run_bench(self, scenes, out, *args):
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            rc = bench.main(["--port", self.fc.port, "--host", "127.0.0.1",
                             "--nc-port", str(self.nc), "--scenes", scenes,
                             "--out", out] + list(args))
        return rc, err.getvalue()

    def test_baseline_then_candidate_then_compare(self):
        sc = self.scenes()
        base, cand = (os.path.join(self.work, n) for n in ("base.json", "cand.json"))
        rc, log = self.run_bench(sc, base)
        self.assertEqual(rc, 0, log)
        rc, log = self.run_bench(sc, cand, "--core-override", "snes=" + self.cand_core)
        self.assertEqual(rc, 0, log)
        b, c = load_json(base), load_json(cand)
        self.assertEqual(b["schema"], 1)
        self.assertEqual(set(b["scenes"]), {"fast", "slow"})
        f = b["scenes"]["fast"]
        self.assertTrue(f["ok"])
        self.assertEqual(len(f["runs"]), 5)
        self.assertAlmostEqual(f["metrics"]["fps"]["median"], 50.0, delta=0.5)
        self.assertAlmostEqual(f["metrics"]["instr"]["median"], 4e6)
        self.assertAlmostEqual(f["metrics"]["ipc"]["median"], 0.5)
        self.assertNotIn("instr", b["scenes"]["slow"]["metrics"])    # counters = false
        self.assertEqual(b["device"], {"clock": 900, "charger": False, "charging": False})
        self.assertEqual(f["baseline"]["frames"], 59)
        # the counters were corrected for the start-up (the fake has a big one)
        self.assertAlmostEqual(f["metrics"]["dmiss"]["median"], 6.0, places=3)
        # the candidate went to the console once, under its hash, and is named in the file
        self.assertIn("candidate", c["scenes"]["fast"])
        self.assertEqual(os.path.dirname(c["scenes"]["fast"]["candidate"]["remote"]),
                         self.fc.bench_dir)
        self.assertTrue(os.path.isfile(c["scenes"]["fast"]["candidate"]["remote"]))
        self.assertEqual(len([n for n in os.listdir(self.fc.bench_dir)]), 1)
        self.assertEqual(c["scenes"]["fast"]["candidate"]["sha256"],
                         x7perf.sha256_file(self.cand_core))
        self.assertEqual(c["scenes"]["fast"]["core_file"],
                         c["scenes"]["slow"]["core_file"])
        self.assertAlmostEqual(c["scenes"]["fast"]["metrics"]["fps"]["median"], 55.0,
                               delta=0.5)
        # and compare.py gives its verdict
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = compare.main([base, cand, "--goal", "fps:+8%", "--max-regress", "2%"])
        self.assertEqual(rc, 0, out.getvalue())
        with contextlib.redirect_stdout(io.StringIO()):
            rc = compare.main([cand, base, "--goal", "fps:+8%"])
        self.assertEqual(rc, 2)		# the other way round is a regression

    def test_one_failing_scene_does_not_stop_the_others(self):
        extra = ('[[scene]]\nname = "crash"\ncore_path = "%s"\ncontent = "%s"\n' %
                 (self.crash_core, self.rom))
        extra += ('[[scene]]\nname = "norom"\ncore_path = "%s"\ncontent = "/no/such/rom"\n' %
                  self.base_core)
        extra += '[[scene]]\nname = "after"\ncore_path = "%s"\ncontent = "%s"\n' % (
            self.base_core, self.rom)
        out = os.path.join(self.work, "r.json")
        rc, log = self.run_bench(self.scenes(extra), out)
        self.assertEqual(rc, 1, log)
        r = load_json(out)["scenes"]
        self.assertFalse(r["crash"]["ok"])
        self.assertIn("core crashed", r["crash"]["error"])
        self.assertFalse(r["norom"]["ok"])
        self.assertIn("content not found on the console", r["norom"]["error"])
        self.assertTrue(r["after"]["ok"])

    def test_only(self):
        out = os.path.join(self.work, "r.json")
        rc, log = self.run_bench(self.scenes(), out, "--only", "^fast$")
        self.assertEqual(rc, 0, log)
        self.assertEqual(list(load_json(out)["scenes"]), ["fast"])


if __name__ == "__main__":
    unittest.main()
