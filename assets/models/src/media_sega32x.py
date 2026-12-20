# SPDX-License-Identifier: GPL-3.0-or-later
"""Sega 32X cartridge: black, standing upright, connector edge at y = 0,
label (the game's picture) to +Z.

About the Genesis cartridge's size (10.88 x 6.98 x 1.86 cm; Sega Retro:
"similar dimensions, different shape"), with its own shape, measured from
photos of Doom and Cosmic Carnage (front) and a back:
- A landscape label high on the front, 7.3 x 3.85 cm, in a window recess:
  the yellow side bar of every 32X label on its left (no text: the models
  carry no text or logos), the game's picture beside it.
- Under the label the window ends in a curved lower edge (lowest in the
  middle), its floor sloping up to the face: the lit "smile".
- Below that, a band across the front set back a little, a crease above
  it, with six short vertical ribs; then a bottom lip at the face again.
- Rounded shoulders down the sides, the top edge rounded.
- On the back: two screws, the recessed sticker panel, the crease under
  the rolled top, and the rails (the back narrowed) on the lower 4 cm.
- The open connector end, the board edge with its contacts inside.

Insertion: the cartridge goes straight down into the 32X's top slot. It
seats 2.5 cm deep: the ribbed band is inside, the label shows.
"""
import math
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

SHELL = (52, 52, 58)          # black plastic
EDGE = (74, 74, 82)           # the rounded top edge, catches the light
RIB = (18, 18, 22)            # the ribs and creases (grooves)
YELLOW = (246, 196, 30)       # the label's 32X side bar
SLOT = (10, 10, 12)           # the open connector end
PCB = (40, 110, 60)           # circuit board edge
GOLD = (214, 172, 64)         # contacts
STICK = (66, 66, 72)          # back sticker panel
SCREW = (120, 120, 126)       # screw heads
LABEL = (226, 224, 214)       # label paper (picture fallback)

W2, H = 5.44, 6.98            # half width, height
ZF, ZB = 0.9275, -0.9275      # front face, back face
XF = 4.0                      # flat front: x = -XF..XF
ZS = -0.13                    # where the shoulders reach the sides
ARC = 3                       # segments per shoulder
BEV = 0.14                    # top edge bevel
YR = 4.0                      # top of the back rails
XR, ZL = 4.845, -0.5255       # rails: back narrowed to x = -XR..XR, ledges at z = ZL

LIP, BAND = 0.64, 1.77        # bottom lip top, band top (the crease)
BD = 0.08                     # the band is set back this much
WX, WY0, WY1, WYC = 3.85, 2.45, 6.70, 1.98   # window: half width, side bottom, top, lowest point
WD = 0.12                     # window depth
LX, LY0, LY1 = 3.65, 2.68, 6.53   # label
YB = 0.94                     # yellow bar width
ZW = ZF - WD                  # window floor (the label)

m = Model('sega32x', 'media', shell=[SHELL, EDGE])


def face(pts, col, n):
    return m.polygon(pts, col, normal=n)


def profile(o=0.0, rails=False):
    """the cross-section (x, z), inset by o: back, right shoulder (a quarter
    ellipse), flat front, left shoulder; with the back narrowed to the rails"""
    rx, rz = W2 - XF - o, ZF - ZS - o
    arc_r = [(XF + rx * math.cos(t), ZS + rz * math.sin(t))
             for t in [math.pi / 2 * k / ARC for k in range(ARC + 1)]]
    arc_l = [(-x, z) for x, z in reversed(arc_r)]
    xs = arc_r[0][0]
    if rails:
        return [(-XR, ZB), (XR, ZB), (XR, ZL), (xs, ZL)] + arc_r + arc_l + [(-xs, ZL), (-XR, ZL)]
    return [(-xs, ZB + o), (xs, ZB + o)] + arc_r + arc_l


def flat(za, zb, z):
    return abs(za - z) < 1e-6 and abs(zb - z) < 1e-6


