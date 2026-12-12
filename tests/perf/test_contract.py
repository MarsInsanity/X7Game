# SPDX-License-Identifier: GPL-3.0-or-later
"""The contract with the console's side: the REAL x7-bench script (the
overlay's, run by sh on this PC with a stub RetroArch and perfstat, as
tests/bench does) and x7perf/bench.py reading what it prints. If the
console's script changes its lines, this is where it shows."""
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "perf"))

import bench  # noqa: E402
import x7perf  # noqa: E402
import x7stats  # noqa: E402

BENCH = os.path.join(REPO, "br2-external", "board", "r36sx", "overlay", "usr", "bin", "x7-bench")
TOOLS = ("awk cat cp cut df grep head kill ln mkdir mktemp mv pidof printf rm rmdir sed "
         "setsid sha256sum sleep tail timeout tr wc").split()

RA = """#!/bin/sh
# a RetroArch stand-in that prints the timing line the real patch prints
T=%(t)s
N=
while [ $# -gt 0 ]; do
	case "$1" in --max-frames) N=$2; shift ;; esac
	shift
done
n=$(cat $T/count 2>/dev/null || echo 0); n=$((n + 1)); echo $n > $T/count
test "$(cat $T/failrun 2>/dev/null)" = "$n" && { echo boom >&2; exit 1; }
sec=$(sed -n "${n}p" $T/seconds.list 2>/dev/null); test -z "$sec" && sec=10
echo "[X7 bench] frames=$((N - 1)) seconds=$sec cpu=$sec" >&2
"""

PERFSTAT = """#!/bin/sh
OUT=; while [ $# -gt 0 ]; do
	case "$1" in -o) OUT=$2; shift ;; --best-effort) ;; --) shift; break ;; esac
	shift
done
fr=; prev=; for a in "$@"; do test "$prev" = --max-frames && fr=$a; prev=$a; done
"$@"; rc=$?
cy=$((1000000 + fr * 50000)); in=$((500000 + fr * 25000)); dm=$((2000 + fr * 100))
printf '{"tool":"x7-perfstat","version":1,"command":"x","exit":0,"counters":{"cycles":%s,"instructions":%s,"l1d_miss":%s},"counter_detail":{},"notes":[]}\\n' $cy $in $dm > "$OUT"
exit $rc
"""


@unittest.skipUnless(os.path.isfile(BENCH), "no x7-bench script in the overlay")
class RealBench(unittest.TestCase):
    def setUp(self):
        self.t = tempfile.mkdtemp(prefix="x7perf-contract.")
        t = self.t
        for d in ("bench", "run", "sys/retroarch", "tmp", "bin"):
            os.makedirs(os.path.join(t, d))
        for tool in TOOLS:
            p = shutil.which(tool)
            if p:
                os.symlink(p, os.path.join(t, "bin", tool))
        for name, text in (("core.so", "core"), ("rom.bin", "rom")):
            with open(os.path.join(t, "bench", name), "w") as f:
                f.write(text)
        with open(os.path.join(t, "sys", "retroarch", "retroarch-core-options.cfg"), "w") as f:
            f.write("x=1\n")
        for name, text in (("ra", RA % {"t": t}), ("perfstat", PERFSTAT)):
            p = os.path.join(t, name)
            with open(p, "w") as f:
                f.write(text)
            os.chmod(p, os.stat(p).st_mode | stat.S_IXUSR)
        with open(os.path.join(t, "seconds.list"), "w") as f:
            f.write("1.0\n2.0\n4.0\n")

    def tearDown(self):
        shutil.rmtree(self.t, ignore_errors=True)

    def bench(self, *args):
        t = self.t
        env = {"PATH": os.path.join(t, "bin"), "HOME": t, "X7_BENCH_DIR": t + "/bench",
               "X7_BENCH_ALT": t + "/alt", "X7_BENCH_RA": t + "/ra",
               "X7_BENCH_PERFSTAT": t + "/perfstat", "X7_BENCH_RUN": t + "/run",
               "X7_BENCH_SYS": t + "/sys", "X7_BENCH_TMP": t + "/tmp",
               "X7_BENCH_BIND": "127.0.0.1", "X7_BENCH_BIOS": t}
        p = subprocess.run([shutil.which("sh"), BENCH] + list(args), env=env, capture_output=True,
                           text=True, timeout=120)
        return p.returncode, p.stdout

    def test_a_run_with_counters(self):
        rc, out = self.bench("--core", "core.so", "--content", "rom.bin", "--frames", "300",
                             "--repeat", "3", "--counters")
        self.assertEqual(rc, 0, out)
        res = x7perf.parse_bench_output(out)
        self.assertEqual(len(res.runs), 3, out)
        self.assertEqual(res.failed, [])
        self.assertIsNotNone(res.baseline, out)
        self.assertEqual(res.baseline["frames"], 59)
        self.assertEqual(res.runs[0]["frames"], 299)
        # (the baseline run took the first of the stub's times: 1 s)
        self.assertAlmostEqual(res.runs[0]["fps"], 299 / 2.0, places=1)
        self.assertIsNotNone(res.summary)
        self.assertIn("system", res.summary)
        # bench.py's numbers: the start-up is subtracted: 25000 instructions a frame
        rec = bench.summarise({"frames": 300}, res)
        m = rec["metrics"]
        self.assertAlmostEqual(m["fps"]["median"], 299 / 4.0, places=1)
        self.assertAlmostEqual(m["instr"]["median"], 25000.0, places=3)
        self.assertAlmostEqual(m["cycles"]["median"], 50000.0, places=3)
        self.assertAlmostEqual(m["ipc"]["median"], 0.5, places=4)
        self.assertAlmostEqual(m["dmiss"]["median"], 4.0, places=3)      # 100 per 25000 instr
        # the device's own per-frame figure agrees
        self.assertAlmostEqual(res.summary["counters_per_frame"]["instructions"], 25000.0,
                               places=0)
        self.assertEqual(x7stats.device_facts(res.summary).get("clock"),
                         res.summary["system"]["nzclk_mhz"]
                         if res.summary["system"].get("nzclk_mhz") is not None else None)

    def test_without_counters(self):
        rc, out = self.bench("--core", "core.so", "--content", "rom.bin", "--frames", "100",
                             "--repeat", "2")
        self.assertEqual(rc, 0, out)
        res = x7perf.parse_bench_output(out)
        self.assertEqual(len(res.runs), 2)
        self.assertIsNone(res.baseline)
        self.assertNotIn("counters", res.runs[0])

    def test_a_failed_run(self):
        with open(os.path.join(self.t, "failrun"), "w") as f:
            f.write("2\n")
        rc, out = self.bench("--core", "core.so", "--content", "rom.bin", "--frames", "100",
                             "--repeat", "3")
        self.assertEqual(rc, 0, out)
        res = x7perf.parse_bench_output(out)
        self.assertEqual([r["run"] for r in res.runs], [1, 3])
        self.assertEqual([r["run"] for r in res.failed], [2])
        self.assertIn("retroarch failed", res.failed[0]["error"])
        self.assertEqual(res.summary["failed"], 1)

    def test_errors(self):
        rc, out = self.bench("--core", "nope.so", "--content", "rom.bin")
        self.assertEqual(rc, 1)
        res = x7perf.parse_bench_output(out)
        self.assertEqual(res.runs, [])
        self.assertIn("core not found", res.error)


if __name__ == "__main__":
    unittest.main()
