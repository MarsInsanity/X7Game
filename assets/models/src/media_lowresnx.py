# SPDX-License-Identifier: GPL-3.0-or-later
"""LowRes NX cartridge, 3.6 x 4.2 x 0.6 cm, standing on its contact end with
the label to +Z. LowRes NX is a program, so its cartridge is made up; its
manual gives it 32 KB of cartridge ROM.

The label has the shape of its 160 x 128 screen (`# image_aspect` 1.25), so
a program's picture shows uncropped. Black with an orange top and turquoise
marks, the colours of its own pages.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front  # noqa: E402

BLACK = (57, 60, 66)
EDGE = (82, 85, 90)
ORANGE = (255, 113, 0)
TEAL = (0, 170, 173)
GOLD = (222, 178, 72)
DARK = (24, 24, 28)

W, H, T = 1.8, 4.2, 0.28
m = Model('lowresnx', 'media', shell=[BLACK, EDGE, ORANGE])
m.extrude_xy([(-W + 0.12, 0), (W - 0.12, 0), (W, 0.12), (W, 3.75), (-W, 3.75), (-W, 0.12)], -T, T, BLACK, side=EDGE)
m.extrude_xy([(-W, 3.75), (W, 3.75), (W, H - 0.2), (W - 0.2, H), (-W + 0.2, H), (-W, H - 0.2)], -T - 0.03, T + 0.03, ORANGE)
f, b = front(m, T), back(m, -T)
LW = 3.2
LH = LW / 1.25
f.rect(-LW / 2 - 0.07, 1.0, LW / 2 + 0.07, 1.0 + LH + 0.14, DARK, 0.01)
m.image_xy(-LW / 2, 1.07, LW / 2, 1.07 + LH, T, fallback=TEAL, lift=0.02)
f.rect(-1.5, 0.55, -0.3, 0.72, TEAL, 0.01)
for i in range(4):
    f.rect(0.35 + i * 0.32, 0.5, 0.53 + i * 0.32, 0.76, TEAL, 0.01)
b.rect(-1.5, 0.0, 1.5, 0.6, DARK, 0.01)
for i in range(8):
    b.rect(-1.42 + i * 0.36, 0.05, -1.18 + i * 0.36, 0.52, GOLD, 0.02)
b.rect(-1.3, 1.3, 1.3, 3.3, EDGE, 0.01)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
