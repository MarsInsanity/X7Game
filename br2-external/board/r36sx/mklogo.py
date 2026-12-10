#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draw the X7 Game power-on picture (cubegm/xgame-logo.bmp).

  mklogo.py OUT.bmp

The bootloader shows this file at power-on. It is written in the stock
file's exact format (as NZEUS Deck's apps/bootlogo/make_bootlogo.py found):
the same 54-byte header (640x480, 32 bits, top row first), pixels as
blue, green, red, alpha=255, and the same total size (1,228,856 bytes).

The picture (docs/BOOT-SCREEN-HANDOFF.md, section 2): "X7" on the left on
black, and on the right the R36S in four of the frontend's colourways
(handheld.c), each standing in a slanted band of its own colour, a face
from the Easter egg (egg.c) on each screen. The handhelds are the
project's model (assets/models/settings/r36s.obj) rendered with the
models' own loader and renderer (tools/models/x7model.py, render.py),
imported from this repository: plain Python 3, no image libraries.
tools/mockups/bootscreen.py draws its mockup with picture() below, so this
file is the picture's one source. Takes about 5 s.

tests/bootlogo checks the output against docs/mockups/boot/boot_picture.png
and the colourways against handheld.c.
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
MODELS = os.path.join(REPO, 'tools', 'models')
sys.path.insert(0, MODELS)
try:
    import render as R      # noqa: E402  (imports x7model itself)
    import x7model as X     # noqa: E402
except ImportError as e:
    sys.exit('mklogo.py: the models\' renderer is not at %s (%s)' % (MODELS, e))

W, H = 640, 480
STOCK_HEADER = bytes.fromhex(
    '424d38c012000000000036000000280000008002000020feffff01002000'
    '0000000002c01200120b0000120b00000000000000000000')
STOCK_SIZE = 1228856


# ---------------------------------------------------------------- the canvas
class Canvas:
    """float RGB pixels, blended as gfx.c does (storagepage.py's cover())"""

    def __init__(self, w, h, bg):
        self.w, self.h = w, h
        self.scr = [[list(bg) for _ in range(w)] for _ in range(h)]

    def cover(self, x, y, c, a):
        if 0 <= x < self.w and 0 <= y < self.h and a > 0:
            a = min(1.0, a)
            p = self.scr[y][x]
            for k in range(3):
                p[k] = c[k] * a + p[k] * (1 - a)

    def polygon(self, pts, c, n=4):
        """even-odd fill, n x n samples a pixel"""
        xs, ys = [p[0] for p in pts], [p[1] for p in pts]
        for y in range(int(min(ys)), int(math.ceil(max(ys))) + 1):
            for x in range(int(min(xs)), int(math.ceil(max(xs))) + 1):
                hit = 0
                for j in range(n):
                    for i in range(n):
                        px, py = x + (i + 0.5) / n, y + (j + 0.5) / n
                        inside = False
                        for k in range(len(pts)):
                            (ax, ay), (bx, by) = pts[k], pts[k - 1]
                            if (ay > py) != (by > py) and px < ax + (py - ay) * (bx - ax) / (by - ay):
                                inside = not inside
                        hit += inside
                self.cover(x, y, c, hit / (n * n))

    def stroke(self, pts, width, c):
        """gfx_stroke(): each pixel once, by its distance to the nearest segment"""
        h = width / 2
        xs, ys = [q[0] for q in pts], [q[1] for q in pts]
        segs = list(zip(pts, pts[1:])) if len(pts) > 1 else [(pts[0], pts[0])]
        for y in range(int(math.floor(min(ys) - h)) - 1, int(math.ceil(max(ys) + h)) + 2):
            for x in range(int(math.floor(min(xs) - h)) - 1, int(math.ceil(max(xs) + h)) + 2):
                px, py = x + 0.5, y + 0.5
                best = 1e30
                for (ax, ay), (bx, by) in segs:
                    vx, vy, wx, wy = bx - ax, by - ay, px - ax, py - ay
                    l2 = vx * vx + vy * vy
                    t = 0.0 if l2 <= 0 else max(0.0, min(1.0, (wx * vx + wy * vy) / l2))
                    dx, dy = wx - t * vx, wy - t * vy
                    best = min(best, dx * dx + dy * dy)
                cov = h + 0.5 - math.sqrt(best)
                if cov > 0:
                    self.cover(x, y, c, min(1.0, cov))

    def pixels(self):
        return [[tuple(int(round(v)) for v in q) for q in row] for row in self.scr]


