# SPDX-License-Identifier: GPL-3.0-or-later
"""Watara Supervision (1992), the first model with the bending neck,
low-poly: 11.7 cm wide, the control half 8.8 cm long, the screen half 9 cm.

From Commons "Watara-Supervision-Tilted.jpg", "Watara-Supervision-FR.jpg"
and "Watara.JPG" (a 2 euro coin beside it is the scale), and "Supervision
internals closed.jpg" for the slot. What makes it a Supervision:
  * two grey halves joined by a black ribbed rubber neck, so the screen
    tilts up while the controls lie flat; it stands here like that
  * the control half rounded off in a half circle at the front
  * the black screen surround with the square yellow-green LCD
  * the diamond shaped pad, the two turquoise buttons

The cartridge slides down into the open well in the back of the screen
half, label to the back, like a Game Boy's; so the view is from behind.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, body, level, rect, save_system  # noqa: E402

GREY = (156, 154, 148)
LINE = (107, 105, 99)         # seams, slots
BLACK = (33, 32, 36)          # surround, pad, pills
RUBBER = (57, 56, 61)         # the neck's ribs
LCD = (148, 170, 33)
TEAL = (24, 194, 173)
WELL = (74, 73, 70)

m = Model('supervision', 'console')
# ---------------------------------------------------------------- the control half, lying flat
X, ZR, ZS, ZF = 5.85, -0.2, 4.2, 8.6                     # half width; z of the back, where the curve starts, the front
r = ZF - ZS
arc = [(X - r + r * math.sin(a), ZS + r * math.cos(a)) for a in [math.pi / 2 * (1 - i / 5) for i in range(6)]]
pts = [(X, ZR)] + arc + [(-x, z) for x, z in arc[::-1]] + [(-X, ZR)]
pts = [(x, -z) for x, z in pts][::-1]                    # as (a, b) on a level plane
g = level(m, 0.0)
g.raise_(pts, 2.0, GREY, top=False)
g.raise_(pts, 0.4, GREY, base=2.0, inset=0.4)
g.raise_(pts, 0.1, LINE, base=1.0, inset=-0.02, top=False)
t = level(m, 2.4)
t.poly([(-4.25, -3.0), (-2.45, -4.8), (-0.65, -3.0), (-2.45, -1.2)], BLACK, 0.02)        # the pad's base
for da, db in ((0, 0.75), (0.75, 0), (0, -0.75), (-0.75, 0)):
    t.block(-2.45 + da - 0.5, -3.0 + db - 0.5, -2.45 + da + 0.5, -3.0 + db + 0.5, 0.3, RUBBER, inset=0.12)
for x, z in ((1.4, 3.8), (3.7, 2.7)):
    t.disc(x, -z, 0.95, LINE)
    t.stud(x, -z, 0.8, 0.35, TEAL, inset=0.12)
for x in (0.5, 2.7):
    t.block(x - 0.6, -1.15, x + 0.6, -0.7, 0.18, BLACK, inset=0.05)
for i in range(3):
    t.rect(2.2, -5.4 - i * 0.42, 4.1, -5.2 - i * 0.42, LINE)
Plane(m, (0, 0, ZF), (1, 0, 0), (0, 1, 0)).disc(0, 1.5, 0.32, BLACK, seg=6)

# ---------------------------------------------------------------- the screen half, tilted up
A = math.radians(66)
F = Plane(m, (0, 2.35, -1.7), (1, 0, 0), (0, math.sin(A), -math.cos(A)))
SX, SL, TH = 5.8, 9.0, 2.6                               # half width, length, thickness
o = Model.rounded_rect(-SX, 0.0, SX, SL, 0.9, segments=2)
far = [i for i in range(len(o)) if abs(o[i][1] - SL) < 1e-6 and abs(o[(i + 1) % len(o)][1] - SL) < 1e-6]
F.raise_(o, TH - 0.4, GREY, base=-TH, top=False, skip=far)
F.raise_(o, 0.4, GREY, base=-0.4, inset=0.3)
F.raise_(o, 0.1, LINE, base=-1.4, inset=-0.02, top=False, skip=far)
CW, C0, CD = 2.9, 3.9, 1.25                              # the well: half width, bottom, depth
e = [a for a, b in o if abs(b - SL) < 1e-6]
ex = max(e)
top = Plane(m, F.at(0, SL), (1, 0, 0), tuple(-c for c in F.n))
top.sheet([(-ex, 0.4), (ex, 0.4), (ex, TH), (CW, TH), (CW, TH - CD), (-CW, TH - CD), (-CW, TH), (-ex, TH)], [], GREY)
bk = Plane(m, F.at(0, 0, -TH), (-1, 0, 0), F.v)
i0 = [i for i, p in enumerate(o) if abs(p[1] - SL) < 1e-6 and p[0] > 0][0]
ob = [(-a, b) for a, b in o]
ob = ob[:i0 + 1] + [(-CW, SL), (-CW, C0), (CW, C0), (CW, SL)] + ob[i0 + 1:]
bk.sheet(ob[::-1], [], GREY)
bk.well(-CW, C0, CW, SL, CD, WELL, skip=(2,))
bk.rect(-3.9, 0.7, 3.9, 0.85, LINE)
bk.rect(-3.9, 3.0, 3.9, 3.15, LINE)
for x in (-4.9, 4.9):
    for b in (1.0, 8.0):
        bk.disc(x, b, 0.3, LINE, seg=6)
# the screen
s = Model.rounded_rect(-5.0, 0.75, 5.0, 8.4, 0.5, segments=1)
F.poly(s, BLACK, 0.02)
F.rect(-3.0, 1.75, 2.9, 7.45, LCD, 0.04)
F.rect(-4.5, 7.85, -2.7, 7.97, TEAL, 0.04)
F.rect(2.7, 7.85, 4.5, 7.97, TEAL, 0.04)
F.rect(-4.6, 1.05, -2.6, 1.4, TEAL, 0.04)
F.disc(3.9, 4.4, 0.13, (214, 44, 36), 0.04, seg=6)
# the right end: volume, link port
for a0, a1 in ((2.0, 3.6), (5.0, 7.2)):
    m.polygon([(SX + 0.02,) + F.at(0, b, h)[1:] for b, h in ((a0, -2.0), (a1, -2.0), (a1, -1.5), (a0, -1.5))], BLACK, normal=(1, 0, 0))

# ---------------------------------------------------------------- the neck
p0, p1 = F.at(0, 0, -0.55), F.at(0, 0, -2.2)
NX = 4.7
body(m, [(ZR, 0.4), (ZR, 2.05), (p0[2], p0[1]), (p1[2], p1[1])], -NX, NX, RUBBER, faces={0: None, 1: None, 2: None})
n = 5
for i in range(n):                                       # ribs over the top
    q = [(ZR + (p0[2] - ZR) * k / n, 2.05 + (p0[1] - 2.05) * k / n) for k in (i, i + 0.5, i + 1)]
    z0, zm, z1 = q
    m.polygon([(-NX, z0[1], z0[0]), (NX, z0[1], z0[0]), (NX, zm[1] + 0.22, zm[0]), (-NX, zm[1] + 0.22, zm[0])], BLACK, normal=(0, 1, 1))
    m.polygon([(-NX, zm[1] + 0.22, zm[0]), (NX, zm[1] + 0.22, zm[0]), (NX, z1[1], z1[0]), (-NX, z1[1], z1[0])], RUBBER, normal=(0, 1, -1))

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    at = lambda b: (F.at(0, b, -TH + CD / 2 + 0.02), (90 - math.degrees(A), 180, 0))      # noqa: E731
    print(save_system('supervision', [-148, 12], [at(C0 + 7.5), at(C0 + 0.05)], steps=[{'time': 0.9, 'media': [0, 1]}]))
