# SPDX-License-Identifier: GPL-3.0-or-later
"""Magnavox Odyssey² (1978; sold in Europe as the Philips Videopac G7000),
low-poly: the silver wedge on its black base with the flat membrane
keyboard, and its two hardwired joysticks lying beside it.

Size 35.56 x 11.43 x 33.02 cm (W x H x D, Computer History Museum
102718239); joysticks 9.21 x 8.89 x 11.75 cm with the stick (CHM 102718238).
The shape is taken from the Commons photos Magnavox-Odyssey2-Console-FL /
-FR / -BL / -BR, Magnavox-Odyssey-2-Console-Set / -01 / -02 and the near
top-down Magnavox_Odyssey² (measured from it at 21 px/cm):

  * the base: a black band 1.6 cm high all round, above it dark grey walls,
    low at the front and rising to the back, the back face sloping back
    about 19 degrees with a long row of vent slots across it
  * the silver lid on it: a narrow lip at the front, then the deck rising
    about 13 degrees over the keyboard, then a steeper face (about 29
    degrees) up to the top back edge. Its thin edge shows along the sides
  * the keyboard sits right of centre in a shallow recess with a silver
    bevel: a black membrane with 49 light grey keys in five rows and the
    space bar (RESET red)
  * on the steep face, right of centre too, the black slot panel with its
    striped graphics and the red power button, and in it the open
    cartridge slot (no flap; the board and the connector show inside)
  * the two joysticks lie on the left; their cables leave the back of the
    console low down

The cartridge goes in upright from above, its label facing the front
(towards the keyboard), connector down, and stays about half out: the
handle and the top of the label show above the slot (Commons:
Philips_Videopac_G7000_(1978)_1, Videopac_with_chess_module).

Front faces +Z, origin at the bottom centre. Running this writes the model
and its system file (assets/models/systems/o2em.json).
"""
import json
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools', 'models'))
from x7model import Model, save_json  # noqa: E402

SILVER = (172, 174, 178)     # the lid
BEVEL = (128, 130, 134)      # the keyboard recess's bevel
BASE = (40, 40, 42)          # the black base's bottom band
WALL = (66, 67, 72)          # the base's walls above it: sides and back (dark grey)
PANEL = (32, 32, 34)         # keyboard membrane and slot panel
KEY = (214, 214, 208)        # the keys
RED = (206, 44, 32)          # power button, RESET, ACTION buttons
STRIPE = (142, 142, 146)     # the panel's fine black-and-white stripes (grey at this size)
HOLE = (12, 12, 14)          # inside the slot, vent slots
GREEN = (38, 104, 58)        # the board seen in the slot
JOY = (56, 56, 59)           # joystick body
JOY_DK = (28, 28, 30)        # joystick top plate, boot, stick, cables

m = Model('o2em', 'console')


def unit(v):
    n = math.sqrt(sum(c * c for c in v))
    return tuple(c / n for c in v)


def up_normal(a, b, c):
    """the normal of the plane through a, b, c, turned to face up"""
    u = [b[i] - a[i] for i in range(3)]
    v = [c[i] - a[i] for i in range(3)]
    n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
    if n[1] < 0:
        n = tuple(-c for c in n)
    return unit(n)


# ---------------------------------------------------------------- measures (cm)
XB = 17.78                   # half width at the floor
LEAN = 0.03                  # the sides lean in a little


def xs(y):
    """half width of the body at height y"""
    return XB - LEAN * y


ZF, ZB = 16.51, -16.51       # front, back (at the floor)
YBF = 1.6                    # top of the base's front band
YLIP = 2.25                  # top of the lid's front lip
# the lid's top, front to back (z, y): the lip's rounded edge, the deck over
# the keyboard, a short bend, the steep face with the slot, the top edge
PROF = [(ZF, YLIP), (16.15, 2.62), (-4.8, 7.46), (-7.0, 8.26), (-12.45, 11.25), (-13.05, 11.43)]
YTOP = PROF[-1][1]
YBB = 1.15                   # the back face slopes from here up to the top edge
KB = (PROF[-1][0] - ZB) / (YTOP - YBB)


def zb(y):
    """the back face's z at height y"""
    return ZB + (y - YBB) * KB


