# SPDX-License-Identifier: GPL-3.0-or-later
"""Nintendo DS game card, 3.3 x 3.5 x 0.38 cm, standing on its contact end
with the label to +Z.

Measured on the straight photos Commons "Nintendo DS game card.jpg" (front)
and "Nintendo-ds-cartridge.jpg" (back). Signature features: the small dark
grey shell with a raised rim round the big label, the label's one cut
corner, the little arrow under it, the notch in one side that locks it in
the slot; at the back the contacts deep in a comb of black ribs.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front, rect  # noqa: E402

GREY = (82, 81, 90)           # the shell
RIM = (107, 105, 115)         # its rim, the sides
DEEP = (49, 48, 57)           # the recess, the ribs
GOLD = (206, 125, 41)         # the contacts
BOARD = (66, 121, 66)
WHITE = (231, 231, 231)       # plain label (picture fallback)

W, H, T = 1.65, 3.5, 0.19
m = Model('nds', 'media', shell=[GREY, RIM])
o = [(-W + 0.1, 0.0), (W - 0.28, 0.0), (W - 0.1, 0.12), (W - 0.1, 0.3), (W, 0.42), (W, H - 0.1), (W - 0.1, H), (-W + 0.1, H), (-W, H - 0.1),
     (-W, 1.72), (-W + 0.15, 1.62), (-W + 0.15, 1.36), (-W, 1.26), (-W, 0.1)]
f, b = front(m, T), back(m, -T)
hole = (-1.45, 0.24, 1.45, H - 0.12)
f.sheet(o, [hole], RIM)
f.walls(rect(*hole), -0.05, 0, DEEP, inward=True)
f.rect(*hole, GREY, -0.05)
b.poly([(-x, y) for x, y in o][::-1], GREY)
for i in range(len(o)):
    (x0, y0), (x1, y1) = o[i], o[(i + 1) % len(o)]
    m.polygon([(x0, y0, -T), (x1, y1, -T), (x1, y1, T), (x0, y0, T)], RIM, normal=(y1 - y0, x0 - x1, 0))
lab = [(-1.12, 0.4), (1.36, 0.4), (1.36, 3.32), (-1.36, 3.32), (-1.36, 0.64)]
m.image_polygon([(x, y, T - 0.02) for x, y in lab], ((-1.36, 0.4, T - 0.02), (1.36, 0.4, T - 0.02), (-1.36, 3.32, T - 0.02)), WHITE, normal=(0, 0, 1))
f.poly([(0.0, 0.05), (0.16, 0.2), (-0.16, 0.2)], DEEP, 0.01)
# the back: the contacts between their ribs, the moulded panel
b.rect(-1.35, 0.0, 1.35, 1.0, DEEP, 0.01)
b.rect(-1.3, 0.78, 1.3, 0.95, BOARD, 0.02)
for i in range(17):
    x = -1.28 + i * 0.153
    b.rect(x, 0.12, x + 0.1, 0.78, GOLD, 0.02)
b.rect(-1.3, 1.25, 1.3, 1.29, DEEP, 0.01)
b.rect(-0.55, 2.55, 0.55, 2.85, RIM, 0.01)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
