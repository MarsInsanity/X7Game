# SPDX-License-Identifier: GPL-3.0-or-later
"""MSX1: the Philips VG-8020 (1983, made by Kyocera; the /00 and /20, silver
and black), low-poly.

40 x 21 x 6 cm. Philips published no dimensions we could find; these are
measured on Commons photos with the 19.05 mm key pitch as the scale: the
width from "PIC 0150 Philips VG-8020" (and "Festival du jeu video 20080926
040"), the depth from the same top view, the 6 cm height of the back from
"Philips VG-8020 trasera".

Signature features, from those photos and the Philips manuals:
- a raised ridge across the back: a silver block at the left end, the
  smoked hinged lid over the cartridge slots (dark see-through plastic:
  glass here, so the slot guide shows faintly through it), and a long
  silver panel on the right with the POWER and CAPS lamps;
- the lid's back edge folds down over the back face (trasera photo); the
  red line printed across it;
- the keyboard deck, dark charcoal, sloping down to the front, on a silver
  bottom tray band; the two joystick ports in the front at the left;
- light grey letter keys, dark grey function and control keys; F1-F5,
  SELECT and STOP in a row at the top, CLR/HOME, INS and DEL top right;
- the big square cursor pad on the right: four trapezoid keys around a
  centre, with red arrows.

The cartridge slots: "The cartridge slots are located under the hinging,
transparent lid in the top ridge of your computer ... Insert the cartridge
in one of the cartridge slots with the label facing you" (VG-8020
installation manual, p. 4; its drawing shows the lid hinged at the back
edge of the opening, standing up). The service manual's exploded view
shows two cartridge connectors one behind the other under the slot cover.
The cartridge goes into the front slot. The lid (group `lid`) is hinged
along the ridge's top back edge; its back flange swings forward over the back
of the opening as it opens, so the well is open at the back above the
flange's lower edge.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model, glass

SILVER = (200, 202, 208)      # the ridge's silver panels
TRAY = (160, 162, 168)        # the bottom tray band
LID = glass((30, 30, 38), 0.75)   # the smoked, see-through lid
DECK = (60, 62, 70)           # the keyboard deck
KEY_L = (178, 180, 174)       # letter keys, space bar
KEY_D = (38, 38, 44)          # function and control keys, the slot guide
RED = (220, 36, 36)           # cursor arrows, the lid's line, POWER lamp
GREEN = (40, 120, 64)         # CAPS lamp
HOLE = (12, 12, 14)           # slot and port openings

m = Model('msx1', 'console')

X0, X1 = -20.0, 20.0
ZB, ZF = -10.5, 10.5          # back, front
TRAY_H = 1.6                  # the silver tray band
ZR = -4.1                     # the ridge's front face
YR = 6.0                      # the ridge's top
YD0, ZD1, YD1 = 5.2, 10.2, 2.85   # deck top: at the ridge, at its front edge
YFRONT = 2.55                 # the front face's top (then a chamfer)
LID_X0, LID_X1 = -14.87, -1.9     # the lid's place in the ridge
YLID = 5.7                    # the lid lies on the body at this height
WX0, WX1, WZ1 = -14.5, -2.3, -4.5  # the well under the lid (open at the back)
YFLOOR = 4.4                  # the well's floor (the slot guide)
SLOT_X, SLOT_Z = -8.2, -5.9   # the front slot (the cartridge's centre)
SLOT2_Z = -8.4                # the back slot
YCONN = 2.95                  # the connector, at the bottom of the front slot


def yd(z):
    """the deck's top at depth z"""
    return YD0 + (YD1 - YD0) * (z - ZR) / (ZD1 - ZR)


def strip_x(profile, x0, x1, cols, cap0=None, cap1=None):
    """a profile (z, y points, counter-clockwise seen from +X, i.e. front
    on the left) extruded from x0 to x1; cols[i] colours the face from
    point i to point i+1 (None leaves it out); cap0 / cap1 colour the ends
    at x0 / x1 (None leaves them out)"""
    n = len(profile)
    for i in range(n):
        (za, ya), (zb, yb) = profile[i], profile[(i + 1) % n]
        if cols[i] is not None:
            m.quad((x1, ya, za), (x0, ya, za), (x0, yb, zb), (x1, yb, zb), cols[i])
    if cap1 is not None:
        m.polygon([(x1, y, z) for z, y in profile], cap1, normal=(1, 0, 0))
    if cap0 is not None:
        m.polygon([(x0, y, z) for z, y in profile], cap0, normal=(-1, 0, 0))


