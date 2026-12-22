# SPDX-License-Identifier: GPL-3.0-or-later
"""Commodore VIC-20 game cartridge, 13.2 x 7.2 x 1.9 cm, standing on its
contact end with the label to +Z.

Commodore's own shell, in the ivory of its games (Commons "ViC20
Cartridge.jpg", Clowns); proportions from the straight photo "4849 -
VIC-1211A Super Expander w 3k RAM.JPG" with the contact board's 44 fingers
(22 a side, 3.96 mm apart) as the scale. Signature features: very wide and
low, a bevel all round the front, the big label filling it, and the contact
end cut back between two legs so that the board's gold edge shows (Commons
"Commodore VIC-20 computer VIC-1212 Programmer's aid cartridge
Tietokonemuseo.JPG").
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, front, loft, rect  # noqa: E402

IVORY = (239, 235, 222)
SHADE = (206, 202, 189)       # the back, the bevel's shaded parts
DEEP = (57, 53, 49)           # inside the contact end
BOARD = (40, 92, 60)
GOLD = (222, 178, 72)
PAPER = (198, 203, 206)       # plain label (picture fallback)

W, H, T = 6.6, 7.2, 0.95      # half width, height, half thickness
B = 0.42                      # the bevel round the front
LEG, CUT = 5.25, 0.75         # the opening between the legs: half width, height

m = Model('vic20', 'media', shell=[IVORY, SHADE])

# the front: a flat face inside a bevel, the opening cut out at the bottom
face = [(-W + B, B), (-LEG, B), (-LEG, CUT), (LEG, CUT), (LEG, B), (W - B, B), (W - B, H - B), (-W + B, H - B)]
f = front(m, T)
f.sheet(face, [], IVORY)
outer = [(-W, 0.0), (W, 0.0), (W, H), (-W, H)]
inner = [(-W + B, B), (W - B, B), (W - B, H - B), (-W + B, H - B)]
z1 = T - 0.35
for i in (1, 2, 3):
    j = (i + 1) % 4
    q = [(*outer[i], z1), (*outer[j], z1), (*inner[j], T), (*inner[i], T)]
    m.polygon(q, IVORY, normal=((0, -1, 1), (1, 0, 1), (0, 1, 1), (-1, 0, 1))[i])
for s in (-1, 1):                                       # the bevel over the legs
    m.polygon([(s * W, 0, z1), (s * LEG, 0, z1), (s * LEG, B, T), (s * (W - B), B, T)], IVORY, normal=(0, -1, 1))
# the back, the sides, the top
b = back(m, -T)
b.sheet([(-W, 0), (-LEG, 0), (-LEG, CUT), (LEG, CUT), (LEG, 0), (W, 0), (W, H), (-W, H)], [], SHADE)
for s in (-1, 1):
    m.polygon([(s * W, 0, -T), (s * W, 0, z1), (s * W, H, z1), (s * W, H, -T)], IVORY, normal=(s, 0, 0))
    m.polygon([(s * LEG, 0, -T), (s * LEG, 0, z1), (s * LEG, B, T), (s * LEG, CUT, T), (s * LEG, CUT, -T)], SHADE,
              normal=(-s, 0, 0))
m.polygon([(-W, H, -T), (W, H, -T), (W, H, z1), (-W, H, z1)], IVORY, normal=(0, 1, 0))
u = Plane(m, (0, 0, 0), (1, 0, 0), (0, 0, 1))           # the undersides of the legs
u.rect(-W, -T, -LEG, z1, SHADE, 0)
u.rect(LEG, -T, W, z1, SHADE, 0)
c = Plane(m, (0, CUT, 0), (1, 0, 0), (0, 0, 1))         # the opening's top, dark, with the board in it
c.rect(-LEG, -T, LEG, T, DEEP, 0)
m.box(-4.6, 0.12, -0.08, 4.6, CUT, 0.08, BOARD, faces={'top': None})
g = front(m, 0.08)
for i in range(22):
    x = -4.36 + i * 0.396
    g.rect(x, 0.14, x + 0.25, CUT, GOLD)
# the label
m.image_xy(-5.75, 0.95, 5.75, 6.35, T, fallback=PAPER, outline=Model.rounded_rect(-5.75, 0.95, 5.75, 6.35, 0.15, segments=1))
# the back: four screws
for x in (-5.3, 5.3):
    for y in (1.6, 6.2):
        b.disc(x, y, 0.3, DEEP, seg=6)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
