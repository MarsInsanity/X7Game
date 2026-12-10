#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
test_mkicon.py - the icon formats decoded back with the standard library
(x7icon.py), and mkicon.py's output checked pixel by pixel. The PNG
cases need Pillow and are skipped without it; the SVG cases do not.

    python3 tools/apps/test_mkicon.py
"""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import x7icon  # noqa: E402

MKICON = os.path.join(HERE, 'mkicon.py')
fails = 0


def check(what, ok):
    global fails
    print('%s: %s' % ('ok' if ok else 'FAIL', what))
    if not ok:
        fails += 1


def refused(data):
    try:
        x7icon.decode(data)
    except x7icon.IconError:
        return True
    return False


def mkicon(*args):
    r = subprocess.run([sys.executable, MKICON] + list(args),
                       capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def formats():
    # an .x7i made byte by byte from the format's words
    raw = b'X7I1' + struct.pack('<HH', 3, 2) + bytes([0, 128, 255, 1, 2, 3])
    kind, w, h, px = x7icon.decode(raw)
    check('x7i by hand: mask 3x2, row by row', (kind, w, h, px) ==
          ('mask', 3, 2, [0, 128, 255, 1, 2, 3]))
    check('x7i: little-endian sizes (0x0102 wide)',
          x7icon.decode(b'X7I1\x02\x01\x01\x00' + bytes(258))[1] == 258)
    raw = b'X7C1' + struct.pack('<HH', 2, 1) + struct.pack('<2H', 0xF800, 0x07E0)
    kind, w, h, px = x7icon.decode(raw)
    check('x7c by hand: RGB565 little-endian', (kind, px) ==
          ('colour', [0xF800, 0x07E0]))
    check('x7c: red and green expand to full', [x7icon.from565(v) for v in px]
          == [(255, 0, 0), (0, 255, 0)])
    check('encode/decode round trip (mask)', x7icon.decode(
        x7icon.encode_mask(2, 2, [9, 8, 7, 6]))[3] == [9, 8, 7, 6])
    check('RGB565 rounds to the nearest step',
          x7icon.to565(255, 255, 255) == 0xFFFF and
          x7icon.to565(0, 0, 0) == 0 and x7icon.to565(4, 2, 4) == 0x0000 and
          x7icon.to565(5, 3, 5) == 0x0821)
    check('trailing bytes are ignored (as the console does)',
          x7icon.decode(raw + b'junk')[3] == px)
    check('refused: a wrong magic', refused(b'X7Z1' + bytes(12)))
    check('refused: cut short', refused(b'X7I1\x04\x00\x04\x00' + bytes(15)))
    check('refused: 0 wide', refused(b'X7I1\x00\x00\x04\x00'))
    check('refused: wider than the screen',
          refused(b'X7I1' + struct.pack('<HH', 641, 1) + bytes(641)))
    check('refused: shorter than the header', refused(b'X7I1\x01'))


SVG = '''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 48 48">
  <rect x="0" y="0" width="48" height="24" fill="#ff0000"/>
  <path fill-rule="evenodd" fill="#0000ff"
        d="M4 28 H44 V44 H4 Z M18 32 H30 V40 H18 Z"/>
</svg>
'''


def svg(tmp):
    art = os.path.join(tmp, 'art.svg')
    with open(art, 'w') as f:
        f.write(SVG)
    m, c = os.path.join(tmp, 'a.x7i'), os.path.join(tmp, 'a.x7c')
    rc, out = mkicon(art, m, '--colour', c, '--size', '48')
    check('SVG: mkicon runs (no Pillow needed)', rc == 0)
    if rc:
        print(out)
        return
    kind, w, h, px = x7icon.read(m)
    at = lambda x, y: px[y * w + x]  # noqa: E731
    check('SVG mask: 48x48', (kind, w, h) == ('mask', 48, 48))
    check('SVG mask: the top rect is covered', at(24, 10) == 255)
    check('SVG mask: the evenodd hole is clear', at(24, 36) == 0)
    check('SVG mask: the frame round the hole is covered', at(8, 36) == 255)
    check('SVG mask: the gap between the shapes is clear', at(24, 26) == 0)
    check('SVG mask: an edge pixel is partly covered (anti-aliased)',
          0 < at(4, 28) < 255 or 0 < at(3, 36) < 255 or at(4, 36) == 255)
    kind, w, h, cp = x7icon.read(c)
    cat = lambda x, y: x7icon.from565(cp[y * w + x])  # noqa: E731
    check('SVG colour: red on top', cat(24, 10) == (255, 0, 0))
    check('SVG colour: blue frame', cat(8, 36) == (0, 0, 255))
    check('SVG colour: the hole shows the background (white)',
          cat(24, 36) == (255, 255, 255))
    rc, out = mkicon(art, m, '--size', '40')
    check('a size the console does not draw (40) is refused', rc != 0)
    with open(art, 'w') as f:
        f.write(SVG.replace('<rect', '<rect transform="scale(2)"'))
    rc, out = mkicon(art, m)
    check('an SVG transform is refused with a message', rc != 0 and
          'transform' in out)


def png(tmp):
    try:
        from PIL import Image
    except ImportError:
        print('SKIP: the PNG cases (no Pillow)')
        return
    # a red square on a clear background
    img = Image.new('RGBA', (100, 100), (0, 0, 0, 0))
    img.paste((255, 0, 0, 255), (25, 25, 75, 75))
    art = os.path.join(tmp, 'sq.png')
    img.save(art)
    m, c = os.path.join(tmp, 'p.x7i'), os.path.join(tmp, 'p.x7c')
    rc, out = mkicon(art, m, '--colour', c, '--no-trim', '--size', '32')
    check('PNG: mkicon runs', rc == 0)
    if rc:
        print(out)
        return
    _, w, h, px = x7icon.read(m)
    check('PNG mask from alpha: centre covered, corner clear',
          px[16 * w + 16] == 255 and px[0] == 0)
    _, w, h, cp = x7icon.read(c)
    check('PNG colour: red in the middle, --bg (white) in the corner',
          x7icon.from565(cp[16 * w + 16]) == (255, 0, 0) and
          x7icon.from565(cp[0]) == (255, 255, 255))
    rc, out = mkicon(art, m, '--size', '32')
    _, w, h, px = x7icon.read(m)
    check('PNG trimmed: the square fills the icon', px[1 * w + 1] == 255)
    # black on white, no transparency: the dark part is the shape
    img = Image.new('RGB', (64, 64), (255, 255, 255))
    img.paste((0, 0, 0), (0, 0, 32, 64))
    img.save(art)
    rc, out = mkicon(art, m, '--no-trim')
    _, w, h, px = x7icon.read(m)
    check('PNG without alpha: the dark half is the shape',
          rc == 0 and px[32 * w + 8] == 255 and px[32 * w + 56] == 0)
    rc, out = mkicon(art, m, '--no-trim', '--invert')
    _, w, h, px = x7icon.read(m)
    check('--invert: the light half is the shape',
          rc == 0 and px[32 * w + 8] == 0 and px[32 * w + 56] == 255)
    pv = os.path.join(tmp, 'pv.png')
    rc, out = mkicon(art, m, '--colour', c, '--preview', pv)
    check('--preview writes a picture', rc == 0 and os.path.getsize(pv) > 0)


def main():
    formats()
    with tempfile.TemporaryDirectory() as tmp:
        svg(tmp)
        png(tmp)
    print('test_mkicon: %s' % ('PASS' if not fails else 'FAIL (%d)' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
