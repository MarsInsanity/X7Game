#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
xucheck.py - pixel checks on x7ui's snapshots (stdlib only).

    xucheck.py SHOT.ppm X,Y=RRGGBB [X,Y=RRGGBB ...] [X,Y!=RRGGBB ...]

The expected colours are given as the 24-bit colours the code names
(RGB(0x4F, 0x43, 0xAE) -> 4F43AE); they are put through the screen's
RGB565 the way the snapshot writer expands them, so the comparison is
exact. Exits 1 and says which pixel differs.
"""
import sys


def ppm(path):
    with open(path, 'rb') as f:
        data = f.read()
    parts = data.split(b'\n', 3)
    if parts[0] != b'P6':
        raise SystemExit('%s: not a P6 file' % path)
    w, h = map(int, parts[1].split())
    return w, h, parts[3]


def as565(rgb):
    r, g, b = rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255
    r, g, b = r >> 3, g >> 2, b >> 3
    return ((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    w, h, pix = ppm(sys.argv[1])
    bad = 0
    for spec in sys.argv[2:]:
        neg = '!=' in spec
        pos, col = spec.split('!=' if neg else '=')
        x, y = map(int, pos.split(','))
        want = as565(int(col, 16))
        o = (y * w + x) * 3
        got = tuple(pix[o:o + 3])
        if (got == want) == neg:
            print('%s: pixel %d,%d is %02X%02X%02X, %s %02X%02X%02X' % (
                sys.argv[1], x, y, got[0], got[1], got[2],
                'must not be' if neg else 'wanted', *want))
            bad = 1
    sys.exit(bad)


if __name__ == '__main__':
    main()
