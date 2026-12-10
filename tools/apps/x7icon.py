# SPDX-License-Identifier: GPL-3.0-or-later
"""
x7icon.py - X7 Game's two app icon formats, read and written with the
Python standard library alone (docs/APP-PLATFORM.md 1.3).

    icon.x7i  the themed icon: a one-colour mask the console tints with the
              theme's accent on a surface square
        "X7I1"                 4 bytes, the magic
        width, height          2 x u16, little-endian
        coverage               width * height bytes, row by row from the
                               top left: 0 nothing .. 255 fully covered
    icon.x7c  the full-colour icon, drawn as it is
        "X7C1"                 4 bytes
        width, height          2 x u16, little-endian
        pixels                 width * height x u16 little-endian RGB565
                               (5 bits red, 6 green, 5 blue), row by row

Sizes: square, 32, 48 or 64 px for an app icon (the tile draws 64, a list
row 48, a Settings row 32). The console's reader (x7ui's `image` command)
takes anything from 1x1 to 640x480 and ignores bytes after the pixels;
a file shorter than its pixels is refused.

    python3 tools/apps/x7icon.py FILE...     says what each file holds
"""
import struct
import sys

MASK_MAGIC = b'X7I1'
COLOUR_MAGIC = b'X7C1'
ICON_SIZES = (32, 48, 64)
MAX_W, MAX_H = 640, 480


class IconError(ValueError):
    pass


def to565(r, g, b):
    """24-bit colour to RGB565, rounded to the nearest step."""
    return ((r * 31 + 127) // 255) << 11 | ((g * 63 + 127) // 255) << 5 | \
        ((b * 31 + 127) // 255)


def from565(v):
    """RGB565 to 24-bit, the way the console's snapshots expand it."""
    r, g, b = v >> 11 & 31, v >> 5 & 63, v & 31
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def _check_size(w, h):
    if not (1 <= w <= MAX_W and 1 <= h <= MAX_H):
        raise IconError('size %dx%d: 1x1 to %dx%d' % (w, h, MAX_W, MAX_H))


def encode_mask(w, h, coverage):
    """The bytes of an .x7i: coverage is w*h values 0..255."""
    _check_size(w, h)
    if len(coverage) != w * h:
        raise IconError('%d coverage values for %dx%d' % (len(coverage), w, h))
    return MASK_MAGIC + struct.pack('<HH', w, h) + bytes(coverage)


def encode_colour(w, h, pixels):
    """The bytes of an .x7c: pixels is w*h RGB565 values."""
    _check_size(w, h)
    if len(pixels) != w * h:
        raise IconError('%d pixels for %dx%d' % (len(pixels), w, h))
    return COLOUR_MAGIC + struct.pack('<HH', w, h) + \
        struct.pack('<%dH' % len(pixels), *pixels)


def decode(data):
    """('mask', w, h, [coverage]) or ('colour', w, h, [rgb565]): the
    console's reader's rules."""
    if len(data) < 8:
        raise IconError('shorter than its header')
    magic = data[:4]
    w, h = struct.unpack('<HH', data[4:8])
    _check_size(w, h)
    n = w * h
    if magic == MASK_MAGIC:
        if len(data) < 8 + n:
            raise IconError('cut short: %d of %d pixels' % (len(data) - 8, n))
        return 'mask', w, h, list(data[8:8 + n])
    if magic == COLOUR_MAGIC:
        if len(data) < 8 + 2 * n:
            raise IconError('cut short: %d of %d pixels' %
                            ((len(data) - 8) // 2, n))
        return 'colour', w, h, list(struct.unpack('<%dH' % n,
                                                  data[8:8 + 2 * n]))
    raise IconError('not an X7 Game icon (magic %r)' % magic)


def read(path):
    with open(path, 'rb') as f:
        return decode(f.read())


def write(path, data):
    with open(path, 'wb') as f:
        f.write(data)


def describe(path):
    kind, w, h, px = read(path)
    note = '' if w == h and w in ICON_SIZES else \
        ' (an app icon is square, 32, 48 or 64 px)'
    if kind == 'mask':
        covered = sum(1 for v in px if v)
        return '%s: themed mask %dx%d, %d%% covered%s' % (
            path, w, h, 100 * covered // len(px), note)
    return '%s: full colour %dx%d%s' % (path, w, h, note)


def main(argv):
    if not argv:
        raise SystemExit(__doc__)
    bad = 0
    for p in argv:
        try:
            print(describe(p))
        except (OSError, IconError) as e:
            print('%s: %s' % (p, e))
            bad = 1
    return bad


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
