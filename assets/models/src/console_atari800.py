# SPDX-License-Identifier: GPL-3.0-or-later
"""Atari 800 (1979), low-poly, 40.6 x 31.8 cm and 15 cm high.

The side profile is traced from a straight photo of the right end (Commons
"Atari-800-Computer-Port-Side.jpg"), the rest from the same series
("...-FL-Opened.jpg", "...-FR.jpg", "...-FL-No-Cover-Expansions.jpg") and
"Atari 800 cartridge slots.jpg". What makes it an 800:
  * the wedge with a hump at the back whose ends slope off, the ribbed top
  * the cartridge door across the hump: it carries the nameplate, swings up
    and back, and shows the cast metal bay with the left and right slots
  * a full keyboard in dark brown, and the column of big keys at the right,
    orange to yellow, over the power light
  * the block with four joystick ports under the front edge

The game goes into the LEFT slot, upright, label to the front; then the
door closes over it (the 800 only runs with the door shut).
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, body, front, level, right, save_system, slope  # noqa: E402

CASE = (206, 198, 178)        # beige
LINE = (156, 148, 130)        # seams, ribs
KEY = (66, 57, 52)            # keys
GAP = (24, 24, 24)            # between keys, ports, slot floors
ORANGE = (222, 134, 32)       # system reset, option
YELLOW = (247, 182, 24)       # select, start
METAL = (156, 162, 173)       # the cast bay
PLATE = (181, 182, 173)       # nameplate
LIGHT = (231, 223, 206)       # the power light's key

X = 20.3
P = slope(m := Model('atari800', 'console'), 7.75, 13.6, 13.5, -0.1)   # the keyboard's slope
HX, HB = 15.0, 13.0           # the hump: half width, b where its front starts
F0, F1 = P.at(0, HB), (0, 15.2, 0.5)       # its front face, bottom and top
ZH, ZR = -4.0, -10.5          # the door's hinge, the end of the hump's flat top
YT, YE = 15.2, 13.5           # the hump's top, the ends' top

# ---------------------------------------------------------------- the case
prof = [(14.7, 1.55), (15.56, 3.6), (14.95, 6.4), (13.6, 7.75), (-0.1, YE), (-14.2, YE), (-15.2, 13.0), (-15.2, 1.55)]
body(m, prof, -X, X, CASE, faces={3: None, 4: None, 7: None})
P.sheet([(-X, 0), (X, 0), (X, P.len), (HX, HB), (-HX, HB), (-X, P.len)], [], CASE)
for s in (-1, 1):
    a, b, c = (s * HX, F0[1], F0[2]), (s * X, YE, -0.1), (s * HX, YT, F1[2])
    m.polygon([a, b, c], CASE, normal=(s, 1, 1))
    m.polygon([c, b, (s * X, YE, -14.2), (s * HX, YT, ZR)], CASE, normal=(s, 1, 0))
m.polygon([(-HX, YT, ZR), (HX, YT, ZR), (X, YE, -14.2), (-X, YE, -14.2)], CASE, normal=(0, 1, -1))
T = level(m, YT)
T.rect(-HX, -ZH, HX, -ZR, CASE, 0)
for i in range(16):                                     # the ribbed top
    x = -14.2 + i * 1.893
    T.rect(x - 0.12, 4.5, x + 0.12, 10.4, LINE)
front(m, 15.56).rect(-X, 3.55, X, 3.68, LINE)
for s in (-1, 1):
    m.polygon([(s * (X + 0.02), y, z) for z, y in ((15.5, 3.55), (15.5, 3.68), (-15.2, 3.68), (-15.2, 3.55))], LINE,
              normal=(s, 0, 0))

# ---------------------------------------------------------------- under the door: the bay
DK = 12.7
D = level(m, DK)
BAY = (-13.0, -0.9, 7.0, 3.7)
D.sheet([(-HX, -1.6), (HX, -1.6), (HX, -ZH), (-HX, -ZH)], [BAY], CASE)
D.well(*BAY, depth=6.4, color=METAL, floor=GAP)
front(m, ZH).rect(-HX, DK, HX, YT, CASE, 0)
for s in (-1, 1):
    m.polygon([(s * HX, DK, ZH), (s * HX, DK, 1.6), (s * HX, YT, F1[2]), (s * HX, YT, ZH)], CASE, normal=(-s, 0, 0))
w = front(m, -3.7)                                      # the signs over the two slots
for x0, x1 in ((-12.5, -4.0), (-2.0, 6.5)):
    w.rect(x0, 11.0, x1, 12.4, GAP)
m.box(-3.4, 6.3, -3.7, -2.6, 12.5, -1.6, METAL, faces={'bottom': None, 'back': None})

# ---------------------------------------------------------------- the door
with m.part('door'):
    n = Plane(m, F0, (1, 0, 0), (0, F1[1] - F0[1], F1[2] - F0[2]))
    L = ((F1[1] - F0[1]) ** 2 + (F1[2] - F0[2]) ** 2) ** 0.5
    n.rect(-HX, 0, HX, L, CASE, 0)
    T.rect(-HX, -F1[2], HX, -ZH, CASE, 0)
    # its inside: seen when it stands open
    q = 0.25
    m.polygon([(-HX, YT - q, ZH), (HX, YT - q, ZH), (HX, YT - q, F1[2] - q), (-HX, YT - q, F1[2] - q)], CASE, normal=(0, -1, 0))
    m.polygon([(-HX, YT - q, F1[2] - q), (HX, YT - q, F1[2] - q), (HX, F0[1], F0[2] - q), (-HX, F0[1], F0[2] - q)], CASE,
              normal=(0, -0.4, -1))
    m.polygon([(-HX, F0[1], F0[2] - q), (HX, F0[1], F0[2] - q), (HX, F0[1], F0[2]), (-HX, F0[1], F0[2])], LINE, normal=(0, -1, 0))
    for s in (-1, 1):
        x = s * HX
        m.polygon([(x, YT, ZH), (x, YT, F1[2]), (x, YT - q, F1[2] - q), (x, YT - q, ZH)], LINE, normal=(s, 0, 0))
        m.polygon([(x, YT, F1[2]), (x, F0[1], F0[2]), (x, F0[1], F0[2] - q), (x, YT - q, F1[2] - q)], LINE, normal=(s, 0, 0))
    un = Plane(m, (0, YT - q, 0), (1, 0, 0), (0, 0, 1))
    for x in (-11.5, -6.9, -2.3, 2.3, 6.9, 11.5):
        un.rect(x - 0.12, ZH + 0.3, x + 0.12, 0.0, LINE)
    # the nameplate, the notch to lift it by
    n.rect(-14.6, 0.75, -13.0, 2.3, GAP)
    n.rect(-13.0, 0.75, -4.6, 2.3, PLATE)
    n.rect(-3.2, 0.0, 2.6, 0.35, LINE)

# ---------------------------------------------------------------- the keys
K0, U = -18.2, 1.9
P.rect(K0 - 0.1, 3.2, K0 + 15 * U + 0.1, 10.9, GAP)
for b, ws in ((9.9, [1] * 15), (8.0, [1.5] + [1] * 12 + [1.5]), (6.1, [1.75] + [1] * 12 + [1.25]), (4.2, [2.25] + [1] * 11 + [1.75])):
    P.keys(K0, b - 0.87, b + 0.87, [k * U for k in ws], KEY, GAP, h=1.1, inset=0.2, space=0.24, skip=())
P.block(-13.4, 1.55, 3.9, 3.1, 1.0, KEY, inset=0.2)
for b, c in ((9.9, ORANGE), (8.0, ORANGE), (6.1, YELLOW), (4.2, YELLOW)):
    P.block(12.4, b - 0.87, 15.4, b + 0.87, 1.0, c, inset=0.2)
P.block(12.4, 1.75, 15.4, 3.2, 0.45, LIGHT, inset=0.1)
P.rect(13.3, 2.3, 14.5, 2.65, GAP, 0.48)

# ---------------------------------------------------------------- joystick ports, the panel in the right end
m.box(-10.4, 0, 0.7, 8.5, 1.6, 14.4, CASE, faces={'bottom': None, 'top': None, 'back': None})
f = front(m, 14.4)
for x in (-7.4, -3.7, 3.0, 6.7):
    f.poly([(x - 1.15, 1.25), (x - 0.95, 0.35), (x + 0.95, 0.35), (x + 1.15, 1.25)], GAP, 0.02)
e = right(m, X)
e.rect(-3.5, 1.8, 14.0, 5.5, GAP)
e.disc(-2.0, 3.8, 0.9, LINE, 0.03, seg=8)
e.poly([(0.6, 4.3), (0.9, 2.8), (3.5, 2.8), (3.8, 4.3)], LINE, 0.03)
e.rect(5.6, 3.0, 6.9, 4.3, KEY, 0.03)
e.rect(8.9, 2.4, 10.5, 3.9, KEY, 0.03)
e.disc(12.5, 3.4, 0.55, LINE, 0.03, seg=6)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print(save_system('atari800', [24, 38], [((-8.2, 26.0, -2.2), (0, 0, 0)), ((-8.2, 6.4, -2.2), (0, 0, 0))],
                      parts={'door': {'hinge': {'pivot': [0, YT, ZH], 'axis': [1, 0, 0], 'angle': -118}}},
                      steps=[{'time': 0.35, 'open': ['door']}, {'time': 0.7, 'media': [0, 1]},
                             {'time': 0.35, 'close': ['door']}]))