YSL = 10.4                   # the lid's silver shows on the back above this
SB = 0.7                     # the lid's edge along the sides
NBACK = unit((0, PROF[-1][0] - ZB, -(YTOP - YBB)))     # back face normal (back and up)
NBACK = (0, -NBACK[1], NBACK[2]) if NBACK[1] < 0 else NBACK

# ---------------------------------------------------------------- sides
low = [(z, y - SB) for z, y in PROF[1:-1]]                 # lower edge of the lid's band
Q = (zb(YSL), YSL)
for s in (1, -1):
    n = (s, LEAN, 0)
    band = list(PROF) + [Q] + low[::-1] + [(ZF, YBF)]
    m.polygon([(s * xs(y), y, z) for z, y in band], SILVER, normal=n)
    band = [(ZF, 0), (ZF, YBF), (zb(YBF), YBF), (ZB, YBB), (ZB, 0)]
    m.polygon([(s * xs(y), y, z) for z, y in band], BASE, normal=n)
    wall = [(zb(YBF), YBF), (ZF, YBF)] + low + [Q]
    m.polygon([(s * xs(y), y, z) for z, y in wall], WALL, normal=n)


def front_quad(y0, y1, z, col):
    m.polygon([(-xs(y0), y0, z), (xs(y0), y0, z), (xs(y1), y1, z), (-xs(y1), y1, z)], col, normal=(0, 0, 1))


front_quad(0, YBF, ZF, BASE)
front_quad(YBF, YLIP, ZF, SILVER)

# ---------------------------------------------------------------- the lid's top


def seg(i):
    """the plane of the lid's top segment i: (height at z, normal)"""
    (za, ya), (zb_, yb) = PROF[i], PROF[i + 1]
    return (lambda z: ya + (z - za) * (yb - ya) / (zb_ - za)), unit((0, za - zb_, yb - ya))


def on(i, x, z, lift=0.0):
    y_at, n = seg(i)
    return (x, y_at(z) + lift * n[1], z + lift * n[2])


def top_face(i, col, hole=None):
    """segment i of the lid's top, full width, with a rectangular hole (plan
    x0, x1, z0, z1) cut out of it"""
    y_at, n = seg(i)
    za, zz = PROF[i][0], PROF[i + 1][0]

    def X(z):
        return xs(y_at(z))
    if hole is None:
        m.polygon([on(i, -X(za), za), on(i, X(za), za), on(i, X(zz), zz), on(i, -X(zz), zz)], col, normal=n)
        return
    hx0, hx1, hz0, hz1 = hole
    m.polygon([on(i, -X(za), za), on(i, X(za), za), on(i, X(hz1), hz1), on(i, -X(hz1), hz1)], col, normal=n)
    m.polygon([on(i, -X(hz0), hz0), on(i, X(hz0), hz0), on(i, X(zz), zz), on(i, -X(zz), zz)], col, normal=n)
    m.polygon([on(i, -X(hz1), hz1), on(i, hx0, hz1), on(i, hx0, hz0), on(i, -X(hz0), hz0)], col, normal=n)
    m.polygon([on(i, hx1, hz1), on(i, X(hz1), hz1), on(i, X(hz0), hz0), on(i, hx1, hz0)], col, normal=n)


def rect_on(i, x0, x1, z0, z1, col, lift):
    _, n = seg(i)
    m.polygon([on(i, x0, z1, lift), on(i, x1, z1, lift), on(i, x1, z0, lift), on(i, x0, z0, lift)], col, normal=n)


# keyboard recess (right of centre) in the deck; the window (the slot) in the steep face
REC = (-10.6, 15.8, -4.1, 13.8)        # recess at deck level (x0, x1, z0, z1)
KBD = (-9.8, 15.0, -3.4, 13.1)         # the membrane at its bottom
RD = 0.45                              # recess depth
WIN = (-4.9, 4.1, -11.3, -8.45)        # the slot opening (plan)
top_face(0, SILVER)
top_face(1, SILVER, REC)
top_face(2, SILVER)
top_face(3, SILVER, WIN)
top_face(4, SILVER)

# ---------------------------------------------------------------- keyboard
DECK, NDECK = seg(1)


