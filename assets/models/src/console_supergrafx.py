# SPDX-License-Identifier: GPL-3.0-or-later
"""NEC PC Engine SuperGrafx (PI-TG4, 1989), low-poly.

NEC's size could not be found, so it is measured on Commons photos with the
HuCard as the scale (5.4 cm wide): about 31 x 25 x 6.8 cm. From
"NEC-PC-Engine-SuperGrafx-Console.jpg" (front right), "...-Back.jpg",
"PC Engine Super Grafx (4).jpg" and "(7).jpg" (from above) and "NEC PC
Engine SuperGrafx.jpg" (a card in the slot). What makes it a SuperGrafx:
  * the engine-block look: a broad ribbed spine down the middle, sloping
    down to the front and standing out past it, held by four hex bolts
  * three "cylinders" a side, each a pipe with a round cap at its end
  * the two raised boxes at the back with a screw in each corner; the left
    one has the green power switch
  * the fins along both ends, the rear connector's cover behind the spine
  * the light blue lettering down the spine (here plain blocks, no text)

The card channel is cut into the back half of the spine and open to the
rear: the card lies in it label up and slides FORWARD under the lettering,
contacts first, so its picture reads upright from the front (the photo with
a card in; 3.4 cm of it go in). Then the power switch slides to ON.
"""
import math
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402
from x7shapes import Plane, back, body, front, level, right, left, save_system, slope  # noqa: E402

BODY = (82, 82, 90)           # dark grey plastic
PIPE = (99, 99, 107)          # the pipes and caps, which catch the light
RIB = (52, 53, 58)            # grooves, seams, screws
HOLE = (16, 16, 18)           # slot, vents, ports
BLUE = (92, 168, 232)         # the lettering's blue
GREEN = (24, 176, 96)         # power switch
TRACK = (12, 104, 60)         # its track

m = Model('supergrafx', 'console')

HX = 6.7                      # half width of the spine
ZF, ZB = 12.5, -5.9           # the spine, front and back
YF, YB = 3.0, 6.5             # its top there
P = slope(m, YF, ZF, YB, ZB)  # its top: a = x, b from the front edge back
CX = 2.95                     # half width of the card channel
SB = 11.8                     # b of the slot: the channel runs from here to the back
CD = 1.1                      # its depth

# ---------------------------------------------------------------- the spine
P.sheet([(-HX, 0), (HX, 0), (HX, P.len), (CX, P.len), (CX, SB), (-CX, SB), (-CX, P.len), (-HX, P.len)], [], BODY)
front(m, ZF).rect(-HX, 0, HX, YF, BODY, 0)
front(m, ZF).rect(-HX, 1.0, HX, 1.12, RIB)
for x, f in ((HX, right), (-HX, left)):
    s = -1 if x > 0 else 1
    f(m, x).poly([(s * ZF, 0), (s * ZB, 0), (s * ZB, YB), (s * ZF, YF)], BODY)

# the channel: its walls, its floor with the finger scoop, the slot
for a, n in ((-CX, 1), (CX, -1)):
    m.polygon([P.at(a, SB, -CD), P.at(a, P.len + 0.9, -CD), P.at(a, P.len, 0), P.at(a, SB, 0)], BODY, normal=(n, 0, 0))
SX, S0 = 1.8, 14.4            # the scoop: half width, front end
P.sheet([(-CX, SB), (CX, SB), (CX, P.len + 0.9), (SX, P.len + 0.9), (SX, S0), (-SX, S0), (-SX, P.len + 0.9),
         (-CX, P.len + 0.9)], [], BODY, -CD)
m.polygon([P.at(-SX, S0, -CD), P.at(SX, S0, -CD), P.at(SX, S0 + 1.6, -CD - 0.9), P.at(-SX, S0 + 1.6, -CD - 0.9)], RIB)
m.polygon([P.at(-SX, S0 + 1.6, -CD - 0.9), P.at(SX, S0 + 1.6, -CD - 0.9), P.at(SX, P.len + 1.4, -CD - 0.9),
           P.at(-SX, P.len + 1.4, -CD - 0.9)], BODY)
