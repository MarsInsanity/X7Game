# SPDX-License-Identifier: GPL-3.0-or-later
"""NES Game Pak (North American and European): the grey cartridge, 12.0 x 13.4 x
1.7 cm, standing upright, label (the game's picture) to +Z, connector end at
y = 0.

Measured from photos: the front from a straight-on one (Wikimedia Commons,
NES-Cartridge.jpg), the back from a photo of a three-screw Game Pak, the
thickness, the top edge and the chamfers from a stack of them seen from above.
- Outline: the bottom 2.46 cm is narrower (10.63 cm).
- Front, from the left: a plain margin; the grip, a strip 2.6 cm wide from top
  to bottom: the finger recess (0.5 cm deep, open at the top), twenty ribs, a
  plain panel; then the tall label, 5.56 x 9.1 cm. It starts at the top edge
  and folds over it: the title strip on the top, 0.7 cm deep. Under the label
  the arrow that points to the connector.
- Top: a clip slot near each corner.
- Back: its side and top edges are chamfered; the same finger recess behind the
  front one, the three screws, the dark caution sticker, the moulded panel on
  the narrow part. No text or logos.

The picture area is the front of the label only: label scans have exactly its
shape (0.611). The title strip carries on the colours of the picture's top
edge.

Insertion (front-loading NES): the console turns this model label up and
slides it in connector first, then presses it down."""
import math
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

# Game Pak grey, a little warm. These greys are picked to keep the same tint
# beside each other after the console has shaded them and rounded them to
# RGB565, on the carousel, in the list views and in the launch alike.
SHELL = (165, 154, 165)
BACK = (156, 150, 156)        # the same grey on the back, and a shade darker there:
BACK_DULL = (140, 134, 140)   # the recess's floor, the moulded panel
LIT = (173, 166, 173)         # the lit lip under the finger recess
DULL = (148, 138, 148)        # a shade darker: the front recess's floor, the arrow
GROOVE = (132, 130, 132)      # the gaps between the ribs, the grip's left edge
LINE = (123, 117, 123)        # the grip's right edge, the recesses' gaps, the clip slots
SHADE = (57, 53, 57)          # the shadow in the front recess, the clip slots' openings
STICK = (90, 73, 82)          # the caution sticker
HOLE = (33, 28, 33)           # screw holes
SLOT = (16, 16, 18)           # the open connector end
PCB = (32, 112, 56)
GOLD = (216, 176, 64)
LABEL = (36, 36, 40)          # the label when there is no picture

W2, H = 6.0, 13.4             # half width, height
NW, NH = 5.315, 2.46          # the narrow bottom part: half width, height
ZF, ZB = 0.85, -0.85          # front, back
CB, ZC = 0.46, -0.47          # the back edges' chamfer: how far in, where it starts
XL, XR = -4.14, -1.52         # the grip strip
RY, RC = 11.65, 0.18          # bottom of the finger recesses, its corners
ZRF, ZRB = 0.35, -0.30        # their floors
LX0, LX1, LY0 = -1.16, 4.40, 4.32   # the label
LZ = 0.13                     # the title strip's back edge
LC = 0.22                     # the label's corner radius
D = 0.02                      # how far decals stand off

m = Model('nes', 'media', shell=[SHELL, BACK, BACK_DULL, LIT, DULL, GROOVE, LINE, SHADE])


def face(pts, color, normal):
    m.polygon(pts, color, normal=normal)


def front(pts, color, z=ZF + D):
    face([(x, y, z) for x, y in pts], color, (0, 0, 1))


def back(pts, color, z=ZB - D):
    face([(x, y, z) for x, y in pts], color, (0, 0, -1))


def rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


# the recesses' rim, from the label's side down and round to the other
RIM = [(XR, RY + RC), (XR - RC, RY), (XL + RC, RY), (XL, RY + RC)]

# ---------------------------------------------------------------- shell
front([(-NW, 0), (NW, 0), (NW, NH), (W2, NH), (W2, H), (XR, H)] + RIM + [(XL, H), (-W2, H), (-W2, NH), (-NW, NH)], SHELL, ZF)
BX, BY = W2 - CB, H - CB      # the back face, inside the chamfers
back([(-NW, 0), (NW, 0), (NW, NH), (BX, NH), (BX, BY), (XR, BY)] + RIM + [(XL, BY), (-BX, BY), (-BX, NH), (-NW, NH)], BACK, ZB)
face([(x, H, z) for x, z in [(-W2, ZF), (XL, ZF), (XL, ZRF), (XR, ZRF), (XR, ZF), (W2, ZF),
                             (W2, ZC), (XR, ZC), (XR, ZRB), (XL, ZRB), (XL, ZC), (-W2, ZC)]], SHELL, (0, 1, 0))
for s in (-1, 1):
    # the body's side, its chamfer, the step to the narrow part, the narrow part's side
    face([(s * W2, NH, ZF), (s * W2, NH, ZC), (s * W2, H, ZC), (s * W2, H, ZF)], SHELL, (s, 0, 0))
    face([(s * W2, NH, ZC), (s * BX, NH, ZB), (s * BX, BY, ZB), (s * W2, H, ZC)], BACK, (s, 0, -1))
    face([(s * NW, NH, ZF), (s * W2, NH, ZF), (s * W2, NH, ZC), (s * BX, NH, ZB), (s * NW, NH, ZB)], SHELL, (0, -1, 0))
    face([(s * NW, 0, ZF), (s * NW, 0, ZB), (s * NW, NH, ZB), (s * NW, NH, ZF)], SHELL, (s, 0, 0))
