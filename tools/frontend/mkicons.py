# SPDX-License-Identifier: GPL-3.0-or-later
"""
mkicons.py - generate the x7-frontend icon masks from the design file
(dev time; the build needs neither this script nor the design file, the
generated header is committed).

    python3 tools/frontend/mkicons.py document.json OUT.h

OUT.h is br2-external/package/x7-frontend/src/icons_data.h, included by
icons.c. The design is a Figma-like document whose "Settings" frame has
one "Settings Entry" group per row; the row's vector is the icon. Each
vector is a network of vertices and cubic Bezier segments, filled by the
winding rule of its regions.

The icons the design has no vector for (About, the chevron, the tick, the
sun, the Customization palette, the volume pill's speakers) are built
here from the same kind of
paths, in design units where
the icon is 46 px tall. Every icon is rendered at the heights the pages
use; the mask keeps its aspect and is centred in a pixel-aligned box.
Rendering supersamples 8x8 and writes 8-bit coverage, so the console only
has to blend a mask in one colour, the way it blends glyphs.
"""
import json
import math
import os
import re
import sys

HEIGHTS = (12, 16, 24, 46)    # the sizes the pages draw icons at
DESIGN_H = 46.0               # design units; the heights scale from this
SS = 8                        # supersampling per axis
CURVE_STEPS = 24              # flattening of one cubic segment

# icon enum value -> (name in the design file, generated C name)
DESIGN_ICONS = {
    'BATTERY': ('Battery', 'battery'),
    'STORAGE': ('Storage', 'storage'),
    'DISPLAY': ('Display', 'display'),
    'SECURITY': ('Security', 'security'),
    'SYSTEM': ('System', 'system'),
}


def cubic(p0, p1, p2, p3, n):
    """n+1 points of the cubic from p0 to p3 (control points p1, p2)."""
    out = []
    for i in range(n + 1):
        t = i / float(n)
        u = 1.0 - t
        out.append((u * u * u * p0[0] + 3 * u * u * t * p1[0] +
                    3 * u * t * t * p2[0] + t * t * t * p3[0],
                    u * u * u * p0[1] + 3 * u * u * t * p1[1] +
                    3 * u * t * t * p2[1] + t * t * t * p3[1]))
    return out


def flatten(network):
    """The region loops as polylines: [(winding, [loop, ...]), ...]."""
    v = [(float(p['x']), float(p['y'])) for p in network['vertices']]
    lines = []
    for seg in network['segments']:
        a, b = v[seg['a']], v[seg['b']]
        ta = (float(seg['ta'][0]), float(seg['ta'][1]))
        tb = (float(seg['tb'][0]), float(seg['tb'][1]))
        if ta == (0.0, 0.0) and tb == (0.0, 0.0):
            lines.append([a, b])
        else:
            lines.append(cubic(a, (a[0] + ta[0], a[1] + ta[1]),
                               (b[0] + tb[0], b[1] + tb[1]), b,
                               CURVE_STEPS))
    regions = []
    for r in network['regions']:
        loops = []
        for loop in r['loops']:
            pts = []
            for i in loop:
                pts += lines[i][1:] if pts else lines[i]
            loops.append(pts)
        regions.append((r['winding'], loops))
    return regions


def winding_at(loops, px, py):
    """The winding number of the loops around (px, py)."""
    wn = 0
    for loop in loops:
        for a, b in zip(loop, loop[1:] + loop[:1]):
            if a[1] <= py:
                if b[1] > py and \
                   (b[0] - a[0]) * (py - a[1]) - (px - a[0]) * (b[1] - a[1]) > 0:
                    wn += 1
            elif b[1] <= py and \
                    (b[0] - a[0]) * (py - a[1]) - \
                    (px - a[0]) * (b[1] - a[1]) < 0:
                wn -= 1
    return wn


def inside(regions, px, py):
    """Filled according to every region's own winding rule."""
    for winding, loops in regions:
        wn = winding_at(loops, px, py)
        if winding == 'evenOdd':
            if wn & 1:
                return True
        elif wn != 0:
            return True
    return False


