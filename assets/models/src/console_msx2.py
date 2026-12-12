# SPDX-License-Identifier: GPL-3.0-or-later
"""MSX2: the Panasonic FS-A1 (1986), the red one, low-poly.

38 x 23 x 6.3 cm (msx.org wiki, Panasonic FS-A1: "380(W) x 63(H) x
230(L)mm"): the body is 22 cm deep and slot 2's tray sticks out 1 cm at the
back (on the Commons top view "Panasonic FS-A1 20180519a", scaled to the
38 cm width, the body alone measures 22 cm). The layout is measured on that
photo.

Signature features, from the Commons photos "Panasonic FS-A1 20180519a"
(top) and "...b" (back) and the msx.org gallery (the black one from the
side and the front):
- a slim red wedge with a rounded front edge; the keyboard sits in a
  shallow recess, a palm rest in front of it;
- a raised flat strip across the back, with a white line along its front
  edge; on its right half the raised slot 1 lid with a finger notch in
  the middle of its front edge;
- black keys: a row of ten wide function keys (F1-F5, STOP, CLS/HOME,
  SELECT, INS, DEL) standing on the red, the main block with the long
  dark grey space bar, the hooked RETURN and the PAUSE key with its round
  button bottom right;
- the cursor keys right of the main block: four keys in a black square
  crossed by an X;
- slot 2 at the back, a tray sticking out under the back face below
  slot 1; the joystick ports in the right side.

Slot 1 is the cartridge slot under the lid: "スロット1：ROMカートリッジの差し
込み口（ホコリが入らないように使用しないときはフタをしてください。）" (slot 1:
where the ROM cartridge goes in; close the lid when it is not used, against
dust; the FS-A1F manual, p. 22, the same slot and lid). The lid (group
`lid`) is hinged along its back edge and lifts at the notch. The cartridge
stands upright, label towards the user, as in every MSX top slot.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model

RED = (204, 32, 40)           # the body
RED_DK = (150, 22, 30)        # the lid's edges and finger notch
KEY = (40, 40, 44)            # keys
KEY_SP = (78, 78, 82)         # the space bar, cursor keys, PAUSE button
HOLE = (12, 12, 14)           # gaps, openings
WHITE = (236, 236, 236)       # the line along the back strip

m = Model('msx2', 'console')

X0, X1 = -19.0, 19.0
ZB, ZF = -10.5, 11.5       # the body; slot 2's tray sticks out behind ZB
YS = 5.95                     # the back strip's top
ZS = -5.0                     # its front edge (a step down to the keyboard)
YR0, ZR1, YR1 = 5.3, 11.15, 2.95  # the top's line: at the step, at the front edge
YFRONT = 2.45                 # the front face's top (then a rounded edge)
RIM = 0.65                    # the rims beside the keyboard recess
ZK1 = 8.9                     # the recess's front edge (the palm rest in front)
DEEP = 0.35                   # the recess's depth
LID_X0, LID_X1, LID_Z0, LID_Z1 = 4.9, 16.9, -9.5, -6.2
YLID = YS + 0.3
SLOT_X, SLOT_Z = 10.9, -7.85  # slot 1, under the lid (the cartridge's centre)
HX0, HX1 = SLOT_X - 5.1, SLOT_X + 5.1
HZ0, HZ1 = SLOT_Z - 1.1, SLOT_Z + 1.1
YCONN = 2.6                   # the connector at the bottom of slot 1


def rim(z):
    """the top's height beside and in front of the keyboard"""
    return YR0 + (YR1 - YR0) * (z - ZS) / (ZR1 - ZS)


def pn(z):
    """the keyboard recess's floor"""
    return rim(z) - DEEP


def strip_x(profile, x0, x1, cols, cap0=None, cap1=None):
    """a profile (z, y points, counter-clockwise seen from +X, i.e. front
    on the left) extruded from x0 to x1; cols[i] colours the face from
    point i to point i+1 (None leaves it out); cap0 / cap1 colour the ends"""
    n = len(profile)
    for i in range(n):
        (za, ya), (zb, yb) = profile[i], profile[(i + 1) % n]
        if cols[i] is not None:
            m.quad((x1, ya, za), (x0, ya, za), (x0, yb, zb), (x1, yb, zb), cols[i])
    if cap1 is not None:
        m.polygon([(x1, y, z) for z, y in profile], cap1, normal=(1, 0, 0))
    if cap0 is not None:
        m.polygon([(x0, y, z) for z, y in profile], cap0, normal=(-1, 0, 0))