# ---------------------------------------------------------------- the X7 mark
# Units: 100 high, y up, origin bottom left. An X of two crossing bars and a
# 7 whose stem runs parallel to the X's rising bar (0.52 across per 1 up).
# Polygons only, so anything that can fill a polygon can draw it. (Only on
# this picture for now.)
X_BARS = [[(0, 0), (24, 0), (76, 100), (52, 100)],
          [(52, 0), (76, 0), (24, 100), (0, 100)]]
SEVEN = [(90, 100), (166, 100), (114, 0), (90, 0), (131.6, 80), (90, 80)]
MARK_W = 166.0


def mark(cv, cx, top, height, col_x, col_7):
    """the mark, centred on cx, its top at `top`, `height` pixels high"""
    s = height / 100.0
    x0 = cx - MARK_W * s / 2

    def tr(pts):
        return [(x0 + u * s, top + (100 - v) * s) for u, v in pts]
    for bar in X_BARS:
        cv.polygon(tr(bar), col_x)
    cv.polygon(tr(SEVEN), col_7)


# ---------------------------------------------------------------- the handheld
# The project's R36S (assets/models/settings/r36s.obj, made by
# settings_r36s.py) in the frontend's colourways: handheld.c's shell colour
# and opacity in eighths (tests/bootlogo compares them with handheld.c).
# The shell is the model's one glass material (g_7359DE_4, r36s.json
# "shell"); r3d swaps it the same way.
R36S_OBJ = os.path.join(REPO, 'assets', 'models', 'settings', 'r36s.obj')

# four of handheld.c's colourways (its id, colour and opacity), left to
# right, the band each stands in (a deeper tone of the shell) and its face
F_SMILE, F_NEUTRAL, F_WORRIED, F_SAD, F_CRY = range(5)   # (^‿^) (-_-) (>_<) (ᵕ︵ᵕ) (T_T)
COLOURWAYS = [
    dict(id='transparent_purple', shell=(0x8C, 0x7B, 0xD6), op=4, band=(0x44, 0x3A, 0x94), face=F_SMILE),
    dict(id='transparent_orange', shell=(0xF0, 0x8A, 0x4B), op=4, band=(0xE0, 0x82, 0x46), face=F_WORRIED),
    dict(id='transparent_green', shell=(0x26, 0x90, 0x7E), op=4, band=(0x15, 0x84, 0x74), face=F_NEUTRAL),
    dict(id='transparent_blue', shell=(0x2F, 0x4F, 0xC0), op=4, band=(0x2A, 0x4C, 0xC4), face=F_SMILE),
]
DEVICE_LEAN = 20        # degrees; a little more than the bands
# The renderer lights a face turned to the viewer at 0.72 of its colour; the
# picture is made offline, so the device is brought back up to its colours.
LIFT = 1 / 0.718


def handheld(mdl, cw):
    shell = cw['shell'] + (('g', cw['op']) if cw['op'] < 8 else ())
    tris = [t[:3] + (shell if len(t[3]) > 3 and t[3][3] == 'g' else t[3],) + t[4:] for t in mdl['tris']]
    out = dict(mdl)
    out['tris'] = tris
    return out


def rolled(model, deg):
    """lean the model: its top towards +X by `deg`"""
    a = math.radians(deg)
    ca, sa = math.cos(a), math.sin(a)
    ys = [v[1] for v in model['verts']]
    cy = (min(ys) + max(ys)) / 2
    out = dict(model)
    out['verts'] = [(x * ca + (y - cy) * sa, -x * sa + (y - cy) * ca + cy, z) for x, y, z in model['verts']]
    return out