def kp(x, z, lift=0.0):
    """a point on the membrane (lift: off it, along the deck's normal)"""
    return (x, DECK(z) - RD + lift * NDECK[1], z + lift * NDECK[2])


def dp(x, z):
    return (x, DECK(z), z)


rx0, rx1, rz0, rz1 = REC
kx0, kx1, kz0, kz1 = KBD
for quad in ([dp(rx0, rz1), dp(rx1, rz1), kp(kx1, kz1), kp(kx0, kz1)],      # front bevel
             [dp(rx1, rz0), dp(rx0, rz0), kp(kx0, kz0), kp(kx1, kz0)],      # back bevel
             [dp(rx0, rz0), dp(rx0, rz1), kp(kx0, kz1), kp(kx0, kz0)],      # left
             [dp(rx1, rz1), dp(rx1, rz0), kp(kx1, kz0), kp(kx1, kz1)]):     # right
    m.polygon(quad, BEVEL, normal=up_normal(*quad[:3]))
m.polygon([kp(kx0, kz1), kp(kx1, kz1), kp(kx1, kz0), kp(kx0, kz0)], PANEL, normal=NDECK)

KW, KD = 1.8, 0.95                     # key size (plan)


def key(x, z, col=KEY, w=KW):
    m.polygon([kp(x - w / 2, z + KD / 2, 0.03), kp(x + w / 2, z + KD / 2, 0.03),
               kp(x + w / 2, z - KD / 2, 0.03), kp(x - w / 2, z - KD / 2, 0.03)], col, normal=NDECK)


for i in range(10):                                        # 0 to 9
    key(-8.24 + 2.43 * i, -1.95)
for i, x in enumerate((-8.24, -6.19, -3.57, -0.99, 1.24, 3.71, 6.10, 8.57, 11.05, 13.71)):
    key(x, 0.59, RED if i == 9 else KEY)                   # + - x / = YES NO CLEAR ENTER RESET
for i in range(10):                                        # Q to P
    key(-8.43 + 2.43 * i, 4.29)
for i in range(9):                                         # A to L
    key(-7.19 + 2.43 * i, 6.42)
for i in range(9):                                         # Z to ?
    key(-6.38 + 2.5 * i, 8.63)
key(2.5, 11.12, w=6.7)                                     # space bar

# ---------------------------------------------------------------- slot panel, power button
PX0, PX1, PZ0, PZ1 = -10.85, 15.2, -12.1, -8.0
wx0, wx1, wz0, wz1 = WIN
rect_on(3, PX0, PX1, wz1, PZ1, PANEL, 0.02)
rect_on(3, PX0, PX1, PZ0, wz0, PANEL, 0.02)
rect_on(3, PX0, wx0, wz0, wz1, PANEL, 0.02)
rect_on(3, wx1, PX1, wz0, wz1, PANEL, 0.02)
# striped graphics either side of the slot and round the power button
rect_on(3, -10.45, -5.3, -11.75, -8.35, STRIPE, 0.04)
rect_on(3, 4.4, 6.6, -11.75, -8.35, STRIPE, 0.04)
rect_on(3, 6.6, 8.5, -10.7, -9.4, STRIPE, 0.04)
rect_on(3, 10.3, 12.3, -10.7, -9.4, STRIPE, 0.04)
# power button: a red key standing 0.4 off the face
BX0, BX1, BZ0, BZ1, BH = 8.7, 10.1, -10.75, -9.35, 0.4
_, N3 = seg(3)
b0 = [on(3, BX0, BZ1, 0.02), on(3, BX1, BZ1, 0.02), on(3, BX1, BZ0, 0.02), on(3, BX0, BZ0, 0.02)]
b1 = [on(3, BX0, BZ1, BH), on(3, BX1, BZ1, BH), on(3, BX1, BZ0, BH), on(3, BX0, BZ0, BH)]
m.polygon(b1, RED, normal=N3)
for k in range(4):
    p, q = b0[k], b0[(k + 1) % 4]
    r, t = b1[(k + 1) % 4], b1[k]
    c = [sum(v[j] for v in b0) / 4 for j in range(3)]
    mid = [(p[j] + q[j]) / 2 - c[j] for j in range(3)]
    m.polygon([p, q, r, t], RED, normal=mid)

