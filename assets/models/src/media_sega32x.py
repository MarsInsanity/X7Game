# SPDX-License-Identifier: GPL-3.0-or-later
"""Sega 32X cartridge: black, standing upright, connector edge at y = 0,
label (the game's picture) to +Z.

About the Genesis cartridge's size (10.88 x 6.98 x 1.86 cm; Sega Retro:
"similar dimensions, different shape"), sculpted after photos of Doom and
Cosmic Carnage (front) and a back:
- A raised central housing, 8.5 cm wide, holding the label: the full height
  of the front, its top edge chamfered.
- Side wings, 1.2 cm wide, set back a little from the housing,
  curving round to the sides, their tops a little lower and rounded off at
  the outer corners. On each an angled groove: from near the top outer
  corner slanting in, straight down, then curving out to the bottom corner.
- The label window: square at the top with small rounded corners, its
  bottom one broad curve down from corner to corner. The landscape label in
  its upper part, its corners rounded (the yellow side bar of every 32X
  label on its left, no text: the models carry no text or logos), and under
  it the lit lip, the floor sloping up to the face along the curve.
- Below the window a crease across the housing, the band of six short
  ribs set back a little, and the bottom lip.
- On the back: two screws, the sticker panel, the crease under the rolled
  top, and the rails (the back narrowed) on the lower 4 cm.
- The open connector end, the board edge with its contacts inside.

Insertion: the cartridge goes straight down into the 32X's top slot. It
seats 2.5 cm deep: the ribbed band and the lip under the label are inside,
the label shows.
"""
import math
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

SHELL = (52, 52, 58)          # black plastic
EDGE = (78, 78, 86)           # lit edges: the chamfer, the lip under the label, the bottom lip's top
RIB = (18, 18, 22)            # the ribs and creases (grooves)
YELLOW = (246, 196, 30)       # the label's 32X side bar
SLOT = (10, 10, 12)           # the open connector end
PCB = (40, 110, 60)           # circuit board edge
GOLD = (214, 172, 64)         # contacts
STICK = (66, 66, 72)          # back sticker panel
SCREW = (120, 120, 126)       # screw heads
LABEL = (226, 224, 214)       # label paper (picture fallback)

W2, H = 5.44, 6.98            # half width, height
ZF, ZB = 0.9275, -0.9275      # housing face, back
XH = 4.25                     # housing half width
ST = 0.10                     # the wings start this far behind the housing's face
ZS = -0.13                    # where the wings meet the sides
WARC = 4                      # segments per wing
HW, RC = H - 0.06, 0.70       # wing top; its outer corner's radius
BEV = 0.10                    # housing's top front chamfer
YR = 4.0                      # top of the back rails
XR, ZL = 4.845, -0.5255       # rails: back narrowed to x = -XR..XR, ledges at z = ZL

LIP, BAND, BD = 0.40, 1.50, 0.08   # lip top, the crease (band top), the band's set back
RY0, RY1 = 0.64, 1.20              # ribs
WX, WY1, WYB = 3.85, 6.80, 1.66    # window: half width, top, lowest point of its curved bottom
LX, LY0, LY1 = 3.65, 2.54, 6.66    # label
RT, LR = 0.25, 0.30                # window's top corner radius, the label's corner radius
WD = 0.12                          # window depth
ZW = ZF - WD                       # window floor
YB = 0.94                          # yellow bar width

m = Model('sega32x', 'media', shell=[SHELL, EDGE])


def face(pts, col, n):
    return m.polygon(pts, col, normal=n)


def hw(x):
    """the wing's top at x: flat, then rounded down at the outer corner"""
    c = W2 - RC
    x = abs(x)
    return HW if x <= c else HW - RC + math.sqrt(max(0.0, RC * RC - (x - c) ** 2))


# the right wing's cross-section, from the seam (XH, ZF - ST) round to the side (W2, ZS)
wing = [(XH + (W2 - XH) * math.sin(t), ZS + (ZF - ST - ZS) * math.cos(t))
        for t in [math.pi / 2 * k / WARC for k in range(WARC + 1)]]

# ---------------------------------------------------------------- wings, sides, rails
for s in (1, -1):
    for (xa, za), (xb, zb) in zip(wing, wing[1:]):
        n = (s * abs(zb - za), 0, abs(xb - xa))
        face([(s * xa, 0, za), (s * xb, 0, zb), (s * xb, hw(xb), zb), (s * xa, hw(xa), za)], SHELL, n)
        face([(s * xa, hw(xa), za), (s * xb, hw(xb), zb), (s * xb, hw(xb), ZB), (s * xa, hw(xa), ZB)], SHELL, (s * 0.3, 1, 0))
    face([(s * W2, 0, ZL), (s * W2, 0, ZS), (s * W2, hw(W2), ZS), (s * W2, hw(W2), ZB), (s * W2, YR, ZB), (s * W2, YR, ZL)],
         SHELL, (s, 0, 0))
    face([(s * XR, 0, ZB), (s * XR, 0, ZL), (s * XR, YR, ZL), (s * XR, YR, ZB)], SHELL, (s, 0, 0))
    face([(s * XR, 0, ZL), (s * W2, 0, ZL), (s * W2, YR, ZL), (s * XR, YR, ZL)], SHELL, (0, 0, -1))
    face([(s * XR, YR, ZB), (s * W2, YR, ZB), (s * W2, YR, ZL), (s * XR, YR, ZL)], SHELL, (0, -1, 0))
    # the housing's side: the seam step down the front, and above the wing's top
    face([(s * XH, y, z) for y, z in [(0, ZF - ST), (0, ZF), (LIP, ZF), (LIP, ZF - BD), (BAND, ZF - BD), (BAND, ZF),
                                      (H - BEV, ZF), (H, ZF - BEV), (H, ZB), (HW, ZB), (HW, ZF - ST)]],
         SHELL, (s, 0, 0))