def flat(x0, x1, z0, z1, y, col):
    m.polygon([(x0, y, z1), (x1, y, z1), (x1, y, z0), (x0, y, z0)], col, normal=(0, 1, 0))


def slope(x0, x1, z0, z1, f, col):
    """a top face following the height function f from z0 (back) to z1"""
    m.polygon([(x0, f(z1), z1), (x1, f(z1), z1), (x1, f(z0), z0), (x0, f(z0), z0)], col, normal=(0, 1, 0.15))


# ---------------------------------------------------------------- the body
# side profile: flat bottom, back face, rounded back edge, the strip, the
# step down, the long slope over the keyboard and palm rest, the rounded
# front edge, the front face
side = [(ZF, 0.0), (ZB, 0.0), (ZB, YS - 0.5), (ZB + 0.5, YS), (ZS, YS), (ZS, YR0), (ZR1, YR1), (ZF, YFRONT)]
strip_x(side, X0, X1, [None, RED, RED, None, None, None, RED, RED], cap0=RED, cap1=RED)

# the back strip's top around slot 1's opening
for x0, x1, z0, z1 in [(X0, X1, ZB + 0.5, HZ0), (X0, X1, HZ1, ZS), (X0, HX0, HZ0, HZ1), (HX1, X1, HZ0, HZ1)]:
    flat(x0, x1, z0, z1, YS, RED)
# the step down from the strip to the keyboard (and its recess)
m.polygon([(X0, pn(ZS), ZS), (X1, pn(ZS), ZS), (X1, YS, ZS), (X0, YS, ZS)], RED, normal=(0, 0, 1))
# the palm rest, the rims, the recess
slope(X0, X1, ZK1, ZR1, rim, RED)
slope(X0, X0 + RIM, ZS, ZK1, rim, RED)
slope(X1 - RIM, X1, ZS, ZK1, rim, RED)
slope(X0 + RIM, X1 - RIM, ZS, ZK1, pn, RED)
KX0, KX1 = X0 + RIM, X1 - RIM
m.polygon([(KX0, pn(ZK1), ZK1), (KX1, pn(ZK1), ZK1), (KX1, rim(ZK1), ZK1), (KX0, rim(ZK1), ZK1)], RED, normal=(0, 0, -1))
m.polygon([(KX0, pn(ZS), ZS), (KX0, pn(ZK1), ZK1), (KX0, rim(ZK1), ZK1), (KX0, rim(ZS), ZS)], RED, normal=(1, 0, 0))
m.polygon([(KX1, pn(ZS), ZS), (KX1, pn(ZK1), ZK1), (KX1, rim(ZK1), ZK1), (KX1, rim(ZS), ZS)], RED, normal=(-1, 0, 0))

# the white line along the strip's front edge
m.decal_xz([(-18.4, ZS - 0.38), (18.4, ZS - 0.38), (18.4, ZS - 0.88), (-18.4, ZS - 0.88)], YS, WHITE, lift=0.02)

# slot 1: the opening down to the connector
m.polygon([(HX0, YCONN, HZ1), (HX1, YCONN, HZ1), (HX1, YS, HZ1), (HX0, YS, HZ1)], HOLE, normal=(0, 0, -1))
m.polygon([(HX0, YCONN, HZ0), (HX1, YCONN, HZ0), (HX1, YS, HZ0), (HX0, YS, HZ0)], HOLE, normal=(0, 0, 1))
m.polygon([(HX0, YCONN, HZ0), (HX0, YCONN, HZ1), (HX0, YS, HZ1), (HX0, YS, HZ0)], HOLE, normal=(1, 0, 0))
m.polygon([(HX1, YCONN, HZ0), (HX1, YCONN, HZ1), (HX1, YS, HZ1), (HX1, YS, HZ0)], HOLE, normal=(-1, 0, 0))
flat(HX0, HX1, HZ0, HZ1, YCONN, HOLE)

# slot 2: the tray sticking out at the back, under slot 1, open at its end
SX0, SX1, SY1, SZ = 4.9, 16.9, 2.4, ZB - 1.0
m.box(SX0, 0.0, SZ, SX1, SY1, ZB, RED, faces={'bottom': None, 'front': None})
m.polygon([(SX1 - 0.4, 0.35, SZ - 0.02), (SX0 + 0.4, 0.35, SZ - 0.02), (SX0 + 0.4, SY1 - 0.4, SZ - 0.02),
           (SX1 - 0.4, SY1 - 0.4, SZ - 0.02)], HOLE, normal=(0, 0, -1))

