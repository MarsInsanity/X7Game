# SPDX-License-Identifier: GPL-3.0-or-later
"""Fairchild Channel F (Video Entertainment System, 1976), low-poly, about
31.8 x 28 x 10.4 cm. No size could be found, so its Videocart is the scale.

From Commons "Fairchild-Channel-F.jpg" (front left), "Fairchild Video
Entertainment System Channel F (1975) 2.jpg" (from above, a cartridge in)
and "Fairchild Channel F. (1985) 06.jpg" (the slot). What makes it a
Channel F:
  * wood grain ends that spread towards the bottom, and a wood grain band
    along the front
  * the big smoked lid over the back two thirds, which hides the two hand
    controllers, with a thin nameplate across it
  * the panel in front of it: a yellow reset button and four pale ones in a
    white-lined frame at the left, the cartridge chute at the right with its
    "press to eject" bar

The Videocart goes in flat from the front, label up, contacts first; its
ribbed end stays outside.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, level, save_system, slope  # noqa: E402

BLACK = (57, 56, 61)          # the textured panel
LID = (45, 41, 44)            # the smoked lid
DARK = (24, 24, 28)           # frames, the base, the eject bar
HOLE = (12, 12, 12)
WOOD = (123, 69, 49)
GRAIN = (90, 45, 33)
YELLOW = (255, 215, 49)
PALE = (214, 211, 189)        # buttons, the white lines
SILVER = (165, 170, 178)

m = Model('channelf', 'console')
XI, XO = 14.6, 15.9           # the black part's half width; the ends': XO - 0.12 y
ZF, ZB, ZS = 13.6, -14.0, 3.4 # the panel's front edge, the back, the step
YF, YS, YT, YB = 3.7, 5.0, 8.2, 10.4
P = slope(m, YF, ZF, YS, ZS)
Q = slope(m, YT, 2.7, YB, ZB + 0.5)
CA, CB = 1.7, 13.1            # the chute: level, so it cuts into the panel towards the step
CY, CZ = 4.65, 6.2            # its floor's height, z where it runs out into the panel
C0 = (ZF - CZ) * P.len / (ZF - ZS)
CH = 2.25                     # the opening's height up the step

# the panel, the step with the opening, the lid, the back
P.sheet([(-XI, 0), (XI, 0), (XI, P.len), (CB, P.len), (CB, C0), (CA, C0), (CA, P.len), (-XI, P.len)], [], BLACK)
S = Plane(m, (0, YS, ZS), (1, 0, 0), (0, YT - YS, 2.7 - ZS))
SL = math.hypot(YT - YS, 2.7 - ZS)
S.sheet([(-XI, 0), (CA, 0), (CA, CH), (CB, CH), (CB, 0), (XI, 0), (XI, SL), (-XI, SL)], [], LID)
Q.rect(-XI, 0, XI, Q.len, LID, 0)
back(m, ZB).rect(-XI, 0.8, XI, YB - 0.4, BLACK, 0)
m.polygon([(-XI, YB, ZB + 0.5), (XI, YB, ZB + 0.5), (XI, YB - 0.4, ZB), (-XI, YB - 0.4, ZB)], LID, normal=(0, 1, -1))
# the chute's floor and walls, the tunnel under the lid
t = level(m, CY)
t.rect(CA, -CZ, CB, -ZS, DARK, 0)
for x, n in ((CA, 1), (CB, -1)):
    m.polygon([(x, CY, ZS), (x, YS, ZS), (x, CY, CZ)], BLACK, normal=(n, 0, 0))
F0, F1 = (CA, CY, ZS), (CB, CY, ZS)
R0, R1 = S.at(CA, CH), S.at(CB, CH)
go = lambda p: (p[0], p[1], -7.0)                        # noqa: E731
m.polygon([F0, F1, go(F1), go(F0)], HOLE, normal=(0, 1, 0))
m.polygon([R0, R1, go(R1), go(R0)], HOLE, normal=(0, -1, 0))
m.polygon([F0, go(F0), go(R0), R0], HOLE, normal=(1, 0, 0))
m.polygon([F1, go(F1), go(R1), R1], HOLE, normal=(-1, 0, 0))
m.polygon([go(F0), go(F1), go(R1), go(R0)], HOLE, normal=(0, 0, 1))
for a0, b0, a1, b1 in ((CA + 0.9, 0.5 - CZ, CB - 0.9, 0.68 - CZ), (CA + 0.9, 0.5 - CZ, CA + 1.08, -ZS),
                       (CB - 1.08, 0.5 - CZ, CB - 0.9, -ZS)):
    t.rect(a0, b0, a1, b1, PALE)
# the eject bar
P.block(2.6, 1.1, 12.2, 3.5, 0.55, DARK, inset=0.2)
P.rect(4.7, 1.7, 10.1, 2.9, PALE, 0.57)
P.rect(4.8, 1.8, 10.0, 2.8, DARK, 0.58)
# the buttons in their frame
P.rect(-13.2, 1.2, -0.2, 8.6, DARK)
P.rect(-12.6, 6.5, -0.8, 6.7, PALE, 0.03)
P.rect(-11.0, 2.3, -0.8, 2.5, PALE, 0.03)
P.rect(-9.9, 7.4, -0.8, 7.6, PALE, 0.03)
for i, c in enumerate((YELLOW, PALE, PALE, PALE, PALE)):
    a = -12.6 + i * 2.45
    P.block(a, 3.2, a + 1.9, 5.6, 0.6, c, inset=0.15)
# the nameplate across the lid
Q.rect(-12.4, Q.len - 3.0, 12.4, Q.len - 1.7, PALE)
Q.rect(-12.3, Q.len - 2.9, 12.3, Q.len - 1.8, DARK, 0.03)
Q.rect(-10.6, Q.len - 2.65, -6.6, Q.len - 2.05, SILVER, 0.04)

# the wood: the ends, their top edges, the band along the front; the base
side = [(ZF + 0.75, 0.9), (ZF + 0.1, YF + 0.12), (ZS + 0.1, YS + 0.12), (2.8, YT + 0.12), (ZB + 0.5, YB + 0.12), (ZB, YB - 0.4),
        (ZB, 0.9)]
xo = lambda y: XO - 0.12 * y                             # noqa: E731
for s in (-1, 1):
    m.polygon([(s * xo(y), y, z) for z, y in side], WOOD, normal=(s, 0.12, 0))
    m.polygon([(s * XI, y, z) for z, y in side], WOOD, normal=(-s, 0, 0))
    for i in range(5):
        (z0, y0), (z1, y1) = side[i], side[i + 1]
        m.polygon([(s * XI, y0, z0), (s * xo(y0), y0, z0), (s * xo(y1), y1, z1), (s * XI, y1, z1)], WOOD,
                  normal=(0, z0 - z1, y1 - y0 if i else 1))
    for z0, z1, y in ((ZF - 0.5, -12.0, 1.9), (ZF - 1.5, -12.6, 2.9), (0.5, -13.0, 5.6), (-1.0, -13.0, 7.4)):
        x = lambda v: s * (xo(v) + 0.02)                 # noqa: E731
        m.polygon([(x(y), y, z0), (x(y), y, z1), (x(y + 0.22), y + 0.22, z1), (x(y + 0.22), y + 0.22, z0)], GRAIN,
                  normal=(s, 0.12, 0))
w = Plane(m, (0, 0.9, ZF + 0.65), (1, 0, 0), (0, YF - 0.9, -0.65))
wl = math.hypot(YF - 0.9, 0.65)
w.rect(-XI, 0, XI, wl, WOOD, 0)
for v in (0.7, 1.7):
    w.rect(-XI, v, XI, v + 0.2, GRAIN)
m.box(-XI + 0.6, 0, ZB + 1.0, XI - 0.6, 0.9, ZF - 0.6, DARK, faces={'bottom': None, 'top': None})

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    seat = ((CA + CB) / 2, CY + 1.15 + 0.08, ZS + 5.2)
    print(save_system('channelf', [22, 36], [((seat[0], seat[1], seat[2] + 14.5), (-90, 0, 0)), (seat, (-90, 0, 0))],
                      steps=[{'time': 1.0, 'media': [0, 1]}]))