def matte(black, white):
    """the device's colour and coverage from renders over black and white"""
    out = []
    for rb, rw in zip(black, white):
        row = []
        for b, w in zip(rb, rw):
            a = 1.0 - sum(w[k] - b[k] for k in range(3)) / (3 * 255.0)
            if a < 0.02:
                row.append((0, 0, 0, 0))
                continue
            a = min(1.0, a)
            row.append(tuple(min(255, int(round(b[k] / a))) for k in range(3)) + (int(round(a * 255)),))
        out.append(row)
    return out


# ---------------------------------------------------------------- the faces
# egg.c's faces, ported: emoticons drawn as strokes in one ink on the
# R36S's pale LCD, 128 x 96 (FACE_W x FACE_H), as About's Easter egg shows
# them on the same model's screen.
FACE_W, FACE_H = 128, 96
LCD, INK, TEAR = (0xE4, 0xF3, 0xEE), (0x2A, 0x2F, 0x3A), (0x6E, 0xC6, 0xF0)


def arc(n, cx, cy, r, a0, a1, wob=0.0):
    """egg.c arc(): degrees, y down (90 is straight below)"""
    out = []
    for i in range(n):
        a = math.radians(a0 + (a1 - a0) * i / (n - 1))
        rr = r + wob * math.sin(6 * a)
        out.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    return out


def face_picture(k, tear=3):
    """egg.c face_paint() at full size (s = 1)"""
    cv = Canvas(FACE_W, FACE_H, LCD)
    w = 4.5
    cx, ey, my, e9 = FACE_W / 2, 38.0, 66.0, 9.0
    for d in (-1, 1):
        e = cx + d * 27
        if k == F_SMILE:
            cv.stroke(arc(9, e, ey + 5, e9, 205, 335), w, INK)
        elif k == F_NEUTRAL:
            cv.stroke([(e - e9, ey), (e + e9, ey)], w, INK)
        elif k == F_WORRIED:
            cv.stroke([(e + d * 7, ey - 7), (e - d * 6, ey), (e + d * 7, ey + 7)], w, INK)
        elif k == F_SAD:
            cv.stroke(arc(9, e, ey - 5, e9, 25, 155), w, INK)
        else:
            cv.stroke([(e - 10, ey - 6), (e + 10, ey - 6)], w, INK)
            cv.stroke([(e, ey - 6), (e, ey + 6)], w, INK)
            run = [(e + d * 7, ey + 10), (e + d * 7, ey + 16 + 4 * tear)]
            cv.stroke(run, w * 0.8, TEAR)
            cv.stroke(run[1:], w * 1.5, TEAR)
    if k == F_SMILE:
        mouth = arc(9, cx, my - 10, 10, 30, 150)
    elif k == F_NEUTRAL:
        mouth = [(cx - 10, my), (cx + 10, my)]
    elif k == F_WORRIED:
        mouth = [(cx - 12 + 2 * n, my + 2.5 * math.sin(n * 0.8)) for n in range(13)]
    elif k == F_SAD:
        mouth = arc(9, cx, my + 8, 10, 210, 330)
    else:
        mouth = arc(15, cx, my + 9, 11, 200, 340, 1.2)
    cv.stroke(mouth, w, INK)
    return cv.pixels()


# ---------------------------------------------------------------- the picture
LEAN = 120              # how far a band's edge moves right from the bottom to the top
BAND_W = 136            # a band's width along a row
BAND_X0 = 196           # the first band's left edge at the bottom row


def band_edge(k, y):
    """x of band k's left edge on row y"""
    return BAND_X0 + k * BAND_W + LEAN * (1 - y / (H - 1))


