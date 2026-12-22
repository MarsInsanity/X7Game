# SPDX-License-Identifier: GPL-3.0-or-later
"""Nintendo Game & Watch, Wide Screen series (Fire, 1981), low-poly, 11.2 x
6.7 x 1.3 cm, standing on its wire stand.

From Commons "Nintendo-game-and-watch-wide-screen.jpg", "Game & Watch Fire
Wide Screen.jpg" and "Popeye - Game&Watch - Nintendo.jpg". What makes it a
Game & Watch:
  * the flat blue case with a brushed metal face
  * the wide screen in a raised metal frame, a dark blue rim inside it
  * one big red button in a blue ring at each side
  * three small grey buttons at the top right, the white badge at the top
    left (plain here)
  * the wire stand folded out behind it

It has no slot: the LCD panel with the game's picture goes into the window
from the front (see media_gw.py), and the screen comes to life.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, rect, save_system  # noqa: E402

BLUE = (33, 73, 173)
EDGE = (24, 53, 132)          # its back and shaded edge
FACE = (206, 203, 198)        # brushed metal
FRAME = (222, 219, 214)       # the raised frame
LINE = (57, 56, 61)           # printed lines, small buttons' rings
RIM = (16, 36, 90)            # the dark blue rim
WELL = (74, 81, 74)           # behind the LCD
RED = (222, 36, 41)
PILL = (156, 154, 156)
WHITE = (247, 247, 247)

m = Model('gw', 'console')
LEAN = 20
A = math.radians(LEAN)
TH, W2, H = 1.3, 5.6, 6.7
G = Plane(m, (0, 0.0, 1.5), (1, 0, 0), (0, math.cos(A), -math.sin(A)))
G.o = G.at(0, 0, 0)
low = G.at(0, 0, -TH)[1]                                  # the back's lower edge is the lowest point
G.o = (0, -low, 1.5)
o = Model.rounded_rect(-W2, 0.0, W2, H, 0.35, segments=2)
X0, X1, Y0, Y1 = -2.75, 2.95, 1.4, 5.4                   # the window
G.raise_(o, TH - 0.15, EDGE, base=-TH, top=False)
in_ = [(a - math.copysign(0.15, a), b + (0.15 if b < H / 2 else -0.15)) for a, b in o]
for i in range(len(o)):                                  # the edge round the front
    j = (i + 1) % len(o)
    m.polygon([G.at(*o[i], -0.15), G.at(*o[j], -0.15), G.at(*in_[j]), G.at(*in_[i])], BLUE,
              normal=tuple(G.n[k] + G.u[k] * (o[j][1] - o[i][1]) + G.v[k] * (o[i][0] - o[j][0]) for k in range(3)))
G.sheet(in_, [(X0, Y0, X1, Y1)], BLUE)
Plane(m, G.at(0, 0, -TH), (-1, 0, 0), G.v).poly([(-a, b) for a, b in o][::-1], EDGE)
G.sheet(rect(-5.3, 0.3, 5.3, 6.4), [(X0, Y0, X1, Y1)], FACE, 0.02)
# the raised frame, its printed line, the blue rim and the window
FR = (-3.25, 0.95, 3.45, 5.95)
G.walls(rect(*FR), 0.02, 0.2, FACE)
G.sheet(rect(*FR), [(X0, Y0, X1, Y1)], FRAME, 0.2)
G.sheet(rect(FR[0] + 0.14, FR[1] + 0.14, FR[2] - 0.14, FR[3] - 0.14), [(FR[0] + 0.2, FR[1] + 0.2, FR[2] - 0.2, FR[3] - 0.2)], LINE, 0.215)
G.sheet(rect(X0 - 0.16, Y0 - 0.16, X1 + 0.16, Y1 + 0.16), [(X0, Y0, X1, Y1)], RIM, 0.23)
G.walls(rect(X0, Y0, X1, Y1), -0.3, 0.23, RIM, inward=True)
G.rect(X0, Y0, X1, Y1, WELL, -0.3)
for y0, y1 in ((Y0 + 0.15, Y0 + 0.45), (Y1 - 0.45, Y1 - 0.15)):          # the contacts the panel sits on
    G.rect(X0 + 0.3, y0, X1 - 0.3, y1, PILL, -0.29)
# buttons, badge
for a, b in ((-4.3, 1.9), (4.4, 2.1)):
    G.disc(a, b, 0.62, BLUE, 0.03, seg=10)
    G.stud(a, b, 0.46, 0.28, RED, seg=10, inset=0.08)
for b in (5.85, 5.15, 4.45):
    G.rect(3.72, b - 0.24, 4.48, b + 0.24, BLUE, 0.03)
    G.block(3.8, b - 0.16, 4.4, b + 0.16, 0.14, PILL, inset=0.03)
for b in (5.5, 4.8):
    G.disc(4.92, b, 0.13, LINE, 0.03, seg=6)
G.rect(-5.05, 4.6, -3.65, 5.85, LINE, 0.03)
G.rect(-4.98, 4.67, -3.72, 5.78, WHITE, 0.04)
# the wire stand
hinge = G.at(0, 4.2, -TH)
foot = (0, 0.0, hinge[2] - 2.6)
d = (0, foot[1] - hinge[1], foot[2] - hinge[2])


def strip(p, q, w):
    """a flat bar from p to q, seen from both sides"""
    n = Plane(m, p, w, (q[0] - p[0], q[1] - p[1], q[2] - p[2])).n
    s = [(p[k] - w[k] * 0.07 for k in range(3)), (p[k] + w[k] * 0.07 for k in range(3)),
         (q[k] + w[k] * 0.07 for k in range(3)), (q[k] - w[k] * 0.07 for k in range(3))]
    s = [tuple(v) for v in s]
    m.polygon(s, PILL, normal=n)
    m.polygon(s, PILL, normal=tuple(-c for c in n))


for x in (-2.2, 2.2):
    strip((x, hinge[1], hinge[2]), (x, foot[1], foot[2]), (1, 0, 0))
strip((-2.2, foot[1] + 0.07, foot[2]), (2.2, foot[1] + 0.07, foot[2]), (0, 1, 0))

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    c = ((X0 + X1) / 2, Y0 + 0.05)
    print(save_system('gw', [24, 16], [(G.at(c[0], c[1] + 5.5, 6.5), (-LEAN, 0, 0)), (G.at(c[0], c[1], 2.0), (-LEAN, 0, 0)),
                                       (G.at(c[0], c[1], -0.1), (-LEAN, 0, 0))],
                      steps=[{'time': 0.7, 'media': [0, 1]}, {'time': 0.35, 'media': [1, 2]}]))