# the top chamfer, either side of the finger recess
face([(W2, H, ZC), (XR, H, ZC), (XR, BY, ZB), (BX, BY, ZB)], BACK, (0, 1, -1))
face([(-W2, H, ZC), (XL, H, ZC), (XL, BY, ZB), (-BX, BY, ZB)], BACK, (0, 1, -1))

# ---------------------------------------------------------------- finger recesses
front(rect(XL, RY, XR, H), DULL, ZRF)
back(rect(XL, RY, XR, H), BACK_DULL, ZRB)
for (xa, ya), (xb, yb), n in zip(RIM, RIM[1:], ((-1, 1, 0), (0, 1, 0), (1, 1, 0))):
    face([(xa, ya, ZF), (xb, yb, ZF), (xb, yb, ZRF), (xa, ya, ZRF)], SHELL, n)
    face([(xa, ya, ZB), (xb, yb, ZB), (xb, yb, ZRB), (xa, ya, ZRB)], SHELL, n)
for x, n in ((XL, 1), (XR, -1)):
    face([(x, RY + RC, ZF), (x, H, ZF), (x, H, ZRF), (x, RY + RC, ZRF)], SHELL, (n, 0, 0))
    face([(x, RY + RC, ZRB), (x, H, ZRB), (x, H, ZC), (x, BY, ZB), (x, RY + RC, ZB)], SHELL, (n, 0, 0))
RIB, PITCH = 0.265, 0.5035    # a rib's height, rib to rib
XS = XR - 0.28                # the shadow beside the label's side of the front recess
front(rect(XS, RY, XR, H), SHADE, ZRF + D)
front(RIM + [(XL, RY + RC - 0.18), (XL + RC - 0.05, RY - 0.13), (XR - RC + 0.05, RY - 0.13), (XR, RY + RC - 0.18)], LIT)
for i in range(3):            # the ribs go on in the recesses
    y = 13.05 - i * 0.49
    front(rect(XL, y - 0.24, XS, y), LINE, ZRF + D)
    back(rect(XL, y - 0.24, XR, y), LINE, ZRB - D)

# ---------------------------------------------------------------- front
EW = 0.13                     # the width of the grip's edge lines
for i in range(20):           # the gap under each rib
    y = 11.42 - i * PITCH - RIB
    front(rect(XL + EW, y - (PITCH - RIB), XR - EW, y), GROOVE)
for x, d in ((XL + EW, 0.18), (XR - EW, -0.18)):   # the plain panel's rounded corners, under the last gap
    front([(x, 1.35), (x + d, 1.35), (x, 1.17)], GROOVE)
front(rect(XL, 0, XL + EW, RY - 0.13), GROOVE)     # the grip's edges, down to the bottom
front(rect(XR - EW, 0, XR, RY - 0.13), LINE)
front([(-0.48, 3.46), (0.54, 3.46), (0.03, 2.60)], DULL)
ZL, YL = ZF + D, H + D        # the label's front and top meet at the edge


def corner(cx, cy, a0):
    return [(cx + LC * math.cos(math.radians(a0 + 45 * k)), cy + LC * math.sin(math.radians(a0 + 45 * k))) for k in range(3)]


m.image_xy(LX0, LY0, LX1, YL, ZL, fallback=LABEL, lift=0.0,
           outline=corner(LX0 + LC, LY0 + LC, 180) + corner(LX1 - LC, LY0 + LC, 270) + [(LX1, YL), (LX0, YL)])
# the title strip: the picture's topmost rows, drawn out over the edge
V = (ZL - LZ) / 0.02          # the strip shows this share of the picture's height
m.image_polygon([(LX0, YL, ZL), (LX1, YL, ZL)] + [(x, YL, z) for x, z in corner(LX1 - LC, LZ + LC, 270)[::-1] + corner(LX0 + LC, LZ + LC, 180)[::-1]],
                ((LX0, YL, ZL - V), (LX1, YL, ZL - V), (LX0, YL, ZL)), normal=(0, 1, 0))
for s in (-1, 1):             # the clip slots
    a, b = sorted((s * 4.84, s * 5.66))
    front(rect(a, H - 0.18, b, H), LINE)
    a, b = sorted((s * 4.93, s * 5.55))
    face([(a, H + D, 0.59), (b, H + D, 0.59), (b, H + D, 0.25), (a, H + D, 0.25)], SHADE, (0, 1, 0))

# ---------------------------------------------------------------- back
back(rect(-4.0, 3.68, 4.0, 6.81), STICK)
back(rect(-2.6, 0.95, 2.6, 2.52), BACK_DULL)
for x, y in ((0, 7.43), (-5.2, 3.26), (5.2, 3.26)):
    r = 0.26
    back([(x + r, y), (x + r / 2, y + r * 0.866), (x - r / 2, y + r * 0.866),
          (x - r, y), (x - r / 2, y - r * 0.866), (x + r / 2, y - r * 0.866)], HOLE)

# ---------------------------------------------------------------- connector end
face([(-NW, 0.012, ZF), (NW, 0.012, ZF), (NW, 0.012, ZB), (-NW, 0.012, ZB)], SHELL, (0, -1, 0))
face([(-5.05, 0.008, 0.55), (5.05, 0.008, 0.55), (5.05, 0.008, -0.55), (-5.05, 0.008, -0.55)], SLOT, (0, -1, 0))
face([(-4.75, 0.004, 0.16), (4.75, 0.004, 0.16), (4.75, 0.004, -0.16), (-4.75, 0.004, -0.16)], GOLD, (0, -1, 0))
face([(-4.75, 0.0, 0.08), (4.75, 0.0, 0.08), (4.75, 0.0, -0.08), (-4.75, 0.0, -0.08)], PCB, (0, -1, 0))

print(m.stats())
print(m.save())