def render(regions, width, height):
    """A width x height alpha mask, supersampled, content centred."""
    w_out = max(1, int(math.ceil(width * height / DESIGN_H - 1e-9)))
    h_out = height
    scale = height / DESIGN_H
    pad = (w_out / scale - width) / 2.0        # centre the aspect
    mask = bytearray(w_out * h_out)
    step = 1.0 / SS
    for py in range(h_out):
        for px in range(w_out):
            hits = 0
            for sy in range(SS):
                y = (py + (sy + 0.5) * step) / scale
                for sxi in range(SS):
                    x = (px + (sxi + 0.5) * step - pad) / scale
                    if inside(regions, x, y):
                        hits += 1
            if hits:
                a = (hits * 255 + SS * SS // 2) // (SS * SS)
                mask[py * w_out + px] = a if a < 255 else 255
    return w_out, h_out, bytes(mask)


def circle(cx, cy, r, n=64, ccw=False):
    pts = []
    for i in range(n):
        a = 2.0 * math.pi * (i if not ccw else -i) / n
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def rounded_rect(x0, y0, x1, y1, r, n=6):
    """A rounded rectangle, clockwise, corners approximated by n steps."""
    pts = []
    for cx, cy, a0, a1 in ((x1 - r, y0 + r, -90, 0),
                           (x1 - r, y1 - r, 0, 90),
                           (x0 + r, y1 - r, 90, 180),
                           (x0 + r, y0 + r, 180, 270)):
        for i in range(n + 1):
            a = math.radians(a0 + (a1 - a0) * i / float(n))
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def stroke(points, width):
    """A polyline as a filled outline with a flat cap at both ends."""
    half = width / 2.0
    normals = []
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        dx, dy = x1 - x0, y1 - y0
        d = math.hypot(dx, dy)
        normals.append((-dy / d, dx / d))
    left, right = [], []
    for i, (x, y) in enumerate(points):
        if i == 0:
            n = normals[0]
            m = n
        elif i == len(points) - 1:
            n = normals[-1]
            m = n
        else:
            n0, n1 = normals[i - 1], normals[i]
            mx, my = n0[0] + n1[0], n0[1] + n1[1]
            d = math.hypot(mx, my)
            if d < 1e-6:                 # a U-turn: keep the previous side
                m = n0
            else:
                m = (mx / d, my / d)
                # a miter is longer than the half width by 1/cos(half angle)
                k = half / max(0.25, m[0] * n0[0] + m[1] * n0[1])
                left.append((x + m[0] * k, y + m[1] * k))
                right.append((x - m[0] * k, y - m[1] * k))
                continue
        left.append((x + m[0] * half, y + m[1] * half))
        right.append((x - m[0] * half, y - m[1] * half))
    return left + right[::-1]


def design_icons():
    """The icons the design file does not have, as (width, regions)."""
    cross = [(11.0, 29.5), (14.0, 29.5), (14.0, 26.0), (19.0, 26.0),
             (19.0, 29.5), (22.0, 29.5), (22.0, 34.5), (19.0, 34.5),
             (19.0, 38.0), (14.0, 38.0), (14.0, 34.5), (11.0, 34.5)]
    handheld = [
        rounded_rect(6.0, 2.0, 36.0, 44.0, 4.0),                 # body
        rounded_rect(10.0, 6.0, 32.0, 40.0, 1.5)[::-1],          # body hole
        rounded_rect(12.0, 7.0, 30.0, 21.0, 1.5),                # screen
        rounded_rect(15.0, 10.0, 27.0, 18.0, 0.5)[::-1],         # screen hole
        cross,                                                   # D-pad
        circle(27.0, 28.5, 2.4, n=24),                           # buttons
        circle(27.0, 35.0, 2.4, n=24),
    ]
    sun_outer = [(23.0, 0.0), (29.82, 6.72), (39.28, 6.72), (39.28, 16.18),
                 (46.0, 23.0), (39.28, 29.82), (39.28, 39.28),
                 (29.82, 39.28), (23.0, 46.0), (16.18, 39.28),
                 (6.72, 39.28), (6.72, 29.82), (0.0, 23.0),
                 (6.72, 16.18), (6.72, 6.72), (16.18, 6.72)]
    sun_inner = [(23.0, 5.7), (17.91, 10.79), (10.79, 10.79),
                 (10.79, 17.91), (5.7, 23.0), (10.79, 28.09),
                 (10.79, 35.21), (17.91, 35.21), (23.0, 40.3),
                 (28.09, 35.21), (35.21, 35.21), (35.21, 28.09),
                 (40.3, 23.0), (35.21, 17.91), (35.21, 10.79),
                 (28.09, 10.79)]
    # a painter's palette: a ring as thick as the handheld's body, four
    # paint dots, and the thumb hole as a small ring at the lower right
    palette = [
        ('evenOdd', [circle(23.0, 23.0, 21.0), circle(23.0, 23.0, 17.0)]),
        ('nonZero', [circle(13.5, 21.0, 3.0, n=24),
                     circle(18.0, 12.5, 3.0, n=24),
                     circle(28.0, 12.5, 3.0, n=24),
                     circle(32.5, 21.0, 3.0, n=24)]),
        ('evenOdd', [circle(29.0, 31.0, 5.5, n=32),
                     circle(29.0, 31.0, 2.3, n=32)]),
    ]
    # the volume pill's speaker: a body and its cone, 0 to 3 sound waves
    # (arcs as thick as the chevron's stroke), or a cross for muted
    speaker = [(6.0, 17.0), (14.0, 17.0), (25.0, 8.0), (25.0, 38.0),
               (14.0, 29.0), (6.0, 29.0)]

    def wave(r):
        pts = [(25.0 + r * math.cos(math.radians(a)),
                23.0 + r * math.sin(math.radians(a)))
               for a in range(-50, 51, 5)]
        return stroke(pts, 3.4)

    def volume(n):
        return [('nonZero', [speaker] + [wave(r) for r in
                                         (7.5, 13.0, 18.5)[:n]])]
    mute = [('nonZero', [speaker, stroke([(31.0, 17.0), (43.0, 29.0)], 3.4),
                         stroke([(43.0, 17.0), (31.0, 29.0)], 3.4)])]
    # About handheld's Device facts cards (docs: aboutcards.c): five
    # outline icons in the palette's weight (a 4 unit ring), each an object
    # of the console. 46 units high like the rest; the width is the art's.
    def rect(x0, y0, x1, y1):
        return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]

    def ring(x0, y0, x1, y1, r, t=4.0):
        return [rounded_rect(x0, y0, x1, y1, r),
                rounded_rect(x0 + t, y0 + t, x1 - t, y1 - t, max(r - t, 0.8))[::-1]]
    # the processor: a package with a die and three pins a side
    chip = ring(9.0, 9.0, 37.0, 37.0, 3.0) + [rounded_rect(17.5, 17.5, 28.5, 28.5, 1.5)]
    for p in (14.0, 21.5, 29.0):
        chip += [rect(p, 2.0, p + 3.0, 10.0), rect(p, 36.0, p + 3.0, 44.0),
                 rect(2.0, p, 10.0, p + 3.0), rect(36.0, p, 44.0, p + 3.0)]
    # the memory: a module with three chips and a row of contacts, a gap
    # in the middle of them (the key notch)
    ram = ring(1.0, 8.0, 45.0, 32.0, 3.0) + [
        rect(7.0, 14.0, 15.0, 26.0), rect(19.0, 14.0, 27.0, 26.0),
        rect(31.0, 14.0, 39.0, 26.0)]
    for c in (5.0, 10.2, 15.4, 20.6, 28.0, 33.2, 38.4):
        ram.append(rect(c, 33.0, c + 3.0, 40.0))
    # the card: a chamfered corner, the contacts as three bars in it
    card = [[(9.0, 2.0), (29.0, 2.0), (37.0, 10.0), (37.0, 44.0), (9.0, 44.0)],
            [(13.0, 6.0), (13.0, 40.0), (33.0, 40.0), (33.0, 11.7),
             (27.3, 6.0)]] + [rect(c, 10.0, c + 3.0, 20.0)
                              for c in (15.5, 20.5, 25.5)]
    # the display: a frame round the picture, on a short stand
    screen = ring(2.0, 4.0, 44.0, 34.0, 3.0) + [
        rect(20.0, 34.0, 26.0, 39.0), rect(13.0, 39.0, 33.0, 43.0)]
    # the battery: its case with the terminal at the end and three cells
    battery = ring(1.0, 11.0, 39.0, 35.0, 3.0) + [
        rect(39.0, 18.0, 45.0, 28.0), rect(7.0, 17.0, 14.0, 29.0),
        rect(16.0, 17.0, 23.0, 29.0), rect(25.0, 17.0, 32.0, 29.0)]
    return {
        'FACT_CPU': (46.0, [('nonZero', chip)]),
        'FACT_RAM': (46.0, [('nonZero', ram)]),
        'FACT_SD': (46.0, [('nonZero', card)]),
        'FACT_SCREEN': (46.0, [('nonZero', screen)]),
        'FACT_BATTERY': (46.0, [('nonZero', battery)]),
        'VOL0': (46.0, volume(0)),
        'VOL1': (46.0, volume(1)),
        'VOL2': (46.0, volume(2)),
        'VOL3': (46.0, volume(3)),
        'MUTE': (46.0, mute),
        'ABOUT': (42.0, [('nonZero', handheld)]),
        'CHEVRON': (26.0, [('nonZero',
                            [stroke([(5.0, 7.0), (19.0, 23.0),
                                     (5.0, 39.0)], 4.6)])]),
        'CHECK': (46.0, [('nonZero',
                          [stroke([(9.0, 25.0), (19.0, 35.0),
                                   (38.0, 12.0)], 4.6)])]),
        'SUN': (46.0, [('nonZero', [sun_outer, sun_inner])]),
        'PALETTE': (46.0, palette),
    }


