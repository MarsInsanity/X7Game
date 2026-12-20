#!/usr/bin/env python3
"""Compare cputest.exe results between RAM dumps (x7lr X7_LR_RAM_DUMP).

    cpucheck.py [--gpu] REFERENCE.bin OTHER.bin [OTHER.bin ...]

--gpu: the dumps come from gputest.exe (same layout: phases of 128
64x64-pixel VRAM tile hashes); differences are named by phase and tile.

The test leaves RES[0] = 'DONE', RES[1] = count and the results from RES[2]
at PS1 address 0x801E0000; each section starts with 0x5EC700nn. Prints
every difference with its section and its index inside the section, and
exits 1 if any dump differs from the reference or did not finish.
"""
import struct
import sys

BASE = 0x1E0000
SECTIONS = {
    1: "ALU, register-register", 2: "ALU, immediates and shifts",
    3: "multiply/divide", 4: "loads (incl. lwl/lwr)", 5: "stores (incl. swl/swr)",
    6: "RAM mirrors and segments", 7: "scratchpad", 8: "branches and calls",
    9: "GTE", 10: "self-modifying code", 11: "BIOS syscalls", 12: "jr delay-slot loads",
    13: "HW register through a LUI'd base", 14: "plain HW registers",
    15: "GPU status through a LUI'd base", 0xff: "end",
}


def results(path):
    d = open(path, "rb").read()
    done, n = struct.unpack_from("<2I", d, BASE)
    if done != 0x454E4F44:
        return None
    return list(struct.unpack_from("<%dI" % n, d, BASE + 8))


GPU = False


def label(res, i):
    sec, start = 0, 0
    for k in range(i, -1, -1):
        if res[k] & 0xFFFFFF00 == 0x5EC70000:
            sec, start = res[k] & 0xFF, k
            break
    n = i - start - 1
    if GPU:
        return "phase %d, tile x=%d y=%d" % (sec, n % 16 * 64, n // 16 * 64)
    return "%s #%d" % (SECTIONS.get(sec, "section %d" % sec), n)


def main():
    global GPU
    args = sys.argv[1:]
    if args and args[0] == "--gpu":
        GPU = True
        args = args[1:]
    ref = results(args[0])
    if ref is None:
        raise SystemExit("%s: the test did not finish" % args[0])
    bad = False
    for path in args[1:]:
        got = results(path)
        if got is None:
            print("%s: the test did not finish" % path)
            bad = True
            continue
        diffs = [i for i in range(min(len(ref), len(got))) if ref[i] != got[i]]
        if len(ref) != len(got):
            print("%s: %d results, reference has %d" % (path, len(got), len(ref)))
            bad = True
        print("%s: %d results, %d differ" % (path, len(got), len(diffs)))
        for i in diffs[:40]:
            print("   %-36s want %08x got %08x" % (label(ref, i), ref[i], got[i]))
        bad |= bool(diffs)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