for a, n in ((-SX, 1), (SX, -1)):
    m.polygon([P.at(a, S0, -CD), P.at(a, S0 + 1.6, -CD - 0.9), P.at(a, P.len + 1.4, -CD - 0.9), P.at(a, P.len + 0.9, -CD)],
              RIB, normal=(n, 0, 0))
lip = Plane(m, P.at(0, SB), (-1, 0, 0), P.n)            # the wall over the slot, facing back
lip.rect(-CX, -0.45, CX, 0, BODY, 0)
IN = 3.6                      # the dark cavity under the lettering
P.rect(-CX, SB - IN, CX, SB, HOLE, -CD)
lip.rect(-CX, -CD, CX, -0.45, HOLE, -IN)
for a in (-2.45, -2.2, 2.2, 2.45):                      # the guide ribs beside the scoop
    P.rect(a - 0.05, SB + 0.2, a + 0.05, P.len - 0.6, RIB, -CD + 0.02)

# ribs, bolts, the lettering
for a in (3.45, 4.1, 4.75, 5.4):
    for s in (-1, 1):
        P.rect(s * a - 0.12, 1.5, s * a + 0.12, 17.3, RIB)
for s in (-1, 1):
    for b in (4.4, 13.9):
        P.disc(s * 4.65, b, 0.95, RIB, 0.03)
        P.stud(s * 4.65, b, 0.7, 0.18, PIPE, skip=(0, 1, 2, 3, 4, 5, 6, 7))
        P.disc(s * 4.65, b, 0.34, HOLE, 0.2, seg=6)
P.rect(-1.95, 1.4, 1.95, 11.2, RIB)
P.rect(-1.85, 1.5, 1.85, 11.1, BODY, 0.03)
for i in range(5):
    P.rect(-1.5, 3.7 + i * 1.45, 0.3, 5.0 + i * 1.45, BLUE, 0.05)
P.rect(0.7, 4.7, 1.3, 9.9, BLUE, 0.05)
P.disc(0, 2.5, 1.4, BLUE, 0.05, ry=0.6)