# the Apps tab's icons: assets/icons/<stem>.svg (one path on a 48 x 48
# view box, fill-rule evenodd; mkicons.py there writes them)
SVG_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       '..', '..', 'assets', 'icons')
SVG_ICONS = {'APP_RETROARCH': 'retroarch', 'APP_PCSX4ALL': 'pcsx4all',
             'APP_FILES': 'files'}
SVG_BOX = 48.0


def svg_arc(p0, rx, ry, phi, large, sweep, p1, n=24):
    """The points of an SVG elliptical arc from p0 to p1 (the endpoint
    form converted to the centre form), p0 excluded."""
    if rx == 0 or ry == 0 or p0 == p1:
        return [p1]
    rx, ry = abs(rx), abs(ry)
    c, s = math.cos(math.radians(phi)), math.sin(math.radians(phi))
    dx, dy = (p0[0] - p1[0]) / 2.0, (p0[1] - p1[1]) / 2.0
    x1, y1 = c * dx + s * dy, -s * dx + c * dy
    lam = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry)
    if lam > 1:
        rx, ry = rx * math.sqrt(lam), ry * math.sqrt(lam)
    num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1
    den = rx * rx * y1 * y1 + ry * ry * x1 * x1
    k = math.sqrt(max(0.0, num / den)) if den else 0.0
    if large == sweep:
        k = -k
    cx1, cy1 = k * rx * y1 / ry, -k * ry * x1 / rx
    cx = c * cx1 - s * cy1 + (p0[0] + p1[0]) / 2.0
    cy = s * cx1 + c * cy1 + (p0[1] + p1[1]) / 2.0

    def ang(ux, uy, vx, vy):
        a = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
        return a

    t1 = ang(1, 0, (x1 - cx1) / rx, (y1 - cy1) / ry)
    dt = ang((x1 - cx1) / rx, (y1 - cy1) / ry,
             (-x1 - cx1) / rx, (-y1 - cy1) / ry)
    if not sweep and dt > 0:
        dt -= 2 * math.pi
    elif sweep and dt < 0:
        dt += 2 * math.pi
    pts = []
    for i in range(1, n + 1):
        t = t1 + dt * i / float(n)
        ex, ey = rx * math.cos(t), ry * math.sin(t)
        pts.append((c * ex - s * ey + cx, s * ex + c * ey + cy))
    pts[-1] = p1
    return pts


