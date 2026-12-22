# SPDX-License-Identifier: GPL-3.0-or-later
"""Sharp X1F (1985) in rose red, low-poly: the computer (39 x 33 x 10.4 cm)
with its keyboard in front of it.

The first X1 with a 5.25" drive built in. From photos of a red X1F Model 10
and the X1F's advertisement, which shows the Model 20
(akiba-pc.watch.impress.co.jp, retro hardware column, 1111688); keys and
floppy are the scale. What makes it an X1F:
  * the rose red case, wide and low, the red front panel standing out over
    a black lower half ribbed with horizontal lines
  * the lid at the left of the panel, half smoked window, half red, with the
    eject button and the counter beside it; the power button and the dark
    panel of lights at the right
  * the row of vents along the back of the top
  * the thin red keyboard with pale and mid grey keys

The lid is the Model 10's, where it covers the cassette deck; here the
Model 20's floppy drive is behind it (the owner's choice: the Model 20
itself has the bare drive; LID = False builds it that way).

The lid folds down, the disk goes in label up, the read slot first, the
lever turns to lock it, and the lid closes.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import back, body, desk_keys, drive525, front, level, rect, save_system, slope  # noqa: E402

RED = (140, 32, 57)           # rose red
DEEP = (99, 20, 41)           # its seams, the panel of lights
BLACK = (41, 40, 45)          # the lower half
SLIT = (16, 16, 20)           # ribs, slots
KEY = (214, 219, 219)
GREY = (132, 138, 148)
GAP = (57, 16, 28)
LEVER = (181, 182, 189)
WINDOW = (49, 52, 57)         # the lid's smoked window
LID = True                    # the lid over the drive

m = Model('x1', 'console')
X, ZF, ZB, H = 19.5, 6.25, -26.75, 10.4
YP = 4.9                      # the bottom of the red panel
DX, DY0, DY1, SY = -8.7, 5.3, 10.0, 8.0                  # the drive: centre, bottom, top, slot
DW = 7.25                                                # half its width
BACK = 1.5 if LID else 0.12                              # how far it is set back

# the red upper case, the black lower one set back under it
f = front(m, ZF)
f.sheet(rect(-X, YP, X, H - 0.15), [(DX - DW, DY0, DX + DW, DY1)], RED)
m.polygon([(-X, H - 0.15, ZF), (X, H - 0.15, ZF), (X, H, ZF - 0.3), (-X, H, ZF - 0.3)], RED, normal=(0, 1, 1))
m.box(-X, YP, ZB, X, H, ZF - 0.3, RED, faces={'bottom': None, 'front': None})
for s in (-1, 1):
    m.polygon([(s * X, YP, ZF - 0.3), (s * X, YP, ZF), (s * X, H - 0.15, ZF), (s * X, H, ZF - 0.3)], RED, normal=(s, 0, 0))
m.box(-X + 0.7, 0.7, ZB + 0.6, X - 0.7, YP, ZF - 0.9, BLACK, faces={'bottom': None, 'top': None})
g = front(m, ZF - 0.9)
for i in range(6):
    g.rect(-X + 0.7, 1.0 + i * 0.66, X - 0.7, 1.22 + i * 0.66, SLIT)
for x in (-14.5, 14.5):
    m.box(x - 1.8, 0, ZF - 4.0, x + 1.8, 0.7, ZF - 1.4, SLIT, faces={'bottom': None, 'top': None, 'back': None})
t = level(m, H)
for i in range(15):                                      # the vents along the back
    x = -16.1 + i * 2.3
    t.rect(x - 0.45, 23.6, x + 0.45, 26.2, SLIT)
t.rect(-X, -ZF + 3.2, X, -ZF + 3.34, DEEP)               # the seam behind the front

# the drive and its lever, the lid; the power button and the lights
ZD = ZF - BACK
d = drive525(m, ZD, DX, DY0, DY1, SY, RED, SLIT, width=2 * DW)
f.walls(rect(DX - DW, DY0, DX + DW, DY1), -BACK, 0, DEEP, inward=True)
d.rect(DX - 2.1, SY + 0.25, DX + 2.1, DY1 - 0.35, DEEP)
d.rect(DX - 2.1, DY0 + 0.35, DX + 2.1, SY - 0.25, DEEP)
with m.part('lever'):
    d.block(DX - 2.9, SY + 0.55, DX + 0.5, SY + 1.35, 0.8, LEVER, base=0.05, inset=0.1)
if LID:
    with m.part('lid'):
        g0 = 0.05                                        # the gap round it
        a, b, c = DX - DW + g0, DX - 0.3, DX + DW - g0
        f.rect(a, DY0 + g0, b, DY1 - g0, WINDOW, 0.0)
        f.rect(b, DY0 + g0, c, DY1 - g0, RED, 0.0)
        f.walls(rect(a, DY0 + g0, c, DY1 - g0), -0.3, 0.0, DEEP)
        back(m, ZF - 0.3).rect(-c, DY0 + g0, -a, DY1 - g0, DEEP, 0.0)
f.rect(-1.3, YP, -1.18, H - 0.15, DEEP)                  # the column with the eject button and the counter
f.rect(1.85, YP, 1.97, H - 0.15, DEEP)
f.block(-1.0, 8.9, 1.65, 10.1, 0.1, RED)
f.rect(-1.18, 8.65, 1.85, 8.77, DEEP)
f.rect(-0.7, 6.7, 1.4, 7.3, SLIT)
f.rect(12.6, 5.3, 16.2, 8.5, DEEP)
for y in (6.0, 6.8, 7.6):
    f.rect(11.0, y, 12.2, y + 0.14, LEVER)
    f.rect(16.6, y, 17.8, y + 0.14, LEVER)
f.block(13.0, 8.95, 16.0, 9.95, 0.12, RED)
f.walls(rect(12.9, 8.85, 16.1, 10.05), 0.0, 0.015, DEEP)
f.rect(-18.9, 8.9, -16.5, 9.3, LEVER)

# the keyboard
KX, K0, K1 = 19.75, 7.75, 26.75
prof = [(K1, 0), (K1, 1.0), (K1 - 0.35, 1.35), (K0 + 0.4, 3.1), (K0, 2.8), (K0, 0)]
body(m, prof, -KX, KX, RED, faces={5: None})
k = slope(m, 1.35, K1 - 0.35, 3.1, K0 + 0.4)
U = 1.9
L, D = (1, 0), (1, 1)
desk_keys(k, [(13.55, -17.6, [(1, 0)] * 5 + [(0.35, 0)]),
              (11.6, -17.6, [D] + [L] * 13 + [(1.2, 1)]),
              (9.7, -17.6, [(1.6, 1)] + [L] * 12 + [(1.6, 1)]),
              (7.8, -17.6, [(1.85, 1)] + [L] * 11 + [(2.35, 1)]),
              (5.9, -17.6, [(2.3, 1)] + [L] * 10 + [(2.9, 1)]),
              (4.0, -13.6, [D, D, (7.4, 0), D])], U, KEY, GREY, GAP)
desk_keys(k, [(b, 11.6, [L, L, L, D] if i else [D] * 4) for i, b in enumerate((13.55, 11.6, 9.7, 7.8, 5.9))], U, KEY, GREY, GAP)
k.rect(-18.2, 1.0, -15.6, 1.6, LEVER)                    # the badge at the front left

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    parts = {'lever': {'hinge': {'pivot': [DX, SY + 0.95, ZD], 'axis': [0, 0, 1], 'angle': 90}}}
    steps = [{'time': 0.9, 'media': [0, 1]}, {'time': 0.25, 'open': ['lever']}]
    if LID:
        parts['lid'] = {'hinge': {'pivot': [0, DY0, ZF], 'axis': [1, 0, 0], 'angle': 95}}
        steps = [{'time': 0.3, 'open': ['lid']}] + steps + [{'time': 0.3, 'close': ['lid']}]
    print(save_system('x1', [24, 24], [((DX, SY, ZF + 6.5), (-90, 180, 0)), ((DX, SY, ZD - 13.75), (-90, 180, 0))],
                      parts=parts, steps=steps))
