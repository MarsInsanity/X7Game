# SPDX-License-Identifier: GPL-3.0-or-later
"""Vectrex cartridge (GCE / Milton Bradley, 1982), standing upright, label
to +Z, its connector end UP (y = 6.5) and its grip end at y = 0.

Why the connector end is up: on a Vectrex cartridge the label reads
upright with its top towards the connector (Commons: VectrexModule.JPG,
four cartridges label up, connector parts at the top; Starhawk_cart.jpg).
So the picture is upright when the cartridge stands like this.

Shape (Commons photos above and Vectrex_Starhawk_cartridge.jpg, the slot
in the design patent USD276539, a cartridge protector's 2 7/8 x 15/16 x
2 7/8 in inside): a flat black box in two parts:
  * the label part, 7.0 x 4.0 x 2.3 cm (W x L x T): the label (the game's
    picture) fills its top face, a seam runs round its sides between the
    two shell halves
  * the connector part, 6.2 x 2.5 x 2.1 cm, a step lower on the label side
    ("insert to this line", with its moulded arrow pointing in), flush with
    the label part underneath. Its open end shows the board's contacts.
Total 7.0 x 6.5 x 2.3 cm.

Insertion: the connector part goes all the way into the slot in the
Vectrex's right side, the label part stays outside (label up).
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model  # noqa: E402

SHELL = (48, 48, 52)        # black plastic
EDGE = (70, 70, 76)         # the sides (lighter, so the outline reads)
SEAM = (14, 14, 16)         # the seam between the shell halves
ARROW = (62, 62, 68)        # the moulded arrow
LABEL = (184, 186, 190)     # silver label (picture fallback)
HOLE = (10, 10, 12)         # inside the open connector end
BOARD = (44, 104, 64)       # circuit board
GOLD = (206, 172, 86)       # contacts

m = Model('vectrex', 'media', shell=[SHELL, EDGE, ARROW, SEAM])

XL, YL, ZL = 3.5, 4.0, 1.15     # label part: half width, length, half thickness
XC, YC, ZC = 3.1, 6.5, 0.95     # connector part: half width, end, top (its bottom is -ZL)
CH = 0.25                        # chamfered corners at the grip end

# ---------------------------------------------------------------- label part
outline = [(-XL + CH, 0), (XL - CH, 0), (XL, CH), (XL, YL), (-XL, YL), (-XL, CH)]
SIDES = [(outline[i], outline[(i + 1) % 6]) for i in (5, 0, 1, 2, 4)]     # all but the top end
m.polygon([(x, y, -ZL) for x, y in outline], SHELL, normal=(0, 0, -1))      # the underside
# the sides, in three bands: the seam between the two shell halves in the middle
ZS0, ZS1 = -0.17, -0.07
for (xa, ya), (xb, yb) in SIDES:
    for z0, z1, col in ((-ZL, ZS0, EDGE), (ZS0, ZS1, SEAM), (ZS1, ZL, EDGE)):
        m.polygon([(xa, ya, z1), (xa, ya, z0), (xb, yb, z0), (xb, yb, z1)], col, normal=(yb - ya, xa - xb, 0))
# its top end round the connector part (flush underneath): a frame facing +y
for s in (1, -1):
    m.polygon([(s * XC, YL, -ZL), (s * XL, YL, -ZL), (s * XL, YL, ZL), (s * XC, YL, ZC)], EDGE, normal=(0, 1, 0))
m.polygon([(-XC, YL, ZC), (XC, YL, ZC), (XL, YL, ZL), (-XL, YL, ZL)], EDGE, normal=(0, 1, 0))
# the face with the label: a narrow border round the picture
LX, LY0, LY1 = 3.2, 0.3, 3.75
border = [[(-XL + CH, 0), (XL - CH, 0), (LX, LY0), (-LX, LY0)],
          [(XL - CH, 0), (XL, CH), (XL, YL), (LX, LY1), (LX, LY0)],
          [(LX, LY1), (XL, YL), (-XL, YL), (-LX, LY1)],
          [(-XL, CH), (-XL + CH, 0), (-LX, LY0), (-LX, LY1), (-XL, YL)]]
for piece in border:
    m.polygon([(x, y, ZL) for x, y in piece], SHELL, normal=(0, 0, 1))
m.image_xy(-LX, LY0, LX, LY1, ZL, fallback=LABEL, lift=0.0)

# ---------------------------------------------------------------- connector part
m.box(-XC, YL, -ZL, XC, YC, ZC, EDGE, faces={'front': SHELL, 'back': SHELL, 'top': None, 'bottom': None})
# the moulded arrow on its top, pointing in
m.polygon([(-0.7, YL + 0.6, ZC + 0.02), (0.7, YL + 0.6, ZC + 0.02), (0.0, YL + 1.5, ZC + 0.02)], ARROW,
          normal=(0, 0, 1))
# its open end: a frame round the opening, the opening's walls, the board inside
OX, OZ0, OZ1, OD = 2.7, -0.8, 0.6, 0.7
outer = [(XC, -ZL), (XC, ZC), (-XC, ZC), (-XC, -ZL)]          # (x, z)
inner = [(OX, OZ0), (OX, OZ1), (-OX, OZ1), (-OX, OZ0)]
for k in range(4):
    p, q = outer[k], outer[(k + 1) % 4]
    r, t = inner[(k + 1) % 4], inner[k]
    m.polygon([(p[0], YC, p[1]), (q[0], YC, q[1]), (r[0], YC, r[1]), (t[0], YC, t[1])], EDGE, normal=(0, 1, 0))
cx, cz = 0.0, (OZ0 + OZ1) / 2
for k in range(4):
    p, q = inner[k], inner[(k + 1) % 4]
    n = (cx - (p[0] + q[0]) / 2, 0, cz - (p[1] + q[1]) / 2)
    m.polygon([(p[0], YC, p[1]), (q[0], YC, q[1]), (q[0], YC - OD, q[1]), (p[0], YC - OD, p[1])], HOLE, normal=n)
m.polygon([(x, YC - OD, z) for x, z in inner], HOLE, normal=(0, 1, 0))
# the board's edge with its contacts
m.box(-2.45, YC - OD, -0.22, 2.45, YC - 0.12, -0.06, BOARD, faces={'bottom': None, 'front': GOLD})

print(m.stats())
print(m.save())
