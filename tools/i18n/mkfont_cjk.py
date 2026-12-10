#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
mkfont_cjk.py - bake (or only measure) a CJK glyph table for the frontend.

    # the table the Chinese UI and CJK game names use
    python3 tools/i18n/mkfont_cjk.py --font NotoSansSC.ttf \\
        --translations assets/i18n --langs zh-CN --gb2312-1 \\
        --out assets/i18n/fonts/NotoSansSC.x7f
    # the Japanese one
    python3 tools/i18n/mkfont_cjk.py --font NotoSansJP.ttf \\
        --translations assets/i18n --langs ja --jis1 \\
        --out assets/i18n/fonts/NotoSansJP.x7f
    # the Arabic one: what the shaper draws (tools/i18n/arabic.py)
    python3 tools/i18n/mkfont_cjk.py --font NotoSansArabic.ttf \\
        --translations assets/i18n --langs ar --arabic \\
        --out assets/i18n/fonts/NotoSansArabic.x7f
    # without --out: print the sizes only
    python3 tools/i18n/mkfont_cjk.py --font Roboto.ttf --cps 0x400-0x4ff

Every glyph is rasterised exactly as tools/frontend/mkfont.py does it
(anchor='ls', 8-bit coverage, advance in 1/64 px), so CJK and Roboto share
the baseline. Two sets of code points:

  * the UI set, at every UI size (--sizes): the characters of the
    translations (--translations/--langs), the language names of the
    Languages page and --cps/--charset-file;
  * the common set, at the sizes game names are drawn at only
    (--common-sizes, 16 and 20): GB2312 level 1 with its symbol and
    full-width rows (--gb2312-1) or JIS X 0208 level 1 with its symbol,
    full-width and kana rows (--jis1, from Python's EUC-JP codec).

Code points Roboto draws (Latin-1 and the extra table of mkfont.py) are
left out: the frontend looks there first. So are those the font has no
glyph for (its 'cmap', read by tools/frontend/ttfcmap.py).

--arabic: the UI set is what the frontend's shaper draws (arabic.py): every
contextual form and lam-alef ligature of the letters it shapes, and the
shaped characters of the translations (Arabic punctuation ...), never the
base letters (the screen never draws those) or the marks (dropped). The
glyphs are rasterised without text layout (Pillow's basic engine), so a
presentation form is the font's own glyph, never reshaped. No common set.

The .x7f file (little-endian), mapped read-only by the frontend's gfx.c:

    "X7F1"  u16 nsizes  u16 0
    nsizes x { u8 size, ascent, descent, 0;  u32 count;
               u32 cps_off, glyphs_off, alpha_off, alpha_len }   (24 B)
    per size: u32 cps[count] (sorted), count x 12-byte glyph records
              { u32 off; u8 w, h; i8 xoff, yoff; u16 adv; u16 0 },
              the 8-bit coverage bytes (rows of w bytes)

Needs Pillow and the font files (dev time only; the baked .x7f files are
committed, the Buildroot build needs neither).
"""
import argparse
import os
import struct
import sys

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit('mkfont_cjk.py needs Pillow (host python3)')

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(1, os.path.join(HERE, '..', 'frontend'))
import arabic  # noqa: E402
import mkfont  # noqa: E402
import ttfcmap  # noqa: E402

STRUCT = 12          # bytes per glyph record (sizeof(struct x7_glyph))
# the Languages page shows every language in its own name, in any UI
ENDONYMS = 'English Português (Brasil) 简体中文 Русский Deutsch Italiano ' \
           'Français Español 日本語'
AR_ENDONYM = 'العربية'
BASIC = [False]      # --arabic: no text layout (no reshaping)


def load(path, size):
    if BASIC[0]:
        font = ImageFont.truetype(path, size,
                                  layout_engine=ImageFont.Layout.BASIC)
    else:
        font = ImageFont.truetype(path, size)
    try:
        font.set_variation_by_name('Regular')
    except (AttributeError, ValueError):
        try:
            font.set_variation_by_axes([400])
        except (AttributeError, ValueError):
            pass
    return font


def rasterize(font, ch):
    """(w, h, xoff, yoff, alpha bytes), as mkfont.py."""
    bbox = font.getbbox(ch, anchor='ls')
    if bbox is None:
        bbox = (0, 0, 0, 0)
    x0, y0, x1, y1 = bbox
    w, h = max(0, x1 - x0), max(0, y1 - y0)
    if w == 0 or h == 0:
        return 0, 0, x0, y0, b''
    img = Image.new('L', (w, h), 0)
    ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255,
                             anchor='ls')
    return w, h, x0, y0, img.tobytes()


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


def euc_rows(codec, lead_rows):
    """The characters of whole rows (1-based) of a 94x94 EUC set."""
    cps = set()
    for row in lead_rows:
        for cell in range(1, 95):
            try:
                cps.add(ord(bytes([0xa0 + row, 0xa0 + cell]).decode(codec)))
            except UnicodeDecodeError:
                pass
    return cps


def gb2312_common():
    # row 1 symbols, row 3 full-width ASCII, rows 16..55 level-1 hanzi
    return euc_rows('gb2312', [1, 3] + list(range(16, 56)))


def jis_common():
    # row 1 symbols, row 3 full-width digits/letters, rows 4-5 kana,
    # rows 16..47 level-1 kanji
    return euc_rows('euc_jp', [1, 3, 4, 5] + list(range(16, 48)))


def roboto_has():
    return set(range(32, 256)) | set(mkfont.EXTRA_CPS)


def bake(path, size, cps):
    font = load(path, size)
    ascent, descent = font.getmetrics()
    glyphs, alpha = [], bytearray()
    for cp in cps:
        w, h, xoff, yoff, data = rasterize(font, chr(cp))
        adv = int(round(font.getlength(chr(cp)) * 64))
        if not (0 <= w <= 255 and 0 <= h <= 255 and -128 <= xoff <= 127 and
                -128 <= yoff <= 127 and 0 <= adv <= 65535):
            raise ValueError('size %d, U+%04X: does not fit the record'
                             % (size, cp))
        glyphs.append((len(alpha), w, h, xoff, yoff, adv))
        alpha += data
    # the line metrics are Roboto's (gfx.c places every glyph on Roboto's
    # baseline); ascent/descent here are for information only
    return {'size': size, 'ascent': min(ascent, 255),
            'descent': min(descent, 255), 'cps': cps, 'glyphs': glyphs,
            'alpha': bytes(alpha)}


def write_x7f(out, tables):
    head = struct.pack('<4sHH', b'X7F1', len(tables), 0)
    dir_len = 24 * len(tables)
    pos = len(head) + dir_len
    entries, blobs = [], []
    for t in tables:
        n = len(t['cps'])
        cps_off = pos
        pos += 4 * n
        glyphs_off = pos
        pos += STRUCT * n
        alpha_off = pos
        pos += len(t['alpha'])
        pos = (pos + 3) & ~3
        entries.append(struct.pack('<BBBBIIIII', t['size'], t['ascent'],
                                   t['descent'], 0, n, cps_off, glyphs_off,
                                   alpha_off, len(t['alpha'])))
        b = bytearray(struct.pack('<%dI' % n, *t['cps']))
        for off, w, h, xoff, yoff, adv in t['glyphs']:
            b += struct.pack('<IBBbbHH', off, w, h, xoff, yoff, adv, 0)
        b += t['alpha']
        while (cps_off + len(b)) % 4:
            b.append(0)
        blobs.append(bytes(b))
    with open(out, 'wb') as f:
        f.write(head)
        for e in entries:
            f.write(e)
        for b in blobs:
            f.write(b)


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument('--font', required=True)
    ap.add_argument('--sizes', default='12,15,16,20,24')
    ap.add_argument('--common-sizes', default='16,20')
    ap.add_argument('--cps', default='', help='0x400-0x4ff,0x2026')
    ap.add_argument('--charset-file', help='UTF-8 text; its characters')
    ap.add_argument('--translations', help='assets/i18n directory')
    ap.add_argument('--langs', default='zh-CN,ja',
                    help='languages whose non-ASCII characters to take')
    ap.add_argument('--gb2312-1', action='store_true')
    ap.add_argument('--jis1', action='store_true')
    ap.add_argument('--arabic', action='store_true',
                    help='the glyphs the Arabic shaper draws (no common set)')
    ap.add_argument('--out', help='write the .x7f table here')
    a = ap.parse_args(argv)

    sizes = [int(s) for s in a.sizes.split(',')]
    csizes = [int(s) for s in a.common_sizes.split(',') if s] \
        if not a.arabic else []
    have = ttfcmap.code_points(a.font)
    skip = roboto_has()
    BASIC[0] = a.arabic

    ui = parse_cps(a.cps) if a.cps else set()
    if a.arabic:
        ui |= arabic.all_forms() | arabic.drawn_cps(AR_ENDONYM)
        for lang in [s for s in a.langs.split(',') if s]:
            path = os.path.join(a.translations or '', lang + '.tsv')
            for line in open(path, encoding='utf-8'):
                if not line.startswith('#') and '\t' in line:
                    ui |= arabic.drawn_cps(line.rstrip('\n').split('\t')[1])
    else:
        ui.update(ord(c) for c in ENDONYMS)
    if a.charset_file:
        ui.update(ord(c) for c in open(a.charset_file,
                                       encoding='utf-8').read())
    if a.translations and not a.arabic:
        ui.update(translation_cps(a.translations,
                                  [s for s in a.langs.split(',') if s]))
    common = set()
    if a.gb2312_1:
        common |= gb2312_common()
    if a.jis1:
        common |= jis_common()
    if a.arabic:
        lack = sorted(c for c in ui if c not in have and c not in skip and
                      c > 0x7e)
        if lack:
            print('warning: the font lacks %s (shown as ?)' %
                  ' '.join('U+%04X' % c for c in lack), file=sys.stderr)
    ui = {c for c in ui if c in have and c not in skip and c > 0x7e}
    common = {c for c in common if c in have and c not in skip}
    missing = sorted(c for c in translation_cps(
        a.translations, [s for s in a.langs.split(',') if s])
        if c not in have and c not in skip) \
        if a.translations and not a.arabic else []
    if missing:
        print('warning: the font lacks %s' %
              ' '.join('U+%04X' % c for c in missing), file=sys.stderr)

    tables = []
    total = 0
    print('font %s: UI %d, common %d code points'
          % (os.path.basename(a.font), len(ui), len(common)))
    for size in sorted(set(sizes) | set(csizes)):
        cps = set(ui) if size in sizes else set()
        if size in csizes:
            cps |= common
        cps = sorted(cps)
        t = bake(a.font, size, cps)
        n = STRUCT * len(cps) + 4 * len(cps) + len(t['alpha'])
        total += n
        print('  size %2d: %5d glyphs, alpha %8d B, table %7d B, %8d B'
              % (size, len(cps), len(t['alpha']),
                 (STRUCT + 4) * len(cps), n))
        tables.append(t)
    print('  total %d B (%.2f MiB)' % (total, total / 1048576.0))
    if a.out:
        write_x7f(a.out, tables)
        print('wrote %s (%d B)' % (a.out, os.path.getsize(a.out)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
