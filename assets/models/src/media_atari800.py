# SPDX-License-Identifier: GPL-3.0-or-later
"""Atari 8-bit computer cartridge (CXL40xx), 6.9 x 8.1 x 2.1 cm, standing on
its contact end with the label to +Z.

From Commons "Atari Asteroids cart CXL4013 original style (front top
right).jpg", "(base).jpg" and "(rear).jpg". Signature features: the dark
brown shell with two plain side rails standing a little proud of the front,
the big label over the upper three quarters, the ribbed grip under it, the
ribbed contact end with its dust slot, and the silver-edged label on the
end that shows from above once it is in the computer.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, body, front, level, rect  # noqa: E402

BROWN = (74, 62, 56)          # the shell
RAIL = (96, 84, 76)           # its side rails
DARK = (33, 28, 28)           # grooves, the end label, the dust slot
SILVER = (165, 165, 173)      # the end label's edge
LABEL = (49, 49, 66)          # plain label (picture fallback)

W, H, T = 3.45, 8.1, 1.05     # half width, height, half thickness
R = 0.32                      # width of a side rail
F = T - 0.1                   # the front between the rails
Y0 = 1.95                     # the label's lower edge

m = Model('atari800', 'media', shell=[BROWN, RAIL])
prof = [(-T, 0.0), (F, 0.0), (F, H - 0.35), (F - 0.3, H), (-T + 0.25, H), (-T, H - 0.25)]
body(m, prof, -W + R, W - R, BROWN, caps=(False, False))
rail = [(-T, 0.0), (T, 0.0), (T, H - 0.35), (T - 0.35, H + 0.06), (-T + 0.25, H + 0.06), (-T, H - 0.25)]
for s in (-1, 1):
    body(m, rail, min(s * W, s * (W - R)), max(s * W, s * (W - R)), RAIL)
f = front(m, F)
m.image_xy(-W + R + 0.08, Y0, W - R - 0.08, H - 0.45, F, fallback=LABEL)
for i in range(13):                                     # the grip
    x = -2.94 + i * 0.49
    f.rect(x - 0.07, 0.1, x + 0.07, Y0 - 0.18, DARK)
t = level(m, H)                                         # the label on the end
t.rect(-W + R + 0.05, -F + 0.34, W - R - 0.05, T - 0.3, SILVER)
t.rect(-W + R + 0.15, -F + 0.44, W - R - 0.15, T - 0.4, DARK, 0.03)
u = Plane(m, (0, 0, 0), (1, 0, 0), (0, 0, 1))           # the contact end
u.rect(-W + R + 0.1, -0.18, W - R - 0.1, 0.18, DARK)
for s in (-1, 1):                                       # the seam round the sides
    x = s * (W + 0.02)
    m.polygon([(x, 0, 0.1), (x, 0, 0.2), (x, H, 0.2), (x, H, 0.1)], DARK, normal=(s, 0, 0))
b = back(m, -T)
b.rect(-W + 0.25, 0.25, W - 0.25, H - 0.6, SILVER)
b.rect(-W + 0.35, 0.35, W - 0.35, H - 0.7, DARK, 0.03)
b.disc(0, 4.1, 0.3, BROWN, 0.05, seg=6)
m.transform(range(len(m.tris)), m.move(0, 0.02, 0))     # the dust slot is drawn 0.02 under the end

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
