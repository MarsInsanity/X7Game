# SPDX-License-Identifier: GPL-3.0-or-later
"""Commodore Amiga 500 (1987), low-poly, 47 x 33 x 6.2 cm. The folder is
RecalBox's amiga600, which holds the A500's and the A600's games.

From Commons "Amiga 500 Plus (white background).jpg" and "Commodore Amiga
500+.jpg" (from above, the same case), "Amiga external floppy drive atop
black-coloured A-500 (35215718861).jpg" (the right end with the drive) and
"Amiga 500, angled, Google NY office computer museum.jpg". What makes it an
A500:
  * the deep beige case: a long keyboard wedge, the crease, then the rear
    cover with its rows of long vent slots and the comb of fins at the back
  * off-white keys with grey ones round them, the row of function keys, the
    cursor cross and the number pad
  * the nameplate and the two lights at the right
  * the floppy drive in the right end, a notch for the finger over the
    slot, the eject button behind it

The disk goes into the drive label up, shutter first; the eject button
pops out and the drive light comes on.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import body, front, right, save_system, slope  # noqa: E402

CASE = (210, 202, 185)        # beige
SHADE = (165, 157, 142)       # seams, fins, grooves
VENT = (49, 45, 41)           # open slots
KEY = (235, 231, 219)
GREY = (156, 150, 140)        # the grey keys
GAP = (82, 77, 70)
PLATE = (231, 231, 231)       # nameplate
HOLE = (20, 20, 22)
RED = (214, 44, 36)
GREEN = (66, 200, 66)
DIM = (57, 89, 57)            # the drive light, off

X = 23.5
ZC, ZT, ZE = -2.8, -7.0, -13.7                           # crease, top of the cover, its end
m = Model('amiga600', 'console')
prof = [(12.0, 0.0), (16.5, 0.9), (16.5, 1.9), (16.1, 2.3), (ZC, 4.6), (ZT, 5.9), (ZE, 6.2), (ZE - 0.1, 5.6), (-16.5, 5.3),
        (-16.5, 0.0)]
D0, D1, DY0, DY1 = 1.9, 11.3, 3.5, 4.15                  # the drive's hole: a = -z, y
body(m, prof, -X, X, CASE, faces={9: None}, caps=(None, False))
e = right(m, X)
e.sheet([(-z, y) for z, y in prof], [(D0, DY0, D1, DY1)], CASE)
e.well(D0, DY0, D1, DY1, 10.2, HOLE)
e.poly([(4.9, DY1), (8.3, DY1), (8.0, 5.2), (5.2, 5.2)], VENT, 0.02)   # the notch over the slot
e.rect(D0 - 0.15, DY0 - 0.12, D1 + 0.15, DY0, SHADE)
e.rect(D0 - 0.15, DY1, 4.9, DY1 + 0.1, SHADE)
e.rect(8.3, DY1, D1 + 0.15, DY1 + 0.1, SHADE)
with m.part('eject'):
    e.block(11.9, 3.0, 13.5, 3.6, 0.3, PLATE)
e.poly([(-16.4, 1.75), (2.2, 1.75), (4.4, 2.6), (16.5, 2.6), (16.5, 2.7), (4.35, 2.7), (2.15, 1.85), (-16.4, 1.85)], SHADE, 0.02)
front(m, 16.5).rect(-X, 1.35, X, 1.47, SHADE)

# the rear cover: the vents (open on the left, grooves on the right), the fins
c = slope(m, 5.9, ZT, 6.2, ZE)
for i in range(7):
    b = 0.35 + i * 0.86
    c.rect(-22.5, b, 6.4, b + 0.4, VENT)
    c.rect(6.4, b, 22.5, b + 0.25, SHADE)
g = slope(m, 5.6, ZE - 0.1, 5.3, -16.5)
for i in range(27):
    a = -22.6 + i * 1.7385
    g.rect(a - 0.2, 0.0, a + 0.2, g.len, SHADE)
r = slope(m, 4.6, ZC, 5.9, ZT)
r.rect(-X, 0.0, X, 0.14, SHADE)                          # the crease

# the keyboard
k = slope(m, 2.3, 16.1, 4.6, ZC)
B = lambda z: (16.1 - z) * k.len / (16.1 - ZC)           # noqa: E731
F = B(1.7)
R = [B(z) for z in (4.7, 6.65, 8.6, 10.5, 12.4)]
K0, U = -22.9, 1.9
k.rect(K0 - 0.1, R[3] - 1.0, 7.8, R[0] + 1.0, GAP)
k.rect(-21.8, R[4] - 1.0, 6.1, R[3] - 1.0, GAP)
k.rect(K0 - 0.1, F - 0.95, 5.7, F + 0.95, GAP)
k.rect(8.5, R[0] - 0.97, 14.5, R[0] + 0.97, GAP)
k.rect(8.5, R[3] - 0.97, 14.5, R[3] + 0.97, GAP)
k.rect(10.5, R[3] + 0.97, 12.6, R[2] + 0.97, GAP)
k.rect(15.1, R[4] - 1.0, 23.1, R[0] + 1.0, GAP)
kw = dict(h=0.7, inset=0.2, space=0.22)
k.keys(K0, F - 0.8, F + 0.8, [1.9], GREY, GAP, **kw)
k.keys(-20.0, F - 0.8, F + 0.8, [2.4] * 5, GREY, GAP, **kw)
k.keys(-6.5, F - 0.8, F + 0.8, [2.4] * 5, GREY, GAP, **kw)
for b, ws, g0, g1 in zip(R, ([1.6] + [1] * 13 + [1.5], [2.0] + [1] * 12 + [2.1], [2.2] + [1] * 11 + [2.9], [1.8] + [1] * 11 + [3.3]),
                         (1.6, 2.0, 2.2, 1.8), (1.5, 0, 0, 3.3)):
    k.keys(K0, b - 0.87, b + 0.87, [w * U for w in ws], KEY, GAP, **kw)
    k.rect(K0 + 0.2, b - 0.67, K0 + g0 * U - 0.12, b + 0.67, GREY, 0.73)
    if g1:
        k.rect(K0 + (16.1 - g1) * U + 0.12, b - 0.67, K0 + 16.1 * U - 0.2, b + 0.67, GREY, 0.73)
k.keys(-21.7, R[4] - 0.87, R[4] + 0.87, [2.0, 1.95], GREY, GAP, **kw)
k.keys(-17.7, R[4] - 0.87, R[4] + 0.87, [18.9], KEY, GAP, **kw)
k.keys(1.25, R[4] - 0.87, R[4] + 0.87, [2.0, 2.7], GREY, GAP, **kw)
k.keys(8.6, R[0] - 0.87, R[0] + 0.87, [2.9, 2.9], GREY, GAP, **kw)
k.keys(8.6, R[3] - 0.87, R[3] + 0.87, [1.93] * 3, KEY, GAP, **kw)
k.keys(10.6, R[2] - 0.87, R[2] + 0.87, [1.9], KEY, GAP, **kw)
for i, b in enumerate(R):
    k.keys(15.2, b - 0.87, b + 0.87, [1.95] * 4, KEY, GAP, **kw)
k.rect(21.1, R[4] - 0.67, 22.85, R[0] + 0.67, GREY, 0.74)
k.rect(15.3, R[0] - 0.67, 21.05, R[0] + 0.67, GREY, 0.735)
# nameplate, power light, drive light
k.rect(15.4, B(-1.0), 22.2, B(-2.5), PLATE)
k.rect(20.7, B(1.25), 22.4, B(0.85), RED, 0.03)
k.rect(20.7, B(2.35), 22.4, B(1.95), DIM, 0.03)
with m.part('light'):                                    # the drive light, lit once the disk is in
    k.rect(20.7, B(2.35), 22.4, B(1.95), GREEN, -0.1)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    y, z = (DY0 + DY1) / 2, -(D0 + D1) / 2
    up = [round(v * 0.15, 4) for v in k.n]
    print(save_system('amiga600', [50, 34], [((X + 13.5, y, z), (-90, 90, 0)), ((X - 0.35, y, z), (-90, 90, 0))],
                      parts={'eject': {'slide': [0.45, 0, 0]}, 'light': {'slide': up}},
                      steps=[{'time': 0.9, 'media': [0, 1]}, {'time': 0.2, 'open': ['eject', 'light']}]))
