# SPDX-License-Identifier: GPL-3.0-or-later
"""Arduboy flash cartridge, 4.4 x 3.9 x 1.0 cm, standing on its header with
the label to +Z.

The Arduboy keeps one game in its own memory. Its community made it a
cartridge: a flash chip on a small board in a 3D printed shell, which plugs
onto pins along the top edge (Hackaday, 7 June 2019, "The Arduboy Community
Rolled Their Own Cartridge"). Signature features: the little printed shell
with its cut corners and layer lines, the label over most of it, the black
12-way socket at the bottom.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back  # noqa: E402

SHELL = (222, 36, 49)         # red printed plastic, like its buttons
EDGE = (173, 24, 36)          # layer lines, sides
BLACK = (33, 32, 36)
GOLD = (222, 178, 72)
PAPER = (239, 239, 239)       # plain label (picture fallback)

W, H, T, B0 = 2.2, 3.9, 0.45, 0.55
m = Model('arduboy', 'media', shell=[SHELL, EDGE])
m.extrude_xy([(-W, B0), (W, B0), (W, H - 0.5), (W - 0.5, H), (-W + 0.5, H), (-W, H - 0.5)], -T, T, SHELL, side=EDGE)
m.image_xy(-1.95, 0.75, 1.95, 3.65, T, fallback=PAPER, outline=[(-1.95, 0.75), (1.95, 0.75), (1.95, 3.35), (1.65, 3.65),
                                                               (-1.65, 3.65), (-1.95, 3.35)])
m.box(-1.6, 0, -0.27, 1.6, B0, 0.27, BLACK, faces={'top': None, 'bottom': None})     # open: the pins go up into it
b = back(m, -T)
for i in range(6):                                       # the printing's layer lines
    b.rect(-W + 0.1, 0.85 + i * 0.45, W - 0.1, 0.93 + i * 0.45, EDGE)
b.rect(-1.5, 0.62, 1.5, 0.72, GOLD)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
