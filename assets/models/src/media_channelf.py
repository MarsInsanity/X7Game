# SPDX-License-Identifier: GPL-3.0-or-later
"""Fairchild Videocart, 10.6 x 14.0 x 2.3 cm, standing on its grip end with
the label to +Z and the contacts at the top.

From Commons "Cartridge Fairchild Channel F.jpg" (the back, its contact
end open) and "Fairchild Video Entertainment System Channel F (1975) 2.jpg"
(one in the console). Signature features: the size of an 8-track tape, all
yellow, the corners cut at the contact end, the ribbed grip rounding over
into the other end, and a second, black label on that end, which faces the
player once it is in.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, body, front  # noqa: E402

YELLOW = (247, 182, 16)
SHADE = (206, 142, 8)         # ribs, seams
BLACK = (33, 32, 36)          # the end's label, the opening
SILVER = (206, 207, 214)
LABEL = (49, 48, 57)          # plain label (picture fallback)

W, H, T, C = 5.3, 14.0, 1.15, 0.9
m = Model('channelf', 'media', shell=[YELLOW, SHADE])
m.extrude_xy([(-W, 0.55), (W, 0.55), (W, H - C), (W - C, H), (-W + C, H), (-W, H - C)], -T, T, YELLOW)
body(m, [(-T, 0.0), (0.65, 0.0), (T, 0.55), (-T, 0.55)], -W, W, YELLOW, faces={2: None})
f = front(m, T)
for i in range(6):                                       # the ribs, on over the sides
    y = 0.7 + i * 0.38
    f.rect(-W, y, W, y + 0.15, SHADE)
    for s in (-1, 1):
        x = s * (W + 0.02)
        m.polygon([(x, y, -T), (x, y, T), (x, y + 0.15, T), (x, y + 0.15, -T)], SHADE, normal=(s, 0, 0))
m.image_xy(-4.95, 3.05, 4.95, 12.6, T, fallback=LABEL)
u = Plane(m, (0, 0, 0), (1, 0, 0), (0, 0, 1))            # the label on the end
u.rect(-4.5, -0.75, 4.5, 0.45, BLACK)
u.rect(-4.2, -0.3, -1.6, 0.0, SILVER, 0.04)
u.rect(-1.2, -0.3, 3.4, 0.0, YELLOW, 0.04)
t = Plane(m, (0, H, 0), (1, 0, 0), (0, 0, -1))           # the dust door over the contacts
t.rect(-4.2, -0.75, 4.2, -0.65, SHADE)
t.rect(-4.2, 0.45, 4.2, 0.55, SHADE)
b = back(m, -T)
b.rect(-W, 3.6, W, 3.75, SHADE)
b.rect(-4.4, 11.9, 4.4, 12.0, SHADE)
b.rect(-4.4, 4.3, 4.4, 11.2, SHADE)
b.rect(-4.28, 4.42, 4.28, 11.08, YELLOW, 0.03)
for x in (-3.4, 3.4):
    b.disc(x, 2.4, 0.3, BLACK, seg=6)
m.transform(range(len(m.tris)), m.move(0, 0.04, 0))      # the end's label is drawn 0.04 under it

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
