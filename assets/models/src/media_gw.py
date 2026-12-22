# SPDX-License-Identifier: GPL-3.0-or-later
"""The LCD panel of a Game & Watch, 5.6 x 3.9 x 0.3 cm, standing upright.

A Game & Watch has one game built in and no cartridge. What changes from
one to the next is the LCD panel with its printed scene, so that is the
medium here: the game's picture is on the glass, and the panel goes into
the screen's window (see console_gw.py). Signature features: the glass with
a dark edge, the metal frame that holds it, the striped rubber strips along
top and bottom that connect it to the board.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front  # noqa: E402

METAL = (181, 186, 189)       # the holding frame
EDGE = (123, 130, 135)
DARK = (41, 45, 49)           # the edge printed round the picture
ZEBRA = (206, 101, 140)       # the pink rubber strips
STRIPE = (57, 24, 41)
BACK = (90, 97, 99)
LCD = (165, 178, 165)         # plain glass (picture fallback)

W, H, T = 2.8, 3.9, 0.15
m = Model('gw', 'media', shell=[METAL, EDGE])
m.extrude_xy([(-W, 0.12), (-W + 0.12, 0), (W - 0.12, 0), (W, 0.12), (W, H - 0.12), (W - 0.12, H), (-W + 0.12, H), (-W, H - 0.12)],
             -T, T, METAL, back=BACK, side=EDGE)
f = front(m, T)
f.rect(-2.62, 0.18, 2.62, 3.72, DARK)
m.image_xy(-2.5, 0.3, 2.5, 3.6, T, fallback=LCD, lift=0.04)
b = back(m, -T)
for y in (0.3, 3.2):
    b.rect(-2.4, y, 2.4, y + 0.4, ZEBRA)
    for i in range(12):
        b.rect(-2.3 + i * 0.4, y, -2.12 + i * 0.4, y + 0.4, STRIPE, 0.03)
b.rect(-2.2, 1.0, 2.2, 2.9, METAL)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