# ---------------------------------------------------------------- housing top, back, connector end
face([(-XH, H, ZF - BEV), (XH, H, ZF - BEV), (XH, H, ZB), (-XH, H, ZB)], SHELL, (0, 1, 0))
face([(-XH, H - BEV, ZF), (XH, H - BEV, ZF), (XH, H, ZF - BEV), (-XH, H, ZF - BEV)], EDGE, (0, 1, 1))
face([(-XR, 0, ZB), (XR, 0, ZB), (XR, YR, ZB), (W2, YR, ZB)]
     + [(x, hw(x), ZB) for x, z in reversed(wing)] + [(XH, H, ZB), (-XH, H, ZB)]
     + [(-x, hw(x), ZB) for x, z in wing] + [(-W2, YR, ZB), (-XR, YR, ZB)], SHELL, (0, 0, -1))
BZ = ZB - 0.004
face([(-3.6, 0.9, BZ), (3.6, 0.9, BZ), (3.6, 3.5, BZ), (-3.6, 3.5, BZ)], STICK, (0, 0, -1))
face([(-W2 + 0.3, 6.06, BZ), (W2 - 0.3, 6.06, BZ), (W2 - 0.3, 6.12, BZ), (-W2 + 0.3, 6.12, BZ)], RIB, (0, 0, -1))
for xc in (-3.45, 3.45):       # screw heads (hexagons)
    face([(xc + 0.26 * math.cos(math.pi / 3 * k), 3.95 + 0.26 * math.sin(math.pi / 3 * k), BZ) for k in range(6)],
         SCREW, (0, 0, -1))
bottom = ([(-XR, ZB), (XR, ZB), (XR, ZL), (W2, ZL)] + list(reversed(wing)) + [(XH, ZF), (-XH, ZF)]
          + [(-x, z) for x, z in wing] + [(-W2, ZL), (-XR, ZL)])
face([(x, 0.012, z) for x, z in bottom], SHELL, (0, -1, 0))   # just inside, the opening's decals under it
OX, OZ0, OZ1 = 4.6, -0.80, 0.73
face([(-OX, 0.008, OZ0), (OX, 0.008, OZ0), (OX, 0.008, OZ1), (-OX, 0.008, OZ1)], SLOT, (0, -1, 0))
PX, PZ0, PZ1 = 4.3, -0.13, 0.03
face([(-PX, 0.004, PZ0), (PX, 0.004, PZ0), (PX, 0.004, PZ1), (-PX, 0.004, PZ1)], PCB, (0, -1, 0))
for z0, z1 in ((PZ1 - 0.03, PZ1), (PZ0, PZ0 + 0.03)):
    face([(-PX + 0.1, 0.0, z0), (PX - 0.1, 0.0, z0), (PX - 0.1, 0.0, z1), (-PX + 0.1, 0.0, z1)], GOLD, (0, -1, 0))

# ---------------------------------------------------------------- front: lip, ribbed band, crease
ZBD = ZF - BD
face([(-XH, 0, ZF), (XH, 0, ZF), (XH, LIP, ZF), (-XH, LIP, ZF)], SHELL, (0, 0, 1))
face([(-XH, LIP, ZBD), (XH, LIP, ZBD), (XH, BAND, ZBD), (-XH, BAND, ZBD)], SHELL, (0, 0, 1))
face([(-XH, LIP, ZBD), (XH, LIP, ZBD), (XH, LIP, ZF), (-XH, LIP, ZF)], EDGE, (0, 1, 0))      # the lip's top, lit
face([(-XH, BAND, ZBD), (XH, BAND, ZBD), (XH, BAND, ZF), (-XH, BAND, ZF)], RIB, (0, -1, 0))  # the crease, in shadow
for xc in (-2.74, -1.644, -0.548, 0.548, 1.644, 2.74):   # six ribs: short dark slots
    z = ZBD + 0.004
    face([(xc - 0.05, RY0, z), (xc + 0.05, RY0, z), (xc + 0.05, RY1, z), (xc - 0.05, RY1, z)], RIB, (0, 0, 1))

