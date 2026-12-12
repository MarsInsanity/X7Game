#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""qemu_count.py - instructions per frame of a core, counted by qemu-user's
TCG plugin (libinsn), on the PC: a FAST PRE-FILTER for a tuning loop, not the
score. A change that does not lower the instruction count is rarely worth a
trip to the console, and this answers in seconds without it. But it counts
instructions only: not cycles, cache or branch misses, not the 74K's
pipeline, and a core's "cost" on the console is often memory, not
instructions. The score is always bench.py on the console.

It runs the console's own MIPS RetroArch (from a Buildroot output) under
qemu-mipsel with the null drivers, twice with different --max-frames, and
divides the difference of the plugin's totals by the difference of the frames
(which removes the start-up).

  qemu_count.py --retroarch OUT/target/usr/bin/retroarch --sysroot OUT/target \\
      --core build/snes9x2005_libretro.so --content /path/to/rom.sfc \\
      [--state rom.state] [--frames 30,90] [--plugin /path/libinsn.so] [--json]

Needs a qemu-mipsel WITH plugin support (`qemu-mipsel -h` lists -plugin):
Debian/Ubuntu's `qemu-user-static` is built without it (checked with 8.2.2);
the dynamic `qemu-user` package or a qemu built with --enable-plugins has it,
and libinsn.so is in its source tree (tests/plugin/ or contrib/plugins/; the
plugin directory of the distribution package, when it ships them). Exit
status: 0 counted, 1 the run failed, 3 no usable qemu/plugin or bad input.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

CONFIG = """# made by qemu_count.py: headless, nothing saved
video_driver = "null"
audio_driver = "null"
audio_enable = "false"
audio_sync = "false"
input_driver = "null"
input_joypad_driver = "null"
menu_driver = "rgui"
midi_driver = "null"
video_vsync = "false"
video_threaded = "false"
fastforward_ratio = "0.000000"
rewind_enable = "false"
config_save_on_exit = "false"
savestate_auto_load = "false"
savestate_auto_save = "false"
history_list_enable = "false"
log_to_file = "false"
stdin_cmd_enable = "false"
network_cmd_enable = "false"
core_info_cache_enable = "false"
savefile_directory = "%(d)s/saves"
savestate_directory = "%(d)s/states"
screenshot_directory = "%(d)s/shots"
cache_directory = "%(d)s/cache"
system_directory = "%(d)s/system"
"""


class QemuError(Exception):
    pass


def supports_plugins(qemu):
    try:
        p = subprocess.run([qemu, "-h"], capture_output=True, text=True, timeout=30)
    except (OSError, subprocess.SubprocessError) as e:
        raise QemuError("cannot run %s: %s" % (qemu, e))
    return "-plugin" in (p.stdout + p.stderr)


def parse_insns(text):
    """The instruction total in libinsn's output: "total insns: N", else the
    sum of its "cpu K insns: N" lines; None when there is none."""
    m = re.findall(r"^total insns:\s*(\d+)\s*$", text, re.M)
    if m:
        return int(m[-1])
    cpus = re.findall(r"^cpu \d+ insns:\s*(\d+)\s*$", text, re.M)
    return sum(int(c) for c in cpus) if cpus else None


def build_command(args, frames, workdir, state_arg):
    cmd = [args.qemu, "-L", args.sysroot, "-plugin", args.plugin, "-d", "plugin",
           args.retroarch, "--config", os.path.join(workdir, "retroarch.cfg"),
           "--max-frames", str(frames)]
    cmd += state_arg
    cmd += ["-L", args.core, args.content]
    return cmd


def count_once(args, frames, workdir, state_arg):
    cmd = build_command(args, frames, workdir, state_arg)
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=args.timeout)
    except subprocess.TimeoutExpired:
        raise QemuError("no end after %d s (--timeout) with %d frames" % (args.timeout, frames))
    n = parse_insns(p.stderr + p.stdout)
    if n is None:
        raise QemuError("the plugin printed no instruction count (exit status %d): %s" %
                        (p.returncode, (p.stderr or p.stdout).strip()[-300:]))
    return n


def measure(args):
    if not shutil.which(args.qemu) and not os.path.isfile(args.qemu):
        raise QemuError("no %s: install qemu-user (not -static) or pass --qemu" % args.qemu)
    if not supports_plugins(args.qemu):
        raise QemuError("%s has no -plugin option (Debian/Ubuntu's qemu-user-static is "
                        "built without plugins): use the dynamic qemu-user package or a "
                        "qemu built with --enable-plugins" % args.qemu)
    for what, path in (("--plugin", args.plugin), ("--retroarch", args.retroarch),
                       ("--core", args.core), ("--content", args.content),
                       ("--sysroot", args.sysroot)):
        if not path or not os.path.exists(path):
            raise QemuError("%s: no such file or directory: %s" % (what, path))
    try:
        lo, hi = (int(x) for x in args.frames.split(","))
        if not 1 <= lo < hi:
            raise ValueError
    except ValueError:
        raise QemuError("--frames wants two numbers, A,B with 1 <= A < B (e.g. 30,90)")
    work = tempfile.mkdtemp(prefix="x7-qemu-count.")
    try:
        for d in ("saves", "states", "shots", "cache", "system"):
            os.makedirs(os.path.join(work, d))
        with open(os.path.join(work, "retroarch.cfg"), "w") as f:
            f.write(CONFIG % {"d": work})
        state_arg = []
        if args.state:
            base = os.path.splitext(os.path.basename(args.content))[0]
            os.symlink(os.path.abspath(args.state), os.path.join(work, "states", base + ".state"))
            state_arg = ["--entryslot", "0"]
        a = count_once(args, lo, work, state_arg)
        b = count_once(args, hi, work, state_arg)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    if b <= a:
        raise QemuError("%d frames cost no more instructions than %d (%d vs %d)" %
                        (hi, lo, b, a))
    return {"instructions_per_frame": (b - a) / float(hi - lo), "frames": [lo, hi],
            "totals": [a, b], "startup_instructions": a - lo * (b - a) / float(hi - lo),
            "note": "a pre-filter: instructions only, not cycles or misses; the score is "
                    "bench.py on the console"}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--qemu", default="qemu-mipsel")
    ap.add_argument("--plugin", default=os.environ.get("X7_QEMU_PLUGIN"),
                    help="libinsn.so (default $X7_QEMU_PLUGIN)")
    ap.add_argument("--retroarch", required=True, help="the MIPS RetroArch of a Buildroot "
                    "output (output/target/usr/bin/retroarch)")
    ap.add_argument("--sysroot", required=True, help="its root file system (output/target)")
    ap.add_argument("--core", required=True)
    ap.add_argument("--content", required=True)
    ap.add_argument("--state")
    ap.add_argument("--frames", default="30,90")
    ap.add_argument("--timeout", type=int, default=900)
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(argv)
    try:
        r = measure(args)
    except QemuError as e:
        sys.stderr.write("qemu_count: %s\n" % e)
        return 3
    if args.json:
        print(json.dumps(r, indent=1))
    else:
        print("%.0f instructions per frame (start-up %.0f; a pre-filter, not the score)" %
              (r["instructions_per_frame"], r["startup_instructions"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
