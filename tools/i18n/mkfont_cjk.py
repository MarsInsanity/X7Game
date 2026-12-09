#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
mkfont_cjk.py - prototype: measure (do not build) a CJK / extended glyph
set in the format tools/frontend/mkfont.py bakes.

    python3 tools/i18n/mkfont_cjk.py --font NotoSansSC.ttf \
        --translations assets/i18n --langs zh-CN --sizes 12,15,16,20,24
    python3 tools/i18n/mkfont_cjk.py --font NotoSansSC.ttf --gb2312-1 ...
    python3 tools/i18n/mkfont_cjk.py --font NotoSansJP.ttf --jis1 ...
    python3 tools/i18n/mkfont_cjk.py --font Roboto.ttf --cps 0x400-0x4ff,0x152-0x153,0x2026

It rasterises every requested code point exactly as mkfont.py does
(anchor='ls', 8-bit coverage, advance in 1/64 px) and prints, per pixel
size, the glyph count, coverage bytes, the x7_glyph table (12 bytes per
glyph as the C compiler lays it out) and the sum.  Nothing is written
into the front end: the generator that will bake it, the sparse
code-point index and the gfx.c lookup are described in docs/I18N.md.

Needs Pillow and the font files (dev-time only; neither is in the build).
--gb2312-1 is GB2312 rows 16..55 (the 3755 level-1 hanzi, the usual
"common Chinese" set); --jis1 is JIS X 0208 rows 16..47 (level-1 kanji)
read from a JIS0208.TXT (Unicode's mapping file).
"""
import argparse
import os
import sys

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit('mkfont_cjk.py needs Pillow (host python3)')

STRUCT = 12          # sizeof(struct x7_glyph) on the target: 10 rounded to 4


def load(path, size):
    font = ImageFont.truetype(path, size)
    try:
        font.set_variation_by_name('Regular')
    except (AttributeError, ValueError):
        try:
            font.set_variation_by_axes([100, 400])
        except (AttributeError, ValueError):
            pass
    return font


def rasterize(font, ch):
    bbox = font.getbbox(ch, anchor='ls')
    if bbox is None:
        bbox = (0, 0, 0, 0)
    x0, y0, x1, y1 = bbox
    w, h = max(0, x1 - x0), max(0, y1 - y0)
    if w == 0 or h == 0:
        return 0
    img = Image.new('L', (w, h), 0)
    ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255,
                             anchor='ls')
    return len(img.tobytes())


def parse_cps(spec):
    cps = set()
    for part in spec.split(','):
        part = part.strip()
        if not part:
            continue
        if '-' in part:
            a, b = part.split('-', 1)
            cps.update(range(int(a, 0), int(b, 0) + 1))
        else:
            cps.add(int(part, 0))
    return cps


def translation_cps(directory, langs):
    cps = set()
    for lang in langs:
        path = os.path.join(directory, lang + '.tsv')
        if not os.path.exists(path):
            sys.exit('no such translation file: %s' % path)
        for line in open(path, encoding='utf-8'):
            if line.startswith('#') or '\t' not in line:
                continue
            _, val = line.rstrip('\n').split('\t', 1)
            cps.update(ord(c) for c in val if ord(c) > 0x7e)
    return cps


def gb2312_level1():
    cps = set()
    for lead in range(0xb0, 0xd8):          # rows 16..55
        for trail in range(0xa1, 0xff):
            try:
                cps.add(ord(bytes([lead, trail]).decode('gb2312')))
            except UnicodeDecodeError:
                pass
    return cps


def jis_level1(path):
    cps = set()
    for line in open(path, encoding='utf-8'):
        if line.startswith('#') or '\t' not in line:
            continue
        f = line.split('\t')
        if len(f) < 3:
            continue
        jis = int(f[1], 16)
        ku = (jis >> 8) & 0xff
        if 0x30 <= ku <= 0x4f:          # rows 16..47 (encoded 0x30..0x4f)
            cps.add(int(f[2], 16))
    return cps


def measure(path, sizes, cps):
    print('font %s: %d code points' % (os.path.basename(path), len(cps)))
    for size in sizes:
        font = load(path, size)
        alpha = 0
        bitmap = 0
        for cp in sorted(cps):
            n = rasterize(font, chr(cp))
            alpha += n
            if n:
                bitmap += 1
        table = STRUCT * len(cps)
        print('  size %2d: %4d glyphs (%d with ink), alpha %7d B, '
              'table %6d B, total %7d B'
              % (size, len(cps), bitmap, alpha, table, alpha + table))
    print()


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument('--font', required=True)
    ap.add_argument('--sizes', default='12,15,16,20,24')
    ap.add_argument('--cps', default='', help='0x400-0x4ff,0x2026')
    ap.add_argument('--charset-file', help='UTF-8 text; its characters')
    ap.add_argument('--translations', help='assets/i18n directory')
    ap.add_argument('--langs', default='zh-CN,ja',
                    help='languages whose non-ASCII characters to take')
    ap.add_argument('--gb2312-1', action='store_true')
    ap.add_argument('--jis1', metavar='JIS0208.TXT')
    ap.add_argument('--top', type=int, default=0,
                    help='also report the N largest glyphs')
    a = ap.parse_args(argv)

    sizes = [int(s) for s in a.sizes.split(',')]
    cps = parse_cps(a.cps) if a.cps else set()
    if a.charset_file:
        cps.update(ord(c) for c in open(a.charset_file,
                                        encoding='utf-8').read()
                   if ord(c) > 0x7e and c not in '\r\n\t')
    if a.translations:
        lang = [s for s in a.langs.split(',') if s]
        cps.update(translation_cps(a.translations, lang))
    if a.gb2312_1:
        cps.update(gb2312_level1())
    if a.jis1:
        cps.update(jis_level1(a.jis1))
    if not cps:
        sys.exit('no code points: use --cps/--charset-file/--translations/'
                 '--gb2312-1/--jis1')
    measure(a.font, sizes, cps)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
