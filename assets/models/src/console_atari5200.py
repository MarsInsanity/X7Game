# SPDX-License-Identifier: GPL-3.0-or-later
"""Atari 5200 SuperSystem, the original four-port model (1982), low-poly.

Size: 38.7 x 10.8 x 33.7 cm (W x H x D), the Computer History Museum's
measurement (4 1/4 x 15 1/4 x 13 1/4 in, computerhistory.org/revolution/
artifact/185/764). The side profile, the plan of the top and the underside
come from the design patent's orthographic views (US D271,311, "Atari 5200
patent USD271311.pdf" on Wikimedia Commons), scaled to that size; the
details from Evan-Amos's photos on Commons (Atari-5200-4-Port-Console-FL,
-FR, -BL, -BR, -wCartridge, -Open-Empty, Atari-5200-Console-Back,
Atari-5200-4-Port-Bottom).

  * a wide black wedge: the top rises from the front (4.8 cm) to the back
    (10.8 cm) in two planes, the storage-bay lid at the back a little
    flatter (8 deg) than the front part (11.5 deg); a chamfer along the
    lid's back edge; the upper / lower shell parting line along the sides
  * across the top, front to back of the lid: the plain front, a row of
    vent slits, the dark strip with the power switch at the right, the
    brushed silver band, then the ribbed vent band with the cartridge slot
    in its middle; behind it the controller storage bay's lid, closed
  * the four controller ports in a recessed panel on the front face
  * underneath: the sides are cut away at the back (the wings), where a
    narrower box (the bay's floor) stands on the ground; at the front a
    set-in base with ribs
  * the cartridge slot: an open well with a bevelled rim and textured grey
    walls. The console has no dust flaps (the photos show an open well):
    the dust door is in the cartridge, which the slot pushes open

Insertion: the cartridge goes straight down into the slot, label to the
front (+Z), until about 6.5 cm of it still stands above the top.
Front faces +Z, origin at the bottom centre.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

SHELL = (33, 32, 33)        # glossy black top (the greys are exact, neutral RGB565 greys)
SIDE = (24, 24, 24)         # sides, front and back faces
EDGE = (49, 48, 49)         # the bevels along the edges, so the outline reads
RIB = (66, 65, 66)          # vent ribs, controller connectors
GROOVE = (8, 8, 8)          # between the ribs, vent slits, seams, deep in the slot
SILVER = (165, 162, 165)    # brushed band
WALL = (82, 81, 82)         # the slot's textured grey walls
PANEL = (16, 16, 16)        # port panel, the set-in base and the bay's floor box
SWITCH = (57, 52, 49)       # power switch
HOLE, PORT, SKIRT = GROOVE, RIB, PANEL

XO = 19.35                  # half width
BEV = 0.35                  # edge bevel
XI = XO - BEV

# side profile (z, y): front to the right; from the patent's left side view,
# its heights scaled by 0.954 to the measured 10.8 cm
# (front bottom, up the front, over the top to the back, down the back, back
# along the underside)
PROF = [(16.85, 2.37), (16.85, 4.32), (16.36, 4.79), (-6.26, 9.41), (-15.74, 10.80), (-16.85, 7.75),
        (-16.70, 6.16), (-9.90, 5.04), (-7.16, 1.31), (4.52, 1.31), (15.25, 2.02)]
# colour of each profile edge i -> i+1 (None: underside, only its bevels)
EDGE_COL = [SIDE, SHELL, SHELL, SHELL, SHELL, SIDE, SIDE, SIDE, None, None, SIDE]
TOP_ROW = 2                 # edge 2 -> 3: the front top plane, which has the slot in it

ZC, YC = -6.26, 9.41        # crease between the front plane and the lid
K_F = (YC - 4.79) / (16.36 - ZC)          # front plane: drop per cm towards the front
K_L = (10.80 - YC) / (ZC + 15.74)          # lid plane: the same

# slot (cartridge 11.6 x 2.2 cm, centred at z = SLZ)
SLZ = -3.88
RX, RZ0, RZ1 = 6.6, -5.67, -2.35          # rim on the top
SX, SZ0, SZ1 = 6.1, -5.13, -2.63          # the shaft
BEVD = 0.45                               # the rim's bevel goes this far down
GREY = 1.6                                # the grey band at the top of the shaft walls
FLOOR = 3.78                              # the cartridge's bottom when seated: y = 3.8

m = Model('atari5200', 'console')
polys = []                  # (points, colour, outward hint): T-junctions fixed at the end


def add(pts, color, hint):
    polys.append((pts, color, hint))


def top_y(z):
    """the top surface (front plane in front of the crease, lid plane behind)"""
    if z >= ZC:
        return YC - (z - ZC) * K_F
    return YC + (ZC - z) * K_L


def inset(prof, d):
    """the profile moved inwards by d (mitred corners)"""
    n = len(prof)
    out = []
    for i in range(n):
        p0, p1, p2 = prof[i - 1], prof[i], prof[(i + 1) % n]
        ns = []
        for a, b in ((p0, p1), (p1, p2)):
            dz, dy = b[0] - a[0], b[1] - a[1]
            l = (dz * dz + dy * dy) ** 0.5
            ns.append((-dy / l, dz / l))
        k = 1 + ns[0][0] * ns[1][0] + ns[0][1] * ns[1][1]
        out.append((p1[0] + d * (ns[0][0] + ns[1][0]) / k, p1[1] + d * (ns[0][1] + ns[1][1]) / k))
    return out


def out_n(a, b):
    dz, dy = b[0] - a[0], b[1] - a[1]
    return (0.0, -dz, dy)


PIN = inset(PROF, BEV)

# ---------------------------------------------------------------- shell
for sx in (1, -1):
    add([(sx * XO, y, z) for z, y in PIN], SIDE, (sx, 0, 0))
n = len(PROF)
for i in range(n):
    a, b = PROF[i], PROF[(i + 1) % n]
    ai, bi = PIN[i], PIN[(i + 1) % n]
    col = EDGE_COL[i]
    on = out_n(a, b)
    for sx in (1, -1):                            # the bevels down to the sides
        add([(sx * XI, a[1], a[0]), (sx * XO, ai[1], ai[0]), (sx * XO, bi[1], bi[0]), (sx * XI, b[1], b[0])],
            EDGE if col == SHELL else SIDE, (sx, on[1], on[2]))
    if col is None:                               # underside: only the bevels
        continue
    if i == TOP_ROW:                              # the front plane, around the slot's rim
        cuts = [a[0], RZ1, RZ0, b[0]]             # z: front edge, rim front, rim back, crease
        for k in range(3):
            za, zb = cuts[k], cuts[k + 1]
            spans = ((-XI, -RX), (RX, XI)) if k == 1 else ((-XI, XI),)
            for x0, x1 in spans:
                add([(x0, top_y(za), za), (x1, top_y(za), za), (x1, top_y(zb), zb), (x0, top_y(zb), zb)], col, on)
        continue
    add([(-XI, a[1], a[0]), (XI, a[1], a[0]), (XI, b[1], b[0]), (-XI, b[1], b[0])], col, on)


# ---------------------------------------------------------------- the slot
def ys(z):
    """the shaft's top edge under the rim's bevel"""
    return top_y(z) - BEVD


for pts, hint in (
        ([(-RX, top_y(RZ1), RZ1), (RX, top_y(RZ1), RZ1), (SX, ys(SZ1), SZ1), (-SX, ys(SZ1), SZ1)], (0, 1, -1)),
        ([(-RX, top_y(RZ0), RZ0), (RX, top_y(RZ0), RZ0), (SX, ys(SZ0), SZ0), (-SX, ys(SZ0), SZ0)], (0, 1, 1)),
        ([(-RX, top_y(RZ0), RZ0), (-RX, top_y(RZ1), RZ1), (-SX, ys(SZ1), SZ1), (-SX, ys(SZ0), SZ0)], (1, 1, 0)),
        ([(RX, top_y(RZ0), RZ0), (RX, top_y(RZ1), RZ1), (SX, ys(SZ1), SZ1), (SX, ys(SZ0), SZ0)], (-1, 1, 0))):
    add(pts, EDGE, hint)


def wall(p0, p1, y_top0, y_top1, hint):
    """a shaft wall from p0 to p1 (x, z), from the floor up to its top; the
    upper GREY cm textured grey, the rest dark"""
    (x0, z0), (x1, z1) = p0, p1
    add([(x0, FLOOR, z0), (x1, FLOOR, z1), (x1, y_top1 - GREY, z1), (x0, y_top0 - GREY, z0)], HOLE, hint)
    add([(x0, y_top0 - GREY, z0), (x1, y_top1 - GREY, z1), (x1, y_top1, z1), (x0, y_top0, z0)], WALL, hint)


wall((-SX, SZ1), (SX, SZ1), ys(SZ1), ys(SZ1), (0, 0, -1))
wall((-SX, SZ0), (SX, SZ0), ys(SZ0), ys(SZ0), (0, 0, 1))
wall((-SX, SZ0), (-SX, SZ1), ys(SZ0), ys(SZ1), (1, 0, 0))
wall((SX, SZ0), (SX, SZ1), ys(SZ0), ys(SZ1), (-1, 0, 0))
add([(-SX, FLOOR, SZ0), (SX, FLOOR, SZ0), (SX, FLOOR, SZ1), (-SX, FLOOR, SZ1)], HOLE, (0, 1, 0))

# ---------------------------------------------------------------- underneath
# the set-in base under the front (its front slants back to the ground)
BX, BZ0 = 17.6, -5.9
bprof = [(BZ0, 0.0), (14.3, 0.0), (15.3, 2.0), (BZ0, 2.0)]
for sx in (1, -1):
    add([(sx * BX, y, z) for z, y in bprof], SKIRT, (sx, 0, 0))
add([(-BX, 0.0, 14.3), (BX, 0.0, 14.3), (BX, 2.0, 15.3), (-BX, 2.0, 15.3)], SKIRT, (0, -0.45, 0.9))
for x0, x1 in ((-BX, -9.67), (9.67, BX)):
    add([(x0, 0.0, BZ0), (x1, 0.0, BZ0), (x1, 1.31, BZ0), (x0, 1.31, BZ0)], SKIRT, (0, 0, -1))
# the storage bay's floor: a box at the back, between the cut-away wings
FX, FZ0, FZ1 = 9.67, -16.13, -5.4
fprof = [(FZ0, 0.0), (FZ1, 0.0), (FZ1, 6.3), (-16.72, 6.3)]
for sx in (1, -1):
    add([(sx * FX, y, z) for z, y in fprof], SKIRT, (sx, 0, 0))
add([(-FX, 0.0, FZ0), (FX, 0.0, FZ0), (FX, 6.3, -16.72), (-FX, 6.3, -16.72)], SKIRT, (0, 0.09, -1))

# ---------------------------------------------------------------- emit panels
allpts = {tuple(round(c, 4) for c in p) for pts, _, _ in polys for p in pts}


def on_seg(p, a, b):
    ab = [b[i] - a[i] for i in range(3)]
    ap = [p[i] - a[i] for i in range(3)]
    l2 = sum(c * c for c in ab)
    t = sum(ap[i] * ab[i] for i in range(3)) / l2
    if t <= 1e-6 or t >= 1 - 1e-6:
        return None
    d = [ap[i] - ab[i] * t for i in range(3)]
    return t if sum(c * c for c in d) < 1e-8 else None


for pts, c, hint in polys:
    pts = [tuple(round(v, 4) for v in p) for p in pts]
    out = []
    for i, a in enumerate(pts):
        b = pts[(i + 1) % len(pts)]
        out.append(a)
        out += [p for _, p in sorted((on_seg(p, a, b), p) for p in allpts if on_seg(p, a, b) is not None)]
    m.polygon(out, c, normal=hint)


# ---------------------------------------------------------------- details on the top (decals)
def top_pt(x, z, lift=0.03):
    """a point on the top, lifted along the plane's normal"""
    k = K_F if z >= ZC else K_L
    l = (1 + k * k) ** 0.5
    return (x, top_y(z) + lift / l, z + lift * k / l)


