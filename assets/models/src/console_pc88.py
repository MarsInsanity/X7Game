# SPDX-License-Identifier: GPL-3.0-or-later
"""NEC PC-8801mkIISR (1985), low-poly: the computer (39.8 x 34.3 x 12.6 cm)
with its keyboard in front of it.

Sizes from its quarter-scale replica (99.5 x 85.7 x 31 mm), the shapes from
straight photos of a real one, front, top and both sides
(akiba-pc.watch.impress.co.jp, retro hardware column, 1086591). What makes
it a mkIISR:
  * two 5.25" drives side by side across the top of the front, their fronts
    yellowed, with turning levers
  * the warm grey case, the band with the nameplate and the square power
    button under the drives, the flap under that with the keyboard socket
  * the two brown rubber rails on the right side, to stand it upright
  * the wide keyboard: pale keys, brown-grey ones round them, a deep lip

The game goes into drive 1, the right one, label up, the read slot first;
then the lever turns down to lock it.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import body, desk_keys, drive525, front, level, rect, right, save_system, slope  # noqa: E402

CASE = (214, 210, 198)        # warm grey
LINE = (148, 142, 129)        # seams, grooves
DRIVE = (231, 214, 165)       # the drives' yellowed fronts
SHADE = (181, 162, 115)       # their finger recesses
LEVER = (247, 235, 198)
SLIT = (24, 24, 24)
RAIL = (148, 125, 82)         # rubber rails, the round button
KEY = (222, 219, 214)
DARK = (123, 113, 99)         # the brown-grey keys
GAP = (66, 60, 52)
RED = (214, 44, 36)

m = Model('pc88', 'console')
X, ZF, ZB, H = 19.9, 6.15, -28.15, 12.6
SY, DY0, DY1 = 10.0, 7.4, 11.9
DRIVES = (-11.0, 5.2)
W2 = 7.45

f = front(m, ZF)
f.sheet(rect(-X, 0.0, X, H - 0.25), [(c - W2, DY0, c + W2, DY1) for c in DRIVES], CASE)
m.polygon([(-X, H - 0.25, ZF), (X, H - 0.25, ZF), (X, H, ZF - 0.4), (-X, H, ZF - 0.4)], CASE, normal=(0, 1, 1))
m.box(-X, 0, ZB, X, H, ZF - 0.4, CASE, faces={'bottom': None, 'front': None})
for s in (-1, 1):
    m.polygon([(s * X, 0, ZF - 0.4), (s * X, 0, ZF), (s * X, H - 0.25, ZF), (s * X, H, ZF - 0.4)], CASE, normal=(s, 0, 0))
    m.polygon([(s * (X + 0.02), 0, ZF - 1.5), (s * (X + 0.02), 0, ZF - 1.35), (s * (X + 0.02), H, ZF - 1.35),
               (s * (X + 0.02), H, ZF - 1.5)], LINE, normal=(s, 0, 0))
t = level(m, H)
t.rect(-X, -ZF + 1.35, X, -ZF + 1.5, LINE)
for i in range(6):                                       # the speaker grille
    t.poly([(14.0 + i * 0.62, 6.0), (14.3 + i * 0.62, 6.0), (15.0 + i * 0.62, 9.6), (14.7 + i * 0.62, 9.6)], LINE, 0.02)
# the drives
for c in DRIVES:
    d = drive525(m, ZF - 0.12, c, DY0, DY1, SY, DRIVE, SLIT, width=2 * W2)
    f.walls(rect(c - W2, DY0, c + W2, DY1), -0.12, 0, LINE, inward=True)
    d.rect(c - 3.4, SY + 0.25, c + 2.6, DY1 - 0.3, SHADE)
    d.poly([(c - 4.4, DY0 + 0.5), (c + 3.6, DY0 + 0.5), (c + 2.6, SY - 0.25), (c - 3.4, SY - 0.25)], SHADE, 0.02)
    d.disc(c + 5.0, 11.2, 0.3, RED if c > 0 else SLIT, seg=6)
for c, n in zip(DRIVES, (None, 'lever')):
    a = (c - 3.9, SY + 0.6, c + 0.5, SY + 1.5)
    if n:
        with m.part(n):
            front(m, ZF - 0.12).block(*a, 1.0, LEVER, base=0.16, inset=0.12)
    else:
        front(m, ZF - 0.12).block(*a, 1.0, LEVER, base=0.16, inset=0.12)
# the ribs at the right, the bands below the drives
for i in range(6):
    f.rect(17.6, 8.0 + i * 0.6, X, 8.25 + i * 0.6, LINE)
f.rect(-X, 6.25, X, 6.5, SLIT)
f.rect(-X, 3.6, X, 3.78, LINE)
f.rect(-18.7, 4.9, -11.8, 5.5, GAP)                      # the nameplate
f.rect(12.7, 4.2, 15.4, 6.0, LINE)
f.block(12.85, 4.35, 15.25, 5.85, 0.15, LEVER, base=0.02)
f.rect(-13.2, 0.4, -13.05, 3.6, LINE)                    # the flap
f.rect(3.4, 0.4, 3.55, 3.6, LINE)
f.disc(-15.8, 1.9, 0.75, RAIL, seg=8)
f.disc(8.2, 1.9, 2.7, LINE, seg=10, ry=1.2)
f.disc(8.2, 1.9, 0.9, SLIT, 0.03, seg=8)
# the right side: rails and vents
e = right(m, X)
for z in (0.2, -21.9):
    e.block(-z - 1.35, 0.3, -z + 1.35, 12.3, 0.55, RAIL)
    e.rect(-z - 1.36, 6.2, -z + 1.36, 6.4, GAP, 0.57)
for i in range(7):
    for y in (4.3, 8.0):
        e.rect(9.3 + i * 1.4, y, 9.85 + i * 1.4, y + 2.9, LINE)

# the keyboard
KX, K0, K1 = 21.5, 8.15, 28.15
prof = [(K1, 0), (K1, 1.1), (K1 - 0.4, 1.5), (K1 - 3.8, 1.75), (K0 + 0.5, 3.6), (K0, 3.2), (K0, 0)]
body(m, prof, -KX, KX, CASE, faces={6: None})
k = slope(m, 1.75, K1 - 3.8, 3.6, K0 + 0.5)
U = 1.9
L, D = (1, 0), (1, 1)
desk_keys(k, [(13.2, -19.6, [D, D, (0.2, 1)]), (13.2, -14.9, [(1.75, 1)] * 5), (13.2, 2.6, [D, D]),
              (11.0, -19.6, [D] + [L] * 13 + [(1.2, 1)]),
              (9.1, -19.6, [(1.6, 1)] + [L] * 12 + [(1.6, 1)]),
              (7.2, -19.6, [(1.9, 1)] + [L] * 12 + [(1.3, 1)]),
              (5.3, -19.6, [(2.3, 1)] + [L] * 10 + [(2.9, 1)]),
              (3.4, -16.0, [D, D, (7.0, 0), D])], U, KEY, DARK, GAP)
desk_keys(k, [(b, 11.6, [L, L, L, D] if i else [D] * 4) for i, b in enumerate((13.2, 11.0, 9.1, 7.2, 5.3, 3.4))], U, KEY, DARK, GAP)
k.rect(13.4, 14.55, 19.0, 15.0, GAP)                     # its nameplate

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    c = DRIVES[1]
    print(save_system('pc88', [26, 24], [((c, SY, ZF + 3.0), (-90, 180, 0)), ((c, SY, ZF - 13.75), (-90, 180, 0))],
                      parts={'lever': {'hinge': {'pivot': [c, SY + 1.05, ZF], 'axis': [0, 0, 1], 'angle': 90}}},
                      steps=[{'time': 0.9, 'media': [0, 1]}, {'time': 0.3, 'open': ['lever']}]))
