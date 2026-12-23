# SPDX-License-Identifier: GPL-3.0-or-later
"""A multimedia PC of about 1995, for ScummVM, low-poly: the desktop case
(42 x 36 x 11 cm), the monitor with its two loudspeakers, keyboard, mouse.

ScummVM is a program, not a machine. The adventures it plays came on CD for
a PC like this one, so this is what they run on here. The case is after a
Compaq Presario 7150 (Commons "Dell Dimension XPS D 266 & Compaq Presario
7150.jpg"), the set after "Old packard bell pc.jpg". What makes it one, and
not the `dos` system's IBM PC:
  * everything in pale grey-beige plastic with soft edges
  * the CD-ROM drive with its tray, the 3.5" floppy drive beside it
  * the monitor between two round loudspeakers
  * a point and click adventure on the screen: a moonlit harbour, the hero
    on the quay, the words to click on and the pockets under it

The tray comes out, the disc is laid on it label up, and the tray takes it
in.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import body, desk_keys, front, level, loft, ngon, rect, save_system, slope  # noqa: E402

CASE = (222, 215, 198)        # grey-beige
SHADE = (181, 174, 156)       # seams, the monitor's back, grey keys
DARK = (57, 56, 57)           # slots, loudspeakers
KEY = (239, 235, 222)
NIGHT = (24, 28, 82)          # the scene: sky,
SEA = (41, 73, 148)
LAND = (16, 16, 33)           # hills, quay, the panel
MOON = (247, 231, 148)
SKIN = (239, 178, 132)
SHIRT = (239, 239, 239)
WORD = (165, 77, 198)         # the words
POCKET = (82, 154, 90)        # the pockets
LED = (82, 231, 99)

m = Model('scummvm', 'console')
X, H, ZF, ZB = 21.0, 11.0, 10.0, -26.0
CX, CY = 12.4, 7.3                                       # the CD drive's middle
TW, TH = 6.55, 0.85                                      # its tray's opening: half width, half height
# ---------------------------------------------------------------- the case
f = front(m, ZF)
o = [(-X + 0.5, 0.6), (X - 0.5, 0.6), (X - 0.5, H - 0.5), (-X + 0.5, H - 0.5)]
hole = (CX - TW, CY - TH, CX + TW, CY + TH)
f.sheet(o, [hole], CASE)
f.well(*hole, depth=15.0, color=DARK)
loft(m, [(x, y, ZF) for x, y in o], [(-X, 0.3, ZF - 0.7), (X, 0.3, ZF - 0.7), (X, H, ZF - 0.7), (-X, H, ZF - 0.7)], CASE)
m.box(-X, 0.3, ZB, X, H, ZF - 0.7, CASE, faces={'bottom': None, 'front': None})
f.rect(-X + 0.5, 3.3, X - 0.5, 3.45, SHADE)
f.rect(CX - 7.4, 5.0, CX + 7.4, 5.12, SHADE)             # the CD drive
f.rect(CX - 7.4, 8.6, CX + 7.4, 8.72, SHADE)
f.rect(CX - 7.4, 5.0, CX - 7.28, 8.72, SHADE)
f.rect(CX + 7.28, 5.0, CX + 7.4, 8.72, SHADE)
f.disc(CX - 5.9, 5.75, 0.3, DARK, seg=6)
f.rect(CX - 0.3, 5.6, CX + 0.4, 5.85, LED)
f.block(CX + 4.4, 5.45, CX + 6.0, 6.0, 0.12, SHADE)
f.rect(-6.6, 5.0, 3.6, 8.7, SHADE)                       # the floppy drive
f.rect(-6.45, 5.15, 3.45, 8.55, CASE, 0.03)
f.rect(-5.9, 7.15, 2.9, 7.5, DARK, 0.04)
f.rect(-3.2, 6.5, 0.2, 7.95, SHADE, 0.035)
f.block(1.4, 5.7, 2.9, 6.3, 0.15, KEY, base=0.03)
f.rect(-18.9, 7.3, -13.4, 8.4, SHADE)                    # badge, power button, lamps
f.stud(-10.4, 7.2, 0.75, 0.2, KEY, seg=6, inset=0.1)
f.rect(-11.0, 5.2, -10.6, 5.45, LED)
f.rect(-10.1, 5.2, -9.7, 5.45, DARK)
with m.part('tray'):
    f.block(CX - TW + 0.08, CY - TH + 0.08, CX + TW - 0.08, CY + TH - 0.08, 0.25, CASE, inset=0.08)
    ty = CY - 0.35
    t = level(m, ty)
    r = ngon(CX, -(ZF - 7.0), 6.33, 12)
    t.sheet(rect(CX - 6.35, -ZF, CX + 6.35, -(ZF - 14.0)), [r], SHADE)
    t.poly(r, CASE, -0.12)
    t.disc(CX, -(ZF - 7.0), 1.6, DARK, -0.1, seg=8)
    for s in (-1, 1):
        x = CX + s * 6.35
        m.polygon([(x, ty - 0.35, ZF), (x, ty - 0.35, ZF - 14.0), (x, ty, ZF - 14.0), (x, ty, ZF)], SHADE, normal=(s, 0, 0))

# ---------------------------------------------------------------- the monitor
MX, Y0, Y1, MF = 18.2, 13.4, 46.0, 6.5
m.box(-8.5, H, -16.0, 8.5, Y0 + 0.4, 1.0, SHADE, faces={'bottom': None, 'top': None, 'back': None})
SC = (-13.6, 18.8, 13.6, 39.2)


def frame(x, y0, y1, z, r=1.0):
    return [(-x + r, y0, z), (x - r, y0, z), (x, y0 + r, z), (x, y1 - r, z), (x - r, y1, z), (-x + r, y1, z), (-x, y1 - r, z), (-x, y0 + r, z)]


g = front(m, MF)
a, b, c = frame(MX - 0.6, Y0 + 0.6, Y1 - 0.6, MF), frame(MX, Y0, Y1, MF - 0.9), frame(MX, Y0, Y1, -5.0)
e = frame(MX - 4.5, Y0 + 2.0, Y1 - 7.0, -26.0)
g.sheet([p[:2] for p in a], [SC], CASE)
loft(m, a, b, CASE)
loft(m, b, c, CASE, skip=(0,))
loft(m, c, e, SHADE, skip=(0,))
m.polygon(e, SHADE, normal=(0, 0, -1))
inn = rect(SC[0] + 0.7, SC[1] + 0.7, SC[2] - 0.7, SC[3] - 0.7)
out = rect(*SC)
for i in range(4):
    j = (i + 1) % 4
    m.polygon([(*out[i], MF), (*out[j], MF), (*inn[j], MF - 0.9), (*inn[i], MF - 0.9)], DARK, normal=((0, 1, 1), (-1, 0, 1), (0, -1, 1), (1, 0, 1))[i])
s = front(m, MF - 0.9)                                   # the scene
sx0, sy0, sx1, sy1 = -12.9, 19.5, 12.9, 38.5
s.rect(sx0, 27.6, sx1, sy1, NIGHT, 0)
s.rect(sx0, 27.6, sx1, 30.6, SEA)
s.disc(7.6, 35.4, 1.7, MOON, 0.03, seg=10)
s.poly([(6.4, 27.6), (8.8, 27.6), (8.1, 30.6), (7.1, 30.6)], MOON, 0.03)
s.poly([(sx0, 30.6), (-3.2, 30.6), (-5.6, 33.4), (-8.4, 34.6), (-10.6, 36.2), (sx0, 36.4)], LAND, 0.03)
s.rect(-9.9, 33.0, -9.2, 33.7, MOON, 0.04)
s.poly([(sx0, 26.6), (4.4, 26.6), (3.0, 28.4), (sx0, 28.4)], LAND, 0.04)
s.rect(-1.2, 28.3, 0.3, 30.2, SEA, 0.05)                 # the hero
s.rect(-1.2, 30.0, 0.3, 32.0, SHIRT, 0.055)
s.rect(-0.95, 32.0, 0.05, 33.1, SKIN, 0.05)
s.rect(-1.1, 32.8, 0.1, 33.5, LAND, 0.055)
s.rect(sx0, sy0, sx1, 27.6, LAND, 0.02)
for i in range(3):
    for j in range(2):
        s.rect(-12.2 + i * 3.8, 20.3 + j * 3.2, -9.2 + i * 3.8, 22.5 + j * 3.2, WORD, 0.05)
        s.rect(0.2 + i * 4.2, 20.3 + j * 3.2, 3.7 + i * 4.2, 22.8 + j * 3.2, POCKET, 0.05)
g.disc(14.4, 16.4, 0.7, KEY, seg=6)
g.rect(11.6, 16.2, 12.3, 16.6, LED)
for sg in (-1, 1):                                       # the loudspeakers
    x0, x1 = sorted((sg * MX, sg * (MX + 7.4)))
    m.box(x0, 16.5, -5.0, x1, 44.0, 5.6, CASE, faces={'left' if sg > 0 else 'right': None, 'bottom': None})
    q = front(m, 5.6)
    c0 = (x0 + x1) / 2
    q.rect(x0 + 0.7, 17.4, x1 - 0.7, 43.1, SHADE)
    q.disc(c0, 24.0, 2.7, DARK, 0.03, seg=10)
    q.disc(c0, 24.0, 1.1, SHADE, 0.04, seg=6)
    q.disc(c0, 33.0, 2.0, DARK, 0.03, seg=8)

# ---------------------------------------------------------------- keyboard and mouse
K0, K1 = 25.4, 42.4                                      # behind the tray when it is out
body(m, [(K1, 0), (K1, 1.0), (K1 - 0.4, 1.4), (K0 + 0.5, 3.1), (K0, 2.7), (K0, 0)], -23.0, 21.6, CASE, faces={5: None})
k = slope(m, 1.4, K1 - 0.4, 3.1, K0 + 0.5)
U = 1.9
R = (13.6, 11.0, 9.1, 7.2, 5.3, 3.4)                     # (keys nearly two units wide: enough at this size)
W = (1.9, 0)
desk_keys(k, [(R[0], -21.6, [(1.5, 1), (4.5, 0), (4.5, 0), (4.5, 0)]), (R[1], -21.6, [W] * 6 + [(3.6, 1)]), (R[2], -21.6, [(1.5, 1)] + [W] * 6 + [(2.1, 1)]),
              (R[3], -21.6, [(1.75, 1)] + [W] * 5 + [(3.75, 1)]), (R[4], -21.6, [(2.25, 1)] + [W] * 5 + [(3.25, 1)]),
              (R[5], -21.6, [(1.5, 1), (1.5, 1), (7.5, 0), (1.5, 1), (3, 1)])], U, KEY, SHADE, DARK)
for a0, a1, b0, b1, nx, ny, c in ((7.6, 13.2, R[2] - 0.87, R[1] + 0.87, 3, 2, SHADE), (7.6, 13.2, R[5] - 0.87, R[5] + 0.87, 3, 1, SHADE),
                                  (9.5, 11.3, R[4] - 0.87, R[4] + 0.87, 1, 1, SHADE), (14.0, 20.8, R[5] - 0.87, R[1] + 0.87, 4, 5, KEY)):
    k.rect(a0 - 0.12, b0 - 0.13, a1 + 0.12, b1 + 0.13, DARK)
    k.block(a0, b0, a1, b1, 0.7, c, inset=0.2, skip=(2,))
    for i in range(1, nx):
        a = a0 + i * (a1 - a0) / nx
        k.rect(a - 0.11, b0 + 0.2, a + 0.11, b1 - 0.2, DARK, 0.72)
    for i in range(1, ny):
        b_ = b0 + i * (b1 - b0) / ny
        k.rect(a0 + 0.2, b_ - 0.11, a1 - 0.2, b_ + 0.11, DARK, 0.72)
ms = level(m, 0.0)
o = ngon(26.0, -34.0, 3.3, 6, ry=5.0)
ms.raise_(o, 1.4, CASE, top=False)
ms.raise_(o, 1.4, CASE, base=1.4, inset=1.1)
level(m, 2.8).rect(25.9, -31.4, 26.1, -29.9, DARK)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    OUT = 13.6
    zc = ZF - 7.0
    print(save_system('scummvm', [20, 24], [((CX, ty + 13.0, zc + OUT + 6.0), (-90, 0, 0)), ((CX, ty - 0.03, zc + OUT + 6.0), (-90, 0, 0)),
                                            ((CX, ty - 0.03, zc + 6.0), (-90, 0, 0))],
                      parts={'tray': {'slide': [0, 0, OUT]}},
                      steps=[{'time': 0.5, 'open': ['tray']}, {'time': 0.6, 'media': [0, 1]}, {'time': 0.5, 'close': ['tray'], 'media': [1, 2]}]))