def shadow(cv, img, x0, y0, k):
    """a soft shadow of the device on its own band"""
    ih, iw = len(img), len(img[0])
    r = 7
    a = [[c[3] / 255.0 for c in row] for row in img]
    for _ in range(2):              # two box blurs
        b = [[sum(row[max(0, i - r):i + r + 1]) / (2 * r + 1) for i in range(iw)] for row in a]
        a = [[sum(b[jj][i] for jj in range(max(0, j - r), min(ih, j + r + 1))) / (2 * r + 1)
              for i in range(iw)] for j in range(ih)]
    for j in range(ih):
        y = y0 + j
        if not 0 <= y < H:
            continue
        lo, hi = band_edge(k, y), band_edge(k + 1, y)
        for i in range(iw):
            x = x0 + i
            if a[j][i] > 0.01 and lo <= x < hi:
                cv.cover(x, y, (0, 0, 0), 0.30 * a[j][i])


def picture():
    """the picture: 480 rows of 640 (r, g, b)"""
    cv = Canvas(W, H, (0, 0, 0))
    # the black field: a slight lift towards the first band, like a lit edge
    for y in range(H):
        e0 = band_edge(0, y)
        row = cv.scr[y]
        for x in range(int(e0) + 1):
            t = max(0.0, 1 - (e0 - x) / 260.0)
            v = 30 * t ** 2.2
            row[x] = [v, v, v * 1.08]
    # the bands, each a soft vertical gradient of its colour
    for k, cw in enumerate(COLOURWAYS):
        c = cw['band']
        for y in range(H):
            x0, x1 = band_edge(k, y), band_edge(k + 1, y)
            g = 1.06 - 0.12 * y / H
            col = [min(255, c[q] * g) for q in range(3)]
            for x in range(max(0, int(x0)), min(W, int(math.ceil(x1)))):
                cov = min(1.0, x + 1 - x0) if x < x0 + 1 else 1.0
                cv.cover(x, y, col, cov)
    # the X7 mark on the left
    mark(cv, 118, 196, 92, (0xF0, 0xF0, 0xF4), (0xB3, 0xAC, 0xFF))
    # the lineup
    base = X.load_model(R36S_OBJ)
    for k, cw in enumerate(COLOURWAYS):
        mdl = rolled(handheld(base, cw), DEVICE_LEAN)
        shot = R.image_sampler(face_picture(cw['face']))
        cam = R.Camera(-16, 6, [mdl['verts']], w=214, h=262)
        black = R.render(mdl, cam, sampler=shot, bg=(0, 0, 0), glow=0)
        white = R.render(mdl, cam, sampler=shot, bg=(255, 255, 255), glow=0)
        img = [[tuple(min(255, int(c[q] * LIFT)) for q in range(3)) + (c[3],) for c in row]
               for row in matte(black, white)]
        ys = [y for y, row in enumerate(img) if any(c[3] for c in row)]
        xs = [x for row in img for x, c in enumerate(row) if c[3]]
        img = [row[min(xs):max(xs) + 1] for row in img[min(ys):max(ys) + 1]]
        ih, iw = len(img), len(img[0])
        cyy = 246
        cxx = (band_edge(k, cyy) + band_edge(k + 1, cyy)) / 2
        x0, y0 = int(cxx - iw / 2), int(cyy - ih / 2)
        shadow(cv, img, x0 + 9, y0 + 12, k)
        for j, row in enumerate(img):
            y = y0 + j
            if not 0 <= y < H:
                continue
            lo, hi = band_edge(k, y), band_edge(k + 1, y)
            for i, c in enumerate(row):
                x = x0 + i
                if c[3] and lo <= x < hi:
                    cv.cover(x, y, c[:3], c[3] / 255.0)
    return cv.pixels()


# ---------------------------------------------------------------- the file
def bmp(rows):
    """the stock file: its header, rows top first, BGRA with alpha 255"""
    data = bytearray(STOCK_HEADER)
    for row in rows:
        for r, g, b in row:
            data += bytes((b, g, r, 255))
    data += bytes(STOCK_SIZE - len(data))
    assert len(data) == STOCK_SIZE
    return bytes(data)


def main(out):
    data = bmp(picture())
    tmp = out + '.tmp'
    with open(tmp, 'wb') as f:
        f.write(data)
    os.replace(tmp, out)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('usage: mklogo.py OUT.bmp')
    main(sys.argv[1])
