# SPDX-License-Identifier: GPL-3.0-or-later
"""Sony UMD (Universal Media Disc), 6.4 x 6.6 x 0.42 cm, standing upright,
printed side to +Z.

Measured on the straight photos Commons "Cars UMD.jpg", "Pursuit Force UMD
(front).jpg" and "(back).jpg". Signature features: the white shell, a half
circle at the top, the sides running straight down to two corners and a
shallow curve along the bottom; the disc showing through a clear window,
its printed ring round the big white hub, a clear rim outside it; at the
back the gold data side, the shutter and the two dimples.

The printed ring is the game's picture.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front  # noqa: E402

WHITE = (239, 239, 243)       # shell, hub
EDGE = (198, 199, 206)
RIM = (140, 146, 156)         # the clear rim round the print
DATA = (140, 121, 66)         # the gold data side
SEAM = (156, 158, 165)
DARK = (57, 56, 61)
BLUE = (57, 101, 189)         # where the hub is printed
LABEL = (41, 73, 148)         # plain print (picture fallback)

R, CY, T = 3.2, 3.36, 0.21    # the shell's half circle: radius, centre's height; half thickness
N = 10
o = [(R * math.cos(math.pi * i / N), CY + R * math.sin(math.pi * i / N)) for i in range(N + 1)]
o += [(-3.22, 0.95), (-2.9, 0.6), (-1.5, 0.12), (0.0, 0.0), (1.5, 0.12), (2.9, 0.6), (3.22, 0.95)]

m = Model('psp', 'media', shell=[WHITE, EDGE])
m.extrude_xy(o, -T, T, WHITE, side=EDGE)
f, b = front(m, T), back(m, -T)
f.disc(0, CY, 2.93, RIM, 0.01, seg=18)
m.image_ring(0, CY, T + 0.03, 1.42, 2.6, segments=18, fallback=LABEL)
f.disc(0, CY, 1.44, WHITE, 0.05, seg=14)
f.rect(-0.72, CY - 0.05, 0.72, CY + 0.33, BLUE, 0.06)
f.rect(-0.72, CY - 0.32, 0.72, CY - 0.2, SEAM, 0.06)
f.rect(-2.95, 0.85, -2.05, 1.0, SEAM, 0.02)
f.rect(2.2, 0.78, 2.7, 1.05, SEAM, 0.02)
b.disc(0, CY, 2.88, DATA, 0.01, seg=16)
b.disc(0, CY, 1.15, SEAM, 0.02, seg=10)
b.disc(0, CY, 0.8, DARK, 0.03, seg=8)
b.disc(0, CY, 0.12, WHITE, 0.04, seg=4)
b.rect(-3.1, CY + 0.95, -0.95, CY + 1.03, DARK, 0.03)    # the shutter
b.rect(-3.1, CY - 0.95, -0.95, CY - 0.87, DARK, 0.03)
b.rect(-1.03, CY - 0.95, -0.95, CY + 1.03, DARK, 0.03)
for x in (-2.05, 2.05):
    b.disc(x, 0.95, 0.24, SEAM, 0.02, seg=6)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
