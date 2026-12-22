# SPDX-License-Identifier: GPL-3.0-or-later
"""Nintendo DS, the original model (NTR-001, 2004) in silver, low-poly, open;
14.9 x 8.5 x 2.9 cm closed (Nintendo's own figures).

The bottom half lies flat, the top half stands up behind it. Laid out on
Commons "Nintendo DS Open.PNG" (straight front, open), "NintendoDS Warm.jpg"
and "Nintendo-DS-Fat-Blue.jpg"; the back edge on "DS - Top Side
Comparison.jpg". What makes it the first DS and not a DS Lite:
  * the thick two-tone bottom half, silver over a black base, with the
    controls on two raised plates either side of the touch screen
  * the wide top half, the screen in a black surround, a grid of speaker
    holes beside its lower half on either side, four rubber feet
  * the hinge barrel in three pieces, set into the edge where the halves
    meet: open, there is only a thin line between the two, no gap
  * the band along the front with the microphone and the lamps

The game card's slot is in the middle of the back edge. The card comes in
showing its label, turns label down (as on the real one) and goes in
contacts first. So the view is from behind.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, front, level, save_system  # noqa: E402

SILVER = (189, 190, 194)
PLATE = (214, 215, 219)       # the raised plates, the bevels
SHADE = (132, 134, 140)       # seams, L and R, the hinge's gaps
BASE = (49, 48, 53)           # the black base, slots
BLACK = (28, 28, 33)          # screen surrounds, keys
WHITE = (247, 247, 247)       # the lit screens
GREY = (165, 170, 178)        # what is on them
BLUE = (90, 154, 214)
LED = (107, 231, 57)
ORANGE = (239, 142, 41)

m = Model('nds', 'console')
X, ZF, ZB = 7.435, 4.235, -4.235
YB, YT = 0.62, 1.72                                      # the black base's top, the face


def slab(r0, r1, x, z0, z1):
    """a plan outline (a, b = -z): corners r0 at the back, r1 at the front"""
    return [(-x + r1, -z1), (x - r1, -z1), (x - 0.3 * r1, -z1 + 0.3 * r1), (x, -z1 + r1), (x, -z0 - r0), (x - r0, -z0),
            (-x + r0, -z0), (-x, -z0 - r0), (-x, -z1 + r1), (-x + 0.3 * r1, -z1 + 0.3 * r1)]


# ---------------------------------------------------------------- the bottom half
o = slab(0.5, 0.9, X, ZB, ZF)
g = level(m, 0.0)
g.raise_(o, YB, BASE, top=False, skip=(5,))
g.raise_(o, YT - YB - 0.25, SILVER, base=YB, top=False, skip=(5,))
g.raise_(o, 0.25, SILVER, base=YT - 0.25, inset=0.25)
SX, S0, S1, SC = 1.8, 0.1, 0.56, 0.0                     # the card slot: half width, bottom, top, middle
w = back(m, ZB)
w.sheet([(-X + 0.5, 0), (X - 0.5, 0), (X - 0.5, YB), (-X + 0.5, YB)], [(-SC - SX, S0, -SC + SX, S1)], BASE)
w.well(-SC - SX, S0, -SC + SX, S1, 3.5, BLACK)
w.rect(-X + 0.5, YB, X - 0.5, YT - 0.25, SILVER, 0)
for a0, a1 in ((3.2, 3.6), (3.9, 4.3), (-4.6, -3.7)):    # hook, stylus, power socket
    w.rect(a0, 0.18, a1, 0.5, BLACK)
for s in (-1, 1):                                        # L and R round the back corners
    x0, x1 = sorted((s * 5.3, s * (X + 0.06)))
    m.box(x0, 0.78, ZB - 0.06, x1, 1.44, ZB + 0.75, SHADE, faces={'bottom': None, 'front': None})
front(m, ZF).rect(-2.6, 0.12, 2.6, 0.5, BLACK)           # the GBA slot
t = level(m, YT)
t.block(-7.0, -2.35, -3.75, 3.5, 0.09, PLATE, inset=0.06)
t.block(3.75, -2.35, 7.0, 3.5, 0.09, PLATE, inset=0.06)
t.rect(-3.5, -2.0, 3.5, 3.5, SHADE)
t.rect(-3.42, -1.92, 3.42, 3.42, SILVER, 0.03)
t.rect(-3.2, -1.5, 3.2, 3.3, BLACK, 0.04)
t.rect(-3.06, -1.36, 3.06, 3.18, WHITE, 0.05)            # the touch screen, lit: the menu
t.rect(-2.6, 1.55, 2.6, 2.75, BLUE, 0.06)
t.rect(-2.6, 0.2, -0.15, 1.2, GREY, 0.06)
t.rect(0.15, 0.2, 2.6, 1.2, GREY, 0.06)
t.rect(-0.45, -0.95, 0.45, -0.2, ORANGE, 0.06)
p = level(m, YT + 0.09)
cx, cb, a, l = -5.75, 0.75, 0.36, 1.08                   # the pad
p.raise_([(cx - a, cb - l), (cx + a, cb - l), (cx + a, cb - a), (cx + l, cb - a), (cx + l, cb + a), (cx + a, cb + a), (cx + a, cb + l),
          (cx - a, cb + l), (cx - a, cb + a), (cx - l, cb + a), (cx - l, cb - a), (cx - a, cb - a)], 0.2, BLACK, skip=(6,))
for dx, db in ((0, 0.78), (0.9, 0), (0, -0.78), (-0.9, 0)):
    p.stud(5.55 + dx, 0.75 + db, 0.42, 0.18, BLACK, seg=6, inset=0.06, skip=(1,))
p.rect(-6.1, 2.6, -5.3, 2.95, BLACK)
p.rect(4.5, 2.6, 5.3, 2.9, BLACK)
p.rect(5.75, 2.6, 6.55, 2.9, BLACK)
t.rect(-3.35, -3.4, -3.2, -2.9, BLACK)                   # microphone, the lamps
t.rect(2.95, -3.4, 3.1, -2.9, LED)
t.rect(3.3, -3.4, 3.45, -2.9, ORANGE)

# ---------------------------------------------------------------- the top half
A = math.radians(58)                                     # how far it leans, from flat
F = Plane(m, (0, YT + 0.05, -3.72), (1, 0, 0), (0, math.sin(A), -math.cos(A)))      # it stands right on the bottom half's edge
B0, B1, TH = 0.0, 8.35, 1.05
q = [(-X + 0.25, B0), (X - 0.25, B0), (X, B0 + 0.25), (X, B1 - 0.7), (X - 0.2, B1 - 0.2), (X - 0.7, B1), (-X + 0.7, B1),
     (-X + 0.2, B1 - 0.2), (-X, B1 - 0.7), (-X, B0 + 0.25)]
F.raise_(q, 0.12, PLATE, base=-0.12, inset=0.12, top=SILVER)
F.raise_(q, TH - 0.37, SILVER, base=-TH + 0.25, top=False, skip=(0,))
R = Plane(m, F.at(0, 0, -TH + 0.25), (-1, 0, 0), F.v)    # its back, a step up to the lid's middle
R.raise_([(-x, b) for x, b in q], 0.25, SILVER, inset=0.45)
R.disc(0, 6.9, 0.95, SHADE, 0.27, seg=8, ry=0.3)
F.rect(-3.78, 1.3, 3.78, 7.55, BLACK, 0.02)
F.rect(-3.07, 2.05, 3.07, 6.65, WHITE, 0.04)             # the top screen, lit
F.rect(-1.75, 4.55, 0.35, 4.95, GREY, 0.05)
F.rect(0.5, 4.35, 1.75, 5.1, BLACK, 0.05)
F.rect(-0.85, 3.0, 0.85, 3.5, GREY, 0.05)
for s in (-1, 1):
    for i in range(4):                                   # the speaker holes
        for j in range(3):
            x, y = s * (4.45 + i * 0.72), 2.15 + j * 0.62
            F.rect(x - 0.1, y - 0.1, x + 0.1, y + 0.1, BLACK)
    for y in (0.75, 7.75):
        F.rect(s * 4.75 - 0.17, y - 0.17, s * 4.75 + 0.17, y + 0.17, SHADE)
# the hinge
c = F.at(0, 0.42, -0.16)
hx = [(-3.45, -2.55, SHADE), (-2.5, 2.5, PLATE), (2.55, 3.45, SHADE)]
for x0, x1, col in hx:
    pts = [(c[1] + 0.52 * math.sin(math.pi / 3 * i + 0.3), c[2] + 0.52 * math.cos(math.pi / 3 * i + 0.3)) for i in range(6)]
    for i in range(6):
        (y0, z0), (y1, z1) = pts[i], pts[(i + 1) % 6]
        if (y0 + y1) / 2 < c[1] - 0.3:
            continue                                     # faces down
        m.polygon([(x0, y0, z0), (x1, y0, z0), (x1, y1, z1), (x0, y1, z1)], col, normal=(0, (y0 + y1) / 2 - c[1], (z0 + z1) / 2 - c[2]))

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    y = (S0 + S1) / 2 - 0.0
    path = [((SC, y + 3.4, ZB - 6.0), (0, 180, 0)), ((SC, y + 1.0, ZB - 5.2), (45, 180, 0)), ((SC, y, ZB - 3.9), (90, 180, 0)),
            ((SC, y, ZB + 3.2), (90, 180, 0))]
    print(save_system('nds', [152, 22], path, steps=[{'time': 0.7, 'media': [0, 2]}, {'time': 0.6, 'media': [2, 3]}]))
