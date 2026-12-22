# SPDX-License-Identifier: GPL-3.0-or-later
"""Sinclair ZX81 (1981) with a cassette recorder beside it, low-poly.

The ZX81 is 16.7 x 17.5 x 4 cm, from Commons "Sinclair-ZX81.jpg". It has no
slot: its games were loaded from tape, on any small recorder, so one stands
beside it as in Commons "Sinclair ZX81 Setup.jpg" (a silver one; the shape
also from "Panasonic RQ-2102.jpg", sized by the cassette).
What makes it a ZX81:
  * the small flat black wedge, its back half raised in one bevelled block
  * the flat membrane keyboard: four staggered rows of ten pale keys
  * the orange-red name at the front left of the block (a plain bar here)
and the recorder: the speaker grille at the back, the lid with its window
in front of it, the row of piano keys along the front, the red one first.

The lid swings up at its back edge, the cassette goes in flat, label up,
the open edge to the front; the lid closes, and the label shows through its
window.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, body, loft, rect, save_system, slope  # noqa: E402

BLACK = (57, 56, 57)          # the ZX81
EDGE = (74, 73, 74)           # its bevels
PANEL = (33, 32, 33)          # the keyboard's panel, the recorder's keys
KEY = (222, 223, 214)
ORANGE = (231, 77, 33)
CASE = (165, 170, 178)        # the recorder, silver grey
GRILLE = (82, 85, 94)
SLAT = (123, 126, 135)        # the grille's slats, seams
LID = (132, 137, 148)
WELL = (24, 24, 28)
RED = (206, 34, 38)

m = Model('zx81', 'console')
# ---------------------------------------------------------------- the ZX81
X0, X1, ZF, ZB = -16.3, 0.4, 9.5, -8.0
body(m, [(ZF, 0.3), (ZF, 1.3), (ZF - 0.3, 1.55), (1.9, 2.2), (ZB, 2.2), (ZB, 0.3)], X0, X1, BLACK, faces={1: EDGE, 3: None, 5: None})
lo = [(X0, 2.2, 1.9), (X1, 2.2, 1.9), (X1, 2.2, ZB), (X0, 2.2, ZB)]
hi = [(X0 + 0.45, 3.5, 1.1), (X1 - 0.45, 3.5, 1.1), (X1 - 0.45, 3.95, ZB + 0.5), (X0 + 0.45, 3.95, ZB + 0.5)]
loft(m, lo, hi, EDGE)
m.polygon(hi, BLACK, normal=(0, 1, 0))
P = slope(m, 1.55, ZF - 0.3, 2.2, 1.9)
P.rect(X0 + 0.35, 0.25, X1 - 0.35, P.len - 0.15, PANEL)
for b, off in ((6.05, 0.1), (4.5, 0.5), (2.95, 0.75), (1.4, 0.0)):
    for i in range(10):
        a = X0 + 0.95 + off + i * 1.46
        P.rect(a, b - 0.45, a + 1.1, b + 0.45, KEY, 0.04)
T = slope(m, 3.5, 1.1, 3.95, ZB + 0.5)
T.rect(X0 + 1.2, 0.5, X0 + 3.7, 1.2, ORANGE)
back(m, ZB).rect(-X1 + 5.0, 0.7, -X1 + 11.5, 1.7, WELL)


def recorder(m, x, case=CASE, slat=SLAT, lid=LID):
    """a small cassette recorder, its left side at x (13.2 cm wide, 24 deep);
    returns what save_system() needs: path, parts, steps. Also used by
    console_chip8.py."""
    r1 = x + 13.2
    body(m, [(12.0, 0.3), (12.0, 3.6), (11.7, 3.9), (9.2, 4.4), (8.6, 4.8), (-11.6, 5.0), (-12.0, 4.6), (-12.0, 0.3)], x, r1, case,
         faces={4: None, 7: None})
    p = slope(m, 4.8, 8.6, 5.0, -11.6)
    l0, l1, b0, b1, d = x + 1.0, x + 12.2, 0.35, 7.9, 1.75
    p.sheet(rect(x, 0, r1, p.len), [(l0, b0, l1, b1)], case)
    p.well(l0, b0, l1, b1, d, WELL)
    w0, w1, v0, v1 = x + 2.2, x + 11.0, 2.4, 6.8         # the lid's window
    g, t = 0.06, 0.3
    with m.part('lid'):
        p.sheet(rect(l0 + g, b0 + g, l1 - g, b1 - g), [(w0, v0, w1, v1)], lid)
        p.walls(rect(l0 + g, b0 + g, l1 - g, b1 - g), -t, 0, slat)
        p.walls(rect(w0, v0, w1, v1), -t, 0, WELL, inward=True)
        Plane(m, p.at(0, 0, -t), (-1, 0, 0), p.v).sheet(rect(-l1 + g, b0 + g, -l0 - g, b1 - g), [(-w1, v0, -w0, v1)], slat)
    p.rect(x + 0.7, 9.4, r1 - 0.7, 19.7, GRILLE)
    for i in range(9):
        p.rect(x + 0.9, 9.75 + i * 1.09, r1 - 0.9, 10.2 + i * 1.09, slat, 0.03)
    p.rect(x + 1.2, 8.45, x + 2.6, 8.8, WELL)
    k = slope(m, 3.9, 11.7, 4.4, 9.2)
    for i in range(6):
        a = x + 0.75 + i * 1.97
        k.block(a, 0.25, a + 1.8, 2.05, 0.45, RED if i == 0 else PANEL, inset=0.12)
    tilt = -90 + math.degrees(math.atan2(0.2, 20.2))
    s = p.at((l0 + l1) / 2, b0 + 0.4, -d + 0.6 + 0.08)
    path = [((s[0], s[1] + 13.0, s[2] + 6.0), (tilt, 0, 0)), ((s[0], s[1] + 2.0, s[2] + 0.1), (tilt, 0, 0)), (s, (tilt, 0, 0))]
    parts = {'lid': {'hinge': {'pivot': [round(v, 3) for v in p.at(0, b1 - g, 0)], 'axis': [1, 0, 0], 'angle': -80}}}
    steps = [{'time': 0.3, 'open': ['lid']}, {'time': 0.7, 'media': [0, 2]}, {'time': 0.3, 'close': ['lid']}]
    return path, parts, steps


SETUP = recorder(m, 2.9)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print(save_system('zx81', [-20, 42], SETUP[0], parts=SETUP[1], steps=SETUP[2]))
