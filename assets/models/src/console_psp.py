# SPDX-License-Identifier: GPL-3.0-or-later
"""Sony PlayStation Portable (PSP-1000, piano black), low-poly, 17.0 x 7.3 x
2.3 cm, standing upright on its long edge, screen to +Z.

Measured on straight photos, 72 px to the cm: the front on Commons
"PSP1.JPG", the back on "PSP In Hand Back.JPG", the layers on "Psp-top.jpg",
the look on "Sony-PSP-1000-Body.jpg", the open door on "PSP med UMD luckan
oppen.JPG". What makes it a PSP:
  * the black face is one plate: the wide middle, full height, with the two
    rounded grips a step lower at every corner
  * the clear L and R triggers fill the steps at the top, the silver strap
    loop the one at the lower left; a silver band runs round the edge
    between the front and the back
  * the 16:9 screen (lit here: the blue wave with its row of icons), the
    speaker grille over it, the row of buttons under it
  * the directional pad's four pointed keys in a ring, the round nub under
    them; the four round buttons on a ring at the right
  * the back: the UMD door across the middle with the big silver ring

The door is hinged along the bottom and opens at the top. The UMD slides
down into it, printed side out, and the door closes with the disc in it. So
the view is from behind.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model, glass  # noqa: E402
from x7shapes import back, front, save_system  # noqa: E402

FACE = (41, 45, 49)           # piano black
KEY = (90, 93, 99)            # keys
WELL = (24, 24, 24)           # the round wells, the bay
BACK = (57, 61, 74)           # the back, a metallic blue-black
SILVER = (206, 210, 214)      # the band, the loop, the ring
CLEAR = glass((214, 223, 231), 0.625)    # the triggers
MARK = (173, 174, 181)        # the printed marks
SKY = (33, 85, 181)           # the lit screen
WAVE = (90, 170, 231)
ICON = (247, 247, 247)
LED = (82, 231, 99)

m = Model('psp', 'console')
ZF, Z1, Z2, ZB = 1.15, 0.35, -0.2, -1.15                 # the face, the band, the back
DW, D0 = 3.75, 0.42                                      # the door: half width, its bottom (the hinge)
half = [(5.3, 0.03), (6.05, 0.6), (7.3, 0.66), (7.85, 1.35), (8.4, 2.75), (8.5, 4.1), (8.02, 5.7), (7.3, 6.62), (6.0, 6.85),
        (5.72, 7.3)]
O = half + [(DW, 7.3), (-DW, 7.3)] + [(-x, y) for x, y in half[::-1]]
n = len(O)


def back_in(p):
    """the back's outline: the grips rounded off, the middle only bevelled"""
    x, y = p
    t = min(1.0, max(0.0, (abs(x) - 5.2) / 2.2))
    d = (0.2 if y > 3.65 else 0.38) + 0.4 * t
    return (x - math.copysign(0.75 * t, x), y - math.copysign(d * min(1.0, abs(y - 3.65) / 2.6), y - 3.65))


K = [back_in(p) for p in O]


def unit_normal(p, q, r):
    u, v = [q[k] - p[k] for k in range(3)], [r[k] - p[k] for k in range(3)]
    c = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
    l = math.sqrt(sum(x * x for x in c)) or 1.0
    return [x / l for x in c]


def ring(a, za, b, zb, color, skip=()):
    """the strip between two outlines, a in front of b; what faces straight
    down is left out"""
    for i in range(n):
        j = (i + 1) % n
        nx, ny = O[j][1] - O[i][1], O[i][0] - O[j][0]
        l = math.hypot(nx, ny)
        if i in skip or ny / l < -0.95:
            continue
        q = [(*a[i], za), (*b[i], zb), (*b[j], zb), (*a[j], za)]
        best = None
        for t in (((0, 1, 2), (0, 2, 3)), ((0, 1, 3), (1, 2, 3))):       # the diagonal that creases it least
            ns = [unit_normal(*(q[k] for k in tri)) for tri in t]
            c = sum(ns[0][k] * ns[1][k] for k in range(3))
            if best is None or c > best[0] + 1e-9:
                best = (c, t)
        for tri in best[1]:
            m.tri(*(q[k] for k in tri), color)


