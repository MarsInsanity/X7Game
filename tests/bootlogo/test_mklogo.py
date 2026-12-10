# SPDX-License-Identifier: GPL-3.0-or-later
"""The power-on picture (br2-external/board/r36sx/mklogo.py).

  python3 -B tests/bootlogo/test_mklogo.py WORKDIR

- mklogo.py runs with Pillow and numpy made unimportable (the build
  machine has neither) and writes the stock BMP: 1,228,856 bytes, the
  stock 54-byte header (640x480, 32 bits, top row first), alpha 255;
- its pixels are the mockup's (docs/mockups/boot/boot_picture.png), within
  a tolerance (below);
- its four colourways have handheld.c's shell colour and opacity.
"""
import hashlib
import os
import re
import runpy
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
MKLOGO = os.path.join(REPO, 'br2-external', 'board', 'r36sx', 'mklogo.py')
MOCKUP = os.path.join(REPO, 'docs', 'mockups', 'boot', 'boot_picture.png')
HANDHELD_C = os.path.join(REPO, 'br2-external', 'package', 'x7-frontend', 'src', 'handheld.c')
# The sha256 of the BMP the mockup above gives (the same on Windows and
# Linux, Python 3.12). Only reported: the check is the tolerance below.
REFERENCE_SHA256 = 'f3ffba9f44f2d60926d41adead0e7000dc4048e3407b78cd7e80ffe0e5d10989'

# The stock header, written out here on its own (not taken from mklogo.py)
STOCK_HEADER = bytes.fromhex(
    '424d38c012000000000036000000280000008002000020feffff01002000'
    '0000000002c01200120b0000120b00000000000000000000')
STOCK_SIZE = 1228856

# The tolerance. The picture is floating point (Python's math: sin, cos,
# pow and sqrt come from the C library), so another platform or Python may
# round an edge sample or a blend the other way: a pixel then differs by 1
# or 2. Anything that is really wrong (a colour, a band or a handheld moved
# by a pixel, a missing face or shadow) changes thousands of pixels or
# changes them by more. So: every channel within 2 on all but 0.1% of the
# pixels (307), and no pixel off by more than 24.
TOL, TOL_SHARE, TOL_MAX = 2, 0.001, 24

fails = 0


def ok(msg):
    print('ok   ' + msg)


def bad(msg):
    global fails
    fails += 1
    print('FAIL ' + msg)


def check(cond, msg):
    ok(msg) if cond else bad(msg)


# ---------------------------------------------------------------- no Pillow
# mklogo.py run in a child Python where importing PIL or numpy fails, as on
# a build machine without them
NO_PIL = r'''
import sys, runpy
class Block:
    def find_spec(self, name, path=None, target=None):
        if name.split('.')[0] in ('PIL', 'numpy'):
            raise ImportError('blocked by the test: ' + name)
        return None
sys.meta_path.insert(0, Block())
sys.argv = [sys.argv[1], sys.argv[2]]
runpy.run_path(sys.argv[0], run_name='__main__')
bad = [m for m in sys.modules if m.split('.')[0] in ('PIL', 'numpy')]
assert not bad, bad
'''