# ---------------------------------------------------------------- the body
# the silver bottom tray band all round
m.box(X0, 0, ZB, X1, TRAY_H, ZF, TRAY, faces={'bottom': None, 'top': None})

# the keyboard deck: sloping top, rounded front edge, front lip
deck = [(ZF, TRAY_H), (ZR, TRAY_H), (ZR, YD0), (ZD1, YD1), (ZF, YFRONT)]
strip_x(deck, X0, X1, [None, None, DECK, DECK, DECK], cap0=DECK, cap1=DECK)

# the ridge: the silver block at the left, the silver panel at the right
ridge = [(ZR, TRAY_H), (ZB, TRAY_H), (ZB, YR), (ZR - 0.25, YR), (ZR, YR - 0.25)]
strip_x(ridge, X0, LID_X0, [None, SILVER, SILVER, SILVER, SILVER], cap0=SILVER, cap1=SILVER)
strip_x(ridge, LID_X1, X1, [None, SILVER, SILVER, SILVER, SILVER], cap0=SILVER, cap1=SILVER)

# under the lid: the front wall, the rims the lid rests on, the well
m.quad((LID_X0, YD0, ZR), (LID_X1, YD0, ZR), (LID_X1, YLID, ZR), (LID_X0, YLID, ZR), DECK)
for x0, x1, z0, z1 in [(LID_X0, LID_X1, WZ1, ZR), (LID_X0, WX0, ZB, WZ1), (WX1, LID_X1, ZB, WZ1)]:
    m.polygon([(x0, YLID, z1), (x1, YLID, z1), (x1, YLID, z0), (x0, YLID, z0)], KEY_D, normal=(0, 1, 0))
m.quad((WX1, YFLOOR, WZ1), (WX0, YFLOOR, WZ1), (WX0, YLID, WZ1), (WX1, YLID, WZ1), KEY_D)    # front wall
m.quad((WX0, YFLOOR, WZ1), (WX0, YFLOOR, ZB), (WX0, YLID, ZB), (WX0, YLID, WZ1), KEY_D)      # left wall
m.quad((WX1, YFLOOR, ZB), (WX1, YFLOOR, WZ1), (WX1, YLID, WZ1), (WX1, YLID, ZB), KEY_D)      # right wall
# the back face below the lid: up to the floor in the middle (the flange
# covers the rest), up to the rims at the sides
m.polygon([(LID_X1, TRAY_H, ZB), (LID_X0, TRAY_H, ZB), (LID_X0, YLID, ZB), (WX0, YLID, ZB),
           (WX0, YFLOOR, ZB), (WX1, YFLOOR, ZB), (WX1, YLID, ZB), (LID_X1, YLID, ZB)], SILVER, normal=(0, 0, -1))

# the slot guide (the well's floor) around the front slot's opening
HX0, HX1 = SLOT_X - 4.9, SLOT_X + 4.9
HZ0, HZ1 = SLOT_Z - 1.05, SLOT_Z + 1.05
for x0, x1, z0, z1 in [(WX0, WX1, HZ1, WZ1), (WX0, WX1, ZB, HZ0), (WX0, HX0, HZ0, HZ1), (HX1, WX1, HZ0, HZ1)]:
    m.polygon([(x0, YFLOOR, z1), (x1, YFLOOR, z1), (x1, YFLOOR, z0), (x0, YFLOOR, z0)], KEY_D, normal=(0, 1, 0))
# the front slot: walls down to the connector
m.polygon([(HX0, YCONN, HZ1), (HX1, YCONN, HZ1), (HX1, YFLOOR, HZ1), (HX0, YFLOOR, HZ1)], HOLE, normal=(0, 0, -1))
m.polygon([(HX0, YCONN, HZ0), (HX1, YCONN, HZ0), (HX1, YFLOOR, HZ0), (HX0, YFLOOR, HZ0)], HOLE, normal=(0, 0, 1))
m.polygon([(HX0, YCONN, HZ0), (HX0, YCONN, HZ1), (HX0, YFLOOR, HZ1), (HX0, YFLOOR, HZ0)], HOLE, normal=(1, 0, 0))
m.polygon([(HX1, YCONN, HZ0), (HX1, YCONN, HZ1), (HX1, YFLOOR, HZ1), (HX1, YFLOOR, HZ0)], HOLE, normal=(-1, 0, 0))
m.polygon([(HX0, YCONN, HZ1), (HX1, YCONN, HZ1), (HX1, YCONN, HZ0), (HX0, YCONN, HZ0)], HOLE, normal=(0, 1, 0))
# the back slot (slot 2), not used here: its opening in the guide
m.decal_xz([(HX0, SLOT2_Z + 0.95), (HX1, SLOT2_Z + 0.95), (HX1, SLOT2_Z - 0.95), (HX0, SLOT2_Z - 0.95)],
           YFLOOR, HOLE, lift=0.02)

