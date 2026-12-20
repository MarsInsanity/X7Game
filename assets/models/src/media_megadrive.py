# SPDX-License-Identifier: GPL-3.0-or-later
"""Sega Genesis cartridge (the US Genesis shell): black, standing upright,
connector edge at y = 0, label (the game's picture) to +Z.

Real size 10.88 x 6.98 x 1.86 cm: wider than tall. Measured from an
original shell's 3D copy (HD Retrovision's free Genesis cartridge shell
STLs, front and back halves) and checked against photos (the edge
connector's 2.54 mm contact pitch gives the same width).

Signature features:
- The front half's big rounded shoulders: a flat face 7.68 cm across, then
  a circular arc (radius 1.74 cm) down each side to the seam.
- The label in a shallow recess (0.46 mm) almost the full front, 7.6 x 6.1
  cm, 1.5 mm below the top edge and 7.5 mm above the bottom: the game's
  picture on its upper three quarters, the black grid band of a US label
  below (no logo: the models carry no text or logos).
- The flat back half, 7 mm deep, its lower 4.05 cm narrowed to rails
  (5.95 mm each side, 4 mm lower) that ride in the console's slot.
- The finger groove across the back near the top.
- The open connector end, the board edge with its contacts inside.
- The top edges rounded (a small bevel all round).

Insertion: the cartridge goes straight down into the top slot. It seats
with the rails inside the slot (4.05 cm deep), so the label's art shows
above the console and the band is inside.
"""
import math
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

SHELL = (52, 52, 58)          # black plastic (lifted a little so the shoulders read)
EDGE = (74, 74, 82)           # the rounded top edge, catches the light
BAND = (16, 16, 18)           # the label's black band
GRID = (60, 60, 66)           # its grid lines
SLOT = (10, 10, 12)           # the open connector end
PCB = (40, 110, 60)           # circuit board edge
GOLD = (214, 172, 64)         # contacts
LABEL = (226, 224, 214)       # label paper (picture fallback)

W2 = 5.44                     # half width
H = 6.98                      # height
ZF, ZB = 0.9275, -0.9275      # front face, back face (the seam is at z = -0.2285)
XF = 3.84                     # flat front: x = -XF..XF
ZC, R = -0.8125, 1.74         # shoulder arcs: centres (+-XF, ZC), radius R
PHI0 = math.acos((W2 - XF) / R)   # arc angle at the side (x = W2)
ARC = 4                       # segments per shoulder
BEV = 0.08                    # top edge bevel
YR = 4.05                     # top of the back rails
XR, ZL = 4.845, -0.5255       # rails: back narrowed to x = -XR..XR, ledges at z = ZL

# label recess and what is in it
LX, LY0, LY1 = 3.80, 0.75, 6.85
ZR = ZF - 0.046               # recess floor (the label)
LYB = 2.30                    # top of the black band: the picture is above

m = Model('megadrive', 'media', shell=[SHELL, EDGE])


def face(pts, col, n):
    return m.polygon(pts, col, normal=n)


def profile(o=0.0, rails=False):
    """the cross-section (x, z), inset by o: back, right shoulder, flat
    front, left shoulder; with the back narrowed to the rails"""
    xs = XF + (R - o) * math.cos(PHI0)
    arc_r = [(XF + (R - o) * math.cos(a), ZC + (R - o) * math.sin(a))
             for a in [PHI0 + (math.pi / 2 - PHI0) * k / ARC for k in range(ARC + 1)]]
    arc_l = [(-x, z) for x, z in reversed(arc_r)]
    if rails:
        return [(-XR, ZB), (XR, ZB), (XR, ZL), (xs, ZL)] + arc_r + arc_l + [(-xs, ZL), (-XR, ZL)]
    return [(-xs, ZB + o), (xs, ZB + o)] + arc_r + arc_l


def walls(pts, y0, y1, col):
    """the sides of an extruded cross-section, leaving out the flat front and
    the flat back (built with their recess and groove)"""
    n = len(pts)
    for i in range(n):
        (xa, za), (xb, zb) = pts[i], pts[(i + 1) % n]
        if max(abs(za - ZF), abs(zb - ZF)) < 1e-6 or max(abs(za - ZB), abs(zb - ZB)) < 1e-6:
            continue
        nx, nz = zb - za, -(xb - xa)
        mx, mz = (xa + xb) / 2, (za + zb) / 2
        if nx * mx + nz * mz < 0:
            nx, nz = -nx, -nz
        face([(xa, y0, za), (xb, y0, zb), (xb, y1, zb), (xa, y1, za)], col, (nx, 0, nz))


# ---------------------------------------------------------------- the body
low, full = profile(rails=True), profile()
walls(low, 0.0, YR, SHELL)
walls(full, YR, H - BEV, SHELL)
for s in (1, -1):              # the overhang over each rail's ledge, facing down
    face([(s * XR, YR, ZB), (s * W2, YR, ZB), (s * W2, YR, ZL), (s * XR, YR, ZL)], SHELL, (0, -1, 0))

# the rounded top: a bevel ring and the top
top = profile(BEV)
for i in range(len(full)):
    (xa, za), (xb, zb) = full[i], full[(i + 1) % len(full)]
    (xc, zc), (xd, zd) = top[(i + 1) % len(top)], top[i]
    mx, mz = (xa + xb) / 2, (za + zb) / 2
    face([(xa, H - BEV, za), (xb, H - BEV, zb), (xc, H, zc), (xd, H, zd)], EDGE, (mx, 0.6, mz))
face([(x, H, z) for x, z in top], SHELL, (0, 1, 0))

