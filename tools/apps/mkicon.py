#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
mkicon.py - an X7 Game app's icons from a picture (PC tool).

    python3 tools/apps/mkicon.py ART.png|ART.svg icon.x7i [options]

  icon.x7i           the themed icon: one-colour mask, tinted by the theme
  --colour icon.x7c  also the full-colour icon (drawn as it is)
  --size 32|48|64    the icon's size, square (default 64)
  --invert           a picture without transparency: the LIGHT parts are
                     the shape (default: the dark parts)
  --no-trim          keep the empty border around the shape (default: the
                     shape is cut to its outline and fills the icon)
  --margin N         leave N px empty on every side (default 0)
  --bg RRGGBB        what transparent parts of the colour icon become
                     (default FFFFFF; the format has no transparency)
  --preview OUT.png  the icons as the console's tile shows them, in the
                     light and the dark theme (needs Pillow)

The formats are those of docs/APP-PLATFORM.md 1.3 (tools/apps/x7icon.py
reads and writes them). For the mask, a picture with transparency gives
its shape by its alpha; one without, by its darkness (--invert for light
on dark). A PNG, JPEG, GIF, WebP ... needs Pillow (pip install pillow).

An SVG needs nothing but Python: its <path>, <circle>, <ellipse>, <rect>
and <polygon> fills (nonzero or evenodd), with their colours for
--colour. Strokes, transforms, gradients, text and images are not drawn:
export such art as a PNG first. A hole in the shape must be a hole in the
path (the fill rule), not a white shape painted over it: the mask counts
every filled shape as part of the icon.
"""
import argparse
import os
import re
import sys
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(1, os.path.join(HERE, '..', 'frontend'))
import x7icon  # noqa: E402

SS = 8          # supersampling of an SVG, per axis
CURVE = 24      # flattening of a curve or an arc

# the console's look, for --preview: (page, tile surface, accent)
THEMES = (((255, 255, 255), (0xD9, 0xD9, 0xD9), (0x4F, 0x43, 0xAE)),
          ((0x12, 0x12, 0x14), (0x2C, 0x2C, 0x33), (0xB3, 0xAC, 0xFF)))


def fail(msg):
    raise SystemExit('mkicon: ' + msg)


# ------------------------------------------------------------------ SVG

def _num(s, default=0.0):
    m = re.match(r'\s*(-?(?:\d+\.?\d*|\.\d+)(?:[eE]-?\d+)?)', s or '')
    return float(m.group(1)) if m else default


def _colour(v):
    """An SVG paint as (r, g, b), None for none, or 'inherit'."""
    if v is None:
        return 'inherit'
    v = v.strip().lower()
    if v in ('none', 'transparent'):
        return None
    named = {'black': (0, 0, 0), 'white': (255, 255, 255),
             'red': (255, 0, 0), 'green': (0, 128, 0), 'blue': (0, 0, 255),
             'currentcolor': (0, 0, 0)}
    if v in named:
        return named[v]
    m = re.fullmatch(r'#([0-9a-f]{3}|[0-9a-f]{6})', v)
    if m:
        h = m.group(1)
        if len(h) == 3:
            h = ''.join(c * 2 for c in h)
        return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))
    m = re.fullmatch(r'rgb\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\)', v)
    if m:
        return tuple(min(255, int(x)) for x in m.groups())
    fail('the colour %r is not one this tool reads (use #rrggbb)' % v)


def _style(el):
    """The element's own presentation attributes, style= winning."""
    st = {k: el.get(k) for k in ('fill', 'fill-rule', 'stroke', 'opacity',
                                  'fill-opacity') if el.get(k) is not None}
    for part in (el.get('style') or '').split(';'):
        if ':' in part:
            k, v = part.split(':', 1)
            st[k.strip()] = v.strip()
    return st


def _ellipse(cx, cy, rx, ry):
    import math
    return [[(cx + rx * math.cos(2 * math.pi * i / (4 * CURVE)),
              cy + ry * math.sin(2 * math.pi * i / (4 * CURVE)))
             for i in range(4 * CURVE)]]


