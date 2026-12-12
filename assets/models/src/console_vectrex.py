# SPDX-License-Identifier: GPL-3.0-or-later
"""GCE / Milton Bradley Vectrex (model 3000, 1982), low-poly: the upright
black console with its own portrait vector monitor and the controller
docked under the screen.

Size 24.8 x 36.8 x 28.6 cm (W x H x D). The service manual gives
9 3/4 x 11 1/2 x 14 1/2 in; the Computer History Museum (102662782) lists
24.13 w x 38.1 h x 29.21 l cm. The shape is taken from the design patent
USD276539 (Smith Engineering, filed 1982: right side, front, rear and top
views, all to one scale) and from the Commons photos GCE-Vectrex-Bare-FL /
-FR / -BL / -BR, Vectrex-Console-Set and Vectrex_Starhawk_cartridge:

  * a tall textured-black box. The front shell is the deep screen hood: a
    frame round the portrait screen whose face leans back about 5 degrees
    (its bottom stands 2.5 cm proud of the base), with a tunnel 4.5 cm deep
    to the screen; its sides are raised rounded panels ("ears") that wrap
    back 2.5 cm past the shell seam
  * above it the top cap, its front edge rounded down into the visor band
    with the grey line across it
  * under the hood the base, its bay closed by the docked controller: the
    controller (20 x 7.6 x 3.8 cm) stands on its long edge in the bay, its
    underside flush with the base front
  * behind the main body the narrower rear housing over the tube's neck:
    tapering to the back, its top sloping down, two rows of vent slots in
    its back; above it the carrying-handle recess in the main body's back
  * the screen is drawn as the vector display it is: thin glowing lines on
    black (a ship, two mines, shots); no overlay
  * the cartridge slot is on the RIGHT side (+X), low and halfway back,
    under the hood's edge: a rectangular bezel standing proud of the side
    (7.3 x 3.4 cm, opening 6.4 x 2.3 cm) on the shell seam. The cartridge
    goes in flat, label up, connector end first, up to its "insert to this
    line" step; the label part stays outside (Vectrex_Starhawk_cartridge
    shows it seated)

Front faces +Z, origin at the bottom centre. Running this writes the model
and its system file (assets/models/systems/vectrex.json).
"""
import json
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model, glow, material, save_json  # noqa: E402

BODY = (76, 76, 80)          # textured black plastic
HOOD = (68, 68, 72)          # the hood's frame and ears (a touch darker)
TUNNEL = (52, 52, 56)        # inside the hood
MASK = (20, 20, 22)          # black mask round the tube
SCREEN = (8, 10, 12)         # the tube, beam off
BEAM = glow((190, 225, 255))  # the vector lines
STRIPE = (150, 150, 156)     # grey line across the visor
CTRL = (60, 60, 64)          # the docked controller's underside
GAP = (16, 16, 18)           # seams, slot, vents, handle recess
FOOT = (30, 30, 32)

m = Model('vectrex', 'console')

# ---------------------------------------------------------------- measures (cm)
XB = 11.45            # main body and base half width
XC = 12.1             # top cap half width (front shell)
XH = 12.4             # hood half width (over the ears)
YF = 0.55             # body bottom (on its feet)
YH0, YH1 = 8.8, 34.44  # hood bottom / top
YT = 36.75            # top
ZF = 11.8             # front of the cap and of the base (docked controller)
ZS = 1.1              # shell seam
ZE = -1.45            # back of the ears
ZB = -5.73            # back of the main body
ZR = -14.27           # back of the rear housing
XR0, XR1 = 9.95, 7.75  # rear housing half width at ZB / at ZR
YR0, YR1 = 32.4, 29.8  # rear housing top at ZB / at ZR
ZH0 = 14.30           # hood face at the bottom (y = YH0)
LEAN = (ZH0 - 12.0) / (YH1 - YH0)   # the hood face leans back: dz per dy


def zf(y):
    """z of the hood's front face at height y"""
    return ZH0 - (y - YH0) * LEAN


def quad(a, b, c, d, col, n):
    return m.polygon([a, b, c, d], col, normal=n)


FN = (0.0, LEAN, 1.0)     # the hood face's outward normal (up and to the front)