def svg_path(d):
    """The loops of an SVG path (M L H V C A Z, absolute or relative)."""
    toks = re.findall(r'[MmLlHhVvCcAaZz]|-?(?:\d+\.?\d*|\.\d+)(?:[eE]-?\d+)?',
                      d)
    loops, cur, pos, start, cmd, i = [], [], (0.0, 0.0), (0.0, 0.0), 'M', 0

    def num():
        nonlocal i
        v = float(toks[i])
        i += 1
        return v

    while i < len(toks):
        if toks[i].isalpha():
            cmd = toks[i]
            i += 1
            if cmd in 'Zz':
                if cur:
                    loops.append(cur)
                cur, pos = [], start
                continue
        rel = cmd.islower()
        up = cmd.upper()
        ox, oy = pos if rel else (0.0, 0.0)
        if up == 'M':
            if cur:
                loops.append(cur)
            pos = (ox + num(), oy + num())
            start, cur = pos, [pos]
            cmd = 'l' if rel else 'L'	# more pairs are lines
        elif up == 'L':
            pos = (ox + num(), oy + num())
            cur.append(pos)
        elif up == 'H':
            pos = ((ox if rel else 0.0) + num(), pos[1])
            cur.append(pos)
        elif up == 'V':
            pos = (pos[0], (oy if rel else 0.0) + num())
            cur.append(pos)
        elif up == 'C':
            p1 = (ox + num(), oy + num())
            p2 = (ox + num(), oy + num())
            p3 = (ox + num(), oy + num())
            cur += cubic(pos, p1, p2, p3, CURVE_STEPS)[1:]
            pos = p3
        elif up == 'A':
            rx, ry, phi = num(), num(), num()
            large, sweep = int(num()), int(num())
            p1 = (ox + num(), oy + num())
            cur += svg_arc(pos, rx, ry, phi, large, sweep, p1)
            pos = p1
        else:
            raise SystemExit('svg path: %r not handled' % cmd)
    if cur:
        loops.append(cur)
    return loops