# the two joystick ports in the right side
for z0, z1 in [(-1.4, 1.1), (-6.8, -4.3)]:
    m.polygon([(X1 + 0.02, 1.2, z1), (X1 + 0.02, 1.2, z0), (X1 + 0.02, 2.2, z0 - 0.2), (X1 + 0.02, 2.2, z1 + 0.2)],
              HOLE, normal=(1, 0, 0))

# ---------------------------------------------------------------- the lid
with m.part('lid'):
    m.box(LID_X0, YS, LID_Z0, LID_X1, YLID, LID_Z1, RED, faces={'front': RED_DK, 'left': RED_DK, 'right': RED_DK})
    c = (LID_X0 + LID_X1) / 2
    # (stops short of the front edge, so its edge does not stand out when open)
    m.decal_xz([(c - 0.55, LID_Z1 - 0.4), (c + 0.55, LID_Z1 - 0.4), (c + 0.55, LID_Z1 - 0.06), (c - 0.55, LID_Z1 - 0.06)],
               YLID, RED_DK, lift=0.02)

# ---------------------------------------------------------------- the keys
HK = 0.75                     # keys stand this far above the recess floor


def _n(v):
    l = sum(c * c for c in v) ** 0.5
    return tuple(c / l for c in v)


def keyrun(keys, z0, z1, col, gap=HOLE):
    """a run of key caps on the recess floor, from z0 (back) to z1 (front):
    one closed block (top parallel to the floor, the front leaning back)
    with the gaps between the keys drawn on its top and front. keys:
    their (x0, x1), left to right."""
    xa, xb = keys[0][0], keys[-1][1]
    zt0, zt1 = z0 + 0.05, z1 - 0.3
    bf, tf, tb, bb = pn(z1), pn(zt1) + HK, pn(zt0) + HK, pn(z0)
    m.polygon([(xa, tf, zt1), (xb, tf, zt1), (xb, tb, zt0), (xa, tb, zt0)], col, normal=(0, 1, 0.15))
    nf = _n((0, z1 - zt1, tf - bf))
    m.polygon([(xa, bf, z1), (xb, bf, z1), (xb, tf, zt1), (xa, tf, zt1)], col, normal=nf)
    m.polygon([(xa, bb, z0), (xb, bb, z0), (xb, tb, zt0), (xa, tb, zt0)], col, normal=(0, 0, -1))
    for x, sx in ((xa, -1), (xb, 1)):
        m.polygon([(x, bb, z0), (x, bf, z1), (x, tf, zt1), (x, tb, zt0)], col, normal=(sx, 0, 0))
    nt = _n((0, 1, 0.15))
    L = 0.02
    for (_, g0), (g1, _) in zip(keys, keys[1:]):
        m.polygon([(g0, tf + L * nt[1], zt1 + L * nt[2]), (g1, tf + L * nt[1], zt1 + L * nt[2]),
                   (g1, tb + L * nt[1], zt0 + L * nt[2]), (g0, tb + L * nt[1], zt0 + L * nt[2])], gap, normal=nt)
        # stops short of the top edge, so its edge does not stand above the top
        ty, tz = bf + 0.93 * (tf - bf), z1 + 0.93 * (zt1 - z1)
        m.polygon([(g0, bf + L * nf[1], z1 + L * nf[2]), (g1, bf + L * nf[1], z1 + L * nf[2]),
                   (g1, ty + L * nf[1], tz + L * nf[2]), (g0, ty + L * nf[1], tz + L * nf[2])], gap, normal=nf)


def px(p):
    """x on the top-view photo (Commons "Panasonic FS-A1 20180519a") -> cm"""
    return (p - 641) / 30.58


def keys_px(*pairs):
    return [(px(a), px(b)) for a, b in pairs]


def equal(p0, p1, n, gap=0.2):
    """n equal keys from photo x p0 to p1"""
    pitch = (px(p1) - px(p0) + gap) / n
    return [(px(p0) + i * pitch, px(p0) + i * pitch + pitch - gap) for i in range(n)]


ZF_ROW = -2.69
ROWS = [-0.6, 1.35, 3.3, 5.25, 7.2]
DK = 0.8                      # half the depth of a key