# ---------------------------------------------------------------- the slot well
YW = 2.2                                # the board, at the bottom of the well
y_hump, _ = seg(3)
m.polygon([(wx0, y_hump(wz1), wz1), (wx1, y_hump(wz1), wz1), (wx1, YW, wz1), (wx0, YW, wz1)], HOLE,
          normal=(0, 0, -1))                                               # front wall (faces in)
m.polygon([(wx1, y_hump(wz0), wz0), (wx0, y_hump(wz0), wz0), (wx0, YW, wz0), (wx1, YW, wz0)], HOLE,
          normal=(0, 0, 1))                                                # back wall
m.polygon([(wx0, y_hump(wz0), wz0), (wx0, y_hump(wz1), wz1), (wx0, YW, wz1), (wx0, YW, wz0)], HOLE,
          normal=(1, 0, 0))                                                # left wall
m.polygon([(wx1, y_hump(wz1), wz1), (wx1, y_hump(wz0), wz0), (wx1, YW, wz0), (wx1, YW, wz1)], HOLE,
          normal=(-1, 0, 0))                                               # right wall
m.decal_xz([(wx0, wz0), (wx1, wz0), (wx1, wz1), (wx0, wz1)], YW, GREEN, lift=0.0)
SX, SZ = (wx0 + wx1) / 2, (wz0 + wz1) / 2     # slot centre
YSEAT = 3.2                                   # the cartridge's bottom edge, seated in the connector
m.box(SX - 3.8, YW, SZ - 0.6, SX + 3.8, YSEAT, SZ + 0.6, HOLE, faces={'bottom': None, 'top': PANEL})

# ---------------------------------------------------------------- back
m.polygon([(-xs(YSL), YSL, zb(YSL)), (xs(YSL), YSL, zb(YSL)), (xs(YTOP), YTOP, zb(YTOP)),
           (-xs(YTOP), YTOP, zb(YTOP))], SILVER, normal=NBACK)
m.polygon([(-xs(YBF), YBF, zb(YBF)), (xs(YBF), YBF, zb(YBF)), (xs(YSL), YSL, zb(YSL)), (-xs(YSL), YSL, zb(YSL))],
          WALL, normal=NBACK)
m.polygon([(-xs(YBB), YBB, ZB), (xs(YBB), YBB, ZB), (xs(YBF), YBF, zb(YBF)), (-xs(YBF), YBF, zb(YBF))],
          BASE, normal=NBACK)
m.polygon([(-xs(0), 0, ZB), (xs(0), 0, ZB), (xs(YBB), YBB, ZB), (-xs(YBB), YBB, ZB)], BASE, normal=(0, 0, -1))
# vent slots across the back face
for i in range(20):
    x = -13.3 + 1.4 * i
    v0, v1 = 4.8, 8.6
    pts = [(x + 0.24, v0), (x - 0.24, v0), (x - 0.24, v1), (x + 0.24, v1)]
    m.polygon([(px, py + 0.02 * NBACK[1], zb(py) + 0.02 * NBACK[2]) for px, py in pts], HOLE, normal=NBACK)

# ---------------------------------------------------------------- joysticks
JW, JL, JH = 9.21, 11.75, 3.8
JX = -XB - 2.2 - JW / 2                 # both lie on the left, one behind the other
JZA, JZB = -8.4, ZF - JL                # back ends of the back and front joystick