def face_pt(x, y, back=0.0):
    """a point in the hood face's plane, or `back` cm behind it along -z"""
    return (x, y, zf(y) - back)


# ---------------------------------------------------------------- main body + base
# side profile (z, y) of the body under and behind the hood: the base runs
# forward under the hood to the front; above the hood's bottom the body ends
# at the seam (the hood and the cap cover the rest)
SZ, SYC = ZS, 5.05            # cartridge slot centre (z, y) on the right side: on the seam
BW, BH = 3.65, 1.7            # its bezel's half width (z) / half height (y)
prof = [(ZB, YF), (ZF, YF), (ZF, YH0), (ZS, YH0), (ZS, YT), (ZB, YT)]
m.polygon([(-XB, y, z) for z, y in prof], BODY, normal=(-1, 0, 0))
# the right side, round the slot's bezel
bz0, bz1, by0, by1 = SZ - BW, SZ + BW, SYC - BH, SYC + BH
for piece in ([(ZB, by1), (ZF, by1), (ZF, YH0), (ZS, YH0), (ZS, YT), (ZB, YT)],
              [(ZB, YF), (ZF, YF), (ZF, by0), (ZB, by0)],
              [(ZB, by0), (bz0, by0), (bz0, by1), (ZB, by1)],
              [(bz1, by0), (ZF, by0), (ZF, by1), (bz1, by1)]):
    m.polygon([(XB, y, z) for z, y in piece], BODY, normal=(1, 0, 0))
# top behind the cap
quad((-XB, YT, ZS), (XB, YT, ZS), (XB, YT, ZB), (-XB, YT, ZB), BODY, (0, 1, 0))
# back of the main body: round the rear housing (the housing covers the middle)
quad((-XB, YF, ZB), (-XR0, YF, ZB), (-XR0, YT, ZB), (-XB, YT, ZB), BODY, (0, 0, -1))
quad((XR0, YF, ZB), (XB, YF, ZB), (XB, YT, ZB), (XR0, YT, ZB), BODY, (0, 0, -1))
quad((-XR0, YR0, ZB), (XR0, YR0, ZB), (XR0, YT, ZB), (-XR0, YT, ZB), BODY, (0, 0, -1))
# the carrying-handle recess across the back, just above the rear housing
m.polygon([(-10.6, YR0 + 0.5, ZB - 0.02), (10.6, YR0 + 0.5, ZB - 0.02), (10.6, YR0 + 2.0, ZB - 0.02),
           (-10.6, YR0 + 2.0, ZB - 0.02)], GAP, normal=(0, 0, -1))
# base front: the docked controller, standing on its long edge in the bay
quad((-XB, YF, ZF), (XB, YF, ZF), (XB, YH0, ZF), (-XB, YH0, ZF), BODY, (0, 0, 1))
m.decal_xy(Model.rounded_rect(-10.05, 0.72, 10.05, 8.62, 0.7, 2), ZF, GAP, lift=0.02)
m.decal_xy(Model.rounded_rect(-9.92, 0.85, 9.92, 8.49, 0.6, 2), ZF, CTRL, lift=0.04)
# shell seam down the base sides (on the right it runs into the slot's bezel)
for s, spans in ((-1, ((YF + 0.1, YH0),)), (1, ((YF + 0.1, by0), (by1, YH0)))):
    for ya, yb in spans:
        m.polygon([(s * (XB + 0.02), ya, ZS - 0.05), (s * (XB + 0.02), ya, ZS + 0.05),
                   (s * (XB + 0.02), yb, ZS + 0.05), (s * (XB + 0.02), yb, ZS - 0.05)], GAP, normal=(s, 0, 0))

# ---------------------------------------------------------------- top cap
R = 1.2                     # rounded front edge
cap = [(ZS, YH1), (ZF, YH1), (ZF, YT - R)]
for i in range(1, 4):
    a = math.radians(90 * i / 4)
    cap.append((ZF - R + R * math.cos(a), YT - R + R * math.sin(a)))
cap.append((ZS, YT))
m.extrude_yz(cap, -XC, XC, BODY)
# the grey line across the visor band
m.decal_xy([(-11.3, 34.8), (11.3, 34.8), (11.3, 34.95), (-11.3, 34.95)], ZF, STRIPE, lift=0.02)

