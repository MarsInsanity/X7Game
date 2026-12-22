# SPDX-License-Identifier: GPL-3.0-or-later
"""TIC-80 cartridge, 7.4 x 7.2 x 1.1 cm, standing on its contact end with the
label to +Z. TIC-80 is a program, so its cartridge is made up.

Every TIC-80 cartridge carries a cover picture of 240 x 136 pixels, its
whole screen. The label has exactly that shape (`# image_aspect` 1.7647), so
the cover shows uncropped. The rest is drawn like its own pixel art: corners
cut in steps, colours from its default palette, a row of palette colours
under the label.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front  # noqa: E402

YELLOW = (255, 205, 117)      # palette colours (its "Sweetie 16")
ORANGE = (239, 125, 87)
DARK = (51, 60, 87)
BLACK = (26, 28, 44)
WHITE = (244, 244, 244)
RED = (177, 62, 83)
GREEN = (56, 183, 100)
BLUE = (59, 93, 201)

W, H, T, S = 3.7, 7.2, 0.5, 0.35
m = Model('tic80', 'media', shell=[YELLOW, ORANGE])
o = [(-W, 0.9), (W, 0.9), (W, H - 2 * S), (W - S, H - 2 * S), (W - S, H - S), (W - 2 * S, H - S), (W - 2 * S, H), (-W + 2 * S, H),
     (-W + 2 * S, H - S), (-W + S, H - S), (-W + S, H - 2 * S), (-W, H - 2 * S)]
m.extrude_xy(o, -T, T, YELLOW, side=ORANGE)
f, b = front(m, T), back(m, -T)
LW, LH = 6.6, 6.6 * 136 / 240
f.rect(-LW / 2 - 0.12, 2.25, LW / 2 + 0.12, 2.25 + LH + 0.24, DARK, 0.02)
m.image_xy(-LW / 2, 2.37, LW / 2, 2.37 + LH, T, fallback=BLACK, lift=0.04)
for i, c in enumerate((BLACK, RED, ORANGE, GREEN, BLUE, WHITE)):
    f.rect(-1.95 + i * 0.65, 1.35, -1.3 + i * 0.65, 1.85, c)
m.box(-2.9, 0, -0.32, 2.9, 0.9, 0.32, DARK, faces={'top': None})
c = front(m, 0.32)
for i in range(8):
    x = -2.65 + i * 0.68
    c.rect(x, 0.12, x + 0.42, 0.8, YELLOW)
b.rect(-2.6, 2.4, 2.6, 5.9, ORANGE)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
