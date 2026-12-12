# SPDX-License-Identifier: GPL-3.0-or-later
"""qemu_count.py with a fake qemu (this PC's qemu-user-static has no plugin
support, so the real thing cannot be run here)."""
import contextlib
import io
import json
import os
import shutil
import stat
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "perf"))

import qemu_count  # noqa: E402

FAKE = """#!/bin/sh
# a qemu-mipsel stand-in: -h lists -plugin (unless NOPLUGIN), a run prints
# libinsn's lines: 5000 start-up instructions and 700 a frame
if [ "$1" = -h ]; then
	echo "-L path  QEMU_LD_PREFIX"
	[ -e "$FAKE_DIR/noplugin" ] || echo "-plugin file  load a plugin"
	exit 0
fi
frames=; cfg=; state=
while [ $# -gt 0 ]; do
	case "$1" in --max-frames) frames=$2; shift ;; --config) cfg=$2; shift ;;
	--entryslot) state=$2; shift ;; esac
	shift
done
[ -e "$FAKE_DIR/broken" ] && { echo "boom" >&2; exit 1; }
grep -q 'video_driver = "null"' "$cfg" || exit 7
echo "state=$state" >> "$FAKE_DIR/calls"
n=$((5000 + frames * 700))
echo "cpu 0 insns: $n" >&2
[ -e "$FAKE_DIR/nototal" ] || echo "total insns: $n" >&2
"""


def touch(path):
    with open(path, "w"):
        pass


class QemuCount(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp(prefix="x7perf-qemu.")
        os.environ["FAKE_DIR"] = self.d
        self.qemu = os.path.join(self.d, "qemu-mipsel")
        with open(self.qemu, "w") as f:
            f.write(FAKE)
        os.chmod(self.qemu, os.stat(self.qemu).st_mode | stat.S_IXUSR)
        for n in ("libinsn.so", "retroarch", "core.so", "rom.bin", "rom.state"):
            touch(os.path.join(self.d, n))
        os.makedirs(os.path.join(self.d, "sysroot"))

    def tearDown(self):
        os.environ.pop("FAKE_DIR", None)
        shutil.rmtree(self.d, ignore_errors=True)

    def run_main(self, *extra):
        d = self.d
        argv = ["--qemu", self.qemu, "--plugin", d + "/libinsn.so", "--retroarch",
                d + "/retroarch", "--sysroot", d + "/sysroot", "--core", d + "/core.so",
                "--content", d + "/rom.bin", "--json"] + list(extra)
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = qemu_count.main(argv)
        return rc, out.getvalue(), err.getvalue()

    def test_parse(self):
        self.assertEqual(qemu_count.parse_insns("cpu 0 insns: 5\ntotal insns: 5\n"), 5)
        self.assertEqual(qemu_count.parse_insns("cpu 0 insns: 5\ncpu 1 insns: 7\n"), 12)
        self.assertIsNone(qemu_count.parse_insns("nothing"))

    def test_per_frame_without_the_startup(self):
        rc, out, err = self.run_main()
        self.assertEqual(rc, 0, err)
        r = json.loads(out)
        self.assertEqual(r["instructions_per_frame"], 700.0)
        self.assertEqual(r["startup_instructions"], 5000.0)
        self.assertEqual(r["frames"], [30, 90])
        self.assertIn("pre-filter", r["note"])

    def test_frames_and_state(self):
        rc, out, err = self.run_main("--frames", "10,20", "--state", self.d + "/rom.state")
        self.assertEqual(rc, 0, err)
        self.assertEqual(json.loads(out)["frames"], [10, 20])
        with open(os.path.join(self.d, "calls")) as f:
            calls = f.read().split()
        self.assertEqual(calls,
                         ["state=0", "state=0"])

    def test_sum_of_cpus_when_there_is_no_total(self):
        touch(os.path.join(self.d, "nototal"))
        rc, out, err = self.run_main()
        self.assertEqual(rc, 0, err)
        self.assertEqual(json.loads(out)["instructions_per_frame"], 700.0)

    def test_a_qemu_without_plugins_says_so(self):
        touch(os.path.join(self.d, "noplugin"))
        rc, out, err = self.run_main()
        self.assertEqual(rc, 3)
        self.assertIn("no -plugin option", err)

    def test_errors(self):
        self.assertEqual(self.run_main("--frames", "90,30")[0], 3)
        self.assertEqual(self.run_main("--frames", "x")[0], 3)
        touch(os.path.join(self.d, "broken"))
        rc, _, err = self.run_main()
        self.assertEqual(rc, 3)
        self.assertIn("no instruction count", err)
        rc, _, err = qemu_count_main_missing(self)
        self.assertEqual(rc, 3)


def qemu_count_main_missing(t):
    err = io.StringIO()
    with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
        rc = qemu_count.main(["--qemu", "/nonexistent/qemu", "--retroarch", "x",
                              "--sysroot", "x", "--core", "x", "--content", "x"])
    return rc, "", err.getvalue()


if __name__ == "__main__":
    unittest.main()
