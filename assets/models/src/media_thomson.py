# SPDX-License-Identifier: GPL-3.0-or-later
"""Thomson MEMO7 cartridge, 10.2 x 9.0 x 1.8 cm, standing on its grip end
with the label to +Z and the contacts at the top.

From Commons "Thomson TO7-IMG 4852.JPG" and "...4854.JPG", a TO7 with its
bay open and a cartridge in it. Signature features: the wide dark brown
shell with sloped edges, the low landscape label across it, the short
ridges to hold it by at the grip end, and the narrower neck at the back,
where the contacts are.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, front, loft  # noqa: E402

BROWN = (66, 57, 53)
EDGE = (90, 81, 74)           # the sloped edges, which catch the light
DEEP = (28, 24, 24)
BOARD = (40, 92, 60)
GOLD = (222, 178, 72)
YELLOW = (247, 214, 49)       # plain label (picture fallback)

W, T = 5.1, 0.9               # half width, half thickness
H, HN, WN = 7.6, 9.0, 3.9     # the body's height, the neck's top and half width
E = 0.45

m = Model('thomson', 'media', shell=[BROWN, EDGE])


def ring(d, z):
    return [(-W + d, d, z), (W - d, d, z), (W - d, H - d, z), (-W + d, H - d, z)]


f, b = front(m, T), back(m, -T)
f.poly([p[:2] for p in ring(E, T)], BROWN)
b.poly([(-p[0], p[1]) for p in ring(0, -T)][::-1], BROWN)
loft(m, ring(E, T), ring(0, T - E), EDGE)
loft(m, ring(0, T - E), ring(0, -T), BROWN)
m.box(-WN, H, -T + 0.2, WN, HN, T - 0.35, BROWN, faces={'bottom': None})
u = Plane(m, (0, HN, 0), (1, 0, 0), (0, 0, -1))          # the contact end
u.rect(-WN + 0.3, -0.35, WN - 0.3, 0.45, DEEP)
u.rect(-WN + 0.5, -0.05, WN - 0.5, 0.12, BOARD, 0.03)
for i in range(8):
    x = -3.2 + i * 0.83
    u.rect(x, -0.05, x + 0.5, 0.12, GOLD, 0.04)
m.image_xy(-3.8, 1.75, 3.8, 5.45, T, fallback=YELLOW)
for i in range(9):                                       # the grip
    x = -2.2 + i * 0.55
    f.rect(x - 0.1, 0.6, x + 0.1, 1.4, DEEP)
for x in (-4.0, 4.0):
    b.disc(x, 1.0, 0.28, DEEP, seg=6)
    b.disc(x, 6.6, 0.28, DEEP, seg=6)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
