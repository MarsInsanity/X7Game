# SPDX-License-Identifier: GPL-3.0-or-later
"""Arduboy (2016), low-poly, 5.4 x 8.6 x 0.9 cm: the size of a credit card,
standing upright, screen to +Z.

From Commons "Arduboy front back.jpg" and "Arduboy.png". What makes it an
Arduboy:
  * the white circuit board, parts and all, seen through a clear front
    plate; the brushed metal back
  * the little black OLED screen at the top, the switch beside it
  * four separate black pad buttons, two red ones on a slant
  * the black chip turned 45 degrees, the metal USB socket in the lower edge
  * the gold screws in the corners

The flash cartridge plugs onto the row of twelve pins along the top edge
(the community's own addition, see media_arduboy.py), label to the front.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front, save_system  # noqa: E402

BOARD = (231, 235, 239)       # the white board
CLEAR = (189, 198, 206)       # the clear plate's edge
METAL = (173, 178, 186)       # the back
OLED = (16, 20, 33)
RING = (140, 150, 160)        # openings in the plate
BLACK = (41, 40, 45)
RED = (222, 36, 49)
GOLD = (214, 174, 82)
PART = (107, 113, 123)        # small parts on the board
SILVER = (148, 154, 165)

W, H = 2.7, 8.56
m = Model('arduboy', 'console')
o = Model.rounded_rect(-W, 0.0, W, H, 0.35, segments=2)
m.extrude_xy(o, -0.35, -0.05, METAL, front=False)
m.extrude_xy(o, -0.05, 0.3, CLEAR, front=BOARD, back=False)
f = front(m, 0.3)
f.sheet(o, [Model.rounded_rect(-W + 0.14, 0.14, W - 0.14, H - 0.14, 0.25, segments=1)], CLEAR, 0.02)
C = 4.28                                                 # the photo's middle
f.rect(-2.0, C + 1.45, 2.4, C + 3.75, RING, 0.02)
f.rect(-1.9, C + 1.55, 2.3, C + 3.65, BLACK, 0.03)
f.rect(-1.6, C + 1.95, 2.0, C + 3.5, OLED, 0.04)
f.rect(-1.75, C + 3.82, -0.95, C + 4.1, SILVER, 0.03)
f.block(-1.7, C + 3.88, -1.35, C + 4.04, 0.12, GOLD, base=0.03)
for x, y in ((-1.24, 0.28), (-2.02, -0.55), (-0.46, -0.55), (-1.24, -1.35)):
    f.disc(x, C + y, 0.5, RING, 0.02)
    f.stud(x, C + y, 0.41, 0.28, BLACK, inset=0.06)
for x, y in ((0.88, -1.27), (1.86, -0.93)):
    f.disc(x, C + y, 0.52, RING, 0.02)
    f.stud(x, C + y, 0.42, 0.28, RED, inset=0.06)
f.poly([(1.3, C - 3.4), (1.87, C - 2.83), (1.3, C - 2.26), (0.73, C - 2.83)], BLACK, 0.03)
f.poly([(1.3, C - 3.62), (2.09, C - 2.83), (1.3, C - 2.04), (0.51, C - 2.83)], PART, 0.02)
for x, y in ((-1.4, -3.0), (-1.15, -3.0), (-0.9, -3.0), (-0.1, -2.85), (0.15, -2.85), (2.3, -2.1), (2.3, -1.75),
             (2.35, 2.6), (2.35, 3.0), (-2.35, 2.2), (-2.35, 2.6), (-2.35, 3.0)):
    f.rect(x - 0.08, C + y - 0.12, x + 0.08, C + y + 0.12, PART)
m.box(-0.55, -0.02, -0.02, 0.5, 0.75, 0.36, SILVER, faces={'back': None})
f.rect(-0.35, 0.1, 0.3, 0.45, GOLD, 0.08)
f.disc(-1.3, 0.35, 0.16, GOLD, 0.03, seg=6)
f.rect(-0.1, C + 0.35, 2.2, C + 0.55, GOLD, 0.03)        # where the name is
for x in (-W + 0.45, W - 0.45):
    for y in (0.45, H - 0.45):
        f.disc(x, y, 0.24, GOLD, 0.03, seg=6)
        back(m, -0.35).disc(-x, y, 0.26, PART, seg=6)
# the pins along the top
m.box(-1.55, H, -0.2, 1.55, H + 0.2, 0.15, BLACK, faces={'bottom': None})
for i in range(12):
    x = -1.4 + i * 0.2545
    m.polygon([(x - 0.05, H + 0.2, 0.0), (x + 0.05, H + 0.2, 0.0), (x + 0.05, H + 0.6, 0.0), (x - 0.05, H + 0.6, 0.0)], GOLD, normal=(0, 0, 1))
    m.polygon([(x - 0.05, H + 0.2, -0.05), (x + 0.05, H + 0.2, -0.05), (x + 0.05, H + 0.6, -0.05), (x - 0.05, H + 0.6, -0.05)], GOLD,
              normal=(0, 0, -1))
m.transform(range(len(m.tris)), m.move(0, 0.02, 0))

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print(save_system('arduboy', [22, 16], [((0, H + 7.0, -0.025), (0, 0, 0)), ((0, H + 0.24, -0.025), (0, 0, 0))],
                      steps=[{'time': 0.9, 'media': [0, 1]}]))