def top_decal(x0, z0, x1, z1, color, lift=0.03):
    """a rectangle on one of the two top planes"""
    zf, zb = max(z0, z1), min(z0, z1)
    k = K_F if zb >= ZC - 1e-9 else K_L
    m.polygon([top_pt(x0, zf, lift), top_pt(x1, zf, lift), top_pt(x1, zb, lift), top_pt(x0, zb, lift)],
              color, normal=(0, 1, k))


# seam at the lid's front edge
top_decal(-XI, ZC - 0.22, XI, ZC - 0.02, GROOVE)
# the ribbed vent band, left and right of the slot
VZ0, VZ1 = -6.05, -1.33
for sx in (1, -1):
    x0, x1 = sorted((sx * 7.6, sx * 18.75))
    top_decal(x0, VZ0, x1, VZ1, RIB)
    NR = 14
    for k in range(NR):
        gx = x0 + 0.35 + k * (x1 - x0 - 0.7) / (NR - 1)
        top_decal(gx - 0.17, VZ0 + 0.1, gx + 0.17, VZ1 - 0.1, GROOVE, lift=0.05)
# the brushed silver band
top_decal(-18.85, -1.13, 18.85, 6.75, SILVER)
# vent slits in front of the switch strip
for k in range(30):
    x = -17.7 + k * (35.4 / 29)
    top_decal(x - 0.22, 9.85, x + 0.22, 10.85, GROOVE)