def walls(pts, y0, y1, col):
    """the sides of an extruded cross-section, leaving out the flat front and
    the flat back (built with their own details)"""
    n = len(pts)
    for i in range(n):
        (xa, za), (xb, zb) = pts[i], pts[(i + 1) % n]
        if flat(za, zb, ZF) or flat(za, zb, ZB):
            continue
        nx, nz = zb - za, -(xb - xa)
        if nx * (xa + xb) + nz * (za + zb) < 0:
            nx, nz = -nx, -nz
        face([(xa, y0, za), (xb, y0, zb), (xb, y1, zb), (xa, y1, za)], col, (nx, 0, nz))


# ---------------------------------------------------------------- the body
low, full = profile(rails=True), profile()
walls(low, 0.0, YR, SHELL)
walls(full, YR, H - BEV, SHELL)
for s in (1, -1):              # the overhang over each rail's ledge, facing down
    face([(s * XR, YR, ZB), (s * W2, YR, ZB), (s * W2, YR, ZL), (s * XR, YR, ZL)], SHELL, (0, -1, 0))
top = profile(BEV)
for i in range(len(full)):
    (xa, za), (xb, zb) = full[i], full[(i + 1) % len(full)]
    (xc, zc), (xd, zd) = top[(i + 1) % len(top)], top[i]
    face([(xa, H - BEV, za), (xb, H - BEV, zb), (xc, H, zc), (xd, H, zd)], EDGE, ((xa + xb) / 2, 0.6, (za + zb) / 2))
face([(x, H, z) for x, z in top], SHELL, (0, 1, 0))

# ---------------------------------------------------------------- front: lip, ribbed band, crease
YT = H - BEV
ZBD = ZF - BD
face([(-XF, 0, ZF), (XF, 0, ZF), (XF, LIP, ZF), (-XF, LIP, ZF)], SHELL, (0, 0, 1))
face([(-XF, LIP, ZBD), (XF, LIP, ZBD), (XF, BAND, ZBD), (-XF, BAND, ZBD)], SHELL, (0, 0, 1))
face([(-XF, LIP, ZBD), (XF, LIP, ZBD), (XF, LIP, ZF), (-XF, LIP, ZF)], EDGE, (0, 1, 0))      # the lip's top, lit
face([(-XF, BAND, ZBD), (XF, BAND, ZBD), (XF, BAND, ZF), (-XF, BAND, ZF)], RIB, (0, -1, 0))  # the crease, in shadow
for s in (1, -1):
    face([(s * XF, LIP, ZBD), (s * XF, BAND, ZBD), (s * XF, BAND, ZF), (s * XF, LIP, ZF)], SHELL, (-s, 0, 0))
RW, RY0, RY1 = 0.09, 0.86, 1.40   # the six ribs
for xc in (-2.73, -1.64, -0.55, 0.55, 1.64, 2.73):
    face([(xc - RW / 2, RY0, ZBD + 0.004), (xc + RW / 2, RY0, ZBD + 0.004),
          (xc + RW / 2, RY1, ZBD + 0.004), (xc - RW / 2, RY1, ZBD + 0.004)], RIB, (0, 0, 1))

# ---------------------------------------------------------------- front: the label window
N = 8                          # segments along the curved lower edge
arc = [(-WX + 2 * WX * k / N, WYC + (WY0 - WYC) * ((-WX + 2 * WX * k / N) / WX) ** 2) for k in range(N + 1)]
face([(-XF, BAND, ZF), (XF, BAND, ZF), (XF, WY0, ZF)] + [(x, y, ZF) for x, y in reversed(arc)] + [(-XF, WY0, ZF)],
     SHELL, (0, 0, 1))
for s in (1, -1):
    face([(s * WX, WY0, ZF), (s * XF, WY0, ZF), (s * XF, WY1, ZF), (s * WX, WY1, ZF)], SHELL, (0, 0, 1))
