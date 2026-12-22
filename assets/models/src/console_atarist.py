# SPDX-License-Identifier: GPL-3.0-or-later
"""Atari 1040STF (1986), low-poly, 47 x 28 x 6.4 cm.

From Commons "Atari 1040STf.jpg" (front) and "Atari 1040 STE.jpg" (from
above: the same case), "Atari 1040ST-IMG 4861.JPG" (the back's profile) and
"...4862.JPG" (the drive); the keys, 1.9 cm apart, are the scale. What makes
it an ST:
  * the grey case: a thin wedge in front, a flat raised block behind it
    with diagonal ribs all over its top
  * the ten function keys as slanted bars in a band across the slope
  * off-white keys in three groups: letters, cursor keys, number pad
  * the floppy drive in the right end of the block

The disk goes into the drive label up, shutter first; the eject button
pops out and the drive light comes on.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import body, front, level, right, save_system, slope  # noqa: E402

CASE = (189, 186, 181)        # warm grey
SHADE = (148, 146, 140)       # seams
RIB = (168, 165, 160)         # the ribs
KEYF = (181, 178, 173)        # function keys
KEY = (231, 227, 214)         # keys
GAP = (74, 73, 70)            # between the keys
BEZEL = (206, 203, 198)       # the drive's front
HOLE = (20, 20, 22)
GREEN = (66, 200, 66)
BLUE = (57, 105, 173)         # the badge's corner

X = 23.5
m = Model('atarist', 'console')
ZB, ZS = -14.2, -2.5          # the back, the step up to the block
prof = [(14.0, 0.0), (14.25, 0.5), (14.2, 1.7), (13.8, 2.1), (1.9, 4.4), (ZS, 5.3), (ZS - 0.15, 6.15), (-13.8, 6.4),
        (ZB, 6.0), (ZB, 0.0)]
# the drive: its hole in the right end
D0, D1, DY0, DY1 = 2.9, 12.3, 3.55, 4.2                  # a = -z, y
body(m, prof, -X, X, CASE, faces={9: None}, caps=(None, False))
e = right(m, X)
e.sheet([(-z, y) for z, y in prof], [(D0, DY0, D1, DY1)], CASE)
e.well(D0, DY0, D1, DY1, 10.2, HOLE)
e.rect(D0 - 0.45, 2.1, D1 + 0.45, DY0, BEZEL)
e.rect(D0 - 0.45, DY1, D1 + 0.45, 4.9, BEZEL)
e.rect(D0 - 0.45, DY0, D0, DY1, BEZEL)
e.rect(D1, DY0, D1 + 0.45, DY1, BEZEL)
mid = (D0 + D1) / 2
e.rect(mid - 1.3, DY1, mid + 1.3, 4.65, HOLE, 0.04)      # the notch for the finger
e.rect(mid - 1.3, 3.0, mid + 1.3, DY0, HOLE, 0.04)
e.rect(3.3, 2.6, 4.1, 2.9, HOLE, 0.04)
with m.part('eject'):
    e.block(10.6, 2.45, 12.1, 3.05, 0.3, KEY, base=0.05)
with m.part('light'):                                    # the drive light, lit once the disk is in
    e.rect(3.3, 2.6, 4.1, 2.9, GREEN, -0.1)
e.rect(-13.9, 1.15, 14.2, 1.25, SHADE)                   # the seam
front(m, 14.25).rect(-X, 1.15, X, 1.25, SHADE)

# the ribs, slanting across the top of the block
t = slope(m, 6.15, ZS - 0.15, 6.4, -13.8)
n = 19
for i in range(n):
    a = -X + 0.7 + i * (2 * X - 6.2) / (n - 1)
    t.poly([(a, 0.45), (a + 0.8, 0.45), (a + 4.8, t.len - 0.3), (a + 4.0, t.len - 0.3)], RIB, 0.02)
# the band with the function keys and the badge
q = slope(m, 4.4, 1.9, 5.3, ZS)
q.poly([(-21.2, 0.72), (9.2, 0.72), (10.55, q.len - 0.62), (-19.85, q.len - 0.62)], GAP, 0.02)
for i in range(10):
    a = -21.0 + i * 3.02
    q.poly([(a, 0.85), (a + 2.85, 0.85), (a + 4.05, q.len - 0.75), (a + 1.2, q.len - 0.75)], KEYF, 0.05)
q.poly([(12.0, 1.1), (21.4, 1.1), (22.2, q.len - 1.0), (12.8, q.len - 1.0)], BEZEL, 0.02)
q.poly([(12.0, 1.1), (13.6, 1.1), (14.4, q.len - 1.0), (12.8, q.len - 1.0)], BLUE, 0.04)

# the keys
k = slope(m, 2.1, 13.8, 4.4, 1.9)
ROWS = (10.25, 8.33, 6.4, 4.45, 2.5)                     # b of the rows, back to front
U = 1.9
k.rect(-21.9, ROWS[3] - 1.0, 7.2, ROWS[0] + 1.0, GAP)
k.rect(-20.6, ROWS[4] - 1.0, 3.3, ROWS[3] - 1.0, GAP)
k.rect(8.2, ROWS[2] - 1.0, 14.0, ROWS[0] + 1.0, GAP)
k.rect(14.7, ROWS[4] - 1.0, 22.8, ROWS[0] + 1.0, GAP)
for b, ws in zip(ROWS, ([1] * 14 + [1.1], [1.6] + [1] * 12 + [1.5], [1.8] + [1] * 11 + [2.3], [1.2] + [1] * 11 + [1.7])):
    k.keys(-21.8, b - 0.87, b + 0.87, [w * U for w in ws], KEY, GAP, h=0.75, inset=0.2, space=0.22)
for a0, a1 in ((-20.5, -18.0), (-17.9, 0.4), (0.5, 3.2)):
    k.block(a0, ROWS[4] - 0.87, a1, ROWS[4] + 0.87, 0.75, KEY, inset=0.2, skip=(2,))
for b, ws in zip(ROWS, ([2.8, 2.8], [1.87] * 3, [1.87] * 3)):
    k.keys(8.3, b - 0.87, b + 0.87, ws, KEY, GAP, h=0.75, inset=0.2, space=0.22)
for b in ROWS:
    k.keys(14.8, b - 0.87, b + 0.87, [1.97] * 4, KEY, GAP, h=0.75, inset=0.2, space=0.22)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    y, z = (DY0 + DY1) / 2, -mid
    print(save_system('atarist', [52, 30], [((X + 13.5, y, z), (-90, 90, 0)), ((X - 0.35, y, z), (-90, 90, 0))],
                      parts={'eject': {'slide': [0.45, 0, 0]}, 'light': {'slide': [0.15, 0, 0]}},
                      steps=[{'time': 0.9, 'media': [0, 1]}, {'time': 0.2, 'open': ['eject', 'light']}]))