# power switch at the right of the strip: a low square key on the slope
k_n = (1 + K_F * K_F) ** 0.5
nrm = (0, 1 / k_n, K_F / k_n)
base = [top_pt(14.6, 9.45, 0), top_pt(17.3, 9.45, 0), top_pt(17.3, 7.1, 0), top_pt(14.6, 7.1, 0)]
h = 0.3
tops = [(p[0], p[1] + h * nrm[1], p[2] + h * nrm[2]) for p in base]
m.polygon(tops, SWITCH, normal=nrm)
for i in range(4):
    j = (i + 1) % 4
    m.quad(base[i], base[j], tops[j], tops[i], SWITCH)

for sx in (1, -1):
    xx = sx * (XO + 0.02)
    # lid grip notch on the side, near the back top
    m.polygon([(xx, 8.95, -14.7), (xx, 8.95, -12.5), (xx, 9.95, -12.1), (xx, 9.95, -15.0)], GROOVE, normal=(sx, 0, 0))
    # the parting line between the upper and lower shell
    za, ya, zb, yb = -16.3, 7.62, 16.3, 3.47
    m.polygon([(xx, ya, za), (xx, yb, zb), (xx, yb + 0.12, zb), (xx, ya + 0.12, za)], GROOVE, normal=(sx, 0, 0))

