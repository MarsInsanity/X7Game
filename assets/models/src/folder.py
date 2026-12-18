# SPDX-License-Identifier: GPL-3.0-or-later
"""
The folder: a sub-folder of a system's games, as the game list shows it.
A file folder in the look of the familiar flat folder icon:

  - the back, with its tab on the left and a soft slope down to its top;
  - the front flap, open a little: a slanted panel (its top further right
    than its bottom, as the icon draws an open folder) with a step up to
    its own tab on the right;
  - between them a pocket, where the games inside stand: up to three of
    the system's cartridges (discs, cards) peek out over the flap, so the
    folder shows what it holds. tools/models/folder.py places them, by
    the slots in folder/folder.json.
  - An empty folder shows two paper sheets instead (the group `papers`).

The colours follow the accent (folder.json "accent"): the flap and the
back take the accent's hue, the flap lighter. As built, the folder is the
icon's yellow, its back #EDAF01 and its flap #FFCE01.

15 x 13.6 cm (the back); the flap reaches 2.85 cm further right at its
top. The pocket is 1.8 cm deep at the bottom and opens to 2.9 cm at the
flap's top (the flap leans 6 degrees forward). Centimetres, y up, the
front +Z, standing on y = 0, the back's front face at z = 0.

Groups:
  body    the back, the flap and the pocket's floor
  papers  the two sheets, drawn only when no games are shown

The outlines are traced from the reference drawing in its own pixels (a
740 px square, y down), 522 px of back to 15 cm.
"""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', '..', 'tools', 'models'))
from x7model import Model, color_name, material, save_json  # noqa: E402

BACK = (237, 175, 1)            # the back: a deeper yellow
FRONT = (255, 206, 1)           # the flap
PAPER = (255, 255, 255)
PAPER_GREY = (228, 234, 234)    # the sheet behind

S = 15.0 / 522                  # cm per pixel of the reference
CX, BOT = 329, 607              # the back's centre and bottom, in its pixels
T = 0.22                        # the back's and the flap's thickness
D = 1.8                         # the pocket's depth at the bottom
LEAN = math.radians(6)          # the flap leans forward this much (more, and it turns
                                # from the light and darker than the back)
SEG = 3                         # segments per rounded corner

# (x, y, corner radius), all in the reference's pixels, round the outline
BACK_OUT = [(68, 607, 22), (590, 607, 22), (590, 193, 24), (362, 193, 18),
            (280, 132, 18), (68, 132, 24)]
# the flap: its sides slant 0.28 px right per px up, both the same
FLAP_OUT = [(62, 607, 22), (579, 607, 22), (678, 254, 22), (484, 254, 16),
            (404, 300, 16), (145, 300, 16)]
SHEETS = [  # x0, x1, top (px), z (cm), colour: the grey one behind
    (112, 552, 226, 0.10, PAPER_GREY),
    (122, 562, 238, 0.30, PAPER),
]
SHEET_BOTTOM = 520


def cm(px, py):
    return ((px - CX) * S, (BOT - py) * S)


def rounded(outline):
    """the outline (x, y, r) in pixels -> cm points, each corner rounded
    with a fillet of radius r (SEG segments)"""
    pts = [cm(x, y) for x, y, _ in outline]
    rad = [r * S for _, _, r in outline]
    out = []
    n = len(pts)
    for i in range(n):
        p, a, b = pts[i], pts[i - 1], pts[(i + 1) % n]
        ua = (a[0] - p[0], a[1] - p[1])
        ub = (b[0] - p[0], b[1] - p[1])
        la, lb = math.hypot(*ua), math.hypot(*ub)
        ua, ub = (ua[0] / la, ua[1] / la), (ub[0] / lb, ub[1] / lb)
        th = math.acos(max(-1.0, min(1.0, ua[0] * ub[0] + ua[1] * ub[1])))
        t = min(rad[i] / math.tan(th / 2), 0.45 * la, 0.45 * lb)
        r = t * math.tan(th / 2)
        bis = (ua[0] + ub[0], ua[1] + ub[1])
        lbis = math.hypot(*bis)
        bis = (bis[0] / lbis, bis[1] / lbis)
        c = (p[0] + bis[0] * r / math.sin(th / 2), p[1] + bis[1] * r / math.sin(th / 2))
        t1 = (p[0] + ua[0] * t, p[1] + ua[1] * t)
        t2 = (p[0] + ub[0] * t, p[1] + ub[1] * t)
        a1 = math.atan2(t1[1] - c[1], t1[0] - c[0])
        a2 = math.atan2(t2[1] - c[1], t2[0] - c[0])
        da = (a2 - a1 + math.pi) % (2 * math.pi) - math.pi     # the short way round
        for k in range(SEG + 1):
            ang = a1 + da * k / SEG
            out.append((c[0] + r * math.cos(ang), c[1] + r * math.sin(ang)))
    return out


