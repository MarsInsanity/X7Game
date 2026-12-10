# SPDX-License-Identifier: GPL-3.0-or-later
"""
ttfcmap.py - the code points a TrueType/OpenType font has glyphs for, read
from its 'cmap' table (formats 4 and 12) with the standard library only.
mkfont.py and tools/i18n/mkfont_cjk.py bake only what this says the font
has: a code point outside it would come out as the font's empty box.
"""
import struct


def code_points(path):
    """The set of code points mapped to a glyph other than .notdef."""
    with open(path, 'rb') as f:
        data = f.read()
    ntables = struct.unpack_from('>H', data, 4)[0]
    cmap = None
    for i in range(ntables):
        tag, _, off, _ = struct.unpack_from('>4sIII', data, 12 + 16 * i)
        if tag == b'cmap':
            cmap = off
    if cmap is None:
        raise ValueError('%s: no cmap table' % path)
    nsub = struct.unpack_from('>H', data, cmap + 2)[0]
    subs = []
    for i in range(nsub):
        pid, eid, off = struct.unpack_from('>HHI', data, cmap + 4 + 8 * i)
        fmt = struct.unpack_from('>H', data, cmap + off)[0]
        subs.append((pid, eid, fmt, cmap + off))
    # the widest Unicode subtable: format 12 (full repertoire), else 4
    subs.sort(key=lambda s: (s[2] != 12, s[2] != 4))
    for pid, eid, fmt, at in subs:
        if pid not in (0, 3) or fmt not in (4, 12):
            continue
        return _fmt12(data, at) if fmt == 12 else _fmt4(data, at)
    raise ValueError('%s: no Unicode cmap (format 4 or 12)' % path)


def _fmt4(data, at):
    segx2 = struct.unpack_from('>H', data, at + 6)[0]
    n = segx2 // 2
    ends = struct.unpack_from('>%dH' % n, data, at + 14)
    starts = struct.unpack_from('>%dH' % n, data, at + 16 + segx2)
    deltas = struct.unpack_from('>%dh' % n, data, at + 16 + 2 * segx2)
    ro_at = at + 16 + 3 * segx2
    ros = struct.unpack_from('>%dH' % n, data, ro_at)
    cps = set()
    for i in range(n):
        for c in range(starts[i], ends[i] + 1):
            if c == 0xFFFF:
                continue
            if ros[i] == 0:
                g = (c + deltas[i]) & 0xFFFF
            else:
                p = ro_at + 2 * i + ros[i] + 2 * (c - starts[i])
                g = struct.unpack_from('>H', data, p)[0]
                if g:
                    g = (g + deltas[i]) & 0xFFFF
            if g:
                cps.add(c)
    return cps


def _fmt12(data, at):
    ngroups = struct.unpack_from('>I', data, at + 12)[0]
    cps = set()
    for i in range(ngroups):
        s, e, g = struct.unpack_from('>III', data, at + 16 + 12 * i)
        for c in range(s, e + 1):
            if g + (c - s):
                cps.add(c)
    return cps
