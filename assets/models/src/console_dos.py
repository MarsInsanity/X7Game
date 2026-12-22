# SPDX-License-Identifier: GPL-3.0-or-later
"""IBM Personal Computer 5150 (1981), low-poly: the system unit (50 x 40.6 x
14.2 cm) with the 5151 monitor on it and the keyboard in front.

From Commons "Ibm-5150-1.jpg" (all of it, from the front) and "Ibm 5150
front.jpg". What makes it the IBM PC:
  * the cream steel box with the wide rounded front, the vent slits at the
    lower left, the small silver badge over them
  * two full height black floppy drives side by side in one recess, each
    with a square door in the middle over a finger recess
  * the 5151 monitor: a cream frame with rounded corners, the dark glass
    set back, two black knobs down the right, the case narrowing behind
  * the heavy keyboard with ten function keys at the left

The disk goes into drive A, the left one, label up, the read slot first;
the door opens for it and closes behind it.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import body, desk_keys, drive525, front, loft, rect, right, save_system, slope  # noqa: E402

CREAM = (231, 223, 198)       # the cases
SHADE = (189, 178, 148)       # seams, the monitor's back
SLIT = (24, 24, 24)
DRIVE = (57, 56, 57)          # the drives' black fronts
RECESS = (115, 113, 115)      # their finger recesses, lit
DOOR = (90, 89, 90)
GLASS = (74, 89, 82)          # the screen, off
BEZEL = (57, 53, 49)          # round the glass
KEY = (239, 235, 214)
GREY = (165, 158, 140)        # the grey keys
GAP = (90, 82, 66)
BADGE = (198, 199, 206)
RED = (214, 44, 36)

m = Model('dos', 'console')
X, H = 25.0, 14.2
ZF, ZB = 9.1, -31.5
DX0, DX1, DY0, DY1 = -8.0, 22.2, 2.95, 12.1              # the drives' recess
ZD = ZF - 0.9                                            # their fronts
C1, C2 = -0.45, 14.65                                    # drive A, drive B: their middles
SY = 9.2                                                 # the slots

# ---------------------------------------------------------------- the system unit
B = 0.7                                                  # the rounded front
f = front(m, ZF)
o = [(-X + B, B), (X - B, B), (X - B, H - B), (-X + B, H - B)]
f.sheet(o, [(DX0, DY0, DX1, DY1)], CREAM)
r1 = [(x, y, ZF) for x, y in o]
r2 = [(-X, 0.0, ZF - B), (X, 0.0, ZF - B), (X, H, ZF - B), (-X, H, ZF - B)]
loft(m, r1, r2, CREAM)
m.box(-X, 0, ZB, X, H, ZF - B, CREAM, faces={'bottom': None, 'front': None})
for s in (-1, 1):
    x = s * (X + 0.02)
    m.polygon([(x, 0, ZF - 3.2), (x, 0, ZF - 3.0), (x, H, ZF - 3.0), (x, H, ZF - 3.2)], SHADE, normal=(s, 0, 0))
m.polygon([(-X, H + 0.02, ZF - 3.0), (X, H + 0.02, ZF - 3.0), (X, H + 0.02, ZF - 3.2), (-X, H + 0.02, ZF - 3.2)], SHADE, normal=(0, 1, 0))
f.walls(rect(DX0, DY0, DX1, DY1), -0.9, 0, SHADE, inward=True)
for i in range(13):
    f.rect(-22.6 + i * 1.08, 1.7, -22.1 + i * 1.08, 5.6, SLIT)
f.rect(-22.2, 6.6, -19.4, 9.2, BADGE)
# the drives
for c, n in ((C1, 'door'), (C2, None)):
    d = drive525(m, ZD, c, DY0, DY1, SY, DRIVE, SLIT, width=15.1)
    d.rect(c - 7.4, SY - 0.45, c + 7.4, SY - 0.27, RECESS)
    d.rect(c - 1.9, SY - 5.3, c + 1.9, SY - 0.27, RECESS)
    d.rect(c - 5.2, 4.3, c - 4.8, 4.7, RED)
    if n:
        with m.part(n):
            d.block(c - 1.9, SY - 0.75, c + 1.9, SY + 2.3, 0.55, DOOR, base=0.05, inset=0.15)
    else:
        d.block(c - 1.9, SY - 0.75, c + 1.9, SY + 2.3, 0.55, DOOR, base=0.05, inset=0.15)
d.rect(C2 - 7.6, DY0, C2 - 7.45, DY1, SLIT)

# ---------------------------------------------------------------- the monitor
MX0, MX1, MY0, MY1 = -21.6, 16.2, 15.3, 42.6
MF, MM, MB = 6.6, -3.0, -26.0
m.box(MX0 + 5, H, -20.0, MX1 - 5, MY0 + 0.3, 2.0, SHADE, faces={'bottom': None, 'top': None, 'back': None})
R = 1.1


def frame(x0, y0, x1, y1, z, r):
    return [(x0 + r, y0, z), (x1 - r, y0, z), (x1, y0 + r, z), (x1, y1 - r, z), (x1 - r, y1, z), (x0 + r, y1, z),
            (x0, y1 - r, z), (x0, y0 + r, z)]


SC = (-16.7, 20.0, 7.6, 37.6)                            # the opening for the glass
g = front(m, MF)
face = frame(MX0 + 0.5, MY0 + 0.5, MX1 - 0.5, MY1 - 0.5, MF, R)
g.sheet([p[:2] for p in face], [SC], CREAM)
loft(m, face, frame(MX0, MY0, MX1, MY1, MF - 0.7, R), CREAM)
loft(m, frame(MX0, MY0, MX1, MY1, MF - 0.7, R), frame(MX0, MY0, MX1, MY1, MM, R), CREAM, skip=(0,))
loft(m, frame(MX0, MY0, MX1, MY1, MM, R), frame(MX0 + 4.5, MY0 + 1.0, MX1 - 4.5, MY1 - 6.5, MB, R), CREAM, skip=(0,))
m.polygon(frame(MX0 + 4.5, MY0 + 1.0, MX1 - 4.5, MY1 - 6.5, MB, R), SHADE, normal=(0, 0, -1))
gz = MF - 1.3
sc = rect(*SC)
inn = rect(SC[0] + 1.0, SC[1] + 1.0, SC[2] - 1.0, SC[3] - 1.0)
for i in range(4):
    j = (i + 1) % 4
    q = [(*sc[i], MF), (*sc[j], MF), (*inn[j], gz), (*inn[i], gz)]
    m.polygon(q, BEZEL, normal=((0, 1, 1), (-1, 0, 1), (0, -1, 1), (1, 0, 1))[i])
front(m, gz).poly(inn, GLASS)
g.rect(8.9, 16.9, 9.05, 40.9, SHADE)
g.rect(11.0, 35.0, 13.0, 37.0, BADGE)
for y in (28.3, 25.2):
    g.stud(12.2, y, 0.8, 0.9, DRIVE, seg=6)

# ---------------------------------------------------------------- the keyboard
KX, K0, K1 = 24.75, 11.2, 31.5
prof = [(K1, 0), (K1, 1.3), (K1 - 0.5, 1.8), (K0 + 0.6, 5.3), (K0, 4.8), (K0, 0)]
body(m, prof, -KX, KX, CREAM, faces={5: None})
k = slope(m, 1.8, K1 - 0.5, 5.3, K0 + 0.6)
U = 1.9
L, D = (1, 0), (1, 1)
ROWS = (12.6, 10.7, 8.8, 6.9, 5.0)
k.rect(-22.9, 3.7, 22.4, 13.9, SHADE)
desk_keys(k, [(b, -22.4, [(1.1, 1), (1.1, 1)]) for b in ROWS], U, KEY, GREY, GAP)
desk_keys(k, [(ROWS[0], -16.9, [L] * 13 + [(2, 1)] + [(2.6, 1)] * 2),
              (ROWS[1], -16.9, [(1.5, 1)] + [L] * 12 + [(1.5, 1)] + [L] * 3 + [(2.2, 1)]),
              (ROWS[2], -16.9, [(1.75, 1)] + [L] * 12 + [(1.25, 1)] + [L] * 3 + [(2.2, 1)]),
              (ROWS[3], -16.9, [(2, 1)] + [L] * 10 + [(2, 1), D] + [L] * 3 + [(2.2, 1)]),
              (ROWS[4], -16.9, [(2, 1), (9.5, 0), (3.5, 1), (3, 0), (2.2, 1)])], U, KEY, GREY, GAP)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print(save_system('dos', [24, 20], [((C1, SY, ZF + 3.0), (-90, 180, 0)), ((C1, SY, ZD - 13.75), (-90, 180, 0))],
                      parts={'door': {'hinge': {'pivot': [C1, SY + 2.3, ZD + 0.05], 'axis': [1, 0, 0], 'angle': -80}}},
                      steps=[{'time': 0.25, 'open': ['door']}, {'time': 0.9, 'media': [0, 1]}, {'time': 0.25, 'close': ['door']}]))
