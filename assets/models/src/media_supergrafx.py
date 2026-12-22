# SPDX-License-Identifier: GPL-3.0-or-later
"""SuperGrafx HuCard: the PC Engine's card, 5.4 x 8.5 x 0.3 cm, standing
upright, label facing +Z.

A SuperGrafx takes its card from behind, contacts towards the player, so
the SuperGrafx's own cards have the label printed the other way up: its
top is at the END AWAY from the contacts (Commons: "NEC PC Engine
SuperGrafx.jpg", a card in the slot, its picture upright from the front).
The gold contacts are on a black strip along the bottom, on the label side;
the lower 3.4 cm, which go into the console, are plain white plastic.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front  # noqa: E402

CARD = (222, 224, 230)        # silver-white plastic
EDGE = (140, 142, 152)        # card edges
BACK = (176, 178, 188)        # back face
PANEL = (150, 152, 164)       # its moulded panel
STRIP = (22, 22, 28)          # black strip under the contacts
GOLD = (226, 182, 60)         # contact fingers
LABEL = (52, 64, 132)         # plain label (picture fallback)
MARK = (24, 176, 96)          # the green mark by the label

W2, H, T2 = 2.7, 8.5, 0.15

m = Model('supergrafx', 'media', shell=[CARD, BACK, EDGE, PANEL])
m.extrude_xy(Model.rounded_rect(-W2, 0.0, W2, H, 0.25, segments=3), -T2, T2, CARD, back=BACK, side=EDGE)
f = front(m, T2)
f.rect(-2.5, 0.12, 2.5, 0.64, STRIP)
for s in (-1, 1):
    for i in range(9):
        a, b = sorted((s * (0.13 + i * 0.256), s * (0.32 + i * 0.256)))
        f.rect(a, 0.18, b, 0.5, GOLD, 0.04)
f.rect(-2.45, 3.1, 2.45, 3.18, EDGE)                    # the line where the slot ends
m.image_xy(-2.45, 3.55, 2.45, 8.0, T2, fallback=LABEL, outline=Model.rounded_rect(-2.45, 3.55, 2.45, 8.0, 0.12, segments=1))
back(m, -T2).rect(-1.9, 2.0, 1.9, 6.8, PANEL)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
