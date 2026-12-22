# SPDX-License-Identifier: GPL-3.0-or-later
"""LowRes NX, low-poly, 17.4 x 12.6 x 2.6 cm, standing upright, screen to +Z.

A made-up console, but not made up here: its manual asks you to imagine it
"as a handheld game console with a d-pad, two action buttons and a little
rubber keyboard below a slidable touchscreen", so that is what this is.
  * the dark handheld with the pad at the left, two orange buttons at the
    right
  * the touchscreen on rails in the middle, slid up: a BASIC program on it,
    under the turquoise bar of its editor
  * the turquoise rubber keyboard under it
The colours are those of its own pages.

The cartridge goes into the top edge at the right, label to the front, and
stays in view. Then the screen slides down over the keyboard, ready to play.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, front, level, rect, save_system  # noqa: E402

BODY = (74, 77, 82)
EDGE = (107, 109, 115)        # bevels, rails
DARK = (33, 32, 36)
BLACK = (16, 16, 20)          # the lit screen's ground
TEAL = (0, 170, 173)
TEAL2 = (0, 121, 132)         # between the keys
ORANGE = (255, 113, 0)
WHITE = (239, 239, 239)
GREY = (165, 170, 173)

m = Model('lowresnx', 'console')
W, H, ZF, ZB = 8.7, 8.4, 0.75, -0.85
SX, SC, SW, SD = 5.79, -0.05, 1.88, 0.36                 # the slot: middle x, middle z, half width, half depth
o = Model.rounded_rect(-W, 0.0, W, H, 1.0, segments=3)
top = [i for i in range(len(o)) if abs(o[i][1] - H) < 1e-6 and abs(o[(i + 1) % len(o)][1] - H) < 1e-6]
f = front(m, 0.0)
f.raise_(o, ZF - 0.2 - ZB, BODY, base=ZB, top=False, skip=top)
f.raise_(o, 0.2, EDGE, base=ZF - 0.2, inset=0.2, top=BODY)
back(m, ZB).poly([(-x, y) for x, y in o][::-1], DARK)
tx = max(p[0] for p in o if abs(p[1] - H) < 1e-6)
t = level(m, H)
hole = (SX - SW, -SC - SD, SX + SW, -SC + SD)
t.sheet(rect(-tx, -(ZF - 0.2), tx, -ZB), [hole], BODY)
t.well(*hole, depth=1.5, color=DARK)

g = front(m, ZF)
# the keyboard, in the middle, under the screen's rails
g.rect(-4.5, 0.55, 4.5, 4.15, TEAL2)
for r, (n, a0) in enumerate(((9, -4.2), (10, -4.38), (10, -4.38))):
    u = 0.876
    for k in range(n):
        a = a0 + 0.06 + k * u + (0.26 if n == 9 else 0)
        g.rect(a, 1.45 + r * 0.88, a + u - 0.14, 2.17 + r * 0.88, TEAL, 0.06)
g.rect(-2.3, 0.68, 2.3, 1.3, TEAL, 0.06)
g.rect(-4.3, 0.68, -2.5, 1.3, WHITE, 0.06)
g.rect(2.5, 0.68, 4.3, 1.3, ORANGE, 0.06)
for s in (-1, 1):
    a, b = sorted((s * 4.6, s * 4.9))
    g.rect(a, 0.5, b, 8.0, EDGE)
# the pad and the buttons
c, y, a, l = -6.7, 4.7, 0.42, 1.25
g.disc(c, y, 1.6, DARK, seg=10)
g.raise_([(c - a, y - l), (c + a, y - l), (c + a, y - a), (c + l, y - a), (c + l, y + a), (c + a, y + a), (c + a, y + l), (c - a, y + l),
          (c - a, y + a), (c - l, y + a), (c - l, y - a), (c - a, y - a)], 0.3, WHITE, inset=0.06)
for x, yy in ((6.1, 3.7), (7.45, 5.1)):
    g.disc(x, yy, 0.82, DARK, seg=8)
    g.stud(x, yy, 0.66, 0.3, ORANGE, inset=0.1)
g.rect(-7.4, 1.5, -6.0, 1.75, GREY)
for i in range(3):
    g.rect(6.0, 1.2 + i * 0.35, 7.6, 1.35 + i * 0.35, DARK)

# the touchscreen, slid up
UP, SH2 = 3.95, 7.5
with m.part('screen'):
    x0, x1, y0, y1, z0, z1 = -4.75, 4.75, 0.4 + UP, 0.4 + UP + SH2 + 0.3, ZF + 0.1, ZF + 0.75
    p = [(x0 + 0.4, y0), (x1 - 0.4, y0), (x1, y0 + 0.4), (x1, y1 - 0.4), (x1 - 0.4, y1), (x0 + 0.4, y1), (x0, y1 - 0.4), (x0, y0 + 0.4)]
    f.raise_(p, z1 - z0, EDGE, base=z0, inset=0.1, top=DARK)
    back(m, z0).poly([(-a, b) for a, b in p][::-1], DARK)
    q = front(m, z1)
    sw = 8.5
    sh = sw * 128 / 160
    s0 = y0 + 0.52
    q.rect(-sw / 2, s0, sw / 2, s0 + sh, BLACK)
    q.rect(-sw / 2, s0 + sh - 0.85, sw / 2, s0 + sh, TEAL, 0.03)
    q.poly([(3.3, s0 + sh - 0.7), (3.8, s0 + sh - 0.425), (3.3, s0 + sh - 0.15)], WHITE, 0.04)
    q.rect(-3.95, s0 + sh - 0.6, -1.3, s0 + sh - 0.28, WHITE, 0.04)
    for i, (a, w, col) in enumerate(((0.0, 2.2, GREY), (0.0, 4.6, TEAL), (0.5, 3.4, TEAL), (0.5, 5.2, TEAL), (1.0, 2.6, ORANGE), (0.5, 2.0, TEAL),
                                     (0.0, 1.4, TEAL))):   # the program
        yy = s0 + sh - 1.55 - i * 0.74
        q.rect(-3.95 + a, yy, -3.95 + a + w, yy + 0.32, col, 0.03)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print(save_system('lowresnx', [20, 14], [((SX, H + 5.5, SC), (0, 0, 0)), ((SX, H - 0.95, SC), (0, 0, 0))],
                      parts={'screen': {'slide': [0, -UP, 0]}}, steps=[{'time': 0.9, 'media': [0, 1]}, {'time': 0.4, 'open': ['screen']}]))
