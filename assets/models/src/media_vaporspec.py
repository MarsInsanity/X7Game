# SPDX-License-Identifier: GPL-3.0-or-later
"""VaporSpec cartridge, 9.6 x 9.0 x 1.7 cm, standing on its contact end with
the label to +Z. VaporSpec is a virtual platform, so its cartridge is made
up, in the style of the 1980s its makers had in mind.

The label has the shape of its 768 x 576 picture (`# image_aspect` 1.3333).
A dark purple shell with pink shoulders, ribbed grips at both sides of the
label.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front  # noqa: E402

PURPLE = (74, 36, 115)
DEEP = (41, 20, 74)
PINK = (255, 81, 173)
CYAN = (57, 231, 239)
GOLD = (255, 198, 82)
SUN = (255, 134, 82)          # plain label (picture fallback)

W, H, T = 4.8, 9.0, 0.85
m = Model('vaporspec', 'media', shell=[PURPLE, DEEP, PINK])
m.extrude_xy([(-W, 1.2), (W, 1.2), (W, 7.9), (-W, 7.9)], -T, T, PURPLE)
m.extrude_xy([(-W, 7.9), (W, 7.9), (W - 1.1, H), (-W + 1.1, H)], -T, T, PINK)
m.box(-W + 0.5, 0, -T + 0.12, W - 0.5, 1.2, T - 0.12, DEEP, faces={'top': None})
f, b = front(m, T), back(m, -T)
LW = 7.6
LH = LW * 0.75
f.rect(-LW / 2 - 0.12, 1.62, LW / 2 + 0.12, 1.62 + LH + 0.24, DEEP, 0.02)
m.image_xy(-LW / 2, 1.74, LW / 2, 1.74 + LH, T, fallback=SUN, lift=0.04)
for s in (-1, 1):
    for i in range(6):
        x0, x1 = sorted((s * 4.1, s * 4.65))
        f.rect(x0, 2.0 + i * 0.9, x1, 2.4 + i * 0.9, CYAN if i % 2 else PINK)
f.rect(-2.0, 8.2, 2.0, 8.45, CYAN)
c = front(m, T - 0.12)
for i in range(10):
    x = -3.9 + i * 0.8
    c.rect(x, 0.12, x + 0.5, 0.95, GOLD)
b.rect(-3.6, 2.2, 3.6, 6.9, DEEP)
b.rect(-3.45, 2.35, 3.45, 6.75, PURPLE, 0.03)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
