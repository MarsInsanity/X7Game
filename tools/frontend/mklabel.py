# SPDX-License-Identifier: GPL-3.0-or-later
"""
mklabel.py - convert a picture into the frontend's cartridge label file
(.x7l); the reference converter for the label pictures the X7 Game
scraper app writes next to the gamelist.xml (dev time; needs Pillow).

    python3 tools/frontend/mklabel.py IMAGE OUT.x7l (--system ID | --aspect A)
    python3 tools/frontend/mklabel.py --show IN.x7l OUT.png

The picture is composited on white (its alpha dropped), centre-cropped
to the aspect of the system's label area, scaled (Lanczos) so the long
side is 128 px, and packed as RGB565 with rounding. --system ID reads
the aspect from the "# image_aspect" line of
assets/models/media/<ID>.obj (path relative to this script); --aspect
takes the aspect as a float or as W/H. --show unpacks an .x7l back to a
PNG (scaled x2, nearest) for checking.

.x7l format (little-endian):

    char magic[4]      "X7L1"
    u16   width        (1..256)
    u16   height       (1..256)
    u16   pixels       RGB565, width*height, row by row from the top

The frontend samples texture row 0 as the top of the picture (r3d.c),
so the rows go out in screen order and nothing is flipped.
"""
import os
import struct
import sys

from PIL import Image, ImageOps

MAGIC = b'X7L1'
LONG_SIDE = 128          # the label's long side, px


def _fail(msg):
    raise ValueError(msg)


def aspect_parse(s):
    """The aspect: a float, or W/H."""
    if '/' in s:
        w, _, h = s.partition('/')
        try:
            w, h = float(w), float(h)
        except ValueError:
            _fail('aspect %r: not a number' % s)
        if w <= 0 or h <= 0:
            _fail('aspect %r: not positive' % s)
        return w / h
    try:
        a = float(s)
    except ValueError:
        _fail('aspect %r: not a number' % s)
    if not a > 0:
        _fail('aspect %r: not positive' % s)
    return a


def aspect_system(sid):
    """The "# image_aspect" line of assets/models/media/<sid>.obj."""
    path = os.path.normpath(os.path.join(
        os.path.dirname(os.path.abspath(__file__)),
        '..', '..', 'assets', 'models', 'media', sid + '.obj'))
    try:
        with open(path) as f:
            lines = f.read().splitlines()
    except OSError as e:
        _fail('system %r: %s' % (sid, e))
    for ln in lines:
        if ln.startswith('# image_aspect '):
            try:
                return float(ln.split()[2])
            except (ValueError, IndexError):
                _fail('system %r: bad "# image_aspect" line' % sid)
    _fail('system %r: no "# image_aspect" line in %s' % (sid, path))


def label_size(aspect):
    """(w, h): the long side is LONG_SIDE px; an extreme aspect would
    round the short side to 0, which is not a picture, so it stays 1."""
    if aspect >= 1:
        return LONG_SIDE, max(1, int(LONG_SIDE / aspect + 0.5))
    return max(1, int(LONG_SIDE * aspect + 0.5)), LONG_SIDE


def convert(img_path, out_path, aspect):
    """IMAGE -> OUT.x7l; prints "OUT: WxH"."""
    # a camera phone may store the picture upright and the way it was
    # held in the EXIF tag: transpose it first, or the label comes out
    # sideways
    im = ImageOps.exif_transpose(Image.open(img_path))
    im = Image.alpha_composite(
        Image.new('RGBA', im.size, (255, 255, 255, 255)),
        im.convert('RGBA')).convert('RGB')
    # centre-crop to the aspect of the label area
    w, h = im.size
    if w / h > aspect:               # too wide: crop the sides
        nw, nh = max(1, int(h * aspect + 0.5)), h
    else:                            # too tall: crop the top and bottom
        nw, nh = w, max(1, int(w / aspect + 0.5))
    x0, y0 = (w - nw) // 2, (h - nh) // 2
    im = im.crop((x0, y0, x0 + nw, y0 + nh))
    tw, th = label_size(aspect)
    im = im.resize((tw, th), Image.LANCZOS)
    # RGB565 with rounding (like pack565() in r3d.c)
    data = im.tobytes()
    px = []
    for i in range(0, len(data), 3):
        r5 = (data[i] * 31 + 127) // 255
        g6 = (data[i + 1] * 63 + 127) // 255
        b5 = (data[i + 2] * 31 + 127) // 255
        px.append((r5 << 11) | (g6 << 5) | b5)
    with open(out_path, 'wb') as f:
        f.write(MAGIC)
        f.write(struct.pack('<HH', tw, th))
        f.write(struct.pack('<%dH' % len(px), *px))
    print('%s: %dx%d' % (out_path, tw, th))


def show(in_path, out_path):
    """IN.x7l -> OUT.png, scaled x2 (nearest) for checking."""
    with open(in_path, 'rb') as f:
        data = f.read()
    if len(data) < 8 or data[:4] != MAGIC:
        _fail('%s: not an .x7l file' % in_path)
    w, h = struct.unpack('<HH', data[4:8])
    if not (1 <= w <= 256 and 1 <= h <= 256):
        _fail('%s: size %dx%d out of range' % (in_path, w, h))
    if len(data) != 8 + w * h * 2:
        _fail('%s: %d bytes, expected %d'
              % (in_path, len(data), 8 + w * h * 2))
    px = []
    for c in struct.unpack('<%dH' % (w * h), data[8:]):
        r5, g6, b5 = (c >> 11) & 0x1f, (c >> 5) & 0x3f, c & 0x1f
        px.append(((r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4),
                   (b5 << 3) | (b5 >> 2)))
    im = Image.new('RGB', (w, h))
    im.putdata(px)
    im.resize((w * 2, h * 2), Image.NEAREST).save(out_path)
    print('%s: %dx%d' % (out_path, w * 2, h * 2))


def main(argv):
    if len(argv) >= 2 and argv[1] == '--show':
        if len(argv) != 4:
            print('usage: mklabel.py --show IN.x7l OUT.png', file=sys.stderr)
            return 2
        try:
            show(argv[2], argv[3])
        except (OSError, ValueError, struct.error) as e:
            print('error: %s' % e, file=sys.stderr)
            return 1
        return 0
    if len(argv) != 5 or argv[3] not in ('--system', '--aspect'):
        print('usage: mklabel.py IMAGE OUT.x7l (--system ID | --aspect A)\n'
              '       mklabel.py --show IN.x7l OUT.png', file=sys.stderr)
        return 2
    img, out, kind, val = argv[1], argv[2], argv[3], argv[4]
    try:
        aspect = aspect_system(val) if kind == '--system' else aspect_parse(val)
        convert(img, out, aspect)
    except (OSError, ValueError, struct.error) as e:
        print('error: %s' % e, file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))