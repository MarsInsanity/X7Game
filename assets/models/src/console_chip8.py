# SPDX-License-Identifier: GPL-3.0-or-later
"""RCA COSMAC VIP (1977) with a cassette recorder beside it, low-poly.

CHIP-8 is a language, not a machine: Joseph Weisbecker wrote it for this
computer, so its games run on it here. The VIP is 28 x 21.6 cm (8.5 x 11
inches, a sheet of paper), from Commons "RCA Cosmac VIP.jpg". What makes it
a VIP:
  * the flat blue-green case, no bigger or thicker than a paper pad
  * the hex keypad at the front right: sixteen cream keys, 0 to F, in a well
  * the slot beside it with the power light and the RUN switch
  * the column of eight cooling slots at the left, the two expansion
    connectors in the back edge
Programs were kept on cassettes (the recorder is the one of
console_zx81.py, in black).

The recorder's lid swings up, the cassette goes in flat, label up; the lid
closes, and the RUN switch goes over.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, body, rect, save_system, slope  # noqa: E402
from console_zx81 import recorder  # noqa: E402

CASE = (41, 85, 99)           # blue-green
SHADE = (24, 53, 66)          # wells, seams
SLOT = (12, 20, 24)
KEY = (239, 231, 198)         # cream keys
INK = (107, 101, 82)          # what is printed on them
SILVER = (189, 190, 198)
RED = (239, 44, 41)
BLACK = (57, 56, 61)          # the recorder
SLAT = (148, 150, 156)
LID = (74, 73, 82)

m = Model('chip8', 'console')
X0, X1, ZF, ZB, H = -21.5, 6.5, 10.8, -10.8, 2.9
prof = [(ZF, 0.2), (ZF, 1.6), (ZF - 0.7, H - 0.2), (ZB + 0.4, H), (ZB, H - 0.4), (ZB, 0.2)]
body(m, prof, X0, X1, CASE, faces={2: None, 5: None})
KX, KB, KW = -3.0, -7.7, 7.9                             # the keypad: left, front (b), size
P = slope(m, H - 0.2, ZF - 0.7, H, ZB + 0.4)             # the top, falling a little to the front
B = lambda z: ZF - 0.7 - z                               # noqa: E731
k0, k1 = B(7.6), B(-0.3)
P.sheet(rect(X0, 0, X1, P.len), [(KX - 0.35, k0 - 0.35, KX + KW + 0.35, k1 + 0.35)], CASE)
P.well(KX - 0.35, k0 - 0.35, KX + KW + 0.35, k1 + 0.35, 0.55, SHADE)
u = KW / 4
for i in range(4):
    for j in range(4):
        a, b = KX + i * u + 0.08, k0 + j * u + 0.08
        P.raise_(rect(a, b, a + u - 0.16, b + u - 0.16), 0.45, KEY, base=-0.55, inset=0.12, skip=(2,))
        P.rect(a + 0.62, b + 0.55, a + 1.2, b + 1.25, INK, -0.08)
# light and switch in their slot
P.rect(-5.3, k0 + 0.6, -4.2, k1 - 0.2, SLOT)
P.disc(-4.75, k1 - 1.0, 0.3, RED, 0.04, seg=6)
P.disc(-4.75, k1 - 2.6, 0.2, SILVER, 0.04, seg=6)
with m.part('switch'):
    P.block(-4.95, k0 + 1.2, -4.55, k0 + 2.2, 0.55, SILVER, base=0.03, inset=0.08)
for i in range(5):                                       # the marks beside it
    P.rect(-7.6, k0 + 1.2 + i * 1.35, -5.8, k0 + 1.42 + i * 1.35, SILVER)
for i in range(8):                                       # cooling slots
    P.rect(X0 + 3.6, 5.2 + i * 1.72, X0 + 6.8, 5.6 + i * 1.72, SLOT)
P.rect(X0 + 1.2, 17.0, X0 + 1.9, 17.7, SLOT)
P.rect(-6.5, 16.2, 3.8, 18.2, SHADE)                     # where the maker's name is moulded in
P.rect(-6.4, 16.3, 3.7, 18.1, CASE, 0.03)
b = back(m, ZB)
for x in (2.0, -10.5):
    b.rect(-x - 7.0, 0.9, -x, 1.9, INK)
    b.rect(-x - 6.8, 1.25, -x - 0.2, 1.55, SLOT, 0.03)

path, parts, steps = recorder(m, 9.2, BLACK, SLAT, LID)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    parts['switch'] = {'slide': [0, 0.0, -1.0]}
    print(save_system('chip8', [-16, 44], path, parts=parts, steps=steps + [{'time': 0.2, 'open': ['switch']}]))