def svg_icons():
    """The Apps tab's icons from their SVG files, scaled to the design
    units (46 high for the 48 view box)."""
    out = {}
    k = DESIGN_H / SVG_BOX
    for enum, stem in SVG_ICONS.items():
        text = open(os.path.join(SVG_DIR, stem + '.svg')).read()
        m = re.search(r'<path[^>]*\sd="([^"]+)"', text)
        if not m:
            raise SystemExit('%s.svg: no path' % stem)
        rule = 'evenOdd' if 'evenodd' in text else 'nonZero'
        loops = [[(x * k, y * k) for x, y in loop]
                 for loop in svg_path(m.group(1))]
        out[enum] = (SVG_BOX * k, [(rule, loops)])
    return out


def find_settings(doc):
    for node in doc['nodes'].values():
        if node.get('type') == 'frame' and node.get('name') == 'Settings':
            return node
    raise SystemExit('no Settings frame in the document')


def text_of(node, doc):
    if node.get('type') == 'text':
        return node.get('characters')
    for c in node.get('children', []):
        s = text_of(doc['nodes'][str(c)], doc)
        if s:
            return s
    return None


def design_from_file(doc):
    frame = find_settings(doc)
    out = {}
    for cid in frame.get('children', []):
        group = doc['nodes'][str(cid)]
        if group.get('type') != 'group' or group.get('name') != 'Settings Entry':
            continue
        label = text_of(group, doc) or ''
        vector = next((doc['nodes'][str(g)] for g in group.get('children', [])
                       if doc['nodes'][str(g)].get('type') == 'vector'), None)
        if vector is None:
            continue
        for enum, (design_name, _) in DESIGN_ICONS.items():
            if label.startswith(design_name):
                regions = flatten(vector['network'])
                out[enum] = (float(vector['width']), regions)
                break
        else:
            print('warning: unknown Settings Entry %r' % label, file=sys.stderr)
    missing = [e for e in DESIGN_ICONS if e not in out]
    if missing:
        raise SystemExit('missing icons in the design: %s' % ', '.join(missing))
    return out


def icon_enum_order(path):
    """The ICON_* names of icons.h, in enum order."""
    text = open(path).read()
    match = re.search(r'enum\s+icon_id\s*\{(.*?)\};', text, re.S)
    if not match:
        raise SystemExit('%s: no enum icon_id' % path)
    names = re.findall(r'ICON_([A-Z0-9_]+)', match.group(1))
    return [n for n in names if n != 'COUNT']