def _rect(el):
    import math
    x, y = _num(el.get('x')), _num(el.get('y'))
    w, h = _num(el.get('width')), _num(el.get('height'))
    rx = _num(el.get('rx'), -1)
    ry = _num(el.get('ry'), -1)
    if rx < 0:
        rx = ry if ry > 0 else 0
    if ry < 0:
        ry = rx
    rx, ry = min(rx, w / 2), min(ry, h / 2)
    if rx <= 0 or ry <= 0:
        return [[(x, y), (x + w, y), (x + w, y + h), (x, y + h)]]
    pts = []
    for cx, cy, a0 in ((x + w - rx, y + ry, -90), (x + w - rx, y + h - ry, 0),
                       (x + rx, y + h - ry, 90), (x + rx, y + ry, 180)):
        for i in range(CURVE // 2 + 1):
            a = math.radians(a0 + 90.0 * i / (CURVE // 2))
            pts.append((cx + rx * math.cos(a), cy + ry * math.sin(a)))
    return [pts]


def svg_shapes(path):
    """[(loops, rule, (r, g, b), opacity)] in painting order, and the
    view box (x, y, w, h)."""
    try:
        import mkicons
    except ImportError:
        fail('tools/frontend/mkicons.py is needed for SVG paths')
    try:
        root = ET.parse(path).getroot()
    except (ET.ParseError, OSError) as e:
        fail('%s: %s' % (path, e))
    tag = lambda el: el.tag.split('}')[-1]  # noqa: E731
    vb = root.get('viewBox')
    if vb:
        box = [float(v) for v in re.split(r'[\s,]+', vb.strip())]
    else:
        box = [0.0, 0.0, _num(root.get('width'), 0), _num(root.get('height'), 0)]
    if len(box) != 4 or box[2] <= 0 or box[3] <= 0:
        fail('%s: no viewBox or width/height' % path)
    shapes = []

    def walk(el, inherited):
        t = tag(el)
        if t in ('defs', 'clipPath', 'mask', 'title', 'desc', 'metadata',
                 'style', 'linearGradient', 'radialGradient', 'symbol'):
            return
        if el.get('transform'):
            fail('%s: a transform (on <%s>): export the art as a PNG, or '
                 'flatten the transforms in the editor' % (path, t))
        if t in ('text', 'image', 'use'):
            fail('%s: <%s> is not drawn by this tool: export a PNG' % (path, t))
        st = dict(inherited)
        own = _style(el)
        st.update(own)
        loops = None
        if t == 'path':
            loops = mkicons.svg_path(el.get('d') or '')
        elif t == 'circle':
            r = _num(el.get('r'))
            loops = _ellipse(_num(el.get('cx')), _num(el.get('cy')), r, r)
        elif t == 'ellipse':
            loops = _ellipse(_num(el.get('cx')), _num(el.get('cy')),
                             _num(el.get('rx')), _num(el.get('ry')))
        elif t == 'rect':
            loops = _rect(el)
        elif t in ('polygon', 'polyline'):
            v = [float(n) for n in re.findall(
                r'-?(?:\d+\.?\d*|\.\d+)(?:[eE]-?\d+)?', el.get('points') or '')]
            loops = [list(zip(v[0::2], v[1::2]))]
        if loops is not None:
            fill = _colour(st.get('fill'))
            if fill == 'inherit':
                fill = (0, 0, 0)     # SVG's default fill
            if st.get('stroke') not in (None, 'none') and fill is None:
                print('mkicon: a stroke-only <%s> is left out (strokes are '
                      'not drawn)' % t, file=sys.stderr)
            if fill is not None:
                op = _num(st.get('opacity'), 1) * _num(st.get('fill-opacity'), 1)
                rule = 'evenodd' if st.get('fill-rule') == 'evenodd' else \
                    'nonzero'
                shapes.append(([l for l in loops if len(l) > 2], rule, fill,
                               max(0.0, min(1.0, op))))
        for child in el:
            walk(child, st)

    walk(root, {})
    if not shapes:
        fail('%s: nothing filled to draw' % path)
    return shapes, box


def raster_loops(loops, rule, size, box, margin):
    """The coverage (0..1 floats, size*size) of the loops, the view box
    fitted into the icon less its margin and centred."""
    inner = size - 2 * margin
    scale = inner / max(box[2], box[3])
    ox = margin + (inner - box[2] * scale) / 2 - box[0] * scale
    oy = margin + (inner - box[3] * scale) / 2 - box[1] * scale
    edges = []
    for loop in loops:
        pts = [(ox + x * scale, oy + y * scale) for x, y in loop]
        for a, b in zip(pts, pts[1:] + pts[:1]):
            if a[1] != b[1]:
                edges.append((a, b))
    n = size * SS
    cov = [0.0] * (size * size)
    for sy in range(n):
        y = (sy + 0.5) / SS
        xs = []
        for (x0, y0), (x1, y1) in edges:
            if (y0 <= y < y1) or (y1 <= y < y0):
                x = x0 + (y - y0) * (x1 - x0) / (y1 - y0)
                xs.append((x, 1 if y1 > y0 else -1))
        if not xs:
            continue
        xs.sort()
        row = (sy // SS) * size
        wind = 0
        for i, (x, d) in enumerate(xs[:-1]):
            wind += d
            on = (wind & 1) if rule == 'evenodd' else wind != 0
            if not on:
                continue
            xa, xb = max(0.0, x), min(float(size), xs[i + 1][0])
            # the span's coverage, pixel by pixel, for this sub-row
            px = int(xa)
            while px < size and px < xb:
                lo, hi = max(xa, px), min(xb, px + 1.0)
                if hi > lo:
                    cov[row + px] += (hi - lo) / SS
                px += 1
    return [min(1.0, c) for c in cov]


def from_svg(path, size, margin, want_colour, bg):
    shapes, box = svg_shapes(path)
    mask = [0.0] * (size * size)
    colour = [tuple(float(c) for c in bg)] * (size * size) if want_colour \
        else None
    for loops, rule, fill, op in shapes:
        c = raster_loops(loops, rule, size, box, margin)
        for i, a in enumerate(c):
            if not a:
                continue
            a *= op
            mask[i] = mask[i] + a - mask[i] * a      # union
            if colour:
                r, g, b = colour[i]
                colour[i] = (r + (fill[0] - r) * a, g + (fill[1] - g) * a,
                             b + (fill[2] - b) * a)
    mask = [int(round(255 * m)) for m in mask]
    if colour:
        colour = [tuple(int(round(v)) for v in p) for p in colour]
    return mask, colour


# --------------------------------------------------------------- pictures

def _pillow():
    try:
        from PIL import Image
    except ImportError:
        fail('a PNG/JPEG/... needs Pillow (pip install pillow); an SVG '
             'does not')
    return Image


def _fit(img, size, margin, resample, fill=0):
    """img scaled to fit the icon less its margin, centred on a square of
    fill (clear for a mask)."""
    Image = _pillow()
    inner = size - 2 * margin
    w, h = img.size
    k = inner / max(w, h)
    nw, nh = max(1, round(w * k)), max(1, round(h * k))
    out = Image.new(img.mode, (size, size), fill)
    out.paste(img.resize((nw, nh), resample),
              ((size - nw) // 2, (size - nh) // 2))
    return out


def from_picture(path, size, margin, invert, trim, want_colour, bg):
    Image = _pillow()
    try:
        src = Image.open(path)
        src.load()
    except OSError as e:
        fail('%s: %s' % (path, e))
    rgba = src.convert('RGBA')
    alpha = rgba.getchannel('A')
    if alpha.getextrema()[0] < 255:
        shape = alpha                       # the shape is what is opaque
    else:
        grey = rgba.convert('L')
        shape = grey if invert else grey.point(lambda v: 255 - v)
    if trim:
        bbox = shape.getbbox()
        if not bbox:
            fail('%s: the picture has no shape (all clear or all %s)' %
                 (path, 'dark' if invert else 'light'))
        shape = shape.crop(bbox)
    mask = list(_fit(shape, size, margin, Image.LANCZOS).getdata())
    colour = None
    if want_colour:
        if alpha.getextrema()[0] < 255:
            print('mkicon: the colour icon has no transparency: its clear '
                  'parts become #%02X%02X%02X (--bg)' % bg, file=sys.stderr)
        flat = Image.new('RGBA', rgba.size, bg + (255,))
        flat.alpha_composite(rgba)
        # the whole picture (never trimmed: colour art is full-bleed),
        # fitted; the border of a picture that is not square is the bg
        colour = list(_fit(flat.convert('RGB'), size, margin, Image.LANCZOS,
                           bg).getdata())
    return mask, colour


# ---------------------------------------------------------------- output

def preview(path, size, mask, colour):
    """The tile as the Apps tab draws it (the accent on the surface, or
    the colour icon on it), in both themes, at twice the size."""
    Image = _pillow()
    pad, tile = 16, size + 24
    cols = 2 if colour else 1
    img = Image.new('RGB', (cols * (tile + pad) + pad, 2 * (tile + pad) + pad))
    for t, (page, surface, accent) in enumerate(THEMES):
        y0 = pad + t * (tile + pad)
        img.paste(page, (0, 0 if t == 0 else y0 - pad // 2, img.size[0],
                         img.size[1] if t else y0 + tile + pad // 2))
        for c in range(cols):
            x0 = pad + c * (tile + pad)
            img.paste(surface, (x0, y0, x0 + tile, y0 + tile))
            for y in range(size):
                for x in range(size):
                    px = (x0 + 12 + x, y0 + 12 + y)
                    if c == 0:
                        a = mask[y * size + x] / 255.0
                        img.putpixel(px, tuple(int(s + (k - s) * a) for s, k
                                               in zip(surface, accent)))
                    else:
                        img.putpixel(px, x7icon.from565(x7icon.to565(
                            *colour[y * size + x])))
    img.resize((img.size[0] * 2, img.size[1] * 2), Image.NEAREST).save(path)


def main(argv):
    ap = argparse.ArgumentParser(
        prog='mkicon.py', description='X7 Game app icons (.x7i, .x7c) '
        'from a PNG or an SVG', epilog='Formats: tools/apps/x7icon.py, '
        'docs/APP-PLATFORM.md 1.3.')
    ap.add_argument('art')
    ap.add_argument('mask', help='the themed icon to write (icon.x7i)')
    ap.add_argument('--colour', '--color', dest='colour',
                    help='also the full-colour icon (icon.x7c)')
    ap.add_argument('--size', type=int, default=64)
    ap.add_argument('--invert', action='store_true')
    ap.add_argument('--no-trim', dest='trim', action='store_false')
    ap.add_argument('--margin', type=int, default=0)
    ap.add_argument('--bg', default='FFFFFF')
    ap.add_argument('--preview')
    a = ap.parse_args(argv)
    if a.size not in x7icon.ICON_SIZES:
        fail('--size is 32, 48 or 64 (the console draws these)')
    if not 0 <= a.margin < a.size // 3:
        fail('--margin is 0 to %d' % (a.size // 3 - 1))
    if not re.fullmatch(r'#?[0-9A-Fa-f]{6}', a.bg):
        fail('--bg is RRGGBB')
    h = a.bg.lstrip('#')
    bg = (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))
    if a.art.lower().endswith('.svg'):
        mask, colour = from_svg(a.art, a.size, a.margin, bool(a.colour), bg)
    else:
        mask, colour = from_picture(a.art, a.size, a.margin, a.invert,
                                    a.trim, bool(a.colour), bg)
    if not any(mask):
        fail('the mask came out empty: is the shape dark on light? '
             '(--invert for light on dark)')
    x7icon.write(a.mask, x7icon.encode_mask(a.size, a.size, mask))
    print(x7icon.describe(a.mask))
    if a.colour:
        x7icon.write(a.colour, x7icon.encode_colour(
            a.size, a.size, [x7icon.to565(*p) for p in colour]))
        print(x7icon.describe(a.colour))
    if a.preview:
        preview(a.preview, a.size, mask, colour)
        print('%s: the tile in the light and the dark theme' % a.preview)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
