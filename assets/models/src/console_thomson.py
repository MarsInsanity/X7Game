# SPDX-License-Identifier: GPL-3.0-or-later
"""Thomson TO7/70 (1984), low-poly, 44 x 24 x 5.6 cm.

From Commons "Thomson TO7 (CNAM-IMG 0580).jpg" and "Thomson TO7-70.jpg"
(from above) and "Thomson TO7-IMG 4852.JPG" (a TO7 with its bay open: the
same case); the keys, 1.9 cm apart, are the scale. What makes it a TO7/70:
  * the wide flat pale case, the band of louvres along the back
  * the cartridge bay at the LEFT: its lid carries a dark window, through
    which the cartridge's label shows, with the eject bar under it
  * the pale keys in a brownish tray, the yellow ENTER key, the cursor keys
    on their own at the right

The lid swings up at its back edge, the MEMO7 cartridge goes in flat, label
up, and the lid closes over it.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, body, front, level, rect, save_system, slope  # noqa: E402

CASE = (214, 215, 211)
LINE = (148, 150, 148)        # seams, louvres
TRAY = (156, 138, 132)        # the keyboard's tray
KEY = (239, 235, 231)
GAP = (90, 77, 74)
YELLOW = (247, 206, 41)
BAY = (41, 36, 33)            # inside the bay
INNER = (181, 182, 178)       # the lid's inside
SILVER = (173, 178, 189)

m = Model('thomson', 'console')
X = 22.0
Z0, Y0, Z1, Y1 = 11.6, 2.3, -7.0, 4.7                    # the main slope
prof = [(11.9, 0), (12.0, 0.4), (12.0, 1.9), (Z0, Y0), (Z1, Y1), (-7.3, 5.1), (-11.4, 5.6), (-12.0, 5.1), (-12.0, 0)]
body(m, prof, -X, X, CASE, faces={3: None, 8: None})
P = slope(m, Y0, Z0, Y1, Z1)
B = lambda z: (Z0 - z) * P.len / (Z0 - Z1)               # noqa: E731
L0, L1, LB0, LB1 = -21.6, -10.8, B(8.7), B(-1.4)         # the bay
P.sheet(rect(-X, 0, X, P.len), [(L0, LB0, L1, LB1)], CASE)
DEEP = 2.25
P.well(L0, LB0, L1, LB1, DEEP, BAY)

# the lid: a frame round the window, its edges and its inside
w0, w1, v0, v1 = -20.1, -12.4, B(6.6), B(3.3)
g, t = 0.06, 0.3
with m.part('lid'):
    P.sheet(rect(L0 + g, LB0 + g, L1 - g, LB1 - g), [(w0, v0, w1, v1)], CASE)
    P.walls(rect(L0 + g, LB0 + g, L1 - g, LB1 - g), -t, 0, INNER)
    P.walls(rect(w0, v0, w1, v1), -t, 0, BAY, inward=True)
    Q = Plane(m, P.at(0, 0, -t), (-1, 0, 0), P.v)
    Q.sheet(rect(-L1 + g, LB0 + g, -L0 - g, LB1 - g), [(-w1, v0, -w0, v1)], INNER)
    P.rect(L0 + g, v0 - 0.1, L1 - g, v0 - 0.02, LINE)
    P.rect(L0 + g, v1 + 0.02, L1 - g, v1 + 0.1, LINE)
P.block(-18.8, B(10.4), -14.6, B(8.95), 0.35, CASE, inset=0.12)
P.walls(rect(-18.9, B(10.5), -14.5, B(8.85)), 0, 0.02, LINE)
P.rect(-20.3, B(10.1), -19.5, B(9.4), GAP)
P.rect(-X, B(-1.75), X, B(-1.62), LINE)
P.rect(-10.7, B(8.75), -10.6, B(-1.62), LINE)

# the panel and the louvres at the back, the badge
P.rect(-21.0, B(-4.85), 21.0, B(-4.72), LINE)
P.rect(-21.0, B(-6.75), 21.0, B(-6.62), LINE)
P.rect(11.0, B(-4.72), 11.12, B(-6.62), LINE)
P.block(-7.6, B(-3.9), -2.4, B(-5.2), 0.2, CASE, inset=0.1)
P.rect(16.4, B(-2.35), 21.0, B(-3.15), SILVER)
r = slope(m, 5.1, -7.3, 5.6, -11.4)
for i in range(5):
    r.rect(-X, 0.35 + i * 0.78, X, 0.68 + i * 0.78, LINE)
front(m, 12.0).rect(-X, 1.0, X, 1.1, LINE)

# the keys
P.rect(-10.4, B(9.3), 21.3, B(-0.95), TRAY)
U = 1.9
R = [B(z) for z in (0.25, 2.1, 3.95, 5.8, 7.65)]
kw = dict(h=0.7, inset=0.2, space=0.22)


def row(b, a0, ws):
    P.rect(a0 - 0.12, b - 0.98, a0 + sum(ws) * U + 0.12, b + 0.98, GAP, 0.03)
    P.keys(a0, b - 0.86, b + 0.86, [w * U for w in ws], KEY, GAP, **kw)


row(R[0], -9.4, [1.2] + [1] * 12)
row(R[1], -9.4, [1.6] + [1] * 10 + [1.6])
row(R[2], -9.4, [2.0] + [1] * 9 + [2.2])
row(R[3], -9.4, [2.5] + [1] * 9 + [1.7])
row(R[4], -3.6, [7.8])
P.rect(-9.4 + 11 * U + 0.12, R[2] - 0.66, -9.4 + 13.2 * U - 0.2, R[2] + 0.66, YELLOW, 0.72)
row(R[0], 17.5, [1])
row(R[1], 16.55, [1, 1])
row(R[2], 17.5, [1])
row(R[3], 16.55, [1, 1])

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    tilt = -90 + math.degrees(math.atan2(Y1 - Y0, Z0 - Z1))
    cx, cb, h = (L0 + L1) / 2, B(8.45), -DEEP + 0.9 + 0.06
    seat = P.at(cx, cb, h)
    print(save_system('thomson', [-24, 40], [((cx, seat[1] + 14.0, seat[2] + 7.5), (tilt, 0, 0)),
                                             ((cx, seat[1] + 2.6, seat[2] + 0.1), (tilt, 0, 0)), (seat, (tilt, 0, 0))],
                      parts={'lid': {'hinge': {'pivot': [round(v, 3) for v in P.at(0, LB1 - g, 0)], 'axis': [1, 0, 0], 'angle': -80}}},
                      steps=[{'time': 0.3, 'open': ['lid']}, {'time': 0.7, 'media': [0, 2]}, {'time': 0.3, 'close': ['lid']}]))