f = front(m, ZF)
f.poly(O, FACE)
ring(O, ZF, O, Z1, FACE)
ring(O, Z1, O, Z2, SILVER)
top = O.index((DW, 7.3))                                 # the edge from (DW, 7.3) to (-DW, 7.3)
ring(O, Z2, K, ZB, BACK)
b = back(m, ZB)
b.poly([(-x, y) for x, y in K[:top + 1] + [(DW, K[0][1])]][::-1], BACK)
b.poly([(-x, y) for x, y in [(-DW, K[0][1])] + K[top + 1:]][::-1], BACK)

# ---------------------------------------------------------------- the bay behind the door
ZI, D1 = -0.42, K[top][1]                                # its floor, the door's top
back(m, ZI).rect(-DW, D0, DW, D1, WELL, 0)
m.polygon([(-DW, D0, ZI), (DW, D0, ZI), (DW, D0, ZB), (-DW, D0, ZB)], WELL, normal=(0, 1, 0))
for s in (-1, 1):
    m.polygon([(s * DW, D0, ZI), (s * DW, D0, ZB), (s * DW, D1, ZB), (s * DW, D1, ZI)], WELL, normal=(-s, 0, 0))

# ---------------------------------------------------------------- the door, a flat panel
with m.part('door'):
    g, q = 0.04, 0.1                                     # the gap round it, its thickness
    d = back(m, ZB)
    d.rect(-DW + g, D0, DW - g, D1 - g, BACK, 0)
    d.disc(0, 3.85, 2.66, SILVER, 0.015, seg=14)
    d.disc(0, 3.85, 1.95, BACK, 0.03, seg=12)
    d.rect(-0.95, 3.78, 0.95, 3.92, MARK, 0.04)
    front(m, ZB + q).rect(-DW + g, D0, DW - g, D1 - g, WELL, 0)
    m.polygon([(-DW + g, D1 - g, ZB), (DW - g, D1 - g, ZB), (DW - g, D1 - g, ZB + q), (-DW + g, D1 - g, ZB + q)], SILVER, normal=(0, 1, 0))
    for s in (-1, 1):
        x = s * (DW - g)
        m.polygon([(x, D0, ZB), (x, D1 - g, ZB), (x, D1 - g, ZB + q), (x, D0, ZB + q)], WELL, normal=(s, 0, 0))

# ---------------------------------------------------------------- the triggers and the strap loop
tr = [(5.76, 7.2), (6.02, 6.86), (7.3, 6.63), (8.0, 5.75), (7.98, 6.3), (7.55, 6.93), (6.95, 7.2)]
for s in (-1, 1):
    t = [(s * x, y) for x, y in tr]
    m.polygon([(x, y, Z1) for x, y in t], CLEAR, normal=(0, 0, 1))
    for i in (3, 4, 5, 6):
        (x0, y0), (x1, y1) = t[i], t[(i + 1) % 7]
        m.polygon([(x0, y0, Z1), (x1, y1, Z1), (x1, y1, Z2 - 0.1), (x0, y0, Z2 - 0.1)], CLEAR, normal=(s * abs(y1 - y0), abs(x1 - x0), 0))
lo = [(-5.35, 0.02), (-6.7, 0.02), (-7.35, 0.35), (-7.7, 0.95)]
li = [(-5.75, 0.18), (-6.62, 0.18), (-7.18, 0.46), (-7.42, 0.85)]
for i in range(3):
    q4 = [lo[i], lo[i + 1], li[i + 1], li[i]]
    m.polygon([(x, y, 0.2) for x, y in q4], SILVER, normal=(0, 0, 1))
    m.polygon([(x, y, -0.15) for x, y in q4], SILVER, normal=(0, 0, -1))