HEADER = """\
// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * GENERATED FILE - do not edit.
 *
 * Built by tools/frontend/mkicons.py from the design file:
 *
 *   python3 tools/frontend/mkicons.py document.json \\
 *       br2-external/package/x7-frontend/src/icons_data.h
 *
 * One 8-bit coverage mask per icon and rendered height, rows of w bytes.
 * The design's own vectors supply the settings icons; the Apps tab's come
 * from assets/icons/<stem>.svg; the rest are drawn in the same weight in
 * mkicons.py. The masks are stored at the heights
 * the pages use, so drawing blends a mask in one colour like a glyph.
 */
#ifndef X7_ICONS_DATA_H
#define X7_ICONS_DATA_H

#include <stdint.h>

#include "icons.h"

struct x7_icon_img {
\tuint32_t off;\t\t/* first byte in x7_icon_alpha[] */
\tuint8_t w, h;\t\t/* mask size */
};
"""

FOOTER = """\
#endif /* X7_ICONS_DATA_H */
"""


def main(argv):
    if len(argv) != 3:
        print('usage: mkicons.py document.json OUT.h', file=sys.stderr)
        return 2
    with open(argv[1]) as f:
        doc = json.load(f)
    icons = design_from_file(doc)
    icons.update(design_icons())
    icons.update(svg_icons())

    order = ['BATTERY', 'STORAGE', 'DISPLAY', 'SECURITY', 'SYSTEM',
             'ABOUT', 'CHEVRON', 'CHECK', 'SUN', 'PALETTE', 'VOL0', 'VOL1',
             'VOL2', 'VOL3', 'MUTE', 'APP_RETROARCH', 'APP_PCSX4ALL',
             'APP_FILES', 'FACT_CPU', 'FACT_RAM', 'FACT_SD', 'FACT_SCREEN',
             'FACT_BATTERY']
    header = os.path.join(os.path.dirname(os.path.abspath(argv[2])),
                          'icons.h')
    if os.path.exists(header):
        enum_order = icon_enum_order(header)
        if enum_order != order:
            raise SystemExit('icon order differs from icons.h: %r != %r'
                             % (order, enum_order))
    else:
        print('warning: %s not found, icon order not checked' % header,
              file=sys.stderr)
    images = {}
    masks = {}
    alpha = bytearray()
    for enum in order:
        width, regions = icons[enum]
        rows = []
        for h in HEIGHTS:
            w, hh, mask = render(regions, width, h)
            if not any(mask):
                raise SystemExit('%s at %d px rendered empty' % (enum, h))
            rows.append((len(alpha), w, hh))
            alpha += mask
        images[enum] = rows
        masks[enum] = mask
    for i, a in enumerate(order):
        for b in order[i + 1:]:
            if masks[a] == masks[b]:
                raise SystemExit('%s and %s render the same mask' % (a, b))

    with open(argv[2], 'w', newline='\n') as f:
        f.write(HEADER)
        f.write('\nstatic const uint8_t x7_icon_heights[%d] = { %s };\n\n'
                % (len(HEIGHTS), ', '.join(str(h) for h in HEIGHTS)))
        f.write('static const uint8_t x7_icon_alpha[] = {\n')
        for i in range(0, len(alpha), 16):
            f.write('\t' + ' '.join('0x%02X,' % b for b in alpha[i:i + 16]) +
                    '\n')
        f.write('};\n\n')
        f.write('static const struct x7_icon_img x7_icon_images[ICON_COUNT]'
                '[%d] = {\n' % len(HEIGHTS))
        for enum in order:
            cells = ', '.join('{ %d, %d, %d }' % r for r in images[enum])
            f.write('\t[ICON_%s] = { %s },\n' % (enum, cells))
        f.write('};\n\n')
        f.write(FOOTER)
    for enum in order:
        print('%-8s %s' % (enum, ', '.join('%dx%d' % (w, h)
                                           for _, w, h in images[enum])))
    print('wrote %s (%d alpha bytes)' % (argv[2], len(alpha)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