# ---------------------------------------------------------------- hood: ears
RE = 2.4                    # the ears' rounded back corners
ear = [(zf(YH0), YH0), (zf(YH1), YH1)]
for i in range(4):
    ear.append((ZE + RE - RE * math.sin(math.radians(90 * i / 3)), YH1 - RE + RE * math.cos(math.radians(90 * i / 3))))
for i in range(4):
    ear.append((ZE + RE - RE * math.cos(math.radians(90 * i / 3)), YH0 + RE - RE * math.sin(math.radians(90 * i / 3))))
for s in (1, -1):
    x0, x1 = (XB, XH) if s > 0 else (-XH, -XB)
    m.extrude_yz(ear, x0, x1, HOOD, right=None if s > 0 else False, left=False if s > 0 else None)

# ---------------------------------------------------------------- hood: frame, tunnel, screen
OX, OY0, OY1 = 10.2, 10.3, 33.2      # the opening in the frame
TD = 4.5                              # tunnel depth (to the mask)
MX, MY0, MY1 = 8.45, 10.55, 33.0      # the tunnel's back edge (mask outer edge)
# the hood's top between the ears (under the cap, only its front lip shows)
quad((-XB, YH1, ZS), (-XB, YH1, zf(YH1)), (XB, YH1, zf(YH1)), (XB, YH1, ZS), HOOD, (0, 1, 0))
# frame: four pieces round the opening, in the leaning face
quad(face_pt(-XB, YH0), face_pt(XB, YH0), face_pt(OX, OY0), face_pt(-OX, OY0), HOOD, FN)
quad(face_pt(-OX, OY1), face_pt(OX, OY1), face_pt(XB, YH1), face_pt(-XB, YH1), HOOD, FN)
quad(face_pt(-XB, YH0), face_pt(-OX, OY0), face_pt(-OX, OY1), face_pt(-XB, YH1), HOOD, FN)
quad(face_pt(OX, OY0), face_pt(XB, YH0), face_pt(XB, YH1), face_pt(OX, OY1), HOOD, FN)
# tunnel walls, from the opening back to the mask (facing into the tunnel)
a = [face_pt(-OX, OY0), face_pt(OX, OY0), face_pt(OX, OY1), face_pt(-OX, OY1)]
b = [face_pt(-MX, MY0, TD), face_pt(MX, MY0, TD), face_pt(MX, MY1, TD), face_pt(-MX, MY1, TD)]
quad(a[0], b[0], b[1], a[1], TUNNEL, (0, 1, 0))       # floor
quad(a[3], a[2], b[2], b[3], TUNNEL, (0, -1, 0))      # ceiling
quad(a[0], a[3], b[3], b[0], TUNNEL, (1, 0, 0))       # left wall
quad(a[1], b[1], b[2], a[2], TUNNEL, (-1, 0, 0))      # right wall
# the mask and the tube (rounded, a little barrel-shaped), in a plane parallel to the face
SX, SY0, SY1, SR = 7.85, 10.85, 32.2, 1.7
tube = Model.rounded_rect(-SX, SY0, SX, SY1, SR, 2)
mask = [(-MX, MY0), (MX, MY0), (MX, MY1), (-MX, MY1)]


def tube_pt(x, y, lift=0.0):
    p = face_pt(x, y, TD - lift)
    return p


# mask ring: fan each mask corner to the nearest tube corner arc
n = len(tube) // 4                   # points per tube corner
groups = [tube[0:n], tube[n:2 * n], tube[2 * n:3 * n], tube[3 * n:]]   # TR, TL, BL, BR
mcorner = [mask[2], mask[3], mask[0], mask[1]]                      # TR, TL, BL, BR
for k in range(4):
    g, mc = groups[k], mcorner[k]
    for p, q in zip(g, g[1:]):
        m.polygon([tube_pt(*mc), tube_pt(*p), tube_pt(*q)], MASK, normal=FN)
    gn, mn = groups[(k + 1) % 4], mcorner[(k + 1) % 4]
    m.polygon([tube_pt(*mc), tube_pt(*g[-1]), tube_pt(*gn[0]), tube_pt(*mn)], MASK, normal=FN)
m.polygon([tube_pt(x, y) for x, y in tube], SCREEN, normal=FN)


