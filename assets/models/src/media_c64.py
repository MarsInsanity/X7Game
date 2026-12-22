# SPDX-License-Identifier: GPL-3.0-or-later
"""Commodore 64 cartridge, 6.9 x 8.6 x 1.9 cm, standing on its contact end
with the label to +Z.

The plain black shell of Atarisoft's C64 games (Commons "Atari Robotron
2084 cartridge for Commodore 64.jpg"), whose label is a proper picture;
Commodore's own cartridges only have a narrow title strip. Signature
features: a flat black slab with softened edges, the label in a shallow
recess in its upper half, the plain lower half that goes into the
computer, and the open contact end with the board's edge inside (Commons
"CBM64Cartridges.JPG").
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, front, loft, rect  # noqa: E402

BLACK = (49, 48, 53)
EDGE = (66, 65, 70)           # the softened edges, which catch the light
DEEP = (24, 24, 28)           # the recess, inside the contact end
BOARD = (40, 92, 60)
GOLD = (222, 178, 72)
PAPER = (222, 214, 206)       # plain label (picture fallback)

W, H, T = 3.45, 8.6, 0.95     # half width, height, half thickness
C = 0.18                      # edge softening
LX, LY0, LY1 = 2.65, 3.9, 7.6 # the label

m = Model('c64', 'media', shell=[BLACK, EDGE, DEEP])


def ring(x, y1, z):
    return [(-x, 0.0, z), (x, 0.0, z), (x, y1, z), (-x, y1, z)]


front(m, T).sheet(rect(-W + C, 0, W - C, H - C), [(-LX - 0.12, LY0 - 0.12, LX + 0.12, LY1 + 0.12)], BLACK)
back(m, -T).rect(-W + C, 0, W - C, H - C, BLACK, 0)
for z, s in ((T, 1), (-T, -1)):
    loft(m, ring(W - C, H - C, z), ring(W, H, z - s * C), EDGE, skip=(0,))
loft(m, ring(W, H, T - C), ring(W, H, C - T), BLACK, skip=(0,))
# the label in its recess
f = front(m, T)
f.walls(rect(-LX - 0.12, LY0 - 0.12, LX + 0.12, LY1 + 0.12), -0.08, 0, DEEP, inward=True)
f.rect(-LX - 0.12, LY0 - 0.12, LX + 0.12, LY1 + 0.12, DEEP, -0.08)
m.image_xy(-LX, LY0, LX, LY1, T - 0.08, fallback=PAPER)
# the contact end, open, with the board in it
u = Plane(m, (0, 0, 0), (1, 0, 0), (0, 0, 1))
u.sheet([(-W, C - T), (-W + C, -T), (W - C, -T), (W, C - T), (W, T - C), (W - C, T), (-W + C, T), (-W, T - C)],
        [(-W + 0.35, -T + 0.35, W - 0.35, T - 0.35)], BLACK)
u.well(-W + 0.35, -T + 0.35, W - 0.35, T - 0.35, 1.2, DEEP)
m.box(-2.9, 0.12, -0.08, 2.9, 1.2, 0.08, BOARD, faces={'top': None})
f0 = front(m, 0.08)
for i in range(10):
    f0.rect(-2.75 + i * 0.555, 0.14, -2.4 + i * 0.555, 0.9, GOLD)
# the back: the screw and a moulded panel line
b = back(m, -T)
b.rect(-2.6, 4.2, 2.6, 7.4, DEEP)
b.rect(-2.5, 4.3, 2.5, 7.3, BLACK, 0.03)
b.disc(0, 3.0, 0.3, DEEP, seg=6)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