# the POWER and CAPS lamps on the right panel
m.decal_xz([(15.3, -5.65), (15.9, -5.65), (15.9, -5.9), (15.3, -5.9)], YR, RED, lift=0.02)
m.decal_xz([(17.1, -5.65), (17.7, -5.65), (17.7, -5.9), (17.1, -5.9)], YR, GREEN, lift=0.02)

# the two joystick ports in the tray band, front left
for x0, x1 in [(-16.3, -12.7), (-12.1, -8.5)]:
    m.decal_xy([(x0, 0.4), (x1, 0.4), (x1 - 0.25, 1.2), (x0 + 0.25, 1.2)], ZF, HOLE, lift=0.02)

# ---------------------------------------------------------------- the lid
LX0, LX1 = LID_X0 + 0.05, LID_X1 - 0.05
FX0, FX1 = WX0 + 0.05, WX1 - 0.05     # the back flange fits between the well's side walls
YFL = 4.55                            # the flange's lower edge
with m.part('lid'):
    plate = [(ZR, YLID), (ZB, YLID), (ZB, YR), (ZR - 0.25, YR), (ZR, YR - 0.25)]
    strip_x(plate, LX0, LX1, [LID] * 5, cap0=LID, cap1=LID)
    m.box(FX0, YFL, ZB, FX1, YLID, ZB + 0.3, LID, faces={'top': None})
    # the red line printed across the lid: a paper-thin closed strip, not a
    # one-sided decal, so it also shows through the lid when that stands open
    m.box(-14.6, YR + 0.005, -5.65, -2.1, YR + 0.02, -5.25, RED)

# ---------------------------------------------------------------- the keys
HK = 0.75                     # keys stand this far above the deck


def _n(v):
    l = sum(c * c for c in v) ** 0.5
    return tuple(c / l for c in v)


def keyrun(keys, z0, z1, col, gap=HOLE):
    """a run of key caps on the deck, from z0 (back) to z1 (front): one
    closed block (top parallel to the deck, the front leaning back) with
    the gaps between the keys drawn on its top and front. keys: their
    (x0, x1), left to right."""
    xa, xb = keys[0][0], keys[-1][1]
    zt0, zt1 = z0 + 0.05, z1 - 0.3
    bf, tf, tb, bb = yd(z1), yd(zt1) + HK, yd(zt0) + HK, yd(z0)
    m.polygon([(xa, tf, zt1), (xb, tf, zt1), (xb, tb, zt0), (xa, tb, zt0)], col, normal=(0, 1, 0.16))
    nf = _n((0, z1 - zt1, tf - bf))           # the front face's normal
    m.polygon([(xa, bf, z1), (xb, bf, z1), (xb, tf, zt1), (xa, tf, zt1)], col, normal=nf)
    m.polygon([(xa, bb, z0), (xb, bb, z0), (xb, tb, zt0), (xa, tb, zt0)], col, normal=(0, 0, -1))
    for x, sx in ((xa, -1), (xb, 1)):
        m.polygon([(x, bb, z0), (x, bf, z1), (x, tf, zt1), (x, tb, zt0)], col, normal=(sx, 0, 0))
    nt = _n((0, 1, 0.16))
    L = 0.02
    for (_, g0), (g1, _) in zip(keys, keys[1:]):
        m.polygon([(g0, tf + L * nt[1], zt1 + L * nt[2]), (g1, tf + L * nt[1], zt1 + L * nt[2]),
                   (g1, tb + L * nt[1], zt0 + L * nt[2]), (g0, tb + L * nt[1], zt0 + L * nt[2])], gap, normal=nt)
        # stops short of the top edge, so its edge does not stand above the top
        ty, tz = bf + 0.93 * (tf - bf), z1 + 0.93 * (zt1 - z1)
        m.polygon([(g0, bf + L * nf[1], z1 + L * nf[2]), (g1, bf + L * nf[1], z1 + L * nf[2]),
                   (g1, ty + L * nf[1], tz + L * nf[2]), (g0, ty + L * nf[1], tz + L * nf[2])], gap, normal=nf)


def px(p):
    """x on the top-view photo (PIC 0150, keyboard) -> cm"""
    return (p - 662) / 27.8


def keys_px(*pairs):
    return [(px(a), px(b)) for a, b in pairs]


