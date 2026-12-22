# SPDX-License-Identifier: GPL-3.0-or-later
"""VaporSpec, low-poly, 30 x 21 x 7 cm. Its makers describe it as "a virtual
game platform with capabilities similar to 80s game consoles", so this is a
made-up console of the 1980s, dressed in the look its name points to:
  * a low purple wedge with a raised back, like the consoles of the time
  * the striped sunset over a turquoise grid across the sloping front
  * two pink levers either side of the cartridge slot, two controller ports
    in the front edge

The cartridge drops into the slot at the back, label to the front; then the
power lever goes over.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, body, front, level, rect, save_system, slope  # noqa: E402
import math  # noqa: E402

PURPLE = (82, 40, 123)
DEEP = (49, 24, 82)
NIGHT = (24, 12, 49)          # the sunset's sky
PINK = (255, 81, 173)
ROSE = (255, 113, 132)        # the sun, from its top down
SUN = (255, 158, 90)
GOLD = (255, 206, 82)
CYAN = (57, 231, 239)
BLACK = (16, 12, 24)
PORT = (107, 101, 123)
WHITE = (247, 239, 247)

m = Model('vaporspec', 'console')
X = 15.0
prof = [(10.5, 0.6), (10.5, 2.1), (9.9, 2.6), (-0.8, 5.0), (-1.6, 6.6), (-9.8, 6.9), (-10.5, 6.3), (-10.5, 0.6)]
body(m, prof, -X, X, PURPLE, faces={2: None, 4: None, 7: None})
m.box(-X + 0.8, 0, -9.6, X - 0.8, 0.6, 9.7, BLACK, faces={'bottom': None, 'top': None})
for s in (-1, 1):                                        # a pink line along each end, vents
    p = Plane(m, (s * X, 0, 0), (0, 0, -s), (0, 1, 0))
    a, b = sorted((s * -10.5, s * 10.5))
    p.rect(a, 1.5, b, 1.8, PINK)
    for i in range(6):
        a = s * (3.2 + i * 1.1)
        p.rect(min(a, a + s * 0.5), 2.8, max(a, a + s * 0.5), 5.6, DEEP)
# ---------------------------------------------------------------- the sunset on the slope
P = slope(m, 2.6, 9.9, 5.0, -0.8)
P.rect(-X, 0, X, P.len, PURPLE, 0)
x0, x1, b0, b1 = -13.6, 13.6, 0.7, 10.2
hz = 5.0                                                 # the horizon
P.rect(x0, b0, x1, b1, NIGHT)
r, n = 4.4, 10
arc = [(r * math.cos(math.pi * i / n), hz + r * math.sin(math.pi * i / n)) for i in range(n + 1)]


def band(y0, y1, c):
    """the slice of the sun between two heights"""
    w = lambda y: math.sqrt(max(0.0, r * r - (y - hz) ** 2))         # noqa: E731
    P.poly([(-w(y0), y0), (w(y0), y0), (w(y1), y1), (-w(y1), y1)], c, 0.03)


for y0, y1, c in ((hz + 0.15, hz + 0.6, PINK), (hz + 0.95, hz + 1.5, ROSE), (hz + 1.8, hz + 2.45, SUN), (hz + 2.65, hz + 3.4, SUN),
                  (hz + 3.4, hz + 4.0, GOLD), (hz + 4.0, hz + 4.35, GOLD)):
    band(y0, y1, c)
P.rect(x0, hz - 0.08, x1, hz + 0.1, CYAN, 0.04)
for y in (hz - 0.75, hz - 1.7, hz - 2.95):               # the grid
    P.rect(x0, y - 0.05, x1, y + 0.07, CYAN, 0.04)
for i in range(-4, 5):
    a, b = i * 1.35, i * 3.35
    P.poly([(b - 0.07, b0), (b + 0.07, b0), (a + 0.05, hz), (a - 0.05, hz)], CYAN, 0.04)
for x, y in ((-10.5, 8.8), (-7.4, 9.4), (8.2, 9.2), (11.4, 8.0), (-12.2, 7.0)):
    P.rect(x - 0.12, y - 0.12, x + 0.12, y + 0.12, WHITE, 0.04)
# ---------------------------------------------------------------- the raised back with the slot
T = slope(m, 6.6, -1.6, 6.9, -9.8)
SW, SD = 5.0, 1.0
hole = (-SW, 3.9 - SD, SW, 3.9 + SD)
T.sheet(rect(-X, 0, X, T.len), [hole], PURPLE)
T.well(*hole, depth=2.8, color=BLACK)
T.sheet(rect(-SW - 0.7, 3.9 - SD - 0.7, SW + 0.7, 3.9 + SD + 0.7), [hole], DEEP, 0.02)
for x in (-9.6, 9.6):
    T.rect(x - 1.6, 1.7, x + 1.6, 6.1, DEEP)
    T.rect(x - 0.5, 2.2, x + 0.5, 5.6, BLACK, 0.03)
with m.part('power'):
    T.block(-10.6, 2.4, -8.6, 3.7, 0.9, PINK, base=0.04, inset=0.2)
T.block(8.6, 2.4, 10.6, 3.7, 0.9, PINK, base=0.04, inset=0.2)
for s in (-1, 1):
    for i in range(3):
        a, b = sorted((s * 12.4, s * 14.4))
        T.rect(a, 5.0 + i * 0.8, b, 5.4 + i * 0.8, DEEP)
f = front(m, 10.5)
for x in (-9.5, 9.5):                                    # the ports
    f.poly([(x - 1.9, 0.85), (x + 1.9, 0.85), (x + 1.6, 1.95), (x - 1.6, 1.95)], BLACK, 0.02)
    f.rect(x - 1.2, 1.15, x + 1.2, 1.65, PORT, 0.03)
f.rect(-3.2, 1.25, 3.2, 1.5, CYAN)
back(m, -10.5).rect(-8.0, 1.6, 8.0, 3.2, BLACK)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    c = T.at(0, 3.9, 0)
    print(save_system('vaporspec', [22, 26], [((0, c[1] + 9.0, c[2]), (0, 0, 0)), ((0, c[1] - 1.45, c[2]), (0, 0, 0))],
                      parts={'power': {'slide': [round(v * 1.9, 3) for v in T.v]}},
                      steps=[{'time': 0.9, 'media': [0, 1]}, {'time': 0.25, 'open': ['power']}]))