# the controller ports: recessed panel with four D-shaped connectors
ZFR = 16.85 + 0.02
m.polygon([(-10.6, 2.55, ZFR), (10.6, 2.55, ZFR), (10.6, 4.15, ZFR), (-10.6, 4.15, ZFR)], PANEL, normal=(0, 0, 1))
for cx in (-7.65, -2.55, 2.55, 7.65):
    m.polygon([(cx - 1.2, 2.95, ZFR + 0.02), (cx + 1.2, 2.95, ZFR + 0.02), (cx + 1.5, 3.75, ZFR + 0.02),
               (cx - 1.5, 3.75, ZFR + 0.02)], PORT, normal=(0, 0, 1))

# ribs on the slanted front of the set-in base
for k in range(18):
    x = -16.6 + k * (33.2 / 17)
    p = [(x - 0.25, 0.25, 14.3 + 0.125 + 0.02), (x + 0.25, 0.25, 14.3 + 0.125 + 0.02),
         (x + 0.25, 1.75, 14.3 + 0.875 + 0.02), (x - 0.25, 1.75, 14.3 + 0.875 + 0.02)]
    m.polygon(p, GROOVE, normal=(0, -0.45, 0.9))

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    print('slot: top y at front %.3f back %.3f; shaft x +-%.2f z %.2f..%.2f floor %.2f' % (
        top_y(RZ1), top_y(RZ0), SX, SZ0, SZ1, FLOOR))
