#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
x7fcmp.py - compare a committed .x7f glyph table with a fresh bake.

    python3 tools/i18n/x7fcmp.py COMMITTED.x7f BAKED.x7f

Every glyph the fresh bake has (each size, each code point) must be in the
committed table with the same metrics and the same coverage bytes: a
missing one would be drawn as '?', a different one is not what the pinned
font gives. Glyphs only the committed table has (a translation dropped the
character since) are harmless: they are listed, and only re-baking drops
them. The sizes and their ascent/descent must agree. Exit 1 on a
difference, 0 otherwise (extra glyphs included).
"""
import struct
import sys


def load(path):
    d = open(path, 'rb').read()
    if d[:4] != b'X7F1':
        sys.exit('%s: not an .x7f table' % path)
    n = struct.unpack_from('<H', d, 4)[0]
    out = {}
    for i in range(n):
        size, asc, desc, _, count, cps_off, g_off, a_off, _alen = \
            struct.unpack_from('<BBBBIIIII', d, 8 + 24 * i)
        cps = struct.unpack_from('<%dI' % count, d, cps_off)
        glyphs = {}
        for j, cp in enumerate(cps):
            off, w, h, xo, yo, adv = struct.unpack_from(
                '<IBBbbH', d, g_off + 12 * j)
            alpha = d[a_off + off:a_off + off + w * h]
            glyphs[cp] = (w, h, xo, yo, adv, alpha)
        out[size] = ((asc, desc), glyphs)
    return out


def main(argv):
    if len(argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    have, want = load(argv[0]), load(argv[1])
    bad = 0
    if sorted(have) != sorted(want):
        print('sizes differ: committed %s, baked %s' % (sorted(have),
                                                        sorted(want)))
        return 1
    extra = set()
    for size in sorted(want):
        (hm, hg), (wm, wg) = have[size], want[size]
        if hm != wm:
            print('size %d: ascent/descent %s, baked %s' % (size, hm, wm))
            bad = 1
        missing = sorted(cp for cp in wg if cp not in hg)
        differ = sorted(cp for cp in wg if cp in hg and hg[cp] != wg[cp])
        if missing:
            print('size %d: %d glyphs missing: %s' % (
                size, len(missing), ''.join(chr(c) for c in missing[:40])))
            bad = 1
        if differ:
            print('size %d: %d glyphs differ: %s' % (
                size, len(differ), ''.join(chr(c) for c in differ[:40])))
            bad = 1
        extra |= set(hg) - set(wg)
    if extra:
        print('note: %d glyphs no translation uses any more (%s): harmless; '
              'baking again drops them' % (
                  len(extra), ''.join(chr(c) for c in sorted(extra)[:40])))
    return bad


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