def joystick(x0, z0):
    x1, z1 = x0 + JW, z0 + JL
    m.box(x0, 0, z0, x1, JH, z1, JOY, faces={'bottom': None})
    # raised plate round the stick, the ACTION button at the back left
    m.box(x0 + 0.22 * JW, JH, z0 + 0.21 * JL, x0 + 0.85 * JW, JH + 0.35, z0 + 0.75 * JL, JOY_DK,
          faces={'bottom': None})
    m.box(x0 + 0.13 * JW, JH, z0 + 0.07 * JL, x0 + 0.40 * JW, JH + 0.25, z0 + 0.21 * JL, RED,
          faces={'bottom': None})
    # ribs across the front
    for k in range(3):
        za = z0 + (0.80 + 0.055 * k) * JL
        m.decal_xz([(x0 + 0.6, za), (x1 - 0.6, za), (x1 - 0.6, za + 0.18), (x0 + 0.6, za + 0.18)], JH, JOY_DK)
    # rubber boot (an eight-pointed star) and the stick
    sx, sz = x0 + 0.49 * JW, z0 + 0.40 * JL
    star = []
    for k in range(16):
        a = 2 * math.pi * k / 16
        r = 1.35 if k % 2 == 0 else 0.95
        star.append((sx + r * math.cos(a), sz - r * math.sin(a)))
    m.decal_xz(star, JH + 0.35, (18, 18, 20))
    m.cylinder(sx, sz, 0.28, JH + 0.35, 7.6, JOY_DK, segments=6, top=False, bottom=False)
    m.cylinder(sx, sz, 0.42, 7.6, 8.89, JOY_DK, segments=6, bottom=False)
    return sx


JSX = joystick(JX - JW / 2, JZA)
joystick(JX - JW / 2, JZB)

# cables: out of the back low down, round behind the console, forward to the
# joysticks' back ends (the front one's along between the console and the
# back joystick)
CY, CW = 0.4, 0.2                        # cable height, half width
GA, GB = -4.5, -6.5                      # where they leave the console


def run(x0, x1, z0, z1, faces=None):
    f = {'bottom': None}
    f.update(faces or {})
    m.box(x0, 0, z0, x1, CY, z1, JOY_DK, faces=f)


for gx in (GA, GB):
    m.box(gx - 0.45, 0, ZB - 0.5, gx + 0.45, 0.9, ZB, JOY_DK, faces={'bottom': None, 'front': None})   # grommet
cx = JSX
run(GA - CW, GA + CW, -18.9, ZB - 0.5, {'front': None})
run(cx - CW, GA + CW, -18.9 - 2 * CW, -18.9)
run(cx - CW, cx + CW, -18.9, JZA, {'back': None, 'front': None})
CXB = -XB - 1.1                           # between the console and the back joystick
run(GB - CW, GB + CW, -17.9, ZB - 0.5, {'front': None})
run(CXB - CW, GB + CW, -17.9 - 2 * CW, -17.9)
run(CXB - CW, CXB + CW, -17.9, JZA + JL + 0.5, {'back': None})
run(cx - CW, CXB + CW, JZA + JL + 0.5, JZA + JL + 0.5 + 2 * CW)
run(cx - CW, cx + CW, JZA + JL + 0.5 + 2 * CW, JZB, {'back': None, 'front': None})

# ---------------------------------------------------------------- centre it
used = sorted({i for tr in m.tris for i in tr[:3]})
xs_ = [m.verts[i][0] for i in used]
zs_ = [m.verts[i][2] for i in used]
DX, DZ = -(min(xs_) + max(xs_)) / 2, -(min(zs_) + max(zs_)) / 2
m.transform(list(range(len(m.tris))), Model.move(DX, 0, DZ))
used = sorted({i for tr in m.tris for i in tr[:3]})
remap = {o: n for n, o in enumerate(used)}
m.verts = [m.verts[o] for o in used]
m.tris = [(remap[a], remap[b], remap[c], col) for a, b, c, col in m.tris]


def r(v):
    return round(v, 3)


# ---------------------------------------------------------------- system file
# the cartridge comes down from above, upright, label to the front, into
# the connector at the bottom of the well
system = {
    'console': '../consoles/o2em.obj',
    'media': '../media/o2em.obj',
    'view': [26, 28],
    'parts': {},
    'path': [
        {'pos': [r(SX + DX), r(YSEAT + 14.0), r(SZ + DZ)], 'rot': [0, 0, 0]},     # ready, above the slot
        {'pos': [r(SX + DX), r(YSEAT), r(SZ + DZ)], 'rot': [0, 0, 0]},            # seated
    ],
    'steps': [
        {'time': 0.9, 'media': [0, 1]},
    ],
}

if __name__ == '__main__':
    print(m.stats())
    print(m.save())
    sp = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'systems', 'o2em.json')
    save_json(sp, system)
    print(os.path.normpath(sp))
