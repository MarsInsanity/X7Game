# SPDX-License-Identifier: GPL-3.0-or-later
"""Watara Supervision cartridge, 5.5 x 4.9 x 0.9 cm, standing on its contact
end with the label to +Z.

From Commons "Quickshot Watara Supervision game cartridge super block.png",
and "Watara.JPG" with a 2 euro coin as the scale. Signature features: the
wide, low grey shell, the finger groove along its top, the landscape label,
and the row of contacts standing out bare under it.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front, loft  # noqa: E402

GREY = (132, 134, 140)
EDGE = (165, 166, 173)        # bevels, the groove's lit side
DARK = (82, 81, 90)
BOARD = (57, 97, 66)
GOLD = (214, 174, 82)
LABEL = (198, 97, 140)        # plain label (picture fallback)

W, T, B0, H, E = 2.75, 0.45, 0.6, 4.9, 0.12
m = Model('supervision', 'media', shell=[GREY, EDGE, DARK])


def ring(d, z):
    return [(-W + d, B0, z), (W - d, B0, z), (W - d, H - d, z), (-W + d, H - d, z)]


f, b = front(m, T), back(m, -T)
f.poly([p[:2] for p in ring(E, 0)], GREY)
b.poly([(-p[0], p[1]) for p in ring(E, 0)][::-1], DARK)
loft(m, ring(E, T), ring(0, T - E), EDGE, skip=(0,))
loft(m, ring(0, T - E), ring(0, E - T), GREY)
loft(m, ring(E, -T), ring(0, E - T), GREY, skip=(0,))
f.poly([(-2.2, 4.12), (2.2, 4.12), (2.0, 4.55), (-2.0, 4.55)], DARK, 0.02)       # the finger groove
f.rect(-2.0, 4.12, 2.0, 4.2, EDGE, 0.03)
m.image_xy(-2.4, 1.0, 2.4, 3.9, T, fallback=LABEL, outline=Model.rounded_rect(-2.4, 1.0, 2.4, 3.9, 0.2, segments=1))
m.box(-2.45, 0, -0.1, 2.45, B0, 0.1, BOARD, faces={'top': None})
c = front(m, 0.1)
for i in range(14):
    x = -2.35 + i * 0.34
    c.rect(x, 0.05, x + 0.22, B0, GOLD)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
