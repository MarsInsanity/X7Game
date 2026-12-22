# SPDX-License-Identifier: GPL-3.0-or-later
"""NEC PC-FX (1994), low-poly, 13.2 x 24.7 x 24.4 cm: the console that
stands up like a tower PC.

Measured on Commons "NEC-PC-FX-Side-L.jpg" (straight side), "...-Front.jpg"
(straight front), "...-FR.jpg" and "...-FL-Open.jpg" (the lid open). What
makes it a PC-FX:
  * the narrow off-white tower; the front two thick pillars with a recessed
    strip between them: the emblem, the lamps, the flap over the card slots,
    the two controller ports one above the other
  * the disc lid on TOP, over most of it, with a groove down the middle;
    louvres behind it
  * the raised panel in each side with its square of vents, the four grooves
    behind it

The lid swings up at its back edge, the disc drops into the well, label up,
and the lid closes.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, front, left, level, ngon, rect, right, save_system  # noqa: E402

CASE = (222, 223, 222)        # off-white
SHADE = (173, 174, 176)       # seams, recesses
VENT = (107, 109, 115)        # slots
DARK = (41, 40, 45)
METAL = (189, 190, 189)       # the ports' plate
PORT = (66, 65, 74)
PURPLE = (74, 52, 156)        # the emblem's colours (its own drawing left out)
ORANGE = (239, 142, 41)
WHITE = (247, 247, 247)
SPINDLE = (57, 56, 66)

m = Model('pcfx', 'console')
X, ZF, ZB, H = 6.6, 12.2, -12.2, 24.7
YD = 21.3                                                # the deck under the lid
LF, LB = 9.2, -3.8                                       # the lid, front and back
CW, CD = 2.55, 0.6                                       # the front's strip: half width, depth
CX, CZ, R = 0.0, 2.7, 6.0                                # the disc

f = front(m, ZF)
for s in (-1, 1):
    a, b = sorted((s * CW, s * X))
    f.rect(a, 0.3, b, H - 0.3, CASE, 0)
f.rect(-CW, 22.4, CW, H - 0.3, CASE, 0)
f.rect(-CW, 0.3, CW, 0.9, CASE, 0)
g = front(m, ZF - CD)                                    # the strip
g.rect(-CW, 0.9, CW, 22.4, CASE, 0)
f.walls(rect(-CW, 0.9, CW, 22.4), -CD, 0, SHADE, inward=True)
m.polygon([(-X, H - 0.3, ZF), (X, H - 0.3, ZF), (X, H, ZF - 0.5), (-X, H, ZF - 0.5)], CASE, normal=(0, 1, 1))
for s, side in ((-1, left), (1, right)):
    p = side(m, s * X)
    q = lambda z: -s * z                                 # noqa: E731
    a = [(q(ZF), 0.3), (q(ZF), H - 0.3), (q(ZF - 0.5), H), (q(LF), H), (q(LF), YD), (q(LB), YD), (q(LB), H - 0.3), (q(ZB + 0.6), H - 0.3),
         (q(ZB), H - 1.6), (q(ZB), 0.3)]
    p.poly(a, CASE)
    x0, x1 = sorted((q(-7.6), q(8.2)))                   # the raised panel and its square of vents
    p.block(x0, 1.2, x1, 16.0, 0.35, CASE, inset=0.35)
    c = (x0 + x1) / 2
    for i in range(6):
        for y in (2.6, 12.8):
            p.rect(c - 3.4 + i * 1.25, y, c - 3.0 + i * 1.25, y + 1.9, VENT, 0.37)
        for x in (c - 6.6, c + 4.7):
            p.rect(x, 5.2 + i * 1.15, x + 1.9, 5.6 + i * 1.15, VENT, 0.37)
    p.rect(x0 - 0.6, 18.9, x1 + 0.6, 19.05, SHADE)
    for i in range(4):
        x = q(-9.0 - i * 0.75)
        p.rect(x - 0.16, 1.2, x + 0.16, 16.4, SHADE)
    p.rect(min(q(ZF), q(ZB)), 19.05, max(q(ZF), q(ZB)), 19.2, SHADE)
back(m, ZB).rect(-X, 0.3, X, H - 1.6, CASE, 0)
m.polygon([(-X, H - 1.6, ZB), (X, H - 1.6, ZB), (X, H - 0.3, ZB + 0.6), (-X, H - 0.3, ZB + 0.6)], CASE, normal=(0, 1, -1))
back(m, ZB).rect(-4.6, 2.0, 4.6, 8.0, SHADE)

# ---------------------------------------------------------------- the top
level(m, H).rect(-X, -(ZF - 0.5), X, -LF, CASE, 0)
t = level(m, H - 0.3)
t.rect(-X, -LB, X, -(ZB + 0.6), CASE, 0)
for i in range(12):                                      # the louvres
    x = -5.6 + i * 0.86 + (0.86 if i > 5 else 0)
    t.rect(x, 5.4, x + 0.4, 10.4, VENT)
t.rect(-0.3, -LB, 0.3, -(ZB + 0.6), SHADE)
level(m, H).rect(-0.3, -(ZF - 0.5), 0.3, -LF, DARK)
back(m, LF).rect(-X, YD, X, H, SHADE, 0)
front(m, LB).rect(-X, YD, X, H - 0.3, SHADE, 0)
d = level(m, YD)
hole = ngon(CX, -CZ, R + 0.2, 18)
d.sheet(rect(-X, -LF, X, -LB), [hole], CASE)
d.walls(hole, -0.55, 0, SHADE, inward=True)
d.poly(hole, SHADE, -0.55)
d.stud(CX, -CZ, 1.55, 0.2, DARK, seg=10, base=-0.55)
d.stud(CX, -CZ, 0.68, 0.42, SPINDLE, seg=8, base=-0.35, inset=0.1)

# ---------------------------------------------------------------- the lid
g0 = 0.05
zf = lambda y: LF - g0 - 0.42 * min(1.0, max(0.0, (H - 0.4 - y) / 2.95))    # its front edge, cut back so that it can swing
with m.part('lid'):
    a0, a1, b0, b1 = -X, X, -(LF - g0), -(LB + g0)
    top = level(m, H)
    top.rect(a0 + 0.35, b0, a1 - 0.35, b1, CASE, 0)
    top.rect(-0.3, b0, 0.3, b1, SHADE)
    for s in (-1, 1):                                    # its sides, bevelled along the top; their insides
        for x0, y0, x1, y1, c, n in ((X, YD + g0, X, H - 0.35, CASE, (1, 0)), (X, H - 0.35, X - 0.35, H, CASE, (1, 1)),
                                     (X - 0.28, YD + g0, X - 0.28, H - 0.4, SHADE, (-1, 0))):
            m.polygon([(s * x0, y0, zf(y0)), (s * x0, y0, LB + g0), (s * x1, y1, LB + g0), (s * x1, y1, zf(y1))], c, normal=(s * n[0], n[1], 0))
        m.polygon([(s * X, YD + g0, zf(YD + g0)), (s * X, H - 0.4, zf(H - 0.4)), (s * (X - 0.28), H - 0.4, zf(H - 0.4)),
                   (s * (X - 0.28), YD + g0, zf(YD + g0))], CASE, normal=(0, 0, 1))
    front(m, LF - g0).rect(-X + 0.28, H - 0.4, X - 0.28, H, CASE, 0)
    u = Plane(m, (0, H - 0.4, 0), (1, 0, 0), (0, 0, 1))  # underneath: the rings moulded into it
    u.rect(-X + 0.28, LB + g0, X - 0.28, LF - g0, SHADE, 0)
    u.disc(CX, CZ, 5.4, CASE, 0.02, seg=12)
    u.disc(CX, CZ, 4.4, SHADE, 0.03, seg=12)
    u.disc(CX, CZ, 2.2, CASE, 0.04, seg=10)

# ---------------------------------------------------------------- the strip down the front
g.rect(-1.15, 18.6, 1.15, 20.9, SHADE)
g.rect(-1.0, 18.75, 1.0, 20.75, WHITE, 0.03)
g.poly([(-0.65, 19.3), (0.0, 18.95), (0.65, 19.3), (0.65, 19.75), (0.0, 19.4), (-0.65, 19.75)], PURPLE, 0.04)
g.poly([(-0.65, 20.05), (0.1, 19.7), (0.65, 20.05), (0.1, 20.5)], ORANGE, 0.045)
for x in (-0.8, 0.0, 0.8):
    g.rect(x - 0.1, 17.1, x + 0.1, 17.35, VENT)
g.rect(-CW, 16.3, CW, 16.45, SHADE)                      # the flap over the card slots
g.rect(-CW, 10.0, CW, 10.15, SHADE)
g.rect(-0.9, 15.5, 0.9, 15.65, SHADE)
g.rect(-1.0, 2.6, 1.0, 9.0, METAL)                       # the two ports
for y in (4.4, 7.2):
    g.poly([(-0.72, y - 0.6), (-0.4, y - 1.0), (0.72, y - 1.0), (0.72, y + 1.0), (-0.4, y + 1.0), (-0.72, y + 0.6)], DARK, 0.03)
    g.disc(0.05, y, 0.5, PORT, 0.04, seg=6)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print(save_system('pcfx', [28, 34], [((CX, YD + 17.5, CZ + 6.0), (-90, 0, 0)), ((CX, YD - 0.06, CZ + 6.0), (-90, 0, 0))],
                      parts={'lid': {'hinge': {'pivot': [0, H - 0.18, LB], 'axis': [1, 0, 0], 'angle': -96}}},
                      steps=[{'time': 0.35, 'open': ['lid']}, {'time': 0.7, 'media': [0, 1]}, {'time': 0.35, 'close': ['lid']}]))