def equal(p0, p1, n, gap=0.2):
    """n equal keys from photo x p0 to p1"""
    pitch = (px(p1) - px(p0) + gap) / n
    return [(px(p0) + i * pitch, px(p0) + i * pitch + pitch - gap) for i in range(n)]


ZF_ROW = -2.65
ROWS = [-0.6, 1.37, 3.34, 5.31, 7.28]
DK = 0.8                      # half the depth of a key


def row(z, keys, col):
    keyrun(keys, z - DK, z + DK, col)


# F1-F5, SELECT, STOP; CLR/HOME, INS, DEL
keyrun(keys_px((178, 248), (252, 325), (328, 402), (407, 480), (484, 556), (561, 635), (640, 715)),
       ZF_ROW - 0.72, ZF_ROW + 0.72, KEY_D)
keyrun(keys_px((988, 1035), (1040, 1088), (1092, 1140)), ZF_ROW - 0.72, ZF_ROW + 0.72, KEY_D)
# 1 ... \ with ESC and BS
row(ROWS[0], keys_px((172, 218)), KEY_D)
row(ROWS[0], equal(222, 900, 13), KEY_L)
row(ROWS[0], keys_px((905, 952)), KEY_D)
# Q ... ] with TAB; RETURN over two rows
row(ROWS[1], keys_px((165, 240)), KEY_D)
row(ROWS[1], equal(245, 878, 12), KEY_L)
keyrun(keys_px((897, 958)), ROWS[1] - DK, ROWS[2] + DK, KEY_D)
# A ... ~ with CTRL
row(ROWS[2], keys_px((165, 250)), KEY_D)
row(ROWS[2], equal(252, 893, 12), KEY_L)
# Z ... / with both SHIFTs and the dead key
row(ROWS[3], keys_px((160, 275)), KEY_D)
row(ROWS[3], equal(278, 812, 10), KEY_L)
row(ROWS[3], keys_px((818, 908), (912, 962)), KEY_D)
# CAPS and GRPH, the space bar, CODE
row(ROWS[4], keys_px((272, 318), (325, 375)), KEY_D)
row(ROWS[4], keys_px((380, 812)), KEY_L)
row(ROWS[4], keys_px((818, 868)), KEY_D)

# the cursor pad: a square black block, four trapezoid keys round a
# centre with red arrows
CX0, CX1 = px(993), px(1158)
CZ0, CZ1 = 0.45, 6.25
HB = 0.7                      # its height above the deck
b0, b1 = yd(CZ0), yd(CZ1)
m.polygon([(CX0, b1 + HB, CZ1), (CX1, b1 + HB, CZ1), (CX1, b0 + HB, CZ0), (CX0, b0 + HB, CZ0)],
          HOLE, normal=(0, 1, 0.16))
m.polygon([(CX0, b1, CZ1), (CX1, b1, CZ1), (CX1, b1 + HB, CZ1), (CX0, b1 + HB, CZ1)], KEY_D, normal=(0, 0, 1))
m.polygon([(CX0, b0, CZ0), (CX1, b0, CZ0), (CX1, b0 + HB, CZ0), (CX0, b0 + HB, CZ0)], KEY_D, normal=(0, 0, -1))
for x, sx in ((CX0, -1), (CX1, 1)):
    m.polygon([(x, b0, CZ0), (x, b1, CZ1), (x, b1 + HB, CZ1), (x, b0 + HB, CZ0)], KEY_D, normal=(sx, 0, 0))
ccx, ccz = (CX0 + CX1) / 2, (CZ0 + CZ1) / 2
O = 2.65                      # outer half size of the keys
I = 0.85                      # half size of the centre
G = 0.12                      # half gap along the diagonals


def pad_pt(u, v, h):
    """a point on the pad's top: u right, v towards the front, h above it"""
    z = ccz + v
    return (ccx + u, yd(z) + HB + h, z)


for rot in range(4):
    def r(u, v, rot=rot):
        for _ in range(rot):
            u, v = -v, u
        return u, v
    quad = [r(-O + G, O), r(O - G, O), r(I - G, I), r(-I + G, I)]   # the key towards +v
    m.polygon([pad_pt(u, v, 0.02) for u, v in quad], KEY_D, normal=(0, 1, 0.16))
    arrow = [r(-0.45, 1.45), r(0.45, 1.45), r(0, 2.05)]
    m.polygon([pad_pt(u, v, 0.04) for u, v in arrow], RED, normal=(0, 1, 0.16))

print(m.stats())
print(m.save())