# ---------------------------------------------------------------- the vector picture
def beam(p, q, w=0.13):
    """one glowing line from p to q (x, y on the screen)"""
    dx, dy = q[0] - p[0], q[1] - p[1]
    ln = math.hypot(dx, dy)
    nx, ny = -dy / ln * w, dx / ln * w
    m.polygon([tube_pt(p[0] - nx, p[1] - ny, 0.04), tube_pt(q[0] - nx, q[1] - ny, 0.04),
               tube_pt(q[0] + nx, q[1] + ny, 0.04), tube_pt(p[0] + nx, p[1] + ny, 0.04)], BEAM, normal=FN)


def outline(pts):
    for i in range(len(pts)):
        beam(pts[i], pts[(i + 1) % len(pts)])


CY = (SY0 + SY1) / 2
# the player's ship: a slim arrowhead with a notched tail, pointing up
outline([(0.0, CY + 1.6), (0.95, CY - 1.0), (0.0, CY - 0.45), (-0.95, CY - 1.0)])
# its shots
beam((0.0, CY + 3.1), (0.0, CY + 3.9))
beam((0.0, CY + 5.6), (0.0, CY + 6.4))


def mine(cx, cy, r, k):
    """a spiky mine: a four-pointed star"""
    pts = []
    for i in range(8):
        rr = r if i % 2 == 0 else r * k
        a = math.radians(45 * i + 22.5 * 0)
        pts.append((cx + rr * math.sin(a), cy + rr * math.cos(a)))
    outline(pts)


mine(-4.2, CY + 6.6, 1.7, 0.35)
mine(4.0, CY - 5.8, 1.4, 0.35)

# ---------------------------------------------------------------- rear housing
def xr(z):
    """the rear housing's half width at depth z (it tapers to the back)"""
    return XR1 + (XR0 - XR1) * (z - ZR) / (ZB - ZR)


ZC = ZR + 0.9                 # the chamfer over the back face
YRB = YR1 - 0.9               # the back face's top edge
quad((-XR0, YR0, ZB), (XR0, YR0, ZB), (xr(ZC), YR1, ZC), (-xr(ZC), YR1, ZC), BODY,
     (0, ZB - ZC, YR1 - YR0))                                                  # sloping top
m.polygon([(-XR1, YRB, ZR), (XR1, YRB, ZR), (xr(ZC), YR1, ZC), (-xr(ZC), YR1, ZC)], BODY,
          normal=(0, 1, -1))                                                    # chamfer
m.polygon([(-XR1, YF, ZR), (XR1, YF, ZR), (XR1, YRB, ZR), (-XR1, YRB, ZR)], BODY, normal=(0, 0, -1))
for s in (1, -1):
    side = [(s * XR0, YF, ZB), (s * XR1, YF, ZR), (s * XR1, YRB, ZR), (s * xr(ZC), YR1, ZC), (s * XR0, YR0, ZB)]
    nx, nz = (ZB - ZR), (XR0 - XR1)            # outward normal of the tapering side (x, z)
    m.polygon(side, BODY, normal=(s * nx, 0, nz))
# vent slots: two rows across the back
for y0, y1 in ((3.9, 7.8), (24.2, 28.0)):
    for i in range(11):
        x = -6.0 + 1.2 * i
        m.polygon([(x + 0.22, y0, ZR - 0.02), (x - 0.22, y0, ZR - 0.02), (x - 0.22, y1, ZR - 0.02),
                   (x + 0.22, y1, ZR - 0.02)], GAP, normal=(0, 0, -1))
# the brightness knob on the back
m.polygon([(-5.7 + 0.7 * math.cos(2 * math.pi * i / 6), 17.0 + 0.7 * math.sin(2 * math.pi * i / 6), ZR - 0.03)
           for i in range(6)], GAP, normal=(0, 0, -1))

# ---------------------------------------------------------------- feet
for fx in (-9.6, 9.6):
    m.box(fx - 0.9, 0, 8.7, fx + 0.9, YF, 10.5, FOOT, faces={'top': None, 'bottom': None})
for fx in (-6.4, 6.4):
    m.box(fx - 0.9, 0, ZR + 0.6, fx + 0.9, YF, ZR + 2.4, FOOT, faces={'top': None, 'bottom': None})

