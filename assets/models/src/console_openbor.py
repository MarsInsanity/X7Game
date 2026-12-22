# SPDX-License-Identifier: GPL-3.0-or-later
"""Four-player beat 'em up cabinet for OpenBOR, low-poly, 100 x 178 x 87 cm.

OpenBOR is an engine for side-scrolling fighting games, not a machine. What
those games ran on is the wide four-player cabinet, so this is one: the
shape is that of the four-player Konami cabinets (Commons "Simpsons
Cabinet.jpg"), without their names and characters. What sets it apart from
the `arcade` and `fbneo` cabinets:
  * the control deck, far wider than the body, its corners cut off
  * four joysticks in four colours, three buttons each, for four players
    side by side
  * bright yellow edging, red sides with a skyline and a yellow slash
  * a street brawl on the screen: two heroes against three thugs, a health
    bar for every player

The game board goes in at the back exactly as in the other two cabinets:
the hatch folds down, the board slides in flat, connector first.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, front, save_system  # noqa: E402

BODY = (28, 28, 49)           # dark navy
SIDE = (206, 44, 44)          # red sides, player 1
EDGE = (255, 211, 41)         # yellow edging, player 4
DECK = (41, 117, 198)         # the blue deck, player 2
GREEN = (66, 186, 82)         # player 3
NIGHT = (90, 45, 115)         # the evening sky, the skyline's glow
DUSK = (247, 134, 57)
STREET = (99, 101, 115)
SKIN = (239, 178, 132)
WHITE = (247, 247, 247)
METAL = (132, 134, 145)
WOOD = (186, 146, 92)
INNER = (8, 8, 12)

m = Model('openbor', 'console')
HW, IN, BACK, TOP = 33.0, 31.2, -37.0, 178.0
SP = [(BACK, 0.0), (30.0, 0.0), (30.0, 84.0), (24.0, 104.0), (8.0, 112.0), (4.0, 122.0), (4.0, 146.0), (18.0, 156.0), (21.0, TOP), (BACK, TOP)]
n = len(SP)
for s in (-1, 1):                                        # the side panels: art outside, yellow edging
    m.polygon([(s * HW, y, z) for z, y in SP], SIDE, normal=(s, 0, 0))
    m.polygon([(s * IN, y, z) for z, y in SP], BODY, normal=(-s, 0, 0))
    for i in range(1, n - 1):
        (z0, y0), (z1, y1) = SP[i], SP[i + 1]
        m.polygon([(s * HW, y0, z0), (s * HW, y1, z1), (s * IN, y1, z1), (s * IN, y0, z0)], EDGE, normal=(0, z0 - z1, y1 - y0))
    m.polygon([(s * HW, 0, BACK), (s * HW, TOP, BACK), (s * IN, TOP, BACK), (s * IN, 0, BACK)], EDGE, normal=(0, 0, -1))
    x = s * (HW + 0.12)
    for poly, c in (([(-34, 4), (27, 4), (27, 26), (18, 26), (18, 38), (8, 38), (8, 22), (-2, 22), (-2, 46), (-12, 46), (-12, 30), (-20, 30),
                      (-20, 54), (-34, 54)], BODY),      # the skyline
                    ([(26, 60), (26, 78), (-34, 150), (-34, 118)], EDGE), ([(14, 88), (18, 92), (-34, 172), (-34, 160)], WHITE)):
        m.polygon([(x, y, z) for z, y in poly], c, normal=(s, 0, 0))

# ---------------------------------------------------------------- the front, between the panels
FR = [(26.0, 0.0), (26.0, 8.0), (29.0, 8.0), (29.0, 84.0)]
for i in range(3):
    (z0, y0), (z1, y1) = FR[i], FR[i + 1]
    if i != 1:
        m.polygon([(-IN, y0, z0), (IN, y0, z0), (IN, y1, z1), (-IN, y1, z1)], BODY, normal=(0, 0, 1))
f = front(m, 29.0)
f.block(-15.0, 20.0, 15.0, 66.0, 0.9, METAL, inset=0.8)  # the coin door
for x in (-7.0, 7.0):
    f.rect(x - 3.2, 50.0, x + 3.2, 58.0, INNER, 0.95)
    f.rect(x - 2.4, 51.2, x + 2.4, 56.8, DUSK, 1.0)
    f.rect(x - 2.6, 36.0, x + 2.6, 41.0, INNER, 0.95)
f.rect(-1.2, 26.0, 1.2, 29.5, WHITE, 0.95)
# the screen, leaning back, the speaker panel, the marquee
B = Plane(m, (0, 104.0, 6.0), (1, 0, 0), (0, 44.0, -5.0))
B.rect(-IN, 0, IN, 44.3, BODY, 0)
sx, y0, y1 = 25.0, 3.4, 40.9
B.rect(-sx - 1.6, y0 - 1.6, sx + 1.6, y1 + 1.6, INNER, 0.05)
B.rect(-sx, 17.0, sx, y1, DUSK, 0.1)
B.rect(-sx, 29.0, sx, y1, NIGHT, 0.12)
B.rect(-sx, y0, sx, 17.0, STREET, 0.1)
B.poly([(-sx, 17), (sx, 17), (sx, 33), (17, 33), (17, 27), (10, 27), (10, 36), (2, 36), (2, 25), (-6, 25), (-6, 34), (-15, 34), (-15, 28), (-sx, 28)],
       BODY, 0.14)
for x, y in ((12.5, 31), (4.5, 32), (-12.5, 30.5), (-9, 29), (19.5, 29.5)):
    B.rect(x, y, x + 1.6, y + 1.8, EDGE, 0.16)
B.rect(-sx, 9.6, sx, 10.3, WHITE, 0.12)
for x, y, c, d in ((-14.0, 6.5, SIDE, 1), (-6.5, 9.0, DECK, 1), (4.5, 7.0, BODY, -1), (11.5, 9.5, GREEN, -1), (18.5, 6.0, BODY, -1)):
    B.rect(x - 1.6, y, x + 1.6, y + 5.0, INNER, 0.18)    # legs, shirt, head, the arm that throws the punch
    B.rect(x - 2.0, y + 5.0, x + 2.0, y + 10.5, c, 0.2)
    B.rect(x - 1.2, y + 10.5, x + 1.2, y + 13.5, SKIN, 0.2)
    a, b = sorted((x + d * 1.8, x + d * 4.8))
    B.rect(a, y + 8.0, b, y + 9.6, SKIN, 0.22)
for i, c in enumerate((SIDE, DECK, GREEN, EDGE)):        # the health bars
    x = -23.6 + i * 12.0
    B.rect(x, 37.8, x + 10.6, 39.8, WHITE, 0.2)
    B.rect(x + 0.4, 38.2, x + (9.8, 6.5, 8.4, 4.0)[i], 39.4, c, 0.22)
m.polygon([(-IN, 147.8, 1.0), (IN, 147.8, 1.0), (IN, 156.0, 17.0), (-IN, 156.0, 17.0)], BODY, normal=(0, -1, 0.5))
M = Plane(m, (0, 156.0, 17.0), (1, 0, 0), (0, 22.0, 3.0))
M.rect(-IN, 0, IN, 22.2, EDGE, 0)
M.rect(-IN + 1.4, 1.4, IN - 1.4, 20.8, SIDE, 0.05)
M.poly([(-26, 3), (-14, 6), (-9, 2.5), (-3, 6.5), (4, 2.5), (9, 6.5), (16, 3), (26, 5), (22, 11), (27, 18), (14, 16), (8, 20), (2, 16.5),
        (-5, 20), (-10, 16), (-20, 19), (-22, 12)], EDGE, 0.1)                                                  # a comic-strip burst
M.poly([(-14, 7.5), (14, 7.5), (16, 11.2), (12, 14.8), (-12, 14.8), (-16, 11.2)], SIDE, 0.15)
m.polygon([(-IN, TOP, BACK), (IN, TOP, BACK), (IN, TOP, 20.0), (-IN, TOP, 20.0)], BODY, normal=(0, 1, 0))

# ---------------------------------------------------------------- the deck
D = Plane(m, (0, 91.0, 50.0), (1, 0, 0), (0, 13.0, -44.0))
dl = (13.0 ** 2 + 44.0 ** 2) ** 0.5
o = [(-41, 0), (41, 0), (50, 9), (50, 24), (36, dl), (-36, dl), (-50, 24), (-50, 9)]
D.raise_(o, 1.2, EDGE, base=-1.2, top=DECK, skip=(4,))
D.raise_(o, 6.6, BODY, base=-7.8, top=False, skip=(4,))
D.rect(-45, 3.2, 45, 4.4, EDGE, 0.05)
for x, c in ((-39.0, SIDE), (-13.5, DECK), (11.5, GREEN), (36.0, EDGE)):
    if c is DECK:                                        # blue on blue: a white patch under player 2
        D.disc(x, 15.5, 5.2, WHITE, 0.05, seg=8)
    D.disc(x - 1.5 if c is not DECK else x, 15.5, 3.4, INNER, 0.08, seg=8)
    X = x - 1.5 if c is not DECK else x
    D.stud(X, 15.5, 0.8, 6.0, METAL, seg=4, top=False)
    D.raise_([(X + 2.4 * k[0], 15.5 + 2.4 * k[1]) for k in ((1, 0), (0.5, 0.87), (-0.5, 0.87), (-1, 0), (-0.5, -0.87), (0.5, -0.87))],
             3.6, c, base=5.4, inset=0.9)
    for i, (dx, db) in enumerate(((5.6, 1.6), (9.8, 3.4), (7.8, 6.8))):
        D.disc(X + dx, 13.4 + db, 1.75, WHITE if c is DECK else c, 0.1, seg=6)
for x in (-4.5, 0.0, 4.5):
    D.disc(x - 0.5, 34.0, 1.4, WHITE, 0.08, seg=6)

# ---------------------------------------------------------------- the back, the board's compartment and hatch (as in console_arcade.py)
bk = back(m, BACK)
OX, OY0, OY1, CZ = 16.0, 44.0, 56.0, -7.0
bk.sheet([(-IN, 0), (IN, 0), (IN, TOP), (-IN, TOP)], [(-OX, OY0, OX, OY1)], BODY)
for y in (96.0, 104.0, 112.0, 120.0):
    bk.rect(-14.0, y, 14.0, y + 2.4, INNER, 0.1)
for q, c, nr in (([(-OX, OY1, BACK), (OX, OY1, BACK), (OX, OY1, CZ), (-OX, OY1, CZ)], INNER, (0, -1, 0)),
                 ([(-OX, OY0, BACK), (-OX, OY1, BACK), (-OX, OY1, CZ), (-OX, OY0, CZ)], INNER, (1, 0, 0)),
                 ([(OX, OY0, BACK), (OX, OY1, BACK), (OX, OY1, CZ), (OX, OY0, CZ)], INNER, (-1, 0, 0)),
                 ([(-OX, OY0, CZ), (OX, OY0, CZ), (OX, OY1, CZ), (-OX, OY1, CZ)], INNER, (0, 0, -1)),
                 ([(-OX, OY0, BACK), (OX, OY0, BACK), (OX, OY0, CZ), (-OX, OY0, CZ)], WOOD, (0, 1, 0))):
    m.polygon(q, c, normal=nr)
m.box(-6.5, OY0, CZ - 0.9, 6.5, 44.78, CZ, WHITE, faces={'bottom': None, 'front': None})
m.box(-6.5, 45.12, CZ - 0.9, 6.5, 46.0, CZ, WHITE, faces={'front': None})
with m.part('hatch'):
    m.box(-17.5, 43.0, BACK - 0.8, 17.5, 57.0, BACK, METAL)
    h = back(m, BACK - 0.8)
    for y in (48.5, 50.5, 52.5):
        h.rect(-12.0, y, 12.0, y + 0.8, INNER, 0.05)
    h.rect(-1.2, 54.4, 1.2, 56.0, WHITE, 0.05)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print(save_system('openbor', [148, 24], [((0, 44.95, -52.5), (-90, 0, 0)), ((0, 44.95, -7.05), (-90, 0, 0))],
                      parts={'hatch': {'hinge': {'pivot': [0, 43.0, -37.8], 'axis': [1, 0, 0], 'angle': -90}}},
                      steps=[{'time': 0.35, 'open': ['hatch']}, {'time': 0.8, 'media': [0, 1]}, {'time': 0.35, 'close': ['hatch']}]))