# the angled groove on each wing: (distance from the outer edge, height), drawn
# as a thin dark strip on the wing's facets, split where it crosses from one to the next
GROOVE = [(0.42, 6.70), (1.03, 2.89), (1.03, 1.75), (0.80, 1.30), (0.30, 0.88)]
GW = 0.05


def facet(x):
    """the right wing's facet under x: (index, z at x, outward normal in x, z)"""
    for i, ((xa, za), (xb, zb)) in enumerate(zip(wing, wing[1:])):
        if x <= xb + 1e-9 or i == len(wing) - 2:
            k = (zb - za) / (xb - xa)
            n = math.hypot(k, 1.0)
            return i, za + k * (x - xa), (-k / n, 1 / n)


cuts = [x for x, z in wing[1:-1]]
for s in (1, -1):
    pts = [(W2 - d, y) for d, y in GROOVE]
    for (xa, ya), (xb, yb) in zip(pts, pts[1:]):
        L = math.hypot(xb - xa, yb - ya)
        ox, oy = -(yb - ya) / L * GW / 2, (xb - xa) / L * GW / 2
        e = GW / 2 / L             # each run reaches half the groove's width past its ends, so the runs meet
        ts = sorted({-e, 1 + e} | {(c - xa) / (xb - xa) for c in cuts if xb != xa and min(xa, xb) < c < max(xa, xb)})
        for t0, t1 in zip(ts, ts[1:]):  # split along the run where it crosses from one facet to the next
            x0, y0 = xa + (xb - xa) * t0, ya + (yb - ya) * t0
            x1, y1 = xa + (xb - xa) * t1, ya + (yb - ya) * t1
            i = facet((x0 + x1) / 2)[0]
            (fa, za), (fb, zb) = wing[i], wing[i + 1]
            k = (zb - za) / (fb - fa)
            nx, nz = -k / math.hypot(k, 1.0), 1 / math.hypot(k, 1.0)
            q = []
            for x, y in ((x0 - ox, y0 - oy), (x1 - ox, y1 - oy), (x1 + ox, y1 + oy), (x0 + ox, y0 + oy)):
                z = za + k * (x - fa)
                q.append((s * (x + 0.008 * nx), y, z + 0.008 * nz))
            face(q, RIB, (s * nx, 0, nz))

# ---------------------------------------------------------------- front: the label window
# its right half outline, from the bottom middle round to the top middle
ct = (WX - RT, WY1 - RT)
R = ([(WX * math.cos(a), WYB + (LY0 - WYB) * (1 - math.sin(a))) for a in [math.pi / 2 * k / 4 for k in (4, 3, 2, 1, 0)]]
     + [(WX, WY1 - RT)]
     + [(ct[0] + RT * math.cos(a), ct[1] + RT * math.sin(a)) for a in (math.pi / 4, math.pi / 2)]
     + [(0.0, WY1)])
mir = lambda pts: [(-x, y) for x, y in pts]
for s, half in ((1, R), (-1, mir(R))):    # the housing's face around it
    face([(0, BAND, ZF), (s * XH, BAND, ZF), (s * XH, H - BEV, ZF), (0, H - BEV, ZF)]
         + [(x, y, ZF) for x, y in reversed(half)], SHELL, (0, 0, 1))
# the lip under the label: the floor sloping up to the face along the curve
chin = list(reversed(mir(R[:5]))) + R[1:5]
for (xa, ya), (xb, yb) in zip(chin, chin[1:]):
    face([(xa, ya, ZF), (xb, yb, ZF), (xb, LY0, ZW), (xa, LY0, ZW)], EDGE, (0, 0.5, 1))
# the walls of the upper part, facing in
top = R[4:] + list(reversed(mir(R[4:-1])))
cy = (LY0 + WY1) / 2
for (xa, ya), (xb, yb) in zip(top, top[1:]):
    mx, my = (xa + xb) / 2, (ya + yb) / 2
    face([(xa, ya, ZF), (xb, yb, ZF), (xb, yb, ZW), (xa, ya, ZW)], SHELL, (-mx, cy - my, 0))
# the floor, the yellow bar and the picture
face([(x, y, ZW) for x, y in [(-WX, LY0), (WX, LY0)] + R[5:8] + list(reversed(mir(R[5:8])))], SHELL, (0, 0, 1))
ZL0 = ZW + 0.004
def corner(cx, cy, a0):
    return [(cx + LR * math.cos(math.radians(a0 + 45 * k)), cy + LR * math.sin(math.radians(a0 + 45 * k))) for k in range(3)]


XY = -LX + YB                  # where the yellow bar meets the picture
face([(x, y, ZL0) for x, y in [(XY, LY0), (XY, LY1)] + corner(-LX + LR, LY1 - LR, 90) + corner(-LX + LR, LY0 + LR, 180)],
     YELLOW, (0, 0, 1))
m.image_xy(XY, LY0, LX, LY1, ZL0, fallback=LABEL, lift=0.0,
           outline=[(XY, LY0)] + corner(LX - LR, LY0 + LR, 270) + corner(LX - LR, LY1 - LR, 0) + [(XY, LY1)])

print(m.stats())
print(m.save())