def flap_point(x, yl, front):
    """a point of the flap: x, and yl up the flap from its bottom edge; on
    its inner face (front False) or its outer face"""
    y, z = yl * math.cos(LEAN) + T * math.sin(LEAN), D + yl * math.sin(LEAN)   # lifted: its outer edge on y = 0
    if front:
        y, z = y - T * math.sin(LEAN), z + T * math.cos(LEAN)
    return (x, y, z)


def build():
    m = Model('folder', 'folder')

    # the back: z from -T to 0
    m.extrude_xy(rounded(BACK_OUT), -T, 0.0, BACK)

    # the flap, leaning forward from its bottom edge
    out = rounded(FLAP_OUT)
    if sum(out[i][0] * out[(i + 1) % len(out)][1] - out[(i + 1) % len(out)][0] * out[i][1]
           for i in range(len(out))) < 0:
        out.reverse()                              # counter-clockwise seen from the front
    nf = (0.0, -math.sin(LEAN), math.cos(LEAN))
    m.polygon([flap_point(x, y, True) for x, y in out], FRONT, normal=nf)
    m.polygon([flap_point(x, y, False) for x, y in out], FRONT, normal=(0.0, -nf[1], -nf[2]))
    for i in range(len(out)):
        (xa, ya), (xb, yb) = out[i], out[(i + 1) % len(out)]
        m.quad(flap_point(xa, ya, True), flap_point(xa, ya, False),
               flap_point(xb, yb, False), flap_point(xb, yb, True), FRONT)

    # the pocket's floor, between the back and the flap
    x0, x1 = cm(68, BOT)[0], cm(579, BOT)[0]
    m.quad((x0, 0.0, D), (x1, 0.0, D), (x1, 0.0, 0.0), (x0, 0.0, 0.0), BACK)

    # the sheets of an empty folder: their faces and top edges
    with m.part('papers'):
        for px0, px1, top, z, col in SHEETS:
            (xa, ya), (xb, yb) = cm(px0, SHEET_BOTTOM), cm(px1, top)
            m.quad((xa, ya, z + 0.04), (xb, ya, z + 0.04), (xb, yb, z + 0.04), (xa, yb, z + 0.04), col)
            m.quad((xa, yb, z + 0.04), (xb, yb, z + 0.04), (xb, yb, z), (xa, yb, z), col)
    return m


def config():
    """folder.json: the accent's materials and the games' slots (see
    tools/models/folder.py)"""
    top_l = cm(0, 300)[1] * math.cos(LEAN)         # the flap's low top, its height
    return {
        'type': 'folder',
        'model': 'folder.obj',
        'view': [18, 8],
        'accent': {color_name(material(FRONT)): {'l': 0.56, 's': 1.5},
                   color_name(material(BACK)): {'l': 0.4, 's': 1.5}},
        'empty': ['papers'],
        'box': [6.0, 8.4],
        'depth_max': 0.5,
        'back': 0.12,
        'gap': 0.06,
        'sink': round(top_l - 0.9, 2),
        'slots': {
            '1': [{'x': 0.0, 'top': 13.4, 'roll': 0}],
            '2': [{'x': 2.2, 'top': 13.2, 'roll': -6}, {'x': -2.2, 'top': 12.9, 'roll': 7}],
            '3': [{'x': 0.2, 'top': 13.5, 'roll': 0}, {'x': -3.3, 'top': 12.6, 'roll': 10},
                  {'x': 3.6, 'top': 13.3, 'roll': -9}],
        },
    }


if __name__ == '__main__':
    m = build()
    path = m.save()
    save_json(os.path.join(os.path.dirname(path), 'folder.json'), config())
    print(m.stats())