# ---------------------------------------------------------------- cartridge slot (right side)
OW, OH = 3.2, 1.15            # opening half width / half height
BP = 0.35                     # the bezel stands this proud of the side
WELL = 9.1                    # the well's back wall (x): a cartridge goes in 2.5 cm
XO = XB + BP                  # the bezel's face
# bezel: face (a frame round the opening) and its four outer sides
bo = [(SZ + BW, SYC - BH), (SZ - BW, SYC - BH), (SZ - BW, SYC + BH), (SZ + BW, SYC + BH)]   # (z, y)
bi = [(SZ + OW, SYC - OH), (SZ - OW, SYC - OH), (SZ - OW, SYC + OH), (SZ + OW, SYC + OH)]
for k in range(4):
    p, q = bo[k], bo[(k + 1) % 4]
    r, t = bi[(k + 1) % 4], bi[k]
    m.polygon([(XO, p[1], p[0]), (XO, q[1], q[0]), (XO, r[1], r[0]), (XO, t[1], t[0])], BODY, normal=(1, 0, 0))
    mid = ((p[0] + q[0]) / 2 - SZ, (p[1] + q[1]) / 2 - SYC)
    m.polygon([(XB, p[1], p[0]), (XB, q[1], q[0]), (XO, q[1], q[0]), (XO, p[1], p[0])], BODY,
              normal=(0, mid[1], mid[0]))
# the well: four walls and the back, dark, facing in
for k in range(4):
    p, q = bi[k], bi[(k + 1) % 4]
    mid = (SZ - (p[0] + q[0]) / 2, SYC - (p[1] + q[1]) / 2)
    m.polygon([(XO, p[1], p[0]), (XO, q[1], q[0]), (WELL, q[1], q[0]), (WELL, p[1], p[0])], GAP,
              normal=(0, mid[1], mid[0]))
m.polygon([(WELL, y, z) for z, y in bi], GAP, normal=(1, 0, 0))


# ---------------------------------------------------------------- hidden faces
def drop_hidden(m):
    """Leave out the faces pointing straight down: every frontend camera
    looks from above (pitch 8 to 30 degrees), so they are never seen. The
    tunnel's ceiling stays: at a low pitch the camera is below it."""
    keep = []
    tunnel = material(TUNNEL)
    for t, (ia, ib, ic, col) in enumerate(m.tris):
        a, b, c = m.verts[ia], m.verts[ib], m.verts[ic]
        u = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
        v = (c[0] - a[0], c[1] - a[1], c[2] - a[2])
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        ln = math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2)
        if n[1] < -0.98 * ln and col != tunnel:
            continue
        keep.append(t)
    m.tris = [m.tris[t] for t in keep]
    m.parts = {i: m.parts[t] for i, t in enumerate(keep) if t in m.parts}
    m.uvs = {i: m.uvs[t] for i, t in enumerate(keep) if t in m.uvs}


drop_hidden(m)


def r(v):
    return round(v, 3)


# ---------------------------------------------------------------- system file
# The cartridge (assets/models/media/vectrex.obj) stands label to +Z, its
# connector end up (y 4.0 .. 6.5 is the narrower connector part, 6.2 x 2.1
# cm, flush with the back of the 7.0 x 2.3 cm label part). Turned about X by
# -90 (label up) and about Y by 90 (connector to -X), it goes into the right
# side, label up, reading from the right; the step at y = 4.0 stops at the
# bezel's face.
MY = SYC - OH + 0.05 + 1.15          # cartridge centre height: its bottom 0.05 above the opening's
SEATED = XO + 0.02 + 4.0           # the step (media y = 4.0) just off the bezel face
system = {
    'console': '../consoles/vectrex.obj',
    'media': '../media/vectrex.obj',
    'view': [40, 20],
    'parts': {},
    'path': [
        {'pos': [r(SEATED + 7.0), r(MY), r(SZ)], 'rot': [-90, 90, 0]},
        {'pos': [r(SEATED), r(MY), r(SZ)], 'rot': [-90, 90, 0]},
    ],
    'steps': [
        {'time': 0.9, 'media': [0, 1]},
    ],
}

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    save_json(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'systems', 'vectrex.json'), system)