face([(-XF, WY1, ZF), (XF, WY1, ZF), (XF, YT, ZF), (-XF, YT, ZF)], SHELL, (0, 0, 1))
# window walls (top, sides) facing in, and the sloping floor under the label (the smile)
face([(-WX, WY1, ZW), (WX, WY1, ZW), (WX, WY1, ZF), (-WX, WY1, ZF)], SHELL, (0, -1, 0))
for s in (1, -1):
    face([(s * WX, WY0, ZF), (s * WX, WY1, ZF), (s * WX, WY1, ZW), (s * WX, LY0, ZW)], SHELL, (-s, 0, 0))
for (xa, ya), (xb, yb) in zip(arc, arc[1:]):
    face([(xa, ya, ZF), (xb, yb, ZF), (xb, LY0, ZW), (xa, LY0, ZW)], EDGE, (0, 0.5, 1))   # lit, as in the photos
# the window floor around the label, the yellow bar, the picture
face([(-WX, LY0, ZW), (-LX, LY0, ZW), (-LX, WY1, ZW), (-WX, WY1, ZW)], SHELL, (0, 0, 1))
face([(LX, LY0, ZW), (WX, LY0, ZW), (WX, WY1, ZW), (LX, WY1, ZW)], SHELL, (0, 0, 1))
face([(-LX, LY1, ZW), (LX, LY1, ZW), (LX, WY1, ZW), (-LX, WY1, ZW)], SHELL, (0, 0, 1))
face([(-LX, LY0, ZW), (-LX + YB, LY0, ZW), (-LX + YB, LY1, ZW), (-LX, LY1, ZW)], YELLOW, (0, 0, 1))
m.image_xy(-LX + YB, LY0, LX, LY1, ZW, fallback=LABEL, lift=0.0)

# ---------------------------------------------------------------- back: screws, sticker panel, crease
face([(-XR, 0, ZB), (XR, 0, ZB), (XR, YR, ZB), (W2, YR, ZB), (W2, YT, ZB), (-W2, YT, ZB), (-W2, YR, ZB), (-XR, YR, ZB)],
     SHELL, (0, 0, -1))
BZ = ZB - 0.004
face([(-3.6, 0.9, BZ), (3.6, 0.9, BZ), (3.6, 3.5, BZ), (-3.6, 3.5, BZ)], STICK, (0, 0, -1))
face([(-W2 + 0.3, 6.18, BZ), (W2 - 0.3, 6.18, BZ), (W2 - 0.3, 6.24, BZ), (-W2 + 0.3, 6.24, BZ)], RIB, (0, 0, -1))
for xc in (-3.45, 3.45):       # screw heads (hexagons)
    face([(xc + 0.26 * math.cos(math.pi / 3 * k), 3.95 + 0.26 * math.sin(math.pi / 3 * k), BZ) for k in range(6)],
         SCREW, (0, 0, -1))

# ---------------------------------------------------------------- the open connector end
face([(x, 0.012, z) for x, z in low], SHELL, (0, -1, 0))
OX, OZ0, OZ1 = 4.6, -0.80, 0.73
face([(-OX, 0.008, OZ0), (OX, 0.008, OZ0), (OX, 0.008, OZ1), (-OX, 0.008, OZ1)], SLOT, (0, -1, 0))
PX, PZ0, PZ1 = 4.3, -0.13, 0.03
face([(-PX, 0.004, PZ0), (PX, 0.004, PZ0), (PX, 0.004, PZ1), (-PX, 0.004, PZ1)], PCB, (0, -1, 0))
for z0, z1 in ((PZ1 - 0.03, PZ1), (PZ0, PZ0 + 0.03)):
    face([(-PX + 0.1, 0.0, z0), (PX - 0.1, 0.0, z0), (PX - 0.1, 0.0, z1), (-PX + 0.1, 0.0, z1)], GOLD, (0, -1, 0))

print(m.stats())
print(m.save())
