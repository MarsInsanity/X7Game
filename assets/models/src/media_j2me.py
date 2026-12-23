# SPDX-License-Identifier: GPL-3.0-or-later
"""Memory Stick PRO Duo, 2.0 x 3.1 x 0.16 cm, standing on its contact end
with the label to +Z: the card a Sony Ericsson phone keeps its Java games
on.

Signature features: the small black card with one rounded and one cut
corner at the contact end, the label over most of the front, the arrow that
shows which way it goes in, the gold contacts in their grooves on the back
and the write protect switch.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front  # noqa: E402

BLACK = (49, 52, 66)
EDGE = (82, 88, 107)
DEEP = (28, 28, 36)
GOLD = (222, 178, 72)
ARROW = (231, 231, 235)
LABEL = (66, 105, 165)        # plain label (picture fallback)

W, H, T = 1.0, 3.1, 0.08
m = Model('j2me', 'media', shell=[BLACK, EDGE])
m.extrude_xy([(-W + 0.1, 0), (W - 0.28, 0), (W, 0.28), (W, H - 0.08), (W - 0.08, H), (-W + 0.08, H), (-W, H - 0.08), (-W, 0.1)],
             -T, T, BLACK, side=EDGE)
f, b = front(m, T), back(m, -T)
m.image_xy(-0.9, 0.72, 0.9, 3.0, T, fallback=LABEL, lift=0.015, outline=Model.rounded_rect(-0.9, 0.72, 0.9, 3.0, 0.08, segments=1))
f.poly([(0, 0.14), (0.22, 0.42), (-0.22, 0.42)], ARROW, 0.015)
f.rect(-0.07, 0.42, 0.07, 0.58, ARROW, 0.015)
for i in range(10):
    x = -0.82 + i * 0.164
    b.rect(x, 0.05, x + 0.14, 0.62, DEEP, 0.01)
    b.rect(x + 0.02, 0.05, x + 0.12, 0.58, GOLD, 0.015)
b.rect(0.45, 2.6, 0.85, 2.85, DEEP, 0.015)
b.rect(0.45, 2.6, 0.63, 2.85, ARROW, 0.02)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
