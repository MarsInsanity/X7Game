# SPDX-License-Identifier: GPL-3.0-or-later
"""Sony Ericsson K750i (2005), a phone of the Java games' time, low-poly,
4.6 x 10.0 x 2.05 cm, standing upright, screen to +Z.

From Commons "Sony Ericsson K750i - Front.jpg". What makes it one:
  * the gloss black face in a dark metal frame, rounded at both ends
  * the tall colour screen, lit
  * the silver joystick between the soft keys, back and C
  * twelve keys in three columns, split by thin silver lines

Its memory card slot is in the left side, under a little flap. The flap
swings open, the Memory Stick goes in contacts first, label to the front,
and the flap closes.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front, left, rect, right, save_system  # noqa: E402

FRAME = (115, 120, 132)       # the metal frame
SHADE = (74, 77, 86)          # seams, the flap
BLACK = (41, 40, 47)          # the face
KEY = (66, 65, 74)
LINE = (165, 170, 181)        # silver lines, the joystick
SKY = (49, 113, 189)          # the lit screen
BAR = (24, 61, 115)
ICON = (247, 247, 247)
ORANGE = (239, 125, 33)
HOLE = (16, 16, 20)
BACK = (57, 56, 64)

W, H, ZF, ZB = 2.3, 10.0, 1.0, -1.05
m = Model('j2me', 'console')
o = Model.rounded_rect(-W, 0.0, W, H, 0.7, segments=3)
# the body, its left side left open for the slot
lf = [i for i in range(len(o)) if abs(o[i][0] + W) < 1e-6 and abs(o[(i + 1) % len(o)][0] + W) < 1e-6]
f = front(m, 0)
f.raise_(o, ZF - 0.25 - ZB, FRAME, base=ZB, top=False, skip=lf)
f.raise_(o, 0.25, FRAME, base=ZF - 0.25, inset=0.2, top=BLACK)
back(m, ZB).poly([(-x, y) for x, y in o][::-1], BACK)
y0, y1 = min(o[lf[0]][1], o[(lf[0] + 1) % len(o)][1]), max(o[lf[0]][1], o[(lf[0] + 1) % len(o)][1])
L = left(m, -W)                                          # a = z, b = y
SY, SZ = 5.6, 0.2                                        # the slot's middle
slot = (SZ - 0.17, SY - 1.08, SZ + 0.17, SY + 1.08)
L.sheet(rect(ZB, y0, ZF - 0.25, y1), [slot], FRAME)
L.well(*slot, depth=3.3, color=HOLE)
with m.part('flap'):
    L.block(SZ - 0.3, SY - 1.25, SZ + 0.3, SY + 1.25, 0.1, SHADE, base=0.02, inset=0.03)
# the face
g = front(m, ZF)
g.rect(-1.75, 4.95, 1.75, 9.0, SHADE)
g.rect(-1.6, 5.1, 1.6, 8.85, SKY, 0.03)
g.rect(-1.6, 8.45, 1.6, 8.85, BAR, 0.04)
g.rect(-1.6, 5.1, 1.6, 5.5, BAR, 0.04)
for x in (-1.45, 0.75):
    g.rect(x, 5.23, x + 0.7, 5.37, ICON, 0.05)
for i in range(3):                                       # a grid of icons, one picked
    for j in range(3):
        x, y = -1.2 + i * 0.9, 5.75 + j * 0.88
        g.rect(x, y, x + 0.6, y + 0.6, ORANGE if (i, j) == (1, 1) else ICON, 0.05)
g.rect(-0.95, 9.2, 0.95, 9.38, LINE)
for x in (-0.3, 0.0, 0.3):
    g.disc(x, 9.6, 0.08, SHADE, seg=6)
for s in (-1, 1):                                        # soft keys, back and C
    a, b = sorted((s * 0.75, s * 1.85))
    g.block(a, 4.3, b, 4.72, 0.1, KEY, inset=0.03)
    g.block(a, 3.55, b, 3.97, 0.1, KEY, inset=0.03)
    g.rect(a + 0.35, 4.47, b - 0.35, 4.56, LINE, 0.11)
g.disc(0, 4.05, 0.55, SHADE, seg=8)
g.stud(0, 4.05, 0.42, 0.3, LINE, inset=0.12)
for r in range(4):
    y = 2.75 - r * 0.68
    g.block(-1.85, y, 1.85, y + 0.58, 0.1, KEY, inset=0.03)
    for x in (-0.62, 0.62):
        g.rect(x - 0.03, y, x + 0.03, y + 0.58, LINE, 0.115)
    for x in (-1.35, -0.1, 1.1):
        g.rect(x, y + 0.22, x + 0.26, y + 0.38, ICON, 0.115)
# the back: the camera behind its cover, the battery door
b = back(m, ZB)
b.rect(-1.5, 6.9, 1.5, 9.2, SHADE)
b.disc(0.4, 8.0, 0.75, LINE, 0.03, seg=10)
b.disc(0.4, 8.0, 0.5, HOLE, 0.04, seg=8)
b.rect(-1.9, 6.3, 1.9, 6.38, SHADE)
r = right(m, W)
r.rect(-0.5, 7.0, 0.2, 8.2, SHADE)
r.rect(-0.5, 2.6, 0.2, 3.3, SHADE)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print(save_system('j2me', [-40, 14], [((-W - 1.6, SY, SZ), (0, 0, 90)), ((-W + 3.18, SY, SZ), (0, 0, 90))],
                      parts={'flap': {'hinge': {'pivot': [-W - 0.02, SY, SZ - 0.32], 'axis': [0, 1, 0], 'angle': -110}}},
                      steps=[{'time': 0.25, 'open': ['flap']}, {'time': 0.8, 'media': [0, 1]}, {'time': 0.25, 'close': ['flap']}]))
