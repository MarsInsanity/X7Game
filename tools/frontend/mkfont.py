# SPDX-License-Identifier: GPL-3.0-or-later
"""
mkfont.py - generate the x7-frontend font header from a Roboto TTF (dev
time; needs Pillow - the Buildroot build needs neither Pillow nor the TTF,
the generated header is committed).

    python3 tools/frontend/mkfont.py Roboto.ttf OUT.h

OUT.h is br2-external/package/x7-frontend/src/font_roboto.h, included by
gfx.c. The TTF is the variable Google Fonts Roboto (Roboto[wdth,wght].ttf);
this script selects the Regular instance. Roboto: Copyright 2011 The Roboto
Project Authors, SIL Open Font License 1.1,
https://github.com/google/fonts/tree/main/ofl/roboto

Sizes: pixel em size = the Figma font size: 12, 15, 16, 20, 24, 48.
Code points 32..255 (Latin-1), contiguous; 127..159 are empty glyphs
(w = h = adv = 0). Every glyph: bounding box from font.getbbox(ch,
anchor='ls') relative to the baseline origin, rendered into an 'L' image of
that size, advance in 1/64 px.
"""
import sys
from PIL import Image, ImageDraw, ImageFont

SIZES = (12, 15, 16, 20, 24, 48)
FIRST, LAST = 32, 255                 # Latin-1, contiguous
EMPTY = set(range(127, 160))          # no glyph on the screen uses them


def load(path, size):
    """The font at `size`, Regular instance of the variable font."""
    font = ImageFont.truetype(path, size)
    try:
        font.set_variation_by_name('Regular')
    except (AttributeError, ValueError):
        try:
            font.set_variation_by_axes([100, 400])
        except (AttributeError, ValueError):
            pass                      # a static font: nothing to select
    return font


def rasterize(font, ch):
    """One glyph, pen on the baseline: (w, h, xoff, yoff, alpha bytes)."""
    bbox = font.getbbox(ch, anchor='ls')
    if bbox is None:
        bbox = (0, 0, 0, 0)
    x0, y0, x1, y1 = bbox
    w, h = max(0, x1 - x0), max(0, y1 - y0)
    if w == 0 or h == 0:
        return 0, 0, x0, y0, b''
    img = Image.new('L', (w, h), 0)
    ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255, anchor='ls')
    return w, h, x0, y0, img.tobytes()


def build(path, size):
    font = load(path, size)
    ascent, descent = font.getmetrics()
    if not (0 <= ascent <= 255 and 0 <= descent <= 255):
        raise ValueError('size %d: ascent/descent %d/%d do not fit in u8'
                         % (size, ascent, descent))
    glyphs = []
    alpha = bytearray()
    for cp in range(FIRST, LAST + 1):
        ch = chr(cp)
        if cp in EMPTY:
            w = h = xoff = yoff = 0
            adv = 0
            data = b''
        else:
            w, h, xoff, yoff, data = rasterize(font, ch)
            adv = int(round(font.getlength(ch) * 64))
        if not (0 <= w <= 255 and 0 <= h <= 255):
            raise ValueError('size %d, cp %d: bitmap %dx%d does not fit in u8'
                             % (size, cp, w, h))
        if not (-128 <= xoff <= 127 and -128 <= yoff <= 127):
            raise ValueError('size %d, cp %d: offset (%d, %d) does not fit in i8'
                             % (size, cp, xoff, yoff))
        if not (0 <= adv <= 65535):
            raise ValueError('size %d, cp %d: advance %d does not fit in u16'
                             % (size, cp, adv))
        glyphs.append((len(alpha), w, h, xoff, yoff, adv))
        alpha += data
    return {'size': size, 'ascent': ascent, 'descent': descent,
            'glyphs': glyphs, 'alpha': bytes(alpha)}


HEADER = """\
// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GENERATED FILE - do not edit.
 *
 * Built by tools/frontend/mkfont.py from the Roboto TTF (the variable
 * font's Regular instance):
 *
 *   python3 tools/frontend/mkfont.py Roboto.ttf \\
 *       br2-external/package/x7-frontend/src/font_roboto.h
 *
 * The glyph bitmaps are Roboto, Copyright 2011 The Roboto Project Authors,
 * licensed under the SIL Open Font License 1.1:
 * https://github.com/google/fonts/tree/main/ofl/roboto
 *
 * Latin-1 (code points 32..255, 127..159 empty) at pixel sizes 12, 15, 16,
 * 20, 24 and 48; 8-bit coverage bitmaps, advances in 1/64 px.
 */

#ifndef X7_FONT_ROBOTO_H
#define X7_FONT_ROBOTO_H

#include <stdint.h>

struct x7_glyph {
\tuint32_t off;\t\t/* first byte in the font's alpha[] */
\tuint8_t w, h;\t\t/* bitmap size */
\tint8_t xoff, yoff;\t/* bitmap top-left relative to the pen on the baseline (yoff < 0: above) */
\tuint16_t adv;\t\t/* advance, 1/64 px */
};

struct x7_font {
\tuint8_t size, ascent, descent, pad;
\tuint16_t first, count;\t\t/* 32, 224 */
\tconst struct x7_glyph *glyphs;
\tconst uint8_t *alpha;\t\t/* 8-bit coverage, rows of w bytes */
};
"""

FOOTER = """\
#endif /* X7_FONT_ROBOTO_H */
"""


def emit_font(f, d):
    name = 'x7_roboto%d' % d['size']
    n = len(d['glyphs'])
    f.write('\n/* size %d: %d glyphs, %d alpha bytes */\n' % (d['size'], n, len(d['alpha'])))
    f.write('static const uint8_t %s_alpha[] = {\n' % name)
    a = d['alpha']
    for i in range(0, len(a), 16):
        f.write('\t' + ' '.join('0x%02X,' % b for b in a[i:i + 16]) + '\n')
    f.write('};\n\n')
    f.write('static const struct x7_glyph %s_glyphs[%d] = {\n' % (name, n))
    for off, w, h, xoff, yoff, adv in d['glyphs']:
        f.write('\t{ %d, %d, %d, %d, %d, %d },\n' % (off, w, h, xoff, yoff, adv))
    f.write('};\n\n')
    f.write('static const struct x7_font %s = { %d, %d, %d, 0, %d, %d,\n'
            '\t%s_glyphs, %s_alpha };\n'
            % (name, d['size'], d['ascent'], d['descent'], FIRST, n, name, name))


def main(argv):
    if len(argv) != 3:
        print('usage: mkfont.py Roboto.ttf OUT.h', file=sys.stderr)
        return 2
    ttf, out = argv[1], argv[2]
    built = [build(ttf, size) for size in SIZES]
    with open(out, 'w', newline='\n') as f:
        f.write(HEADER)
        for d in built:
            emit_font(f, d)
        f.write('\n' + FOOTER)
        print('wrote %s' % out)
    for d in built:
        print('size %d: ascent %d, descent %d, %d glyphs, %d alpha bytes'
              % (d['size'], d['ascent'], d['descent'], len(d['glyphs']), len(d['alpha'])))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))