# ---------------------------------------------------------------- front and label
YT = H - BEV
face([(-XF, 0, ZF), (XF, 0, ZF), (XF, LY0, ZF), (-XF, LY0, ZF)], SHELL, (0, 0, 1))
face([(-XF, LY1, ZF), (XF, LY1, ZF), (XF, YT, ZF), (-XF, YT, ZF)], SHELL, (0, 0, 1))
face([(-XF, LY0, ZF), (-LX, LY0, ZF), (-LX, LY1, ZF), (-XF, LY1, ZF)], SHELL, (0, 0, 1))
face([(LX, LY0, ZF), (XF, LY0, ZF), (XF, LY1, ZF), (LX, LY1, ZF)], SHELL, (0, 0, 1))
# recess walls, facing into the recess
face([(-LX, LY0, ZR), (LX, LY0, ZR), (LX, LY0, ZF), (-LX, LY0, ZF)], SHELL, (0, 1, 0))
face([(-LX, LY1, ZR), (LX, LY1, ZR), (LX, LY1, ZF), (-LX, LY1, ZF)], SHELL, (0, -1, 0))
face([(-LX, LY0, ZR), (-LX, LY1, ZR), (-LX, LY1, ZF), (-LX, LY0, ZF)], SHELL, (1, 0, 0))
face([(LX, LY0, ZR), (LX, LY1, ZR), (LX, LY1, ZF), (LX, LY0, ZF)], SHELL, (-1, 0, 0))
# the label: the black grid band, and the game's picture above it
face([(-LX, LY0, ZR), (LX, LY0, ZR), (LX, LYB, ZR), (-LX, LYB, ZR)], BAND, (0, 0, 1))
m.image_xy(-LX, LYB, LX, LY1, ZR, fallback=LABEL, lift=0.0)
GW, GZ = 0.035, ZR + 0.004    # grid line width, drawn just over the band
for k in range(1, 5):          # 4 rows of squares
    y = LY0 + (LYB - LY0) * k / 5
    face([(-LX, y - GW / 2, GZ), (LX, y - GW / 2, GZ), (LX, y + GW / 2, GZ), (-LX, y + GW / 2, GZ)], GRID, (0, 0, 1))
NCOL = 23                      # 23 columns, squares about 3.3 mm
for k in range(1, NCOL):
    x = -LX + 2 * LX * k / NCOL
    face([(x - GW / 2, LY0, GZ), (x + GW / 2, LY0, GZ), (x + GW / 2, LYB, GZ), (x - GW / 2, LYB, GZ)], GRID, (0, 0, 1))

# ---------------------------------------------------------------- back and finger groove
GY0, GY1, GYM = 4.95, 5.95, 5.45   # groove: bottom, top, middle
GXE, GXR = 3.95, 3.55              # its pointed ends, the ends of its straight edges
GZB = ZB + 0.18                    # its floor (into the cartridge)
GF0, GF1, GXF = 5.2, 5.7, 3.5      # floor: bottom, top, half length
face([(-XR, 0, ZB), (XR, 0, ZB), (XR, YR, ZB), (W2, YR, ZB), (W2, GY0, ZB), (-W2, GY0, ZB), (-W2, YR, ZB), (-XR, YR, ZB)],
     SHELL, (0, 0, -1))
face([(-W2, GY1, ZB), (W2, GY1, ZB), (W2, YT, ZB), (-W2, YT, ZB)], SHELL, (0, 0, -1))
for s in (1, -1):
    face([(s * W2, GY0, ZB), (s * GXR, GY0, ZB), (s * GXE, GYM, ZB), (s * GXR, GY1, ZB), (s * W2, GY1, ZB)], SHELL, (0, 0, -1))
# the groove: two slopes and a floor, pointed ends
face([(-GXR, GY0, ZB), (GXR, GY0, ZB), (GXF, GF0, GZB), (-GXF, GF0, GZB)], SHELL, (0, 0.6, -1))
face([(-GXF, GF1, GZB), (GXF, GF1, GZB), (GXR, GY1, ZB), (-GXR, GY1, ZB)], SHELL, (0, -0.6, -1))
face([(-GXF, GF0, GZB), (GXF, GF0, GZB), (GXF, GF1, GZB), (-GXF, GF1, GZB)], SHELL, (0, 0, -1))
for s in (1, -1):
    for a, b in (((s * GXR, GY0, ZB), (s * GXF, GF0, GZB)), ((s * GXF, GF0, GZB), (s * GXF, GF1, GZB)),
                 ((s * GXF, GF1, GZB), (s * GXR, GY1, ZB))):
        face([(s * GXE, GYM, ZB), a, b], SHELL, (-s, 0, -1))

# ---------------------------------------------------------------- the open connector end
face([(x, 0.012, z) for x, z in low], SHELL, (0, -1, 0))   # just inside, the opening's decals under it
OX, OZ0, OZ1 = 4.6, -0.80, 0.73        # the opening
face([(-OX, 0.008, OZ0), (OX, 0.008, OZ0), (OX, 0.008, OZ1), (-OX, 0.008, OZ1)], SLOT, (0, -1, 0))
PX, PZ0, PZ1 = 4.3, -0.13, 0.03        # the board edge, its contacts on both faces
face([(-PX, 0.004, PZ0), (PX, 0.004, PZ0), (PX, 0.004, PZ1), (-PX, 0.004, PZ1)], PCB, (0, -1, 0))
for z0, z1 in ((PZ1 - 0.03, PZ1), (PZ0, PZ0 + 0.03)):
    face([(-PX + 0.1, 0.0, z0), (PX - 0.1, 0.0, z0), (PX - 0.1, 0.0, z1), (-PX + 0.1, 0.0, z1)], GOLD, (0, -1, 0))

print(m.stats())
print(m.save())
