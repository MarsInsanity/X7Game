# SPDX-License-Identifier: GPL-3.0-or-later
"""TIC-80, low-poly, 20 x 17 x 16 cm. TIC-80 calls itself a "tiny computer",
but it is a program, so this computer is made up from what it is made of:
  * a small blue all-in-one, screen and keyboard in one piece, in the
    colours of its default palette
  * the wide 240 x 136 screen, with its command line on it: the coloured
    line it starts with, a few lines of text, the prompt and the cursor
  * a strip of palette colours under the screen, a white keyboard with one
    red key

The cartridge drops into the collar on top, label to the front, and stays
in view; then the power light comes on.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, body, front, level, rect, save_system, slope  # noqa: E402

SKY = (65, 166, 246)          # the case (palette colours throughout)
BLUE = (59, 93, 201)
NAVY = (41, 54, 111)
BLACK = (26, 28, 44)
DARK = (51, 60, 87)
MID = (86, 108, 134)
PALE = (148, 176, 194)
WHITE = (244, 244, 244)
RED = (177, 62, 83)
ORANGE = (239, 125, 87)
YELLOW = (255, 205, 117)
LIME = (167, 240, 112)
GREEN = (56, 183, 100)
CYAN = (115, 239, 247)

m = Model('tic80', 'console')
X = 10.0
prof = [(8.5, 0.0), (8.5, 1.5), (8.0, 2.0), (-0.6, 4.3), (-2.6, 15.0), (-3.4, 15.8), (-8.0, 15.8), (-8.6, 15.0), (-8.6, 0.0)]
body(m, prof, -X, X, SKY, faces={5: None, 8: None})
for s in (-1, 1):                                        # a darker panel in each end, with vents
    p = Plane(m, (s * X, 0, 0), (0, 0, -s), (0, 1, 0))
    a, b = sorted((s * 3.0, s * 7.8))
    p.rect(a, 1.2, b, 13.6, BLUE)
    for i in range(5):
        p.rect(a + 0.8, 8.0 + i * 1.0, b - 0.8, 8.45 + i * 1.0, NAVY, 0.03)
# the top with the cartridge collar
t = level(m, 15.8)
SW, SD, SZ = 3.85, 0.62, -5.6                            # the slot: half width, half depth, z
hole = (-SW, -SZ - SD, SW, -SZ + SD)
t.sheet(rect(-X, 3.4, X, 8.0), [hole], SKY)
t.well(*hole, depth=2.4, color=BLACK)
o, i_ = rect(-5.0, -SZ - 1.5, 5.0, -SZ + 1.5), hole
t.walls(o, 0, 0.7, BLUE)
t.sheet(o, [i_], BLUE, 0.7)
t.walls(rect(*i_), 0, 0.7, BLACK, inward=True)
# the screen
V = Plane(m, (0, 4.3, -0.6), (1, 0, 0), (0, 10.7, -2.0))
V.rect(-9.2, 0.75, 9.2, 10.4, DARK)
SX, SY0 = 8.3, 0.95
SH = 2 * SX * 136 / 240
V.rect(-SX, SY0, SX, SY0 + SH, BLACK, 0.04)
y = SY0 + SH - 1.1
for i, c in enumerate((RED, ORANGE, YELLOW, LIME, GREEN, SKY, BLUE)):      # the line it starts with
    V.rect(-7.6 + i * 1.0, y, -6.7 + i * 1.0, y + 0.6, c, 0.06)
for k, (w, c) in enumerate(((5.6, PALE), (9.4, MID), (7.2, MID))):
    V.rect(-7.6, y - 1.5 - k * 1.2, -7.6 + w, y - 1.0 - k * 1.2, c, 0.06)
V.rect(-7.6, y - 5.9, -7.0, y - 5.3, WHITE, 0.06)
V.rect(-6.6, y - 6.0, -5.9, y - 5.2, RED, 0.06)
# palette strip, keyboard
P = slope(m, 2.0, 8.0, 4.3, -0.6)
for i, c in enumerate((BLACK, RED, ORANGE, YELLOW, LIME, GREEN, SKY, CYAN, WHITE, PALE, MID, NAVY)):
    P.rect(-8.7 + i * 1.45, 7.75, -7.25 + i * 1.45, 8.35, c)
P.rect(-8.9, 1.1, 8.9, 7.4, NAVY)
U = 1.42
for b, ws in ((6.55, [1] * 12), (5.05, [1.4] + [1] * 9 + [1.6]), (3.55, [1.8] + [1] * 8 + [2.2])):
    P.keys(-8.5, b - 0.65, b + 0.65, [w * U for w in ws], WHITE, NAVY, h=0.45, inset=0.12, space=0.18)
P.block(-5.4, 1.4, 5.0, 2.7, 0.45, WHITE, inset=0.12, skip=(2,))
P.block(-8.5, 1.4, -5.7, 2.7, 0.45, PALE, inset=0.12, skip=(2,))
P.block(5.3, 1.4, 8.5, 2.7, 0.45, RED, inset=0.12, skip=(2,))
f = front(m, 8.5)
f.rect(-9.2, 0.55, -7.4, 0.95, NAVY)
with m.part('light'):                                    # the power light, lit once a cartridge is in
    f.rect(-9.2, 0.55, -7.4, 0.95, LIME, -0.1)
back(m, -8.6).rect(-6.0, 3.0, 6.0, 9.0, BLUE)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print(save_system('tic80', [22, 20], [((0, 24.0, SZ), (0, 0, 0)), ((0, 14.35, SZ), (0, 0, 0))],
                      parts={'light': {'slide': [0, 0, 0.14]}}, steps=[{'time': 0.9, 'media': [0, 1]}, {'time': 0.2, 'open': ['light']}]))