def row(z, keys, col=KEY):
    keyrun(keys, z - DK, z + DK, col)


# the function keys, standing on the red
keyrun(keys_px((105, 188), (193, 278), (284, 368), (374, 458), (465, 548), (555, 638), (645, 728),
               (736, 820), (828, 910), (918, 1000)), ZF_ROW - 0.7, ZF_ROW + 0.7, KEY, gap=RED)
# ESC, 1 ... yen, BS
row(ROWS[0], keys_px((110, 160)))
row(ROWS[0], equal(170, 940, 13))
row(ROWS[0], keys_px((952, 998)))
# TAB, Q ... [, the RETURN over two rows
row(ROWS[1], keys_px((110, 190)))
row(ROWS[1], equal(198, 901, 12))
keyrun(keys_px((918, 998)), ROWS[1] - DK, ROWS[2] + DK, KEY)
# CTRL, A ... ]
row(ROWS[2], keys_px((110, 205)))
row(ROWS[2], equal(213, 908, 12))
# SHIFT, Z ... the long-vowel key, SHIFT
row(ROWS[3], keys_px((110, 228)))
row(ROWS[3], equal(240, 893, 11))
row(ROWS[3], keys_px((905, 998)))
# CAPS and GRAPH, the space bar, KANA and PAUSE
row(ROWS[4], keys_px((240, 295), (302, 358)))
row(ROWS[4], keys_px((365, 830)), KEY_SP)
row(ROWS[4], keys_px((845, 893), (900, 998)))
# PAUSE's round button
pz = ROWS[4] - 0.1
pc = px(950)
top = pn(pz) + HK + 0.03
m.polygon([(pc + 0.55 * c, top + 0.15 * s * 0.55, pz - 0.55 * s)
           for c, s in [(1, 0), (0.7071, 0.7071), (0, 1), (-0.7071, 0.7071), (-1, 0), (-0.7071, -0.7071),
                        (0, -1), (0.7071, -0.7071)]], KEY_SP, normal=(0, 1, 0.15))

# the cursor keys: a black square crossed by an X, four keys
CX0, CX1 = px(1005), px(1175)
CZ0, CZ1 = ROWS[0] - DK, ROWS[2] + DK
HB = 0.7
b0, b1 = pn(CZ0), pn(CZ1)
m.polygon([(CX0, b1 + HB, CZ1), (CX1, b1 + HB, CZ1), (CX1, b0 + HB, CZ0), (CX0, b0 + HB, CZ0)],
          KEY, normal=(0, 1, 0.15))
m.polygon([(CX0, b1, CZ1), (CX1, b1, CZ1), (CX1, b1 + HB, CZ1), (CX0, b1 + HB, CZ1)], KEY, normal=(0, 0, 1))
m.polygon([(CX0, b0, CZ0), (CX1, b0, CZ0), (CX1, b0 + HB, CZ0), (CX0, b0 + HB, CZ0)], KEY, normal=(0, 0, -1))
for x, sx in ((CX0, -1), (CX1, 1)):
    m.polygon([(x, b0, CZ0), (x, b1, CZ1), (x, b1 + HB, CZ1), (x, b0 + HB, CZ0)], KEY, normal=(sx, 0, 0))
ccx, ccz = (CX0 + CX1) / 2, (CZ0 + CZ1) / 2
hw = (CX1 - CX0) / 2


def pad_pt(u, v, h):
    z = ccz + v
    return (ccx + u, pn(z) + HB + h, z)


# the X: two thin diagonal lines
E = 0.18
for sgn, h in ((1, 0.02), (-1, 0.03)):
    band = [(-hw, -hw), (-hw + E, -hw), (hw, hw - E), (hw, hw), (hw - E, hw), (-hw, -hw + E)]
    m.polygon([pad_pt(u, sgn * v, h) for u, v in band], KEY_SP, normal=(0, 1, 0.15))
# the four keys between the arms of the X, their white arrows
for rot in range(4):
    def r(u, v, rot=rot):
        for _ in range(rot):
            u, v = -v, u
        return u, v
    arrow = [r(-0.45, 1.5), r(0.45, 1.5), r(0, 2.05)]
    m.polygon([pad_pt(u, v, 0.04) for u, v in arrow], WHITE, normal=(0, 1, 0.15))

print(m.stats())
print(m.save())