# ---------------------------------------------------------------- the face
f.rect(-5.6, 6.93, 5.6, 7.08, KEY)                       # the speaker grille
f.rect(-4.98, 1.05, 5.02, 6.76, WELL, 0.02)
f.rect(-4.88, 1.15, 4.92, 6.66, SKY, 0.03)
f.poly([(-4.88, 2.3), (-2.4, 3.3), (0.6, 3.4), (4.92, 2.4), (4.92, 4.3), (2.4, 5.2), (-1.6, 5.35), (-4.88, 4.5)], WAVE, 0.035)
for i in range(5):                                       # the row of icons, one picked
    x, s = -3.1 + i * 1.62, 0.42 if i == 1 else 0.3
    f.rect(x - s, 4.75 - s, x + s, 4.75 + s, ICON, 0.045)
for y in (3.6, 2.75):
    f.rect(-1.8, y, 0.6, y + 0.24, ICON, 0.045)
# the directional keys
px, py = -6.7, 4.0
f.disc(px, py, 1.34, WELL, 0.015, seg=12)
key = [(-0.43, 1.24), (-0.43, 0.68), (0.0, 0.26), (0.43, 0.68), (0.43, 1.24)]
for a in range(4):
    c, s = round(math.cos(math.pi / 2 * a)), round(math.sin(math.pi / 2 * a))
    f.raise_([(px + x * c - y * s, py + x * s + y * c) for x, y in key], 0.16, KEY, base=0.02, inset=0.05, skip=(1, 2))
f.disc(-6.63, 1.72, 0.72, WELL, 0.02, seg=8)
f.stud(-6.63, 1.72, 0.58, 0.2, KEY, seg=8, inset=0.1, skip=(4, 5, 6))
# the round buttons
qx, qy = 6.67, 4.0
f.disc(qx, qy, 1.12, WELL, 0.015, seg=12)
f.disc(qx, qy, 0.9, FACE, 0.02, seg=8)
for dx, dy in ((0, 1.0), (0.98, 0), (0, -1.0), (-0.98, 0)):
    f.stud(qx + dx, qy + dy, 0.46, 0.2, KEY, seg=6, base=0.02, inset=0.08, skip=(3, 4))
u = front(m, ZF + 0.22)
u.poly([(qx, qy + 1.2), (qx - 0.2, qy + 0.87), (qx + 0.2, qy + 0.87)], MARK, 0.01)
u.disc(qx + 0.98, qy, 0.2, MARK, 0.01, seg=6)
u.rect(qx - 0.23, qy - 1.05, qx + 0.23, qy - 0.95, MARK, 0.01)
u.rect(qx - 1.16, qy - 0.17, qx - 0.8, qy + 0.17, MARK, 0.01)
# the row under the screen, the power light
for x in (-4.85, 3.75, 4.85):
    f.poly([(x - 0.36, 0.22), (x + 0.36, 0.22), (x + 0.5, 0.66), (x - 0.5, 0.66)], KEY, 0.02)
for x in (-3.6, -2.45, 1.85, 2.62):
    f.rect(x - 0.28, 0.24, x + 0.28, 0.62, KEY, 0.02)
f.rect(-1.0, 0.36, 1.2, 0.5, MARK, 0.02)
f.rect(7.95, 2.12, 8.15, 2.32, LED, 0.02)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    OPEN = 24                                            # the door's angle
    h = (0.0, D0, ZB)                                    # its hinge
    y0, z0 = D0 + 0.03, ZB + 0.1 + 0.07 + 0.21           # the disc in it, closed: bottom, middle

    def held(a, up=0.0):
        """the disc in the door, the door a degrees open; up: slid out of it"""
        c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
        dy, dz = y0 + up - h[1], z0 - h[2]
        return ((0, h[1] + dy * c + dz * s, h[2] - dy * s + dz * c), (a, 180, 0))

    path = [held(OPEN, 8.5)] + [held(OPEN * (1 - i / 5)) for i in range(6)]
    print(save_system('psp', [-152, 22], path, parts={'door': {'hinge': {'pivot': list(h), 'axis': [1, 0, 0], 'angle': -OPEN}}},
                      steps=[{'time': 0.3, 'open': ['door']}, {'time': 0.8, 'media': [0, 1]}, {'time': 0.35, 'close': ['door'], 'media': [1, 6]}]))