def run_mklogo(out):
    t0 = time.time()
    p = subprocess.run([sys.executable, '-B', '-c', NO_PIL, MKLOGO, out],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    dt = time.time() - t0
    sys.stdout.write(p.stdout.decode('utf-8', 'replace'))
    check(p.returncode == 0, 'mklogo.py runs without Pillow or numpy (%.1f s)' % dt)
    return p.returncode == 0


# ---------------------------------------------------------------- the file
def check_file(data):
    check(len(data) == STOCK_SIZE, 'the BMP is %d bytes (got %d)' % (STOCK_SIZE, len(data)))
    check(data[:54] == STOCK_HEADER, 'the stock 54-byte header')
    magic, size, off = data[:2], struct.unpack('<I', data[2:6])[0], struct.unpack('<I', data[10:14])[0]
    w, h, planes, bpp = struct.unpack('<iiHH', data[18:30])
    check((magic, size, off, w, h, planes, bpp) == (b'BM', STOCK_SIZE, 54, 640, -480, 1, 32),
          'the header says BM, %d bytes, pixels at 54, 640x480 top row first, 32 bits' % STOCK_SIZE)
    px = data[54:54 + 640 * 480 * 4]
    check(all(a == 255 for a in px[3::4]), 'every pixel has alpha 255')
    check(data[54 + len(px):] == b'\0\0', 'the two bytes after the pixels are zero')


# ---------------------------------------------------------------- the pixels
def check_pixels(data):
    sys.path.insert(0, os.path.join(REPO, 'tools', 'models'))
    import render as R      # its PNG reader: plain Python, as the picture's
    ref = R.read_png(MOCKUP)
    check(len(ref) == 480 and len(ref[0]) == 640, 'the mockup is 640x480')
    px = data[54:]
    off, worst = 0, 0
    for y in range(480):
        row = ref[y]
        for x in range(640):
            i = (y * 640 + x) * 4
            d = max(abs(px[i + 2] - row[x][0]), abs(px[i + 1] - row[x][1]), abs(px[i] - row[x][2]))
            if d > TOL:
                off += 1
            worst = max(worst, d)
    check(off <= TOL_SHARE * 640 * 480 and worst <= TOL_MAX,
          'the pixels are the mockup\'s: %d off by more than %d (at most %d), the most %d (at most %d)'
          % (off, TOL, int(TOL_SHARE * 640 * 480), worst, TOL_MAX))
    if off or worst:
        print('note: a picture changed on purpose: copy tools/mockups/out/boot_picture.png '
              '(tools/mockups/bootscreen.py picture) to docs/mockups/boot/ and update REFERENCE_SHA256')


# ---------------------------------------------------------------- the colourways
def check_colourways():
    src = open(HANDHELD_C, encoding='utf-8').read()
    body = re.search(r'\bshells\s*\[\s*HANDHELD_N\s*\]\s*=\s*\{(.*?)\n\};', src, re.S)
    if not body:
        bad('handheld.c: the shells[] table not found')
        return
    shells = {}
    for m in re.finditer(r'\{\s*"(\w+)"\s*,\s*N_\("[^"]*"\)\s*,\s*RGB\(\s*(0x[0-9A-Fa-f]+)\s*,\s*'
                         r'(0x[0-9A-Fa-f]+)\s*,\s*(0x[0-9A-Fa-f]+)\s*\)\s*,\s*(\d+)\s*\}', body.group(1)):
        shells[m.group(1)] = (tuple(int(m.group(k), 16) for k in (2, 3, 4)), int(m.group(5)))
    check(len(shells) >= 4, 'handheld.c: %d colourways read' % len(shells))
    mk = runpy.run_path(MKLOGO, run_name='mklogo')      # its tables, not its main
    ids = [cw['id'] for cw in mk['COLOURWAYS']]
    check(ids == ['transparent_purple', 'transparent_orange', 'transparent_green', 'transparent_blue'],
          'the picture shows purple, orange, green, blue (%s)' % ', '.join(ids))
    for cw in mk['COLOURWAYS']:
        got = (tuple(cw['shell']), cw['op'])
        want = shells.get(cw['id'])
        check(want == got, '%s: shell #%02X%02X%02X, %d/8 as in handheld.c (there: %s)'
              % ((cw['id'],) + got[0] + (got[1], 'missing' if want is None
                 else '#%02X%02X%02X, %d/8' % (want[0] + (want[1],)))))


def main(work):
    out = os.path.join(work, 'xgame-logo.bmp')
    print('== mklogo.py ==')
    if run_mklogo(out):
        data = open(out, 'rb').read()
        sha = hashlib.sha256(data).hexdigest()
        print('sha256 %s (%s the reference)' % (sha, 'the same as' if sha == REFERENCE_SHA256 else 'not'))
        check_file(data)
        check_pixels(data)
    print('== the colourways ==')
    check_colourways()
    print('== post-image.sh ==')
    post = open(os.path.join(REPO, 'br2-external', 'board', 'r36sx', 'post-image.sh')).read()
    check('python3 "$BOARD/mklogo.py" "$OUT/boot-files/xgame-logo.bmp"' in post,
          'post-image.sh makes boot-files/xgame-logo.bmp with mklogo.py')
    return fails


if __name__ == '__main__':
    sys.exit(1 if main(sys.argv[1]) else 0)