# ---------------------------------------------------------------- the wings
WX, WT = 15.0, 14.2           # outer edge of the base, of the upper block
WF, WB = 10.3, -6.8           # front and back
H1 = 1.7                      # the base
W = slope(m, 2.5, 9.5, 4.7, -2.0)     # the upper surface
BX, BF = 15.4, -2.0           # the boxes: outer side, front
for s in (-1, 1):
    side = right if s > 0 else left
    q = -s
    front(m, WF).rect(min(s * HX, s * WX), 0, max(s * HX, s * WX), H1, BODY, 0)
    side(m, s * WX).rect(min(q * WF, q * BF), 0, max(q * WF, q * BF), H1, BODY, 0)
    # the chamfers from the base up to the upper surface, and that surface
    m.polygon([(s * HX, H1, WF), (s * WX, H1, WF), (s * WT, 2.5, 9.5), (s * HX, 2.5, 9.5)], BODY, normal=(0, 0.7, 0.7))
    m.polygon([(s * WX, H1, WF), (s * WX, H1, BF), (s * WT, 2.5, 9.5)], BODY, normal=(s, 0.5, 0))
    m.polygon([(s * WX, H1, BF), (s * WT, 4.7, BF), (s * WT, 2.5, 9.5)], BODY, normal=(s, 0.5, 0))
    W.rect(min(s * HX, s * WT), 0, max(s * HX, s * WT), W.len, BODY, 0)
    # the three pipes and their caps
    for z in (7.7, 4.2, 0.7):
        b = (9.5 - z) * W.len / 11.5
        for (b0, h0), (b1, h1) in (((-0.85, 0), (-0.45, 0.55)), ((-0.45, 0.55), (0.45, 0.55)), ((0.45, 0.55), (0.85, 0))):
            m.polygon([W.at(s * HX, b + b0, h0), W.at(s * 13.5, b + b0, h0), W.at(s * 13.5, b + b1, h1),
                       W.at(s * HX, b + b1, h1)], PIPE, normal=(0, 1, -(b0 + b1)))
        W.stud(s * 13.7, b, 1.45, 1.35, PIPE, base=-0.6)
        W.disc(s * 13.7, b, 1.05, RIB, 0.77)
        W.disc(s * 13.7, b, 0.88, PIPE, 0.79)
    W.rect(min(s * 8.4, s * 11.6), 9.9, max(s * 8.4, s * 11.6), 10.15, HOLE)
    W.rect(min(s * 8.4, s * 11.6), 10.35, max(s * 8.4, s * 11.6), 10.6, HOLE)
    # the box at the back: leaning front, sloping top, rounded over to the back
    prof = [(BF, 4.4), (BF - 0.15, 5.95), (-6.1, 6.75), (WB, 6.1), (WB, 0), (BF, 0)]
    caps = (False, None) if s > 0 else (None, False)
    body(m, prof, min(s * HX, s * BX), max(s * HX, s * BX), BODY, faces={4: None, 5: None}, caps=caps)
    T = Plane(m, (0, 5.95, BF - 0.15), (1, 0, 0), (0, 0.8, -3.95))
    x0, x1 = sorted((s * 7.0, s * 15.1))
    T.rect(x0, 0.25, x1, 3.85, RIB)
    T.rect(x0 + 0.1, 0.35, x1 - 0.1, 3.75, BODY, 0.03)
    for a in (x0 + 0.5, x1 - 0.5):
        for b in (0.75, 3.35):
            T.rect(a - 0.2, b - 0.2, a + 0.2, b + 0.2, RIB, 0.05)
    if s < 0:
        T.rect(-11.0, 1.4, -8.9, 2.7, TRACK, 0.05)
        with m.part('switch'):
            T.block(-10.95, 1.45, -10.05, 2.65, 0.4, GREEN, base=0.06)
    # the fins along the end
    for y in (0.7, 1.6):
        z0, z1 = -5.6, 8.6
        side(m, s * 15.45).rect(min(q * z1, q * z0), y, max(q * z1, q * z0), y + 0.2, PIPE, 0)
        x0, x1 = sorted((s * WX, s * 15.45))
        level(m, y + 0.2).rect(x0, -z1, x1, -z0, PIPE, 0)
        front(m, z1).rect(x0, y, x1, y + 0.2, PIPE, 0)
# front right: the flap of the expansion port and the controller port
F = front(m, WF)
F.rect(7.4, 0.35, 10.5, 1.5, RIB)
F.rect(7.52, 0.47, 10.38, 1.38, BODY, 0.03)
F.disc(11.9, 0.95, 0.65, HOLE)
F.disc(11.9, 0.95, 0.3, RIB, 0.03, seg=6)

# ---------------------------------------------------------------- the rear cover
KX, KB = 6.75, -12.5
cov = [(ZB, 6.3), (-7.4, 4.9), (-11.7, 4.2), (KB, 3.6), (KB, 0), (ZB, 0)]
body(m, cov, -KX, KX, BODY, faces={0: None, 4: None, 5: None})
K = Plane(m, (0, 4.9, -7.4), (-1, 0, 0), (0, 1.4, 1.5))
L = math.hypot(1.4, 1.5)
K.sheet([(-KX, 0), (KX, 0), (KX, L), (CX, L), (CX, 0.36 * L), (SX, 0.36 * L), (SX, 0.02), (-SX, 0.02),
         (-SX, 0.36 * L), (-CX, 0.36 * L), (-CX, L), (-KX, L)], [], BODY)
back(m, KB).rect(-3.4, 0.9, 3.4, 2.4, RIB)
back(m, KB).rect(-3.1, 1.1, 3.1, 2.2, HOLE, 0.03)

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    tilt = -90 + math.degrees(math.atan2(YB - YF, ZF - ZB))
    card = [(P.at(0, SB - 3.4 + d, -CD + 0.22), (tilt, 0, 0)) for d in (13.5, 0)]
    print(save_system('supergrafx', [22, 40], card, parts={'switch': {'slide': [1.05, 0, 0]}},
                      steps=[{'time': 0.9, 'media': [0, 1]}, {'time': 0.3, 'open': ['switch']}]))
